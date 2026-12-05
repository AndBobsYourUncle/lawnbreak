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
}

private actor Flag {
    var on = false
    func set() { on = true }
}
