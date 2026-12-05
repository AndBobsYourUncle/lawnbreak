#if os(iOS)
import AppIntents
import Foundation

/// Siri, Shortcuts and the Home Screen widgets' buttons. The things they name (controllers, zones, programs) come
/// from HomeSnapshot, so they can be listed in the widget extension too; the actions run in the app's process
/// (LiveActivityIntent), which has this phone's key and the controllers' addresses, and sets `run` at launch.

public struct LawnbreakKitIntents: AppIntentsPackage {}

public enum LawnbreakCommand: Sendable {
    case water(controller: String, zone: Int, minutes: Int)
    case stop(controller: String?)                 // nil: every controller that's watering
    case runProgram(controller: String, program: String)
    case rainDelay(controller: String?, days: Int) // nil: every controller
    case status(controller: String?)               // nil: every controller
}

public enum LawnbreakIntents {
    /// Does the command and returns what Siri says.
    @MainActor public static var run: ((LawnbreakCommand) async throws -> String)?

    @MainActor static func send(_ c: LawnbreakCommand) async throws -> String {
        guard let run else { throw NeedsApp() }
        return try await run(c)
    }
    struct NeedsApp: LocalizedError { var errorDescription: String? { "Open Lawnbreak, then try again." } }

    static var several: Bool { HomeSnapshot.load().controllers.count > 1 }
}

// MARK: things

public struct ControllerEntity: AppEntity {
    public static let typeDisplayRepresentation: TypeDisplayRepresentation = "Controller"
    public static let defaultQuery = ControllerQuery()
    public let id: String
    public let name: String
    public init(id: String, name: String) { self.id = id; self.name = name }
    public init(_ c: HomeSnapshot.Controller) { self.init(id: c.id, name: c.name) }
    public var displayRepresentation: DisplayRepresentation { DisplayRepresentation(title: "\(name)") }
}

public struct ControllerQuery: EntityStringQuery {
    public init() {}
    private var all: [ControllerEntity] { HomeSnapshot.load().controllers.map(ControllerEntity.init) }
    public func entities(for ids: [String]) async throws -> [ControllerEntity] { all.filter { ids.contains($0.id) } }
    public func entities(matching s: String) async throws -> [ControllerEntity] { all.filter { $0.name.localizedCaseInsensitiveContains(s) } }
    public func suggestedEntities() async throws -> [ControllerEntity] { all }
    public func defaultResult() async -> ControllerEntity? { HomeSnapshot.load().controller(nil).map(ControllerEntity.init) }
}

public struct ZoneEntity: AppEntity {
    public static let typeDisplayRepresentation: TypeDisplayRepresentation = "Zone"
    public static let defaultQuery = ZoneQuery()
    public let id: String            // "<controller id>|<zone>"
    public let controllerID: String
    public let zone: Int
    public let name: String
    public let controllerName: String
    public init(_ c: HomeSnapshot.Controller, _ z: HomeSnapshot.Zone) {
        id = "\(c.id)|\(z.zone)"; controllerID = c.id; zone = z.zone; name = z.name; controllerName = c.name
    }
    public var displayRepresentation: DisplayRepresentation {
        LawnbreakIntents.several ? DisplayRepresentation(title: "\(name)", subtitle: "\(controllerName)") : DisplayRepresentation(title: "\(name)")
    }
}

public struct ZoneQuery: EntityStringQuery {
    public init() {}
    private var all: [ZoneEntity] {
        HomeSnapshot.load().controllers.flatMap { c in c.zones.filter { c.mayRun(zone: $0.zone) }.map { ZoneEntity(c, $0) } }
    }
    public func entities(for ids: [String]) async throws -> [ZoneEntity] { all.filter { ids.contains($0.id) } }
    public func entities(matching s: String) async throws -> [ZoneEntity] {
        all.filter { $0.name.localizedCaseInsensitiveContains(s) || "zone \($0.zone)" == s.lowercased() }
    }
    public func suggestedEntities() async throws -> [ZoneEntity] { all }
}

public struct ProgramEntity: AppEntity {
    public static let typeDisplayRepresentation: TypeDisplayRepresentation = "Program"
    public static let defaultQuery = ProgramQuery()
    public let id: String            // "<controller id>|<letter>"
    public let controllerID: String
    public let program: String
    public let title: String
    public let controllerName: String
    public init(_ c: HomeSnapshot.Controller, _ p: HomeSnapshot.ProgramRef) {
        id = "\(c.id)|\(p.program)"; controllerID = c.id; program = p.program; title = p.title; controllerName = c.name
    }
    public var displayRepresentation: DisplayRepresentation {
        LawnbreakIntents.several ? DisplayRepresentation(title: "\(title)", subtitle: "\(controllerName)") : DisplayRepresentation(title: "\(title)")
    }
}

public struct ProgramQuery: EntityStringQuery {
    public init() {}
    private var all: [ProgramEntity] {
        HomeSnapshot.load().controllers.filter(\.canWater).flatMap { c in c.programs.map { ProgramEntity(c, $0) } }
    }
    public func entities(for ids: [String]) async throws -> [ProgramEntity] { all.filter { ids.contains($0.id) } }
    public func entities(matching s: String) async throws -> [ProgramEntity] {
        all.filter { $0.title.localizedCaseInsensitiveContains(s) || "program \($0.program)".lowercased() == s.lowercased() }
    }
    public func suggestedEntities() async throws -> [ProgramEntity] { all }
}

// MARK: actions

public struct WaterZoneIntent: LiveActivityIntent {
    public static let title: LocalizedStringResource = "Water a zone"
    public static let description = IntentDescription("Runs one zone for a number of minutes.")
    @Parameter(title: "Zone") public var zone: ZoneEntity
    @Parameter(title: "Minutes", default: 10, inclusiveRange: (1, 120)) public var minutes: Int
    public static var parameterSummary: some ParameterSummary { Summary("Water \(\.$zone) for \(\.$minutes) minutes") }
    public init() {}
    public init(zone: ZoneEntity, minutes: Int) { self.zone = zone; self.minutes = minutes }
    @MainActor public func perform() async throws -> some IntentResult & ProvidesDialog {
        let r = try await LawnbreakIntents.send(.water(controller: zone.controllerID, zone: zone.zone, minutes: minutes))
        return .result(dialog: "\(r)")
    }
}

public struct StopIntent: LiveActivityIntent {
    public static let title: LocalizedStringResource = "Stop watering"
    public static let description = IntentDescription("Stops whatever is watering. Leave the controller empty to stop every one.")
    @Parameter(title: "Controller") public var controller: ControllerEntity?
    public static var parameterSummary: some ParameterSummary { Summary("Stop watering on \(\.$controller)") }
    public init() {}
    public init(controller: ControllerEntity?) { self.controller = controller }
    @MainActor public func perform() async throws -> some IntentResult & ProvidesDialog {
        let r = try await LawnbreakIntents.send(.stop(controller: controller?.id))
        return .result(dialog: "\(r)")
    }
}

public struct RunProgramIntent: LiveActivityIntent {
    public static let title: LocalizedStringResource = "Run a program"
    public static let description = IntentDescription("Starts a program now, as if its start time had come.")
    @Parameter(title: "Program") public var program: ProgramEntity
    public static var parameterSummary: some ParameterSummary { Summary("Run \(\.$program)") }
    public init() {}
    public init(program: ProgramEntity) { self.program = program }
    @MainActor public func perform() async throws -> some IntentResult & ProvidesDialog {
        let r = try await LawnbreakIntents.send(.runProgram(controller: program.controllerID, program: program.program))
        return .result(dialog: "\(r)")
    }
}

public struct RainDelayIntent: LiveActivityIntent {
    public static let title: LocalizedStringResource = "Set a rain delay"
    public static let description = IntentDescription("Holds off scheduled watering for some days. 0 days ends a rain delay. Leave the controller empty for every one.")
    @Parameter(title: "Days", default: 1, inclusiveRange: (0, 14)) public var days: Int
    @Parameter(title: "Controller") public var controller: ControllerEntity?
    public static var parameterSummary: some ParameterSummary { Summary("Rain delay of \(\.$days) days on \(\.$controller)") }
    public init() {}
    public init(days: Int, controller: ControllerEntity?) { self.days = days; self.controller = controller }
    @MainActor public func perform() async throws -> some IntentResult & ProvidesDialog {
        let r = try await LawnbreakIntents.send(.rainDelay(controller: controller?.id, days: days))
        return .result(dialog: "\(r)")
    }
}

public struct WateringStatusIntent: LiveActivityIntent {
    public static let title: LocalizedStringResource = "What's watering"
    public static let description = IntentDescription("Says what's watering now, or when the next watering is.")
    @Parameter(title: "Controller") public var controller: ControllerEntity?
    public static var parameterSummary: some ParameterSummary { Summary("What's watering on \(\.$controller)") }
    public init() {}
    @MainActor public func perform() async throws -> some IntentResult & ReturnsValue<String> & ProvidesDialog {
        let r = try await LawnbreakIntents.send(.status(controller: controller?.id))
        return .result(value: r, dialog: "\(r)")
    }
}

#endif
