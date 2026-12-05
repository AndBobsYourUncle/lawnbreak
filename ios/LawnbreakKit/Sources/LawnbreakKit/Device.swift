import Foundation

/// What this device is, for the words on screen ("this Mac", not "this phone") and for naming it to its owner's other
/// devices. Worked out without UIKit, so widgets and Siri can use it from any thread.
public enum Device {
    /// "iPhone", "iPad" or "Mac".
    public static let kind: String = {
        if ProcessInfo.processInfo.isiOSAppOnMac || ProcessInfo.processInfo.isMacCatalystApp { return "Mac" }
        var model = ProcessInfo.processInfo.environment["SIMULATOR_MODEL_IDENTIFIER"] ?? ""
        if model.isEmpty {
            var u = utsname()
            uname(&u)
            model = withUnsafeBytes(of: u.machine) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }
        }
        return model.hasPrefix("iPad") ? "iPad" : "iPhone"
    }()

    /// The everyday word: "phone", "iPad" or "Mac".
    public static var word: String { kind == "iPhone" ? "phone" : kind }
    /// "this phone", "this iPad", "this Mac".
    public static var this: String { "this \(word)" }
    /// "This phone", "This iPad", "This Mac".
    public static var This: String { "This \(word)" }
}
