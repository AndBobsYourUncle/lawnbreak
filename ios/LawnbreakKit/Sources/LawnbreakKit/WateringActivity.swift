import Foundation
#if os(iOS)
import ActivityKit
import AppIntents
#endif

/// The Lock Screen / Dynamic Island card while a controller waters. Compiled into the app and the widget
/// extension. The app starts and updates it from the module's live status. Everything on it runs off the clock
/// (each zone's bar fills between its planned start and end), so it moves zone to zone with the app closed;
/// an update only corrects the times after a skip, a stop or a delay at the controller.
public struct WateringAttributes: Codable, Hashable {
    public struct Step: Codable, Hashable {
        public let zone: Int
        public let name: String
        public let start: Date
        public let end: Date
        /// The program it belongs to ("Back lawn"), when the card covers programs that run back to back.
        public var program: String? = nil
        public init(zone: Int, name: String, start: Date, end: Date, program: String? = nil) {
            self.zone = zone
            self.name = name
            self.start = start
            self.end = end
            self.program = program
        }
    }
    public struct ContentState: Codable, Hashable {
        public var label: String        // "Back lawn", "Program A", "Manual run"
        public var steps: [Step]        // the zone watering now first, then the rest of the run at their expected times
        public var runStart: Date
        public var runEnd: Date
        public var current: Step? { steps.first }
        public var next: Step? { steps.dropFirst().first }
        /// The programs on the card, in the order they run.
        public var programs: [String] { Self.programs(steps) }
        public static func programs(_ steps: [Step]) -> [String] {
            var out: [String] = []
            for s in steps { if let p = s.program, out.last != p { out.append(p) } }
            return out
        }
        /// "Back lawn", or "Back lawn → Side beds" for programs that run back to back.
        public static func label(_ steps: [Step], fallback: String) -> String {
            let p = programs(steps)
            return p.count > 1 ? p.joined(separator: " → ") : fallback
        }
        public init(label: String, steps: [Step], runStart: Date, runEnd: Date) {
            self.label = label
            self.steps = steps
            self.runStart = runStart
            self.runEnd = runEnd
        }
    }
    public let controllerID: String
    public let controllerName: String
    /// Set on a card the app scheduled ahead for a program start (iOS 26): iOS shows it then by itself.
    public var scheduledFor: Date? = nil

    public init(controllerID: String, controllerName: String, scheduledFor: Date? = nil) {
        self.controllerID = controllerID
        self.controllerName = controllerName
        self.scheduledFor = scheduledFor
    }
}

#if os(iOS)
extension WateringAttributes: ActivityAttributes {}

/// What the card's buttons do. They run in the app's process (LiveActivityIntent), which sets these at launch.
public enum WateringActions {
    @MainActor public static var stop: ((String) async -> Void)?
    @MainActor public static var skip: ((String) async -> Void)?
}

public struct StopWateringIntent: LiveActivityIntent {
    public static let title: LocalizedStringResource = "Stop watering"
    public static let isDiscoverable = false   // the card's own button; Siri and Shortcuts use StopIntent
    @Parameter(title: "Controller") public var controllerID: String
    public init() {}
    public init(controllerID: String) { self.controllerID = controllerID }
    @MainActor public func perform() async throws -> some IntentResult {
        await WateringActions.stop?(controllerID)
        return .result()
    }
}

public struct SkipZoneIntent: LiveActivityIntent {
    public static let title: LocalizedStringResource = "Skip to the next zone"
    public static let isDiscoverable = false
    @Parameter(title: "Controller") public var controllerID: String
    public init() {}
    public init(controllerID: String) { self.controllerID = controllerID }
    @MainActor public func perform() async throws -> some IntentResult {
        await WateringActions.skip?(controllerID)
        return .result()
    }
}

#endif
