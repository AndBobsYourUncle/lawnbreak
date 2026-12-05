import ActivityKit
import Foundation
import LawnbreakKit

/// Starts, updates and ends the Lock Screen card (LawnbreakKit/WateringActivity.swift) from each controller's live
/// status. iOS only lets the app do this while it runs; the card runs off the clock in between. On iOS 26 the app
/// also schedules a card for each controller's next program start, which iOS shows then by itself.
@MainActor
enum LiveActivities {
    static var enabled: Bool {
        get { UserDefaults.standard.object(forKey: "liveActivities") as? Bool ?? true }
        set {
            UserDefaults.standard.set(newValue, forKey: "liveActivities")
            if !newValue { for a in Activity<WateringAttributes>.activities { Task { await a.end(nil, dismissalPolicy: .immediate) } } }
        }
    }

    #if DEBUG
    private static var loggedOnce = Set<String>()
    #endif

    /// A card scheduled for later (iOS 26) that iOS hasn't shown yet.
    private static func isPending(_ a: Activity<WateringAttributes>) -> Bool {
        if #available(iOS 26.0, *) { return a.activityState == .pending }
        return false
    }

    // Each card is handed to iOS already ended, to be removed at the run's planned end. iOS ends a live card only
    // when the app runs, and it won't reliably wake the app for that: neither the silent card updates nor the
    // "finished" alert did every time (2026-12-04), and the card sat at 0:00. The cost: ended cards don't show in the
    // Dynamic Island. (Apple's Live Activity pushes would allow both, but need a server holding the push key.)

    /// On screen now: running, past its end, or ended and waiting for its planned removal. Not one scheduled for later.
    private static func onScreen(_ a: Activity<WateringAttributes>) -> Bool {
        a.activityState == .active || a.activityState == .stale || a.activityState == .ended
    }

    /// The card showing now.
    private static func showing(_ id: String) -> Activity<WateringAttributes>? {
        Activity<WateringAttributes>.activities.first { $0.attributes.controllerID == id && onScreen($0) }
    }

    /// Show `content` on the card: ended, with its removal 10 s after the run's planned end.
    private static func put(_ a: Activity<WateringAttributes>, _ content: ActivityContent<WateringAttributes.ContentState>) {
        Task { await a.end(content, dismissalPolicy: .after(content.state.runEnd.addingTimeInterval(10))) }
    }

    static func update(_ c: ControllerStore) {
        let existing = showing(c.id)
        #if DEBUG
        if c.status?.current != nil, !loggedOnce.contains(c.id) {
            loggedOnce.insert(c.id)
            print("liveActivity: run on", c.id, "existing", existing?.id ?? "none", "state", String(describing: existing?.activityState),
                  "enabled", ActivityAuthorizationInfo().areActivitiesEnabled, "all", Activity<WateringAttributes>.activities.count)
        }
        #endif
        guard enabled, let s = c.status, s.current != nil, let state = state(c, s, previous: existing?.content.state) else {
            if c.link == .live {
                for a in Activity<WateringAttributes>.activities where a.attributes.controllerID == c.id && onScreen(a) {
                    Task { await a.end(nil, dismissalPolicy: .immediate) }
                }
            }
            return
        }
        let content = ActivityContent(state: state, staleDate: state.runEnd.addingTimeInterval(120))
        if let existing {
            // update when something a person would notice changes, not every second
            let old = existing.content.state
            if old.current?.zone != state.current?.zone || old.steps.count != state.steps.count
                || abs(old.runEnd.timeIntervalSince(state.runEnd)) > 20 || old.label != state.label {
                put(existing, content)
            }
        } else if ActivityAuthorizationInfo().areActivitiesEnabled {
            // a card scheduled for about now that iOS hasn't shown yet: this one replaces it, so there's one card
            for a in Activity<WateringAttributes>.activities where a.attributes.controllerID == c.id && isPending(a)
                && (a.attributes.scheduledFor ?? .distantFuture) < Date().addingTimeInterval(120) {
                Task { await a.end(nil, dismissalPolicy: .immediate) }
            }
            do {
                let a = try Activity.request(attributes: WateringAttributes(controllerID: c.id, controllerName: c.name), content: content)
                put(a, content)
                #if DEBUG
                print("liveActivity: started", a.id, c.id, state.label, state.steps.map(\.name))
                #endif
            } catch {
                #if DEBUG
                print("liveActivity: couldn't start:", error)
                #endif
            }
        }
    }

    private static func state(_ c: ControllerStore, _ s: ModuleStatus, previous: WateringAttributes.ContentState?) -> WateringAttributes.ContentState? {
        let now = Date()
        var t = now
        var steps: [WateringAttributes.Step] = []
        let queue = s.queue.isEmpty ? (s.current.map { [$0] } ?? []) : s.queue
        func title(_ p: String) -> String { p == "manual" ? "Manual run" : (c.programs.first { $0.program == p }?.title ?? "Program \(p)") }
        for q in queue {
            let name = s.zones.first { $0.zone == q.zone }?.name ?? "Zone \(q.zone)"
            let end = t.addingTimeInterval(TimeInterval(max(q.remaining_s, 0)))
            // the zone watering now: its bar starts when it began (the module says), not when the card was made
            let began = steps.isEmpty ? s.current.flatMap { $0.zone == q.zone ? $0.started : nil }.map { Date(timeIntervalSince1970: TimeInterval($0)) } : nil
            steps.append(.init(zone: q.zone, name: name, start: min(began ?? t, t), end: end, program: title(q.program)))
            t = end
        }
        guard let first = queue.first else { return nil }
        // a program the run order starts as this one ends: on the same card, so it carries on by itself
        steps += Snapshots.current.controllers.first { $0.id == c.id }?.scheduledSteps(from: t, after: now) ?? []
        let start = previous.map { min($0.runStart, now) } ?? now
        return .init(label: WateringAttributes.ContentState.label(steps, fallback: title(first.program)), steps: steps,
                     runStart: start, runEnd: steps.last?.end ?? t)
    }

    /// A silent update from iCloud (CloudAlerts): what's watering now, while the app may not be running.
    /// It can move or end an existing card; iOS doesn't let the app start one from the background.
    /// `skipped`: a scheduled run won't happen (the module's weather skip), so its scheduled card goes too.
    /// `at`: when the module sent it. iOS can hold a silent update back and deliver it minutes later (when the app
    /// next opens): one sent before the card's run began belongs to an earlier run, and mustn't end or change this one.
    static func apply(controllerID: String, running: Bool, steps: [WateringAttributes.Step], program: String?, skipped: Bool = false,
                      at: Date? = nil) {
        if skipped {
            let soon = Date().addingTimeInterval(2 * 3600)
            for a in Activity<WateringAttributes>.activities where a.attributes.controllerID == controllerID
                && isPending(a) && (a.attributes.scheduledFor ?? .distantFuture) < soon {
                Task { await a.end(nil, dismissalPolicy: .immediate) }
            }
        }
        // every card showing for it, not just the first: a card left over from an earlier run (one whose end never
        // arrived) would otherwise stay up next to the new one
        func earlier(_ a: Activity<WateringAttributes>) -> Bool {   // the update was sent before this card's run began
            guard let at, let began = a.content.state.steps.first?.start else { return false }
            return at < began.addingTimeInterval(-5)
        }
        let cards = Activity<WateringAttributes>.activities.filter {
            $0.attributes.controllerID == controllerID && onScreen($0) && !earlier($0)
        }
        guard let a = cards.first else { return }
        guard running, let last = steps.last else {
            for c in cards { Task { await c.end(nil, dismissalPolicy: .immediate) } }
            return
        }
        var s = a.content.state
        let snap = Snapshots.current.controllers.first { $0.id == controllerID }
        let title = program.map { p in p == "manual" ? "Manual run" : (snap?.programs.first { $0.program == p }?.title ?? "Program \(p)") }
        var all = steps.map { WateringAttributes.Step(zone: $0.zone, name: $0.name, start: $0.start, end: $0.end, program: title) }
        all += snap?.scheduledSteps(from: last.end, after: Date()) ?? []
        s.label = WateringAttributes.ContentState.label(all, fallback: title ?? s.label)
        s.steps = all
        s.runEnd = all.last?.end ?? last.end
        put(a, ActivityContent(state: s, staleDate: s.runEnd.addingTimeInterval(120)))
    }

    /// iOS 26: keep one card scheduled per controller, for its next program start, so a scheduled run shows up
    /// on the Lock Screen with the app closed. Called whenever the snapshot changes (programs, rain delay, the
    /// dial): a card that no longer matches is cancelled and a new one scheduled. If the run starts late or
    /// differently, the app or the module's silent updates correct it, as for any card.
    static func plan(_ snap: HomeSnapshot) {
        guard #available(iOS 26.0, *) else { return }
        let ready = enabled && ActivityAuthorizationInfo().areActivitiesEnabled
        let now = Date()
        for c in snap.controllers {
            let pending = Activity<WateringAttributes>.activities.filter { $0.attributes.controllerID == c.id && $0.activityState == .pending }
            let want = ready ? c.nextCard(after: now) : nil
            var kept = false
            for a in pending {
                if let want, !kept, a.attributes.scheduledFor == want.at, a.content.state == want.state { kept = true; continue }
                Task { await a.end(nil, dismissalPolicy: .immediate) }
            }
            guard let want, !kept else { continue }
            let alert = AlertConfiguration(title: "\(c.name): \(want.state.label)",
                                           body: "Watering until \(want.state.runEnd.formatted(date: .omitted, time: .shortened))", sound: .default)
            do {
                _ = try Activity.request(attributes: WateringAttributes(controllerID: c.id, controllerName: c.name, scheduledFor: want.at),
                                         content: ActivityContent(state: want.state, staleDate: want.state.runEnd.addingTimeInterval(120)),
                                         pushType: nil, style: .standard, alertConfiguration: alert, start: want.at)
                #if DEBUG
                print("liveActivity: scheduled", c.id, want.state.label, want.at)
                #endif
            } catch {
                #if DEBUG
                print("liveActivity: couldn't schedule:", error)
                #endif
            }
        }
    }


    /// The card's Stop and Skip buttons, wired to the right controller.
    static func wire(_ fleet: FleetStore) {
        WateringActions.stop = { id in _ = await fleet.stores[id]?.perform(async: { try await $0.stop() }) }
        WateringActions.skip = { id in _ = await fleet.stores[id]?.perform(async: { try await $0.advance() }) }
    }
}
