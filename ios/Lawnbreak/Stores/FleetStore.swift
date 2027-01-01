import Foundation
import Network
import Observation
import LawnbreakKit

/// Every controller this phone looks after: finds them on the network, remembers them (by module id,
/// so a new DHCP address doesn't matter), groups them into sites and groups, and runs bulk actions.
@MainActor
@Observable
final class FleetStore {
    /// What the phone remembers about a controller. The name lives on the module; the site and groups
    /// are this phone's own way of organizing its fleet.
    struct Record: Codable, Identifiable, Equatable {
        var id: String
        var name: String
        var url: URL
        var site: String = ""
        var groups: [String] = []
        var box: String? = nil      // module tunnel key (hex)
        var relay: String? = nil    // its relay ("" = remote access off)
        var local: String? = nil    // its name on the home network ("pi-tap.local:8080")
    }

    /// A module seen on the network that isn't in the fleet yet.
    struct Found: Identifiable, Equatable {
        let id: String
        let name: String
        let url: URL
        var box: String? = nil
        var relay: String? = nil
    }

    private(set) var records: [Record] = [] { didSet { save(); Snapshots.changed() } }
    private(set) var stores: [String: ControllerStore] = [:]
    private(set) var found: [Found] = []
    var selectedID: String? { didSet { UserDefaults.standard.set(selectedID, forKey: "fleet.selected"); Snapshots.changed() } }
    /// Fleet programs by tag: the shared schedule. Kept on this phone (it's the fleet manager's plan);
    /// the tags themselves live on each controller.
    private(set) var plans: [String: FleetPlan] = [:] { didSet { savePlans() } }

    private let browser = ModuleBrowser()
    /// Network changes (Wi-Fi on or off, a different network): controllers going through the relay check for home.
    private let paths = NWPathMonitor()
    private var lastPath: String?
    private var active = false

    init() {
        paths.pathUpdateHandler = { [weak self] path in
            let key = path.status == .satisfied ? path.availableInterfaces.map(\.name).joined(separator: ",") : "none"
            Task { @MainActor in self?.networkChanged(key) }
        }
        paths.start(queue: .main)
        if let data = UserDefaults.standard.data(forKey: "fleet.v1"),
           let r = try? JSONDecoder().decode([Record].self, from: data) {
            records = r
        }
        for r in records { Demo.start(r.id) }   // the demo's are in this app, so start them before connecting
        for r in records {
            let c = ControllerStore(id: r.id, name: r.name, url: r.url)
            c.update(box: r.box, relay: r.relay)
            c.localName = r.local
            stores[r.id] = c
        }
        #if DEBUG
        // -debugSimOnly YES: drop every controller that isn't a simulator (tools/sim-fleet.sh) or the demo, so tests
        // can never write to a real controller
        if UserDefaults.standard.bool(forKey: "debugSimOnly") {
            for r in records where !Self.pretend(r.id) { stores[r.id] = nil }
            records.removeAll { !Self.pretend($0.id) }
            if selectedID.flatMap({ stores[$0] }) == nil { selectedID = records.first?.id }
        }
        // -debugKeep ID: a one-controller home for screenshots (everything else is dropped and ignored)
        if let keep = UserDefaults.standard.string(forKey: "debugKeep") {
            for r in records where r.id != keep { stores[r.id] = nil }
            records.removeAll { $0.id != keep }
            selectedID = records.first?.id
        }
        print("fleet: loaded", records.map(\.id))
        #endif
        selectedID = UserDefaults.standard.string(forKey: "fleet.selected")
        if let data = UserDefaults.standard.data(forKey: "fleet.plans.v1"),
           let p = try? JSONDecoder().decode([String: FleetPlan].self, from: data) { plans = p }
        if selectedID.flatMap({ stores[$0] }) == nil { selectedID = records.first?.id }
        // the single-module app saved one address; bring it into the fleet
        if records.isEmpty, let s = UserDefaults.standard.string(forKey: "moduleURL") {
            UserDefaults.standard.removeObject(forKey: "moduleURL")
            Task { _ = await addAddress(s) }
        }
    }

    #if DEBUG
    private static func pretend(_ id: String) -> Bool { id.hasPrefix("sim-") || Demo.contains(id) }
    #endif

    private func savePlans() {
        if let data = try? JSONEncoder().encode(plans) { UserDefaults.standard.set(data, forKey: "fleet.plans.v1") }
    }

    private func save() {
        if let data = try? JSONEncoder().encode(records) { UserDefaults.standard.set(data, forKey: "fleet.v1") }
    }

    // MARK: access

    var selected: ControllerStore? { selectedID.flatMap { stores[$0] } }
    /// A notification was tapped: show that controller's Today. RootView watches this.
    var opening: String?
    func open(_ id: String) {
        guard stores[id] != nil else { return }
        selectedID = id
        opening = id
    }
    var controllers: [ControllerStore] { records.compactMap { stores[$0.id] } }
    func record(_ id: String) -> Record? { records.first { $0.id == id } }

    /// Sites in name order, each with its controllers; controllers without a site go under "".
    var sites: [(name: String, controllers: [ControllerStore])] {
        let named = siteNames + (records.contains { $0.site.isEmpty } ? [""] : [])   // unsited last
        return named.map { site in
            let rs = records.filter { $0.site == site }.sorted { $0.name < $1.name }
            return (name: site, controllers: rs.compactMap { stores[$0.id] })
        }
    }
    var siteNames: [String] { Array(Set(records.map(\.site).filter { !$0.isEmpty })).sorted() }
    var groupNames: [String] { Array(Set(records.flatMap(\.groups))).sorted() }

    // MARK: lifecycle

    func activate() {
        active = true
        stores.values.forEach { $0.activate() }
        browser.start { [weak self] url, _ in
            Task { await self?.seen(url) }
        }
    }

    private func networkChanged(_ key: String) {
        defer { lastPath = key }
        guard active, lastPath != nil, key != lastPath, key != "none" else { return }
        for c in stores.values where c.viaRelay { Task { await c.tryDirect() } }
    }

    func deactivate() {
        active = false
        browser.stop()
        stores.values.forEach { $0.deactivate() }
    }

    /// A module answered on the network: update a known one's address, or offer it to add.
    private func seen(_ url: URL) async {
        guard let info = try? await ModuleAPI(base: url).info() else { return }
        let id = info.id ?? url.host() ?? url.absoluteString
        #if DEBUG
        if UserDefaults.standard.bool(forKey: "debugSimOnly") && !Self.pretend(id) { return }
        if let keep = UserDefaults.standard.string(forKey: "debugKeep"), id != keep { return }
        #endif
        if let i = records.firstIndex(where: { $0.id == id }) {
            if records[i].url != url { records[i].url = url }
            if records[i].name != info.name { records[i].name = info.name }
            if let b = info.box, records[i].box != b { records[i].box = b }
            if let r = info.relay, records[i].relay != r { records[i].relay = r }
            if let l = info.local, records[i].local != l { records[i].local = l }
            stores[id]?.localName = info.local ?? records[i].local
            stores[id]?.update(box: info.box, relay: info.relay)
            stores[id]?.update(url: url)
            stores[id]?.update(name: info.name)
            return
        }
        // simulated controllers (tools/sim-fleet.sh on a developer's Mac) announce themselves on the Wi-Fi like real
        // ones; only test runs (-debugSimOnly / -debugKeep) see them, so they never turn up on a real phone's fleet
        if id.hasPrefix("sim-") && !UserDefaults.standard.bool(forKey: "debugSimOnly") && UserDefaults.standard.string(forKey: "debugKeep") == nil { return }
        let f = Found(id: id, name: info.name, url: url, box: info.box, relay: info.relay)
        #if DEBUG
        if UserDefaults.standard.bool(forKey: "debugAddFound") { add(f); return }   // screenshots of a full fleet
        #endif
        if records.isEmpty {
            add(f)   // the first one is yours: a one-controller home needs no setup
        } else if !found.contains(where: { $0.id == id }) {
            found.append(f)
            found.sort { $0.name < $1.name }
        }
    }

    // MARK: editing the fleet

    func add(_ f: Found, site: String = "") {
        found.removeAll { $0.id == f.id }
        if let i = records.firstIndex(where: { $0.id == f.id }) {
            // already known (e.g. joined again with a fresh invite): take the new details and reconnect now
            records[i].url = f.url
            if let b = f.box { records[i].box = b }
            if let r = f.relay { records[i].relay = r }
            if let c = stores[f.id] {
                c.update(box: f.box, relay: f.relay)
                c.reconnect(url: f.url)
            }
            return
        }
        records.append(Record(id: f.id, name: f.name, url: f.url, site: site, box: f.box, relay: f.relay))
        let c = ControllerStore(id: f.id, name: f.name, url: f.url)
        c.update(box: f.box, relay: f.relay)
        stores[f.id] = c
        if active { c.activate() }
        if selectedID == nil { selectedID = f.id }
    }

    /// Add a controller by typing its address ("192.168.1.220", "pi-tap.local:8080").
    func addAddress(_ text: String) async -> String? {
        var t = text.trimmingCharacters(in: .whitespacesAndNewlines)
        if t.isEmpty { return "Type an address." }
        if !t.contains("://") { t = "http://" + t }
        guard var c = URLComponents(string: t) else { return "That isn't an address." }
        c.path = ""
        // no port typed: the Pi serves on 8080, an ESP32 module on 80
        var tries: [URL] = []
        if c.port != nil { if let u = c.url { tries = [u] } } else {
            for p in [8080, 80] { c.port = p; if let u = c.url { tries.append(u) } }
        }
        guard !tries.isEmpty else { return "That isn't an address." }
        for url in tries { if let info = try? await ModuleAPI(base: url).info() { return added(info, at: url) } }
        return "No Lawnbreak module answered at \(tries[0].host() ?? t)."
    }

    private func added(_ info: ModuleInfo, at url: URL) -> String? {
        let id = info.id ?? url.host() ?? url.absoluteString
        #if DEBUG
        if UserDefaults.standard.bool(forKey: "debugSimOnly") && !Self.pretend(id) { return "Sim-only test run: not adding a real controller." }
        #endif
        if record(id) != nil { stores[id]?.update(url: url); return nil }
        add(Found(id: id, name: info.name, url: url, box: info.box, relay: info.relay))
        return nil
    }

    func remove(_ id: String) {
        stores[id]?.deactivate()
        stores[id] = nil
        records.removeAll { $0.id == id }
        if selectedID == id { selectedID = records.first?.id }
        if Demo.contains(id) { Demo.forget(id) }
    }

    func setSite(_ id: String, _ site: String) {
        guard let i = records.firstIndex(where: { $0.id == id }) else { return }
        records[i].site = site.trimmingCharacters(in: .whitespaces)
    }

    func setGroups(_ id: String, _ groups: [String]) {
        guard let i = records.firstIndex(where: { $0.id == id }) else { return }
        records[i].groups = groups.map { $0.trimmingCharacters(in: .whitespaces) }.filter { !$0.isEmpty }
    }

    /// Renames on the module (every phone sees it) and here.
    func rename(_ id: String, to name: String) async -> String? {
        guard let c = stores[id] else { return "Unknown controller" }
        if let e = await c.renameController(name) { return e }
        if let i = records.firstIndex(where: { $0.id == id }) { records[i].name = c.name }
        return nil
    }

    // MARK: fleet programs

    struct Member: Identifiable {
        let controller: ControllerStore
        let program: Program
        var id: String { controller.id + "/" + program.program }
    }

    /// Every tag in use on any controller, plus plans with no members yet.
    var tags: [String] {
        Array(Set(controllers.flatMap { $0.programs.compactMap(\.fleetTag) }).union(plans.keys)).sorted()
    }

    func members(_ tag: String) -> [Member] {
        controllers.sorted { $0.name < $1.name }.flatMap { c in
            c.programs.filter { $0.fleetTag == tag }.map { Member(controller: c, program: $0) }
        }
    }

    /// The saved plan, or one adopted from the first member's current schedule.
    func plan(_ tag: String) -> FleetPlan {
        plans[tag] ?? FleetPlan(tag: tag, from: members(tag).first?.program)
    }

    func savePlan(_ p: FleetPlan) { plans[p.tag] = p }

    func setTag(_ controllerID: String, _ letter: String, _ tag: String) async -> String? {
        guard let c = stores[controllerID] else { return "Unknown controller" }
        return await c.setTag(letter, tag)
    }

    /// Removes a fleet program: untags its programs (their schedules stay as they are) and forgets the plan.
    func deletePlan(_ tag: String) async {
        for m in members(tag) { _ = await m.controller.setTag(m.program.program, "") }
        plans[tag] = nil
    }

    /// Writes `plan` to every program tagged with it, each controller working out its own start times.
    func apply(_ plan: FleetPlan) async -> [BulkResult] {
        savePlan(plan)
        let byController = Dictionary(grouping: members(plan.tag), by: { $0.controller.id })
        return await withTaskGroup(of: [BulkResult].self) { group in
            for (_, ms) in byController {
                let c = ms[0].controller
                group.addTask { @MainActor in
                    var out: [BulkResult] = []
                    for slot in FleetScheduler.slots(for: plan, programs: c.programs) {
                        let label = "\(c.name) · Program \(slot.program)"
                        guard let p = c.programs.first(where: { $0.program == slot.program }),
                              let q = FleetScheduler.applying(plan, slot: slot, to: p) else {
                            out.append(BulkResult(id: c.id + slot.program, name: label, error: slot.problem ?? "Can't schedule"))
                            continue
                        }
                        let err = await c.applyFleet(q)
                        out.append(BulkResult(id: c.id + slot.program, name: label, error: err))
                    }
                    return out
                }
            }
            var all: [BulkResult] = []
            for await r in group { all += r }
            return all.sorted { $0.name < $1.name }
        }
    }

    /// Pauses (or resumes) every program in a fleet program, e.g. all Lawn during a hosepipe ban.
    func setPaused(_ tag: String, _ pause: Bool, note: String) async -> [BulkResult] {
        var out: [BulkResult] = []
        for m in members(tag) where (m.program.paused != nil) != pause {
            let label = "\(m.controller.name) · \(m.program.title)"
            let err = pause ? await m.controller.pause(m.program.program, note: note)
                            : await m.controller.resume(m.program.program)
            out.append(BulkResult(id: m.controller.id + m.program.program, name: label, error: err))
        }
        return out
    }

    // MARK: bulk actions

    enum BulkAction: Equatable {
        case rainDelay(days: Int)
        case seasonal(pct: Int)
        case stop

        var title: String {
            switch self {
            case .rainDelay(let d): return d == 0 ? "Clear rain delay" : "Rain delay \(d) day\(d == 1 ? "" : "s")"
            case .seasonal(let p): return "Seasonal adjust \(p)%"
            case .stop: return "Stop watering"
            }
        }
    }

    struct BulkResult: Identifiable {
        let id: String
        let name: String
        let error: String?
    }

    /// Runs one action on many controllers at once and reports each one's outcome.
    func run(_ action: BulkAction, on ids: [String]) async -> [BulkResult] {
        await withTaskGroup(of: BulkResult.self) { group in
            for id in ids {
                guard let c = stores[id] else { continue }
                group.addTask { @MainActor in
                    let err: String?
                    switch action {
                    case .rainDelay(let d): err = await c.perform(async: { try await $0.rainDelay(days: d) })
                    case .stop: err = await c.perform(async: { try await $0.stop() })
                    case .seasonal(let p): err = await c.setSeasonal(p)
                    }
                    return BulkResult(id: id, name: c.name, error: err)
                }
            }
            var out: [BulkResult] = []
            for await r in group { out.append(r) }
            return out.sorted { $0.name < $1.name }
        }
    }
}
