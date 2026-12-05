import Foundation
import WidgetKit
import LawnbreakKit

/// Keeps HomeSnapshot (what the widgets and Siri read) in step with the fleet, and asks the widgets to redraw
/// when something a person would notice changes: not on every second of a countdown.
@MainActor
enum Snapshots {
    static weak var fleet: FleetStore?
    private static var pending = false
    private static var last: HomeSnapshot?
    /// The latest snapshot, for the Lock Screen card to look up program titles and what's scheduled next.
    static var current: HomeSnapshot { last ?? HomeSnapshot.load() }

    /// Something changed: write soon (several changes in a row become one write).
    static func changed() {
        guard !pending, fleet != nil else { return }
        pending = true
        Task {
            try? await Task.sleep(for: .milliseconds(400))
            pending = false
            write()
        }
    }

    /// Write now (Siri and the widget buttons call this before the app may be suspended again).
    static func write() {
        guard let fleet else { return }
        let old = last ?? HomeSnapshot.load()
        let now = Date()
        var snap = HomeSnapshot(controllers: fleet.controllers.map { c in entry(c, old: old.controllers.first { $0.id == c.id }, now: now) },
                                selectedID: fleet.selectedID)
        // the same apart from when it was read: nothing to redraw
        if snap.controllers.count == old.controllers.count {
            var same = snap
            for k in same.controllers.indices { same.controllers[k].updated = old.controllers[k].updated }
            if same == old {
                // nothing a widget shows changed, but it was just read: keep "updated" honest (the watch shows it)
                // without redrawing the widgets
                if zip(snap.controllers, old.controllers).contains(where: { $0.updated.timeIntervalSince($1.updated) > 60 }) {
                    snap.save()
                    last = snap
                    WatchLink.shared.send(snap)
                } else { last = old }
                return
            }
        }
        let namesChanged = snap.controllers.map { [$0.name] + $0.zones.map(\.name) + $0.programs.map(\.title) }
            != old.controllers.map { [$0.name] + $0.zones.map(\.name) + $0.programs.map(\.title) }
        snap.save()
        last = snap
        WidgetCenter.shared.reloadAllTimelines()
        WatchLink.shared.send(snap)
        LiveActivities.plan(snap)
        if namesChanged { LawnbreakShortcuts.updateAppShortcutParameters() }   // Siri learns the zone and program names
    }

    private static func entry(_ c: ControllerStore, old: HomeSnapshot.Controller?, now: Date) -> HomeSnapshot.Controller {
        let role: String, zoneLimit: [Int]
        switch c.access {
        case .mine(let g): role = g.role; zoneLimit = g.zones
        case .none: role = "viewer"; zoneLimit = []
        case .unclaimed: role = "owner"; zoneLimit = []
        case .unknown: role = old?.role ?? "owner"; zoneLimit = old?.zoneLimit ?? []
        }
        var e = old ?? HomeSnapshot.Controller(id: c.id, name: c.name, zones: [], programs: [], steps: [], runLabel: "", upcoming: [],
                                               rainDelayDays: 0, rainDelaySince: now, dialOff: false, role: role, zoneLimit: zoneLimit,
                                               updated: .distantPast)
        e.name = c.name
        e.role = role
        e.zoneLimit = zoneLimit
        let r = fleet?.record(c.id)
        e.url = c.moduleURL?.absoluteString ?? r?.url.absoluteString
        e.relay = c.relayURL?.absoluteString ?? r?.relay
        e.box = r?.box
        if let s = c.status {
            e.apply(status: s, programs: c.programs.isEmpty ? nil : c.programs, now: now)
            if !c.programs.isEmpty { e.programsStamp = s.programs_stamp }
        } else if !c.programs.isEmpty {
            // not heard from since launch (Siri or a widget button woke the app), but the programs are known
            e.schedule = c.programs
            e.programs = c.programs.map { .init(program: $0.program, title: $0.title) }
            e.upcoming = Schedule.upcoming(c.programs, rainDelayDays: e.rainDelay(at: now), dialOff: e.dialOff, from: now)
        }
        return e
    }

    /// A silent iCloud "Tick" (CloudAlerts): what's watering now, while the app may not be running.
    static func apply(controllerID: String, running: Bool, steps: [WateringAttributes.Step], program: String?) {
        var snap = last ?? HomeSnapshot.load()
        guard let i = snap.controllers.firstIndex(where: { $0.id == controllerID }) else { return }
        snap.controllers[i].steps = running ? steps : []
        if running, let program {
            snap.controllers[i].runLabel = program == "manual" ? "Manual run"
                : (snap.controllers[i].programs.first { $0.program == program }?.title ?? "Program \(program)")
        }
        snap.controllers[i].updated = Date()
        snap.save()
        last = snap
        WidgetCenter.shared.reloadAllTimelines()
        WatchLink.shared.send(snap)
    }
}
