import Foundation
import Testing
@testable import LawnbreakKit

/// The installer against a stand-in for Cloudflare's API: the calls, in order, with the shapes Cloudflare documents
/// (developers.cloudflare.com, checked 2026-11-26), for a brand-new account and for an update.
final class FakeCloudflare: URLProtocol {
    nonisolated(unsafe) static var seen: [(String, String, Data)] = []
    nonisolated(unsafe) static var hasSubdomain = false
    nonisolated(unsafe) static var installedBefore = false
    nonisolated(unsafe) static var subdomainNeedsDashboard = false
    nonisolated(unsafe) static var severalAccounts = false

    override class func canInit(with request: URLRequest) -> Bool { request.url?.host() == "cf.test" }
    override class func canonicalRequest(for request: URLRequest) -> URLRequest { request }
    override func startLoading() {
        let r = request
        var body = r.httpBody ?? Data()
        if body.isEmpty, let s = r.httpBodyStream {
            s.open(); defer { s.close() }
            var buf = [UInt8](repeating: 0, count: 65536)
            while s.hasBytesAvailable { let n = s.read(&buf, maxLength: buf.count); if n <= 0 { break }; body.append(buf, count: n) }
        }
        let path = r.url!.path(percentEncoded: false).replacingOccurrences(of: "/client/v4/", with: "")
        let method = r.httpMethod ?? "GET"
        Self.seen.append((method, path, body))
        func reply(_ code: Int, _ json: String) {
            client?.urlProtocol(self, didReceive: HTTPURLResponse(url: r.url!, statusCode: code, httpVersion: nil, headerFields: nil)!, cacheStoragePolicy: .notAllowed)
            client?.urlProtocol(self, didLoad: Data(json.utf8))
            client?.urlProtocolDidFinishLoading(self)
        }
        guard r.value(forHTTPHeaderField: "Authorization") == "Bearer good-key-0123456789abcdef" else {
            return reply(401, #"{"success":false,"errors":[{"code":1000,"message":"Invalid API Token"}],"result":null}"#)
        }
        switch (method, path) {
        case ("GET", "user/tokens/verify"): reply(200, #"{"success":true,"result":{"id":"t","status":"active"}}"#)
        case ("GET", "accounts"):
            reply(200, Self.severalAccounts ? #"{"success":true,"result":[{"id":"mom1","name":"Mom's account"},{"id":"acc1","name":"Nick's account"}]}"#
                                            : #"{"success":true,"result":[{"id":"acc1","name":"Nick's account"}]}"#)
        case ("PUT", "accounts/acc1/workers/scripts/lawnbreak-relay"):
            let text = String(decoding: body, as: UTF8.self)
            if Self.installedBefore && text.contains("new_sqlite_classes") {
                reply(400, #"{"success":false,"errors":[{"code":10074,"message":"Migration tag precondition failed"}],"result":null}"#)
            } else { reply(200, #"{"success":true,"result":{"id":"lawnbreak-relay"}}"#) }
        case ("GET", "accounts/acc1/workers/subdomain"):
            Self.hasSubdomain ? reply(200, #"{"success":true,"result":{"subdomain":"nick"}}"#)
                              : reply(404, #"{"success":false,"errors":[{"code":10007,"message":"no subdomain"}],"result":null}"#)
        case ("PUT", "accounts/acc1/workers/subdomain") where Self.subdomainNeedsDashboard:
            reply(403, #"{"success":false,"errors":[{"code":10063,"message":"You need a workers.dev subdomain in order to proceed. Please go to the dashboard and open the Workers menu."}],"result":null}"#)
        case ("PUT", "accounts/acc1/workers/subdomain"):
            let name = (try? JSONSerialization.jsonObject(with: body) as? [String: Any])?["subdomain"] as? String ?? ""
            reply(200, #"{"success":true,"result":{"subdomain":"\#(name)"}}"#)
        case ("POST", "accounts/acc1/workers/scripts/lawnbreak-relay/subdomain"): reply(200, #"{"success":true,"result":{"enabled":true}}"#)
        default: reply(404, #"{"success":false,"errors":[{"code":7003,"message":"no route"}],"result":null}"#)
        }
    }
    override func stopLoading() {}
}

@Suite(.serialized) struct CloudflareRelayTests {
    init() {
        URLProtocol.registerClass(FakeCloudflare.self)
        CloudflareRelay.api = URL(string: "https://cf.test/client/v4")!
        CloudflareRelay.waitForAddress = false
        FakeCloudflare.seen = []
    }

    @Test func newAccount() async throws {
        FakeCloudflare.hasSubdomain = false
        FakeCloudflare.installedBefore = false
        FakeCloudflare.subdomainNeedsDashboard = false
        let url = try await CloudflareRelay.install(token: "  good-key-0123456789abcdef\n")
        let calls = FakeCloudflare.seen.map { "\($0.0) \($0.1)" }
        #expect(calls == ["GET user/tokens/verify", "GET accounts", "GET accounts/acc1/workers/subdomain", "PUT accounts/acc1/workers/subdomain",
                          "PUT accounts/acc1/workers/scripts/lawnbreak-relay",
                          "POST accounts/acc1/workers/scripts/lawnbreak-relay/subdomain"], "the calls, in order: the address before the upload")
        let upload = String(decoding: FakeCloudflare.seen[4].2, as: UTF8.self)
        #expect(upload.contains(#"name="metadata"; filename="metadata""#) && upload.contains(#""main_module":"worker.js""#), "metadata part")
        #expect(upload.contains(#""class_name":"Room""#) && upload.contains(#""new_sqlite_classes":["Room"]"#), "Durable Object binding and its migration")
        #expect(upload.contains(#"name="worker.js"; filename="worker.js"\#r\#nContent-Type: application/javascript+module"#)
                && upload.contains(#"name="protocol.js""#) && upload.contains("export class Room"), "both module files")
        #expect(url.scheme == "wss" && url.host()!.hasPrefix("lawnbreak-relay.lawnbreak-") && url.host()!.hasSuffix(".workers.dev"),
                "a new workers.dev name, and the relay's address on it")
    }

    @Test func updateKeepsTheMigration() async throws {
        FakeCloudflare.hasSubdomain = true
        FakeCloudflare.installedBefore = true
        let url = try await CloudflareRelay.install(token: "good-key-0123456789abcdef")
        let puts = FakeCloudflare.seen.filter { $0.0 == "PUT" && $0.1.hasSuffix("lawnbreak-relay") }
        #expect(puts.count == 2 && !String(decoding: puts[1].2, as: UTF8.self).contains("migrations"), "installed before: sent again without the migration")
        #expect(url.absoluteString == "wss://lawnbreak-relay.nick.workers.dev", "the account's existing name")
    }

    @Test func brandNewAccountNeedsTheWorkersPage() async {
        FakeCloudflare.hasSubdomain = false
        FakeCloudflare.subdomainNeedsDashboard = true
        defer { FakeCloudflare.subdomainNeedsDashboard = false }
        await #expect(throws: CloudflareRelay.NeedsWorkersPage.self, "the owner's real first run: open the Workers page once") {
            try await CloudflareRelay.install(token: "good-key-0123456789abcdef")
        }
        #expect(!FakeCloudflare.seen.contains { $0.0 == "PUT" && $0.1.hasSuffix("lawnbreak-relay") }, "nothing uploaded before it has an address")
    }

    @Test func severalAccountsArePicked() async throws {
        FakeCloudflare.severalAccounts = true
        defer { FakeCloudflare.severalAccounts = false }
        let all = try await CloudflareRelay.accounts(token: "good-key-0123456789abcdef")
        #expect(all.map(\.name) == ["Mom's account", "Nick's account"], "both listed, by name")
        await #expect(throws: CloudflareRelay.Failure.self, "never guesses") { try await CloudflareRelay.install(token: "good-key-0123456789abcdef") }
        FakeCloudflare.seen = []
        FakeCloudflare.hasSubdomain = true
        _ = try await CloudflareRelay.install(token: "good-key-0123456789abcdef", account: all[1])
        #expect(FakeCloudflare.seen.contains { $0.0 == "PUT" && $0.1 == "accounts/acc1/workers/scripts/lawnbreak-relay" }
                && !FakeCloudflare.seen.contains { $0.1.hasPrefix("accounts/mom") }, "installed in the chosen account only")
    }

    @Test func badKey() async {
        await #expect(throws: CloudflareRelay.Failure.self) { try await CloudflareRelay.install(token: "wrong-key-0123456789abcdef") }
        await #expect(throws: CloudflareRelay.Failure.self) { try await CloudflareRelay.install(token: "two words") }
    }
}
