import AppIntents
import Foundation
import LawnbreakKit

/// Siri and Shortcuts: the phrases, and the app's side of every action (LawnbreakKit/Intents.swift). The actions
/// run in this process, often with the app in the background and no live stream open, so each one finds its
/// own route to the controller (ControllerStore.perform(routed:)).
struct LawnbreakAppIntents: AppIntentsPackage {
    static var includedPackages: [any AppIntentsPackage.Type] { [LawnbreakKitIntents.self] }
}

struct LawnbreakShortcuts: AppShortcutsProvider {
    static var appShortcuts: [AppShortcut] {
        AppShortcut(intent: WateringStatusIntent(), phrases: [
            "What's watering in \(.applicationName)",
            "What is watering in \(.applicationName)",
            "What's watering on \(.applicationName)",
            "What is \(.applicationName) watering",
            "Is \(.applicationName) watering",
            "When does \(.applicationName) water next",
            "When is \(.applicationName) watering next",
            "\(.applicationName) status",
            "Check the sprinklers with \(.applicationName)",
            "Is anything watering in \(.applicationName)",
        ], shortTitle: "What's watering", systemImageName: "drop")
        AppShortcut(intent: StopIntent(), phrases: [
            "Stop \(.applicationName)",
            "Stop watering with \(.applicationName)",
            "Stop the sprinklers with \(.applicationName)",
            "Turn off the sprinklers with \(.applicationName)",
            "Stop watering in \(.applicationName)",
        ], shortTitle: "Stop watering", systemImageName: "stop.fill")
        AppShortcut(intent: WaterZoneIntent(), phrases: [
            "Water \(\.$zone) with \(.applicationName)",
            "Water the \(\.$zone) with \(.applicationName)",
            "Run \(\.$zone) with \(.applicationName)",
            "Water with \(.applicationName)",
        ], shortTitle: "Water a zone", systemImageName: "drop.fill")
        AppShortcut(intent: RunProgramIntent(), phrases: [
            "Run \(\.$program) with \(.applicationName)",
            "Start \(\.$program) with \(.applicationName)",
            "Run a program with \(.applicationName)",
        ], shortTitle: "Run a program", systemImageName: "calendar")
        AppShortcut(intent: RainDelayIntent(), phrases: [
            "Rain delay \(.applicationName)",
            "Set a rain delay in \(.applicationName)",
            "Skip watering with \(.applicationName)",
        ], shortTitle: "Rain delay", systemImageName: "cloud.rain")
    }
    static let shortcutTileColor: ShortcutTileColor = .grayGreen
}

@MainActor
enum IntentRunner {
    static func wire(_ fleet: FleetStore) {
        LawnbreakIntents.run = { cmd in
            defer { Snapshots.write() }
            return try await run(cmd, fleet)
        }
    }

    struct Failure: LocalizedError {
        let message: String
        init(_ m: String) { message = m }
        var errorDescription: String? { message }
    }

    private static func run(_ cmd: LawnbreakCommand, _ fleet: FleetStore) async throws -> String {
        let several = fleet.controllers.count > 1
        func store(_ id: String) throws -> ControllerStore {
            guard let c = fleet.stores[id] else { throw Failure("That controller isn't on \(Device.this) any more.") }
            return c
        }
        func targets(_ id: String?) throws -> [ControllerStore] {
            if let id { return [try store(id)] }
            if fleet.controllers.isEmpty { throw Failure("There are no controllers on \(Device.this) yet. Open Lawnbreak to add one.") }
            return fleet.controllers
        }
        func on(_ c: ControllerStore) -> String { several ? " on \(c.name)" : "" }

        switch cmd {
        case .water(let id, let zone, let minutes):
            let c = try store(id)
            try await c.perform(routed: { try await $0.runZone(zone, minutes: minutes) })
            let name = c.status?.zones.first { $0.zone == zone }?.name ?? "Zone \(zone)"
            if let cur = c.status?.current, cur.zone != zone {
                return "\(name) is next\(on(c)), for \(mins(minutes)), after \(c.status?.zones.first { $0.zone == cur.zone }?.name ?? "zone \(cur.zone)")."
            }
            return "Watering \(name)\(on(c)) for \(mins(minutes))."

        case .stop(let id):
            var stopped: [String] = [], failed: [String] = []
            for c in try targets(id) {
                do {
                    try await c.perform(routed: { try await $0.status() })
                    guard c.status?.running == true || c.status?.current != nil else { continue }
                    try await c.perform(routed: { try await $0.stop() })
                    stopped.append(c.name)
                } catch {
                    if id != nil || !several { throw error }
                    failed.append(c.name)
                }
            }
            var r = stopped.isEmpty ? "Nothing was watering." : (several ? "Stopped \(list(stopped))." : "Stopped watering.")
            if !failed.isEmpty { r += " Couldn't reach \(list(failed))." }
            return r

        case .runProgram(let id, let letter):
            let c = try store(id)
            if c.programs.isEmpty { try? await c.perform(routed: { api in c.take(try await api.programs()); return nil }) }
            try await c.perform(routed: { try await $0.runProgram(letter) })
            let title = c.programs.first { $0.program == letter }?.title ?? "Program \(letter)"
            return "Starting \(title)\(on(c))."

        case .rainDelay(let id, let days):
            var done: [String] = [], failed: [String] = []
            for c in try targets(id) {
                do {
                    try await c.perform(routed: { try await $0.rainDelay(days: days) })
                    done.append(c.name)
                } catch {
                    if id != nil || !several { throw error }
                    failed.append(c.name)
                }
            }
            var r: String
            if done.isEmpty { r = "" }
            else if days == 0 { r = "Rain delay ended" + (several ? " on \(list(done))." : ".") }
            else {
                let back = Calendar.current.date(byAdding: .day, value: days, to: Calendar.current.startOfDay(for: Date())) ?? Date()
                r = "No watering for \(days == 1 ? "a day" : "\(days) days")" + (several ? " on \(list(done))" : "")
                    + ". Watering starts again \(day(back))."
            }
            if !failed.isEmpty { r += (r.isEmpty ? "" : " ") + "Couldn't reach \(list(failed))." }
            return r

        case .status(let id):
            var lines: [String] = []
            for c in try targets(id) {
                do {
                    try await c.perform(routed: { try await $0.status() })
                    if c.programs.isEmpty { try? await c.perform(routed: { api in c.take(try await api.programs()); return nil }) }
                    lines.append(describe(c, named: several))
                } catch {
                    if id != nil || !several { throw error }
                    lines.append("\(c.name) can't be reached.")
                }
            }
            return lines.joined(separator: " ")
        }
    }

    /// "Back lawn is watering, 6 minutes left. Next: Program B, tomorrow at 6:00 AM."
    private static func describe(_ c: ControllerStore, named: Bool) -> String {
        guard let s = c.status else { return "\(c.name) can't be reached." }
        let who = named ? "\(c.name): " : ""
        if let cur = s.current {
            let name = s.zones.first { $0.zone == cur.zone }?.name ?? "Zone \(cur.zone)"
            let total = (s.queue.isEmpty ? [cur] : s.queue).reduce(0) { $0 + max($1.remaining_s, 0) }
            var r = "\(who)\(name) is watering, \(cur.remaining_s.durationText) left."
            if total > cur.remaining_s + 30 {
                r += " The run finishes at \(Date().addingTimeInterval(TimeInterval(total)).formatted(date: .omitted, time: .shortened))."
            }
            return r
        }
        if s.dialOff { return "\(who)Nothing is watering, and the dial is at Off, so nothing will start by itself." }
        var r = "\(who)Nothing is watering."
        if s.rain_delay_days > 0 { r += " Rain delay for \(s.rain_delay_days == 1 ? "1 more day" : "\(s.rain_delay_days) more days")." }
        if let n = c.nextRun { r += " Next: \(n.program.title), \(day(n.date)) at \(n.date.formatted(date: .omitted, time: .shortened))." }
        else if !c.programs.isEmpty { r += " No programs are scheduled." }
        return r
    }

    /// "today", "tomorrow", "on Tuesday", "on Dec 3"
    private static func day(_ d: Date) -> String {
        let cal = Calendar.current
        if cal.isDateInToday(d) { return "today" }
        if cal.isDateInTomorrow(d) { return "tomorrow" }
        if d.timeIntervalSinceNow < 6 * 86400 { return "on " + d.formatted(.dateTime.weekday(.wide)) }
        return "on " + d.formatted(.dateTime.month(.abbreviated).day())
    }

    private static func mins(_ m: Int) -> String { m == 1 ? "1 minute" : "\(m) minutes" }

    private static func list(_ names: [String]) -> String { names.formatted(.list(type: .and)) }
}
