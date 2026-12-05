import Foundation

/// What the Home Screen widgets and Siri know about each controller when the app isn't running: the app writes
/// it to the shared app group whenever something a person would notice changes, and the silent iCloud "Tick"s
/// move what's watering. Watering runs and program starts are kept as times, so a widget stays right on its own.
public struct HomeSnapshot: Codable, Equatable {
    public struct Zone: Codable, Equatable, Hashable {
        public let zone: Int
        public let name: String
        public init(zone: Int, name: String) { self.zone = zone; self.name = name }
    }
    public struct ProgramRef: Codable, Equatable, Hashable {
        public let program: String
        public let title: String
        public init(program: String, title: String) { self.program = program; self.title = title }
    }
    public struct Controller: Codable, Equatable, Identifiable {
        public let id: String
        public var name: String
        public var zones: [Zone]
        public var programs: [ProgramRef]
        /// What's watering: the zone now first, then the rest of the run at their expected times.
        public var steps: [WateringAttributes.Step]
        public var runLabel: String
        public var upcoming: [Schedule.Start]
        public var rainDelayDays: Int
        public var rainDelaySince: Date      // when that count was read (it counts down a day at a time)
        public var dialOff: Bool
        public var role: String              // this phone's role there ("owner" when unclaimed)
        public var zoneLimit: [Int]          // the zones this phone may run; empty = all
        public var updated: Date
        // how the widget reaches it by itself (WidgetRefresh): its address, and its relay and tunnel key
        public var url: String?
        public var relay: String?
        public var box: String?
        public var programsStamp: Int?
        public var schedule: [Program]?      // the programs, for working out starts after a rain delay changes

        public init(id: String, name: String, zones: [Zone], programs: [ProgramRef], steps: [WateringAttributes.Step], runLabel: String,
                    upcoming: [Schedule.Start], rainDelayDays: Int, rainDelaySince: Date, dialOff: Bool, role: String,
                    zoneLimit: [Int], updated: Date) {
            self.id = id; self.name = name; self.zones = zones; self.programs = programs; self.steps = steps
            self.runLabel = runLabel; self.upcoming = upcoming; self.rainDelayDays = rainDelayDays
            self.rainDelaySince = rainDelaySince; self.dialOff = dialOff; self.role = role; self.zoneLimit = zoneLimit
            self.updated = updated
        }

        public func zoneName(_ z: Int) -> String { zones.first { $0.zone == z }?.name ?? "Zone \(z)" }
        /// The step watering at `date`, if the run is still going then.
        public func watering(at date: Date) -> WateringAttributes.Step? { steps.first { $0.start <= date && date < $0.end } }
        public func runEnd(at date: Date) -> Date? { watering(at: date) == nil ? nil : steps.last?.end }
        public func next(after date: Date) -> Schedule.Start? { upcoming.first { $0.date > date } }
        /// A scheduled watering that should be running at `date`, by the schedule alone: for a watch face that hears
        /// nothing from the phone until its app next runs (complications can't be woken). Nil when the module has
        /// told us what's actually watering (steps), or during a rain delay or with the dial OFF.
        public func planned(at date: Date) -> Schedule.Start? {
            guard steps.isEmpty || steps.last!.end <= date, !dialOff, rainDelay(at: date) == 0 else { return nil }
            return upcoming.first { $0.date <= date && date < $0.date.addingTimeInterval(TimeInterval(max($0.seconds, 60))) }
        }
        /// Days of rain delay left at `date`.
        public func rainDelay(at date: Date) -> Int {
            guard rainDelayDays > 0 else { return 0 }
            let gone = Calendar.current.dateComponents([.day], from: Calendar.current.startOfDay(for: rainDelaySince),
                                                       to: Calendar.current.startOfDay(for: date)).day ?? 0
            return max(rainDelayDays - gone, 0)
        }
        /// Folds in a fresh status (and the programs, when they were read too).
        public mutating func apply(status s: ModuleStatus, programs new: [Program]?, now: Date = Date()) {
            if let new {
                schedule = new
                programs = new.map { .init(program: $0.program, title: $0.title) }
            }
            if let n = s.name, !n.isEmpty { name = n }
            zones = s.zones.filter { !$0.isHidden }.map { .init(zone: $0.zone, name: $0.name) }   // hidden: not on the watch or in Siri
            var fresh: [WateringAttributes.Step] = []
            var t = now
            for q in s.queue.isEmpty ? (s.current.map { [$0] } ?? []) : s.queue {
                let end = t.addingTimeInterval(TimeInterval(max(q.remaining_s, 0)))
                let began = fresh.isEmpty ? s.current.flatMap { $0.zone == q.zone ? $0.started : nil }.map { Date(timeIntervalSince1970: TimeInterval($0)) } : nil
                fresh.append(.init(zone: q.zone, name: zoneName(q.zone), start: min(began ?? t, t), end: end))
                t = end
            }
            // the countdown moves every second; keep the times already written unless they've drifted
            if steps.map(\.zone) != fresh.map(\.zone) || abs((steps.last?.end ?? now).timeIntervalSince(fresh.last?.end ?? now)) >= 20 {
                steps = fresh
            }
            if let first = s.current ?? s.queue.first {
                runLabel = first.program == "manual" ? "Manual run" : (programs.first { $0.program == first.program }?.title ?? "Program \(first.program)")
            } else {
                runLabel = ""
            }
            if rainDelay(at: now) != s.rain_delay_days { rainDelaySince = now }
            rainDelayDays = s.rain_delay_days
            dialOff = s.dialOff
            if let sched = schedule {
                upcoming = Schedule.upcoming(sched, rainDelayDays: rainDelayDays, dialOff: dialOff, from: now)
            }
            if let st = s.programs_stamp, new != nil { programsStamp = st }
            updated = now
        }

        /// The Lock Screen card for the next program start (scheduled ahead on iOS 26): the programs starting
        /// then, zone by zone at their seasonally adjusted times, one after another as the controller runs them.
        /// Programs that run back to back with it (Lawnbreak's run order starts B as A ends) are on the same card.
        public func nextCard(after now: Date) -> (at: Date, state: WateringAttributes.ContentState)? {
            // a start the run now watering carries on into is already on that run's card
            let busy = runEnd(at: now).map { $0.addingTimeInterval(120) } ?? now
            guard let first = upcoming.first(where: { $0.date > now && $0.date > busy }) else { return nil }
            let steps = scheduledSteps(from: first.date, after: first.date.addingTimeInterval(-1))
            guard let end = steps.last?.end else { return nil }
            return (first.date, .init(label: WateringAttributes.ContentState.label(steps, fallback: first.title), steps: steps,
                                      runStart: first.date, runEnd: end))
        }

        /// The zones the schedule waters from `start` on, one after another: every start after `now` that comes
        /// before the run so far ends (the controller queues it) or within two minutes after (the run order).
        public func scheduledSteps(from start: Date, after now: Date) -> [WateringAttributes.Step] {
            guard let programs = schedule else { return [] }
            var t = start
            var steps: [WateringAttributes.Step] = []
            for st in upcoming where st.date > now {
                if st.date > t.addingTimeInterval(120) { break }
                guard let p = programs.first(where: { $0.program == st.program }) else { continue }
                t = max(t, st.date)
                for rt in p.run_times {
                    let secs = rt.seconds * p.seasonal_pct / 100
                    guard secs > 0 else { continue }
                    let end = t.addingTimeInterval(TimeInterval(secs))
                    steps.append(.init(zone: rt.zone, name: zoneName(rt.zone), start: t, end: end, program: st.title))
                    t = end
                }
            }
            return steps
        }

        public var canWater: Bool { role != "viewer" }
        public var canChangePrograms: Bool { role == "owner" || role == "manager" }
        public func mayRun(zone: Int) -> Bool { canWater && (zoneLimit.isEmpty || zoneLimit.contains(zone)) }
    }

    public var controllers: [Controller]

    /// What a watch face or Lock Screen widget would show, roughly: each run's zones and end times, the rain delay,
    /// the dial, the next watering. Only a change here is worth a widget reload: watchOS gives each app a small daily
    /// budget of them and quietly refuses the rest (it did, on the owner's watch, until this was used).
    public var faceKey: String {
        controllers.map { c in
            c.steps.map { "\($0.zone)@\(Int($0.end.timeIntervalSince1970 / 30))" }.joined(separator: ",")
                + "|\(c.rainDelayDays)|\(c.dialOff)|\(c.upcoming.first.map { Int($0.date.timeIntervalSince1970) } ?? 0)|\(c.name)"
        }.joined(separator: ";")
    }

    public func with(_ c: Controller) -> HomeSnapshot {
        var s = self
        if let i = s.controllers.firstIndex(where: { $0.id == c.id }) { s.controllers[i] = c }
        return s
    }
    public var selectedID: String?

    public init(controllers: [Controller] = [], selectedID: String? = nil) {
        self.controllers = controllers
        self.selectedID = selectedID
    }

    public func controller(_ id: String?) -> Controller? {
        if let id, let c = controllers.first(where: { $0.id == id }) { return c }
        return controllers.first { $0.id == selectedID } ?? controllers.first
    }

    // MARK: storage (the app group both the app and the widget extension can read)

    public static let appGroup = "group.com.lawnbreak.app"
    private static let key = "home.snapshot.v1"
    private static var defaults: UserDefaults { UserDefaults(suiteName: appGroup) ?? .standard }

    public static func load() -> HomeSnapshot {
        guard let d = defaults.data(forKey: key), let s = try? JSONDecoder().decode(HomeSnapshot.self, from: d) else { return HomeSnapshot() }
        return s
    }

    public func save() {
        if let d = try? JSONEncoder().encode(self) { Self.defaults.set(d, forKey: Self.key) }
    }
}
