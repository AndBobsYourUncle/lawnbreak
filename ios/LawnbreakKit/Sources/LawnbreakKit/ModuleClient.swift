import CryptoKit
import Foundation
import Network

/// Finds the module on the local network with Bonjour (_lawnbreak._tcp) and resolves it to an
/// http://host:port base URL.
public final class ModuleBrowser {
    private var browser: NWBrowser?
    private var resolving: [NWConnection] = []

    public init() {}

    /// Calls `found` on the main queue with a base URL for every module seen.
    public func start(found: @escaping (URL, String) -> Void) {
        stop()
        let b = NWBrowser(for: .bonjour(type: "_lawnbreak._tcp", domain: nil), using: .tcp)
        b.browseResultsChangedHandler = { [weak self] results, _ in
            for r in results {
                guard case let .service(name, _, _, _) = r.endpoint else { continue }
                self?.resolve(r.endpoint, name: name, found: found)
            }
        }
        b.start(queue: .main)
        browser = b
    }

    public func stop() {
        browser?.cancel()
        browser = nil
        resolving.forEach { $0.cancel() }
        resolving = []
    }

    /// Open a throwaway TCP connection to the service just to learn its IPv4 address and port.
    private func resolve(_ endpoint: NWEndpoint, name: String, found: @escaping (URL, String) -> Void) {
        let params = NWParameters.tcp
        if let ip = params.defaultProtocolStack.internetProtocol as? NWProtocolIP.Options {
            ip.version = .v4
        }
        let c = NWConnection(to: endpoint, using: params)
        resolving.append(c)
        c.stateUpdateHandler = { [weak self, weak c] state in
            guard let c else { return }
            switch state {
            case .ready:
                if case let .hostPort(host, port) = c.currentPath?.remoteEndpoint {
                    var h = "\(host)"
                    if let pct = h.firstIndex(of: "%") { h = String(h[..<pct]) }   // drop an interface suffix
                    if let url = URL(string: "http://\(h):\(port.rawValue)") { found(url, name) }
                }
                c.cancel()
            case .failed, .cancelled:
                self?.resolving.removeAll { $0 === c }
            default:
                break
            }
        }
        c.start(queue: .main)
    }
}

/// Counts an upload's bytes as they leave, and passes each new percent on.
private final class SendProgress: NSObject, URLSessionTaskDelegate, @unchecked Sendable {
    private let lock = NSLock(), total: Int, report: @Sendable (Int) -> Void
    private var sent = 0
    init(total: Int, _ report: @escaping @Sendable (Int) -> Void) { self.total = total; self.report = report }
    var done: Bool { lock.withLock { sent >= total } }
    var percent: Int { lock.withLock { total > 0 ? sent * 100 / total : 0 } }

    func urlSession(_ session: URLSession, task: URLSessionTask, didSendBodyData bytesSent: Int64,
                    totalBytesSent: Int64, totalBytesExpectedToSend: Int64) {
        let before = percent
        lock.withLock { sent = Int(totalBytesSent) }
        let now = percent
        if now != before { report(now) }
    }
}

private struct ErrorReply: Decodable { public let error: String? }

public enum ModuleError: LocalizedError {
    case refused(String)
    case noAccess(String)
    case badReply
    case sendStopped(percent: Int, why: String)   // an update that only partly left this phone: the module drops it
    case noReply                                  // all of it left, but no answer came back: it may be restarting on it
    public var errorDescription: String? {
        switch self {
        case .refused(let m), .noAccess(let m): return m.prefix(1).uppercased() + m.dropFirst()
        case .badReply: return "The module sent something unexpected."
        case .sendStopped(let percent, let why): return "Sending stopped at \(percent)%, so nothing changed. Try again. (\(why))"
        case .noReply: return "The module didn't answer."
        }
    }
}

/// HTTP client for one module (docs/api.md). Every request is signed with this phone's key
/// (DeviceKey); an unclaimed module ignores the signature, a claimed one requires it.
public struct ModuleAPI {
    public let base: URL
    /// Set when the controller is reached through its relay instead of the local network.
    public var tunnel: RelayTunnel? = nil

    /// For tests: URLProtocol classes that see every request (AppRequestsTests records them). Set before the first request.
    nonisolated(unsafe) static var testProtocols: [AnyClass] = []

    private static let session: URLSession = {
        let c = URLSessionConfiguration.default
        if !testProtocols.isEmpty { c.protocolClasses = testProtocols + (c.protocolClasses ?? []) }
        c.timeoutIntervalForRequest = 10
        c.waitsForConnectivity = false
        c.httpMaximumConnectionsPerHost = 16
        return URLSession(configuration: c)
    }()

    private static let streamSession: URLSession = {
        let c = URLSessionConfiguration.default
        c.timeoutIntervalForRequest = 40       // the module pings every 15 s
        c.timeoutIntervalForResource = 24 * 3600
        c.httpMaximumConnectionsPerHost = 64   // one long-lived stream per controller; several can share a host
        return URLSession(configuration: c)
    }()

    /// A signed request for `path` ("api/status").
    private func request(_ method: String, _ path: String, json: Any? = nil) throws -> URLRequest {
        var req = URLRequest(url: base.appendingPathComponent(path))
        req.httpMethod = method
        if let json {
            req.setValue(json is Data ? "application/octet-stream" : "application/json", forHTTPHeaderField: "Content-Type")
            req.httpBody = try Self.body(json)
        }
        for (k, v) in DeviceKey.headers(method: method, path: "/" + path, body: req.httpBody) { req.setValue(v, forHTTPHeaderField: k) }
        return req
    }

    /// JSON, or bytes as they are (a photo).
    private static func body(_ json: Any) throws -> Data { try json as? Data ?? JSONSerialization.data(withJSONObject: json) }

    /// Sends and decodes; a refusal ({"ok":false,"error":...} or a 4xx) becomes ModuleError.refused.
    private func call<T: Decodable>(_ method: String, _ path: String, json: Any? = nil, timeout: TimeInterval? = nil, as type: T.Type) async throws -> T {
        let data = try await fetch(method, path, json: json, timeout: timeout)
        guard let v = try? JSONDecoder().decode(T.self, from: data) else { throw ModuleError.badReply }
        return v
    }

    /// The reply as it came.
    private func fetch(_ method: String, _ path: String, json: Any? = nil, timeout: TimeInterval? = nil) async throws -> Data {
        do { return try await fetchOnce(method, path, json: json, timeout: timeout) }
        catch ModuleError.noAccess(let why) where why.contains("(replay)") && method != "POST" {
            // iOS resends a GET or PUT by itself when a connection drops mid-request, signature and all, and the
            // module refuses the copy. That isn't lost access: sign it afresh and send it once more.
            return try await fetchOnce(method, path, json: json, timeout: timeout)
        }
    }

    private func fetchOnce(_ method: String, _ path: String, json: Any?, timeout: TimeInterval?) async throws -> Data {
        let data: Data, code: Int
        if let tunnel {
            let body = try json.map(Self.body)
            (code, data) = try await tunnel.request(method: method, path: "/" + path, body: body,
                                                    headers: DeviceKey.headers(method: method, path: "/" + path, body: body))
        } else {
            var req = try request(method, path, json: json)
            if let timeout { req.timeoutInterval = timeout }
            let (d, resp) = try await Self.session.data(for: req)
            data = d
            code = (resp as? HTTPURLResponse)?.statusCode ?? 0
        }
        if code >= 400 {
            let msg = (try? JSONDecoder().decode(ErrorReply.self, from: data))?.error ?? "Refused (\(code))"
            throw code == 401 || code == 403 ? ModuleError.noAccess(msg) : ModuleError.refused(msg)
        }
        return data
    }

    public func status() async throws -> ModuleStatus { try await call("GET", "api/status", as: ModuleStatus.self) }

    /// Server-Sent Events: yields the full status at once and after every change.
    public func events() -> AsyncThrowingStream<ModuleStatus, Error> {
        AsyncThrowingStream { cont in
            let task = Task {
                do {
                    if let tunnel {
                        for try await json in try await tunnel.events(headers: DeviceKey.headers(method: "GET", path: "/api/events", body: nil)) {
                            if let s = try? JSONDecoder().decode(ModuleStatus.self, from: json) { cont.yield(s) }
                        }
                        cont.finish()
                        return
                    }
                    var req = try request("GET", "api/events")
                    req.setValue("text/event-stream", forHTTPHeaderField: "Accept")
                    let (bytes, resp) = try await Self.streamSession.bytes(for: req)
                    if let code = (resp as? HTTPURLResponse)?.statusCode, code == 401 || code == 403 {
                        throw ModuleError.noAccess("\(Device.This) has no access to this controller.")
                    }
                    for try await line in bytes.lines where line.hasPrefix("data:") {
                        let json = line.dropFirst(5).trimmingCharacters(in: .whitespaces)
                        if let s = try? JSONDecoder().decode(ModuleStatus.self, from: Data(json.utf8)) {
                            cont.yield(s)
                        }
                    }
                    cont.finish()
                } catch {
                    cont.finish(throwing: error)
                }
            }
            cont.onTermination = { _ in task.cancel() }
        }
    }

    @discardableResult
    public func send(_ method: String, _ path: String, _ body: [String: Any]? = nil) async throws -> ModuleStatus? {
        let reply = try await call(method, path, json: body, as: CommandReply.self)
        guard reply.ok else { throw ModuleError.refused(reply.error ?? "Refused") }
        return reply.status
    }

    public func runZone(_ zone: Int, minutes: Int) async throws -> ModuleStatus? {
        try await send("POST", "api/zones/\(zone)/run", ["minutes": minutes])
    }
    public func stop() async throws -> ModuleStatus? { try await send("POST", "api/stop") }
    public func advance() async throws -> ModuleStatus? { try await send("POST", "api/advance") }
    public func runProgram(_ p: String) async throws -> ModuleStatus? { try await send("POST", "api/programs/\(p)/run") }
    public func rainDelay(days: Int) async throws -> ModuleStatus? { try await send("PUT", "api/rain-delay", ["days": days]) }
    public func programs() async throws -> ProgramsReply { try await call("GET", "api/programs", as: ProgramsReply.self) }
    public func refreshPrograms() async throws -> ProgramsReply { try await call("POST", "api/programs/refresh", as: ProgramsReply.self) }

    /// Writes a whole program; returns all programs as the controller stored them.
    public func save(_ p: Program) async throws -> ProgramsReply {
        let body: [String: Any] = [
            "seasonal_pct": p.seasonal_pct, "mode": p.mode, "days": p.days, "cycle_days": p.cycle_days, "starts": p.starts,
            "run_times": p.run_times.map { ["zone": $0.zone, "seconds": $0.seconds] },
        ]
        let reply = try await call("PUT", "api/programs/\(p.program)", json: body, as: ProgramWriteReply.self)
        guard reply.ok, let progs = reply.programs else { throw ModuleError.refused(reply.error ?? "Refused") }
        return progs
    }

    /// Takes one zone out of a program (its run time to 0), leaving the rest as it is.
    public func removeZone(_ zone: Int, fromProgram letter: String) async throws {
        let reply = try await call("PUT", "api/programs/\(letter)", json: ["run_times": [["zone": zone, "seconds": 0]]], as: ProgramWriteReply.self)
        guard reply.ok else { throw ModuleError.refused(reply.error ?? "Refused") }
    }

    /// Pauses a program: the module keeps its start times and clears them on the controller.
    /// `starts` is for a program whose times were already removed by hand.
    public func pause(_ letter: String, note: String, starts: [String]? = nil) async throws -> ProgramsReply {
        var body: [String: Any] = ["note": note]
        if let starts { body["starts"] = starts }
        let reply = try await call("POST", "api/programs/\(letter)/pause", json: body, as: ProgramWriteReply.self)
        guard reply.ok, let progs = reply.programs else { throw ModuleError.refused(reply.error ?? "Refused") }
        return progs
    }

    /// Resumes a paused program with its saved start times, or `starts` if given.
    public func resume(_ letter: String, starts: [String]? = nil) async throws -> ProgramsReply {
        var body: [String: Any] = [:]
        if let starts { body["starts"] = starts }
        let reply = try await call("POST", "api/programs/\(letter)/resume", json: body, as: ProgramWriteReply.self)
        guard reply.ok, let progs = reply.programs else { throw ModuleError.refused(reply.error ?? "Refused") }
        return progs
    }

    /// Run order: e.g. ["A", "B"] runs B straight after A, from A's start times. [] clears it.
    public func setOrder(_ order: [String], ownDays: [String] = []) async throws -> ProgramsReply {
        let reply = try await call("PUT", "api/order", json: ["order": order, "own_days": ownDays], as: ProgramWriteReply.self)
        guard reply.ok, let progs = reply.programs else { throw ModuleError.refused(reply.error ?? "Refused") }
        return progs
    }

    /// Fleet metadata for one program: its tag ("Lawn") and/or the schedule the fleet last wrote.
    public func setProgramMeta(_ letter: String, tag: String? = nil, applied: String? = nil, name: String? = nil) async throws -> ProgramsReply {
        var body: [String: String] = [:]
        if let name { body["name"] = name }
        if let tag { body["tag"] = tag }
        if let applied { body["applied"] = applied }
        let reply = try await call("PUT", "api/programs/\(letter)/meta", json: body, as: ProgramWriteReply.self)
        guard reply.ok, let progs = reply.programs else { throw ModuleError.refused(reply.error ?? "Refused") }
        return progs
    }

    /// Smart watering on one program: any of "on", "win_from", "win_to", "groups" (lawn names).
    public func setProgramSmart(_ letter: String, _ fields: [String: Any]) async throws -> ProgramsReply {
        let reply = try await call("PUT", "api/programs/\(letter)/meta", json: ["smart": fields], as: ProgramWriteReply.self)
        guard reply.ok, let progs = reply.programs else { throw ModuleError.refused(reply.error ?? "Refused") }
        return progs
    }

    /// The lawn or bed a zone is part of ("" for none).
    public func setGroup(zone: Int, _ group: String) async throws -> ModuleStatus? {
        try await send("PUT", "api/zones/\(zone)", ["group": group])
    }

    public func info() async throws -> ModuleInfo { try await call("GET", "api/info", as: ModuleInfo.self) }

    /// Sends a firmware image (POST /api/update, owner only). The module writes it, replies, and restarts on it.
    /// Home network only: 1.8 MB is too much for the relay. Returns the version it took.
    /// `progress` gets the percent that has left this phone.
    public func update(image: Data, progress: @escaping @Sendable (Int) -> Void = { _ in }) async throws -> String {
        guard tunnel == nil else { throw ModuleError.refused("Updates go over the home network: try again at home.") }
        var req = URLRequest(url: base.appendingPathComponent("api/update"))
        req.httpMethod = "POST"
        req.timeoutInterval = 120   // the upload, then writing it to flash before the reply
        req.setValue("application/octet-stream", forHTTPHeaderField: "Content-Type")
        for (k, v) in DeviceKey.headers(method: "POST", path: "/api/update", body: image) { req.setValue(v, forHTTPHeaderField: k) }
        let sending = SendProgress(total: image.count, progress)
        let data: Data, resp: URLResponse
        do { (data, resp) = try await URLSession.shared.upload(for: req, from: image, delegate: sending) }
        catch let e as URLError {
            throw sending.done ? ModuleError.noReply : ModuleError.sendStopped(percent: sending.percent, why: "\(e.localizedDescription) \(e.code.rawValue)")
        }
        let code = (resp as? HTTPURLResponse)?.statusCode ?? 0
        if code >= 400 {
            let msg = (try? JSONDecoder().decode(ErrorReply.self, from: data))?.error ?? "Refused (\(code))"
            throw code == 401 || code == 403 ? ModuleError.noAccess(msg) : ModuleError.refused(msg)
        }
        struct Reply: Decodable { let version: String? }
        return (try? JSONDecoder().decode(Reply.self, from: data))?.version ?? ""
    }

    /// The published release as the module sees it (GET /api/update; modules with "release" in their features).
    public func updateState() async throws -> UpdateState { try await call("GET", "api/update", as: UpdateState.self) }
    /// Asks the module to look for a new release now (POST /api/update/check).
    public func checkUpdate() async throws -> UpdateState { try await call("POST", "api/update/check", as: UpdateState.self) }
    /// The module downloads the published release, checks it and restarts on it (POST /api/update/install, owner only).
    /// Starts it and replies at once; follow along with updateState() and info().
    public func installRelease() async throws {
        struct Reply: Decodable { let ok: Bool?; let error: String? }
        let r = try await call("POST", "api/update/install", as: Reply.self)
        if r.ok == false { throw ModuleError.refused(r.error ?? "Refused") }
    }

    // Wi-Fi on an ESP32 module (its own setup network, then the home one)
    public func wifi() async throws -> WifiState { try await call("GET", "api/wifi", as: WifiState.self) }
    public func wifiScan() async throws -> [WifiNetwork] { try await call("GET", "api/wifi/scan", as: WifiScan.self).networks }
    /// The password is sealed to the module's key (Seal.swift) before it goes: the setup network is open.
    public func joinWifi(ssid: String, password: String, box: String) async throws -> WifiJoining {
        try await call("PUT", "api/wifi", json: ["ssid": ssid, "sealed": try Seal.seal(password, toBox: box)], as: WifiJoining.self)
    }

    /// Setup is over: the module takes its own network down. Firmware up to 0.1.3 does that after a minute by itself.
    public func wifiDone() async throws { _ = try await call("POST", "api/wifi/done", json: [:], as: WifiDone.self) }
    private struct WifiDone: Codable { let ok: Bool }

    private struct SealedBackup: Codable { let id: String; let name: String; let at: Int; let sealed: String }
    private struct Restored: Codable { let id: String }
    /// Everything the module keeps, its valve box photos included (docs/moving-a-module.md). Straight to the module,
    /// not through a relay: it's bigger than a relay carries.
    public func backup() async throws -> ModuleBackup {
        let key = P256.KeyAgreement.PrivateKey()
        let to = key.publicKey.rawRepresentation.map { String(format: "%02x", $0) }.joined()
        let r = try await call("POST", "api/backup", json: ["to": to], timeout: 60, as: SealedBackup.self)
        guard let contents = try? Seal.open(r.sealed, with: key) else { throw ModuleError.badReply }
        var photos: [Int: Data] = [:]
        for b in try await valves() where b.photo != nil {
            do { photos[b.id] = try await valvePhoto(b.id) } catch ModuleError.refused { continue }   // it lost that one: save the rest
        }
        return ModuleBackup(id: r.id, name: r.name, at: r.at, contents: contents, photos: photos)
    }
    /// The module takes on the backup and restarts as the module it came from. Its photos go after that (setValvePhoto).
    public func restore(_ b: ModuleBackup, box: String) async throws {
        _ = try await call("POST", "api/restore", json: ["sealed": try Seal.seal(b.contents, toBox: box)], timeout: 60, as: Restored.self)
    }

    public func relayState() async throws -> RelayState { try await call("GET", "api/relay", as: RelayState.self) }
    public func setRelay(_ url: String) async throws -> RelayState { try await call("PUT", "api/relay", json: ["url": url], as: RelayState.self) }

    public func renameModule(_ name: String) async throws -> ModuleInfo {
        struct Reply: Decodable { public let ok: Bool; public let error: String?; public let info: ModuleInfo? }
        let r = try await call("PUT", "api/info", json: ["name": name], as: Reply.self)
        guard r.ok, let info = r.info else { throw ModuleError.refused(r.error ?? "Refused") }
        return info
    }

    public struct AlertsState: Codable, Equatable {
        public struct Dest: Codable, Equatable, Identifiable { public let id: String; public let name: String; public let env: String; public let started: Bool; public let last_ok: Int; public let last_error: String }
        public struct Recent: Codable, Equatable, Identifiable { public let at: Int; public let kind: String; public let title: String; public let body: String; public var id: String { "\(at)\(kind)" } }
        public let destinations: [Dest]
        public let recent: [Recent]
    }
    public func alerts() async throws -> AlertsState { try await call("GET", "api/alerts", as: AlertsState.self) }
    public func alertsSignUp(_ body: [String: Any]) async throws -> Bool { try await call("PUT", "api/alerts/icloud", json: body, as: OkReply.self).ok }
    public func alertsSignOff(_ id: String) async throws -> Bool { try await call("DELETE", "api/alerts/icloud/\(id)", as: OkReply.self).ok }
    public func alertsTest() async throws -> Bool { try await call("POST", "api/alerts/test", as: OkReply.self).ok }

    /// Home Assistant over MQTT (docs/home-assistant.md). The password is never sent back.
    public struct MqttState: Codable, Equatable {
        public var enabled: Bool
        public var host: String
        public var port: Int
        public var tls: Bool
        public var user: String
        public let has_password: Bool
        public var role: String
        public var zones: [Int]
        public var run_minutes: Int
        public let connected: Bool
        public let error: String
        public let topic: String
    }
    public func mqtt() async throws -> MqttState { try await call("GET", "api/mqtt", as: MqttState.self) }
    public func setMqtt(_ fields: [String: Any]) async throws -> MqttState { try await call("PUT", "api/mqtt", json: fields, as: MqttState.self) }

    /// The watering calendar feed (docs/home-assistant.md): its path and key (user "lawnbreak").
    public struct CalendarInfo: Codable, Equatable { public let user: String; public let key: String; public let path: String }
    public func calendarInfo() async throws -> CalendarInfo { try await call("GET", "api/calendar", as: CalendarInfo.self) }
    public func resetCalendar() async throws -> CalendarInfo { try await call("POST", "api/calendar/reset", as: CalendarInfo.self) }

    public func rules() async throws -> WateringRules { try await call("GET", "api/rules", as: WateringRules.self) }
    public func setRules(_ r: WateringRules) async throws -> WateringRules {
        try await call("PUT", "api/rules", json: ["label": r.label, "days": r.days, "weekdays": r.weekdays, "no_from": r.no_from, "no_to": r.no_to],
                       as: WateringRules.self)
    }

    public func weather() async throws -> WeatherState { try await call("GET", "api/weather", as: WeatherState.self) }
    public func setWeather(_ fields: [String: Any]) async throws -> WeatherState { try await call("PUT", "api/weather", json: fields, as: WeatherState.self) }
    public func smart() async throws -> SmartState { try await call("GET", "api/smart", as: SmartState.self) }
    public func setSmart(_ fields: [String: Any]) async throws -> SmartState { try await call("PUT", "api/smart", json: fields, as: SmartState.self) }
    /// How a zone looks today: "dry", "fine" or "soggy". The zone learns from it.
    public func reportSmart(zone: Int, looks: String) async throws -> SmartReport {
        try await call("POST", "api/smart/report", json: ["zone": zone, "looks": looks], timeout: 30, as: SmartReport.self)
    }
    /// A look at just part of a lawn: only these zones learn from it.
    public func reportSmart(zones: [Int], looks: String) async throws -> SmartReport {
        try await call("POST", "api/smart/report", json: ["zones": zones, "looks": looks], timeout: 30, as: SmartReport.self)
    }
    /// Tomorrow's plan from now, changing nothing.
    public func previewSmart() async throws -> SmartState { try await call("POST", "api/smart/preview", timeout: 30, as: SmartState.self) }
    /// Plans for real and writes each smart program (one must be on).
    /// Feeding: the yard's year and each zone group's plan (asking also starts learning the year).
    public func feeding() async throws -> FeedingState { try await call("GET", "api/feeding", as: FeedingState.self) }
    /// A group's feeding settings: "area_sqft", "clippings", "budget", "bag" ({n, p, k, slow} or NSNull), "from" (renamed).
    public func setFeeding(group: String, _ fields: [String: Any]) async throws -> FeedingState {
        try await call("PUT", "api/feeding", json: fields.merging(["group": group]) { $1 }, as: FeedingState.self)
    }
    /// Log a feeding: pounds weighed out (the module works out the nitrogen from the bag), or "iron".
    public func fed(group: String, lb: Double?, what: String? = nil) async throws -> FeedingState {
        var j: [String: Any] = ["group": group]
        if let lb { j["lb"] = lb }
        if let what { j["what"] = what }
        return try await call("POST", "api/feeding/fed", json: j, as: FeedingState.self)
    }
    public func unfed(group: String, at: Int) async throws -> FeedingState {
        try await call("POST", "api/feeding/unfed", json: ["group": group, "at": at], as: FeedingState.self)
    }
    private typealias Valves = PropertyPlaces
    /// The valve boxes and the controller's own place.
    public func places() async throws -> PropertyPlaces { try await call("GET", "api/valves", as: PropertyPlaces.self) }
    /// Where the controller is; nil takes it off the map. For modules with "place".
    public func setPlace(_ p: ControllerPlace?) async throws -> PropertyPlaces {
        guard let p else { return try await call("DELETE", "api/valves/controller", as: PropertyPlaces.self) }
        var j: [String: Any] = ["lat": p.lat, "lon": p.lon, "note": p.note]
        if let a = p.accuracy_m { j["accuracy_m"] = a }
        if let s = p.source { j["source"] = s }
        return try await call("PUT", "api/valves/controller", json: j, as: PropertyPlaces.self)
    }
    /// Valve boxes: where they're buried. People limited to some zones only get those zones' boxes.
    public func valves() async throws -> [ValveBox] { try await call("GET", "api/valves", as: Valves.self).valves }
    /// Adds a box (id 0) or replaces one; its zones leave any other box.
    public func saveValve(_ b: ValveBox) async throws -> [ValveBox] {
        var j: [String: Any] = ["zones": b.zones, "note": b.note]
        if let lat = b.lat, let lon = b.lon { j["lat"] = lat; j["lon"] = lon }
        if let a = b.accuracy_m { j["accuracy_m"] = a }
        if let s = b.source { j["source"] = s }
        if let p = b.point { j["point"] = p }
        return try await call(b.id > 0 ? "PUT" : "POST", b.id > 0 ? "api/valves/\(b.id)" : "api/valves", json: j, as: Valves.self).valves
    }
    public func removeValve(_ id: Int) async throws -> [ValveBox] { try await call("DELETE", "api/valves/\(id)", as: Valves.self).valves }
    /// A box's photo: JPEG or HEIC, up to `ValveBox.maxPhoto` bytes.
    public func valvePhoto(_ id: Int) async throws -> Data { try await fetch("GET", "api/valves/\(id)/photo", timeout: 20) }
    public func setValvePhoto(_ id: Int, _ image: Data?) async throws -> [ValveBox] {
        try await call(image == nil ? "DELETE" : "PUT", "api/valves/\(id)/photo", json: image, timeout: 30, as: Valves.self).valves
    }
    /// Mowing: each lawn's height and about when it's next due.
    public func mowing() async throws -> MowingState { try await call("GET", "api/mowing", as: MowingState.self) }
    /// "height" (inches, or NSNull for the recommended one), "from" (renamed).
    public func setMowing(group: String, _ fields: [String: Any]) async throws -> MowingState {
        try await call("PUT", "api/mowing", json: fields.merging(["group": group]) { $1 }, as: MowingState.self)
    }
    /// Log a mowing, and how much came off: "tips", "third", "more" or nil.
    public func mowed(group: String, cut: String?) async throws -> MowingState {
        var j: [String: Any] = ["group": group]
        if let cut { j["cut"] = cut }
        return try await call("POST", "api/mowing/mowed", json: j, as: MowingState.self)
    }
    public func unmowed(group: String, at: Int) async throws -> MowingState {
        try await call("POST", "api/mowing/unmowed", json: ["group": group, "at": at], as: MowingState.self)
    }
    public func runSmart() async throws -> SmartState { try await call("POST", "api/smart/run", timeout: 40, as: SmartState.self) }
    /// What it would decide right now (changes nothing).
    public func checkWeather() async throws -> WeatherState { try await call("POST", "api/weather/check", as: WeatherState.self) }

    /// Zone runs over the last `days` days (newest last).
    public func history(days: Int) async throws -> [HistoryRun] { try await call("GET", "api/history/\(days)", as: HistoryReply.self).runs }

    /// A zone's flow rate in litres per minute (0 clears it), for water use.
    public func setFlow(zone: Int, lpm: Double) async throws -> ModuleStatus? {
        try await send("PUT", "api/zones/\(zone)/flow", ["lpm": lpm])
    }

    /// Flags a problem on a zone (shown to every phone); "" clears it.
    public func setNote(zone: Int, _ note: String) async throws -> ModuleStatus? {
        try await send("PUT", "api/zones/\(zone)/note", ["note": note])
    }

    public func rename(zone: Int, to name: String) async throws -> ModuleStatus? {
        try await send("PUT", "api/zones/\(zone)", ["name": name])
    }

    /// Hides a zone that isn't in use (or shows it again), for every phone and the web page.
    public func setHidden(zone: Int, _ hidden: Bool) async throws -> ModuleStatus? {
        try await send("PUT", "api/zones/\(zone)", ["hidden": hidden])
    }

    /// What a zone waters (ZoneKind's raw value); "" clears it.
    public func setKind(zone: Int, _ kind: String) async throws -> ModuleStatus? {
        try await send("PUT", "api/zones/\(zone)", ["kind": kind])
    }

    // MARK: access (firmware/core/auth.hpp)

    public func claimState() async throws -> ClaimState { try await call("GET", "api/claim", as: ClaimState.self) }
    /// `reset`: the owner lost their phone; three dial turns make this phone the owner and remove everyone else.
    public func startClaim(name: String, reset: Bool = false) async throws -> ClaimState {
        var body: [String: Any] = ["key": DeviceKey.publicKeyHex, "name": name]
        if reset { body["reset"] = true }
        return try await call("POST", "api/claim", json: body, as: ClaimState.self)
    }
    /// Reset access at the controller (three turns): everyone removed, unclaimed; the yard's settings kept.
    public func unclaim() async throws -> ClaimState { try await call("POST", "api/web/unclaim", as: ClaimState.self) }
    public func whoami() async throws -> Grant { try await call("GET", "api/whoami", as: Grant.self) }
    public func access() async throws -> AccessList { try await call("GET", "api/grants", as: AccessList.self) }
    public func removeAccess(_ id: String) async throws {
        struct OK: Decodable { public let ok: Bool }
        _ = try await call("DELETE", "api/grants/\(id)", as: OK.self)
    }
    public func createInvite(role: String, zones: [Int], accessDays: Int, label: String) async throws -> CreatedInvite {
        try await call("POST", "api/invites", json: ["role": role, "zones": zones.map(String.init).joined(separator: ","),
                                                    "access_days": accessDays, "label": label], as: CreatedInvite.self)
    }
    /// An API key for an integration (Homebridge, a script): viewer, operator or manager; removed like anyone.
    public func createAPIKey(name: String, role: String, zones: [Int], expiresDays: Int) async throws -> CreatedAPIKey {
        try await call("POST", "api/keys", json: ["name": name, "role": role, "zones": zones.map(String.init).joined(separator: ","),
                                                 "expires_days": expiresDays], as: CreatedAPIKey.self)
    }
    public func cancelInvite(_ id: String) async throws {
        struct OK: Decodable { public let ok: Bool }
        _ = try await call("DELETE", "api/invites/\(id)", as: OK.self)
    }
    public func redeem(secret: String, name: String) async throws -> Redeemed {
        try await call("POST", "api/invites/redeem", json: ["secret": secret, "key": DeviceKey.publicKeyHex, "name": name], as: Redeemed.self)
    }
    /// The module's own web page and its password (docs/api.md, "Web page"). It's the "Web page" member of the
    /// access list, so its role is changed like anyone's.
    public static let webPageID = "7765622d70616765"
    /// GET/PUT /api/clock: keeping the controller's clock right.
    public struct ClockState: Codable, Equatable {
        public let sync: Bool
        public var tz: String?         // the owner's zone by name; "" = the module's own
        public var zone_now: String?   // what the module's clock calls it now ("PST")
        public let controller: String
        public let drift_s: Int?       // module minus controller; positive: the controller is slow
        public let last_set: Int
    }
    public func clock() async throws -> ClockState { try await call("GET", "api/clock", as: ClockState.self) }
    public func setClock(sync: Bool) async throws -> ClockState { try await call("PUT", "api/clock", json: ["sync": sync], as: ClockState.self) }
    public func setClock(tz: String) async throws -> ClockState { try await call("PUT", "api/clock", json: ["tz": tz], as: ClockState.self) }

    // Keep dry (docs/api.md)
    public struct DryNew: Sendable {
        public var label: String, start: Date, end: Date, beforeHours: Int, afterHours: Int, zones: [Int]
        public init(label: String, start: Date, end: Date, beforeHours: Int, afterHours: Int, zones: [Int]) {
            self.label = label; self.start = start; self.end = end; self.beforeHours = beforeHours; self.afterHours = afterHours; self.zones = zones
        }
        public var json: [String: Any] {
            ["label": label, "start": Int(start.timeIntervalSince1970), "end": Int(end.timeIntervalSince1970),
             "before_s": beforeHours * 3600, "after_s": afterHours * 3600, "zones": zones.map(String.init).joined(separator: ",")]
        }
    }
    public func dryEvents() async throws -> [DryEvent] {
        struct R: Decodable { let events: [DryEvent] }
        return try await call("GET", "api/dry", as: R.self).events
    }
    public func dryPreview(_ e: DryNew) async throws -> DryEvent { try await call("POST", "api/dry/preview", json: e.json, as: DryEvent.self) }
    public func addDry(_ e: DryNew) async throws -> DryEvent {
        struct R: Decodable { let event: DryEvent }
        return try await call("POST", "api/dry", json: e.json, as: R.self).event
    }
    public func removeDry(_ id: String) async throws {
        struct OK: Decodable { let ok: Bool }
        _ = try await call("DELETE", "api/dry/\(id)", as: OK.self)
    }

    public struct WebState: Codable, Equatable {
        public let password_set: Bool
        public let claimed: Bool
        public let role: String
        public let min_length: Int
    }
    public func web() async throws -> WebState { try await call("GET", "api/web", as: WebState.self) }
    /// Turns the page's password on, or changes it (every browser is logged out).
    public func setWeb(password: String, role: String) async throws {
        struct OK: Decodable { public let ok: Bool }
        _ = try await call("PUT", "api/web", json: ["password": password, "role": role], as: OK.self)
    }
    public func disableWeb() async throws {
        struct OK: Decodable { public let ok: Bool }
        _ = try await call("DELETE", "api/web", as: OK.self)
    }
    public func setRole(_ id: String, role: String) async throws {
        struct OK: Decodable { public let ok: Bool }
        _ = try await call("PUT", "api/grants/\(id)", json: ["role": role], as: OK.self)
    }
    public func activity() async throws -> [ActivityEntry] { try await call("GET", "api/activity", as: ActivityReply.self).activity }

    public init(base: URL, tunnel: RelayTunnel? = nil) {
        self.base = base
        self.tunnel = tunnel
    }
}
