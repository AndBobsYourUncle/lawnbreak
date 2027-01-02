import Foundation

/// Sprinkler rates worth a second look, and what a smart watering usually comes to: shown when smart watering is
/// turned on, so a wrong setting is caught by eye. The module has its own hard limits (firmware core/limits.hpp).
public enum SprinklerRate {
    /// Slower or faster than nearly all sprinklers (a misplaced decimal is 10 times off, so it lands out here).
    public static func unusual(_ inHr: Double) -> Bool { inHr < 0.25 || inHr > 3 }
    /// A rate typed or measured for a zone. Drip and bubblers stay that: their water goes to the roots.
    public static func heads(measured was: String?) -> String { was == "drip" || was == "bubbler" ? was! : "measured" }
}

extension SmartState.Zone {
    /// About how long it waters when it's due: half of what its roots hold, an inch at most, and a little for the wind.
    public var usualMinutes: Int? {
        guard rate_in_hr > 0, bucket_in > 0 else { return nil }
        return Int((min(bucket_in / 2, 1) / 0.95 / rate_in_hr * 60).rounded())
    }
    /// Longer than the module would send in a day.
    public var usualIsTooLong: Bool { (usualMinutes ?? 0) > (heads == "spray" ? 90 : 240) }
}
