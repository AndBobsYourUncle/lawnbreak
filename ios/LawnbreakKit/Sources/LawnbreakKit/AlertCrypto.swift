import CryptoKit
import Foundation
import Security

/// Alerts are written to the app's public iCloud database, sealed for one phone (docs/alerts.md). The key is
/// HKDF-SHA256(ECDH(this phone's alert key, the module's box key), "", "lawnbreak alerts v1" + module id):
/// the module derives the same one from the public half the phone sends when signing up
/// (firmware core/alerts.cpp, alert_key). Payload = base64(nonce 12 | ChaCha20-Poly1305 of the message JSON).
public enum AlertCrypto {
    public static func key(phone: P256.KeyAgreement.PrivateKey, box: Data, moduleID: String) throws -> SymmetricKey {
        let module = try P256.KeyAgreement.PublicKey(rawRepresentation: box)
        let shared = try phone.sharedSecretFromKeyAgreement(with: module)
        return shared.hkdfDerivedSymmetricKey(using: SHA256.self, salt: Data(), sharedInfo: Data(("lawnbreak alerts v1" + moduleID).utf8),
                                              outputByteCount: 32)
    }

    /// The message inside a record's `payload`, or nil if this key didn't seal it.
    public static func open(_ payload: String, key: SymmetricKey) -> [String: Any]? {
        guard let raw = Data(base64Encoded: payload), raw.count >= 12 + 16,
              let box = try? ChaChaPoly.SealedBox(nonce: ChaChaPoly.Nonce(data: raw.prefix(12)), ciphertext: raw.dropFirst(12).dropLast(16),
                                                  tag: raw.suffix(16)),
              let plain = try? ChaChaPoly.open(box, using: key) else { return nil }
        return (try? JSONSerialization.jsonObject(with: plain)) as? [String: Any]
    }

    /// Tries each controller's key (a phone usually has a handful). Returns the message and whose it was.
    public static func open(_ payload: String, keys: [(id: String, key: SymmetricKey)]) -> (id: String, message: [String: Any])? {
        for k in keys { if let m = open(payload, key: k.key) { return (k.id, m) } }
        return nil
    }
}

/// This phone's alert key pair, and the derived key per controller, in a keychain group shared with the
/// notification service extension (which decrypts alerts before iOS shows them).
public enum AlertKeys {
    /// "XDES7CNTVL.com.lawnbreak.shared", from Info.plist (LBKeychainGroup = $(AppIdentifierPrefix)com.lawnbreak.shared).
    static var group: String? {
        let g = Bundle.main.object(forInfoDictionaryKey: "LBKeychainGroup") as? String ?? ""
        return g.contains(".") && !g.hasPrefix(".") ? g : nil
    }
    // The alert key pair is shared by all of a person's devices through iCloud Keychain: alerts go once per Apple ID
    // (iCloud delivers to every device on it), so each device must open what was sealed for any of them.
    // ("lawnbreak.alerts.phone" was the old per-device key.)
    private static let phoneService = "lawnbreak.alerts.account"
    private static let keyService = "lawnbreak.alerts.key"

    private static func query(_ service: String, _ account: String? = nil) -> [String: Any] {
        var q: [String: Any] = [kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: service]
        if let account { q[kSecAttrAccount as String] = account }
        if let group { q[kSecAttrAccessGroup as String] = group }
        return q
    }

    private static func write(_ service: String, _ account: String, _ data: Data, synced: Bool = false) throws {
        var del = query(service, account)
        del[kSecAttrSynchronizable as String] = kSecAttrSynchronizableAny
        SecItemDelete(del as CFDictionary)
        var add = query(service, account)
        add[kSecValueData as String] = data
        if synced { add[kSecAttrSynchronizable as String] = true }
        add[kSecAttrAccessible as String] = kSecAttrAccessibleAfterFirstUnlock   // alerts arrive while the phone is locked
        let st = SecItemAdd(add as CFDictionary, nil)
        guard st == errSecSuccess else { throw NSError(domain: NSOSStatusErrorDomain, code: Int(st)) }
    }

    /// This phone's alert key pair: made once, kept in the shared keychain group.
    public static func phone() throws -> P256.KeyAgreement.PrivateKey {
        var q = query(phoneService, "phone")
        q[kSecAttrSynchronizable as String] = kSecAttrSynchronizableAny
        q[kSecReturnData as String] = true
        var out: CFTypeRef?
        if SecItemCopyMatching(q as CFDictionary, &out) == errSecSuccess, let d = out as? Data,
           let k = try? P256.KeyAgreement.PrivateKey(rawRepresentation: d) { return k }
        let k = P256.KeyAgreement.PrivateKey()
        try write(phoneService, "phone", k.rawRepresentation, synced: true)
        return k
    }

    public static func save(_ key: SymmetricKey, controller id: String) throws {
        try write(keyService, id, key.withUnsafeBytes { Data($0) })
    }

    public static func remove(controller id: String) { SecItemDelete(query(keyService, id) as CFDictionary) }

    /// Every controller's key on this phone, for opening whatever arrives.
    public static func all() -> [(id: String, key: SymmetricKey)] {
        var q = query(keyService)
        q[kSecReturnAttributes as String] = true
        q[kSecReturnData as String] = true
        q[kSecMatchLimit as String] = kSecMatchLimitAll
        var out: CFTypeRef?
        guard SecItemCopyMatching(q as CFDictionary, &out) == errSecSuccess, let items = out as? [[String: Any]] else { return [] }
        return items.compactMap { i in
            guard let id = i[kSecAttrAccount as String] as? String, let d = i[kSecValueData as String] as? Data, d.count == 32 else { return nil }
            return (id, SymmetricKey(data: d))
        }
    }
}
