import SwiftUI
import LawnbreakKit

/// A lawn or bed: the zones in one group (a zone setting on the module). Its zones share grass and soil and
/// water together; sprinklers, sun and what's learned are each zone's. A smart program waters some lawns.
struct ZoneGroup: Identifiable, Equatable {
    let name: String
    let zones: [SmartState.Zone]
    var id: String { name }
    var group: String { name }
    var lead: SmartState.Zone { zones[0] }
    /// Smart watering knows its sprinklers. A group made on Today doesn't until it's set up for that.
    var ready: Bool { zones.contains(where: \.on) || zones.allSatisfy { $0.rate_in_hr > 0 } }

    static func all(_ s: SmartState?) -> [ZoneGroup] {
        guard let s else { return [] }
        var out: [ZoneGroup] = []
        var seen: Set<String> = []
        for z in s.zones {
            let a = z.group ?? ""
            if !a.isEmpty, seen.insert(a).inserted { out.append(ZoneGroup(name: a, zones: s.zones.filter { $0.group == a })) }
        }
        return out
    }
}

/// A smart program's sections in its editor (Programs → a program): its lawns, the next watering, when it may
/// start, and the extras every smart program shares. The module plans each evening and writes the program
/// (firmware core/api_smart.cpp); the controller runs it by itself.
struct SmartProgramSections: View {
    @Environment(ControllerStore.self) private var store
    let letter: String
    @Binding var s: SmartState?
    @State private var working = false
    @State private var error: String?
    @State private var previewPlan: SmartState.Plan?
    @State private var previewError: String?
    @State private var thanks: String?
    @State private var adding = false
    @State private var finishing: ZoneGroup?   // one of your groups, on its way in: its sprinklers first

    private var smart: Program.Smart? { store.programs.first { $0.program == letter }?.smart }
    private func zoneName(_ z: Int) -> String { store.status?.zones.first { $0.zone == z }?.name ?? "Zone \(z)" }
    private var allLawns: [ZoneGroup] { ZoneGroup.all(s) }
    private var lawns: [ZoneGroup] { allLawns.filter { smart?.groups.contains($0.name) == true } }
    private var others: [ZoneGroup] { allLawns.filter { smart?.groups.contains($0.name) != true } }
    private var mine: Set<Int> { Set(lawns.flatMap { $0.zones.map(\.zone) }) }
    /// Zones in no lawn or bed: the ones a new one can take.
    private var free: [Int] {
        let used = Set(allLawns.flatMap { $0.zones.map(\.zone) })
        return (store.status?.zones ?? []).filter { !$0.isHidden && !used.contains($0.zone) }.map(\.zone)
    }
    /// The other smart program a lawn is in, if any.
    private func owner(_ l: ZoneGroup) -> Program? {
        store.programs.first { $0.program != letter && $0.isSmart && ($0.smart?.groups.contains(l.name) ?? false) }
    }

    var body: some View {
        if let s, let smart {
            if let ask = s.ask, mine.contains(ask.zone) {
                Section {
                    VStack(alignment: .leading, spacing: 10) {
                        Text("How's the \(lawns.first { $0.zones.contains { $0.zone == ask.zone } }?.name ?? zoneName(ask.zone)) looking?").font(.lbStrong)
                        Text(ask.reason == "due" ? "It's nearly due for water. Your answer tunes it."
                                                 : "It was watered lately. Your answer tunes it.")
                            .font(.lbCaption).foregroundStyle(.secondary)
                        LookButtons { report(ask.zone, $0) }
                    }
                    .padding(.vertical, 4)
                }
            }
            ForEach((s.also_in ?? []).filter { mine.contains($0.zone) }, id: \.self) { a in
                Section {
                    VStack(alignment: .leading, spacing: 8) {
                        Label("\(zoneName(a.zone)) would get watered twice", systemImage: "exclamationmark.triangle.fill")
                            .font(.lbStrong).foregroundStyle(Theme.sun)
                        Text("It's also in program \(a.program) (\((a.seconds + 59) / 60) min). Take it out of \(a.program) and smart watering plans it from the weather.")
                            .font(.lbCaption).foregroundStyle(.secondary)
                        Button("Take it out of program \(a.program)") { removeDouble(a) }.buttonStyle(.bordered).disabled(working)
                    }
                    .padding(.vertical, 4)
                }
            }
            if let thanks {
                Section { Label(thanks, systemImage: "leaf.fill").foregroundStyle(Theme.water) }
            }
            Section {
                ForEach(lawns) { l in
                    NavigationLink {
                        ZoneGroupSetup(controller: store, program: letter, id: l.id, state: $s)
                    } label: { lawnRow(l) }
                }
                if !free.isEmpty {
                    Button { adding = true } label: { Label("Add a lawn or bed", systemImage: "plus") }
                }
                if !others.isEmpty {
                    Menu {
                        ForEach(others) { l in
                            Button(owner(l).map { "\(l.name), from \($0.title)" } ?? l.name) {
                                if l.ready { setGroups(smart.groups + [l.name]) } else { finishing = l }
                            }
                        }
                    } label: { Label("Add one of your groups", systemImage: "leaf") }
                }
            } header: { Text("Lawns and beds") } footer: {
                if !free.isEmpty, !lawns.isEmpty {
                    FootText("In no lawn or bed: " + ListFormatter.localizedString(byJoining: free.map(zoneName)) + ".")
                }
            }
            .sheet(isPresented: $adding) {
                SmartZoneSetup(controller: store, free: free, taken: allLawns.map(\.name), state: $s) { name in
                    setGroups(smart.groups + [name])
                }
            }
            .sheet(item: $finishing) { l in
                SmartZoneSetup(controller: store, free: [], taken: [], state: $s, finishing: l) { name in setGroups(smart.groups + [name]) }
            }
            planSection(s)
            Section {
                DatePicker("Start no earlier than", selection: timeBinding(smart.win_from, "win_from"), displayedComponents: .hourAndMinute)
                DatePicker("Start no later than", selection: timeBinding(smart.win_to, "win_to"), displayedComponents: .hourAndMinute)
            } header: { Text("When") } footer: {
                VStack(alignment: .leading, spacing: 6) {
                    if smart.win_to >= 15 * 60 {
                        Label("Watering at night invites fungus.", systemImage: "exclamationmark.triangle.fill")
                            .font(.lbCaption).foregroundStyle(Theme.sun)
                    }
                    FootText("It starts at the calmest, coolest time in this window.")
                }
            }
            Section {
                Toggle("Cool hot afternoons", isOn: Binding(get: { s.cool ?? false }, set: { save(["cool": $0]) }))
            } footer: {
                FootText("A short spray on 100 °F afternoons.")
            }
            Section {
                Toggle("Ask how they look", isOn: Binding(get: { s.check_ins ?? true }, set: { save(["check_ins": $0]) }))
            } footer: {
                FootText("Now and then it asks how a lawn looks.")
            }
            if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
        } else if let error {
            Section { Text(error).foregroundStyle(Theme.alert) }
        } else {
            Section { HStack { ProgressView(); Text("Reading the lawns…").foregroundStyle(.secondary) } }
        }
    }

    private func lawnRow(_ l: ZoneGroup) -> some View {
        let kind = store.status?.zones.first { $0.zone == l.lead.zone }?.kind ?? ""
        let left = l.zones.map { $0.bucket_in > 0 ? max(0, 1 - $0.deficit_in / $0.bucket_in) : 1 }.min() ?? 1
        return HStack(spacing: 12) {
            Image(systemName: kind.isEmpty ? "leaf" : ZoneKind.symbol(kind)).foregroundStyle(Theme.water).frame(width: 24)
            VStack(alignment: .leading, spacing: 2) {
                Text(l.name)
                Text(SmartState.plantName(l.lead.plant) + " · " + ListFormatter.localizedString(byJoining: l.zones.map { zoneName($0.zone) })
                     + String(format: " · %.0f%% left", left * 100))
                    .font(.lbCaption).foregroundStyle(.secondary)
            }
        }
    }

    @ViewBuilder private func planSection(_ s: SmartState) -> some View {
        Section {
            if let p = previewPlan {
                planView(p, "Checked just now")   // the same plan, worked out again now
            } else if let p = s.plan(letter), p.at > 0 {
                planView(p, "Planned " + Date(timeIntervalSince1970: TimeInterval(p.at)).formatted(.relative(presentation: .named)))
            }
            if let e = previewError ?? (s.error.isEmpty ? nil : s.error) {
                Label(e, systemImage: "exclamationmark.triangle.fill").foregroundStyle(Theme.sun)
            }
            Button { preview() } label: {
                if working { ProgressView() } else { Label(previewPlan != nil || (s.plan(letter)?.at ?? 0) > 0 ? "Check again" : "Check now", systemImage: "arrow.clockwise") }
            }
            .disabled(working || lawns.isEmpty)
        } header: { Text("Next watering") } footer: {
            FootText(checkWrites ? "Checking updates the program too." : "A check changes nothing. It plans each evening.")
        }
    }

    private func planView(_ p: SmartState.Plan, _ caption: String) -> some View {
        Label {
            VStack(alignment: .leading, spacing: 4) {
                Text(p.summary).font(.lbStrong)
                ForEach(p.zones.filter { $0.seconds > 0 || $0.need_in > 0 }) { z in
                    Text("\(zoneName(z.zone)): " + (z.seconds > 0
                         ? String(format: "%.2f in, %d min", z.need_in, (z.seconds + 59) / 60) + (z.wind_mph > 0 ? String(format: " (wind %.0f mph)", z.wind_mph) : "")
                         : z.why))
                        .font(.lbCaption).foregroundStyle(.secondary)
                }
                if let a = p.ahead, !a.isEmpty {
                    Text("Then likely " + a.map { Date(timeIntervalSince1970: TimeInterval($0)).formatted(.dateTime.weekday(.abbreviated).day()) }.joined(separator: ", "))
                        .font(.lbCaption).foregroundStyle(.secondary)
                }
                Text(caption).font(.lbCaption).foregroundStyle(.tertiary)
            }
        } icon: {
            Image(systemName: p.water ? "drop.fill" : p.deferred ? "wind" : "checkmark.circle")
                .foregroundStyle(p.water ? Theme.water : Theme.sun)
        }
    }

    private func timeBinding(_ minutes: Int, _ key: String) -> Binding<Date> {
        Binding(get: {
            Calendar.current.date(bySettingHour: minutes / 60, minute: minutes % 60, second: 0, of: .now) ?? .now
        }, set: { d in
            let c = Calendar.current.dateComponents([.hour, .minute], from: d)
            setProgram([key: (c.hour ?? 0) * 60 + (c.minute ?? 0)])
        })
    }

    private func setGroups(_ groups: [String]) { setProgram(["groups": groups]) }

    /// This program's own smart settings, then the lawns again (which zones it waters changed).
    private func setProgram(_ fields: [String: Any]) {
        working = true
        Task {
            if let e = await store.setSmart(program: letter, fields) { error = e } else {
                error = nil
                if let api = store.api, let n = try? await api.smart() { s = n }
            }
            working = false
        }
    }

    private func save(_ fields: [String: Any]) {
        guard let api = store.api else { return }
        working = true
        Task {
            do { s = try await api.setSmart(fields); error = nil } catch { self.error = error.localizedDescription }
            working = false
        }
    }

    private func removeDouble(_ a: SmartState.AlsoIn) {
        guard let api = store.api else { return }
        working = true
        Task {
            do {
                try await api.removeZone(a.zone, fromProgram: a.program)
                s = try await api.smart()
                thanks = "\(zoneName(a.zone)) is out of program \(a.program)."
                error = nil
            } catch { self.error = error.localizedDescription }
            working = false
        }
    }

    private func report(_ zone: Int, _ looks: String) {
        guard let api = store.api else { return }
        working = true
        Task {
            do {
                let r = try await api.reportSmart(zone: zone, looks: looks)
                s = r.smart
                thanks = r.learned
                error = nil
            } catch { self.error = error.localizedDescription }
            working = false
        }
    }

    /// Plan again for real, so the program follows what you just changed; while it's running (rewriting it mid-run
    /// would cut it short), only see what it would do.
    private var checkWrites: Bool { store.status?.current?.program != letter }

    private func preview() {
        guard let api = store.api else { previewError = "Not connected"; return }
        working = true
        Task {
            if checkWrites {
                do {
                    s = try await api.runSmart()
                    previewPlan = nil
                    previewError = nil
                } catch { previewError = error.localizedDescription }
                working = false
                return
            }
            do {
                let r = try await api.previewSmart()
                if let p = r.plan(letter) { previewPlan = p; previewError = nil } else { previewError = r.error.isEmpty ? "No plan came back" : r.error }
            } catch { previewError = error.localizedDescription }
            working = false
        }
    }
}

/// One lawn or bed: how it looks, what's there (shared by its zones), and its zones.
struct ZoneGroupSetup: View {
    let controller: ControllerStore
    let program: String?    // the smart program that waters it, if one does
    let id: String
    @Binding var state: SmartState?
    @Environment(\.dismiss) private var dismiss
    @State private var error: String?
    @State private var name = ""
    @State private var adding: Int?
    @State private var confirmRemove = false
    @State private var confirmDelete = false
    @FocusState private var nameFocused: Bool

    private func zoneName(_ z: Int) -> String { controller.status?.zones.first { $0.zone == z }?.name ?? "Zone \(z)" }
    private var lawns: [ZoneGroup] { ZoneGroup.all(state) }
    private var programTitle: String { controller.programs.first { $0.program == program }?.title ?? "Program \(program ?? "")" }
    private var lawn: ZoneGroup? { lawns.first { $0.id == id } }
    private var free: [Int] {
        let used = Set(lawns.flatMap { $0.zones.map(\.zone) })
        return (controller.status?.zones ?? []).filter { !$0.isHidden && !used.contains($0.zone) }.map(\.zone)
    }

    var body: some View {
        Form {
            if let l = lawn {
                if l.ready {
                Section {
                    Toggle("New seed or sod", isOn: Binding(get: { l.zones.contains(where: \.isNew) }, set: { shared(l, ["new_days": $0 ? 21 : 0]) }))
                } footer: {
                    if let until = l.zones.compactMap(\.new_until).max(), l.zones.contains(where: \.isNew) {
                        FootText("Kept damp until \(Date(timeIntervalSince1970: TimeInterval(until)).formatted(.dateTime.month().day())).")
                    } else {
                        FootText("Short waterings for 3 weeks.")
                    }
                }
                if !l.zones.contains(where: \.isNew) {
                    Section {
                        Picker("Right now", selection: Binding(get: { level(l) }, set: { setLevel(l, $0) })) {
                            Text("Full").tag(0.0); Text("Some used").tag(0.35); Text("Due for water").tag(0.6)
                        }
                    } header: { Text("Water in the roots") } footer: {
                        FootText("New ones start full. Dry now? Pick Due for water.")
                    }
                }
                }
                Section {
                    Picker("Plants", selection: Binding(get: { l.lead.plant }, set: { shared(l, ["plant": $0]) })) {
                        ForEach(SmartState.plants, id: \.id) { Text($0.name).tag($0.id) }
                    }
                    Picker("Soil", selection: Binding(get: { l.lead.soil }, set: { shared(l, ["soil": $0]) })) {
                        Text("Sandy").tag("sand"); Text("Loam").tag("loam"); Text("Clay").tag("clay")
                    }
                    if l.ready {
                    Picker("Sun", selection: Binding(get: { Set(l.zones.map(\.sun)).count == 1 && !l.zones.contains(where: \.sunByHour) ? l.lead.sun : "" }, set: { v in
                        if !v.isEmpty { each(l, ["sun": v, "sun_from": -1, "sun_to": -1]) }
                    })) {
                        Text("Full sun").tag("full"); Text("Part shade").tag("part"); Text("Mostly shade").tag("shade")
                        if Set(l.zones.map(\.sun)).count > 1 || l.zones.contains(where: \.sunByHour) { Text("Differs by zone").tag("") }
                    }
                    VStack(alignment: .leading) {
                        Text("Fine-tune")
                        Slider(value: Binding(get: { l.lead.adjust }, set: { shared(l, ["adjust": ($0 * 20).rounded() / 20]) }), in: 0.5...1.5, step: 0.05)
                        HStack {
                            Text("Less"); Spacer()
                            Text(String(format: "%.0f%%", l.lead.adjust * 100)).monospacedDigit(); Spacer()
                            Text("More")
                        }
                        .font(.lbCaption).foregroundStyle(.secondary)
                    }
                    }
                } header: { Text("What's there") } footer: {
                    if l.ready { FootText("Sun and slope can differ: set them on the zone.") }
                }
                Section {
                    ForEach(l.zones) { z in
                        NavigationLink {
                            SmartZoneView(controller: controller, zone: z.zone, name: zoneName(z.zone), lawn: l.name, state: $state)
                        } label: {
                            VStack(alignment: .leading, spacing: 4) {
                                Text(zoneName(z.zone))
                                if l.ready {
                                    Text(sprinklerName(z) + " · " + WaterLeft.text(z))
                                        .font(.lbCaption).foregroundStyle(.secondary)
                                    WaterLeft(zone: z)
                                }
                            }
                        }
                    }
                    if !free.isEmpty {
                        Menu {
                            ForEach(free, id: \.self) { z in Button(zoneName(z)) { if l.ready { adding = z } else { sendRaw([["zone": z, "group": l.group]]) } } }
                        } label: { Label("Add a zone", systemImage: "plus") }
                    }
                } header: { Text("Zones") } footer: {
                    if l.ready { FootText("Sprinklers, sun and slope are per zone.") }
                }
                Section {
                    TextField("Name", text: $name).focused($nameFocused)
                        .onSubmit { rename(l) }
                        .onChange(of: nameFocused) { _, f in if !f { rename(l) } }
                } header: { Text("Name") }
                if program != nil {
                    Section {
                        Button("Take it out of \(programTitle)", role: .destructive) { confirmRemove = true }
                    } footer: {
                        FootText("Its setup is kept if you add it back.")
                    }
                } else {
                    Section { Button("Delete this group", role: .destructive) { confirmDelete = true } }
                }
            }
            if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
        }
        .navigationTitle(lawn?.name ?? "")
        .navigationBarTitleDisplayMode(.inline)
        .contentMargins(.bottom, 24, for: .scrollContent)   // room above the tab bar, like the other screens
        .onAppear { name = lawn?.name ?? "" }
        .confirmationDialog("Take \(lawn?.name ?? "it") out of \(programTitle)?", isPresented: $confirmRemove, titleVisibility: .visible) {
            Button("Take it out", role: .destructive) { if let l = lawn { remove(l) } }
        } message: {
            if (controller.programs.first { $0.program == program }?.smart?.groups ?? []) == [lawn?.name ?? ""] {
                Text("It's the only one, so smart watering turns off for the program.")
            }
        }
        .confirmationDialog("Delete \(lawn?.name ?? "it")?", isPresented: $confirmDelete, titleVisibility: .visible) {
            Button("Delete", role: .destructive) { if let l = lawn { delete(l) } }
        } message: { Text("Its zones and your programs stay as they are.") }
        .sheet(item: Binding(get: { adding.map { AddingZone(id: $0) } }, set: { adding = $0?.id })) { a in
            NavigationStack {
                ScrollView {
                    VStack(alignment: .leading, spacing: 16) {
                        Text("What do \(zoneName(a.id))'s sprinklers look like when they run?").font(.title3.bold())
                        SprinklerChoices(choice: { t, d, i, act in AnyView(SetupChoice(title: t, detail: d, icon: i, action: act)) }) { heads, rate in
                            if let l = lawn { add(a.id, to: l, heads: heads, rate: rate ?? 1.5) }
                            adding = nil
                        }
                        Text("Measured it? Set the rate on its page.").font(.lbCaption).foregroundStyle(.secondary)
                    }
                    .padding()
                }
                .navigationTitle("Add \(zoneName(a.id))")
                .navigationBarTitleDisplayMode(.inline)
        .contentMargins(.bottom, 24, for: .scrollContent)   // room above the tab bar, like the other screens
                .toolbar { ToolbarItem(placement: .cancellationAction) { Button("Cancel") { adding = nil } } }
            }
        }
    }

    private func sprinklerName(_ z: SmartState.Zone) -> String {
        switch z.heads ?? "" {
        case "spray": "Spray heads"
        case "rotor": "Rotors"
        case "rotary": "Rotary nozzles"
        case "drip": "Drip"
        case "bubbler": "Bubblers"
        default: String(format: "%.2f in/hr", z.rate_in_hr)
        }
    }

    /// Grass, soil, fine-tune: one zone's change is the whole group's on the module.
    private func shared(_ l: ZoneGroup, _ fields: [String: Any]) {
        send([l.lead.zone], fields)
    }
    private func each(_ l: ZoneGroup, _ fields: [String: Any]) { send(l.zones.map(\.zone), fields) }

    private func rename(_ l: ZoneGroup) {
        let n = name.trimmingCharacters(in: .whitespaces)
        guard !n.isEmpty, n != l.name else { name = l.name; return }
        guard !lawns.contains(where: { $0.id != l.id && $0.name.caseInsensitiveCompare(n) == .orderedSame }) else {
            error = "There's already one called \(n)."; name = l.name; return
        }
        guard let api = controller.api else { return }
        Task {
            do {
                state = try await api.setSmart(["zones": l.zones.map { ["zone": $0.zone, "group": n] }])
                for p in controller.programs where p.smart?.groups.contains(l.name) == true {   // the program waters it by name
                    if let e = await controller.setSmart(program: p.program, ["groups": (p.smart?.groups ?? []).map { $0 == l.name ? n : $0 }]) { error = e; return }
                }
                _ = try? await api.setFeeding(group: n, ["from": l.name])   // its feeding moves with it
                _ = try? await api.setMowing(group: n, ["from": l.name])
                dismiss()   // its id is its name: back to the list, which shows the new one
            } catch { self.error = error.localizedDescription }
        }
    }

    private func add(_ zone: Int, to l: ZoneGroup, heads: String, rate: Double) {
        sendRaw([["zone": zone, "group": l.group, "heads": heads, "rate_in_hr": rate, "sun": l.lead.sun]])
    }

    /// How much of its water the lawn has used, as the picker's step: Full, Some used, Due for water.
    private func level(_ l: ZoneGroup) -> Double {
        let on = l.zones.filter { $0.bucket_in > 0 }   // whether or not a smart program waters it yet
        let f = on.isEmpty ? 0 : on.map { $0.deficit_in / $0.bucket_in }.reduce(0, +) / Double(on.count)
        return f < 0.2 ? 0 : f < 0.5 ? 0.35 : 0.6
    }
    /// Sets the level on every zone (it's per zone, as a share of each one's own roots). Changes nothing it learned.
    private func setLevel(_ l: ZoneGroup, _ f: Double) {
        sendRaw(l.zones.map { ["zone": $0.zone, "deficit_in": f * $0.bucket_in] })
    }

    /// Out of this program; the lawn and its setup stay. The last one out turns the program's smart watering off.
    private func remove(_ l: ZoneGroup) {
        guard let program else { return }
        let left = (controller.programs.first { $0.program == program }?.smart?.groups ?? []).filter { $0 != l.name }
        Task {
            if let e = await controller.setSmart(program: program, left.isEmpty ? ["on": false, "groups": left] : ["groups": left]) { error = e; return }
            if let api = controller.api, let n = try? await api.smart() { state = n }
            dismiss()
        }
    }

    /// The zones go back to being on their own.
    private func delete(_ l: ZoneGroup) {
        guard let api = controller.api else { return }
        Task {
            do { state = try await api.setSmart(["zones": l.zones.map { ["zone": $0.zone, "group": ""] }]); dismiss() }
            catch { self.error = error.localizedDescription }
        }
    }

    private func send(_ zones: [Int], _ fields: [String: Any]) {
        sendRaw(zones.map { fields.merging(["zone": $0]) { $1 } })
    }
    private func sendRaw(_ zones: [[String: Any]]) {
        guard let api = controller.api else { return }
        Task {
            do { state = try await api.setSmart(["zones": zones]); error = nil } catch { self.error = error.localizedDescription }
        }
    }
}

private struct AddingZone: Identifiable { let id: Int }

/// One zone of a lawn or bed: its sprinklers, its sun, and the water in its roots.
struct SmartZoneView: View {
    let controller: ControllerStore
    let zone: Int
    let name: String
    let lawn: String
    @Binding var state: SmartState?
    @Environment(\.dismiss) private var dismiss
    @State private var rate = ""
    @State private var askRate: Double?
    @State private var error: String?
    @FocusState private var rateFocused: Bool
    @State private var measuring = false
    @State private var measuringSlope = false

    private var z: SmartState.Zone? { state?.zones.first { $0.zone == zone } }

    var body: some View {
        Form {
            Section {
                Picker("Sprinklers", selection: Binding(get: { z?.heads ?? "" }, set: { h in
                    let typical = ["spray": 1.5, "rotor": 0.5, "rotary": 0.4, "drip": 0.5, "bubbler": 1.0]
                    if let r = typical[h] { rate = String(format: "%.2f", r); save(["heads": h, "rate_in_hr": r]) } else { save(["heads": h]) }
                })) {
                    Text("Spray heads").tag("spray"); Text("Rotors").tag("rotor"); Text("Rotary nozzles").tag("rotary")
                    Text("Drip").tag("drip"); Text("Bubblers").tag("bubbler"); Text("Measured").tag("measured")
                    if (z?.heads ?? "").isEmpty { Text("Not set").tag("") }
                }
                HStack {
                    TextField("For example 1.5", text: $rate).keyboardType(.decimalPad).focused($rateFocused)
                    Text("in/hr").foregroundStyle(.secondary)
                }
                .onSubmit { saveRate() }
                .asksAboutRate($askRate, fix: { rate = String(format: "%.2f", z?.rate_in_hr ?? 0) }) { useRate($0) }
                .onChange(of: rateFocused) { _, f in if !f { saveRate() } }
                Button("Measure with rain gauges") { measuring = true }
            } header: { Text("How fast it waters") }
            Section {
                Picker("Sun", selection: Binding(get: { z?.sunByHour == true ? "hours" : (z?.sun ?? "full") }, set: { v in
                    if v == "hours" { save(["sun": "full", "sun_from": -1, "sun_to": 16 * 60]) }
                    else { save(["sun": v, "sun_from": -1, "sun_to": -1]) }
                })) {
                    Text("Full sun").tag("full"); Text("Part shade").tag("part"); Text("Mostly shade").tag("shade")
                    Text("By the hour").tag("hours")
                }
                if let z, z.sunByHour {
                    Toggle("Shaded in the morning", isOn: Binding(get: { (z.sun_from ?? -1) >= 0 }, set: { save(["sun_from": $0 ? 9 * 60 : -1, "sun_to": z.sun_to ?? -1]) }))
                    if (z.sun_from ?? -1) >= 0 {
                        DatePicker("Sun reaches it at", selection: minutes(z.sun_from ?? 540) { save(["sun_from": $0, "sun_to": z.sun_to ?? -1]) }, displayedComponents: .hourAndMinute)
                    }
                    Toggle("Shaded in the afternoon", isOn: Binding(get: { (z.sun_to ?? -1) >= 0 }, set: { save(["sun_to": $0 ? 16 * 60 : -1, "sun_from": z.sun_from ?? -1]) }))
                    if (z.sun_to ?? -1) >= 0 {
                        DatePicker("Shade reaches it at", selection: minutes(z.sun_to ?? 960) { save(["sun_to": $0, "sun_from": z.sun_from ?? -1]) }, displayedComponents: .hourAndMinute)
                    }
                }
            } footer: {
                FootText(z?.sunByHour == true
                         ? "As you see it today. It follows the sun all year."
                         : "Shaded part of the day? Pick By the hour.")
            }
            if let z {
                Section {
                    if let slope = z.slope {
                        Picker("Slope", selection: Binding(get: { slope }, set: { save(["slope": $0]) })) {
                            ForEach(Slope.steps, id: \.percent) { Text($0.name).tag($0.percent) }
                            if !Slope.steps.contains(where: { $0.percent == slope }) { Text("\(slope)%").tag(slope) }
                        }
                        Button("Measure with this phone") { measuringSlope = true }
                    } else {
                        Text("Slope").foregroundStyle(.secondary)
                    }
                } footer: {
                    FootText(z.slope == nil ? "Update the module's firmware to use slopes." : "On a slope it waters in shorter rounds.")
                }
            }
            if let z, z.rate_in_hr > 0 {
                Section {
                    Gauge(value: max(0, z.bucket_in - z.deficit_in), in: 0...max(z.bucket_in, 0.01)) {
                        Text("Water in the roots")
                    } currentValueLabel: {
                        Text(WaterLeft.text(z))
                    }
                } footer: {
                    FootText("It waters when about half is used.")
                }
            }
            Section {
                Button("Take it out of \(lawn)", role: .destructive) {
                    save(["group": ""])
                    dismiss()
                }
            }
            if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
        }
        .navigationTitle(name)
        .navigationBarTitleDisplayMode(.inline)
        .contentMargins(.bottom, 24, for: .scrollContent)   // room above the tab bar, like the other screens
        .onAppear { if let r = z?.rate_in_hr, r > 0 { rate = String(format: "%.2f", r) } }
        .sheet(isPresented: $measuringSlope) { MeasureSlope(name: name) { save(["slope": $0]) } }
        #if DEBUG
        .task { if UserDefaults.standard.object(forKey: "debugGrade") != nil, controller.id.hasPrefix("sim-") { measuringSlope = true } }
        #endif
        .sheet(isPresented: $measuring) {
            MeasureRate(controller: controller, zone: zone, name: name) { r in
                rate = String(format: "%.2f", r)
                save(["rate_in_hr": r, "heads": SprinklerRate.heads(measured: z?.heads)])
            }
        }
    }

    private func saveRate() {
        let v = Double(rate.replacingOccurrences(of: ",", with: ".")) ?? 0
        guard v > 0, abs(v - (z?.rate_in_hr ?? 0)) > 0.001 else { return }
        if SprinklerRate.unusual(v) { askRate = v } else { useRate(v) }
    }

    private func useRate(_ v: Double) {
        save(["rate_in_hr": v, "heads": SprinklerRate.heads(measured: z?.heads)])
    }

    /// A time of day for minutes after midnight, saved as minutes (to the quarter hour).
    private func minutes(_ m: Int, _ set: @escaping (Int) -> Void) -> Binding<Date> {
        Binding(get: { Calendar.current.date(bySettingHour: m / 60, minute: m % 60, second: 0, of: .now) ?? .now }, set: { d in
            let c = Calendar.current.dateComponents([.hour, .minute], from: d)
            set((c.hour ?? 0) * 60 + ((c.minute ?? 0) / 15) * 15)
        })
    }

    private func save(_ fields: [String: Any]) {
        guard let api = controller.api else { return }
        var zf = fields
        zf["zone"] = zone
        Task {
            do { state = try await api.setSmart(["zones": [zf]]); error = nil } catch { self.error = error.localizedDescription }
        }
    }
}

/// The water left in a zone's roots, as a thin bar like the group's gauge: full is all the soil holds for the plants.
struct WaterLeft: View {
    let zone: SmartState.Zone
    static func left(_ z: SmartState.Zone) -> Double { max(0, z.bucket_in - z.deficit_in) }
    static func text(_ z: SmartState.Zone) -> String { String(format: "%.2f of %.2f in left", left(z), z.bucket_in) }
    var body: some View {
        ProgressView(value: Self.left(zone), total: max(zone.bucket_in, 0.01)).tint(Theme.sprout)
    }
}

/// Dry / Fine / Soggy: how a lawn or bed looks to you today.
struct LookButtons: View {
    let answer: (String) -> Void
    var body: some View {
        HStack(spacing: 8) {
            look("Dry", "sun.max.fill", "dry", Theme.sun)
            look("Fine", "leaf.fill", "fine", Theme.water)
            look("Soggy", "drop.triangle.fill", "soggy", .blue)
        }
    }
    private func look(_ title: String, _ icon: String, _ id: String, _ tint: Color) -> some View {
        Button { answer(id) } label: {
            // not a Label: in a Form its icon takes a wide column, and "Soggy" broke in two
            HStack(spacing: 6) { Image(systemName: icon); Text(title).lineLimit(1).minimumScaleFactor(0.8) }.frame(maxWidth: .infinity)
        }
        .buttonStyle(.bordered)
        .tint(tint)
    }
}
