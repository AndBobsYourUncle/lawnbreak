import CoreBluetooth
import LawnbreakKit
import SwiftUI

/// New modules nearby, over Bluetooth: finds them, connects to one, and passes setup requests to it
/// (firmware/platform/esp32/main/ble.cpp). A module only answers while it's waiting to be set up.
@MainActor @Observable final class BluetoothSetup: NSObject, SetupLink {
    struct Nearby: Identifiable, Equatable { let id: UUID; let name: String }
    enum Radio { case starting, on, off, refused }
    private(set) var radio = Radio.starting
    private(set) var nearby: [Nearby] = []

    private static let service = CBUUID(string: "8F1E0A10-6A3C-4D0B-9B1E-4C4252454B01")
    private static let ask = CBUUID(string: "8F1E0A10-6A3C-4D0B-9B1E-4C4252454B02")
    private static let reply = CBUUID(string: "8F1E0A10-6A3C-4D0B-9B1E-4C4252454B03")

    @ObservationIgnored private var central: CBCentralManager?
    @ObservationIgnored private var seen: [UUID: CBPeripheral] = [:]
    @ObservationIgnored private var fresh: Set<UUID> = []   // seen since the search last started over
    @ObservationIgnored private var module: CBPeripheral?
    @ObservationIgnored private var askChar: CBCharacteristic?
    @ObservationIgnored private var outgoing: [Data] = []
    @ObservationIgnored private var incoming = BluetoothMessage()
    @ObservationIgnored private var waiting: CheckedContinuation<Data, Error>?   // connecting, or one request's reply
    @ObservationIgnored private var turn = 0

    /// Allowed already: looking won't bring up iOS's question.
    static var allowed: Bool { CBManager.authorization == .allowedAlways }

    /// A screen listing what's nearby is showing: closing setup on top of it goes back to looking.
    @ObservationIgnored var listing = false { didSet { if listing { start() } } }

    /// Asks for Bluetooth the first time.
    func start() {
        #if DEBUG
        if let n = UserDefaults.standard.string(forKey: "debugNearby") { nearby = [Nearby(id: UUID(), name: n)]; return }   // screenshots
        #endif
        if central == nil { central = CBCentralManager(delegate: self, queue: .main) } else { look() }
    }

    func stop() {
        central?.stopScan()
        if let module { central?.cancelPeripheralConnection(module) }
        module = nil
        askChar = nil
        finish(.failure(ModuleError.refused("Stopped.")))
        guard listing else { nearby = []; return }
        fresh = []
        start()
        Task {   // the list stays up meanwhile, so it doesn't flash; whatever isn't found again goes
            try? await Task.sleep(for: .seconds(6))
            if module == nil, listing { nearby.removeAll { !fresh.contains($0.id) } }
        }
    }

    func connect(_ n: Nearby) async throws {
        guard let central, let p = seen[n.id] else { throw ModuleError.refused("It's gone out of range.") }
        central.stopScan()
        module = p
        p.delegate = self
        do { _ = try await wait(15, "\(n.name) didn't answer. Move closer and try again.") { central.connect(p) } } catch {
            central.cancelPeripheralConnection(p)
            module = nil
            look()
            throw error
        }
    }

    // MARK: requests, one at a time

    func info() async throws -> ModuleInfo { try await call("GET", "/api/info") }
    func wifi() async throws -> WifiState { try await call("GET", "/api/wifi") }
    func wifiScan() async throws -> [WifiNetwork] { (try await call("GET", "/api/wifi/scan") as WifiScan).networks }
    func joinWifi(ssid: String, password: String, box: String) async throws -> WifiJoining {
        try await call("PUT", "/api/wifi", ["ssid": ssid, "sealed": try Seal.seal(password, toBox: box)])
    }
    func setZone(_ tz: String) async throws { _ = try await send("PUT", "/api/clock", ["tz": tz]) }
    func wifiDone() async throws { _ = try await send("POST", "/api/wifi/done", [:]) }

    private func call<T: Decodable>(_ method: String, _ path: String, _ json: [String: Any]? = nil) async throws -> T {
        guard let v = try? JSONDecoder().decode(T.self, from: try await send(method, path, json)) else { throw ModuleError.badReply }
        return v
    }

    private func send(_ method: String, _ path: String, _ json: [String: Any]?) async throws -> Data {
        guard let module, askChar != nil else { throw ModuleError.refused("The Bluetooth connection dropped.") }
        let message = try BluetoothMessage.request(method, path, json: json)
        incoming = BluetoothMessage()
        let whole = try await wait(25, "The module didn't answer.") {
            outgoing = BluetoothMessage.pieces(message, max: min(module.maximumWriteValueLength(for: .withoutResponse), 509))
            next()
        }
        return try BluetoothMessage.body(whole)
    }

    private func next() {
        guard let module, let askChar, !outgoing.isEmpty else { return }
        module.writeValue(outgoing.removeFirst(), for: askChar, type: .withResponse)
    }

    private func wait(_ seconds: Double, _ late: String, _ begin: () -> Void) async throws -> Data {
        guard waiting == nil else { throw ModuleError.refused("Still busy with the last request.") }
        turn += 1
        let mine = turn
        return try await withCheckedThrowingContinuation { c in
            waiting = c
            begin()
            Task {
                try? await Task.sleep(for: .seconds(seconds))
                if turn == mine { finish(.failure(ModuleError.refused(late))) }
            }
        }
    }

    private func finish(_ r: Result<Data, Error>) {
        outgoing = []
        guard let c = waiting else { return }
        waiting = nil
        c.resume(with: r)
    }

    private func look() {
        guard let central, central.state == .poweredOn, module == nil else { return }
        central.scanForPeripherals(withServices: [Self.service])
    }
}

/// In Fleet: new modules waiting to be set up. Only looks if Bluetooth is allowed already.
struct NearbyCard: View {
    @State private var bluetooth = BluetoothSetup()
    @State private var picked: BluetoothSetup.Nearby?
    var body: some View {
        VStack(spacing: 10) {   // always here, so its sheet outlives the card
            ForEach(bluetooth.nearby) { n in
                Card {
                    HStack {
                        VStack(alignment: .leading, spacing: 1) {
                            Text(n.name).font(.lbCardTitle)
                            Text("New module nearby").font(.lbCaption).foregroundStyle(.secondary)
                        }
                        Spacer()
                        Button("Set up") { picked = n }.sproutButton().controlSize(.small)
                    }
                }
            }
        }
        .onAppear { if BluetoothSetup.allowed { bluetooth.listing = true } }
        .onDisappear { bluetooth.listing = false; if picked == nil { bluetooth.stop() } }
        .sheet(item: $picked) { n in
            NavigationStack { ModuleSetupView(picked: n, bluetooth: bluetooth) }
        }
    }
}

// The manager runs on the main queue.
extension BluetoothSetup: @preconcurrency CBCentralManagerDelegate, @preconcurrency CBPeripheralDelegate {
    func centralManagerDidUpdateState(_ c: CBCentralManager) {
        switch c.state {
        case .poweredOn: radio = .on; look()
        case .unauthorized: radio = .refused
        case .unknown, .resetting: radio = .starting
        default: radio = .off
        }
    }

    func centralManager(_ c: CBCentralManager, didDiscover p: CBPeripheral, advertisementData: [String: Any], rssi: NSNumber) {
        let name = advertisementData[CBAdvertisementDataLocalNameKey] as? String ?? p.name ?? "Lawnbreak"
        seen[p.identifier] = p
        fresh.insert(p.identifier)
        let n = Nearby(id: p.identifier, name: name.replacingOccurrences(of: "-", with: " "))
        if let i = nearby.firstIndex(where: { $0.id == n.id }) { if nearby[i] != n { nearby[i] = n } } else { nearby.append(n) }
    }

    func centralManager(_ c: CBCentralManager, didConnect p: CBPeripheral) { p.discoverServices([Self.service]) }
    func centralManager(_ c: CBCentralManager, didFailToConnect p: CBPeripheral, error: Error?) {
        finish(.failure(error ?? ModuleError.refused("Couldn't connect to it.")))
    }
    func centralManager(_ c: CBCentralManager, didDisconnectPeripheral p: CBPeripheral, error: Error?) {
        guard p == module else { return }
        module = nil
        askChar = nil
        finish(.failure(ModuleError.refused("The Bluetooth connection dropped.")))
    }

    func peripheral(_ p: CBPeripheral, didDiscoverServices error: Error?) {
        guard let s = p.services?.first(where: { $0.uuid == Self.service }) else { finish(.failure(error ?? ModuleError.badReply)); return }
        p.discoverCharacteristics([Self.ask, Self.reply], for: s)
    }
    func peripheral(_ p: CBPeripheral, didDiscoverCharacteristicsFor s: CBService, error: Error?) {
        guard let a = s.characteristics?.first(where: { $0.uuid == Self.ask }), let r = s.characteristics?.first(where: { $0.uuid == Self.reply }) else {
            finish(.failure(error ?? ModuleError.badReply))
            return
        }
        askChar = a
        p.setNotifyValue(true, for: r)
    }
    func peripheral(_ p: CBPeripheral, didUpdateNotificationStateFor c: CBCharacteristic, error: Error?) {
        if let error { finish(.failure(error)) } else { finish(.success(Data())) }   // connected, and ready for requests
    }
    func peripheral(_ p: CBPeripheral, didWriteValueFor c: CBCharacteristic, error: Error?) {
        if let error { finish(.failure(error)) } else { next() }
    }
    func peripheral(_ p: CBPeripheral, didUpdateValueFor c: CBCharacteristic, error: Error?) {
        if let v = c.value, let whole = incoming.add(v) { finish(.success(whole)) }
    }
}
