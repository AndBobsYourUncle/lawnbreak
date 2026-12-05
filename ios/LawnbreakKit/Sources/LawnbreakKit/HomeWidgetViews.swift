#if os(iOS)
import AppIntents
import SwiftUI
import WidgetKit

/// The Home Screen and Lock Screen widgets' views (the widget extension has the timelines and settings). Here so
/// the app's debug gallery can draw them too, like the Lock Screen card (WateringCard.swift).

public struct HomeEntry: TimelineEntry {
    public let date: Date
    public let controller: HomeSnapshot.Controller?
    public var zone: Int?         // the quick-water widget's zone
    public var minutes: Int
    public init(date: Date, controller: HomeSnapshot.Controller?, zone: Int? = nil, minutes: Int = 10) {
        self.date = date; self.controller = controller; self.zone = zone; self.minutes = minutes
    }
}

// MARK: views

private func dayText(_ d: Date, now: Date) -> String {
    let cal = Calendar.current
    if cal.isDate(d, inSameDayAs: now) { return "Today" }
    if let t = cal.date(byAdding: .day, value: 1, to: now), cal.isDate(d, inSameDayAs: t) { return "Tomorrow" }
    return d.formatted(.dateTime.weekday(.wide))
}
private func time(_ d: Date) -> String { d.formatted(date: .omitted, time: .shortened) }

private struct Night: ViewModifier {
    func body(content: Content) -> some View {
        content.containerBackground(for: .widget) { Color.cardNight }.environment(\.colorScheme, .dark)
    }
}

public struct StatusView: View {
    let e: HomeEntry
    @Environment(\.widgetFamily) private var envFamily
    private let fixedFamily: WidgetFamily?
    private var family: WidgetFamily { fixedFamily ?? envFamily }
    /// `family` is for showing it outside a widget (the app's debug gallery).
    public init(e: HomeEntry, family: WidgetFamily? = nil) { self.e = e; self.fixedFamily = family }

    public var body: some View {
        if let c = e.controller {
            switch family {
            case .accessoryInline: AccessoryStatus(date: e.date, controller: c, family: family)
            case .accessoryCircular, .accessoryRectangular:
                AccessoryStatus(date: e.date, controller: c, family: family)
                    .containerBackground(for: .widget) { Color.clear }.widgetURL(link(c))
            case .systemMedium: HStack(alignment: .top, spacing: 14) { main(c); side(c) }.modifier(Night()).widgetURL(link(c))
            default: main(c).modifier(Night()).widgetURL(link(c))
            }
        } else {
            VStack(alignment: .leading, spacing: 6) {
                Image(systemName: "drop.fill").foregroundStyle(Color.cardWater)
                Text("Open Lawnbreak to add your controller.").font(.footnote)
            }
            .modifier(Night())
        }
    }

    private func link(_ c: HomeSnapshot.Controller) -> URL? { URL(string: "lawnbreak://controller/\(c.id)") }

    // what's happening, big
    private func main(_ c: HomeSnapshot.Controller) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            HStack(spacing: 4) {
                Image(systemName: "drop.fill").foregroundStyle(Color.cardWater).font(.caption2)
                Text(c.name).font(.caption.weight(.semibold)).foregroundStyle(.secondary).lineLimit(1)
            }
            Spacer(minLength: 4)
            if let w = c.watering(at: e.date) {
                Text("Watering").font(.caption).foregroundStyle(Color.cardSprout)
                Text(w.name).font(.headline).lineLimit(2).minimumScaleFactor(0.8)
                Text(timerInterval: e.date...max(w.end, e.date), countsDown: true)
                    .font(.title2.weight(.semibold).monospacedDigit()).foregroundStyle(Color.cardSprout)
                if c.canWater, family == .systemSmall {
                    Button(intent: StopIntent(controller: ControllerEntity(c))) { Label("Stop", systemImage: "stop.fill").font(.caption.weight(.semibold)) }
                        .tint(.red).padding(.top, 2)
                }
            } else if c.dialOff {
                Text("Off").font(.title2.weight(.semibold))
                Text("The dial is at Off").font(.caption).foregroundStyle(.secondary)
            } else if c.rainDelay(at: e.date) > 0 {
                let d = c.rainDelay(at: e.date)
                Label("Rain delay", systemImage: "cloud.rain.fill").font(.caption).foregroundStyle(Color.cardWater)
                Text(d == 1 ? "1 day left" : "\(d) days left").font(.title3.weight(.semibold))
                if let n = c.next(after: e.date) { Text("Then \(dayText(n.date, now: e.date)) \(time(n.date))").font(.caption).foregroundStyle(.secondary).lineLimit(1) }
            } else if let n = c.next(after: e.date) {
                Text("Next watering").font(.caption).foregroundStyle(.secondary)
                Text(dayText(n.date, now: e.date)).font(.headline).lineLimit(1)
                Text(time(n.date)).font(.title2.weight(.semibold).monospacedDigit()).foregroundStyle(Color.cardSprout).lineLimit(1).minimumScaleFactor(0.7)
                Text(n.title).font(.caption).foregroundStyle(.secondary).lineLimit(1)
            } else {
                Text("Nothing scheduled").font(.headline)
                Text("No program has a start time").font(.caption).foregroundStyle(.secondary)
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
    }

    // medium: the rest of the run, or the next few starts, and a button
    private func side(_ c: HomeSnapshot.Controller) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            if c.watering(at: e.date) != nil {
                let rest = c.steps.filter { $0.start > e.date }.prefix(3)
                if !rest.isEmpty { Text("Then").font(.caption).foregroundStyle(.secondary) }
                ForEach(rest, id: \.self) { s in
                    HStack { Text(s.name).lineLimit(1); Spacer(); Text(time(s.start)).foregroundStyle(.secondary) }.font(.caption.monospacedDigit())
                }
                if let end = c.runEnd(at: e.date) { Text("Done \(time(end))").font(.caption).foregroundStyle(.secondary) }
                Spacer(minLength: 0)
                if c.canWater {
                    Button(intent: StopIntent(controller: ControllerEntity(c))) {
                        Label("Stop", systemImage: "stop.fill").font(.caption.weight(.semibold)).frame(maxWidth: .infinity)
                    }.tint(.red)
                }
            } else {
                let later = c.upcoming.filter { $0.date > e.date }.dropFirst().prefix(3)
                if !later.isEmpty {
                    Text("Later").font(.caption).foregroundStyle(.secondary)
                    ForEach(later, id: \.self) { s in
                        HStack {
                            Text(s.title).lineLimit(1)
                            Spacer()
                            Text("\(dayText(s.date, now: e.date).prefix(3)) \(time(s.date))").foregroundStyle(.secondary)
                        }.font(.caption.monospacedDigit())
                    }
                }
                Spacer(minLength: 0)
                if c.canWater && !c.dialOff {
                    let delayed = c.rainDelay(at: e.date) > 0
                    Button(intent: RainDelayIntent(days: delayed ? 0 : 1, controller: ControllerEntity(c))) {
                        Label(delayed ? "End rain delay" : "Rain delay 1 day", systemImage: delayed ? "sun.max.fill" : "cloud.rain.fill")
                            .font(.caption.weight(.semibold)).frame(maxWidth: .infinity)
                    }.tint(Color.cardWater)
                }
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
    }

}

public struct QuickWaterView: View {
    let e: HomeEntry
    public init(e: HomeEntry) { self.e = e }

    public var body: some View {
        Group {
            if let c = e.controller, let z = e.zone {
                let name = c.zoneName(z)
                let w = c.watering(at: e.date)
                VStack(alignment: .leading, spacing: 2) {
                    Text(c.name).font(.caption.weight(.semibold)).foregroundStyle(.secondary).lineLimit(1)
                    Text(name).font(.headline).lineLimit(2).minimumScaleFactor(0.8)
                    Spacer(minLength: 2)
                    if let w, w.zone == z {
                        Text(timerInterval: e.date...max(w.end, e.date), countsDown: true)
                            .font(.title2.weight(.semibold).monospacedDigit()).foregroundStyle(Color.cardSprout)
                        if c.canWater {
                            Button(intent: StopIntent(controller: ControllerEntity(c))) {
                                Label("Stop", systemImage: "stop.fill").font(.callout.weight(.semibold)).frame(maxWidth: .infinity)
                            }.tint(.red)
                        }
                    } else if c.mayRun(zone: z) {
                        if let w { Text("\(w.name) is watering").font(.caption2).foregroundStyle(.secondary).lineLimit(1) }
                        Button(intent: WaterZoneIntent(zone: ZoneEntity(c, .init(zone: z, name: name)), minutes: e.minutes)) {
                            Label("\(e.minutes) min", systemImage: "drop.fill").font(.callout.weight(.semibold)).frame(maxWidth: .infinity)
                        }.tint(Color.cardSprout)
                    } else {
                        Text("You can't water this zone").font(.caption).foregroundStyle(.secondary)
                    }
                }
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
                .widgetURL(URL(string: "lawnbreak://controller/\(c.id)"))
            } else {
                VStack(alignment: .leading, spacing: 6) {
                    Image(systemName: "drop.fill").foregroundStyle(Color.cardWater)
                    Text("Open Lawnbreak to add your controller.").font(.footnote)
                }
            }
        }
        .modifier(Night())
    }
}
#endif
