import AppIntents
import SwiftUI
import WidgetKit
import LawnbreakKit

/// Home Screen and Lock Screen widgets. They draw from HomeSnapshot (written by the app, moved by the silent
/// iCloud "Tick"s), and their buttons run the Siri actions in the app's process.
struct LawnbreakWidgetIntents: AppIntentsPackage {
    static var includedPackages: [any AppIntentsPackage.Type] { [LawnbreakKitIntents.self] }
}

// MARK: timeline

/// Redraw when a zone finishes, when a program is due, and at midnight (a rain delay counts down by days).
private func moments(_ c: HomeSnapshot.Controller?, from now: Date) -> [Date] {
    var d = [now, now.addingTimeInterval(4 * 3600)]
    if let c {
        d += c.steps.map(\.end)
        d += c.upcoming.prefix(4).map(\.date)
        if c.rainDelayDays > 0, let midnight = Calendar.current.date(byAdding: .day, value: 1, to: Calendar.current.startOfDay(for: now)) { d.append(midnight) }
    }
    return Array(Set(d.filter { $0 >= now })).sorted().prefix(24).map { $0 }
}

/// When to ask the controller again: about every 20 minutes (iOS allows a few dozen refreshes a day), sooner just
/// after a run should end or a program should start, to confirm it did.
private func askAgain(_ c: HomeSnapshot.Controller?, now: Date = Date()) -> Date {
    var t = now.addingTimeInterval(20 * 60)
    if let c {
        if let end = c.steps.last?.end, end > now { t = min(t, end.addingTimeInterval(30)) }
        if let n = c.next(after: now) { t = min(t, n.date.addingTimeInterval(90)) }
    }
    return max(t, now.addingTimeInterval(5 * 60))
}

struct StatusWidgetIntent: WidgetConfigurationIntent {
    static let title: LocalizedStringResource = "Controller"
    static let description = IntentDescription("What's watering, or when the next watering is.")
    @Parameter(title: "Controller") var controller: ControllerEntity?
}

struct StatusProvider: AppIntentTimelineProvider {
    func placeholder(in context: Context) -> HomeEntry { HomeEntry(date: Date(), controller: Self.sample) }
    func snapshot(for config: StatusWidgetIntent, in context: Context) async -> HomeEntry {
        HomeEntry(date: Date(), controller: HomeSnapshot.load().controller(config.controller?.id) ?? Self.sample)
    }
    func timeline(for config: StatusWidgetIntent, in context: Context) async -> Timeline<HomeEntry> {
        let c = await WidgetRefresh.refresh(config.controller?.id).controller(config.controller?.id)
        return Timeline(entries: moments(c, from: Date()).map { HomeEntry(date: $0, controller: c) }, policy: .after(askAgain(c)))
    }

    /// For the widget gallery before any controller is set up.
    static var sample: HomeSnapshot.Controller {
        let tomorrow = Calendar.current.date(byAdding: .day, value: 1, to: Calendar.current.startOfDay(for: Date()))!.addingTimeInterval(6 * 3600)
        return .init(id: "sample", name: "Home", zones: [.init(zone: 1, name: "Front lawn")], programs: [.init(program: "A", title: "Lawn")],
                     steps: [], runLabel: "", upcoming: [.init(date: tomorrow, program: "A", title: "Lawn", seconds: 2400)],
                     rainDelayDays: 0, rainDelaySince: Date(), dialOff: false, role: "owner", zoneLimit: [], updated: Date())
    }
}

struct QuickWaterIntent: WidgetConfigurationIntent {
    static let title: LocalizedStringResource = "Zone"
    static let description = IntentDescription("Water one zone with a tap.")
    @Parameter(title: "Zone") var zone: ZoneEntity?
    @Parameter(title: "Minutes", default: 10, inclusiveRange: (1, 120)) var minutes: Int
}

struct QuickWaterProvider: AppIntentTimelineProvider {
    func placeholder(in context: Context) -> HomeEntry { HomeEntry(date: Date(), controller: StatusProvider.sample, zone: 1) }
    func snapshot(for config: QuickWaterIntent, in context: Context) async -> HomeEntry { entry(config, Date()) ?? placeholder(in: context) }
    func timeline(for config: QuickWaterIntent, in context: Context) async -> Timeline<HomeEntry> {
        _ = await WidgetRefresh.refresh(config.zone?.controllerID)
        let first = entry(config, Date())
        let dates = moments(first?.controller, from: Date())
        return Timeline(entries: dates.compactMap { entry(config, $0) }, policy: .after(askAgain(first?.controller)))
    }
    private func entry(_ config: QuickWaterIntent, _ date: Date) -> HomeEntry? {
        let snap = HomeSnapshot.load()
        // not picked yet: the first zone of the selected controller
        let c = snap.controller(config.zone?.controllerID)
        guard let c else { return HomeEntry(date: date, controller: nil) }
        return HomeEntry(date: date, controller: c, zone: config.zone?.zone ?? c.zones.first?.zone, minutes: config.minutes)
    }
}

// MARK: widgets

struct StatusWidget: Widget {
    var body: some WidgetConfiguration {
        AppIntentConfiguration(kind: "status", intent: StatusWidgetIntent.self, provider: StatusProvider()) { e in
            StatusView(e: e)
        }
        .configurationDisplayName("Watering")
        .description("What's watering now, or when the next watering is.")
        .supportedFamilies([.systemSmall, .systemMedium, .accessoryRectangular, .accessoryCircular, .accessoryInline])
    }
}

struct QuickWaterWidget: Widget {
    var body: some WidgetConfiguration {
        AppIntentConfiguration(kind: "quickWater", intent: QuickWaterIntent.self, provider: QuickWaterProvider()) { e in
            QuickWaterView(e: e)
        }
        .configurationDisplayName("Water a zone")
        .description("One zone, one tap. Tap again to stop.")
        .supportedFamilies([.systemSmall])
    }
}
