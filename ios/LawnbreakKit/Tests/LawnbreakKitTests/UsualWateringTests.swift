import XCTest
@testable import LawnbreakKit

final class UsualWateringTests: XCTestCase {
    private func zone(_ heads: String, _ rate: Double, bucket: Double) throws -> SmartState.Zone {
        try JSONDecoder().decode(SmartState.Zone.self, from: Data("""
        {"zone":1,"on":true,"rate_in_hr":\(rate),"heads":"\(heads)","plant":"tall_fescue","soil":"loam","sun":"full",
         "adjust":1,"deficit_in":0,"bucket_in":\(bucket),"kc":0.8}
        """.utf8))
    }

    func testUnusualRates() {
        for r in [0.25, 0.4, 0.5, 1.0, 1.5, 2.0] { XCTAssertFalse(SprinklerRate.unusual(r), "\(r)") }
        for r in [1.5, 0.5, 0.4, 1.0] {   // every usual rate with its decimal misplaced
            XCTAssertTrue(SprinklerRate.unusual(r / 10)); XCTAssertTrue(SprinklerRate.unusual(r * 10))
        }
    }

    func testDripStaysDrip() {
        XCTAssertEqual(SprinklerRate.heads(measured: "drip"), "drip")
        XCTAssertEqual(SprinklerRate.heads(measured: "bubbler"), "bubbler")
        XCTAssertEqual(SprinklerRate.heads(measured: "spray"), "measured")
        XCTAssertEqual(SprinklerRate.heads(measured: nil), "measured")
    }

    func testUsualMinutes() throws {
        XCTAssertEqual(try zone("spray", 1.5, bucket: 1.2).usualMinutes, 25)
        XCTAssertFalse(try zone("spray", 1.5, bucket: 1.2).usualIsTooLong)
        XCTAssertEqual(try zone("measured", 0.15, bucket: 1.2).usualMinutes, 253)
        XCTAssertTrue(try zone("measured", 0.15, bucket: 1.2).usualIsTooLong)
        XCTAssertEqual(try zone("bubbler", 1, bucket: 3.6).usualMinutes, 63)   // an inch at most
        XCTAssertNil(try zone("", 0, bucket: 1.2).usualMinutes)
    }
}
