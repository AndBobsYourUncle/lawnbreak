import Foundation

/// Finds programs that would water at the same time on the same day. The controller waters one zone at a
/// time, so it quietly queues the later program: nothing breaks, but it starts late, finishes late, and the
/// times on screen stop being true. Back to back is fine; overlapping by a minute isn't.
public enum Overlaps {
    public struct Clash: Equatable, Identifiable {
        public let first: String       // the program that starts first ("A")
        public let second: String      // the one that would have to wait (may be the same, for two close start times)
        public let from: Int           // minutes after midnight: when the second would start
        public let until: Int          // when the first is done
        public var weekdays: Set<Int>  // 0 = Sunday, the weekdays it happens on within the horizon
        public var next: Date          // the first date it happens
        public var id: String { "\(first)\(second)\(from)" }
    }

    /// Does `p` water on `day` (`offset` days from today)? Same rules as the controller's day modes.
    public static func runs(_ p: Program, on day: Date, offset: Int, cal: Calendar = .current) -> Bool {
        let dom = cal.component(.day, from: day)
        switch p.mode {
        case "odd": return dom % 2 == 1 && dom != 31
        case "even": return dom % 2 == 0
        case "cyclic": return offset >= p.days_left && (offset - p.days_left) % max(p.cycle_days, 1) == 0
        default: return p.days[cal.component(.weekday, from: day) - 1]
        }
    }

    /// Minutes one program waters per start, after its seasonal adjust (rounded up, like the module).
    public static func minutes(_ p: Program) -> Int { (p.adjustedTotal + 59) / 60 }

    public static func find(_ programs: [Program], from start: Date = Date(), days: Int = 14, cal: Calendar = .current) -> [Clash] {
        var found: [String: Clash] = [:]
        let today = cal.startOfDay(for: start)
        for offset in 0..<days {
            guard let day = cal.date(byAdding: .day, value: offset, to: today) else { continue }
            var slots: [(p: String, s: Int, e: Int)] = []
            for p in programs where p.isScheduled && p.paused == nil && runs(p, on: day, offset: offset, cal: cal) {
                let len = minutes(p)
                guard len > 0 else { continue }
                for s in p.startMinutes { slots.append((p.program, s, s + len)) }
            }
            slots.sort { ($0.s, $0.p) < ($1.s, $1.p) }
            for i in slots.indices {
                for j in slots.indices where j > i && slots[j].s < slots[i].e {
                    let key = "\(slots[i].p)\(slots[j].p)\(slots[j].s)"
                    let wd = cal.component(.weekday, from: day) - 1
                    if var c = found[key] {
                        c.weekdays.insert(wd)
                        found[key] = c
                    } else {
                        found[key] = Clash(first: slots[i].p, second: slots[j].p, from: slots[j].s, until: slots[i].e,
                                           weekdays: [wd], next: day)
                    }
                }
            }
        }
        return found.values.sorted { ($0.next, $0.from) < ($1.next, $1.from) }
    }

    /// "Mondays and Thursdays", "every day", or "Fri, Nov 27" when it depends on the date.
    public static func when(_ c: Clash, _ programs: [Program]) -> String {
        let dateBased = programs.contains { ($0.program == c.first || $0.program == c.second) && $0.mode != "custom" }
        if dateBased { return "starting " + c.next.formatted(.dateTime.weekday(.abbreviated).month(.abbreviated).day()) }
        if c.weekdays.count == 7 { return "every day" }
        let names = ["Sundays", "Mondays", "Tuesdays", "Wednesdays", "Thursdays", "Fridays", "Saturdays"]
        let list = c.weekdays.sorted().map { names[$0] }
        return "on " + (list.count == 1 ? list[0] : list.dropLast().joined(separator: ", ") + " and " + list.last!)
    }

    public struct Fix: Equatable {
        public let order: [String]
        public let ownDays: [String]
        public let moving: String   // the program that joins the order
        public let after: String    // the one it will start after
    }

    /// The one-tap fix: the program that isn't in the run order joins it. With the same days as the order's
    /// first program it goes straight after the one it clashed with; with days of its own it goes at the end,
    /// so it never delays the others on days it doesn't run. nil when there's no such move (both already in
    /// the order, the other is outside an existing order, or it's one program's own start times).
    public static func fix(_ c: Clash, programs: [Program], order: [String], ownDays: [String]) -> Fix? {
        guard c.first != c.second else { return nil }
        let (x, y): (String, String)
        if !order.contains(c.second) { (x, y) = (c.second, c.first) }
        else if !order.contains(c.first) { (x, y) = (c.first, c.second) }
        else { return nil }
        guard let px = programs.first(where: { $0.program == x }) else { return nil }
        var o = order
        if o.isEmpty { o = [y] } else if !o.contains(y) { return nil }
        guard let lead = programs.first(where: { $0.program == o[0] }) else { return nil }
        let own = px.mode != lead.mode || px.days != lead.days || px.cycle_days != lead.cycle_days
        if own || o.count == 1 { o.append(x) } else { o.insert(x, at: o.firstIndex(of: y)! + 1) }
        let after = o[o.firstIndex(of: x)! - 1]
        return Fix(order: o, ownDays: own ? ownDays + [x] : ownDays, moving: x, after: after)
    }
}
