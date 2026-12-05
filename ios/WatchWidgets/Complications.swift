import SwiftUI
import WidgetKit
import LawnbreakKit

/// Watch face complications and the Smart Stack: what's watering (a countdown the watch runs itself), else a rain
/// delay or the next watering. They read the snapshot the watch app keeps (WatchStore), which the iPhone sends
/// whenever something changes; the watch app asks WidgetKit to redraw when a new one arrives.
@main
struct LawnbreakComplications: WidgetBundle {
    var body: some Widget { StatusComplication() }
}

struct StatusComplication: Widget {
    var body: some WidgetConfiguration {
        StaticConfiguration(kind: "watchStatus", provider: Provider()) { e in
            Group {
                if let c = e.controller {
                    AccessoryStatus(date: e.date, controller: c, family: e.family)
                } else {
                    Image(systemName: "drop")
                }
            }
            .containerBackground(for: .widget) { Color.clear }
        }
        .configurationDisplayName("Lawnbreak")
        .description("What's watering, or when it waters next.")
        .supportedFamilies([.accessoryCircular, .accessoryRectangular, .accessoryInline, .accessoryCorner])
    }
}

struct Entry: TimelineEntry {
    let date: Date
    let controller: HomeSnapshot.Controller?
    let family: WidgetFamily
    var relevance: TimelineEntryRelevance?
}

struct Provider: TimelineProvider {
    func placeholder(in context: Context) -> Entry { Entry(date: Date(), controller: Self.sample, family: context.family) }

    func getSnapshot(in context: Context, completion: @escaping (Entry) -> Void) {
        completion(Entry(date: Date(), controller: HomeSnapshot.load().controller(nil) ?? Self.sample, family: context.family))
    }

    func getTimeline(in context: Context, completion: @escaping (Timeline<Entry>) -> Void) {
        let now = Date()
        let c = HomeSnapshot.load().controller(nil)
        #if DEBUG
        // what the face last drew from, for the watch app's debug footer
        let line = "\(now.formatted(date: .omitted, time: .standard)) "
            + (c?.steps.isEmpty == false ? "watering \(c!.steps.map(\.zone))" : "next \(c?.next(after: now)?.date.formatted(date: .omitted, time: .shortened) ?? "none")")
        let d = UserDefaults(suiteName: HomeSnapshot.appGroup)
        var all = d?.dictionary(forKey: "debug.faces") as? [String: String] ?? [:]
        all["\(context.family)".replacingOccurrences(of: "accessory", with: "")] = line   // one line per shape
        d?.set(all, forKey: "debug.faces")
        #endif
        let dates = c?.moments(from: now) ?? [now]
        let entries = dates.map { d in
            Entry(date: d, controller: c, family: context.family,
                  relevance: c.map { TimelineEntryRelevance(score: $0.relevance(at: d)) })
        }
        // nothing new arrives here by itself: the watch app reloads when the phone sends news
        completion(Timeline(entries: entries, policy: .atEnd))
    }

    /// For the face editor before anything has arrived from the phone.
    static var sample: HomeSnapshot.Controller {
        let tomorrow = Calendar.current.date(byAdding: .day, value: 1, to: Calendar.current.startOfDay(for: Date()))!.addingTimeInterval(7 * 3600)
        return .init(id: "sample", name: "Home", zones: [.init(zone: 1, name: "Front lawn")], programs: [.init(program: "A", title: "Lawn")],
                     steps: [], runLabel: "", upcoming: [.init(date: tomorrow, program: "A", title: "Lawn", seconds: 2400)],
                     rainDelayDays: 0, rainDelaySince: Date(), dialOff: false, role: "owner", zoneLimit: [], updated: Date())
    }
}
