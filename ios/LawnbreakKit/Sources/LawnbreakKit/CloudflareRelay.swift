import Foundation

/// Installs the Lawnbreak relay (relay/src, bundled in Relay/) on the owner's **own** Cloudflare account, so remote
/// access is one sign-in, one tap and one paste, with nobody else's server in between. Uses Cloudflare's REST API
/// with a key the owner creates from a pre-filled link; the key is used for this and then dropped.
/// API notes (developers.cloudflare.com, checked 2026-11-26): docs/relay.md.
public enum CloudflareRelay {
    public static let scriptName = "lawnbreak-relay"
    static var api = URL(string: "https://api.cloudflare.com/client/v4")!
    static var waitForAddress = true   // tests skip waiting for the new workers.dev address to answer

    /// Cloudflare's "create API token" page with everything filled in: a user token that can edit Workers on any of
    /// the owner's accounts and read which accounts there are.
    public static var tokenPage: URL {
        let perms = #"[{"key":"workers_scripts","type":"edit"},{"key":"account_settings","type":"read"}]"#
        var c = URLComponents(string: "https://dash.cloudflare.com/profile/api-tokens")!
        c.queryItems = [.init(name: "permissionGroupKeys", value: perms), .init(name: "accountId", value: "*"),
                        .init(name: "zoneId", value: "all"), .init(name: "name", value: "Lawnbreak relay")]
        return c.url!
    }

    /// One of the relay's files, as bundled.
    public static func file(_ name: String) -> String? {
        guard let u = Bundle.module.url(forResource: name, withExtension: nil, subdirectory: "Relay") else { return nil }
        return try? String(contentsOf: u, encoding: .utf8)
    }

    public enum Step: Int, CaseIterable, Sendable {
        case checking, installing, addressing
        public var title: String {
            switch self {
            case .checking: return "Checking the key"
            case .installing: return "Installing your relay"
            case .addressing: return "Giving it an address"
            }
        }
    }

    public struct Failure: LocalizedError {
        public let message: String
        public var errorDescription: String? { message }
    }

    /// A brand-new Cloudflare account has no workers.dev name, and Cloudflare only makes one the first time its
    /// Workers page is opened (the API refuses: "You need a workers.dev subdomain…"). Open this, then install again.
    public struct NeedsWorkersPage: LocalizedError {
        public var errorDescription: String? { "One more step on Cloudflare: open its Workers page once, so your account gets its workers.dev address." }
    }
    public static let workersPage = URL(string: "https://dash.cloudflare.com/?to=/:account/workers-and-pages")!

    public struct Account: Decodable, Identifiable, Hashable, Sendable { public let id: String; public let name: String }

    /// Checks the key and lists the Cloudflare accounts it can reach. More than one (a family or work account the
    /// owner was added to): the owner picks. (The first real run put the relay in the owner's mother's account.)
    public static func accounts(token raw: String) async throws -> [Account] {
        let cf = try client(raw)
        struct Verify: Decodable { let status: String }
        let v: Verify = try await cf.call("GET", "user/tokens/verify")
        guard v.status == "active" else { throw Failure(message: "Cloudflare says that key is \(v.status). Make a new one and try again.") }
        let list: [Account] = try await cf.call("GET", "accounts?per_page=50")
        guard !list.isEmpty else {
            throw Failure(message: "That key can't see any Cloudflare account. Make it again from the link, with all accounts included.")
        }
        return list
    }

    static func client(_ raw: String) throws -> Client {
        let token = raw.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !token.isEmpty, !token.contains(" ") else { throw Failure(message: "That doesn't look like a Cloudflare key. Copy it again from Cloudflare.") }
        return Client(token: token)
    }

    /// Installs (or updates) the relay on `account` (from `accounts`; nil: the only one) and returns its address for
    /// the module, `wss://lawnbreak-relay.<name>.workers.dev`.
    public static func install(token raw: String, account chosen: Account? = nil,
                               progress: @Sendable (Step) async -> Void = { _ in }) async throws -> URL {
        let cf = try client(raw)
        await progress(.checking)
        let account: Account
        if let chosen { account = chosen } else {
            let all = try await accounts(token: raw)
            guard all.count == 1 else { throw Failure(message: "That key reaches several Cloudflare accounts: pick one.") }
            account = all[0]
        }

        await progress(.installing)
        // the account's workers.dev name first: Cloudflare won't take a Worker without one
        struct Sub: Decodable { let subdomain: String? }
        var sub = (try? await cf.call("GET", "accounts/\(account.id)/workers/subdomain") as Sub)?.subdomain ?? ""
        if sub.isEmpty {   // a new account: make its workers.dev name
            let name = "lawnbreak-" + String((0..<6).map { _ in "abcdefghijkmnpqrstuvwxyz23456789".randomElement()! })
            do {
                let made: Sub = try await cf.call("PUT", "accounts/\(account.id)/workers/subdomain", json: ["subdomain": name])
                sub = made.subdomain ?? name
            } catch let e as Failure where e.message.lowercased().contains("subdomain") {
                throw NeedsWorkersPage()
            }
        }
        do {
            try await upload(cf, account: account.id)
        } catch let e as Failure where e.message.lowercased().contains("workers.dev subdomain") {
            throw NeedsWorkersPage()
        }

        await progress(.addressing)
        struct Enabled: Decodable { let enabled: Bool? }
        let _: Enabled = try await cf.call("POST", "accounts/\(account.id)/workers/scripts/\(scriptName)/subdomain",
                                           json: ["enabled": true, "previews_enabled": false])
        let https = URL(string: "https://\(scriptName).\(sub).workers.dev/")!
        // only then is the module pointed at it: nothing at home asks for the name before it exists
        if waitForAddress { try? await waitUntilAnswering(https) }
        return URL(string: "wss://\(scriptName).\(sub).workers.dev")!
    }

    /// The two module files, the Durable Object binding, and (first time only) the migration that creates it.
    static func upload(_ cf: Client, account: String) async throws {
        func body(migrate: Bool) throws -> (Data, String) {
            guard let worker = file("worker.js"), let protocolJS = file("protocol.js") else { throw Failure(message: "The relay is missing from this app.") }
            var meta: [String: Any] = [
                "main_module": "worker.js", "compatibility_date": "2025-06-01",
                "bindings": [["type": "durable_object_namespace", "name": "ROOMS", "class_name": "Room"]],
            ]
            if migrate { meta["migrations"] = ["new_tag": "v1", "new_sqlite_classes": ["Room"]] }
            let boundary = "lawnbreak-" + UUID().uuidString
            var d = Data()
            func part(_ name: String, _ type: String, _ content: Data) {
                d.append(Data("--\(boundary)\r\nContent-Disposition: form-data; name=\"\(name)\"; filename=\"\(name)\"\r\nContent-Type: \(type)\r\n\r\n".utf8))
                d.append(content)
                d.append(Data("\r\n".utf8))
            }
            part("metadata", "application/json", try JSONSerialization.data(withJSONObject: meta))
            part("worker.js", "application/javascript+module", Data(worker.utf8))
            part("protocol.js", "application/javascript+module", Data(protocolJS.utf8))
            d.append(Data("--\(boundary)--\r\n".utf8))
            return (d, "multipart/form-data; boundary=\(boundary)")
        }
        struct Script: Decodable { let id: String? }
        let path = "accounts/\(account)/workers/scripts/\(scriptName)"
        do {
            let (d, type) = try body(migrate: true)
            let _: Script = try await cf.call("PUT", path, body: d, type: type)
        } catch let e as Failure where e.message.lowercased().contains("migration") || e.message.lowercased().contains("tag") {
            let (d, type) = try body(migrate: false)   // already installed once: an update needs no migration
            let _: Script = try await cf.call("PUT", path, body: d, type: type)
        }
    }

    /// Waits until Cloudflare's own DNS knows the new name, asking it directly (DNS over HTTPS) rather than through
    /// the home router: asking the router too early gets "no such name" remembered there for up to 30 minutes
    /// (Cloudflare's negative-answer time), which kept the owner's controller from reaching its new relay.
    static func waitUntilAnswering(_ url: URL) async throws {
        guard let host = url.host() else { return }
        var c = URLComponents(string: "https://cloudflare-dns.com/dns-query")!
        c.queryItems = [.init(name: "name", value: host), .init(name: "type", value: "A")]
        struct Reply: Decodable { struct A: Decodable { let type: Int }; let Status: Int; let Answer: [A]? }
        for _ in 0..<30 {   // about a minute at most
            var req = URLRequest(url: c.url!)
            req.setValue("application/dns-json", forHTTPHeaderField: "Accept")
            req.timeoutInterval = 4
            if let (d, _) = try? await URLSession.shared.data(for: req), let r = try? JSONDecoder().decode(Reply.self, from: d),
               r.Status == 0, r.Answer?.contains(where: { $0.type == 1 }) == true { return }
            try await Task.sleep(for: .seconds(2))
        }
    }

    struct Client {
        let token: String
        struct Envelope<T: Decodable>: Decodable {
            struct Err: Decodable { let code: Int?; let message: String }
            let success: Bool
            let errors: [Err]?
            let result: T?
        }

        func call<T: Decodable>(_ method: String, _ path: String, json: [String: Any]? = nil,
                                body: Data? = nil, type: String? = nil) async throws -> T {
            var req = URLRequest(url: URL(string: path, relativeTo: CloudflareRelay.api.appendingPathComponent(""))!)
            req.httpMethod = method
            req.setValue("Bearer \(token)", forHTTPHeaderField: "Authorization")
            req.timeoutInterval = 30
            if let json {
                req.setValue("application/json", forHTTPHeaderField: "Content-Type")
                req.httpBody = try JSONSerialization.data(withJSONObject: json)
            } else if let body {
                req.setValue(type, forHTTPHeaderField: "Content-Type")
                req.httpBody = body
            }
            let (data, resp) = try await URLSession.shared.data(for: req)
            let code = (resp as? HTTPURLResponse)?.statusCode ?? 0
            let env = try? JSONDecoder().decode(Envelope<T>.self, from: data)
            if let env, env.success, let r = env.result { return r }
            let msg = env?.errors?.first?.message ?? "Cloudflare answered \(code)"
            // only a refused key is the key's fault (codes 1000, 9106, 9109, 10000; or 401): other 403s are about the account
            let codes = Set(env?.errors?.compactMap(\.code) ?? [])
            if code == 401 || !codes.isDisjoint(with: [1000, 9106, 9109, 10000]) || msg.lowercased().contains("invalid api token") {
                throw Failure(message: "Cloudflare didn't accept that key: \(msg). Make a new one from the link and paste it again.")
            }
            throw Failure(message: "Cloudflare: " + msg)
        }
    }
}
