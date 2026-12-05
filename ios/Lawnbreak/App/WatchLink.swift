import Foundation
import WatchConnectivity
import LawnbreakKit

/// The Apple Watch app talks to the controller through this iPhone: the watch has no key of its own and can't hold
/// the relay's connection open. Two things go across:
/// - The phone sends HomeSnapshot (what the widgets show) whenever it changes, so the watch shows the last known
///   state at once, even when the phone isn't around.
/// - The watch sends commands (water, stop, rain delay, a fresh status); they run through the same path as Siri
///   (IntentRunner), direct or through the relay, even with the phone app in the background: a watch message wakes it.
@MainActor
final class WatchLink: NSObject, WCSessionDelegate {
    static let shared = WatchLink()

    func start() {
        guard WCSession.isSupported() else { return }
        WCSession.default.delegate = self
        WCSession.default.activate()
    }

    /// Hand the watch the latest snapshot (only the newest one is kept for it, so this is cheap to call often).
    func send(_ snap: HomeSnapshot) {
        let s = WCSession.default
        #if DEBUG
        print("watchlink: send? activated", s.activationState == .activated, "paired", s.isPaired, "installed", s.isWatchAppInstalled,
              "complication", s.isComplicationEnabled, "left", s.remainingComplicationUserInfoTransfers,
              "watering", snap.controllers.map { $0.steps.map(\.zone) })
        #endif
        guard WCSession.isSupported(), s.activationState == .activated, s.isPaired, s.isWatchAppInstalled,
              let d = Self.encode(snap) else { return }
        do { try s.updateApplicationContext(["snapshot": d]) } catch {
            #if DEBUG
            print("watchlink: context failed", error.localizedDescription)
            #endif
        }
        // What a watch face shows changed (watering started, next zone, stopped, rain delay): the express lane.
        // Application context arrives whenever watchOS likes, often only when the watch app next opens; this wakes
        // the watch now to redraw its complications. About 50 a day, and only while one is on the active face.
        let face = snap.faceKey
        if face != lastFace, s.isComplicationEnabled, s.remainingComplicationUserInfoTransfers > 0 {
            s.transferCurrentComplicationUserInfo(["snapshot": d])
            lastFace = face
            #if DEBUG
            print("watchlink: express update sent")
            #endif
        }
    }
    private var lastFace: String?

    /// The watch doesn't need the addresses or keys: it never talks to the controller itself.
    private static func encode(_ snap: HomeSnapshot) -> Data? {
        var s = snap
        for i in s.controllers.indices { s.controllers[i].url = nil; s.controllers[i].relay = nil; s.controllers[i].box = nil; s.controllers[i].schedule = nil }
        return try? JSONEncoder().encode(s)
    }

    // MARK: WCSessionDelegate

    nonisolated func session(_ session: WCSession, activationDidCompleteWith state: WCSessionActivationState, error: Error?) {
        Task { @MainActor in self.send(HomeSnapshot.load()) }
    }
    nonisolated func sessionDidBecomeInactive(_ session: WCSession) {}
    nonisolated func sessionDidDeactivate(_ session: WCSession) { session.activate() }   // a different watch was paired

    /// A command from the watch: do it, then answer with what Siri would say and the snapshot afterwards.
    nonisolated func session(_ session: WCSession, didReceiveMessage message: [String: Any], replyHandler: @escaping ([String: Any]) -> Void) {
        let msg = WatchMessage(message)
        Task { @MainActor in
            var reply: [String: Any] = [:]
            if let cmd = msg.command, let run = LawnbreakIntents.run {
                do { reply["say"] = try await run(cmd); reply["ok"] = true }
                catch { reply["say"] = error.localizedDescription; reply["ok"] = false }
            } else {
                reply["ok"] = false
                reply["say"] = "Open Lawnbreak on your iPhone once."
            }
            Snapshots.write()
            if let d = Self.encode(HomeSnapshot.load()) { reply["snapshot"] = d }
            replyHandler(reply)
        }
    }
}

/// What the watch sends: {"cmd": "water", "c": id, "z": 3, "m": 5} and so on. Sendable, so it can cross to the main actor.
private struct WatchMessage: Sendable {
    let command: LawnbreakCommand?
    init(_ m: [String: Any]) {
        let c = m["c"] as? String
        switch m["cmd"] as? String {
        case "water": command = c.map { .water(controller: $0, zone: m["z"] as? Int ?? 1, minutes: m["m"] as? Int ?? 5) }
        case "stop": command = .stop(controller: c)
        case "rain": command = .rainDelay(controller: c, days: m["d"] as? Int ?? 1)
        case "program": command = c.map { .runProgram(controller: $0, program: m["p"] as? String ?? "A") }
        case "status": command = .status(controller: c)
        default: command = nil
        }
    }
}
