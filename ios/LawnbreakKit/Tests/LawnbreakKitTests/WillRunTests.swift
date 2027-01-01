import XCTest
@testable import LawnbreakKit

/// When no program will run, the controller blinks its alarm light; the app says that's OK.
final class WillRunTests: XCTestCase {
    private func program(mode: String = "custom", day: Bool, starts: String = "\"06:20\"", seconds: Int = 660, paused: String = "null") throws -> Program {
        let json = """
        {"program":"D","seasonal_pct":100,"mode":"\(mode)","mode_raw":0,"days":[false,\(day),false,false,false,false,false],
         "cycle_days":3,"days_left":0,"starts":[\(starts)],"run_times":[{"zone":11,"name":"Lawn","seconds":\(seconds)}],
         "total_s":\(seconds),"paused":\(paused)}
        """
        return try JSONDecoder().decode(Program.self, from: Data(json.utf8))
    }

    func testWillRun() throws {
        XCTAssertTrue(try program(day: true).willRun)
        XCTAssertFalse(try program(day: false).willRun)                  // smart, nothing due
        XCTAssertTrue(try program(mode: "odd", day: false).willRun)      // its days aren't weekdays
        XCTAssertFalse(try program(day: true, starts: "").willRun)
        XCTAssertFalse(try program(day: true, seconds: 0).willRun)
        XCTAssertFalse(try program(day: true, paused: #"{"since":1,"note":"","starts":["06:20"]}"#).willRun)
    }
}
