import Foundation

/// Local watering rules (GET/PUT /api/rules): allowed days and a no-watering window, set for a place
/// (a city, an HOA) and copied to its controllers. The module stores them; this checks programs against them.
public struct WateringRules: Codable, Equatable {
    public var label = ""
    public var days = "any"        // any | weekdays | odd | even
    public var weekdays = 0        // bit 0 = Sunday
    public var no_from = -1        // no watering from..to, minutes after midnight; -1 = no window
    public var no_to = -1

    public init(label: String = "", days: String = "any", weekdays: Int = 0, no_from: Int = -1, no_to: Int = -1) {
        self.label = label
        self.days = days
        self.weekdays = weekdays
        self.no_from = no_from
        self.no_to = no_to
    }

    public var isEmpty: Bool { days == "any" && no_from < 0 }
    public var name: String { label.isEmpty ? "your watering rules" : label }
    public var allowedDays: [Bool] { (0..<7).map { weekdays & (1 << $0) != 0 } }

    public var daysSummary: String {
        switch days {
        case "odd": return "odd dates"
        case "even": return "even dates"
        case "weekdays":
            let names = ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"]
            let on = (0..<7).filter { weekdays & (1 << $0) != 0 }.map { names[$0] }
            return on.count == 1 ? on[0] : on.dropLast().joined(separator: ", ") + " and " + on.last!
        default: return "any day"
        }
    }

    /// Does [start, end) (minutes after midnight; end may pass midnight) touch the no-watering window?
    public func hitsWindow(_ start: Int, _ end: Int) -> Bool {
        guard no_from >= 0, no_to >= 0 else { return false }
        let blocked: [(Int, Int)] = no_from < no_to ? [(no_from, no_to)] : [(no_from, 1440), (0, no_to)]   // a window over midnight
        let run: [(Int, Int)] = end <= 1440 ? [(start, end)] : [(start, 1440), (0, end - 1440)]
        return blocked.contains { b in run.contains { r in r.0 < b.1 && b.0 < r.1 } }
    }
}

public enum RuleCheck {
    public enum Fix: Equatable {
        case days(program: String, mode: String, days: [Bool])   // water on the allowed days instead
        case starts(program: String, starts: [String])            // move a start time out of the window
    }
    public struct Issue: Identifiable, Equatable {
        public let program: String      // the program to change (the first of a run order)
        public let title: String        // "Back lawn waters on Mon, Wed and Fri"
        public let detail: String       // "Hillsboro allows Tue and Sat."
        public let fix: Fix?
        public let fixTitle: String
        public var id: String { program + title }
    }

    public static func check(_ programs: [Program], rules: WateringRules, order: [String], ownDays: [String]) -> [Issue] {
        guard !rules.isEmpty else { return [] }
        var out: [Issue] = []
        let live = programs.filter { $0.isScheduled && $0.paused == nil }
        let followers = Set(order.dropFirst())
        let title = { (p: Program) in p.title }

        // days: a program that sets its own days (not a follower on the first one's days)
        for p in live where !followers.contains(p.program) || ownDays.contains(p.program) {
            guard let bad = badDays(p, rules) else { continue }
            let fix: Fix = rules.days == "weekdays" ? .days(program: p.program, mode: "custom", days: rules.allowedDays)
                                                     : .days(program: p.program, mode: rules.days, days: p.days)
            out.append(Issue(program: p.program, title: "\(title(p)) waters \(bad)", detail: "\(rules.name.prefix(1).uppercased() + rules.name.dropFirst()) allow\(rules.label.isEmpty ? "" : "s") \(rules.daysSummary).",
                             fix: fix, fixTitle: "Water on \(rules.daysSummary) instead"))
        }

        // the window: each start of a program (or a whole run order, from its first program)
        guard rules.no_from >= 0 else { return out }
        let lead = order.first.flatMap { l in live.first { $0.program == l } }
        var groups: [(lead: Program, total: Int, names: String)] = []
        if let lead {
            let chain = order.compactMap { l in live.first { $0.program == l } }
            groups.append((lead, chain.reduce(0) { $0 + minutes($1) }, chain.map(\.title).joined(separator: " → ")))
        }
        for p in live where !order.contains(p.program) { groups.append((p, minutes(p), p.title)) }
        for g in groups {
            let starts = g.lead.startMinutes
            for s in starts where rules.hitsWindow(s, s + g.total) {
                let moved = place(g.total, rules, avoiding: starts.filter { $0 != s })
                let fix = moved.map { m in Fix.starts(program: g.lead.program, starts: starts.map { $0 == s ? hhmm(m) : hhmm($0) }.sorted()) }
                let window = "\(rules.no_from.clockText)–\(rules.no_to.clockText)"
                out.append(Issue(program: g.lead.program,
                                 title: "\(g.names) runs \(s.clockText)–\(((s + g.total) % 1440).clockText)",
                                 detail: "That's inside the no-watering hours (\(window)) of \(rules.name).",
                                 fix: fix,
                                 fixTitle: moved.map { m in m + g.total <= rules.no_from ? "Start at \(m.clockText), done by \(rules.no_from.clockText)" : "Start at \(m.clockText) instead" } ?? ""))
            }
        }
        return out
    }

    /// Minutes one program waters per start (seasonal adjust included), like the module.
    public static func minutes(_ p: Program) -> Int { (p.adjustedTotal + 59) / 60 }

    /// Which of the program's days break the rules, in words, or nil.
    public static func badDays(_ p: Program, _ r: WateringRules) -> String? {
        switch r.days {
        case "weekdays":
            if p.mode != "custom" { return "on \(p.daysSummary.lowercased())" }   // odd/even/every N land on any weekday
            let names = ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"]
            let bad = (0..<7).filter { p.days[$0] && !r.allowedDays[$0] }.map { names[$0] }
            if bad.isEmpty { return nil }
            return "on " + (bad.count == 1 ? bad[0] : bad.dropLast().joined(separator: ", ") + " and " + bad.last!)
        case "odd", "even":
            return p.mode == r.days ? nil : "on \(p.mode == "odd" ? "odd dates" : p.mode == "even" ? "even dates" : p.daysSummary)"
        default: return nil
        }
    }

    /// The latest start that finishes before the window opens; failing that, the first after it closes.
    public static func place(_ total: Int, _ r: WateringRules, avoiding others: [Int]) -> Int? {
        let before = r.no_from - total
        if before >= 0, !r.hitsWindow(before, before + total) { return before / 5 * 5 }
        let after = r.no_to
        if after + total <= 1440, !r.hitsWindow(after, after + total) { return (after + 4) / 5 * 5 }
        return nil
    }

    private static func hhmm(_ m: Int) -> String { String(format: "%02d:%02d", m / 60, m % 60) }
}
