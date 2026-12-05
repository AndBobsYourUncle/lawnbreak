import Foundation
import Testing
@testable import LawnbreakKit

/// Schedule.upcoming: what the widgets, Siri and Today say about the next watering.
@Suite struct ScheduleTests {
    func prog(_ l: String, mins: Int, starts: [String], days: [Bool], paused: Bool = false) -> Program {
        var j: [String: Any] = ["program": l, "seasonal_pct": 100, "mode": "custom", "mode_raw": 0, "days": days, "cycle_days": 1,
                                "days_left": 0, "starts": paused ? [] : starts,
                                "run_times": [["zone": 1, "name": "Zone 1", "seconds": mins * 60]], "total_s": mins * 60]
        if paused { j["paused"] = ["since": 0, "note": "", "starts": starts] }
        return try! JSONDecoder().decode(Program.self, from: JSONSerialization.data(withJSONObject: j))
    }

    @Test func upcoming() {
        var cal = Calendar(identifier: .gregorian)
        cal.timeZone = TimeZone(identifier: "UTC")!
        let wed8 = cal.date(from: DateComponents(year: 2026, month: 11, day: 25, hour: 8))!   // Wednesday 8:00
        let monWedFri = [false, true, false, true, false, true, false]
        let a = prog("A", mins: 45, starts: ["07:00", "19:00"], days: monWedFri)
        let b = prog("B", mins: 30, starts: ["06:00"], days: [Bool](repeating: true, count: 7), paused: true)

        let s = Schedule.upcoming([a, b], from: wed8, limit: 3, cal: cal)
        #expect(s.map(\.program) == ["A", "A", "A"], "a paused program never starts")
        #expect(s.first?.date == cal.date(from: DateComponents(year: 2026, month: 11, day: 25, hour: 19)), "today's 7:00 has gone; 19:00 is next")
        #expect(s.dropFirst().first?.date == cal.date(from: DateComponents(year: 2026, month: 11, day: 27, hour: 7)), "then Friday")
        #expect(s.first?.seconds == 45 * 60)

        let delayed = Schedule.upcoming([a], rainDelayDays: 2, from: wed8, limit: 1, cal: cal)
        #expect(delayed.first?.date == cal.date(from: DateComponents(year: 2026, month: 11, day: 27, hour: 7)),
                "a 2-day rain delay skips today and tomorrow")
        #expect(Schedule.upcoming([a], dialOff: true, from: wed8, cal: cal).isEmpty, "dial at Off: nothing starts")
    }
}
