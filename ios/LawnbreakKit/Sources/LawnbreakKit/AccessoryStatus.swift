#if os(iOS) || os(watchOS)
import SwiftUI
import WidgetKit

/// The small widget shapes, shared by the iPhone's Lock Screen and the Apple Watch (watch face complications and
/// the Smart Stack): a circle, a rectangle, one line, and on the watch a corner. They show what's watering (with a
/// countdown the system runs itself), else a rain delay, the dial OFF, or the next watering.
public struct AccessoryStatus: View {
    let date: Date
    let c: HomeSnapshot.Controller
    let family: WidgetFamily

    public init(date: Date, controller: HomeSnapshot.Controller, family: WidgetFamily) {
        self.date = date; self.c = controller; self.family = family
    }

    public var body: some View {
        switch family {
        case .accessoryInline: inline
        case .accessoryCircular: circular
        #if os(watchOS)
        case .accessoryCorner: corner
        #endif
        default: rectangular
        }
    }

    private var rain: Int { c.rainDelay(at: date) }

    private var rectangular: some View {
        VStack(alignment: .leading, spacing: 0) {
            if let w = c.watering(at: date) {
                Label(w.name, systemImage: "drop.fill").font(.headline).lineLimit(1)
                Text(timerInterval: date...max(w.end, date), countsDown: true).monospacedDigit()
                if let end = c.runEnd(at: date), end > w.end { Text("Done \(time(end))").foregroundStyle(.secondary) }
            } else if let p = c.planned(at: date) {
                Label(p.title, systemImage: "drop.fill").font(.headline).lineLimit(1)
                Text(timerInterval: date...p.end, countsDown: true).monospacedDigit()
                Text("Scheduled").foregroundStyle(.secondary)
            } else if c.dialOff {
                Label(c.name, systemImage: "drop").font(.headline).lineLimit(1)
                Text("Off at the dial")
            } else if rain > 0 {
                Label("Rain delay", systemImage: "cloud.rain.fill").font(.headline)
                Text(rain == 1 ? "1 day left" : "\(rain) days left")
            } else if let n = c.next(after: date) {
                Label("Next watering", systemImage: "drop").font(.headline)
                Text("\(dayText(n.date)) \(time(n.date))").lineLimit(1)
                Text(n.title).foregroundStyle(.secondary).lineLimit(1)
            } else {
                Label(c.name, systemImage: "drop").font(.headline).lineLimit(1)
                Text("Nothing scheduled")
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }

    /// While watering: a drop and the time left as text. (A timer ring here wasn't drawn on the owner's watch face,
    /// and a view the face can't draw just leaves the old picture up.)
    private func countdown(until end: Date) -> some View {
        ZStack {
            AccessoryWidgetBackground()
            VStack(spacing: 0) {
                Image(systemName: "drop.fill").font(.caption)
                Text(timerInterval: date...max(end, date), countsDown: true)
                    .font(.system(size: 13, weight: .semibold).monospacedDigit())
                    .multilineTextAlignment(.center)
                    .minimumScaleFactor(0.6)
                    .padding(.horizontal, 4)
            }
        }
    }

    @ViewBuilder private var circular: some View {
        if let w = c.watering(at: date) {
            countdown(until: w.end)
        } else if let p = c.planned(at: date) {
            countdown(until: p.end)
        } else if let n = c.next(after: date), rain == 0, !c.dialOff {
            ZStack {
                AccessoryWidgetBackground()
                VStack(spacing: 0) {
                    Image(systemName: "drop").font(.caption2)
                    Text(n.date.formatted(.dateTime.hour(.defaultDigits(amPM: .omitted)).minute()))
                        .font(.system(size: 14, weight: .semibold)).minimumScaleFactor(0.6)
                    Text(n.date.formatted(.dateTime.weekday(.abbreviated))).font(.system(size: 9))   // "Fri", not "Tod"
                }
            }
        } else {
            ZStack {
                AccessoryWidgetBackground()
                Image(systemName: rain > 0 ? "cloud.rain.fill" : "drop")
            }
        }
    }

    @ViewBuilder private var inline: some View {
        if let w = c.watering(at: date) {
            Text("\(Image(systemName: "drop.fill")) \(w.name) \(Text(timerInterval: date...max(w.end, date), countsDown: true))")
        } else if let p = c.planned(at: date) {
            Text("\(Image(systemName: "drop.fill")) \(p.title) \(Text(timerInterval: date...p.end, countsDown: true))")
        } else if rain > 0 {
            Text("\(Image(systemName: "cloud.rain.fill")) Rain delay, \(rain) d")
        } else if let n = c.next(after: date), !c.dialOff {
            Text("\(Image(systemName: "drop")) \(dayText(n.date)) \(time(n.date))")
        } else {
            Text("\(Image(systemName: "drop")) Nothing scheduled")
        }
    }

    #if os(watchOS)
    /// The corner of a watch face: an icon, with the countdown or the next time curving along the edge.
    @ViewBuilder private var corner: some View {
        // plain text along the edge: a countdown ring inside a corner label may not draw, and then the face just
        // keeps its old picture
        if let w = c.watering(at: date) {
            Image(systemName: "drop.fill").font(.title3)
                .widgetLabel { Text("\(w.name) \(Text(timerInterval: date...max(w.end, date), countsDown: true))") }
        } else if let p = c.planned(at: date) {
            Image(systemName: "drop.fill").font(.title3)
                .widgetLabel { Text("\(p.title) \(Text(timerInterval: date...p.end, countsDown: true))") }
        } else if rain > 0 {
            Image(systemName: "cloud.rain.fill").font(.title3)
                .widgetLabel { Text("Rain delay \(rain) d") }
        } else if let n = c.next(after: date), !c.dialOff {
            Image(systemName: "drop").font(.title3)
                .widgetLabel { Text("\(n.date.formatted(.dateTime.weekday(.abbreviated))) \(time(n.date))") }
        } else {
            Image(systemName: "drop").font(.title3)
                .widgetLabel { Text("Nothing scheduled") }
        }
    }
    #endif

    private func dayText(_ d: Date) -> String {
        let cal = Calendar.current
        if cal.isDate(d, inSameDayAs: date) { return "Today" }
        if let t = cal.date(byAdding: .day, value: 1, to: date), cal.isDate(d, inSameDayAs: t) { return "Tomorrow" }
        return d.formatted(.dateTime.weekday(.wide))
    }
    private func time(_ d: Date) -> String { d.formatted(date: .omitted, time: .shortened) }
}

extension Schedule.Start {
    /// When this watering should be done, by its run times.
    public var end: Date { date.addingTimeInterval(TimeInterval(max(seconds, 60))) }
}

extension HomeSnapshot.Controller {
    /// The moments a small widget's look changes: now, each step's start and end, and each upcoming watering. A
    /// timeline needs an entry at each (the countdowns in between run by themselves).
    public func moments(from now: Date, limit: Int = 40) -> [Date] {
        var t: Set<Date> = [now]
        for s in steps where s.end > now { if s.start > now { t.insert(s.start) }; t.insert(s.end) }
        for u in upcoming.prefix(6) where u.date > now { t.insert(u.date); t.insert(u.date.addingTimeInterval(TimeInterval(max(u.seconds, 60)))) }
        // the rain delay counts down a day at a time: midnight
        if rainDelayDays > 0, let m = Calendar.current.date(byAdding: .day, value: 1, to: Calendar.current.startOfDay(for: now)) { t.insert(m) }
        return Array(t.sorted().prefix(limit))
    }

    /// For the watch's Smart Stack: high while watering, rising in the hour before a watering, low otherwise.
    public func relevance(at date: Date) -> Float {
        if watering(at: date) != nil || planned(at: date) != nil { return 1 }
        if let n = next(after: date), n.date.timeIntervalSince(date) < 3600, rainDelay(at: date) == 0, !dialOff { return 0.6 }
        return 0.05
    }
}
#endif
