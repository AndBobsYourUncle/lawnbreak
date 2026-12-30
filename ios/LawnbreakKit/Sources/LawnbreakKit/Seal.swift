import CryptoKit
import Foundation

/// Sealed secrets (firmware/core/seal.hpp): a Wi-Fi password encrypted on the phone to the module's own key (its
/// box key) before it crosses the module's open setup network. The same scheme as the module's web page (which has
/// no WebCrypto over http://), so built only from ECDH P-256, HKDF and HMAC:
///   base64( eph_pub[64] || nonce[16] || ciphertext || tag[32] )
///   k_enc||k_mac = HKDF-SHA256(ECDH(eph, module), salt: nonce, info: "lawnbreak seal v1" || eph_pub || module_pub)
///   ciphertext = secret XOR HMAC(k_enc, be32(0)) || HMAC(k_enc, be32(1)) ...;  tag = HMAC(k_mac, eph_pub || nonce || ciphertext)
public enum Seal {
    public enum SealError: Error { case badKey }

    public static func seal(_ secret: String, toBox boxHex: String) throws -> String { try seal(Data(secret.utf8), toBox: boxHex) }

    public static func seal(_ plain: Data, toBox boxHex: String) throws -> String {
        guard let box = Data(hexString: boxHex), box.count == 64,
              let module = try? P256.KeyAgreement.PublicKey(rawRepresentation: box) else { throw SealError.badKey }
        let eph = P256.KeyAgreement.PrivateKey()
        let ephPub = eph.publicKey.rawRepresentation
        let shared = try eph.sharedSecretFromKeyAgreement(with: module)
        var nonce = Data(count: 16)
        _ = nonce.withUnsafeMutableBytes { SecRandomCopyBytes(kSecRandomDefault, 16, $0.baseAddress!) }
        let (kEnc, kMac) = keys(shared, ephPub, nonce, box)
        let ct = xor(plain, kEnc)
        let tag = Data(HMAC<SHA256>.authenticationCode(for: ephPub + nonce + ct, using: kMac))
        return (ephPub + nonce + ct + tag).base64EncodedString()
    }

    /// Opens what a module sealed to this phone's one-time key (a backup).
    public static func open(_ sealed: String, with key: P256.KeyAgreement.PrivateKey) throws -> Data {
        guard let d = Data(base64Encoded: sealed).map({ [UInt8]($0) }), d.count >= 64 + 16 + 32 else { throw SealError.badKey }
        let eph = Data(d[0..<64]), nonce = Data(d[64..<80]), ct = Data(d[80..<(d.count - 32)]), tag = Data(d[(d.count - 32)...])
        let shared = try key.sharedSecretFromKeyAgreement(with: P256.KeyAgreement.PublicKey(rawRepresentation: eph))
        let (kEnc, kMac) = keys(shared, eph, nonce, key.publicKey.rawRepresentation)
        guard HMAC<SHA256>.isValidAuthenticationCode(tag, authenticating: eph + nonce + ct, using: kMac) else { throw SealError.badKey }
        return xor(ct, kEnc)
    }

    private static func keys(_ shared: SharedSecret, _ eph: Data, _ nonce: Data, _ to: Data) -> (SymmetricKey, SymmetricKey) {
        let okm = shared.hkdfDerivedSymmetricKey(using: SHA256.self, salt: nonce, sharedInfo: Data("lawnbreak seal v1".utf8) + eph + to, outputByteCount: 64)
        let raw = okm.withUnsafeBytes { Data($0) }
        return (SymmetricKey(data: raw.prefix(32)), SymmetricKey(data: raw.suffix(32)))
    }

    private static func xor(_ data: Data, _ key: SymmetricKey) -> Data {
        var out = [UInt8](data)
        for i in stride(from: 0, to: out.count, by: 32) {
            var be = UInt32(i / 32).bigEndian
            let block = [UInt8](Data(HMAC<SHA256>.authenticationCode(for: Data(bytes: &be, count: 4), using: key)))
            for j in 0..<min(32, out.count - i) { out[i + j] ^= block[j] }
        }
        return Data(out)
    }
}
