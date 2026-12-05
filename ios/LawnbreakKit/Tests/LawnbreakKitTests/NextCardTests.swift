import Foundation
import Testing
@testable import LawnbreakKit

/// HomeSnapshot.Controller.nextCard: the Lock Screen card the app schedules ahead for the next program start.
@Suite struct NextCardTests {
    func prog(_ l: String, pct: Int, zones: [(Int, Int)], starts: [String]) -> Program {
        let j: [String: Any] = ["program": l, "seasonal_pct": pct, "mode": "custom", "mode_raw": 0, "days": [Bool](repeating: true, count: 7),
                                "cycle_days": 1, "days_left": 0, "starts": starts,
                                "run_times": zones.map { ["zone": $0.0, "name": "Zone \($0.0)", "seconds": $0.1] },
                                "total_s": zones.reduce(0) { $0 + $1.1 }]
        return try! JSONDecoder().decode(Program.self, from: JSONSerialization.data(withJSONObject: j))
    }

    func controller(_ programs: [Program], now: Date) -> HomeSnapshot.Controller {
        var c = HomeSnapshot.Controller(id: "c", name: "Home", zones: [.init(zone: 1, name: "Front lawn"), .init(zone: 3, name: "Beds")],
                                        programs: [], steps: [], runLabel: "", upcoming: [], rainDelayDays: 0, rainDelaySince: now,
                                        dialOff: false, role: "owner", zoneLimit: [], updated: now)
        c.schedule = programs
        c.upcoming = Schedule.upcoming(programs, from: now)
        return c
    }

    @Test func zoneByZone() {
        let now = Calendar.current.date(from: DateComponents(year: 2026, month: 11, day: 25, hour: 6))!
        let a = prog("A", pct: 50, zones: [(1, 600), (2, 0), (3, 1200)], starts: ["07:00"])
        let card = controller([a], now: now).nextCard(after: now)
        let seven = now.addingTimeInterval(3600)
        #expect(card?.at == seven)
        #expect(card?.state.steps.map(\.zone) == [1, 3], "a zone with no time is left out")
        #expect(card?.state.steps.map(\.name) == ["Front lawn", "Beds"])
        #expect(card?.state.steps.last?.start == seven.addingTimeInterval(300), "50% seasonal: zone 1 waters 5 minutes")
        #expect(card?.state.runEnd == seven.addingTimeInterval(300 + 600))
        #expect(card?.state.label == "Program A")
    }

    @Test func togetherAndNothing() {
        let now = Calendar.current.date(from: DateComponents(year: 2026, month: 11, day: 25, hour: 6))!
        let a = prog("A", pct: 100, zones: [(1, 60)], starts: ["07:00"])
        let b = prog("B", pct: 100, zones: [(3, 120)], starts: ["07:00"])
        let card = controller([a, b], now: now).nextCard(after: now)
        #expect(card?.state.steps.map(\.zone) == [1, 3], "programs starting together run one after another")
        #expect(card?.state.label == "Program A → Program B")
        var off = controller([a], now: now)
        off.upcoming = []
        #expect(off.nextCard(after: now) == nil, "nothing scheduled: no card")
        // the same inputs give the same card, so a scheduled one isn't cancelled and rescheduled for nothing
        #expect(controller([a, b], now: now).nextCard(after: now)?.state == card?.state)
    }

    /// The run order starts B as A ends (B's start is A's end): one card for both, a row per program, and while
    /// A waters the next card is the following day's, not B on a card of its own.
    @Test func backToBack() {
        let now = Calendar.current.date(from: DateComponents(year: 2026, month: 11, day: 25, hour: 6))!
        let a = prog("A", pct: 100, zones: [(1, 1800), (3, 900)], starts: ["07:00"])
        let b = prog("B", pct: 100, zones: [(3, 1200)], starts: ["07:45"])
        let c = prog("C", pct: 100, zones: [(1, 600)], starts: ["09:00"])
        var ctl = controller([a, b, c], now: now)
        let card = ctl.nextCard(after: now)
        let seven = now.addingTimeInterval(3600)
        #expect(card?.state.steps.map(\.zone) == [1, 3, 3])
        #expect(card?.state.programs == ["Program A", "Program B"], "C starts later, on its own card")
        #expect(card?.state.label == "Program A → Program B")
        #expect(card?.state.runEnd == seven.addingTimeInterval(2700 + 1200))
        // A watering now: B belongs to A's card, so the next card is C's
        ctl.steps = card!.state.steps.filter { $0.program == "Program A" }
        let during = seven.addingTimeInterval(600)
        #expect(ctl.nextCard(after: during)?.state.label == "Program C")
        // and A's card picks B up from A's end
        #expect(ctl.scheduledSteps(from: seven.addingTimeInterval(2700), after: during).map(\.program) == ["Program B"])
    }
}
