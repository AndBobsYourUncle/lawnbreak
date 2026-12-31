import Foundation
import Testing
@testable import LawnbreakKit

struct SetupLinkTests {
    @Test func piecesGoBackTogether() throws {
        for size in [0, 1, 19, 20, 181, 600] {
            let message = Data((0..<size).map { UInt8($0 % 251) })
            for max in [20, 182, 509] {
                var m = BluetoothMessage()
                var whole: Data?
                let pieces = BluetoothMessage.pieces(message, max: max)
                for (i, p) in pieces.enumerated() {
                    #expect(p.count <= max)
                    whole = m.add(p)
                    #expect((whole != nil) == (i == pieces.count - 1))
                }
                #expect(whole == message)
            }
        }
    }

    @Test func aPieceWithNoStartIsDropped() {
        var m = BluetoothMessage()
        #expect(m.add(Data([2, 65])) == nil && m.add(Data()) == nil)
        #expect(m.add(Data([3, 65])) == Data([65]))
    }

    @Test func requestsAndReplies() throws {
        #expect(try BluetoothMessage.request("GET", "/api/wifi", json: nil) == Data("GET /api/wifi\n\n".utf8))
        #expect(try BluetoothMessage.body(Data("200\n{}".utf8)) == Data("{}".utf8))
        #expect(throws: ModuleError.self) { try BluetoothMessage.body(Data("401\n{\"error\":\"no\"}".utf8)) }
        #expect(throws: ModuleError.self) { try BluetoothMessage.body(Data("junk".utf8)) }
    }
}
