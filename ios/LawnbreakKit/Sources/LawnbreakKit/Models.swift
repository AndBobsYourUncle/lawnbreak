import Foundation

/// The module's state, as served by GET /api/status and the /api/events stream (docs/api.md).
public struct ModuleStatus: Codable, Equatable {
    public struct Zone: Codable, Equatable, Identifiable {
        public let zone: Int
        public let name: String
        public let active: Bool
        public var note: String?        // a problem flagged on this zone ("leak at the head"), kept on the module
        public var note_at: Int?
        public var flow_lpm: Double?    // litres per minute, for water use (set in History → Flow rates)
        public var kind: String?        // ZoneKind: what it waters, so "the whole lawn" can mean just the lawn
        public var hidden: Bool?        // not in use: the apps leave it out (the controller still has it)
        public var group: String?        // the lawn or bed it's part of ("Back lawn"), kept on the module
        public var id: Int { zone }
        public var isHidden: Bool { hidden == true }
    }

    public struct Run: Codable, Equatable {
        public let zone: Int
        public let name: String?
        public let program: String      // "manual" or "A"-"D"
        public let remaining_s: Int
        public var started: Int? = nil  // when this zone began (current only; firmware from 2026-11-30 on)
    }

    public let api: Int
    public let id: String?          // module id and name (firmware from 2026-11-25 on)
    public let name: String?
    public let connected: Bool
    public let state: String
    public let error: String
    public let model: Int
    public let `protocol`: String
    public let firmware: String
    public private(set) var time: String
    public private(set) var date: String
    public let dial: String
    public let rain_delay_days: Int
    public let rain_sensor: Int
    public let running: Bool
    public let zones: [Zone]
    public let current: Run?
    public let queue: [Run]
    public let programs_stamp: Int?
    public private(set) var version: Int
    /// The same apart from the controller's clock, which ticks every second.
    public func sameButClock(_ o: ModuleStatus) -> Bool {
        var a = self
        a.time = o.time; a.date = o.date; a.version = o.version
        return a == o
    }
    /// Keeping the lawn dry right now (Keep dry): scheduled watering of these zones is skipped until `until`.
    public var dry: DryNow? = nil
    public struct DryNow: Codable, Equatable {
        public let id: String
        public let label: String
        public let until: Int
        public let zones: [Int]    // empty: every zone
    }

    public var dialOff: Bool { dial == "off" }
}

/// Keep dry (GET/POST /api/dry): a time some or all of the lawn must stay dry, a party say. The module skips
/// scheduled watering of those zones from `before_s` ahead of it until `after_s` after; schedules aren't touched.
public struct DryEvent: Codable, Equatable, Identifiable {
    public struct Skip: Codable, Equatable, Hashable {
        public let start: Int
        public let title: String
        public let program: String
        public let zones: [Int]
        public let whole: Bool     // the whole run, not just some of its zones
    }
    public let id: String
    public let label: String
    public let start: Int
    public let end: Int
    public let before_s: Int
    public let after_s: Int
    public let zones: [Int]
    public let from: Int
    public let until: Int
    public let active: Bool
    public let skips: [Skip]
    public var startDate: Date { Date(timeIntervalSince1970: TimeInterval(start)) }
    public var endDate: Date { Date(timeIntervalSince1970: TimeInterval(end)) }
    public var fromDate: Date { Date(timeIntervalSince1970: TimeInterval(from)) }
    public var untilDate: Date { Date(timeIntervalSince1970: TimeInterval(until)) }
}

/// GET /api/info: who this module is. `id` is stable across address changes.
public struct ModuleInfo: Codable, Equatable {
    public let product: String?
    public let api: Int
    public let id: String?
    public let name: String
    public let box: String?      // the module's tunnel key (hex), for reaching it through a relay
    public let relay: String?    // its relay, "" when remote access is off
    public var local: String?    // its name on the home network, "pi-tap.local:8080" (survives a new IP address)
    public var version: String?  // its firmware, "0.1.0+3a962b2" (ESP32 modules)
    public var updates: Bool?    // takes a firmware update over Wi-Fi (POST /api/update)
    public var features: [String]?   // what it can do ("updates", "release"); nil on firmware before 0.1.2. docs/versions.md

    /// Whether it has `feature`. Firmware from before the list (0.1.1 and older) only says "updates"; for anything
    /// else on those, try it and treat a refusal as no (GET /api/update came on 2026-12-07, within 0.1.0).
    public func supports(_ feature: String) -> Bool {
        if let features { return features.contains(feature) }
        return feature == "updates" && updates == true
    }
}

/// GET /api/update: the published release as the module sees it (firmware/core/api_wifi.cpp).
public struct UpdateState: Codable, Equatable {
    public var current: String?
    public var latest: String?     // "" until the module has looked
    public var notes: String?
    public var page: String?
    public var available: Bool?    // the module's own verdict; before 0.1.1 it counted any different build
    public var checked: Int?       // when it last looked, Unix seconds; 0 = never
    public var error: String?      // why the last look failed
    public var busy: Bool?         // installing now
}

/// The highest `api` this app understands; a module with a higher one needs a newer app. docs/versions.md
public let knownModuleAPI = 1

/// GET /api/wifi on an ESP32 module (firmware/core/api_wifi.cpp). On the Pi only `managed: false`.
public struct WifiState: Codable, Equatable {
    public var managed: Bool
    public var joined: Bool?
    public var ssid: String?
    public var rssi: Int?
    public var ip: String?
    public var own: String?
    public var own_on: Bool?
    public var note: String?
}
public struct WifiNetwork: Codable, Hashable, Identifiable { public let ssid: String; public let rssi: Int; public let secure: Bool; public var id: String { ssid } }
public struct WifiScan: Codable { public let networks: [WifiNetwork] }
public struct WifiJoining: Codable { public let ok: Bool; public let joining: String; public let local: String? }

public struct RelayState: Codable, Equatable {
    public let url: String; public let connected: Bool; public let error: String
    /// The relay it was on before it was turned off, to offer turning it back on (firmware from 0.1.0+c915336 on).
    public let last: String?
}

// MARK: access

public struct ClaimState: Codable { public let stage: String; public let claimed: Bool?; public let seconds_left: Int?; public let how: String?; public var turns_left: Int?; public var reset: Bool? }

public struct Grant: Codable, Identifiable, Equatable {
    public let id: String
    public let name: String
    public let role: String              // owner | manager | operator | viewer
    public let zones: [Int]              // empty: all zones
    public let expires: Int              // unix seconds, 0 = never
    public let expired: Bool
    public let by: String
    public let at: Int
    public var kind: String?             // phone | web | key (an integration's API key)
    public var isAPIKey: Bool { kind == "key" }
}

/// POST /api/keys: the token is in this reply and nowhere else (the module keeps only its hash).
public struct CreatedAPIKey: Codable { public let ok: Bool; public let token: String; public let key: Grant }

public struct PendingInvite: Codable, Identifiable { public let id: String; public let label: String; public let role: String; public let zones: [Int]; public let access_expires: Int; public let redeem_by: Int }
public struct AccessList: Codable { public let grants: [Grant]; public let invites: [PendingInvite] }
public struct CreatedInvite: Codable { public let ok: Bool; public let id: String; public let secret: String; public let redeem_by: Int; public let info: ModuleInfo }
public struct Redeemed: Codable { public let ok: Bool; public let you: Grant; public let info: ModuleInfo }
public struct ActivityEntry: Codable, Identifiable, Hashable { public let t: Int; public let who: String; public let what: String; public var id: String { "\(t)\(who)\(what)" } }
public struct ActivityReply: Codable { public let activity: [ActivityEntry] }

public enum Role {
    public static let all = ["owner", "manager", "operator", "viewer"]
    public static func title(_ r: String) -> String { r.prefix(1).uppercased() + r.dropFirst() }
    public static func blurb(_ r: String) -> String {
        switch r {
        case "owner": return "Everything, including who has access"
        case "manager": return "Run, stop, rain delay and edit schedules"
        case "operator": return "Run and stop zones, rain delay. Schedules are read-only"
        default: return "See status and activity only"
        }
    }
}

/// One program as served by GET /api/programs.
public struct Program: Codable, Equatable, Identifiable {
    public struct RunTime: Codable, Equatable, Identifiable {
        public let zone: Int
        public let name: String
        public var seconds: Int
        public var id: Int { zone }
    }
    public let program: String          // "A"-"D"
    public var seasonal_pct: Int
    public var mode: String             // custom | cyclic | odd | even
    public let mode_raw: Int
    public var days: [Bool]             // Sunday first
    public var cycle_days: Int
    public let days_left: Int
    public var starts: [String]         // "HH:MM"
    public var run_times: [RunTime]
    public let total_s: Int
    public var tag: String?             // fleet program this belongs to ("Lawn"), stored on the module
    public var applied: String?         // the schedule the fleet last wrote (see FleetPlan.swift)
    public var name: String?            // the owner's name for it, kept on the module ("Back lawn")
    public var follows: String?         // in a run order: starts when this program finishes (set by the module)
    public var paused: Pause?           // paused on the module: its start times wait there, the controller has none
    public var smart: Smart?            // smart watering: the module sets its days, start times and run times
    public var id: String { program }
    public var isSmart: Bool { smart?.on == true }

    /// Smart watering on a program: on, the start window (minutes after midnight) and the lawns (groups) it waters.
    public struct Smart: Codable, Equatable {
        public var on: Bool
        public var win_from: Int
        public var win_to: Int
        public var groups: [String]
    }

    public struct Pause: Codable, Equatable {
        public let since: Int           // unix seconds
        public let note: String
        public let starts: [String]     // what it resumes with
        public var sinceDate: Date { Date(timeIntervalSince1970: TimeInterval(since)) }
    }

    /// "Back lawn", or "Program A" if it has no name.
    public var title: String { (name ?? "").isEmpty ? "Program \(program)" : name! }
    public var hasName: Bool { !(name ?? "").isEmpty }

    /// The start times it runs with, or will once resumed.
    public var plannedStarts: [String] { paused?.starts ?? starts }
    /// For editing: a paused program's saved times stand in for the controller's (none), and saving them
    /// changes what it resumes with.
    public var editable: Program {
        guard let paused else { return self }
        var p = self
        p.starts = paused.starts
        return p
    }

    /// Minutes after midnight for each start time.
    public var startMinutes: [Int] {
        starts.compactMap { s in
            let p = s.split(separator: ":").compactMap { Int($0) }
            return p.count == 2 ? p[0] * 60 + p[1] : nil
        }
    }
    /// Watering time with the seasonal adjustment applied.
    public var adjustedTotal: Int { total_s * seasonal_pct / 100 }
    public var isScheduled: Bool { !starts.isEmpty && run_times.contains { $0.seconds > 0 } }
    /// It will water some day as it stands in the controller. When no program will, the controller takes it for a
    /// mistake and blinks its alarm light ("NO WATER DAYS"), though smart watering may just have nothing due.
    public var willRun: Bool { isScheduled && paused == nil && (mode != "custom" || days.contains(true)) }

    public static let dayLetters = ["S", "M", "T", "W", "T", "F", "S"]
    public static let dayNames = ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"]

    public var daysSummary: String {
        switch mode {
        case "odd": return "Odd days"
        case "even": return "Even days"
        case "cyclic": return cycle_days == 1 ? "Every day" : "Every \(cycle_days) days"
        default:
            if days.allSatisfy({ $0 }) { return "Every day" }
            if !days.contains(true) { return "No days" }
            return zip(days, Self.dayNames).filter { $0.0 }.map { $0.1 }.joined(separator: " ")
        }
    }
}

/// One zone run, from GET /api/history (firmware Api::history_tick).
public struct HistoryRun: Codable, Identifiable, Equatable {
    public let t: Int               // started, unix seconds
    public let s: Int               // how long it ran
    public let zone: Int
    public let program: String      // "manual" or "A"-"D"
    public let source: String       // "schedule", "app", "controller"
    public let who: String
    public var litres: Double?
    public var running: Bool?
    public var id: String { "\(t)-\(zone)" }
    public var date: Date { Date(timeIntervalSince1970: TimeInterval(t)) }
}
public struct HistoryReply: Codable { public let runs: [HistoryRun]; public let days: Int }

public struct OkReply: Codable { public let ok: Bool }

/// GET /api/weather: the controller's weather-skip settings and its last check.
public struct WeatherState: Codable, Equatable {
    public struct Last: Codable, Equatable {
        public let at: Int
        public let ok: Bool
        public let skip: Bool
        public let rain_past: Double
        public let rain_next: Double
        public let min_temp: Double
        public let max_wind: Double
        public let reason: String
        public let error: String
        public let action: String
        public var knows_past: Bool?
        public var source: String?
    }
    public var enabled: Bool
    public var lat: Double
    public var lon: Double
    public var rain_mm: Double
    public var freeze_c: Double
    public var wind_kmh: Double
    public let can_fetch: Bool
    public let last: Last
    public var hasLocation: Bool { lat != 0 || lon != 0 }
}

/// GET /api/smart: smart watering's settings, each zone's water balance, and the last plan (firmware core/api_smart.cpp).
public struct SmartState: Codable, Equatable {
    public struct Zone: Codable, Equatable, Identifiable {
        public var zone: Int
        public var on: Bool
        public var rate_in_hr: Double
        public var heads: String?
        public var plant: String
        public var soil: String
        public var sun: String
        /// In direct sun from / until (minutes after local midnight; -1 none), as seen on the day `sun_at`; the module
        /// follows the sun's path from there for the rest of the year.
        public var sun_from: Int?
        public var sun_to: Int?
        public var sun_at: Int?
        /// A new lawn (seed or sod) until then (unix): kept damp with short waterings, out of the morning plan.
        public var new_until: Int?
        public var isNew: Bool { (new_until ?? 0) > Int(Date().timeIntervalSince1970) }
        public var sunByHour: Bool { (sun_from ?? -1) >= 0 || (sun_to ?? -1) >= 0 }
        /// How steep it is, percent (nil: firmware before 0.1.5). On a slope it waters in shorter rounds.
        public var slope: Int?
        public var adjust: Double
        public var deficit_in: Double
        public var bucket_in: Double
        /// What it's expected to use the day being planned (inches), once a nightly plan has run.
        public var use_in: Double?
        public var kc: Double
        public var use_k: Double?
        public var hold_k: Double?
        public var looks: Int?
        /// The lawn or bed it's part of ("" or nil: on its own). A group shares all but its sprinklers.
        public var group: String?
        /// The smart program that waters it ("" or nil: none).
        public var program: String?
        public var id: Int { zone }

        /// What it has learned from your looks, in plain words (nil: nothing yet, or just as the tables say).
        public var learnedText: String? {
            let u = use_k ?? 1, h = hold_k ?? 1
            var parts: [String] = []
            if h < 0.9 { parts.append("holds a bit less water than I expected (sandier soil or shallower roots), so it gets smaller drinks more often") }
            if h > 1.1 { parts.append("holds more water than I expected (deeper roots or heavier soil), so it gets deeper drinks less often") }
            if u > 1.1 { parts.append("gets thirsty faster than I expected (more sun or heat), so it gets more") }
            if u < 0.9 { parts.append("stays moist longer than I expected, so it gets less") }
            return parts.isEmpty ? nil : "It " + parts.joined(separator: ", and ") + "."
        }
    }
    public struct PlanZone: Codable, Equatable, Identifiable {
        public let zone: Int
        public let need_in: Double
        public let seconds: Int
        public let wind_mph: Double
        public let loss: Double
        public let why: String
        public var cycle_seconds: Int?
        public var id: Int { zone }
    }
    public struct Plan: Codable, Equatable {
        public let at: Int
        public let ok: Bool
        public let water: Bool
        public let deferred: Bool
        public let start: Int
        public let start_min: Int
        public var starts_min: [Int]?
        /// The waterings expected after this one (unix start times), from the forecast; the program has their days on.
        public var ahead: [Int]?
        public let loss: Double
        public let sunrise: Int
        public let summary: String
        public let zones: [PlanZone]
    }
    /// A program with smart watering on, and its last plan.
    public struct SmartProgram: Codable, Equatable, Identifiable {
        public let program: String
        public let smart: Program.Smart
        public let plan: Plan?
        public var id: String { program }
    }
    public var programs: [SmartProgram]
    public var check_ins: Bool?
    /// A short afternoon spray on cool-season grass when 100 °F or more is forecast.
    public var cool: Bool?
    public let plan_at: Int
    public var zones: [Zone]
    public let error: String
    public func plan(_ letter: String) -> Plan? { programs.first { $0.program == letter }?.plan }
    /// A check-in waiting for an answer: "how does this zone look?"
    public struct Ask: Codable, Equatable { public let zone: Int; public let at: Int; public let reason: String }
    public var ask: Ask?
    /// Zones it waters that another program waters too: they'd get water twice.
    public struct AlsoIn: Codable, Equatable, Hashable { public let zone: Int; public let program: String; public let seconds: Int }
    public var also_in: [AlsoIn]?

    /// The plants the module knows, in the order the app offers them.
    public static let plants: [(id: String, name: String)] = [
        ("tall_fescue", "Tall fescue"), ("kentucky_bluegrass", "Kentucky bluegrass"), ("perennial_ryegrass", "Perennial ryegrass"),
        ("fine_fescue", "Fine fescue"), ("cool_grass", "Other cool-season grass"), ("bermuda", "Bermuda"), ("st_augustine", "St. Augustine"),
        ("zoysia", "Zoysia"), ("buffalograss", "Buffalograss"), ("warm_grass", "Other warm-season grass"), ("shrubs", "Shrubs"),
        ("trees", "Trees"), ("natives", "Natives and desert plants"), ("vegetables", "Vegetables"),
    ]
    public static func plantName(_ id: String) -> String { plants.first { $0.id == id }?.name ?? id }
}

/// POST /api/smart/report: what the zone learned from a look, and the new state.
public struct SmartReport: Codable { public let learned: String; public let smart: SmartState }

/// Water amounts in the phone's own units.
public enum WaterUnit {
    public static var gallons: Bool { Locale.current.measurementSystem == .us }
    public static func text(_ litres: Double) -> String {
        let v = gallons ? litres / 3.785 : litres
        return "\(Int(v.rounded()).formatted()) \(gallons ? "gal" : "L")"
    }
    public static func rate(_ lpm: Double) -> String {
        gallons ? String(format: "%.1f gal/min", lpm / 3.785) : String(format: "%.1f L/min", lpm)
    }
}

public struct ProgramsReply: Codable {
    public let programs: [Program]
    public var order: [String]?           // run order: back to back from the first one's start times
    public var order_own_days: [String]?  // programs in the order that keep their own days (only the start time is set)
    public var order_problem: String?
}

public struct ProgramWriteReply: Codable {
    public let ok: Bool
    public let error: String?
    public let programs: ProgramsReply?
}

/// Reply to a command: {"ok": true, "status": {...}} or {"ok": false, "error": "..."}.
public struct CommandReply: Codable {
    public let ok: Bool
    public let error: String?
    public let status: ModuleStatus?
}

public extension Int {
    /// 2700 -> "45 min", 5400 -> "1 h 30 min"
    public var durationText: String {
        let m = (self + 59) / 60
        if m < 60 { return "\(m) min" }
        return m % 60 == 0 ? "\(m / 60) h" : "\(m / 60) h \(m % 60) min"
    }
    /// 420 -> "7:00 AM" in the phone's own clock style
    public var clockText: String {
        var c = DateComponents()
        c.hour = self / 60
        c.minute = self % 60
        let d = Calendar.current.date(from: c) ?? Date()
        return d.formatted(date: .omitted, time: .shortened)
    }

    /// 75 -> "1:15"
    public var minutesSeconds: String { String(format: "%d:%02d", self / 60, self % 60) }
}

/// What a zone waters. Set once (Today → Edit zones, or a zone's long-press menu), stored on the module; Keep dry's
/// "the lawn" is the zones marked lawn, so the beds and drips keep their watering. These are the ready-made ones; a
/// zone's kind can also be the owner's own words ("Veggie patch"), kept as typed.
public enum ZoneKind: String, CaseIterable, Identifiable, Sendable {
    case lawn, beds, planters, drip, trees
    public var id: String { rawValue }
    public var title: String {
        switch self {
        case .lawn: "Lawn"
        case .beds: "Beds"
        case .planters: "Planters"
        case .drip: "Drip"
        case .trees: "Trees"
        }
    }
    public var symbol: String {
        switch self {
        case .lawn: "leaf"
        case .beds: "camera.macro"
        case .planters: "cube"
        case .drip: "drop"
        case .trees: "tree"
        }
    }
}

extension ZoneKind {
    /// "Lawn" for "lawn", or the owner's own kind as typed.
    public static func title(_ raw: String) -> String { ZoneKind(rawValue: raw)?.title ?? raw }
    public static func symbol(_ raw: String) -> String { ZoneKind(rawValue: raw)?.symbol ?? "tag" }
    /// The kinds these zones use: the ready-made ones in their order, then the owner's own, A to Z.
    public static func inUse(_ zones: [ModuleStatus.Zone]) -> [String] {
        let used = Set(zones.compactMap { $0.kind }.filter { !$0.isEmpty })
        return allCases.map(\.rawValue).filter(used.contains) + used.filter { ZoneKind(rawValue: $0) == nil }.sorted()
    }
    /// What to offer when picking one: every ready-made kind, then the owner's own already in use.
    public static func choices(_ zones: [ModuleStatus.Zone]) -> [String] {
        allCases.map(\.rawValue) + inUse(zones).filter { ZoneKind(rawValue: $0) == nil }
    }
}

/// GET /api/feeding: the yard's year (learned once from its temperature history) and each zone group's feeding.
public struct FeedingState: Codable, Equatable {
    public struct Climate: Codable, Equatable {
        public var ok: Bool
        public var loading: Bool
        public var located: Bool
        public var years: Int?
        public var from: Int?
        public var month_c: [Double]?
        public var first_frost: Int?
        public var last_frost: Int?
        public var error: String?
    }
    public struct Bag: Codable, Equatable {
        public var n: Double
        public var p: Double
        public var k: Double
        public var slow: Int?
        public init(n: Double, p: Double, k: Double, slow: Int?) { self.n = n; self.p = p; self.k = k; self.slow = slow }
        /// "32-0-10"
        public var label: String { [n, p, k].map { $0.formatted(.number.precision(.fractionLength(0...1))) }.joined(separator: "-") }
    }
    public struct Settings: Codable, Equatable {
        public var area_sqft: Int
        public var clippings: Bool
        public var budget: Int
        public var bag: Bag?
    }
    public struct Feeding: Codable, Equatable, Identifiable {
        public var date: String   // "2027-03-15", local
        public var n: Double      // lb N per 1,000 sq ft
        public var lb: Double     // of the bag, for the lawn (0: no bag or size yet)
        public var done: Bool
        public var id: String { date }
        public var day: Date? {
            let p = date.split(separator: "-").compactMap { Int($0) }
            guard p.count == 3 else { return nil }
            return Calendar.current.date(from: DateComponents(year: p[0], month: p[1], day: p[2]))
        }
    }
    public struct Fed: Codable, Equatable, Identifiable {
        public var at: Int
        public var n: Double
        public var lb: Double
        public var what: String
        public var id: Int { at }
    }
    public struct Group: Codable, Equatable, Identifiable {
        public var group: String
        public var plant: String
        public var soil: String
        public var lawn: Bool
        public var warm: Bool
        public var settings: Settings
        public var ok: Bool
        public var why: String?
        public var gp: [Double]?
        public var year_n: Double?
        public var dose_cap: Double?
        public var resting: Bool?
        public var given_this_year: Double?
        public var plan: [Feeding]?
        public var next: Int?
        public var log: [Fed]
        public var id: String { group }
        public var nextFeeding: Feeding? {
            guard let next, let plan, next >= 0, next < plan.count else { return nil }
            return plan[next]
        }
        public var isSetUp: Bool { settings.area_sqft > 0 }
    }
    public var today: String
    public var climate: Climate
    public var groups: [Group]
    public func group(_ name: String) -> Group? { groups.first { $0.group == name } }
}

/// A buried valve box: where it is and which zones' valves are in it (GET /api/valves).
public struct ValveBox: Codable, Equatable, Identifiable {
    public var id: Int           // 0: not saved yet
    public var zones: [Int]
    public var lat: Double?      // missing: only a note
    public var lon: Double?
    public var accuracy_m: Double?
    public var source: String?   // "phone", "map" (placed by hand) or "survey"
    public var point: String?    // its id in the survey
    public var photo: Int?       // when its photo was taken (missing: none)
    public var note: String
    public var at: Int
    public static let maxPhoto = 40_000
    public init(id: Int, zones: [Int], lat: Double?, lon: Double?, accuracy_m: Double?, source: String? = nil, point: String? = nil, note: String, at: Int) {
        self.id = id; self.zones = zones; self.lat = lat; self.lon = lon; self.accuracy_m = accuracy_m
        self.source = source; self.point = point; self.note = note; self.at = at
    }
}

/// Where the controller itself is (firmware with "place").
public struct ControllerPlace: Codable, Equatable {
    public var lat: Double
    public var lon: Double
    public var accuracy_m: Double?
    public var source: String?   // "phone" or "map"
    public var note: String
    public var at: Int
    public init(lat: Double, lon: Double, accuracy_m: Double?, source: String?, note: String, at: Int = 0) {
        self.lat = lat; self.lon = lon; self.accuracy_m = accuracy_m; self.source = source; self.note = note; self.at = at
    }
}

/// A property's map (GET /api/valves): its valve boxes, and its controller once that's placed.
public struct PropertyPlaces: Codable, Equatable {
    public var valves: [ValveBox]
    public var controller: ControllerPlace?
    public init(valves: [ValveBox], controller: ControllerPlace? = nil) { self.valves = valves; self.controller = controller }
}

/// Mowing (GET /api/mowing): each lawn's height, and about when it's next due.
public struct MowingState: Codable, Equatable {
    public struct Mowed: Codable, Equatable, Identifiable {
        public var at: Int
        public var cut: String   // "tips", "third", "more", or "" when not said
        public var id: Int { at }
    }
    public struct Group: Codable, Equatable {
        public var group: String
        public var lawn: Bool
        public var ok: Bool
        public var why: String?
        public var own_height: Bool?
        public var height: Double?
        public var recommended: Double?
        public var raised: Bool?     // recommended is up for summer
        public var low: Double?
        public var top: Double?
        public var mow_at: Double?
        public var days: Int?        // about how long between cuts now
        public var state: String?    // resting, unknown, wait, due, late
        public var now_in: Double?   // estimated height today
        public var last: String?
        public var from: String?     // the window for the next cut
        public var to: String?
        public var pace: Double?
        public var log: [Mowed]
    }
    public var today: String
    public var hot: Bool
    public var groups: [Group]
    public func group(_ name: String) -> Group? { groups.first { $0.group == name } }
    public static func day(_ s: String?) -> Date? {
        let p = (s ?? "").split(separator: "-").compactMap { Int($0) }
        return p.count == 3 ? Calendar.current.date(from: DateComponents(year: p[0], month: p[1], day: p[2])) : nil
    }
}
