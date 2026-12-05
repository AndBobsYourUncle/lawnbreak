import CryptoKit
import Foundation
import Testing
@testable import LawnbreakKit

/// The firmware seals, the phone opens: a record produced by the module's own code (firmware core/alerts.cpp),
/// with a fixed phone key and nonce, must open here to the same message.
@Suite struct AlertCryptoTests {
    let phonePriv = "0f914e18cad23c8b7dbd78975783122dd93074f9a33945f3265f86b78ed15155"
    let boxPub = "d242867001c660ce4cf2732ea95c7ff14381f32e3fd30c9ba9625b3322d2479b19f56adf7e454b16093396734f7dd299f29176409c31ce54ad4d7b957100d291"
    let payload = "BwcHBwcHBwcHBwcHIQI6o5I1MGRHG9bryIK8IeGOdDTw2ZMwYnqxcbj82pvpvrt/4Mq7FwqVkBhQDeULnSVpqPROHxvCTrAGC2S7/2okBQ53Y2jx2KTPd8PXnwSow0beEfQaZ0ua5gpdf2gkXM2Y/vhVUAkWFo87O0EpFxZ7cxpZ1iuCpAB8cdvWGHe6PfYYRNFW3rq4omBds7Zd8ej+ZwlMvg=="

    func hex(_ s: String) -> Data { Data(stride(from: 0, to: s.count, by: 2).map { UInt8(s.dropFirst($0).prefix(2), radix: 16)! }) }

    @Test func opensWhatTheModuleSealed() throws {
        let phone = try P256.KeyAgreement.PrivateKey(rawRepresentation: hex(phonePriv))
        let key = try AlertCrypto.key(phone: phone, box: hex(boxPub), moduleID: "lb-test01")
        let m = try #require(AlertCrypto.open(payload, key: key))
        #expect(m["title"] as? String == "Home: test alert")
        #expect(m["body"] as? String == "If this reached your phone, alerts work.")
        #expect(m["kind"] as? String == "test")
        #expect(m["controllerID"] as? String == "lb-test01")
        #expect((m["at"] as? NSNumber)?.intValue == 1795670464)
    }

    @Test func otherKeysCantOpenIt() throws {
        let phone = try P256.KeyAgreement.PrivateKey(rawRepresentation: hex(phonePriv))
        let right = try AlertCrypto.key(phone: phone, box: hex(boxPub), moduleID: "lb-test01")
        let wrongModule = try AlertCrypto.key(phone: phone, box: hex(boxPub), moduleID: "lb-other")
        let stranger = try AlertCrypto.key(phone: P256.KeyAgreement.PrivateKey(), box: hex(boxPub), moduleID: "lb-test01")
        #expect(AlertCrypto.open(payload, key: wrongModule) == nil)
        #expect(AlertCrypto.open(payload, key: stranger) == nil)
        let found = AlertCrypto.open(payload, keys: [("a", stranger), ("home", right)])
        #expect(found?.id == "home")
        var bad = Data(base64Encoded: payload)!
        bad[20] ^= 1
        #expect(AlertCrypto.open(bad.base64EncodedString(), key: right) == nil, "a changed byte fails the tag")
    }
}
