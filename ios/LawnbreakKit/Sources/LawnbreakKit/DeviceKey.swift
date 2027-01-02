import CryptoKit
import Foundation
import Security

/// This phone's identity: a P-256 signing key, made once and kept in the Secure Enclave (the private key
/// never leaves the chip). The simulator has no Secure Enclave, so there it's a software key in the keychain.
/// Controllers know a phone by its public key; there is no account.
public enum DeviceKey {
    private enum Key {
        case enclave(SecureEnclave.P256.Signing.PrivateKey)
        case software(P256.Signing.PrivateKey)
    }

    private static let service = "com.lawnbreak.device-key"
    /// The key couldn't be saved: this run has an identity that won't survive a restart.
    public private(set) static var notSaved = false
    /// The widget extension only ever reads the app's key: making one there would replace this phone's identity.
    private static let isExtension = Bundle.main.bundleURL.pathExtension == "appex"
    private static let key: Key? = isTest ? .software(P256.Signing.PrivateKey()) : load() ?? (isExtension ? nil : create())
    /// `swift test` on a Mac gets a throwaway key: reading the saved one brings up a password window.
    private static var isTest: Bool {
        #if DEBUG && os(macOS)
        let name = ProcessInfo.processInfo.processName
        return name == "swiftpm-testing-helper" || name == "xctest"
        #else
        return false
        #endif
    }

    /// 64 bytes X||Y as 128 hex characters: what controllers store. Empty if this process has no key.
    public static var publicKeyHex: String {
        switch key {
        case .enclave(let k): return k.publicKey.rawRepresentation.hex
        case .software(let k): return k.publicKey.rawRepresentation.hex
        case nil: return ""
        }
    }

    /// Short id controllers use in the X-LB-Key header.
    public static var id: String { String(publicKeyHex.prefix(16)) }

    /// ECDSA P-256 over SHA-256(message), as 64 bytes r||s.
    public static func sign(_ message: Data) -> Data? {
        switch key {
        case .enclave(let k): return try? k.signature(for: message).rawRepresentation
        case .software(let k): return try? k.signature(for: message).rawRepresentation
        case nil: return nil
        }
    }

    /// Signature headers for one request (firmware/core/auth.hpp).
    public static func headers(method: String, path: String, body: Data?) -> [String: String] {
        let time = String(Int(Date().timeIntervalSince1970))
        let bodyHash = SHA256.hash(data: body ?? Data()).map { String(format: "%02x", $0) }.joined()
        let message = Data("\(method)\n\(path)\n\(time)\n\(bodyHash)".utf8)
        guard let sig = sign(message) else { return [:] }
        return ["X-LB-Key": id, "X-LB-Time": time, "X-LB-Sig": sig.hex]
    }

    // MARK: keychain

    private static func load() -> Key? {
        var q: [String: Any] = [kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: service,
                                kSecReturnData as String: true, kSecReturnAttributes as String: true]
        var out: CFTypeRef?
        // the shared group first (where the widgets look); else wherever an older install saved it
        var shared = false
        if let group = AlertKeys.group {
            q[kSecAttrAccessGroup as String] = group
            shared = SecItemCopyMatching(q as CFDictionary, &out) == errSecSuccess
            q[kSecAttrAccessGroup as String] = nil
        }
        guard shared || SecItemCopyMatching(q as CFDictionary, &out) == errSecSuccess, let item = out as? [String: Any],
              let data = item[kSecValueData as String] as? Data, let kind = item[kSecAttrAccount as String] as? String else { return nil }
        var key: Key?
        if kind == "enclave", let k = try? SecureEnclave.P256.Signing.PrivateKey(dataRepresentation: data) { key = .enclave(k) }
        if kind == "software", let k = try? P256.Signing.PrivateKey(rawRepresentation: data) { key = .software(k) }
        // a key saved before the shared group existed: put a copy there for the widgets (the original stays)
        if key != nil, !shared, !isExtension, let group = AlertKeys.group {
            let add: [String: Any] = [kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: service,
                                      kSecAttrAccount as String: kind, kSecValueData as String: data, kSecAttrAccessGroup as String: group,
                                      kSecAttrAccessible as String: kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly]
            let st = SecItemAdd(add as CFDictionary, nil)
            _ = st
            #if DEBUG
            print("DeviceKey: copied to the shared group, status \(st)")
            #endif
        }
        return key
    }

    private static func create() -> Key {
        let made: (Key, String, Data)
        if SecureEnclave.isAvailable, let k = try? SecureEnclave.P256.Signing.PrivateKey() {
            made = (.enclave(k), "enclave", k.dataRepresentation)   // an encrypted handle; useless off this phone
        } else {
            let k = P256.Signing.PrivateKey()
            made = (.software(k), "software", k.rawRepresentation)
        }
        var add: [String: Any] = [kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: service,
                                  kSecAttrAccount as String: made.1, kSecValueData as String: made.2,
                                  kSecAttrAccessible as String: kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly]
        if let group = AlertKeys.group { add[kSecAttrAccessGroup as String] = group }   // the widgets read it too
        SecItemDelete([kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: service] as CFDictionary)
        let status = SecItemAdd(add as CFDictionary, nil)
        notSaved = status != errSecSuccess
        #if DEBUG
        print("DeviceKey: made a new \(made.1) key, keychain save status \(status)")
        #endif
        return made.0
    }
}

public extension Data {
    public var hex: String { map { String(format: "%02x", $0) }.joined() }
    public init?(hexString s: String) {
        guard s.count % 2 == 0 else { return nil }
        var d = Data(capacity: s.count / 2)
        var i = s.startIndex
        while i < s.endIndex {
            let j = s.index(i, offsetBy: 2)
            guard let b = UInt8(s[i..<j], radix: 16) else { return nil }
            d.append(b)
            i = j
        }
        self = d
    }
}

/// The name this phone gives itself when it claims a controller or joins one ("Nick", "Maria (gardener)").
public enum Me {
    public static var name: String {
        get { UserDefaults.standard.string(forKey: "me.name") ?? "" }
        set { UserDefaults.standard.set(newValue, forKey: "me.name") }
    }
}
