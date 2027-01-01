import SwiftUI
import LawnbreakKit

struct TodayView: View {
    @Environment(ControllerStore.self) private var store
    @State private var runZone: ModuleStatus.Zone?
    @State private var renameZone: ModuleStatus.Zone?
    @State private var newName = ""
    @State private var kindZone: ModuleStatus.Zone?
    @State private var showHidden = false
    @State private var newKind = ""
    @State private var editingNames = false
    @State private var walkTest = false
    @State private var showHistory = UserDefaults.standard.bool(forKey: "debugHistory")   // -debugHistory YES (screenshots)
    @State private var noteZone: ModuleStatus.Zone?
    @State private var flagZone: ModuleStatus.Zone?
    @State private var flagNote = ""
    @State private var finishingSetup = UserDefaults.standard.bool(forKey: "debugFinishSetup")
    @State private var valves = false      // the module keeps valve boxes (firmware from 0.1.4 on), and there's something to see or add

    @State private var grouping = false
    @State private var debugGroup: String?
    @State private var grouped: SmartState?   // the module's answer to a new group; Today reads its groups from the status

    /// Making a group needs the firmware that has them (0.1.4, like valve boxes), and a free zone.
    private var canGroup: Bool { valves && store.may("manager") && !freeZones.isEmpty }
    private var freeZones: [Int] { (store.status?.zones ?? []).filter { !$0.isHidden && ($0.group ?? "").isEmpty }.map(\.zone) }
    private var groupNames: [String] { Array(Set((store.status?.zones ?? []).compactMap(\.group).filter { !$0.isEmpty })) }

    /// The zone cards: hidden (unused) zones only when asked for, or while one is watering anyway (from the dial).
    private func shownZones(_ s: ModuleStatus?) -> [ModuleStatus.Zone] {
        guard let s else { return ZoneCard.placeholders }
        return s.zones.filter { showHidden || !$0.isHidden || $0.active }
    }

    /// Zones in a lawn or bed you've made (a zone setting on the module), by its name, in zone order.
    private func groups(_ s: ModuleStatus?) -> [(name: String, zones: [ModuleStatus.Zone])] {
        guard let s else { return [] }
        var out: [(name: String, zones: [ModuleStatus.Zone])] = []
        for z in shownZones(s) {
            guard let a = z.group, !a.isEmpty else { continue }
            if let i = out.firstIndex(where: { $0.name == a }) { out[i].zones.append(z) } else { out.append((a, [z])) }
        }
        return out
    }
    private func ungrouped(_ s: ModuleStatus?) -> [ModuleStatus.Zone] { shownZones(s).filter { ($0.group ?? "").isEmpty } }

    private func editButton(_ waiting: Bool) -> some View {
        Button("Edit zones") { editingNames = true }.font(.lbStrong).opacity(waiting ? 0 : 1)
    }

    /// Two columns; an odd one out takes the full width instead of leaving a hole.
    private func zoneGrid(_ zones: [ModuleStatus.Zone], _ s: ModuleStatus?, _ waiting: Bool) -> some View {
        let paired = zones.count % 2 == 0 ? zones : Array(zones.dropLast())
        return VStack(spacing: 12) {
            LazyVGrid(columns: columns, spacing: 12) {
                ForEach(paired) { z in zoneCard(z, s, waiting) }
            }
            if zones.count % 2 == 1, let last = zones.last {
                zoneCard(last, s, waiting).frame(maxWidth: .infinity)
            }
        }
    }

    private func zoneCard(_ z: ModuleStatus.Zone, _ s: ModuleStatus?, _ waiting: Bool) -> some View {
        ZoneCard(zone: z, run: s?.current?.zone == z.zone ? s?.current : nil)
            .redacted(reason: waiting ? .placeholder : [])
            .allowsHitTesting(!waiting)
            .onTapGesture { if store.canAsk { runZone = z } }
            .contextMenu {
                Button("Water…", systemImage: "play.fill") { runZone = z }
                Button("Rename…", systemImage: "pencil") { newName = z.name; renameZone = z }
                Button(z.isHidden ? "Show this zone" : "Hide (not in use)", systemImage: z.isHidden ? "eye" : "eye.slash") {
                    Task { if let e = await store.setHidden([z.zone: !z.isHidden]) { store.errorMessage = e } }
                }
                Menu {
                    ZoneKindChoices(zones: s?.zones ?? [], selection: Binding(get: { z.kind ?? "" }, set: { k in
                        Task { if let e = await store.setKinds([z.zone: k]) { store.errorMessage = e } }
                    }), newKind: { newKind = ""; kindZone = z })
                } label: {
                    Label("Waters: \(z.kind.map(ZoneKind.title) ?? "not set")", systemImage: "leaf")
                }
                if z.note != nil {
                    Button("See the problem", systemImage: "exclamationmark.triangle") { noteZone = z }
                } else {
                    Button("Flag a problem…", systemImage: "exclamationmark.triangle") { flagNote = ""; flagZone = z }
                }
            }
    }

    private var isStale: Bool {
        switch store.link { case .offline, .searching: return true; default: return false }
    }

    // two across on a phone, more on an iPad or a Mac window
    private let columns = [GridItem(.adaptive(minimum: 160), spacing: 12)]

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 14) {
                    LinkStrip()   // always there, fixed height: only its words change, nothing moves
                    if store.status == nil, case .offline = store.link {
                        ConnectionBanner()   // can't connect and nothing to show: say why, big
                    }
                    if !(store.status == nil && store.noAccess) {   // not added: nothing to wait for
                    if store.needsSetup { FinishSetupCard(open: $finishingSetup) }
                    HeroCard()
                    // Before the first status: the same cards, greyed out (not stand-ins swapped for the real ones,
                    // which briefly showed both and slid). Only their contents change when it arrives.
                    let s = store.status
                    let waiting = s == nil
                    Group {
                        RainDelayCard(days: s?.rain_delay_days ?? 0)
                        if store.may("manager") || s?.dry != nil { KeepDryCard() }
                    }
                    .redacted(reason: waiting ? .placeholder : [])
                    .allowsHitTesting(!waiting)
                    // each lawn or bed you've made gets its own section; its name opens what the model knows about it
                    ForEach(groups(s), id: \.name) { g in
                        HStack {
                            NavigationLink { ZoneGroupView(name: g.name) } label: {
                                HStack(spacing: 6) {
                                    Text(g.name).font(Theme.display(23, relativeTo: .title2)).foregroundStyle(.primary)
                                    Image(systemName: "chevron.right").font(.footnote.weight(.semibold)).foregroundStyle(.tertiary)
                                }
                            }
                            .buttonStyle(.plain)
                            Spacer()
                        }
                        .padding(.horizontal, 4)
                        .padding(.top, 8)
                        zoneGrid(g.zones, s, waiting)
                    }
                    if groups(s).isEmpty || !ungrouped(s).isEmpty {
                        SectionTitle(text: groups(s).isEmpty ? "Zones" : "Other zones", trailing: AnyView(editButton(waiting)))
                            .redacted(reason: waiting ? .placeholder : [])
                        zoneGrid(ungrouped(s), s, waiting)
                        if canGroup {
                            if groups(s).isEmpty {
                                Button { grouping = true } label: {
                                    Card(padding: 14) {
                                        HStack(spacing: 12) {
                                            Image(systemName: "square.on.square.dashed").font(.title2).foregroundStyle(Theme.sproutText).frame(width: 34)
                                            VStack(alignment: .leading, spacing: 2) {
                                                Text("Group your zones").font(.lbCardTitle)
                                                Text("See mowing and feeding for a lawn.").font(.lbCaption).foregroundStyle(.secondary)
                                            }
                                            Spacer(minLength: 0)
                                            Image(systemName: "chevron.right").font(.footnote.weight(.semibold)).foregroundStyle(.tertiary)
                                        }
                                    }
                                }
                                .buttonStyle(.plain)
                            } else {
                                Button { grouping = true } label: { Label("New group", systemImage: "plus") }
                                    .font(.lbStrong).frame(maxWidth: .infinity)
                            }
                        }
                    } else {
                        editButton(waiting).frame(maxWidth: .infinity)   // every zone is in a group
                    }
                    if let n = s?.zones.filter(\.isHidden).count, n > 0 {
                        Button(showHidden ? "Hide the \(n) unused zone\(n == 1 ? "" : "s")" : "\(n) hidden zone\(n == 1 ? "" : "s") not in use · Show",
                               action: { withAnimation { showHidden.toggle() } })
                            .font(.lbCaption).foregroundStyle(.secondary).frame(maxWidth: .infinity)
                    }
                    if !waiting {
                        NavigationLink { HistoryView() } label: { HistoryCard() }
                            .buttonStyle(.plain)
                        Button { walkTest = true } label: {
                            Card(padding: 14) {
                                HStack(spacing: 12) {
                                    Image(systemName: "figure.walk").font(.title2).foregroundStyle(Theme.sproutText).frame(width: 34)
                                    VStack(alignment: .leading, spacing: 2) {
                                        Text("Walk test").font(.lbCardTitle)
                                        Text("Run each zone briefly and check it works.").font(.lbCaption).foregroundStyle(.secondary)
                                    }
                                    Spacer(minLength: 0)
                                    Image(systemName: "chevron.right").font(.footnote.weight(.semibold)).foregroundStyle(.tertiary)
                                }
                            }
                        }
                        .buttonStyle(.plain)
                        .disabled(!store.canCommand)
                        if valves {
                            NavigationLink { PropertyMapView() } label: {
                                Card(padding: 14) {
                                    HStack(spacing: 12) {
                                        Image(systemName: "mappin.and.ellipse").font(.title2).foregroundStyle(Theme.sproutText).frame(width: 34)
                                        VStack(alignment: .leading, spacing: 2) {
                                            Text("Map").font(.lbCardTitle)
                                            Text("The controller and valve boxes.").font(.lbCaption).foregroundStyle(.secondary)
                                        }
                                        Spacer(minLength: 0)
                                        Image(systemName: "chevron.right").font(.footnote.weight(.semibold)).foregroundStyle(.tertiary)
                                    }
                                }
                            }
                            .buttonStyle(.plain)
                        }
                    }
                    }
                }
                .sheet(isPresented: $finishingSetup) { NavigationStack { ModuleSetupView(finishing: store) } }
                .padding(.horizontal)
                .padding(.bottom, 24)
                .frame(maxWidth: 1000)                // fills an iPad held upright; a column on a wide Mac window
                .frame(maxWidth: .infinity, alignment: .leading)   // under the title, which sits at the left
                // last known state: shown, but visibly not live. Only the dimming animates, never the layout.
                .animation(.easeInOut(duration: 0.3)) { $0.opacity(store.status != nil && isStale ? 0.55 : 1) }
            }
            .background(Color(.systemGroupedBackground))
            .navigationTitle(store.name)
            .toolbar { ControllerSwitcher() }
            .task(id: "\(store.id) \(store.link == .live) \(store.may("manager"))") {
                guard store.link == .live, let all = try? await store.routedAPI()?.places() else { return }
                valves = !all.valves.isEmpty || all.controller != nil || store.may("manager")
            }
            #if DEBUG
            .navigationDestination(isPresented: .constant(UserDefaults.standard.bool(forKey: "debugValveMap") && valves)) { PropertyMapView() }
            #endif
            .refreshable { store.activate(); await store.refreshPrograms() }
            .sheet(item: $runZone) { z in RunSheet(zone: z).presentationDetents([.height(420)]) }
            .navigationDestination(item: $debugGroup) { ZoneGroupView(name: $0) }
            .sheet(isPresented: $grouping) {
                SmartZoneSetup(controller: store, free: freeZones, taken: groupNames, state: $grouped, watering: false)
            }
            .sheet(isPresented: $editingNames) { ZoneNamesSheet() }
            .fullScreenCover(isPresented: $walkTest) { WalkTestView().environment(store) }
            .navigationDestination(isPresented: $showHistory) { HistoryView() }
            #if DEBUG
            .task {
                if UserDefaults.standard.bool(forKey: "debugWalk"), store.id.hasPrefix("sim-") {
                    try? await Task.sleep(for: .seconds(3))
                    walkTest = true
                }
                let g = UserDefaults.standard.string(forKey: "debugGroup") ?? ""   // -debugGroup new, or a group's name: its page
                if !g.isEmpty, store.id.hasPrefix("sim-") || Demo.contains(store.id) {
                    try? await Task.sleep(for: .seconds(3))
                    if g == "new" { grouping = true } else { debugGroup = g }
                }
                if UserDefaults.standard.integer(forKey: "debugValve") > 0, store.id.hasPrefix("sim-") {   // -debugValve 4: zone 4's box
                    try? await Task.sleep(for: .seconds(3))
                    runZone = store.status?.zones.first { $0.zone == UserDefaults.standard.integer(forKey: "debugValve") }
                }
            }
            #endif
            .sheet(item: $noteZone) { z in ZoneNoteSheet(zone: z).environment(store) }
            .sheet(item: $flagZone) { z in
                ProblemSheet(controllerID: store.id, zone: z, note: $flagNote) { text in
                    flagZone = nil
                    Task { if let e = await store.flag(zone: z.zone, text) { store.errorMessage = e } }
                }
            }
            .alert("New kind", isPresented: Binding(get: { kindZone != nil }, set: { if !$0 { kindZone = nil } })) {
                TextField("e.g. Veggie patch", text: $newKind)
                Button("Save") {
                    let k = String(newKind.trimmingCharacters(in: .whitespaces).prefix(24))
                    if let z = kindZone, !k.isEmpty { Task { if let e = await store.setKinds([z.zone: k]) { store.errorMessage = e } } }
                    kindZone = nil
                }
                Button("Cancel", role: .cancel) { kindZone = nil }
            } message: {
                if let z = kindZone { Text("What \(z.name) waters. Keep dry can then keep just these zones dry.") }
            }
            .alert("Rename zone", isPresented: Binding(get: { renameZone != nil }, set: { if !$0 { renameZone = nil } })) {
                TextField("Name", text: $newName)
                Button("Save") {
                    if let z = renameZone { store.rename(zone: z.zone, to: newName.trimmingCharacters(in: .whitespaces)) }
                    renameZone = nil
                }
                Button("Cancel", role: .cancel) { renameZone = nil }
            } message: {
                if let z = renameZone { Text("Zone \(z.zone). Leave it empty for the default name.") }
            }
            .alert("Couldn't do that",
                   isPresented: Binding(get: { store.errorMessage != nil }, set: { if !$0 { store.errorMessage = nil } })) {
                Button("OK", role: .cancel) {}
            } message: { Text(store.errorMessage ?? "") }
        }
    }
}
