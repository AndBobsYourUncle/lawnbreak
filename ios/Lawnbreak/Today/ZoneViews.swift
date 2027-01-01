import SwiftUI
import LawnbreakKit

struct ZoneCard: View {
    let zone: ModuleStatus.Zone
    let running: Bool

    /// Grey stand-ins while the first status is on its way.
    static let placeholders: [ModuleStatus.Zone] = (1...6).compactMap { n in
        try? JSONDecoder().decode(ModuleStatus.Zone.self, from: Data("{\"zone\":\(n),\"name\":\"Zone \(n)\",\"active\":false}".utf8))
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Image(systemName: zone.active ? "drop.fill" : "drop")
                    .font(.lbCardTitle)
                    .foregroundStyle(zone.active ? .white : Theme.water)
                    .frame(width: 34, height: 34)
                    .background(zone.active ? AnyShapeStyle(.white.opacity(0.22)) : AnyShapeStyle(Theme.water.opacity(0.12)), in: Circle())
                Spacer()
                if zone.note != nil && !running {
                    Image(systemName: "exclamationmark.triangle.fill").foregroundStyle(zone.active ? .white : Theme.sun)
                        .accessibilityLabel("Problem flagged")
                }
                if running { ZoneCountdown(zone: zone.zone) }
            }
            VStack(alignment: .leading, spacing: 2) {
                Text(zone.name)
                    .font(.lbCardTitle)
                    .lineLimit(1)
                    .foregroundStyle(zone.active ? .white : .primary)
                Text(zone.note.map { _ in zone.active ? "Watering" : "Problem flagged" }
                     ?? (zone.name == "Zone \(zone.zone)" ? (zone.active ? "Watering" : "Tap to water") : "Zone \(zone.zone)"))
                    .font(.lbSmall)
                    .foregroundStyle(zone.active ? AnyShapeStyle(.white.opacity(0.8)) : AnyShapeStyle(.secondary))
            }
        }
        .padding(14)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(zone.active ? AnyShapeStyle(LinearGradient(colors: [Theme.waterFill, Theme.waterDeep], startPoint: .topLeading, endPoint: .bottomTrailing))
                                : AnyShapeStyle(Color(.secondarySystemGroupedBackground)),
                    in: RoundedRectangle(cornerRadius: 18, style: .continuous))
        .contentShape(RoundedRectangle(cornerRadius: 18, style: .continuous))
    }
}

/// The time left, on its own so that the card (and its menu, if open) doesn't redraw every second.
private struct ZoneCountdown: View {
    @Environment(ControllerStore.self) private var store
    let zone: Int
    var body: some View {
        if let run = store.status?.current, run.zone == zone {
            Text(run.remaining_s.minutesSeconds).font(.lbData).foregroundStyle(.white)
        }
    }
}

/// A zone's card with its menu. Redrawn only when this zone or the list of zones changes: every redraw of the card
/// rebuilds an open menu, and its words flicker.
struct ZoneCell<Choices: View>: View, Equatable {
    let zone: ModuleStatus.Zone
    let all: [ModuleStatus.Zone]
    let running: Bool
    let waiting: Bool
    let tap: () -> Void
    @ViewBuilder let choices: () -> Choices

    nonisolated static func == (a: Self, b: Self) -> Bool {
        a.zone == b.zone && a.all == b.all && a.running == b.running && a.waiting == b.waiting
    }
    var body: some View {
        ZoneCard(zone: zone, running: running)
            .redacted(reason: waiting ? .placeholder : [])
            .allowsHitTesting(!waiting)
            .onTapGesture(perform: tap)
            .contextMenu { choices() }
    }
}

struct RunSheet: View {
    @Environment(ControllerStore.self) private var store
    @Environment(\.dismiss) private var dismiss
    let zone: ModuleStatus.Zone
    @AppStorage("lastMinutes") private var minutes = 10
    @State private var boxes: [ValveBox]?   // nil: not read yet, or the firmware doesn't have them
    @State private var showBox = false
    private let choices = [1, 2, 3, 5, 10, 15, 20, 30, 45, 60]

    var body: some View {
        VStack(spacing: 18) {
            VStack(spacing: 4) {
                Image(systemName: "drop.fill").font(.largeTitle).foregroundStyle(Theme.water)
                Text(zone.name).font(Theme.display(26))
                Text("Zone \(zone.zone)").foregroundStyle(.secondary)
            }
            .padding(.top, 24)
            .frame(maxWidth: .infinity)
            .overlay(alignment: .topTrailing) { valveButton.padding(16) }
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 8), count: 5), spacing: 8) {
                ForEach(choices, id: \.self) { m in
                    Button { minutes = m } label: {
                        Text("\(m)")
                            .font(.lbCardTitle)
                            .frame(maxWidth: .infinity, minHeight: 44)
                            .foregroundStyle(minutes == m ? .white : .primary)
                            .background(minutes == m ? AnyShapeStyle(Theme.waterFill) : AnyShapeStyle(Color(.tertiarySystemFill)),
                                        in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                    }
                    .buttonStyle(.plain)
                }
            }
            .padding(.horizontal)
            Text("minutes").font(.lbCaption).foregroundStyle(.secondary)
            Button {
                store.run(zone: zone.zone, minutes: minutes)
                dismiss()
            } label: {
                Label("Water for \(minutes) min", systemImage: "play.fill")
                    .font(.lbCardTitle).frame(maxWidth: .infinity, minHeight: 50)
            }
            .buttonStyle(.borderedProminent)
            .tint(Theme.water)
            .clipShape(Capsule())
            .disabled(!store.canAsk)
            .padding(.horizontal)
            if !store.canCommand && store.canAsk {
                Text("Connecting… it goes as soon as \(store.name) answers.").font(.lbCaption).foregroundStyle(.secondary)
            }
            if store.status?.running == true {
                Text("Something is already watering: this zone will go after it.")
                    .font(.lbCaption).foregroundStyle(.secondary)
            }
            Spacer(minLength: 0)
        }
        .task {
            boxes = try? await store.routedAPI()?.valves()
            #if DEBUG
            if UserDefaults.standard.bool(forKey: "debugValveOpen"), store.id.hasPrefix("sim-") { showBox = boxes != nil }
            #endif
        }
        .sheet(isPresented: $showBox) {
            ValveBoxSheet(pick: .zone(zone.zone), boxes: Binding(get: { boxes ?? [] }, set: { boxes = $0 })).environment(store)
        }
    }

    /// Where its valve is buried: to look at when it's marked, or to mark it if you may.
    @ViewBuilder private var valveButton: some View {
        if let boxes {
            let marked = boxes.contains { $0.zones.contains(zone.zone) }
            if marked || store.may("manager") {
                Button { showBox = true } label: {
                    Label("Valve box", systemImage: marked ? "mappin.and.ellipse" : "mappin.slash").font(.lbCaption.weight(.semibold))
                }
                .buttonStyle(.bordered).buttonBorderShape(.capsule).controlSize(.small)
                .accessibilityHint(marked ? "Shows where it is" : "Marks where it is")
            }
        }
    }
}

/// Edit every zone's name, and what it waters, in one list.
struct ZoneNamesSheet: View {
    @Environment(ControllerStore.self) private var store
    @Environment(\.dismiss) private var dismiss
    @State private var names: [Int: String] = [:]
    @State private var kinds: [Int: String] = [:]
    @State private var hidden: Set<Int> = []
    @State private var kindZone: Int?
    @State private var newKind = ""
    @State private var saving = false
    @State private var error: String?
    @FocusState private var focused: Int?

    private var zones: [ModuleStatus.Zone] { store.status?.zones ?? [] }

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    ForEach(zones) { z in
                        HStack(spacing: 12) {
                            Text("\(z.zone)")
                                .font(.lbStrong).monospacedDigit()
                                .foregroundStyle(Theme.water)
                                .frame(width: 28, height: 28)
                                .background(Theme.water.opacity(0.12), in: Circle())
                            TextField("Zone \(z.zone)", text: Binding(
                                get: { names[z.zone] ?? "" },
                                set: { names[z.zone] = String($0.prefix(40)) }))
                                .textInputAutocapitalization(.words)
                                .focused($focused, equals: z.zone)
                                .submitLabel(z.zone == zones.last?.zone ? .done : .next)
                                .onSubmit {
                                    if let i = zones.firstIndex(where: { $0.zone == z.zone }), i + 1 < zones.count { focused = zones[i + 1].zone }
                                    else if !changed && !saving { save() }
                                }
                            kindMenu(z.zone)
                            Button {
                                if hidden.contains(z.zone) { hidden.remove(z.zone) } else { hidden.insert(z.zone) }
                            } label: {
                                Image(systemName: hidden.contains(z.zone) ? "eye.slash" : "eye")
                                    .foregroundStyle(hidden.contains(z.zone) ? AnyShapeStyle(.tertiary) : AnyShapeStyle(Theme.sproutText))
                                    .frame(width: 28)
                            }
                            .buttonStyle(.borderless)
                            .accessibilityLabel(hidden.contains(z.zone) ? "Show zone \(z.zone)" : "Hide zone \(z.zone)")
                        }
                        .opacity(hidden.contains(z.zone) ? 0.55 : 1)
                    }
                } footer: {
                    Text("Names are stored on the module, so every phone and the web page see them. Leave one empty to use \"Zone 3\". Mark what each zone waters, so Keep dry can keep just the lawn dry. Tap the eye to hide a zone you don't use.")
                }
            }
            .navigationTitle("Zones")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button("Cancel") { dismiss() } }
                ToolbarItem(placement: .confirmationAction) {
                    if saving { ProgressView() } else {
                        Button("Save") { save() }.fontWeight(.semibold).disabled(!changed)
                    }
                }
            }
            .onAppear {
                for z in zones where z.name != "Zone \(z.zone)" { names[z.zone] = z.name }
                for z in zones { kinds[z.zone] = z.kind ?? "" }
                hidden = Set(zones.filter(\.isHidden).map(\.zone))
            }
            .alert("New kind", isPresented: Binding(get: { kindZone != nil }, set: { if !$0 { kindZone = nil } })) {
                TextField("e.g. Veggie patch", text: $newKind)
                Button("OK") {
                    let k = String(newKind.trimmingCharacters(in: .whitespaces).prefix(24))
                    if let z = kindZone, !k.isEmpty { kinds[z] = k }
                    kindZone = nil
                }
                Button("Cancel", role: .cancel) { kindZone = nil }
            }
            .alert("Couldn't save", isPresented: Binding(get: { error != nil }, set: { if !$0 { error = nil } })) {
                Button("OK", role: .cancel) {}
            } message: { Text(error ?? "") }
        }
    }

    private var changed: Bool { !changes.isEmpty || !kindChanges.isEmpty || !hiddenChanges.isEmpty }

    private var hiddenChanges: [Int: Bool] {
        var out: [Int: Bool] = [:]
        for z in zones where hidden.contains(z.zone) != z.isHidden { out[z.zone] = hidden.contains(z.zone) }
        return out
    }

    private var kindChanges: [Int: String] {
        var out: [Int: String] = [:]
        for z in zones where (kinds[z.zone] ?? "") != (z.kind ?? "") { out[z.zone] = kinds[z.zone] ?? "" }
        return out
    }

    /// Lawn, Beds, …: a small menu at the end of the row.
    private func kindMenu(_ zone: Int) -> some View {
        let k = kinds[zone] ?? ""
        return Menu {
            ZoneKindChoices(zones: zones, selection: Binding(get: { kinds[zone] ?? "" }, set: { kinds[zone] = $0 }),
                            newKind: { newKind = ""; kindZone = zone })
        } label: {
            Text(k.isEmpty ? "Kind" : ZoneKind.title(k))
                .font(.lbCaption.weight(.semibold)).lineLimit(1)
                .foregroundStyle(k.isEmpty ? AnyShapeStyle(.tertiary) : AnyShapeStyle(Theme.sproutText))
                .padding(.horizontal, 10).padding(.vertical, 5)
                .background(Capsule().fill(k.isEmpty ? Color.secondary.opacity(0.1) : Theme.sproutText.opacity(0.12)))
        }
        .fixedSize()
    }

    /// Only the names that differ from what the module has.
    private var changes: [Int: String] {
        var out: [Int: String] = [:]
        for z in zones {
            let current = z.name == "Zone \(z.zone)" ? "" : z.name
            let new = (names[z.zone] ?? "").trimmingCharacters(in: .whitespaces)
            if new != current { out[z.zone] = new }
        }
        return out
    }

    private func save() {
        focused = nil
        saving = true
        Task {
            if let e = await store.rename(changes) { error = e }
            else if let e = await store.setKinds(kindChanges) { error = e }
            else if let e = await store.setHidden(hiddenChanges) { error = e }
            else { dismiss() }
            saving = false
        }
    }
}

/// The kinds to pick from in a menu: the ready-made ones, the owner's own in use, "Not set", and "New kind…".
struct ZoneKindChoices: View {
    let zones: [ModuleStatus.Zone]
    @Binding var selection: String
    let newKind: () -> Void

    var body: some View {
        let options = ZoneKind.choices(zones) + (selection.isEmpty || ZoneKind.choices(zones).contains(selection) ? [] : [selection])
        Picker("Waters", selection: $selection) {
            ForEach(options, id: \.self) { Label(ZoneKind.title($0), systemImage: ZoneKind.symbol($0)).tag($0) }
            Text("Not set").tag("")
        }
        Button("New kind…", systemImage: "plus", action: newKind)
    }
}
