import Foundation

/// What setting up a new module needs from it, over its own Wi-Fi (ModuleAPI) or Bluetooth (firmware/core/ble_setup.hpp).
public protocol SetupLink {
    func info() async throws -> ModuleInfo
    func wifi() async throws -> WifiState
    func wifiScan() async throws -> [WifiNetwork]
    func joinWifi(ssid: String, password: String, box: String) async throws -> WifiJoining
    func setZone(_ tz: String) async throws
    func wifiDone() async throws
}

extension ModuleAPI: SetupLink {
    public func setZone(_ tz: String) async throws { _ = try await setClock(tz: tz) }
}

/// Requests and replies over Bluetooth, cut to fit its packets: each piece starts with 1 = the first, 2 = the last, 3 = both.
public struct BluetoothMessage {
    private var data = Data()
    private var open = false
    public init() {}

    public static func request(_ method: String, _ path: String, json: [String: Any]?) throws -> Data {
        try Data("\(method) \(path)\n\n".utf8) + (json.map { try JSONSerialization.data(withJSONObject: $0) } ?? Data())
    }

    public static func pieces(_ message: Data, max: Int) -> [Data] {
        let bytes = [UInt8](message), step = Swift.max(1, max - 1)
        return stride(from: 0, to: Swift.max(1, bytes.count), by: step).map { at in
            let end = min(at + step, bytes.count)
            return Data([(at == 0 ? 1 : 0) | (end >= bytes.count ? 2 : 0)] + bytes[at..<end])
        }
    }

    /// Adds a piece; the whole message once its last one is in.
    public mutating func add(_ piece: Data) -> Data? {
        guard let flags = piece.first else { return nil }
        if flags & 1 != 0 { data = Data(); open = true }
        guard open, data.count < 65_536 else { return nil }
        data.append(piece.dropFirst())
        guard flags & 2 != 0 else { return nil }
        open = false
        return data
    }

    /// The body of "200\n...", or the module's own words for why not.
    public static func body(_ reply: Data) throws -> Data {
        guard let nl = reply.firstIndex(of: 10), let status = Int(String(decoding: reply[..<nl], as: UTF8.self)) else { throw ModuleError.badReply }
        let body = Data(reply[reply.index(after: nl)...])
        guard status == 200 else {
            struct Refusal: Decodable { let error: String }
            throw ModuleError.refused((try? JSONDecoder().decode(Refusal.self, from: body))?.error ?? "That didn't work (\(status)).")
        }
        return body
    }
}
