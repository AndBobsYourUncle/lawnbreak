import CryptoKit
import Foundation

/// The phone side of the encrypted tunnel through a relay (firmware/core/tunnel.hpp, docs/relay.md).
/// The relay only ever sees ciphertext: the session key comes from a key exchange with the module's own
/// key (`box`), which this phone learned on the home network or from an invite. Requests inside are the
/// same signed requests as at home, so access rules are identical.
public actor RelayTunnel {
    public enum TunnelError: LocalizedError {
        case offline, handshake, closed
        public var errorDescription: String? {
            switch self {
            case .offline: return "The controller isn't connected to its relay right now."
            case .handshake: return "Couldn't verify the controller through the relay."
            case .closed: return "The remote connection closed."
            }
        }
    }

    private let relay: URL
    private let moduleID: String
    private let box: Data
    private var ws: URLSessionWebSocketTask?
    private var c2m: SymmetricKey?
    private var m2c: SymmetricKey?
    private var nIn: UInt64 = 0
    private var nOut: UInt64 = 0
    private var nextID = 1
    private var waiting: [Int: CheckedContinuation<(Int, Data), Error>] = [:]
    private var streams: [Int: AsyncThrowingStream<Data, Error>.Continuation] = [:]
    private var reader: Task<Void, Never>?
    private static let session = URLSession(configuration: .default)

    public init(relay: URL, moduleID: String, box: Data) {
        self.relay = relay
        self.moduleID = moduleID
        self.box = box
    }

    public var isOpen: Bool { c2m != nil }

    public func connect() async throws {
        if c2m != nil { return }
        // One connection, however many callers ask at once (the live stream and a screen loading something, say).
        // The actor lets a second caller in while the first waits on the relay; each used to dial its own socket,
        // and they crossed: the stream's request went down one socket sealed with the other's keys, the module
        // couldn't read it, and the app sat on "Reconnecting…" until it was sent to the background.
        if let opening { return try await opening.value }
        let t = Task { try await self.open() }
        opening = t
        defer { opening = nil }
        try await t.value
    }
    private var opening: Task<Void, Error>?

    private func open() async throws {
        let url = relay.appendingPathComponent("c").appendingPathComponent(moduleID)
        let task = Self.session.webSocketTask(with: url)
        task.resume()
        ws = task
        // A relay that holds on to a module connection that has died passes our hello into the void and nothing comes
        // back: without a limit this waited forever, on "Connecting…". Give up and let the caller dial again.
        let limit = Task { try await Task.sleep(for: .seconds(8)); task.cancel(with: .goingAway, reason: nil) }
        defer { limit.cancel() }
        // handshake: e_pub -> f_pub + confirmation
        let e = P256.KeyAgreement.PrivateKey()
        let ePub = e.publicKey.rawRepresentation
        do {
            try await task.send(.data(Data([0x01]) + ePub))
        } catch { throw TunnelError.offline }
        guard case .data(let hs)? = try? await task.receive(), hs.count == 1 + 64 + 9 + 16, hs.first == 0x02,
              let S = try? P256.KeyAgreement.PublicKey(rawRepresentation: box) else { close(); throw TunnelError.offline }
        let fPub = hs.subdata(in: 1..<65)
        guard let F = try? P256.KeyAgreement.PublicKey(rawRepresentation: fPub),
              let ss1 = try? e.sharedSecretFromKeyAgreement(with: S),
              let ss2 = try? e.sharedSecretFromKeyAgreement(with: F) else { close(); throw TunnelError.handshake }
        let ikm = ss1.withUnsafeBytes { Data($0) } + ss2.withUnsafeBytes { Data($0) }
        let okm = HKDF<SHA256>.deriveKey(inputKeyMaterial: SymmetricKey(data: ikm), salt: Data(),
                                         info: Data("lawnbreak tunnel v1".utf8) + ePub + fPub + box, outputByteCount: 64)
        let raw = okm.withUnsafeBytes { Data($0) }
        let kc = SymmetricKey(data: raw.prefix(32)), km = SymmetricKey(data: raw.suffix(32))
        guard let confirm = try? Self.open(hs.subdata(in: 65..<hs.count), key: km, counter: 0),
              confirm == Data("lawnbreak".utf8) else { close(); throw TunnelError.handshake }   // not the module we paired with
        c2m = kc
        m2c = km
        nIn = 1
        nOut = 0
        reader = Task { await self.readLoop() }
    }

    /// One signed request through the tunnel; returns (HTTP status, body).
    public func request(method: String, path: String, body: Data?, headers: [String: String]) async throws -> (Int, Data) {
        try await connect()
        let id = nextID
        nextID += 1
        return try await withCheckedThrowingContinuation { cont in
            waiting[id] = cont
            Task { do { try await self.send(self.envelope(id: id, method: method, path: path, body: body, headers: headers)) }
                   catch { self.fail(id, error) } }
        }
    }

    /// The live status stream through the tunnel: yields each status JSON as it changes.
    public func events(headers: [String: String]) async throws -> AsyncThrowingStream<Data, Error> {
        try await connect()
        let id = nextID
        nextID += 1
        let (stream, cont) = AsyncThrowingStream<Data, Error>.makeStream()
        streams[id] = cont
        cont.onTermination = { _ in Task { await self.cancel(id) } }
        try await send(envelope(id: id, method: "GET", path: "/api/events", body: nil, headers: headers))
        return stream
    }

    public func close() {
        ws?.cancel(with: .normalClosure, reason: nil)
        ws = nil
        c2m = nil
        m2c = nil
        reader?.cancel()
        for (_, c) in waiting { c.resume(throwing: TunnelError.closed) }
        waiting = [:]
        for (_, s) in streams { s.finish(throwing: TunnelError.closed) }
        streams = [:]
    }

    // MARK: internals

    private func envelope(id: Int, method: String, path: String, body: Data?, headers: [String: String]) throws -> Data {
        var h: [String: String] = [:]
        for (k, v) in headers { h[k.lowercased()] = v }
        return try JSONSerialization.data(withJSONObject: ["id": id, "m": method, "p": path, "h": h,
                                                           "b": (body ?? Data()).base64EncodedString()],
                                              options: .withoutEscapingSlashes)   // a 40 KB photo has to fit the relay's 64 KB frame
    }

    private func cancel(_ id: Int) async {
        guard streams.removeValue(forKey: id) != nil else { return }
        try? await send(JSONSerialization.data(withJSONObject: ["id": id, "cancel": true]))
    }

    private func fail(_ id: Int, _ error: Error) {
        waiting.removeValue(forKey: id)?.resume(throwing: error)
    }

    private func send(_ plain: Data) async throws {
        guard let key = c2m, let ws else { throw TunnelError.closed }
        let sealed = try Self.seal(plain, key: key, counter: nOut)
        nOut += 1
        try await ws.send(.data(Data([0x03]) + sealed))
    }

    private func readLoop() async {
        while let ws, !Task.isCancelled {
            guard case .data(let f)? = try? await ws.receive(), f.first == 0x03, let key = m2c,
                  let plain = try? Self.open(f.dropFirst(), key: key, counter: nIn) else { close(); return }
            nIn += 1
            guard let obj = try? JSONSerialization.jsonObject(with: plain) as? [String: Any], let id = obj["id"] as? Int else { continue }
            if let ev = obj["ev"] as? String {
                streams[id]?.yield(Data(ev.utf8))
            } else if let s = obj["s"] as? Int {
                let body = (obj["b"] as? String).flatMap { Data(base64Encoded: $0) } ?? Data()
                if let c = waiting.removeValue(forKey: id) {
                    c.resume(returning: (s, body))
                } else if s != 200, let st = streams.removeValue(forKey: id) {
                    st.finish(throwing: s == 401 || s == 403 ? ModuleError.noAccess("\(Device.This) has no access to this controller.") : TunnelError.closed)
                }
            }
        }
    }

    private static func nonce(_ n: UInt64) -> ChaChaPoly.Nonce {
        var d = Data(count: 4)
        withUnsafeBytes(of: n.littleEndian) { d.append(contentsOf: $0) }
        return try! ChaChaPoly.Nonce(data: d)
    }

    private static func seal(_ plain: Data, key: SymmetricKey, counter: UInt64) throws -> Data {
        let box = try ChaChaPoly.seal(plain, using: key, nonce: nonce(counter), authenticating: Data())
        return box.ciphertext + box.tag
    }

    private static func open<D: DataProtocol>(_ sealed: D, key: SymmetricKey, counter: UInt64) throws -> Data {
        let d = Data(sealed)
        guard d.count >= 16 else { throw TunnelError.closed }
        let box = try ChaChaPoly.SealedBox(nonce: nonce(counter), ciphertext: d.prefix(d.count - 16), tag: d.suffix(16))
        return try ChaChaPoly.open(box, using: key, authenticating: Data())
    }
}
