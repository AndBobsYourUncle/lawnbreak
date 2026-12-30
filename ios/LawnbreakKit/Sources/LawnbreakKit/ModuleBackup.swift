import CommonCrypto
import CryptoKit
import Foundation

/// A whole module, to put on another one (docs/moving-a-module.md). It holds the module's private keys and passwords, so
/// as a file it's always encrypted with a password.
public struct ModuleBackup: Codable, Equatable {
    public var id: String
    public var name: String
    public var at: Int
    public var contents: Data        // the module's own (firmware/core/api_backup.cpp)
    public var photos: [Int: Data]   // valve boxes', by box

    public enum Failure: LocalizedError {
        case notABackup, newer, password
        public var errorDescription: String? {
            switch self {
            case .notABackup: "That file isn't a Lawnbreak backup."
            case .newer: "That backup is from a newer version of the app. Update the app first."
            case .password: "That password doesn't open this backup."
            }
        }
    }

    private struct File: Codable {
        var lawnbreak_backup = 1
        var rounds: Int
        var salt: Data
        var sealed: Data
    }
    public static let minPassword = 8
    static let rounds = 600_000

    public func file(password: String) throws -> Data {
        var salt = Data(count: 16)
        _ = salt.withUnsafeMutableBytes { SecRandomCopyBytes(kSecRandomDefault, 16, $0.baseAddress!) }
        let box = try ChaChaPoly.seal(JSONEncoder().encode(self), using: Self.key(password, salt, Self.rounds))
        return try JSONEncoder().encode(File(rounds: Self.rounds, salt: salt, sealed: box.combined))
    }

    public init(file: Data, password: String) throws {
        struct Version: Codable { var lawnbreak_backup: Int }
        guard let v = try? JSONDecoder().decode(Version.self, from: file) else { throw Failure.notABackup }
        guard v.lawnbreak_backup == 1 else { throw Failure.newer }
        guard let f = try? JSONDecoder().decode(File.self, from: file), (1...10_000_000).contains(f.rounds) else { throw Failure.notABackup }
        guard let box = try? ChaChaPoly.SealedBox(combined: f.sealed), let plain = try? ChaChaPoly.open(box, using: Self.key(password, f.salt, f.rounds)) else { throw Failure.password }
        self = try JSONDecoder().decode(ModuleBackup.self, from: plain)
    }

    public init(id: String, name: String, at: Int, contents: Data, photos: [Int: Data]) {
        self.id = id; self.name = name; self.at = at; self.contents = contents; self.photos = photos
    }

    private static func key(_ password: String, _ salt: Data, _ rounds: Int) -> SymmetricKey {
        // the same password typed on another keyboard can come out composed differently
        let pw = Array(password.precomposedStringWithCanonicalMapping.utf8), s = [UInt8](salt)
        var out = [UInt8](repeating: 0, count: 32)
        pw.withUnsafeBytes { p in
            _ = CCKeyDerivationPBKDF(CCPBKDFAlgorithm(kCCPBKDF2), p.bindMemory(to: CChar.self).baseAddress, pw.count, s, s.count,
                                     CCPseudoRandomAlgorithm(kCCPRFHmacAlgSHA256), UInt32(rounds), &out, 32)
        }
        return SymmetricKey(data: out)
    }
}
