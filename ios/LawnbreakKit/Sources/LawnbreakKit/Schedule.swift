import Foundation

/// When programs will start by themselves, worked out from the programs on the phone's clock (the controller
/// keeps the same clock). Used by Today's "Next watering", the fleet rows, the widgets and Siri.
public enum Schedule {
    public struct Start: Codable, Equatable, Hashable {
        public let date: Date
        public let program: String     // "A"-"D"
        public let title: String       // "Back lawn" or "Program A"
        public let seconds: Int        // watering time after the seasonal adjust
        public init(date: Date, program: String, title: String, seconds: Int) {
            self.date = date
            self.program = program
            self.title = title
            self.seconds = seconds
        }
    }

    /// The next `limit` starts after `now`, within `days` days. A rain delay skips its days; the dial at OFF
    /// means nothing starts.
    public static func upcoming(_ programs: [Program], rainDelayDays: Int = 0, dialOff: Bool = false, from now: Date = Date(),
                                days: Int = 15, limit: Int = 8, cal: Calendar = .current) -> [Start] {
        if dialOff { return [] }
        var out: [Start] = []
        let today = cal.startOfDay(for: now)
        for offset in 0..<days where offset >= rainDelayDays {
            guard let day = cal.date(byAdding: .day, value: offset, to: today) else { continue }
            for p in programs where p.isScheduled && Overlaps.runs(p, on: day, offset: offset, cal: cal) {
                for m in p.startMinutes {
                    guard let t = cal.date(byAdding: .minute, value: m, to: day), t > now else { continue }
                    out.append(Start(date: t, program: p.program, title: p.title, seconds: p.adjustedTotal))
                }
            }
            if out.count >= limit { break }
        }
        return Array(out.sorted { ($0.date, $0.program) < ($1.date, $1.program) }.prefix(limit))
    }
}
