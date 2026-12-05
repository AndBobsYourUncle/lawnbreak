import Foundation
import Testing
@testable import LawnbreakKit

@Suite struct RulesTests {
    /// Each check is its own expectation, with the message saying what should hold.
    func check(_ ok: Bool, _ what: String) { #expect(ok, Comment(rawValue: what)) }

    func plain(_ s: String?) -> String? { s?.replacingOccurrences(of: "\u{202F}", with: " ") }   // iOS puts a narrow space before AM/PM

    func prog(_ l: String, mins: Int, starts: [String], days: [Bool] = [false, true, false, true, false, true, true], mode: String = "custom",
              name: String = "") -> Program {
        let j: [String: Any] = ["program": l, "seasonal_pct": 100, "mode": mode, "mode_raw": 0, "days": days, "cycle_days": 1, "days_left": 0,
                                "starts": starts, "run_times": [["zone": 1, "name": "Zone 1", "seconds": mins * 60]], "total_s": mins * 60, "name": name]
        return try! JSONDecoder().decode(Program.self, from: JSONSerialization.data(withJSONObject: j))
    }

    @Test func everything() {

        let A = prog("A", mins: 45, starts: ["07:00"], name: "Back lawn")
        let B = prog("B", mins: 40, starts: ["07:45"], name: "Side beds")
        let tueSat = WateringRules(label: "Hillsboro summer", days: "weekdays", weekdays: 0b100_0100)   // Tue (2) + Sat (6)

        // no rules: nothing to say
        check(RuleCheck.check([A, B], rules: WateringRules(), order: ["A", "B"], ownDays: []).isEmpty, "no rules, no issues")

        // allowed days: the owner's A runs Mon/Wed/Fri/Sat; B follows on A's days, so only A is flagged
        var i = RuleCheck.check([A, B], rules: tueSat, order: ["A", "B"], ownDays: [])
        check(i.count == 1 && i[0].program == "A" && i[0].title == "Back lawn waters on Mon, Wed and Fri", "A flagged for Mon, Wed, Fri (got \(i.map(\.title)))")
        check(i.first?.detail == "Hillsboro summer allows Tue and Sat.", "says what's allowed (got \(i.first?.detail ?? ""))")
        check(i.first?.fix == .days(program: "A", mode: "custom", days: [false, false, true, false, false, false, true]) && i.first?.fixTitle == "Water on Tue and Sat instead",
              "fix: water on Tue and Sat")
        // a follower with its own days is checked on its own
        let Bown = prog("B", mins: 40, starts: ["07:45"], days: [false, true, false, false, false, false, false], name: "Side beds")
        i = RuleCheck.check([A, Bown], rules: tueSat, order: ["A", "B"], ownDays: ["B"])
        check(i.map(\.program) == ["A", "B"], "own-days follower flagged separately")
        // odd/even by address: a weekly schedule lands on both, so it's flagged; an odd program on odd rules is fine
        let odd = WateringRules(days: "odd")
        check(RuleCheck.check([A], rules: odd, order: [], ownDays: []).first?.fix == .days(program: "A", mode: "odd", days: A.days), "weekly vs odd dates: switch to odd")
        check(RuleCheck.check([prog("C", mins: 20, starts: ["06:00"], mode: "odd")], rules: odd, order: [], ownDays: []).isEmpty, "odd on odd: fine")
        check(RuleCheck.check([prog("C", mins: 20, starts: ["06:00"], mode: "odd")], rules: tueSat, order: [], ownDays: []).first?.title == "Program C waters on odd days",
              "odd dates vs weekday rules: flagged")

        // the window: no watering 08:00-18:00; A then B runs 7:00-8:25, so the run order is moved to finish by 8:00
        let day = WateringRules(label: "Hillsboro summer", no_from: 8 * 60, no_to: 18 * 60)
        i = RuleCheck.check([A, B], rules: day, order: ["A", "B"], ownDays: [])
        check(i.count == 1 && plain(i[0].title) == "Back lawn → Side beds runs 7:00 AM–8:25 AM", "the whole run order is checked (got \(i.map(\.title)))")
        check(i.first?.fix == .starts(program: "A", starts: ["06:35"]) && plain(i.first?.fixTitle) == "Start at 6:35 AM, done by 8:00 AM", "fix: start A at 6:35 (got \(String(describing: i.first?.fix)))")
        // fits before the window: fine
        check(RuleCheck.check([A, B], rules: WateringRules(no_from: 10 * 60, no_to: 18 * 60), order: ["A", "B"], ownDays: []).isEmpty, "done by 8:25, window from 10: fine")
        // fits before the window: the latest start that's done in time
        let long = prog("D", mins: 120, starts: ["05:00"])
        i = RuleCheck.check([long], rules: WateringRules(no_from: 6 * 60, no_to: 20 * 60), order: [], ownDays: [])
        check(i.first?.fix == .starts(program: "D", starts: ["04:00"]), "2 h before a 6:00 window: start at 4:00")
        // can't fit before (window from 1:00): start when it closes
        i = RuleCheck.check([long], rules: WateringRules(no_from: 60, no_to: 20 * 60), order: [], ownDays: [])
        check(i.first?.fix == .starts(program: "D", starts: ["20:00"]), "can't finish before 1:00: start at 8:00 PM")
        // a window over midnight (22:00-05:00)
        check(WateringRules(no_from: 22 * 60, no_to: 5 * 60).hitsWindow(4 * 60 + 30, 5 * 60 + 10), "4:30-5:10 hits a 22:00-05:00 window")
        check(!WateringRules(no_from: 22 * 60, no_to: 5 * 60).hitsWindow(5 * 60, 6 * 60), "5:00-6:00 doesn't")
    }
}
