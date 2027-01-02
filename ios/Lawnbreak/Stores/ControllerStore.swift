import Foundation
import Observation
import LawnbreakKit

/// One controller: keeps its live event stream open, holds its status and programs, runs commands.
/// FleetStore owns one of these per saved controller.
@MainActor
@Observable
final class ControllerStore {
    enum Link: Equatable {
        case searching            // no module address yet
        case connecting
        case live
        case offline(String)
    }

    private(set) var status: ModuleStatus? {
        didSet { statusChanged(from: oldValue) }
    }
    /// The controller's date and time, apart from the status: it ticks every second, and every screen that reads the
    /// status would redraw with it (an open menu's words pulsed, and Settings moved under a scrolling finger).
    private(set) var clock = ""
    @ObservationIgnored private var lastBeat = Date.distantPast
    private func take(_ s: ModuleStatus) {
        let now = "\(s.date) \(s.time)"
        if clock != now { clock = now }
        if let old = status, s.sameButClock(old) {
            // nothing new, but it was heard from: the widgets' "updated" and the Lock Screen card keep in step
            if Date().timeIntervalSince(lastBeat) > 30 { beat() }
        } else { status = s }
    }
    private func beat() {
        lastBeat = Date()
        LiveActivities.update(self)
        Snapshots.changed()
    }

    /// What Settings shows from the module, kept between visits so its sections don't grow while you scroll.
    private(set) var clockState: ModuleAPI.ClockState?
    private(set) var relayState: RelayState?
    private(set) var alertsState: ModuleAPI.AlertsState?
    func take(clock c: ModuleAPI.ClockState) { if clockState != c { clockState = c } }
    func take(relay r: RelayState) { if relayState != r { relayState = r } }
    func take(alerts a: ModuleAPI.AlertsState) { if alertsState != a { alertsState = a } }
    /// Reads them all at once; one that can't be read keeps what it had. What's still missing is asked for again, less
    /// and less often: a module that has just connected is busy and may not answer the first time.
    func loadSettings() async {
        for wait in [1, 2, 3, 5, 10, 20, 30, 0] {
            guard let api else { return }
            async let c = try? api.clock(), r = try? api.relayState(), a = try? api.alerts()
            if let c = await c { take(clock: c) }
            if let r = await r { take(relay: r) }
            if let a = await a { take(alerts: a) }
            if moduleVersion == nil { await refreshInfo() }
            if clockState?.drift_s != nil && relayState != nil && alertsState != nil { return }
            if wait == 0 { return }
            try? await Task.sleep(for: .seconds(wait))
            if Task.isCancelled { return }   // Settings was left
        }
    }
    private(set) var programs: [Program] = []
    /// Remaining seconds when the current zone was first seen running: the progress ring's full length.
    private(set) var runLength: [Int: Int] = [:]
    private(set) var link: Link = .searching
    let id: String
    /// The controller's own name (set on the module, shared by every phone).
    private(set) var name: String
    var busy = false
    var errorMessage: String?

    /// Who this phone is to the controller (firmware/core/auth.hpp).
    enum Access: Equatable {
        case unknown
        case unclaimed          // open to anyone on the network, as before claiming
        case mine(Grant)        // this phone's role there
        case none(String)       // claimed by someone else, or our access was removed or expired
    }
    private(set) var access: Access = .unknown {
        didSet {
            switch access {
            case .mine(let g): lastAccess = g.role
            case .unclaimed: lastAccess = "unclaimed"
            default: break
            }
            Snapshots.changed()
            if noAccess, !Self.isNone(oldValue) { Task { await DevicePairing.sync() } }   // turned away: maybe the owner's other device can add us
        }
    }
    /// Our role here last time ("unclaimed" if nobody's): Settings lays out its rows with it before the module answers.
    private(set) var lastAccess: String {
        get { UserDefaults.standard.string(forKey: "lastAccess.\(id)") ?? "owner" }
        set { if newValue != lastAccess { UserDefaults.standard.set(newValue, forKey: "lastAccess.\(id)") } }
    }
    /// Claimed by someone else, or our access was removed: reached, and refused.
    var noAccess: Bool { Self.isNone(access) }
    private static func isNone(_ a: Access) -> Bool { if case .none = a { return true } else { return false } }
    var myGrant: Grant? { if case .mine(let g) = access { return g } else { return nil } }
    /// May this phone do `perm`? Unclaimed controllers let anyone.
    func may(_ perm: String) -> Bool {
        switch access {
        case .unclaimed, .unknown: return true
        case .none: return false
        case .mine(let g):
            let level = ["viewer": 0, "operator": 1, "manager": 2, "owner": 3]
            return (level[g.role] ?? 0) >= (level[perm] ?? 3)
        }
    }

    /// Asks the controller who this phone is.
    func refreshAccess() async {
        guard let api else { return }
        do {
            let c = try await api.claimState()
            set(c.claimed != true ? .unclaimed : .mine(try await api.whoami()))
        } catch ModuleError.noAccess(let why) {
            set(.none(why.prefix(1).uppercased() + why.dropFirst()))
        } catch {}
    }

    /// Only when it changed: every assignment redraws the screens that show it.
    private func set(_ a: Access) { if access != a { access = a } }

    private(set) var moduleURL: URL?
    /// Its name on the home network ("pi-tap.local:8080"), from /api/info: what the app shares instead of the IP
    /// address, which the router may change.
    var localName: String?
    /// The module's firmware ("0.1.0+3a962b2") and whether it takes updates over Wi-Fi (ESP32 modules do; the Pi doesn't).
    var moduleVersion: String?
    var takesUpdates = false
    /// Its API generation (/api/info "api"); higher than `knownModuleAPI` means it needs a newer app.
    var moduleAPI = 1
    /// The published release as the module sees it (GET /api/update), nil on firmware without it.
    var moduleRelease: UpdateState?
    /// The published release as this phone fetched it, when the module couldn't (no internet there, or older firmware).
    var phoneRelease: PublishedRelease?

    func refreshInfo() async {
        guard let api, let i = try? await api.info() else { return }
        if let n = i.local, !n.isEmpty { localName = n }   // its network name, for sharing
        moduleVersion = i.version
        takesUpdates = i.updates ?? false
        UserDefaults.standard.set(takesUpdates ? i.version ?? "" : "none", forKey: "lastModule.\(id)")
        moduleAPI = i.api
        guard takesUpdates, !viaRelay else { return }
        moduleRelease = try? await api.updateState()
        if (moduleRelease?.latest ?? "").isEmpty { phoneRelease = await PublishedRelease.latest() }
    }

    /// Settings' Module section, there before the module has answered: the version it had last time ("…" if never
    /// read), or nil for one that doesn't take updates.
    var shownModuleVersion: String? {
        if let moduleVersion { return takesUpdates ? moduleVersion : nil }
        let last = UserDefaults.standard.string(forKey: "lastModule.\(id)") ?? ""
        return last == "none" ? nil : last.isEmpty ? "…" : last
    }

    /// The newest firmware this person can put on the module (the owner, at home): the published release, through
    /// the module or this phone, or the copy inside this app, whichever is highest and higher than the module's.
    var updateOffer: ModuleUpdateOffer? {
        guard takesUpdates, !viaRelay, myGrant == nil || myGrant?.role == "owner", let mine = moduleVersion else { return nil }
        var best: ModuleUpdateOffer?
        func consider(_ o: ModuleUpdateOffer) {
            if ModuleFirmware.isNewer(o.version, than: mine), best.map({ ModuleFirmware.isNewer(o.version, than: $0.version) }) ?? true { best = o }
        }
        if let r = moduleRelease, let v = r.latest, !v.isEmpty, r.busy != true { consider(.init(version: v, source: .module, notes: r.notes)) }
        if let p = phoneRelease { consider(.init(version: p.version, source: .phone(p), notes: p.notes)) }
        if let b = ModuleFirmware.version { consider(.init(version: b, source: .bundled, notes: nil)) }
        return best
    }
    var updateOffered: Bool { updateOffer != nil }
    /// The address to share with people (the web page, the calendar): the name if the module has one, else the IP.
    var shareHost: String? {
        if let localName, !localName.isEmpty { return localName }
        return moduleURL.map { "\($0.host() ?? ""):\($0.port ?? 80)" }
    }
    var ipHost: String? { moduleURL.map { "\($0.host() ?? ""):\($0.port ?? 80)" } }
    private var streamTask: Task<Void, Never>?
    private var active = false

    init(id: String, name: String, url: URL?) {
        self.id = id
        self.name = name
        self.moduleURL = url
    }

    /// How to reach it from away: the module's tunnel key and relay, learned at home or from an invite.
    private(set) var box: Data?
    private(set) var relayURL: URL?
    /// True while it's being reached through the relay rather than the local network.
    private(set) var viaRelay = false
    private var tunnel: RelayTunnel?

    var canUseRelay: Bool { box != nil && relayURL != nil }

    var api: ModuleAPI? {
        if viaRelay, let tunnel { return ModuleAPI(base: moduleURL ?? URL(string: "http://relay.invalid")!, tunnel: tunnel) }
        return moduleURL.map { ModuleAPI(base: $0) }
    }

    /// Remote details from /api/info or an invite. An empty relay means remote access is off.
    func update(box hex: String?, relay: String?) {
        if let hex, hex.count == 128 { box = Data(hexString: hex) }
        if let relay { relayURL = relay.isEmpty ? nil : URL(string: relay) }
        if (box == nil || relayURL == nil), viaRelay { viaRelay = false; if active { connect() } }
    }

    /// Direct first (quick check), then the relay if this controller has one.
    private func chooseRoute() async -> ModuleAPI? {
        if let url = moduleURL {
            var req = URLRequest(url: url.appendingPathComponent("api/info"))
            req.timeoutInterval = 1.2   // at home it answers in milliseconds; away, every second here is a second of "Reconnecting…"
            if let (_, r) = try? await URLSession.shared.data(for: req), (r as? HTTPURLResponse)?.statusCode == 200 {
                if viaRelay { viaRelay = false; await tunnel?.close() }
                return ModuleAPI(base: url)
            }
        }
        guard let box, let relayURL else { return moduleURL.map { ModuleAPI(base: $0) } }
        if tunnel == nil { tunnel = RelayTunnel(relay: relayURL, moduleID: id, box: box) }
        viaRelay = true
        return api
    }

    // MARK: lifecycle

    /// Open the live stream (call when the app becomes active).
    func activate() {
        active = true
        guard moduleURL != nil || canUseRelay else { link = .searching; return }
        connect()
        Task {
            await refreshAccess(); await refreshPrograms(); await loadRules()   // pick up front-panel edits as soon as the app opens
            await refreshInfo()
        }
    }

    /// Close the stream (the app went to the background; iOS would cut it anyway).
    func deactivate() {
        active = false
        if link == .live { link = .connecting }   // the stream is about to close: never come back to a stale "Live"
        streamTask?.cancel()
        streamTask = nil
        // iOS cuts the relay connection in the background too. Kept, the next open sent its first request down the dead
        // socket, failed, showed "Offline" and only then dialled again: Reconnecting → Offline → Live on every return.
        if let t = tunnel { tunnel = nil; Task { await t.close() } }
    }

    /// The phone joined a network (Wi-Fi back on, arrived at the house) while this controller goes through the relay:
    /// is it answering at home now? Asked a few times, since a network that has just come up often doesn't answer at
    /// once. Yes: switch to direct quietly. The owner saw Wi-Fi come back and the app stay "Live · via relay".
    func tryDirect() async {
        for wait in [1.0, 3.0, 6.0] {
            try? await Task.sleep(for: .seconds(wait))
            guard active, viaRelay, link == .live || link == .connecting, let url = moduleURL else { return }
            var req = URLRequest(url: url.appendingPathComponent("api/info"))
            req.timeoutInterval = 1.2
            if let (_, r) = try? await URLSession.shared.data(for: req), (r as? HTTPURLResponse)?.statusCode == 200 {
                connect(quiet: link == .live)
                return
            }
        }
    }

    /// The module turned up at a new address (DHCP) or was typed in.
    func update(url: URL) {
        // It just answered on the local network (the fleet only calls this after asking it). Going through the relay,
        // as when someone who joined from away arrives at the house: switch to direct now, quietly (still "Live"
        // throughout), rather than at the next app launch.
        if active, viaRelay, link == .live {
            moduleURL = url
            connect(quiet: true)
            return
        }
        guard url != moduleURL else { return }
        let wasStuck: Bool = { if case .offline = link { return true }; return link == .searching }()
        moduleURL = url
        // a connection that's up or on its way is left alone (restarting it made the status flip Live → Reconnecting
        // → Live on every launch); the new address is used from the next connection
        if active && wasStuck { connect() }
    }

    /// After joining or a change of details: reconnect at once (skipping any back-off) and re-check access.
    func reconnect(url: URL) {
        moduleURL = url
        if active { connect() }
        Task { await refreshAccess() }
    }

    /// The fleet learned the name from /api/info before the stream opened.
    func update(name: String) { if !name.isEmpty { self.name = name } }

    private func connect(quiet: Bool = false) {
        streamTask?.cancel()
        guard moduleURL != nil || canUseRelay else { link = .searching; return }
        // Coming back from the background (or any reconnect): the last state stays on screen, but the status line says
        // "Reconnecting…" at once. "Live" only once fresh data has arrived; showing it while the old connection was
        // already gone was a fib (the owner: "it is "remembering" the live connection and showing that even though it
        // is likely stale"). The line has a fixed height, so only its words change.
        if !quiet { link = .connecting }   // quiet: relay to direct, with the data still fresh
        streamTask = Task { [weak self] in
            var delay: UInt64 = 1
            var wasLive = false   // a live connection just dropped: one quiet retry straight away before saying "Offline"
            while !Task.isCancelled {
                do {
                    guard let api = await self?.chooseRoute() else { return }
                    for try await s in api.events() {
                        guard let self else { return }
                        self.take(s)
                        if let n = s.name, !n.isEmpty, n != self.name { self.name = n }
                        if self.link != .live, self.access == .unknown { Task { await self.refreshAccess() } }   // first contact
                        if self.link != .live { self.link = .live; self.beat() }
                        delay = 1
                        wasLive = true
                    }
                    if Task.isCancelled { return }   // we closed it ourselves (a reconnect): not the module going away
                    if wasLive { wasLive = false; self?.link = .connecting; continue }
                    self?.link = .offline("The module closed the connection.")
                } catch ModuleError.noAccess {
                    if Task.isCancelled { return }
                    self?.link = .offline("\(Device.This) has no access to this controller. Ask its owner for an invite.")
                    await self?.refreshAccess()
                    delay = 30   // don't hammer a controller that has said no
                } catch {
                    if Task.isCancelled { return }
                    let remote = self?.viaRelay == true
                    if remote { await self?.tunnel?.close(); self?.tunnel = nil }
                    // Wi-Fi just went (or came back): the other way may work right away, so say "Reconnecting…" and
                    // try it now. The owner saw Offline → Reconnecting → Reconnecting via relay → Live via relay.
                    if wasLive { wasLive = false; self?.link = .connecting; continue }
                    self?.link = .offline(remote ? (error.localizedDescription) : "Can't reach the module.")
                }
                try? await Task.sleep(nanoseconds: delay * 1_000_000_000)
                delay = min(delay * 2, max(delay, 8))
            }
        }
    }

    // MARK: commands

    /// A command from a button: one at a time (busy), errors shown by the screen. Tapped in the moment the app is
    /// still connecting (just opened, coming back from the background), it waits up to 10 s for the link and then
    /// goes, rather than being ignored; if the link doesn't come, it says so and sends nothing.
    func perform(_ op: @escaping (ModuleAPI) async throws -> ModuleStatus?) {
        guard !busy else { return }
        busy = true
        errorMessage = nil
        Task {
            if !isLive {
                waitingForLink = true
                for _ in 0..<50 where !isLive { try? await Task.sleep(for: .milliseconds(200)) }
                waitingForLink = false
                guard isLive else {
                    errorMessage = "Couldn't reach \(name), so nothing was sent."
                    busy = false
                    return
                }
            }
            guard let api else { busy = false; return }
            do {
                if let s = try await op(api) { take(s) }
            } catch {
                errorMessage = error.localizedDescription
            }
            busy = false
        }
    }

    /// For Siri and the widgets, maybe with the app in the background and no stream open: picks the route
    /// (direct, else the relay) first. Throws the module's refusal or a connection error.
    func perform(routed op: (ModuleAPI) async throws -> ModuleStatus?) async throws {
        guard let api = await chooseRoute() else { throw ModuleError.refused("\(name) can't be reached.") }
        if let s = try await op(api) { take(s) }
    }

    /// A reply that carries the new status (a zone's kind changed elsewhere): show it now, before the stream does.
    func apply(_ s: ModuleStatus?) { if let s { take(s) } }

    /// The module by whichever way works right now (direct, else the relay), for work in the background.
    func routedAPI() async -> ModuleAPI? { await chooseRoute() }

    /// Async versions for bulk actions: nil on success, or the error.
    func perform(async op: (ModuleAPI) async throws -> ModuleStatus?) async -> String? {
        guard let api else { return "Not connected" }
        do {
            if let s = try await op(api) { take(s) }
            return nil
        } catch {
            return error.localizedDescription
        }
    }

    // MARK: status

    private var programsStamp: Int?

    private func statusChanged(from old: ModuleStatus?) {
        beat()
        guard let s = status else { return }
        // programs: fetch whenever the module has re-read them
        if s.programs_stamp != programsStamp, s.programs_stamp ?? 0 > 0 {
            programsStamp = s.programs_stamp
            Task { await loadPrograms() }
        }
        // remember each run's starting length for the progress ring
        if let c = s.current {
            if runLength[c.zone] == nil || c.remaining_s > runLength[c.zone]! { runLength[c.zone] = c.remaining_s }
        } else if !runLength.isEmpty {
            runLength = [:]
        }
    }

    /// Run order on this controller (["A", "B"]), and why the module couldn't keep it, if so.
    private(set) var order: [String] = []
    private(set) var orderProblem = ""
    private(set) var orderOwnDays: [String] = []

    /// Local watering rules (set via loadRules / setRules in ControllerStore+Rules).
    private(set) var rules: WateringRules?

    /// The extensions hand replies here; only this file changes the stored state.
    func take(_ r: ProgramsReply) {
        defer { Snapshots.changed() }
        programs = r.programs
        order = r.order ?? []
        orderOwnDays = r.order_own_days ?? []
        orderProblem = r.order_problem ?? ""
    }
    func take(rules r: WateringRules) { rules = r }

    /// True when commands can be sent: the app sees the module and the module sees the controller.
    var canCommand: Bool { isLive && !busy }
    private var isLive: Bool { link == .live && (status?.connected ?? false) }
    /// True when a command can be asked for: there's something on screen to act on. It may still be connecting;
    /// perform() then waits for the link (`waitingForLink`) instead of the tap being ignored.
    var canAsk: Bool { status != nil && !busy }
    private(set) var waitingForLink = false
}
