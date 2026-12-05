import Foundation
import Testing
@testable import LawnbreakKit

@Suite struct OverlapsTests {
    /// Each check is its own expectation, with the message saying what should hold.
    func check(_ ok: Bool, _ what: String) { #expect(ok, Comment(rawValue: what)) }

    func prog(_ l: String, mins: Int, starts: [String], days: [Bool] = [false, true, false, true, false, true, true], mode: String = "custom",
              paused: Bool = false) -> Program {
        var j: [String: Any] = ["program": l, "seasonal_pct": 100, "mode": mode, "mode_raw": 0, "days": days, "cycle_days": 1,
                                "days_left": 0, "starts": paused ? [] : starts,
                                "run_times": [["zone": 1, "name": "Zone 1", "seconds": mins * 60]], "total_s": mins * 60]
        if paused { j["paused"] = ["since": 0, "note": "", "starts": starts] }
        return try! JSONDecoder().decode(Program.self, from: JSONSerialization.data(withJSONObject: j))
    }

    @Test func everything() {


        var cal = Calendar(identifier: .gregorian)
        cal.timeZone = TimeZone(identifier: "UTC")!
        let wed = cal.date(from: DateComponents(year: 2026, month: 11, day: 25))!   // a Wednesday

        // the owner's controller after the fix: A 7:00 for 45, B 7:45 for 40 → back to back, no clash
        var c = Overlaps.find([prog("A", mins: 45, starts: ["07:00"]), prog("B", mins: 40, starts: ["07:45"])], from: wed, cal: cal)
        check(c.isEmpty, "back to back is not an overlap (got \(c))")

        // B a minute early: clash on A's days
        c = Overlaps.find([prog("A", mins: 45, starts: ["07:00"]), prog("B", mins: 40, starts: ["07:44"])], from: wed, cal: cal)
        check(c.count == 1 && c[0].first == "A" && c[0].second == "B" && c[0].from == 7 * 60 + 44 && c[0].until == 7 * 60 + 45,
              "a minute of overlap is caught (got \(c))")
        check(c.first?.weekdays == [1, 3, 5, 6], "on Mon, Wed, Fri, Sat")
        check(c.first.map { Overlaps.when($0, []) } == "on Mondays, Wednesdays, Fridays and Saturdays", "said in words")

        // different days: no clash even at the same time
        let tueThu = [false, false, true, false, true, false, false]
        c = Overlaps.find([prog("A", mins: 45, starts: ["07:00"]), prog("D", mins: 30, starts: ["07:00"], days: tueThu)], from: wed, cal: cal)
        check(c.isEmpty, "same time, different days: fine")

        // partly shared days: only the shared ones
        let monThu = [false, true, false, false, true, false, false]
        c = Overlaps.find([prog("A", mins: 45, starts: ["07:00"]), prog("D", mins: 30, starts: ["07:30"], days: monThu)], from: wed, cal: cal)
        check(c.count == 1 && c[0].weekdays == [1], "only Mondays clash (got \(c.first?.weekdays ?? []))")

        // one program's own two starts too close together
        c = Overlaps.find([prog("A", mins: 45, starts: ["07:00", "07:30"])], from: wed, cal: cal)
        check(c.count == 1 && c[0].first == "A" && c[0].second == "A", "a program's own starts overlapping")
        check(Overlaps.fix(c[0], programs: [prog("A", mins: 45, starts: ["07:00", "07:30"])], order: [], ownDays: []) == nil, "...has no order fix")

        // paused programs don't clash
        c = Overlaps.find([prog("A", mins: 45, starts: ["07:00"]), prog("B", mins: 40, starts: ["07:30"], paused: true)], from: wed, cal: cal)
        check(c.isEmpty, "a paused program doesn't clash")

        // odd days vs a weekly one: reported by date
        c = Overlaps.find([prog("A", mins: 45, starts: ["07:00"]), prog("C", mins: 20, starts: ["07:10"], mode: "odd")], from: wed, cal: cal)
        check(!c.isEmpty && Overlaps.when(c[0], [prog("C", mins: 20, starts: ["07:10"], mode: "odd")]).hasPrefix("starting "), "odd-day clash said by date")

        // the fix: the program outside the order joins it
        let progs = [prog("A", mins: 45, starts: ["07:00"]), prog("D", mins: 30, starts: ["07:30"], days: monThu)]
        c = Overlaps.find(progs, from: wed, cal: cal)
        var f = Overlaps.fix(c[0], programs: progs, order: [], ownDays: [])
        check(f?.order == ["A", "D"] && f?.ownDays == ["D"] && f?.after == "A", "fix: A then D, D keeps Mon/Thu (got \(String(describing: f)))")
        f = Overlaps.fix(c[0], programs: progs, order: ["A", "B"], ownDays: [])
        check(f?.order == ["A", "B", "D"] && f?.after == "B", "own days: joins at the end, so B isn't delayed on days D doesn't run")
        check(Overlaps.fix(c[0], programs: progs, order: ["B", "C"], ownDays: []) == nil, "no fix when A is outside an existing order")
        let same = [prog("A", mins: 45, starts: ["07:00"]), prog("B", mins: 40, starts: ["07:45"]), prog("E", mins: 10, starts: ["07:30"])]
        c = Overlaps.find(same, from: wed, cal: cal)
        f = Overlaps.fix(c[0], programs: same, order: ["A", "B"], ownDays: [])
        check(f?.order == ["A", "E", "B"] && f?.ownDays == [] && f?.after == "A", "same days: straight after the one it clashed with")
        // the clash is with the follower, and the outsider starts first: the outsider still joins
        let early = [prog("A", mins: 45, starts: ["07:00"]), prog("B", mins: 40, starts: ["07:45"]), prog("D", mins: 30, starts: ["07:40"], days: monThu)]
        let fixes = Set(Overlaps.find(early, from: wed, cal: cal).compactMap { Overlaps.fix($0, programs: early, order: ["A", "B"], ownDays: [])?.order })
        check(fixes == [["A", "B", "D"]], "every clash from one cause has the same fix (got \(fixes))")
    }
}
