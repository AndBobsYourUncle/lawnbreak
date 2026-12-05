import Foundation
import Observation
import WatchConnectivity
import WidgetKit
import WatchKit
import LawnbreakKit

/// The watch's side of WatchLink (the iPhone app): it keeps the last snapshot the phone sent (also for the
/// complications, through the app group) and sends commands for the phone to carry out.
@MainActor @Observable
final class WatchStore: NSObject, WCSessionDelegate {
    var snapshot = HomeSnapshot.load()
    var busy = false
    /// The answer to the last command, shown for a moment ("Watering Zone 3 for 5 minutes.").
    var said: String?
    var path: [Route] = []

    enum Route: Hashable { case controller(String), zones(String), minutes(String, Int), rain(String) }

    /// The next background look (watchOS decides the exact time, roughly every 15 minutes at best).
    static func scheduleCatchUp() async {
        WKApplication.shared().scheduleBackgroundRefresh(withPreferredDate: Date().addingTimeInterval(15 * 60),
                                                         userInfo: "catchUp" as NSString) { _ in }
    }

    /// Woken in the background with news from the phone: stay up until it's all delivered (a few seconds at most).
    func receivePending() async {
        #if DEBUG
        print("watch: woken for phone news")
        #endif
        for _ in 0..<20 where WCSession.default.activationState != .activated || WCSession.default.hasContentPending {
            try? await Task.sleep(for: .milliseconds(500))
        }
        // what was delivered is taken on the main actor a moment later: let that (save, redraw the face) happen
        // before telling watchOS we're done, or it may suspend us in between and the face never hears
        try? await Task.sleep(for: .seconds(1))
    }

    func start() {
        guard WCSession.isSupported(), WCSession.default.delegate == nil else { return }
        WCSession.default.delegate = self
        WCSession.default.activate()
    }

    /// A fresh status from the controller, via the phone (opening the app, coming back to it).
    func refresh() {
        guard WCSession.default.activationState == .activated, WCSession.default.isReachable else { return }
        Task { _ = await send(["cmd": "status"], quiet: true) }
    }

    /// Sends a command to the phone and waits for its answer. False if it didn't happen.
    @discardableResult
    func send(_ message: [String: Any], quiet: Bool = false) async -> Bool {
        guard WCSession.default.isReachable else {
            if !quiet { show("Your iPhone isn't nearby, so this can't be sent. What's shown is from the last time it was.") }
            return false
        }
        if !quiet { busy = true }
        defer { if !quiet { busy = false } }
        let reply: [String: Any]? = await withCheckedContinuation { cont in
            WCSession.default.sendMessage(message, replyHandler: { r in cont.resume(returning: r) },
                                          errorHandler: { _ in cont.resume(returning: nil) })
        }
        guard let reply else { if !quiet { show("Couldn't reach your iPhone. Try again.") }; return false }
        if let d = reply["snapshot"] as? Data { take(d) }
        let ok = reply["ok"] as? Bool ?? false
        if !quiet, let say = reply["say"] as? String, !say.isEmpty { show(say) }
        return ok
    }

    private func show(_ s: String) {
        said = s
        Task {
            try? await Task.sleep(for: .seconds(4))
            if said == s { said = nil }
        }
    }

    private func take(_ data: Data) {
        guard let s = try? JSONDecoder().decode(HomeSnapshot.self, from: data), s != snapshot else { return }
        #if DEBUG
        print("watch: new snapshot, watering", s.controllers.map { $0.steps.map(\.zone) })
        #endif
        let faceChanged = s.faceKey != snapshot.faceKey
        snapshot = s
        s.save()
        // only when the face would look different: reloads come out of a small daily budget, and watchOS quietly
        // refuses them once it's spent (an "updated" time alone isn't worth one)
        if faceChanged { WidgetCenter.shared.reloadAllTimelines() }
        #if DEBUG
        print("watch: saved, complications asked to redraw")
        #endif
    }

    // MARK: WCSessionDelegate

    nonisolated func session(_ session: WCSession, activationDidCompleteWith state: WCSessionActivationState, error: Error?) {
        let ctx = session.receivedApplicationContext
        Task { @MainActor in
            if let d = ctx["snapshot"] as? Data { self.take(d) }
            self.refresh()
        }
    }

    nonisolated func session(_ session: WCSession, didReceiveApplicationContext ctx: [String: Any]) {
        guard let d = ctx["snapshot"] as? Data else { return }
        Task { @MainActor in self.take(d) }
    }

    /// The phone's express update for the complications (transferCurrentComplicationUserInfo).
    nonisolated func session(_ session: WCSession, didReceiveUserInfo userInfo: [String: Any] = [:]) {
        guard let d = userInfo["snapshot"] as? Data else { return }
        #if DEBUG
        print("watch: express update arrived")
        #endif
        Task { @MainActor in self.take(d) }
    }

    nonisolated func sessionReachabilityDidChange(_ session: WCSession) {
        Task { @MainActor in self.refresh() }
    }
}
