import XCTest
@testable import LawnbreakKit

/// A watch face can't be woken by the phone, so during a scheduled watering it shows it from the schedule alone.
final class PlannedTests: XCTestCase {
    private func controller(steps: [WateringAttributes.Step] = [], rain: Int = 0, dialOff: Bool = false, at now: Date) -> HomeSnapshot.Controller {
        .init(id: "c", name: "Home", zones: [], programs: [], steps: steps, runLabel: "",
              upcoming: [.init(date: now.addingTimeInterval(-600), program: "A", title: "Back lawn", seconds: 2700),
                         .init(date: now.addingTimeInterval(86400), program: "A", title: "Back lawn", seconds: 2700)],
              rainDelayDays: rain, rainDelaySince: now, dialOff: dialOff, role: "owner", zoneLimit: [], updated: now)
    }

    func testInsideTheWindow() {
        let now = Date()
        XCTAssertEqual(controller(at: now).planned(at: now)?.title, "Back lawn")
        XCTAssertNil(controller(at: now).planned(at: now.addingTimeInterval(2200)))   // after 7:00 + 45 min
    }

    func testWhatTheModuleSaidWins() {
        let now = Date()
        let step = WateringAttributes.Step(zone: 3, name: "Zone 3", start: now, end: now.addingTimeInterval(120))
        XCTAssertNil(controller(steps: [step], at: now).planned(at: now))                   // real steps: shown instead
        XCTAssertNotNil(controller(steps: [step], at: now).planned(at: now.addingTimeInterval(200)))   // they ended: back to the plan
    }

    func testRainDelayAndDial() {
        let now = Date()
        XCTAssertNil(controller(rain: 2, at: now).planned(at: now))
        XCTAssertNil(controller(dialOff: true, at: now).planned(at: now))
    }
}
