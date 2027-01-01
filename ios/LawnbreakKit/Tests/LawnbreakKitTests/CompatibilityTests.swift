import Foundation
import XCTest
@testable import LawnbreakKit

/// App/firmware compatibility (docs/versions.md). The saved files are in firmware/test/fixtures:
/// firmware-<version>/ holds each released firmware's replies, app-<version>.tsv each released app's requests.
private let fixtures = URL(fileURLWithPath: #filePath).deletingLastPathComponent()
    .appendingPathComponent("../../../../firmware/test/fixtures").standardizedFileURL

/// This app reads every released firmware's replies.
final class FirmwareRepliesTests: XCTestCase {
    func testEveryReleasedFirmwareDecodes() throws {
        struct Dry: Decodable { let events: [DryEvent] }
        struct Valves: Decodable { let valves: [ValveBox] }
        let types: [String: Decodable.Type] = [
            "info": ModuleInfo.self, "status": ModuleStatus.self, "programs": ProgramsReply.self, "wifi": WifiState.self,
            "wifi-scan": WifiScan.self, "relay": RelayState.self, "alerts": ModuleAPI.AlertsState.self,
            "mqtt": ModuleAPI.MqttState.self, "calendar": ModuleAPI.CalendarInfo.self, "rules": WateringRules.self,
            "weather": WeatherState.self, "history": HistoryReply.self, "claim": ClaimState.self, "whoami": Grant.self,
            "grants": AccessList.self, "clock": ModuleAPI.ClockState.self, "dry": Dry.self, "web": ModuleAPI.WebState.self,
            "activity": ActivityReply.self, "update": UpdateState.self,
            "smart": SmartState.self, "feeding": FeedingState.self, "mowing": MowingState.self, "valves": Valves.self,
        ]
        let sets = try FileManager.default.contentsOfDirectory(atPath: fixtures.path).filter { $0.hasPrefix("firmware-") }
        XCTAssertFalse(sets.isEmpty, "no saved firmware replies in \(fixtures.path)")
        for set in sets {
            for file in try FileManager.default.contentsOfDirectory(atPath: fixtures.appendingPathComponent(set).path) where file.hasSuffix(".json") {
                let name = String(file.dropLast(5))
                guard let type = types[name] else { XCTFail("\(set)/\(file): no type to read it with"); continue }
                let data = try Data(contentsOf: fixtures.appendingPathComponent(set).appendingPathComponent(file))
                XCTAssertNoThrow(try JSONDecoder().decode(type, from: data), "\(set)/\(file)")
            }
        }
    }

    func testFeatures() throws {
        let old = try JSONDecoder().decode(ModuleInfo.self, from: Data(#"{"api":1,"name":"x","version":"0.1.1+cf7ef72","updates":true}"#.utf8))
        XCTAssertTrue(old.supports("updates"))
        XCTAssertFalse(old.supports("release"), "before the list, anything but updates is found out by trying")
        let new = try JSONDecoder().decode(ModuleInfo.self, from: Data(#"{"api":1,"name":"x","updates":true,"features":["updates","release"]}"#.utf8))
        XCTAssertTrue(new.supports("release"))
        XCTAssertFalse(new.supports("something-later"))
    }
}

/// Records every request this app's ModuleAPI sends, for the firmware to replay forever (firmware/test/compat.hpp).
/// At each app release: LB_RECORD_APP=<version> swift test --filter AppRequestsTests
final class AppRequestsTests: XCTestCase {
    final class Recorder: URLProtocol {
        nonisolated(unsafe) static var seen: [(method: String, path: String, body: Data)] = []
        override class func canInit(with request: URLRequest) -> Bool { true }
        override class func canonicalRequest(for request: URLRequest) -> URLRequest { request }
        override func startLoading() {
            var body = request.httpBody ?? Data()
            if body.isEmpty, let s = request.httpBodyStream {
                s.open(); defer { s.close() }
                var buf = [UInt8](repeating: 0, count: 4096)
                while s.hasBytesAvailable { let n = s.read(&buf, maxLength: buf.count); if n <= 0 { break }; body.append(buf, count: n) }
            }
            Recorder.seen.append((request.httpMethod ?? "GET", request.url?.path ?? "", body))
            let resp = HTTPURLResponse(url: request.url!, statusCode: 200, httpVersion: nil, headerFields: ["Content-Type": "application/json"])!
            client?.urlProtocol(self, didReceive: resp, cacheStoragePolicy: .notAllowed)
            client?.urlProtocol(self, didLoad: Data(#"{"ok":true}"#.utf8))
            client?.urlProtocolDidFinishLoading(self)
        }
        override func stopLoading() {}
    }

    /// One call of each kind the app makes, with ordinary values; the owner's own last (it gives the module up).
    private func everyCall(_ api: ModuleAPI, newerThan10: Bool, newerThan101: Bool) async {
        let box = P256BoxForTests.hex
        _ = try? await api.status(); _ = try? await api.info(); _ = try? await api.programs()
        _ = try? await api.runZone(3, minutes: 5); _ = try? await api.advance(); _ = try? await api.stop()
        _ = try? await api.runProgram("A"); _ = try? await api.rainDelay(days: 2); _ = try? await api.rainDelay(days: 0)
        _ = try? await api.refreshPrograms()
        // a program as the module sends it (the saved 0.1.1 replies), written back as the app does
        if let data = try? Data(contentsOf: fixtures.appendingPathComponent("firmware-0.1.1/programs.json")),
           let prog = (try? JSONDecoder().decode(ProgramsReply.self, from: data))?.programs.first {
            _ = try? await api.save(prog)
        } else { XCTFail("no saved program to write back") }
        _ = try? await api.pause("A", note: "Away"); _ = try? await api.resume("A")
        _ = try? await api.setOrder(["A", "B"]); _ = try? await api.setOrder([])
        _ = try? await api.setProgramMeta("A", tag: "Lawn", applied: "lawn-1", name: "Front lawn")
        _ = try? await api.wifi(); _ = try? await api.wifiScan()
        _ = try? await api.joinWifi(ssid: "Home", password: "not-a-real-password", box: box)
        _ = try? await api.relayState(); _ = try? await api.setRelay("")
        _ = try? await api.renameModule("Cabin")
        _ = try? await api.alerts()
        _ = try? await api.alertsSignUp(["dest": "0123456789abcdef", "container": "iCloud.example", "env": "development", "api_token": "t",
                                         "web_token": "w", "name": "iPhone", "phone": "0123456789abcdef", "alert_pub": p256Generator, "started": true])
        _ = try? await api.alertsTest(); _ = try? await api.alertsSignOff("0123456789abcdef")
        _ = try? await api.mqtt()
        _ = try? await api.setMqtt(["enabled": false, "host": "homeassistant.local", "port": 1883, "tls": false, "user": "lawnbreak"])
        _ = try? await api.calendarInfo(); _ = try? await api.resetCalendar()
        _ = try? await api.rules(); _ = try? await api.setRules(WateringRules(label: "Odd days", days: "odd"))
        _ = try? await api.weather()
        _ = try? await api.setWeather(["lat": 37.4, "lon": -122.1, "rain_mm": 6.0, "freeze_c": 2.0, "wind_kmh": 0.0, "enabled": false])
        _ = try? await api.history(days: 7)
        _ = try? await api.setFlow(zone: 1, lpm: 12.5); _ = try? await api.setNote(zone: 1, "Leak at the head"); _ = try? await api.setNote(zone: 1, "")
        _ = try? await api.rename(zone: 1, to: "Front lawn"); _ = try? await api.setHidden(zone: 13, true); _ = try? await api.setHidden(zone: 13, false)
        _ = try? await api.setKind(zone: 1, "lawn")
        _ = try? await api.clock(); _ = try? await api.setClock(sync: true); _ = try? await api.setClock(tz: "America/Los_Angeles")
        let start = Date(timeIntervalSince1970: 1795736400)
        let dry = ModuleAPI.DryNew(label: "Party", start: start, end: start.addingTimeInterval(4 * 3600), beforeHours: 12, afterHours: 1, zones: [])
        _ = try? await api.dryEvents(); _ = try? await api.dryPreview(dry); _ = try? await api.addDry(dry); _ = try? await api.removeDry("00000000")
        _ = try? await api.claimState(); _ = try? await api.whoami(); _ = try? await api.access()
        _ = try? await api.createInvite(role: "operator", zones: [1, 2], accessDays: 30, label: "Gardener")
        _ = try? await api.createAPIKey(name: "Home Assistant", role: "operator", zones: [], expiresDays: 365)
        _ = try? await api.cancelInvite("00000000"); _ = try? await api.setRole("0000000000000000", role: "viewer")
        _ = try? await api.removeAccess("0000000000000000")
        _ = try? await api.redeem(secret: String(repeating: "0", count: 32), name: "Gardener")
        _ = try? await api.web(); _ = try? await api.setWeb(password: "a-long-password", role: "viewer"); _ = try? await api.disableWeb()
        _ = try? await api.activity()
        if newerThan10 {
            _ = try? await api.updateState(); _ = try? await api.checkUpdate(); _ = try? await api.installRelease()
        }
        if newerThan101 { await newIn11(api, box: box) }
        _ = try? await api.startClaim(name: "Owner")
        _ = try? await api.unclaim()
    }

    /// What app 1.1 added: smart watering, feeding, mowing, valve boxes, backups and setup over Bluetooth.
    private func newIn11(_ api: ModuleAPI, box: String) async {
        _ = try? await api.wifiDone()
        _ = try? await api.setGroup(zone: 1, "Back lawn")
        _ = try? await api.smart()
        _ = try? await api.setSmart(["check_ins": true, "zones": [
            ["zone": 1, "group": "Back lawn", "heads": "rotor", "rate_in_hr": 0.5, "plant": "tall_fescue", "soil": "sand", "slope": 8, "sun": "full"],
            ["zone": 2, "group": "Back lawn", "heads": "spray", "rate_in_hr": 1.5, "plant": "tall_fescue", "soil": "sand", "sun": "part"]]])
        _ = try? await api.setSmart(["zones": [["zone": 3, "group": "Strip", "plant": "tall_fescue"]]])   // just a group
        _ = try? await api.setSmart(["zones": [["zone": 3, "group": ""]]])
        _ = try? await api.setProgramSmart("D", ["on": true, "groups": ["Back lawn"], "win_from": 0, "win_to": 480])
        _ = try? await api.reportSmart(zone: 1, looks: "dry"); _ = try? await api.reportSmart(zones: [2], looks: "fine")
        _ = try? await api.previewSmart(); _ = try? await api.runSmart()
        _ = try? await api.setProgramSmart("D", ["on": false])
        _ = try? await api.removeZone(1, fromProgram: "A")
        let at = 1795650000
        _ = try? await api.feeding()
        _ = try? await api.setFeeding(group: "Back lawn", ["area_sqft": 2000, "clippings": true, "budget": 0, "bag": ["n": 16, "p": 0, "k": 8, "slow": 50]])
        _ = try? await api.fed(group: "Back lawn", lb: 9.5); _ = try? await api.fed(group: "Back lawn", lb: nil, what: "iron")
        _ = try? await api.unfed(group: "Back lawn", at: at)
        _ = try? await api.mowing()
        _ = try? await api.setMowing(group: "Back lawn", ["height": 3.5]); _ = try? await api.setMowing(group: "Back lawn", ["height": NSNull()])
        _ = try? await api.mowed(group: "Back lawn", cut: "third"); _ = try? await api.mowed(group: "Back lawn", cut: nil)
        _ = try? await api.unmowed(group: "Back lawn", at: at)
        _ = try? await api.valves()
        _ = try? await api.setPlace(ControllerPlace(lat: 37.4, lon: -122.1, accuracy_m: 4, source: "phone", note: "Garage"))
        _ = try? await api.setPlace(nil)
        _ = try? await api.saveValve(ValveBox(id: 0, zones: [1, 2], lat: 37.4, lon: -122.1, accuracy_m: 4, source: "survey", point: "V1", note: "By the gate", at: 0))
        _ = try? await api.saveValve(ValveBox(id: 1, zones: [1], lat: 37.4, lon: -122.1, accuracy_m: nil, source: "map", note: "Under the hose", at: 0))
        _ = try? await api.setValvePhoto(1, Data([0xFF, 0xD8, 0xFF, 0xE0])); _ = try? await api.valvePhoto(1)
        _ = try? await api.setValvePhoto(1, nil); _ = try? await api.removeValve(1)
        _ = try? await api.backup()
        _ = try? await api.restore(ModuleBackup(id: "lb-fixture", name: "Cabin", at: at, contents: Data("{}".utf8), photos: [:]), box: box)
    }

    func testRecordRequests() async throws {
        ModuleAPI.testProtocols = [Recorder.self]
        Recorder.seen = []
        let version = ProcessInfo.processInfo.environment["LB_RECORD_APP"]
        await everyCall(ModuleAPI(base: URL(string: "http://module.test")!), newerThan10: version != "1.0",
                        newerThan101: version != "1.0" && version != "1.0.1")
        XCTAssertGreaterThan(Recorder.seen.count, 60)
        guard let version else { return }
        // method \t path \t flags \t body, with what changes from run to run (this Mac's key, sealed secrets) fixed
        var lines = ["# Requests app \(version) sends; replayed by firmware/test/compat.hpp. Recorded with LB_RECORD_APP=\(version) swift test --filter AppRequestsTests"]
        for r in Recorder.seen {
            var flags = "-", body = ""
            if r.body.starts(with: [0xFF, 0xD8, 0xFF]) { (flags, body) = ("photo", "") } else
            if !r.body.isEmpty, var obj = try JSONSerialization.jsonObject(with: r.body) as? [String: Any] {
                if obj["key"] != nil { obj["key"] = String(repeating: "ab", count: 64) }
                if obj["to"] != nil { obj["to"] = p256Generator }
                if obj["sealed"] != nil { obj["sealed"] = "sealed-to-another-module"; flags = "may-refuse" }
                body = String(decoding: try JSONSerialization.data(withJSONObject: obj, options: [.sortedKeys]), as: UTF8.self)
            }
            lines.append([r.method, r.path, flags, body].joined(separator: "\t"))
        }
        try (lines.joined(separator: "\n") + "\n").write(to: fixtures.appendingPathComponent("app-\(version).tsv"), atomically: true, encoding: .utf8)
    }
}

import CryptoKit
/// A fixed valid P-256 public key (the curve's generator point), so recordings don't change from run to run.
let p256Generator = "6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296" + "4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5"
enum P256BoxForTests { static let hex = P256.KeyAgreement.PrivateKey().publicKey.rawRepresentation.map { String(format: "%02x", $0) }.joined() }
