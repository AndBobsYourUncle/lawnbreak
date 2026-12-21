import SwiftUI
import LawnbreakKit

/// A lawn or bed in smart watering: the zones in one area on the module (or a zone set up on its own,
/// before areas). Its zones share grass, soil and what's learned, and water together; sprinklers and sun are each zone's.
struct SmartLawn: Identifiable, Equatable {
    let id: String          // the area's name, or "#3" for a zone on its own
    let name: String
    let zones: [SmartState.Zone]
    var area: String { id.hasPrefix("#") ? "" : id }
    var lead: SmartState.Zone { zones[0] }

    static func all(_ s: SmartState?, zoneName: (Int) -> String) -> [SmartLawn] {
        guard let s else { return [] }
        var out: [SmartLawn] = []
        var seen: Set<String> = []
        for z in s.zones {
            let a = z.area ?? ""
            if a.isEmpty {
                if z.on { out.append(SmartLawn(id: "#\(z.zone)", name: zoneName(z.zone), zones: [z])) }
            } else if seen.insert(a).inserted {
                out.append(SmartLawn(id: a, name: a, zones: s.zones.filter { $0.area == a }))
            }
        }
        return out
    }
}

/// Settings → Smart watering: your lawns and beds each get what they used, in inches, from the forecast's
/// evapotranspiration and rain, at the calmest time in the window. The module plans every evening and writes one
/// program (firmware core/api_smart.cpp); the controller runs it by itself.
struct SmartWateringView: View {
    let controller: ControllerStore
    @State private var s: SmartState?
    @State private var working = false
    @State private var error: String?
    @State private var previewPlan: SmartState.Plan?
    @State private var previewError: String?
    @State private var thanks: String?
    @State private var adding = false
    @State private var howItWorks = false

    private var zones: [Int] { (controller.status?.zones ?? []).filter { !$0.isHidden }.map(\.zone) }
    private func zoneName(_ z: Int) -> String { controller.status?.zones.first { $0.zone == z }?.name ?? "Zone \(z)" }
    private var lawns: [SmartLawn] { SmartLawn.all(s, zoneName: zoneName) }
    /// Zones in no lawn or bed: not in smart watering.
    private var free: [Int] {
        let used = Set(lawns.flatMap { $0.zones.map(\.zone) })
        return zones.filter { !used.contains($0) }
    }
    private func lawnName(_ z: Int) -> String { lawns.first { $0.zones.contains { $0.zone == z } }?.name ?? zoneName(z) }

    var body: some View {
        Form {
            if let s {
                if let ask = s.ask {
                    Section {
                        VStack(alignment: .leading, spacing: 10) {
                            Text("How's the \(lawnName(ask.zone)) looking?").font(.lbStrong)
                            Text(ask.reason == "due" ? "It's nearly due for water. Your answer tunes it."
                                                     : "It was watered lately. Your answer tunes it.")
                                .font(.lbCaption).foregroundStyle(.secondary)
                            LookButtons { report(ask.zone, $0) }
                        }
                        .padding(.vertical, 4)
                    }
                }
                if lawns.isEmpty {
                    Section {
                        VStack(alignment: .leading, spacing: 8) {
                            Label("Add your lawns and beds", systemImage: "leaf.circle.fill").font(.lbStrong).foregroundStyle(Theme.water)
                            Text("What it is, which zones water it, and a few quick questions. \"Not sure\" is always an answer.")
                                .font(.lbCaption).foregroundStyle(.secondary)
                            Button("Add a lawn or bed") { adding = true }.buttonStyle(.borderedProminent).tint(Theme.sprout).foregroundStyle(Theme.onSprout).font(.lbStrong)
                        }
                        .padding(.vertical, 4)
                    }
                }
                ForEach(s.also_in ?? [], id: \.self) { a in
                    Section {
                        VStack(alignment: .leading, spacing: 8) {
                            Label("\(zoneName(a.zone)) would get watered twice", systemImage: "exclamationmark.triangle.fill")
                                .font(.lbStrong).foregroundStyle(Theme.sun)
                            Text("It's also in program \(a.program) (\((a.seconds + 59) / 60) min). Take it out of \(a.program) and this gives it just what it needs.")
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
                    Toggle("Smart watering", isOn: Binding(get: { s.enabled }, set: { save(["enabled": $0]) }))
                        .disabled(working || lawns.isEmpty)
                } footer: {
                    VStack(alignment: .leading, spacing: 4) {
                        FootText(!lawns.isEmpty
                                 ? "Learns your lawn, sun and weather."
                                 : "Add at least one lawn or bed first.")
                        Button("How it works") { howItWorks = true }.font(.lbCaption)
                    }
                }
                if !lawns.isEmpty {
                    Section {
                        ForEach(lawns) { l in
                            NavigationLink {
                                SmartLawnView(controller: controller, id: l.id, state: $s)
                            } label: { lawnRow(l) }
                        }
                        if !free.isEmpty {
                            Button { adding = true } label: { Label("Add a lawn or bed", systemImage: "plus") }
                        }
                    } header: { Text("Lawns and beds") } footer: {
                        if !free.isEmpty {
                            FootText("Not in smart watering: " + ListFormatter.localizedString(byJoining: free.map(zoneName)) + ".")
                        }
                    }
                }
                planSection(s)
                Section {
                    Picker("Program", selection: Binding(get: { s.program }, set: { save(["program": $0]) })) {
                        ForEach(["A", "B", "C", "D"], id: \.self) { Text("Program \($0)").tag($0) }
                    }
                    DatePicker("Start no earlier than", selection: timeBinding(s.win_from, "win_from"), displayedComponents: .hourAndMinute)
                    DatePicker("Start no later than", selection: timeBinding(s.win_to, "win_to"), displayedComponents: .hourAndMinute)
                } header: { Text("When") } footer: {
                    VStack(alignment: .leading, spacing: 6) {
                        if s.win_to >= 15 * 60 {
                            Label("Watering at night invites fungus.", systemImage: "exclamationmark.triangle.fill")
                                .font(.lbCaption).foregroundStyle(Theme.sun)
                        }
                        FootText("It starts at the calmest, coolest time in this window.")
                        FootText("Each evening this replaces program \(s.program)'s times and minutes, so keep \(s.program) just for this.")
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
            } else if let error {
                Section { Text(error).foregroundStyle(Theme.alert) }
            } else {
                Section { HStack { ProgressView(); Text("Reading the settings…").foregroundStyle(.secondary) } }
            }
            if let error, s != nil { Section { Text(error).foregroundStyle(Theme.alert) } }
        }
        .navigationTitle("Smart watering")
        .navigationBarTitleDisplayMode(.inline)
        .contentMargins(.bottom, 24, for: .scrollContent)   // room above the tab bar, like the other screens
        .task { await load() }
        .sheet(isPresented: $howItWorks) { SmartHowItWorks() }
        .sheet(isPresented: $adding) {
            SmartZoneSetup(controller: controller, free: free, taken: lawns.map(\.name), state: $s)
        }
    }

    private func lawnRow(_ l: SmartLawn) -> some View {
        let kind = controller.status?.zones.first { $0.zone == l.lead.zone }?.kind ?? ""
        let used = l.zones.filter(\.on).map { $0.bucket_in > 0 ? $0.deficit_in / $0.bucket_in : 0 }.max() ?? 0
        return HStack(spacing: 12) {
            Image(systemName: kind.isEmpty ? "leaf" : ZoneKind.symbol(kind)).foregroundStyle(Theme.water).frame(width: 24)
            VStack(alignment: .leading, spacing: 2) {
                Text(l.name)
                Text(SmartState.plantName(l.lead.plant) + " · " + ListFormatter.localizedString(byJoining: l.zones.map { zoneName($0.zone) })
                     + String(format: " · %.0f%% used", used * 100))
                    .font(.lbCaption).foregroundStyle(.secondary)
            }
        }
    }

    @ViewBuilder private func planSection(_ s: SmartState) -> some View {
        Section {
            if let p = previewPlan {
                planView(p, "Checked just now")   // the same plan, worked out again now
            } else if let p = s.plan, p.at > 0 {
                planView(p, "Planned " + Date(timeIntervalSince1970: TimeInterval(p.at)).formatted(.relative(presentation: .named)))
            }
            if let e = previewError ?? (s.error.isEmpty ? nil : s.error) {
                Label(e, systemImage: "exclamationmark.triangle.fill").foregroundStyle(Theme.sun)
            }
            Button { preview() } label: {
                if working { ProgressView() } else { Label(previewPlan != nil || (s.plan?.at ?? 0) > 0 ? "Check again" : "Check now", systemImage: "arrow.clockwise") }
            }
            .disabled(working || lawns.isEmpty)
        } header: { Text("Tomorrow") } footer: {
            FootText(checkWrites ? "Checking updates program \(s.program) too." : "A check changes nothing. It plans each evening.")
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
            save([key: (c.hour ?? 0) * 60 + (c.minute ?? 0)])
        })
    }

    private func load() async {
        guard let api = controller.api else { error = "Not connected"; return }
        do { s = try await api.smart() } catch { self.error = error.localizedDescription }
    }

    private func save(_ fields: [String: Any]) {
        guard let api = controller.api else { return }
        working = true
        Task {
            do { s = try await api.setSmart(fields); error = nil } catch { self.error = error.localizedDescription }
            working = false
        }
    }

    private func removeDouble(_ a: SmartState.AlsoIn) {
        guard let api = controller.api else { return }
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
        guard let api = controller.api else { return }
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

    /// Smart watering on: plan again for real, so the program follows what you just changed. Off, or while its
    /// program is running (rewriting it mid-run would cut it short): only see what it would do.
    private var checkWrites: Bool {
        guard let s, s.enabled else { return false }
        return controller.status?.current?.program != s.program
    }

    private func preview() {
        guard let api = controller.api else { previewError = "Not connected"; return }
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
                if let p = r.plan { previewPlan = p; previewError = nil } else { previewError = r.error.isEmpty ? "No plan came back" : r.error }
            } catch { previewError = error.localizedDescription }
            working = false
        }
    }
}

/// One lawn or bed: how it looks, what's there (shared by its zones), and its zones.
struct SmartLawnView: View {
    let controller: ControllerStore
    let id: String
    @Binding var state: SmartState?
    @Environment(\.dismiss) private var dismiss
    @State private var error: String?
    @State private var learned: String?
    @State private var name = ""
    @State private var adding: Int?
    @State private var confirmRemove = false
    @FocusState private var nameFocused: Bool

    private func zoneName(_ z: Int) -> String { controller.status?.zones.first { $0.zone == z }?.name ?? "Zone \(z)" }
    private var lawns: [SmartLawn] { SmartLawn.all(state, zoneName: zoneName) }
    private var lawn: SmartLawn? { lawns.first { $0.id == id } }
    private var free: [Int] {
        let used = Set(lawns.flatMap { $0.zones.map(\.zone) })
        return (controller.status?.zones ?? []).filter { !$0.isHidden && !used.contains($0.zone) }.map(\.zone)
    }

    var body: some View {
        Form {
            if let l = lawn {
                Section {
                    LookButtons { report(l, $0) }
                    if let learned { Text(learned).font(.lbCaption).foregroundStyle(.secondary) }
                    else if let t = l.lead.learnedText { Text(t).font(.lbCaption).foregroundStyle(.secondary) }
                } header: { Text("How does it look today?") } footer: {
                    FootText("Each answer tunes its watering.")
                }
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
                Section {
                    Picker("Plants", selection: Binding(get: { l.lead.plant }, set: { shared(l, ["plant": $0]) })) {
                        ForEach(SmartState.plants, id: \.id) { Text($0.name).tag($0.id) }
                    }
                    Picker("Soil", selection: Binding(get: { l.lead.soil }, set: { shared(l, ["soil": $0]) })) {
                        Text("Sandy").tag("sand"); Text("Loam").tag("loam"); Text("Clay").tag("clay")
                    }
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
                } header: { Text("What's there") } footer: {
                    FootText("Sun can differ by zone: set it on the zone.")
                }
                Section {
                    ForEach(l.zones) { z in
                        NavigationLink {
                            SmartZoneView(controller: controller, zone: z.zone, name: zoneName(z.zone), lawn: l.name, state: $state)
                        } label: {
                            VStack(alignment: .leading, spacing: 2) {
                                Text(zoneName(z.zone))
                                Text(z.on ? sprinklerName(z) + String(format: " · %.2f of %.2f in used", z.deficit_in, z.bucket_in) : "Off")
                                    .font(.lbCaption).foregroundStyle(.secondary)
                            }
                        }
                    }
                    if !free.isEmpty {
                        Menu {
                            ForEach(free, id: \.self) { z in Button(zoneName(z)) { adding = z } }
                        } label: { Label("Add a zone", systemImage: "plus") }
                    }
                } header: { Text("Zones") } footer: {
                    FootText("Each zone has its own sprinklers and sun.")
                }
                Section {
                    TextField("Name", text: $name).focused($nameFocused)
                        .onSubmit { rename(l) }
                        .onChange(of: nameFocused) { _, f in if !f { rename(l) } }
                } header: { Text("Name") }
                Section {
                    Button("Turn off smart watering for \(l.name)", role: .destructive) { confirmRemove = true }
                } footer: {
                    FootText("Its setup is kept if you add it back.")
                }
            }
            if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
        }
        .navigationTitle(lawn?.name ?? "")
        .navigationBarTitleDisplayMode(.inline)
        .contentMargins(.bottom, 24, for: .scrollContent)   // room above the tab bar, like the other screens
        .onAppear { name = lawn?.name ?? "" }
        .confirmationDialog("Turn off smart watering for \(lawn?.name ?? "it")?", isPresented: $confirmRemove, titleVisibility: .visible) {
            Button("Stop", role: .destructive) { if let l = lawn { remove(l) } }
        }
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

    /// Grass, soil, fine-tune: one zone's change is the whole area's on the module.
    private func shared(_ l: SmartLawn, _ fields: [String: Any]) {
        send([l.lead.zone], fields)
    }
    private func each(_ l: SmartLawn, _ fields: [String: Any]) { send(l.zones.map(\.zone), fields) }

    private func rename(_ l: SmartLawn) {
        let n = name.trimmingCharacters(in: .whitespaces)
        guard !n.isEmpty, n != l.name else { name = l.name; return }
        guard !lawns.contains(where: { $0.id != l.id && $0.name.caseInsensitiveCompare(n) == .orderedSame }) else {
            error = "There's already one called \(n)."; name = l.name; return
        }
        send(l.zones.map(\.zone), ["area": n])
        dismiss()   // its id is its name: back to the list, which shows the new one
    }

    private func add(_ zone: Int, to l: SmartLawn, heads: String, rate: Double) {
        var f: [String: Any] = ["zone": zone, "on": true, "heads": heads, "rate_in_hr": rate, "sun": l.lead.sun]
        if l.area.isEmpty {   // a zone on its own becomes an area named after it
            sendRaw([["zone": l.lead.zone, "area": l.name], f.merging(["area": l.name]) { $1 }])
        } else {
            f["area"] = l.area
            sendRaw([f])
        }
    }

    /// How much of its water the lawn has used, as the picker's step: Full, Some used, Due for water.
    private func level(_ l: SmartLawn) -> Double {
        let on = l.zones.filter { $0.on && $0.bucket_in > 0 }
        let f = on.isEmpty ? 0 : on.map { $0.deficit_in / $0.bucket_in }.reduce(0, +) / Double(on.count)
        return f < 0.2 ? 0 : f < 0.5 ? 0.35 : 0.6
    }
    /// Sets the level on every zone (it's per zone, as a share of each one's own roots). Changes nothing it learned.
    private func setLevel(_ l: SmartLawn, _ f: Double) {
        sendRaw(l.zones.map { ["zone": $0.zone, "deficit_in": f * $0.bucket_in] })
    }

    private func remove(_ l: SmartLawn) {
        sendRaw(l.zones.map { ["zone": $0.zone, "on": false, "area": ""] })
        dismiss()
    }

    private func report(_ l: SmartLawn, _ looks: String) {
        guard let api = controller.api, let z = l.zones.first(where: \.on) else { return }
        Task {
            do {
                let r = try await api.reportSmart(zone: z.zone, looks: looks)
                state = r.smart
                learned = r.learned
                error = nil
            } catch { self.error = error.localizedDescription }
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
    @State private var error: String?
    @FocusState private var rateFocused: Bool
    @State private var measuring = false

    private var z: SmartState.Zone? { state?.zones.first { $0.zone == zone } }

    var body: some View {
        Form {
            Section {
                Toggle("Smart watering", isOn: Binding(get: { z?.on ?? false }, set: { save(["on": $0]) }))
            } footer: {
                FootText("Off: it stays in \(lawn) but isn't watered.")
            }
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
            if let z, z.on {
                Section {
                    Gauge(value: max(0, z.bucket_in - z.deficit_in), in: 0...max(z.bucket_in, 0.01)) {
                        Text("Water in the roots")
                    } currentValueLabel: {
                        Text(String(format: "%.2f of %.2f in", max(0, z.bucket_in - z.deficit_in), z.bucket_in))
                    }
                } footer: {
                    FootText("It waters when about half is used.")
                }
            }
            Section {
                Button("Take it out of \(lawn)", role: .destructive) {
                    save(["on": false, "area": ""])
                    dismiss()
                }
            }
            if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
        }
        .navigationTitle(name)
        .navigationBarTitleDisplayMode(.inline)
        .contentMargins(.bottom, 24, for: .scrollContent)   // room above the tab bar, like the other screens
        .onAppear { if let r = z?.rate_in_hr, r > 0 { rate = String(format: "%.2f", r) } }
        .sheet(isPresented: $measuring) {
            MeasureRate(controller: controller, zone: zone, name: name) { r in
                rate = String(format: "%.2f", r)
                save(["rate_in_hr": r, "heads": "measured"])
            }
        }
    }

    private func saveRate() {
        let v = Double(rate.replacingOccurrences(of: ",", with: ".")) ?? 0
        guard v > 0, abs(v - (z?.rate_in_hr ?? 0)) > 0.001 else { return }
        save(["rate_in_hr": v, "heads": "measured"])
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
            Label(title, systemImage: icon).frame(maxWidth: .infinity)
        }
        .buttonStyle(.bordered)
        .tint(tint)
    }
}
