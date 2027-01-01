import SwiftUI
import LawnbreakKit

/// A lawn or bed, opened from its section on Today: what the module's model knows about it right now (the water
/// in its roots, what it uses a day, its next watering, what it has learned from your looks) and its zones. Its
/// setup is a tap away.
struct ZoneGroupView: View {
    @Environment(ControllerStore.self) private var store
    let name: String
    @State private var s: SmartState?
    @State private var error: String?
    @State private var learned: String?   // what your last look taught it
    @State private var part: Set<Int> = []   // the zones that look is about; none: the whole lawn
    @State private var lookGuide = false
    @State private var feeding: FeedingState?
    @State private var feedingError: String?
    @State private var feedingSheet: FeedingSheet?
    @State private var mowing: MowingState?   // nil on firmware without it: no section
    @State private var askCut = false
    @State private var mowingHow = false
    @State private var settingUp: ZoneGroup?
    @State private var debugSetup = false
    @State private var debugZone: Int?

    private var lawn: ZoneGroup? { ZoneGroup.all(s).first { $0.name == name } }
    private var program: Program? { store.programs.first { $0.isSmart && ($0.smart?.groups.contains(name) ?? false) } }
    private func zoneName(_ z: Int) -> String { store.status?.zones.first { $0.zone == z }?.name ?? "Zone \(z)" }
    private func inches(_ v: Double) -> String { String(format: "%.2f in", v) }

    private func report(_ l: ZoneGroup, _ looks: String) {
        guard let api = store.api, let z = l.zones.first(where: \.on) ?? l.zones.first else { return }
        Task {
            do {
                let r = part.isEmpty ? try await api.reportSmart(zone: z.zone, looks: looks)
                                     : try await api.reportSmart(zones: part.sorted(), looks: looks)
                s = r.smart
                part = []
                learned = r.learned
                error = nil
            } catch { self.error = error.localizedDescription }
        }
    }

    /// All of it, or just the zones that look different (a hot strip, a shady side).
    private func partPicker(_ zones: [SmartState.Zone]) -> some View {
        LabeledContent("Which part") {
            Menu {
                Toggle("All of it", isOn: Binding(get: { part.isEmpty }, set: { _ in part = [] }))
                Divider()
                ForEach(zones) { z in
                    Toggle(zoneName(z.zone), isOn: Binding(get: { part.contains(z.zone) },
                                                           set: { if $0 { part.insert(z.zone) } else { part.remove(z.zone) } }))
                }
            } label: {
                HStack(spacing: 4) {
                    Text(part.isEmpty ? "All of it" : part.count == 1 ? zoneName(part.first!) : "\(part.count) zones")
                    Image(systemName: "chevron.up.chevron.down").font(.lbCaption)
                }
            }
            .menuActionDismissBehavior(.disabled)   // tick several
        }
    }

    var body: some View {
        Form {
            if let l = lawn {
                let watered = l.zones.filter(\.on)
                if !watered.isEmpty {   // looks tune a smart program's watering
                Section {
                    if watered.count > 1 { partPicker(watered) }
                    LookButtons { report(l, $0) }
                    if let learned { Text(learned).font(.lbCaption).foregroundStyle(.secondary) }
                } header: { Text("How does it look today?") } footer: {
                    VStack(alignment: .leading, spacing: 4) {
                        FootText("Each answer tunes its watering.")
                        Button("What to look for") { lookGuide = true }.font(.lbCaption)
                    }
                }
                }
                if l.ready {
                let bucket = l.zones.map(\.bucket_in).reduce(0, +) / Double(l.zones.count)
                let used = l.zones.map(\.deficit_in).reduce(0, +) / Double(l.zones.count)
                let uses = l.zones.compactMap(\.use_in)
                Section {
                    Gauge(value: max(0, bucket - used), in: 0...max(bucket, 0.01)) {
                        Text("Water in the roots")
                    } currentValueLabel: {
                        Text(String(format: "%.2f of %.2f in left", max(0, bucket - used), bucket))
                    }
                    if !uses.isEmpty { LabeledContent("Uses a day", value: "about " + inches(uses.reduce(0, +) / Double(uses.count))) }
                } header: { Text("Right now") } footer: {
                    FootText("It waters when about half is used.")
                }
                Section {
                    if let p = program {
                        if let plan = s?.plan(p.program), plan.at > 0 {
                            Text(plan.summary).font(.lbStrong)
                            ForEach(plan.zones.filter { z in l.zones.contains { $0.zone == z.zone } }) { z in
                                Text("\(zoneName(z.zone)): " + (z.seconds > 0 ? String(format: "%.2f in, %d min", z.need_in, (z.seconds + 59) / 60) : z.why))
                                    .font(.lbCaption).foregroundStyle(.secondary)
                            }
                            if let a = plan.ahead, !a.isEmpty {
                                Text("Then likely " + a.map { Date(timeIntervalSince1970: TimeInterval($0)).formatted(.dateTime.weekday(.abbreviated).day()) }.joined(separator: ", "))
                                    .font(.lbCaption).foregroundStyle(.secondary)
                            }
                        } else {
                            Text("Planned each evening.").foregroundStyle(.secondary)
                        }
                        LabeledContent("Program", value: p.title)
                    } else {
                        Text("No smart program waters it yet.").foregroundStyle(.secondary)
                        Text("Turn it on for a program in Programs.").font(.lbCaption).foregroundStyle(.secondary)
                    }
                } header: { Text("Next watering") }
                }
                GroupMowingSections(name: name, m: $mowing, asking: $askCut, howItWorks: $mowingHow)
                GroupFeedingSections(name: name, f: $feeding, sheet: $feedingSheet, error: feedingError)
                if !l.ready {
                    Section {
                        Button { settingUp = l } label: { Label("Set up smart watering", systemImage: "drop.degreesign") }
                    } header: { Text("Watering") } footer: {
                        FootText("Your programs water it as they do now.")
                    }
                }
                if !watered.isEmpty || l.zones.contains(where: { ($0.looks ?? 0) > 0 }) {
                Section {
                    if Set(l.zones.map(\.learnedText)).count > 1 {   // each zone learns its own
                        ForEach(l.zones) { z in
                            VStack(alignment: .leading, spacing: 4) {
                                Text(zoneName(z.zone))
                                Text(z.learnedText ?? "Nothing yet.").font(.lbCaption).foregroundStyle(.secondary)
                            }
                        }
                    } else {
                        Text(l.lead.learnedText ?? "Nothing yet. Tell it how it looks now and then.")
                    }
                    LabeledContent("Looks so far", value: "\(l.zones.compactMap(\.looks).max() ?? 0)")
                } header: { Text("What it's learned") }
                }
                Section {
                    LabeledContent("Plants", value: SmartState.plantName(l.lead.plant))
                    if l.ready { LabeledContent("Soil", value: ["sand": "Sandy", "loam": "Loam", "clay": "Clay"][l.lead.soil] ?? l.lead.soil) }
                    if l.lead.isNew, let until = l.lead.new_until {
                        LabeledContent("New lawn until", value: Date(timeIntervalSince1970: TimeInterval(until)).formatted(.dateTime.month().day()))
                    }
                } header: { Text("What's there") }
                Section {
                    ForEach(l.zones) { z in
                        VStack(alignment: .leading, spacing: 4) {
                            HStack(spacing: 8) {
                                Text(zoneName(z.zone))
                                if z.heads == "drip" {
                                    Text("Drip").font(.lbCaption).foregroundStyle(.secondary)
                                        .padding(.horizontal, 8).padding(.vertical, 2)
                                        .background(Capsule().fill(Color(.tertiarySystemFill)))
                                }
                            }
                            if l.ready {
                                Text(String(format: "%.2f in/hr · ", z.rate_in_hr) + WaterLeft.text(z))
                                    .font(.lbCaption).foregroundStyle(.secondary)
                                WaterLeft(zone: z)
                            }
                        }
                    }
                } header: { Text("Zones") }
                Section {
                    NavigationLink("Change its setup") { ZoneGroupSetup(controller: store, program: program?.program, id: l.id, state: $s) }
                }
            } else if let error {
                Section { Text(error).foregroundStyle(Theme.alert) }
            } else if s != nil {
                Section { Text("This group is gone.").foregroundStyle(.secondary) }
            } else {
                Section { HStack { ProgressView(); Text("Reading it…").foregroundStyle(.secondary) } }
            }
        }
        .navigationTitle(name)
        .sheet(item: $settingUp) { l in SmartZoneSetup(controller: store, free: [], taken: [], state: $s, finishing: l) }
        .sheet(isPresented: $lookGuide) { LookGuide() }
        .sheet(isPresented: $mowingHow) { MowingHowItWorks() }
        .confirmationDialog("How much came off?", isPresented: $askCut, titleVisibility: .visible) {
            Button("Just the tips") { mowed("tips") }
            Button("About a third") { mowed("third") }
            Button("More than that") { mowed("more") }
            Button("Not sure") { mowed(nil) }
        }
        .sheet(item: $feedingSheet) { k in
            switch k {
            case .setup(let g): FeedingSetup(group: g) { feeding = $0 }
            case .fed(let g): FedSheet(group: g) { feeding = $0 }
            case .howItWorks: FeedingHowItWorks()
            }
        }
        .navigationBarTitleDisplayMode(.inline)
        .contentMargins(.bottom, 24, for: .scrollContent)   // room above the tab bar, like the other screens
        .task {
            await load()
        }
        #if DEBUG
        .task {
            try? await Task.sleep(for: .seconds(3))
            if let l = lawn, store.id.hasPrefix("sim-") {   // -debugGroupOpen setup | water
                let d = UserDefaults.standard.string(forKey: "debugGroupOpen")
                if d == "water" { settingUp = l }
                if d == "setup" { debugSetup = true }
                if let d, d.hasPrefix("zone"), let n = Int(d.dropFirst(4)) { debugZone = n }   // zone3
            }
        }
        .navigationDestination(item: $debugZone) { SmartZoneView(controller: store, zone: $0, name: "Zone \($0)", lawn: name, state: $s) }
        .navigationDestination(isPresented: $debugSetup) { ZoneGroupSetup(controller: store, program: program?.program, id: name, state: $s) }
        #endif
        .refreshable { await load() }
    }

    private func mowed(_ cut: String?) {
        guard let api = store.api else { return }
        Task {
            do { mowing = try await api.mowed(group: name, cut: cut); error = nil } catch { self.error = error.localizedDescription }
        }
    }

    private func load() async {
        guard let api = store.api else { error = "Not connected"; return }
        do { s = try await api.smart(); error = nil } catch { self.error = error.localizedDescription }
        mowing = try? await api.mowing()
        do { try await GroupFeedingSections.load(api) { feeding = $0; feedingError = nil } } catch is CancellationError {} catch { feedingError = error.localizedDescription }
        if mowing?.group(name)?.ok == false { mowing = try? await api.mowing() }   // it needed the yard's year, now learned
    }
}
