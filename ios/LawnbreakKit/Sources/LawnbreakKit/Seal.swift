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

    public static func seal(_ secret: String, toBox boxHex: String) throws -> String {
        guard let box = Data(hexString: boxHex), box.count == 64,
              let module = try? P256.KeyAgreement.PublicKey(rawRepresentation: box) else { throw SealError.badKey }
        let eph = P256.KeyAgreement.PrivateKey()
        let ephPub = eph.publicKey.rawRepresentation
        let shared = try eph.sharedSecretFromKeyAgreement(with: module)
        var nonce = Data(count: 16)
        _ = nonce.withUnsafeMutableBytes { SecRandomCopyBytes(kSecRandomDefault, 16, $0.baseAddress!) }
        let okm = shared.hkdfDerivedSymmetricKey(using: SHA256.self, salt: nonce,
                                                 sharedInfo: Data("lawnbreak seal v1".utf8) + ephPub + box, outputByteCount: 64)
        let raw = okm.withUnsafeBytes { Data($0) }
        let kEnc = SymmetricKey(data: raw.prefix(32)), kMac = SymmetricKey(data: raw.suffix(32))
        let plain = Data(secret.utf8)
        var ct = Data(count: plain.count)
        for i in stride(from: 0, to: plain.count, by: 32) {
            var be = UInt32(i / 32).bigEndian
            let block = Data(HMAC<SHA256>.authenticationCode(for: Data(bytes: &be, count: 4), using: kEnc))
            for j in 0..<min(32, plain.count - i) { ct[i + j] = plain[plain.startIndex + i + j] ^ block[j] }
        }
        let tag = Data(HMAC<SHA256>.authenticationCode(for: ephPub + nonce + ct, using: kMac))
        return (ephPub + nonce + ct + tag).base64EncodedString()
    }
}
