import CryptoKit
import Foundation
import Testing
@testable import LawnbreakKit

@Suite struct ModuleBackupTests {
    let backup = ModuleBackup(id: "lb-0000000000aa", name: "Smith", at: 5, contents: Data("box\tsecret-key\n".utf8), photos: [7: Data([0xFF, 0xD8, 0xFF])])

    @Test func theFileNeedsItsPassword() throws {
        let f = try backup.file(password: "garden höse")
        #expect(f.range(of: Data("secret-key".utf8)) == nil && f.range(of: Data("Smith".utf8)) == nil)
        #expect(try ModuleBackup(file: f, password: "garden ho\u{308}se") == backup)
        #expect(throws: ModuleBackup.Failure.password) { try ModuleBackup(file: f, password: "garden hose") }
        #expect(throws: ModuleBackup.Failure.notABackup) { try ModuleBackup(file: Data("hello".utf8), password: "x") }
        #expect(throws: ModuleBackup.Failure.newer) { try ModuleBackup(file: Data("{\"lawnbreak_backup\":2}".utf8), password: "x") }
    }

    @Test func sealedToThePhoneOpensThere() throws {
        let key = P256.KeyAgreement.PrivateKey(), big = Data((0..<100_001).map { UInt8($0 % 251) })
        let sealed = try Seal.seal(big, toBox: key.publicKey.rawRepresentation.map { String(format: "%02x", $0) }.joined())
        #expect(try Seal.open(sealed, with: key) == big)
        #expect(throws: (any Error).self) { try Seal.open(sealed, with: P256.KeyAgreement.PrivateKey()) }
    }
}
