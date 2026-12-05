import Foundation
import Testing
@testable import LawnbreakKit

@Suite struct FleetPlanTests {
    /// Each check is its own expectation, with the message saying what should hold.
    func check(_ ok: Bool, _ what: String) { #expect(ok, Comment(rawValue: what)) }

    func prog(_ l: String, tag: String?, runs: [Int], starts: [String] = [], mode: String = "custom",
              days: [Bool] = [false, true, false, true, false, true, false], seasonal: Int = 100) -> Program {
        let rt = runs.enumerated().map { ["zone": $0.offset + 1, "name": "Zone \($0.offset + 1)", "seconds": $0.element * 60] as [String: Any] }
        let j: [String: Any] = ["program": l, "seasonal_pct": seasonal, "mode": mode, "mode_raw": 0, "days": days, "cycle_days": 1,
                                "days_left": 0, "starts": starts, "run_times": rt, "total_s": runs.reduce(0, +) * 60, "tag": tag ?? ""]
        return try! JSONDecoder().decode(Program.self, from: JSONSerialization.data(withJSONObject: j))
    }

    @Test func everything() {



        var lawn = FleetPlan(tag: "Lawn")
        lawn.timing = .finishBy
        lawn.minutes = 8 * 60

        // one lawn program, 60 min: starts 7:00
        var s = FleetScheduler.slots(for: lawn, programs: [prog("A", tag: "Lawn", runs: [15, 15, 15, 15])])
        check(s == [.init(program: "A", start: 7 * 60, duration: 60, problem: nil)], "single lawn finishes at 8:00 → starts 7:00 (got \(s))")

        // seasonal from the plan: 50% → 30 min → 7:30
        lawn.seasonal = 50
        s = FleetScheduler.slots(for: lawn, programs: [prog("A", tag: "Lawn", runs: [15, 15, 15, 15])])
        check(s.first?.start == 7 * 60 + 30, "plan seasonal 50% halves the run → 7:30")
        lawn.seasonal = nil

        // program's own seasonal 120% when the plan leaves it: 72 min → 6:48
        s = FleetScheduler.slots(for: lawn, programs: [prog("A", tag: "Lawn", runs: [15, 15, 15, 15], seasonal: 120)])
        check(s.first?.start == 6 * 60 + 48, "program seasonal 120% → 6:48")

        // two lawn programs on one controller chain back to back: A runs first, B finishes at 8:00
        s = FleetScheduler.slots(for: lawn, programs: [prog("A", tag: "Lawn", runs: [30]), prog("B", tag: "Lawn", runs: [20])])
        check(s.first { $0.program == "B" }?.start == 7 * 60 + 40 && s.first { $0.program == "A" }?.finish == 7 * 60 + 40,
              "two lawn programs chain: B 7:40-8:00, A ends 7:40 (got \(s))")

        // a non-fleet program already at 7:30-7:50 on shared days pushes the lawn earlier
        s = FleetScheduler.slots(for: lawn, programs: [prog("A", tag: "Lawn", runs: [30]), prog("C", tag: nil, runs: [20], starts: ["07:30"])])
        check(s.first?.finish == 7 * 60 + 30, "lawn finishes before the local program at 7:30 (got \(s))")

        // ...but not if that program waters on other days only
        s = FleetScheduler.slots(for: lawn, programs: [prog("A", tag: "Lawn", runs: [30]),
                                                        prog("C", tag: nil, runs: [20], starts: ["07:30"], days: [true, false, true, false, true, false, true])])
        check(s.first?.finish == 8 * 60, "a program on different weekdays doesn't move the lawn")

        // odd vs even never collide
        var oddLawn = lawn; oddLawn.mode = "odd"
        s = FleetScheduler.slots(for: oddLawn, programs: [prog("A", tag: "Lawn", runs: [30]), prog("C", tag: nil, runs: [20], starts: ["07:30"], mode: "even")])
        check(s.first?.finish == 8 * 60, "odd-day lawn ignores an even-day program")

        // can't fit before midnight: refused with a reason
        var early = lawn; early.minutes = 30
        s = FleetScheduler.slots(for: early, programs: [prog("A", tag: "Lawn", runs: [45])])
        check(s.first?.start == nil && (s.first?.problem ?? "").contains("can't finish by"), "45 min can't finish by 0:30 → refused")

        // no run times → refused
        s = FleetScheduler.slots(for: lawn, programs: [prog("A", tag: "Lawn", runs: [0, 0])])
        check(s.first?.problem != nil, "program with no run times refused")

        // start-at timing ignores durations
        var at6 = lawn; at6.timing = .startAt; at6.minutes = 6 * 60
        s = FleetScheduler.slots(for: at6, programs: [prog("A", tag: "Lawn", runs: [33])])
        check(s.first?.start == 6 * 60 && s.first?.finish == 6 * 60 + 33, "start-at 6:00")

        // applying writes days + one start, keeps run times; the schedule key then matches
        let p = prog("B", tag: "Lawn", runs: [10, 0, 25], starts: ["05:00", "19:00"], mode: "odd")
        let slot = FleetScheduler.slots(for: lawn, programs: [p])[0]
        var q = FleetScheduler.applying(lawn, slot: slot, to: p)!
        check(q.starts == ["07:25"] && q.mode == "custom" && q.days == lawn.days && q.run_times == p.run_times, "applied program: 07:25, plan days, run times kept")
        q.applied = q.scheduleKey
        check(q.followsFleet, "follows the fleet right after applying")
        q.starts = ["07:30"]
        check(!q.followsFleet, "a local edit detaches it")
    }
}
