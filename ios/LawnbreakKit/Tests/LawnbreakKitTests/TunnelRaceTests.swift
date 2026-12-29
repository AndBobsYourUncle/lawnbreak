import Foundation
import XCTest
@testable import LawnbreakKit

/// Two callers opening the same tunnel at once (the live stream and a screen loading something) must share one
/// connection. They used to make two, cross their keys, and the stream waited forever on "Reconnecting…".
/// Needs a relay and a simulated controller dialling it:
///   relay:  PORT=8799 node relay/src/node.js
///   sim:    LB_SIM_RELAY=ws://127.0.0.1:8799 firmware/build/rbmod-sim 8199 sim-tunnel
///   LB_TUNNEL_TEST=1 swift test --filter TunnelRaceTests
final class TunnelRaceTests: XCTestCase {
    func testConcurrentOpenSharesOneConnection() async throws {
        try XCTSkipUnless(ProcessInfo.processInfo.environment["LB_TUNNEL_TEST"] != nil, "needs a local relay and sim")
        let (d, _) = try await URLSession.shared.data(from: URL(string: "http://127.0.0.1:8199/api/info")!)
        let info = try JSONSerialization.jsonObject(with: d) as! [String: Any]
        let box = Data(hexString: info["box"] as! String)!
        for round in 0..<10 {
            let t = RelayTunnel(relay: URL(string: "ws://127.0.0.1:8799")!, moduleID: "sim-tunnel", box: box)
            let gotEvent = Flag(), gotReply = Flag()
            let first = Task { for try await _ in try await t.events(headers: [:]) { await gotEvent.set(); return } }
            let other = Task { if (try? await t.request(method: "GET", path: "/api/info", body: nil, headers: [:]))?.0 == 200 { await gotReply.set() } }
            for _ in 0..<100 {
                let a = await gotEvent.on, b = await gotReply.on
                if a && b { break }
                try await Task.sleep(for: .milliseconds(100))
            }
            let ev = await gotEvent.on, rep = await gotReply.on
            first.cancel(); other.cancel()
            await t.close()
            XCTAssertTrue(ev, "round \(round): the live stream never got its first status")
            XCTAssertTrue(rep, "round \(round): the request never got its answer")
            if !(ev && rep) { break }
        }
    }

    /// The biggest photo the module keeps goes both ways through the relay, whatever its bytes (0xFF is "/" in base64).
    func testBiggestValvePhotoFitsTheRelay() async throws {
        try XCTSkipUnless(ProcessInfo.processInfo.environment["LB_TUNNEL_TEST"] != nil, "needs a local relay and sim")
        let (d, _) = try await URLSession.shared.data(from: URL(string: "http://127.0.0.1:8199/api/info")!)
        let info = try JSONSerialization.jsonObject(with: d) as! [String: Any]
        let t = RelayTunnel(relay: URL(string: "ws://127.0.0.1:8799")!, moduleID: "sim-tunnel", box: Data(hexString: info["box"] as! String)!)
        let api = ModuleAPI(base: URL(string: "http://127.0.0.1:1")!, tunnel: t)   // nothing answers there: only the tunnel can
        let boxes = try await api.saveValve(ValveBox(id: 0, zones: [1], lat: nil, lon: nil, accuracy_m: nil, note: "Test", at: 0))
        let photo = Data([0xFF, 0xD8, 0xFF]) + Data(repeating: 0xFF, count: ValveBox.maxPhoto - 3)
        let saved = try await api.setValvePhoto(boxes[0].id, photo)
        XCTAssertNotNil(saved[0].photo)
        let back = try await api.valvePhoto(boxes[0].id)
        XCTAssertEqual(back, photo)
        await t.close()
    }
}

private actor Flag {
    var on = false
    func set() { on = true }
}
