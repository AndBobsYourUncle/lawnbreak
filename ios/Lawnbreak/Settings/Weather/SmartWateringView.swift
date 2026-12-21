import SwiftUI
import LawnbreakKit

/// Settings → Water by the weather: each zone gets what it used, in inches, from the forecast's evapotranspiration
/// and rain, at the calmest time in the window. The module plans every evening and writes one program
/// (firmware core/api_smart.cpp); the controller runs it by itself.
struct SmartWateringView: View {
    let controller: ControllerStore
    @State private var s: SmartState?
    @State private var working = false
    @State private var error: String?
    @State private var thanks: String?
    @State private var setup: Int?

    private var zones: [Int] {
        (controller.status?.zones ?? []).filter { !$0.isHidden }.map(\.zone)
    }
    private func zoneName(_ z: Int) -> String { controller.status?.zones.first { $0.zone == z }?.name ?? "Zone \(z)" }
    /// The area's name for a zone in one, else the zone's own name.
    private func lawnName(_ z: Int) -> String {
        if let a = s?.zones.first(where: { $0.zone == z })?.area, !a.isEmpty { return a }
        return zoneName(z)
    }
    private func isSetUp(_ z: Int) -> Bool { (s?.zones.first { $0.zone == z }?.rate_in_hr ?? 0) > 0 }

    var body: some View {
        Form {
            if let s {
                if let ask = s.ask {
                    Section {
                        VStack(alignment: .leading, spacing: 10) {
                            Text("How's the \(lawnName(ask.zone)) looking?").font(.lbStrong)
                            Text(ask.reason == "due" ? "It should be due for water soon. Your answer tunes its watering."
                                                     : "It was watered recently. Your answer tunes its watering.")
                                .font(.lbCaption).foregroundStyle(.secondary)
                            LookButtons { report(ask.zone, $0) }
                        }
                        .padding(.vertical, 4)
                    }
                }
                if !s.zones.contains(where: { $0.on }) {
                    Section {
                        VStack(alignment: .leading, spacing: 8) {
                            Label("Set up your zones", systemImage: "leaf.circle.fill").font(.lbStrong).foregroundStyle(Theme.water)
                            Text("A few quick questions per zone: what grows there, the sprinklers, sun and soil. \"Not sure\" is always an answer.")
                                .font(.lbCaption).foregroundStyle(.secondary)
                            if let first = zones.first {
                                Button("Start with \(zoneName(first))") { setup = first }.buttonStyle(.borderedProminent)
                            }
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
                    Toggle("Water by the weather", isOn: Binding(get: { s.enabled }, set: { save(["enabled": $0]) }))
                        .disabled(working || !s.zones.contains { $0.on })
                } footer: {
                    FootText(s.zones.contains { $0.on }
                             ? "Every evening the controller works out what each zone used that day (heat, sun, wind and rain, from the forecast), and sets program \(s.program) to give it back tomorrow at the best time in your window: calm, cool, and finishing near sunrise so the grass doesn't sit wet. If it's windy and the lawn can wait, it waits a day."
                             : "Set up at least one zone below first: its plants and how fast its sprinklers water.")
                }
                planSection(s)
                Section {
                    ForEach(zones, id: \.self) { z in
                        if let cfg = s.zones.first(where: { $0.zone == z }), cfg.rate_in_hr > 0 {
                            NavigationLink {
                                SmartZoneView(controller: controller, zone: z, name: zoneName(z), state: $s)
                            } label: { zoneRow(z, cfg) }
                        } else {
                            Button { setup = z } label: {
                                HStack { zoneRow(z, nil); Spacer(); Text("Set up").foregroundStyle(Theme.water) }
                            }
                            .buttonStyle(.plain)
                        }
                    }
                } header: { Text("Zones") } footer: {
                    FootText("Turn off any zone you'd rather water yourself. Everything can be changed later.")
                }
                Section {
                    Picker("Program", selection: Binding(get: { s.program }, set: { save(["program": $0]) })) {
                        ForEach(["A", "B", "C", "D"], id: \.self) { Text("Program \($0)").tag($0) }
                    }
                    DatePicker("Start no earlier than", selection: timeBinding(s.win_from, "win_from"), displayedComponents: .hourAndMinute)
                    DatePicker("Start no later than", selection: timeBinding(s.win_to, "win_to"), displayedComponents: .hourAndMinute)
                } header: { Text("When") } footer: {
                    VStack(alignment: .leading, spacing: 6) {
                        if s.win_to >= 15 * 60 {
                            Label("Watering in the evening leaves the grass wet all night, which invites fungus like brown patch. Early morning is best; only keep evening hours if your water rules require them.", systemImage: "exclamationmark.triangle.fill")
                                .font(.lbCaption).foregroundStyle(Theme.sun)
                        }
                        FootText("Within the window it picks the start that wastes least to wind and evaporation and leaves the grass wet for the shortest time before sunrise. Lawnbreak rewrites this program's start time and minutes every evening, so keep it for these zones only. Your watering rules (days and hours) are always kept. If the module is ever unplugged, the controller keeps running the last plan.")
                    }
                }
                Section {
                    Toggle("Ask how zones look", isOn: Binding(get: { s.check_ins ?? true }, set: { save(["check_ins": $0]) }))
                } footer: {
                    FootText("Now and then, in the late afternoon, a notification asks whether a zone looks dry, fine or soggy. The answers tune its watering. At most one a day, and less often as it learns. You can still tell it any time from a zone's page.")
                }
            } else if let error {
                Section { Text(error).foregroundStyle(Theme.alert) }
            } else {
                Section { HStack { ProgressView(); Text("Reading the settings…").foregroundStyle(.secondary) } }
            }
            if let error, s != nil { Section { Text(error).foregroundStyle(Theme.alert) } }
        }
        .navigationTitle("Water by the weather")
        .navigationBarTitleDisplayMode(.inline)
        .task { await load() }
        .sheet(item: Binding(get: { setup.map { SetupZone(id: $0) } }, set: { setup = $0?.id })) { z in
            SmartZoneSetup(controller: controller, zone: z.id, others: zones.filter { $0 != z.id && !isSetUp($0) }, zoneName: zoneName, state: $s)
        }
    }

    @ViewBuilder private func planSection(_ s: SmartState) -> some View {
        Section {
            if let p = s.plan, p.at > 0 {
                Label {
                    VStack(alignment: .leading, spacing: 4) {
                        Text(p.summary).font(.lbStrong)
                        ForEach(p.zones.filter { $0.seconds > 0 || $0.need_in > 0 }) { z in
                            Text("\(zoneName(z.zone)): " + (z.seconds > 0
                                 ? String(format: "%.2f in, %d min", z.need_in, (z.seconds + 59) / 60) + (z.wind_mph > 0 ? String(format: " (wind %.0f mph)", z.wind_mph) : "")
                                 : z.why))
                                .font(.lbCaption).foregroundStyle(.secondary)
                        }
                        Text("Planned " + Date(timeIntervalSince1970: TimeInterval(p.at)).formatted(.relative(presentation: .named)))
                            .font(.lbCaption).foregroundStyle(.tertiary)
                    }
                } icon: {
                    Image(systemName: p.water ? "drop.fill" : p.deferred ? "wind" : "checkmark.circle")
                        .foregroundStyle(p.water ? Theme.water : Theme.sun)
                }
            }
            if !s.error.isEmpty { Label(s.error, systemImage: "exclamationmark.triangle.fill").foregroundStyle(Theme.sun) }
            Button { preview() } label: {
                if working { ProgressView() } else { Label("What would it do tomorrow?", systemImage: "wand.and.stars") }
            }
            .disabled(working || !s.zones.contains { $0.on })
        } header: { Text("Tomorrow") } footer: {
            FootText("This only shows the plan; the program changes in the evening.")
        }
    }

    private func zoneRow(_ z: Int, _ cfg: SmartState.Zone?) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(zoneName(z))
            if let cfg, cfg.on {
                Text(((cfg.area ?? "").isEmpty ? "" : cfg.area! + " · ") + SmartState.plantName(cfg.plant)
                     + String(format: " · %.2f in/hr · %.2f of %.2f in used", cfg.rate_in_hr, cfg.deficit_in, cfg.bucket_in))
                    .font(.lbCaption).foregroundStyle(.secondary)
            } else {
                Text("Not set up").font(.lbCaption).foregroundStyle(.tertiary)
            }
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

    private func preview() {
        guard let api = controller.api else { return }
        working = true
        Task {
            do { s = try await api.previewSmart(); error = nil } catch { self.error = error.localizedDescription }
            working = false
        }
    }
}

/// One zone: its plants, soil, sun and sprinkler rate, with the cup test explained.
struct SmartZoneView: View {
    let controller: ControllerStore
    let zone: Int
    let name: String
    @Binding var state: SmartState?
    @State private var rate = ""
    @State private var error: String?
    @State private var learned: String?
    @State private var area = ""
    @FocusState private var rateFocused: Bool
    @FocusState private var areaFocused: Bool

    private var z: SmartState.Zone? { state?.zones.first { $0.zone == zone } }

    var body: some View {
        Form {
            Section {
                Toggle("Water by the weather", isOn: Binding(get: { z?.on ?? false }, set: { save(["on": $0]) }))
                    .disabled((z?.rate_in_hr ?? 0) <= 0)
            } footer: {
                FootText((z?.rate_in_hr ?? 0) > 0 ? "Off: this zone gets nothing from the smart program." : "Enter the sprinkler rate below first.")
            }
            if let z, z.rate_in_hr > 0 {
                Section {
                    TextField("On its own", text: $area).focused($areaFocused)
                        .onSubmit { saveArea() }
                        .onChange(of: areaFocused) { _, f in if !f { saveArea() } }
                } header: { Text("Part of a lawn or bed") } footer: {
                    FootText(areaFooter(z))
                }
            }
            Section {
                Picker("Sprinklers", selection: Binding(get: { z?.heads ?? "" }, set: { h in
                    let typical = ["spray": 1.5, "rotor": 0.5, "rotary": 0.4, "drip": 0.5, "bubbler": 1.0]
                    if let r = typical[h] { rate = String(format: "%.2f", r); save(["heads": h, "rate_in_hr": r]) } else { save(["heads": h]) }
                })) {
                    Text("Spray heads").tag("spray"); Text("Rotors").tag("rotor"); Text("Rotary nozzles").tag("rotary")
                    Text("Drip").tag("drip"); Text("Bubblers").tag("bubbler"); Text("Measured (cup test)").tag("measured")
                    if (z?.heads ?? "").isEmpty { Text("Not set").tag("") }
                }
                HStack {
                    TextField("For example 1.5", text: $rate).keyboardType(.decimalPad).focused($rateFocused)
                    Text("in/hr").foregroundStyle(.secondary)
                }
                .onSubmit { saveRate() }
                .onChange(of: rateFocused) { _, f in if !f { saveRate() } }
            } header: { Text("How fast it waters") } footer: {
                FootText("Put 4–6 straight-sided cups (tuna cans work) around the zone, run it for 15 minutes on a calm morning, and measure the water in each. The average depth × 4 is the rate. Typical: spray heads about 1.5, rotors about 0.5, rotary nozzles about 0.4.")
            }
            Section {
                Picker("Plants", selection: Binding(get: { z?.plant ?? "cool_grass" }, set: { save(["plant": $0]) })) {
                    ForEach(SmartState.plants, id: \.id) { Text($0.name).tag($0.id) }
                }
                Picker("Soil", selection: Binding(get: { z?.soil ?? "loam" }, set: { save(["soil": $0]) })) {
                    Text("Sandy").tag("sand"); Text("Loam").tag("loam"); Text("Clay").tag("clay")
                }
                Picker("Sun", selection: Binding(get: { z?.sun ?? "full" }, set: { save(["sun": $0]) })) {
                    Text("Full sun").tag("full"); Text("Part shade").tag("part"); Text("Mostly shade").tag("shade")
                }
            } header: { Text("What's there") } footer: {
                FootText("Plants set how much water it uses and how deep the roots reach; soil, how much those roots can hold.")
            }
            Section {
                VStack(alignment: .leading) {
                    Slider(value: Binding(get: { z?.adjust ?? 1 }, set: { save(["adjust": ($0 * 20).rounded() / 20]) }), in: 0.5...1.5, step: 0.05)
                    HStack {
                        Text("Less").font(.lbCaption)
                        Spacer()
                        Text(String(format: "%.0f%%", (z?.adjust ?? 1) * 100)).font(.lbCaption).monospacedDigit()
                        Spacer()
                        Text("More").font(.lbCaption)
                    }.foregroundStyle(.secondary)
                }
            } header: { Text("Fine-tune") } footer: {
                FootText("If it looks dry, nudge it up; soggy, down. A few percent at a time.")
            }
            if let z, z.on {
                Section {
                    LookButtons { report($0) }
                    if let learned { Text(learned).font(.lbCaption).foregroundStyle(.secondary) }
                    else if let t = z.learnedText { Text(t).font(.lbCaption).foregroundStyle(.secondary) }
                } header: { Text("How does it look today?") } footer: {
                    FootText("Every look teaches it something about this spot: how much water the soil holds and how fast the plants drink it. It'll ask you now and then too, less often as it learns.")
                }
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
            if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
        }
        .navigationTitle(name)
        .navigationBarTitleDisplayMode(.inline)
        .onAppear { if let r = z?.rate_in_hr, r > 0 { rate = String(format: "%.2f", r) }; area = z?.area ?? "" }
    }

    private func report(_ looks: String) {
        guard let api = controller.api else { return }
        Task {
            do {
                let r = try await api.reportSmart(zone: zone, looks: looks)
                state = r.smart
                learned = r.learned
                error = nil
            } catch { self.error = error.localizedDescription }
        }
    }

    private func areaFooter(_ z: SmartState.Zone) -> String {
        let a = z.area ?? ""
        let mates = (state?.zones ?? []).filter { $0.zone != zone && !a.isEmpty && $0.area == a }.map { "zone \($0.zone)" }
        if a.isEmpty { return "Zones with the same name here act as one lawn or bed: they share grass, soil, sun and what's learned, and water together." }
        if mates.isEmpty { return "No other zone is in \(a) yet. Give another zone the same name to join them." }
        return "Shares grass, soil, sun and what's learned with \(ListFormatter.localizedString(byJoining: mates)), and waters with them. Sprinklers stay per zone."
    }

    private func saveArea() {
        let a = area.trimmingCharacters(in: .whitespaces)
        guard a != (z?.area ?? "") else { return }
        save(["area": a])
    }

    private func saveRate() {
        let v = Double(rate.replacingOccurrences(of: ",", with: ".")) ?? 0
        guard v > 0, abs(v - (z?.rate_in_hr ?? 0)) > 0.001 else { return }
        save(["rate_in_hr": v, "heads": "measured"])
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

private struct SetupZone: Identifiable { let id: Int }

/// Dry / Fine / Soggy: how a zone looks to you today.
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
