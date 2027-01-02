import SwiftUI
import LawnbreakKit

struct ProgramEditor: View {
    @Environment(ControllerStore.self) private var store
    @Environment(\.dismiss) private var dismiss
    let letter: String
    @State private var draft: Program?
    @State private var saving = false
    @State private var error: String?
    @State private var confirmRun = false
    @State private var askPause = false
    @State private var pauseNote = ""
    @State private var pausing = false
    @State private var nameText = ""
    @FocusState private var editingName: Bool
    @State private var smart: SmartState?
    @State private var smartBusy = false
    @State private var smartAdding = false
    @State private var smartChoosing = false          // which of your groups, or a new one
    @State private var smartFinishing: ZoneGroup?     // a group that needs its sprinklers first
    @State private var smartError: String?
    @State private var howItWorks = false
    @State private var firstPlan: FirstPlan?
    private struct FirstPlan: Identifiable { let id = UUID(); let zones: [SmartState.Zone] }

    private var stored: Program? { store.programs.first { $0.program == letter } }
    private var original: Program? { stored?.editable }
    /// The schedule (what the controller stores) was edited. Never on a smart program: smart watering writes it, and
    /// the copy here going stale after a plan isn't an edit.
    private var dirty: Bool { !isSmart && draft != nil && draft != original }
    /// The name is part of the same edit: Save writes both, Cancel puts both back. Nothing saves by itself.
    private var newName: String { nameText.trimmingCharacters(in: .whitespaces) }
    private func isHidden(_ zone: Int) -> Bool { store.status?.zones.first { $0.zone == zone }?.isHidden ?? false }

    private var nameChanged: Bool { newName != (stored?.name ?? "") }
    private var anyChange: Bool { dirty || nameChanged }
    private var isFollower: Bool { !(stored?.follows ?? "").isEmpty }
    private var ownsDays: Bool { store.orderOwnDays.contains(letter) }
    private var isSmart: Bool { stored?.isSmart ?? false }
    private var inOrder: Bool { store.order.count > 1 && store.order.contains(letter) }

    /// Live, before saving: would this draft water at the same time as another program?
    @ViewBuilder private func clashSection(_ d: Program) -> some View {
        let others = store.programs.map { $0.program == letter ? d : $0 }
        let mine = Overlaps.find(others).filter { $0.first == letter || $0.second == letter }
        if let rules = store.rules, let issue = RuleCheck.check(others, rules: rules, order: store.order, ownDays: store.orderOwnDays).first(where: { $0.program == letter }) {
            Section {
                Label {
                    VStack(alignment: .leading, spacing: 3) {
                        Text(issue.title).font(.lbStrong)
                        Text(issue.detail).font(.lbCaption).foregroundStyle(.secondary)
                    }
                } icon: { Image(systemName: "building.columns.fill").foregroundStyle(Theme.sun) }
            }
        }
        if let c = mine.first {
            let other = c.first == letter ? c.second : c.first
            let otherName = store.programs.first { $0.program == other }?.title ?? "Program \(other)"
            Section {
                Label {
                    VStack(alignment: .leading, spacing: 3) {
                        Text(c.first == c.second ? "Its start times overlap each other" : "Overlaps \(otherName)").font(.lbStrong)
                        Text("\(Overlaps.when(c, store.programs).prefix(1).uppercased() + Overlaps.when(c, store.programs).dropFirst()), \(c.from.clockText)–\(c.until.clockText). "
                             + "The controller waters one zone at a time, so one of them would wait and run late.")
                            .font(.lbCaption).foregroundStyle(.secondary)
                    }
                } icon: { Image(systemName: "exclamationmark.triangle.fill").foregroundStyle(Theme.sun) }
            } footer: {
                if c.first != c.second { FootText("Move a start time, or set a run order in Programs.") }
            }
        }
    }

    var body: some View {
        Form {
            if let d = Binding($draft) {
                Section {
                    TextField("Name, e.g. Back lawn", text: $nameText)
                        .focused($editingName)
                        .submitLabel(.done)
                        .onSubmit { if anyChange && !saving && store.canCommand { save() } }
                        .disabled(!store.canCommand)
                } header: { Text("Name") } footer: {
                    FootText("Every phone sees it. The controller's own screen still calls it Program \(letter).")
                }
                pauseSection
                if !inOrder { smartToggle }
                if isSmart {
                    SmartProgramSections(letter: letter, s: $smart)
                }
                if !isSmart, let f = stored?.follows, !f.isEmpty {
                    let fname = store.programs.first { $0.program == f }?.title ?? "Program \(f)"
                    Section {
                        Label {
                            VStack(alignment: .leading, spacing: 2) {
                                Text("Starts when \(fname) finishes").font(.lbCardTitle)
                                Text(d.wrappedValue.startMinutes.isEmpty ? "On \(fname)'s days."
                                     : "\(d.wrappedValue.startMinutes.map(\.clockText).joined(separator: ", ")) · \(d.wrappedValue.daysSummary)")
                                    .font(.lbCaption).foregroundStyle(.secondary)
                            }
                        } icon: { Image(systemName: "arrow.turn.down.right").foregroundStyle(Theme.sproutText) }
                    } footer: {
                        FootText(ownsDays
                                 ? "Its start times come from the run order and move by themselves when \(fname)'s run times change. Its days are its own. Change the order on the Programs screen."
                                 : "Its days and start times come from the run order, and move by themselves when \(fname)'s run times change. Change the order on the Programs screen.")
                    }
                }
                if !isSmart && (!isFollower || ownsDays) {
                Section {
                    Picker("Water on", selection: d.mode) {
                        Text("Days").tag("custom")
                        Text("Odd").tag("odd")
                        Text("Even").tag("even")
                        Text("Every N").tag("cyclic")
                    }
                    .pickerStyle(.segmented)
                    .listRowSeparator(.hidden)
                    switch d.wrappedValue.mode {
                    case "custom":
                        DayPicker(days: d.days)
                    case "cyclic":
                        Stepper("Every \(d.wrappedValue.cycle_days) day\(d.wrappedValue.cycle_days == 1 ? "" : "s")",
                                value: d.cycle_days, in: 1...14)
                    default:
                        Text(d.wrappedValue.mode == "odd" ? "1st, 3rd, 5th… of each month (not the 31st)" : "2nd, 4th, 6th… of each month")
                            .font(.lbCaption).foregroundStyle(.secondary)
                    }
                } header: { Text("Days") }
                }
                if !isSmart && !isFollower {

                Section {
                    ForEach(Array(d.wrappedValue.starts.enumerated()), id: \.offset) { i, _ in
                        DatePicker("Start \(i + 1)", selection: timeBinding(d, i), displayedComponents: .hourAndMinute)
                    }
                    .onDelete { idx in d.wrappedValue.starts.remove(atOffsets: idx) }
                    if d.wrappedValue.starts.count < 6 {
                        Button {
                            let last = d.wrappedValue.startMinutes.max() ?? 360
                            d.wrappedValue.starts.append(hhmm(min(last + 60, 23 * 60 + 59)))
                        } label: { Label("Add start time", systemImage: "plus.circle.fill") }
                    }
                } header: { Text(stored?.paused != nil ? "Start times when resumed" : "Start times") } footer: {
                    FootText(stored?.paused != nil
                             ? "Kept on the module while paused; the controller has none, so nothing runs. Changes here are what it resumes with."
                             : "Each start time runs every zone below once, in zone order. Swipe to remove one.")
                }
                }
                clashSection(d.wrappedValue)

                if !isSmart {
                Section {
                    ForEach(d.run_times) { $rt in
                        // a hidden (unused) zone stays out of the way, unless this program still waters it
                        if rt.seconds > 0 || !isHidden(rt.zone) {
                            RunTimeRow(runTime: $rt, name: store.status?.zones.first { $0.zone == rt.zone }?.name)
                        }
                    }
                } header: { Text("Run times") } footer: {
                    FootText("Total \(d.wrappedValue.run_times.reduce(0) { $0 + $1.seconds }.durationText) per start, before seasonal adjust.")
                }

                Section {
                    VStack(alignment: .leading) {
                        HStack {
                            Text("Seasonal adjust")
                            Spacer()
                            Text("\(d.wrappedValue.seasonal_pct)%").monospacedDigit().foregroundStyle(.secondary)
                        }
                        Slider(value: Binding(get: { Double(d.wrappedValue.seasonal_pct) },
                                              set: { d.wrappedValue.seasonal_pct = Int($0) }),
                               in: 0...200, step: 5)
                    }
                } footer: {
                    FootText("Scales every run time: 50% halves them.")
                }
                }

                if let o = original { FleetMembershipSection(program: o) }

                Section {
                    Button { confirmRun = true } label: { Label("Run Program \(letter) now", systemImage: "play.fill") }
                        .disabled(!store.canCommand || dirty)
                } footer: {
                    if dirty { Text("Save your changes first.") }
                }
            } else {
                ProgressView()
            }
        }
        .navigationTitle(stored?.title ?? "Program \(letter)")
        .navigationBarBackButtonHidden(anyChange || editingName)
        .toolbar {
            // as soon as the name is being edited, not only once it has changed: Done (nothing changed yet) or Save
            if anyChange || editingName {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Cancel") { endEditing(); draft = original; nameText = stored?.name ?? "" }
                }
                ToolbarItem(placement: .confirmationAction) {
                    if saving { ProgressView() } else {
                        if anyChange { Button("Save") { save() }.fontWeight(.semibold).disabled(!store.canCommand) }
                        else { Button("Done") { endEditing() }.fontWeight(.semibold) }
                    }
                }
            }
        }
        .onAppear {
            if draft == nil { draft = original }
            nameText = stored?.name ?? ""
        }
        .onChange(of: stored?.name) { old, new in if nameText == (old ?? "") { nameText = new ?? "" } }   // loaded late, or renamed elsewhere
        .onChange(of: original) { _, new in if !dirty || isSmart { draft = new } }
        .alert("Couldn't save", isPresented: Binding(get: { error != nil }, set: { if !$0 { error = nil } })) {
            Button("OK", role: .cancel) {}
        } message: { Text(error ?? "") }
        .alert("Pause Program \(letter)?", isPresented: $askPause) {
            TextField("Why? e.g. leak on zone 3", text: $pauseNote)
            Button("Pause") { setPaused(true) }
            Button("Cancel", role: .cancel) {}
        } message: {
            Text("It won't run until you resume it. Its start times are kept, so nothing needs remembering.")
        }
        .task(id: isSmart) { if isSmart, smart == nil { await loadSmart() } }
        #if DEBUG
        .task {   // -debugFirstPlan YES with -debugEdit D: the look at the plan, as if just turned on (simulator)
            guard UserDefaults.standard.bool(forKey: "debugFirstPlan"), store.id.hasPrefix("sim-") else { return }
            await loadSmart()
            firstPlan = FirstPlan(zones: smart?.zones.filter { $0.program == letter } ?? [])
        }
        #endif
        .sheet(item: $firstPlan) { f in
            FirstPlanSheet(zones: f.zones, zoneName: { n in store.status?.zones.first { $0.zone == n }?.name ?? "Zone \(n)" }) {
                setSmart(["on": false])
            }
        }
        .sheet(isPresented: $howItWorks) { SmartHowItWorks() }
        .sheet(isPresented: $smartAdding) {
            SmartZoneSetup(controller: store, free: freeZones, taken: ZoneGroup.all(smart).map(\.name), state: $smart) { name in
                setSmart(["on": true, "groups": [name]])
            }
        }
        .sheet(item: $smartFinishing) { l in
            SmartZoneSetup(controller: store, free: [], taken: [], state: $smart, finishing: l) { name in setSmart(["on": true, "groups": [name]]) }
        }
        .confirmationDialog("What should it water?", isPresented: $smartChoosing, titleVisibility: .visible) {
            ForEach(unreadyGroups) { l in Button(l.name) { smartFinishing = l } }
            if !freeZones.isEmpty { Button("A new lawn or bed") { smartAdding = true } }
        } message: { Text("You can add more after.") }
        .confirmationDialog("Run Program \(letter) now?", isPresented: $confirmRun, titleVisibility: .visible) {
            Button("Run now") { store.runProgram(letter) }
        } message: {
            Text("Waters every zone in the program once, using its run times.")
        }
    }

    /// Smart watering: the module sets the program's days, times and minutes from the weather each evening.
    private var smartToggle: some View {
        Section {
            Toggle(isOn: Binding(get: { isSmart }, set: { turnSmart($0) })) {
                Label("Smart watering", systemImage: "drop.degreesign")
            }
            .disabled(smartBusy || dirty || !store.canCommand)
        } footer: {
            VStack(alignment: .leading, spacing: 4) {
                if let smartError { Text(smartError).font(.lbCaption).foregroundStyle(Theme.alert) }
                FootText(isSmart ? "Sets its days, times and minutes each evening." : "Waters by the weather, not a fixed schedule.")
                Button("How it works") { howItWorks = true }.font(.lbCaption)
            }
        }
    }

    /// Zones in no lawn or bed yet.
    private var freeZones: [Int] {
        let used = Set(ZoneGroup.all(smart).flatMap { $0.zones.map(\.zone) })
        return (store.status?.zones ?? []).filter { !$0.isHidden && !used.contains($0.zone) }.map(\.zone)
    }

    /// Groups no other smart program waters, and the ones of those that still need their sprinklers.
    private var openGroups: [ZoneGroup] {
        let owned = Set(store.programs.filter { $0.program != letter && $0.isSmart }.flatMap { $0.smart?.groups ?? [] })
        return ZoneGroup.all(smart).filter { !owned.contains($0.name) }
    }
    private var unreadyGroups: [ZoneGroup] { openGroups.filter { !$0.ready } }

    private func loadSmart() async {
        guard let api = store.api else { return }
        do { smart = try await api.smart(); smartError = nil } catch { smartError = error.localizedDescription }
    }

    /// On: with the lawns no other smart program waters, or a new one if there are none. Off: it keeps the last
    /// schedule smart watering wrote, as an ordinary program.
    private func turnSmart(_ on: Bool) {
        smartBusy = true
        Task {
            defer { smartBusy = false }
            if !on { setSmart(["on": false]); return }
            if smart == nil { await loadSmart() }
            let lawns = openGroups.filter(\.ready).map(\.name)
            if !lawns.isEmpty { setSmart(["on": true, "groups": lawns], showPlan: true) }
            else if !unreadyGroups.isEmpty { smartChoosing = true }
            else if !freeZones.isEmpty { smartAdding = true }
            else { smartError = "Every zone is in a lawn another program waters." }
        }
    }

    private func setSmart(_ fields: [String: Any], showPlan: Bool = false) {
        smartBusy = true
        Task {
            if let e = await store.setSmart(program: letter, fields) { smartError = e } else {
                smartError = nil
                await loadSmart()
                draft = original
                let watered = smart?.zones.filter { $0.program == letter } ?? []
                if showPlan, !watered.isEmpty { firstPlan = FirstPlan(zones: watered) }
            }
            smartBusy = false
        }
    }

    @ViewBuilder private var pauseSection: some View {
        if let pz = stored?.paused {
            Section {
                HStack(spacing: 12) {
                    Image(systemName: "pause.circle.fill").font(.title2).foregroundStyle(Theme.sun)
                    VStack(alignment: .leading, spacing: 2) {
                        Text("Paused since \(pz.sinceDate.formatted(.dateTime.month(.abbreviated).day()))").font(.lbCardTitle)
                        if !pz.note.isEmpty { Text(pz.note).font(.lbCaption).foregroundStyle(.secondary) }
                    }
                }
                Button {
                    setPaused(false)
                } label: {
                    if pausing { ProgressView() } else { Label("Resume", systemImage: "play.circle.fill") }
                }
                .disabled(pausing || dirty || pz.starts.isEmpty || !store.canCommand)
            } footer: {
                if pz.starts.isEmpty { FootText("It had no start times when it was paused. Add one below and save, then resume.") }
                else if dirty { FootText("Save your changes first.") }
            }
        } else {
            Section {
                Button {
                    pauseNote = ""
                    askPause = true
                } label: {
                    if pausing { ProgressView() } else { Label("Pause Program \(letter)", systemImage: "pause.circle") }
                }
                .disabled(pausing || dirty || !store.canCommand)
            } footer: {
                FootText("For a leak, a repair or a new lawn: stops it running without losing its start times.")
            }
        }
    }

    private func setPaused(_ on: Bool) {
        pausing = true
        Task {
            let e = on ? await store.pause(letter, note: pauseNote.trimmingCharacters(in: .whitespaces))
                       : await store.resume(letter)
            if let e { error = e } else { draft = original }
            pausing = false
        }
    }

    /// The schedule (to the controller) if it changed, then the name (kept on the module) if it changed.
    private func save() {
        guard let d = draft else { return }
        endEditing()
        saving = true
        Task {
            if dirty, let e = await store.save(d) { error = e; saving = false; return }
            if nameChanged, let e = await store.rename(program: letter, to: newName) { error = e; saving = false; return }
            draft = original
            nameText = stored?.name ?? ""
            saving = false
        }
    }

    private func hhmm(_ m: Int) -> String { String(format: "%02d:%02d", m / 60, m % 60) }

    private func timeBinding(_ d: Binding<Program>, _ i: Int) -> Binding<Date> {
        Binding {
            let m = i < d.wrappedValue.startMinutes.count ? d.wrappedValue.startMinutes[i] : 0
            return Calendar.current.date(bySettingHour: m / 60, minute: m % 60, second: 0, of: Date()) ?? Date()
        } set: { date in
            let c = Calendar.current.dateComponents([.hour, .minute], from: date)
            if i < d.wrappedValue.starts.count { d.wrappedValue.starts[i] = hhmm((c.hour ?? 0) * 60 + (c.minute ?? 0)) }
        }
    }
}
