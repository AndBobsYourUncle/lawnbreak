import SwiftUI
import LawnbreakKit

struct SettingsView: View {
    @Environment(FleetStore.self) private var fleet
    @State private var adding = UserDefaults.standard.string(forKey: "debugSetupBase") != nil || UserDefaults.standard.bool(forKey: "debugAdding")   // -debugSetupBase: the module setup screens
    @State private var sheet: SettingsSheet?
    @State private var showAbout = UserDefaults.standard.bool(forKey: "debugAbout")   // -debugAbout YES (screenshots)
    @State private var showPeople = false   // -debugPeople YES opens it (screenshots)
    @State private var showWebPage = false  // -debugWebPage YES opens it (screenshots)
    @State private var showBackup = false
    @State private var showLockScreen = UserDefaults.standard.bool(forKey: "debugLockScreen")   // -debugLockScreen YES (screenshots)
    @State private var showWeather = UserDefaults.standard.bool(forKey: "debugWeather")         // -debugWeather YES (screenshots)
    @State private var showHA = UserDefaults.standard.bool(forKey: "debugHomeAssistant")        // -debugHomeAssistant YES (screenshots)
    var visit = 0   // goes up each time the Settings tab is left

    var body: some View {
        NavigationStack {
            Form {
                if let c = fleet.selected, let r = fleet.record(c.id) {
                    ControllerSettings(controller: c, record: r).id("\(c.id)/\(visit)")   // new on each visit: a finished update card goes
                } else {
                    Section { Text("No controller yet. Lawnbreak looks for them on this network.").foregroundStyle(.secondary) }
                }
                Section {
                    Button { adding = true } label: { Label("Add a controller", systemImage: "plus.circle.fill") }
                } header: { Text("Fleet") } footer: {
                    FootText("\(fleet.records.count) controller\(fleet.records.count == 1 ? "" : "s") on \(Device.this). Sites and groups are this phone's way of organizing them, used by bulk actions.")
                }
                Section {
                    NavigationLink { LockScreenSettings() } label: { Label("Lock Screen", systemImage: "lock.iphone") }
                } header: { Text(Device.This) }
                Section {
                    NavigationLink { AboutView() } label: {
                        HStack(spacing: 12) {
                            LawnbreakMark(scheme: .dark)
                                .frame(width: 30, height: 30)
                                .background(Theme.night, in: RoundedRectangle(cornerRadius: 7, style: .continuous))
                            Text("About Lawnbreak")
                        }
                    }
                }
                Section {} footer: {
                    VStack(spacing: 8) {
                        LawnbreakLockup(size: 26)
                        Text("Your sprinklers, off the leash.").font(.lbCaption)
                        Text("Version \(Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "")")
                            .font(.lbData)
                    }
                    .foregroundStyle(.secondary)
                    .frame(maxWidth: .infinity)
                    .padding(.bottom, 32)   // the list's own section gap above, about the same below
                }
            }
            .navigationDestination(isPresented: $showLockScreen) { LockScreenSettings() }
            .navigationDestination(isPresented: $showWeather) { if let c = fleet.selected { WeatherView(controller: c) } }
            .navigationDestination(isPresented: $showHA) { if let c = fleet.selected { HomeAssistantView(controller: c) } }
            .navigationTitle("Settings")
            // all of it now, not as each section scrolls in; again once it's connected
            .task(id: "\(fleet.selected?.id ?? "") \(fleet.selected?.link == .live) \(visit)") { await fleet.selected?.loadSettings() }
            .toolbar { ControllerSwitcher() }
            .sheet(isPresented: $adding) { AddControllerSheet() }
            .sheet(item: $sheet) { s in
                switch s {
                case .claim(let c, let mode): ClaimSheet(controller: c, mode: mode)
                case .relaySetup(let c): RelaySetupSheet(controller: c)
                case .relayHelp: RelayHelp()
                }
            }
            #if DEBUG
            .task {   // -debugOpenClaim YES|unclaim|relay|relayHelp: open that sheet as soon as access is known (sims only; the first-launch race)
                guard UserDefaults.standard.string(forKey: "debugOpenClaim") != nil, let c = fleet.selected, c.id.hasPrefix("sim-") else { return }
                while c.access == .unknown { try? await Task.sleep(for: .milliseconds(50)) }
                switch UserDefaults.standard.string(forKey: "debugOpenClaim") {
                case "unclaim": sheet = .claim(c, .unclaim)
                case "relay": sheet = .relaySetup(c)
                case "relayHelp": sheet = .relayHelp
                default: sheet = .claim(c, .claim)
                }
            }
            #endif
            .environment(\.openSheet) { sheet = $0 }
            .navigationDestination(isPresented: $showAbout) { AboutView() }
            .navigationDestination(isPresented: $showPeople) { if let c = fleet.selected { PeopleView(controller: c) } }
            .navigationDestination(isPresented: $showWebPage) { if let c = fleet.selected { WebPageView(controller: c) } }
            #if DEBUG
            .navigationDestination(isPresented: $showBackup) { if let c = fleet.selected { BackupView(controller: c) } }
            #endif
            .task {
                if UserDefaults.standard.bool(forKey: "debugPeople") { try? await Task.sleep(for: .seconds(2)); showPeople = true }
                if UserDefaults.standard.bool(forKey: "debugBackup") { try? await Task.sleep(for: .seconds(5)); showBackup = true }
                if UserDefaults.standard.bool(forKey: "debugWebPage") { try? await Task.sleep(for: .seconds(8)); showWebPage = true }
            }
        }
    }
}

private struct ControllerSettings: View {
    @Environment(FleetStore.self) private var fleet
    let controller: ControllerStore
    let record: FleetStore.Record
    @State private var name = ""
    @State private var site = ""
    @State private var groups = ""
    @State private var error: String?
    @State private var confirmRemove = false
    @State private var updateOnTop = false   // an update was waiting: its section sits at the top
    @State private var addingDemo = false
    private enum Field { case name, site, groups }
    @FocusState private var field: Field?

    var body: some View {
        if updateOnTop && !Demo.contains(controller.id) && controller.takesUpdates {
            ModuleUpdateSection(controller: controller, prominent: true)
        }
        Section {   // no Save button here: Done, or tapping away, saves the field
            TextField("Name", text: $name).focused($field, equals: .name).submitLabel(.done)
            TextField("Site, e.g. Smith residence", text: $site).focused($field, equals: .site).submitLabel(.done)
            TextField("Groups, e.g. north route, tuesdays", text: $groups).focused($field, equals: .groups).submitLabel(.done)
                .textInputAutocapitalization(.never)
        } header: { Text("This controller") } footer: {
            if let error { FootText(error).foregroundStyle(Theme.alert) }
            else { FootText("The name is stored on the controller, so every phone sees it. Separate groups with commas.") }
        }
        .onAppear {   // on the first section: a Form is lazy, so a later section's onAppear may never run
            name = controller.name
            site = record.site
            groups = record.groups.joined(separator: ", ")
        }
        .onChange(of: controller.name) { old, new in if name.isEmpty || name == old { name = new } }
        .onChange(of: field) { old, _ in if let old { commit(old) } }   // Done or tapping away both end up here
        // once an update is waiting it stays on top until this screen goes, so "Updated to …" shows where it was tapped
        .onChange(of: controller.updateOffered, initial: true) { _, offered in if offered { updateOnTop = true } }
        let demo = Demo.contains(controller.id)
        Section {
            NavigationLink { WeatherView(controller: controller) } label: { Label("Weather skip", systemImage: "cloud.sun.rain") }
            NavigationLink { RulesView(controller: controller) } label: { Label("Watering rules", systemImage: "building.columns") }
            if !demo { NavigationLink { CalendarView(controller: controller) } label: { Label("Calendar", systemImage: "calendar") } }
            if !demo, controller.myGrant == nil || controller.myGrant?.role == "owner" {
                NavigationLink { HomeAssistantView(controller: controller) } label: { Label("Home Assistant", systemImage: "house") }
            }
        } header: { Text("Smart watering") }
        if demo {
            if !Demo.ids.allSatisfy({ fleet.record($0) != nil }) {
                Section {
                    Button { addingDemo = true; Task { error = await Demo.add(to: fleet, all: true); addingDemo = false } } label: {
                        if addingDemo { ProgressView() } else { Label("Add more demo properties", systemImage: "building.2") }
                    }
                    .disabled(addingDemo)
                } footer: { FootText("See several controllers side by side.") }
            }
            // the demo runs inside the app: nothing outside it can reach it, and it reaches nothing outside
            Section {
                ForEach([("Calendar", "calendar"), ("Home Assistant", "house"), ("Alerts", "bell"),
                         ("People and invites", "person.2"), ("Web page", "globe"), ("Remote access", "antenna.radiowaves.left.and.right")], id: \.0) { t, i in
                    Label(t, systemImage: i).foregroundStyle(.secondary)
                }
            } header: { Text("With a real module") } footer: {
                FootText("These need a Lawnbreak module on your controller: they reach the internet, or let other phones and apps in. The demo runs inside this app, so they're off here.")
            }
        } else {
            AlertsSection(controller: controller)
            AccessSection(controller: controller)
            RemoteAccessSection(controller: controller)
            if controller.shownModuleVersion != nil && !updateOnTop { ModuleUpdateSection(controller: controller) }
        }
        Section("Connection") {
            LabeledContent("Status") { LinkPill(controller: controller) }
            LabeledContent("Address", value: controller.viaRelay ? "Via relay" : (controller.moduleURL?.host() ?? "Searching…"))
            LabeledContent("ID") { Text(controller.id).font(.lbData).foregroundStyle(.secondary) }
            if !demo, controller.myGrant == nil || controller.myGrant?.role == "owner" {
                NavigationLink { BackupView(controller: controller) } label: { Label("Backup and move", systemImage: "arrow.right.arrow.left") }
            }
        }
        ControllerFacts(controller: controller)
        Section {
            Button("Re-read programs from the controller") { Task { await controller.refreshPrograms() } }
            Button("Remove from \(Device.this)", role: .destructive) { confirmRemove = true }
        } footer: {
            FootText(demo ? "Removing it forgets its settings, so the next demo starts fresh." : "Re-read after editing a program at the controller. Removing it here doesn't stop the watering.")
        }
        .confirmationDialog("Remove \(controller.name) from \(Device.this)?", isPresented: $confirmRemove, titleVisibility: .visible) {
            Button("Remove", role: .destructive) { fleet.remove(controller.id) }
            if demo, fleet.records.filter({ Demo.contains($0.id) }).count > 1 {
                Button("Remove the whole demo", role: .destructive) { Demo.remove(from: fleet) }
            }
        } message: {
            Text(demo ? "Its settings are forgotten." : "Its schedules keep running. It shows up again under Found if it's on this network.")
        }

    }

    private func commit(_ f: Field) {
        switch f {
        case .name:
            let n = name.trimmingCharacters(in: .whitespaces)
            if n.isEmpty { name = controller.name }
            else if n != controller.name { error = nil; Task { error = await fleet.rename(controller.id, to: n) } }
        case .site: if site != record.site { fleet.setSite(controller.id, site) }
        case .groups:
            let g = groups.split(separator: ",").map { $0.trimmingCharacters(in: .whitespaces) }.filter { !$0.isEmpty }
            if g != record.groups { fleet.setGroups(controller.id, g) }
        }
    }
}

/// These two read the status, which ticks while a zone waters, so they're apart from the rest of Settings.
private struct LinkPill: View {
    let controller: ControllerStore
    var body: some View { StatusPill(text: statusText, color: statusColor) }

    private var statusText: String {
        switch controller.health {
        case .offline: return "Offline"
        case .connecting: return "Connecting"
        case .noController: return "No controller"
        default: return "Connected"
        }
    }

    private var statusColor: Color {
        switch controller.health {
        case .offline, .noController: return Theme.alert
        case .connecting: return .secondary
        default: return Theme.sproutText
        }
    }
}

private struct ControllerFacts: View {
    let controller: ControllerStore
    var body: some View {
        let s = controller.status   // every row is there from the start, so the page doesn't move as they fill in
        Section("Controller") {
            LabeledContent("Model", value: "ESP-Me3")
            LabeledContent("Firmware", value: s?.firmware ?? "…")
            ClockRows(controller: controller)
            LabeledContent("Dial", value: s.map { $0.dialOff ? "OFF" : "AUTO" } ?? "…")
            LabeledContent("Zones", value: s.map { "\($0.zones.count)" } ?? "…")
        }
    }
}

/// Just the ticking time, so that it's all that redraws each second.
private struct ClockText: View {
    let controller: ControllerStore
    var body: some View { Text(controller.clock).monospacedDigit() }
}

/// The controller's clock, how far off it is, and (for managers) keeping it right: the module sets it when it's
/// 90 s or more off (firmware/core/api_clock.cpp). Older modules have no /api/clock: just the time.
struct ClockRows: View {
    let controller: ControllerStore
    private var state: ModuleAPI.ClockState? { controller.clockState }
    /// Not read yet: the same rows, waiting, so nothing below moves.
    private var manages: Bool { controller.access == .unknown ? ["owner", "manager", "unclaimed"].contains(controller.lastAccess) : controller.may("manager") }

    var body: some View {
        LabeledContent("Clock") {
            VStack(alignment: .trailing, spacing: 2) {
                if controller.status == nil { Text("…") } else { ClockText(controller: controller) }
                if state?.drift_s == nil { Text("Checking…").font(.lbCaption).foregroundStyle(.secondary) }
                if let d = state?.drift_s { Text(Self.drift(d)).font(.lbCaption).foregroundStyle(abs(d) < 90 ? Theme.sproutText : Theme.sun) }
            }
        }
        if let st = state, st.tz != nil {
            let zone = (st.tz ?? "").isEmpty ? "The module's own" + (st.zone_now.map { " (\($0))" } ?? "") : TimeZonePicker.title(st.tz!)
            if controller.may("manager") {
                NavigationLink {
                    TimeZonePicker(current: st.tz ?? "") { tz in
                        Task { if let n = try? await controller.api?.setClock(tz: tz) { controller.take(clock: n) } }
                    }
                } label: { LabeledContent("Time zone", value: zone) }
            } else {
                LabeledContent("Time zone", value: zone)
            }
        }
        if state == nil { LabeledContent("Time zone", value: "…") }
        if manages {
            Toggle("Keep the clock right", isOn: Binding(get: { state?.sync ?? true }, set: { on in
                Task { if let n = try? await controller.api?.setClock(sync: on) { controller.take(clock: n) } }
            }))
            .disabled(state == nil)
        }
    }

    static func drift(_ d: Int) -> String {
        let a = abs(d)
        if a < 90 { return "On time" }
        let n = a < 5400 ? "\((a + 30) / 60) min" : a < 172800 ? "\((a + 1800) / 3600) h" : "\((a + 43200) / 86400) days"
        return n + (d > 0 ? " slow" : " fast")
    }
}

/// Choosing the controller's time zone: this phone's at the top, then every zone, searchable by city.
struct TimeZonePicker: View {
    let current: String
    let choose: (String) -> Void
    @Environment(\.dismiss) private var dismiss
    @State private var search = ""

    static func title(_ id: String) -> String {
        let city = id.split(separator: "/").last.map { $0.replacingOccurrences(of: "_", with: " ") } ?? id
        let abbr = TimeZone(identifier: id)?.abbreviation() ?? ""
        return abbr.isEmpty ? city : "\(city) (\(abbr))"
    }

    private var zones: [String] {
        let all = TimeZone.knownTimeZoneIdentifiers.filter { $0.contains("/") && !$0.hasPrefix("Etc/") }
        guard !search.isEmpty else { return all }
        return all.filter { $0.replacingOccurrences(of: "_", with: " ").localizedCaseInsensitiveContains(search) }
    }

    var body: some View {
        List {
            if search.isEmpty {
                Section {
                    row(TimeZone.current.identifier, label: Device.This + "'s: " + Self.title(TimeZone.current.identifier))
                }
            }
            Section {
                ForEach(zones, id: \.self) { row($0, label: $0.replacingOccurrences(of: "_", with: " ")) }
            }
        }
        .searchable(text: $search, prompt: "City")
        .navigationTitle("Time zone")
        .navigationBarTitleDisplayMode(.inline)
    }

    private func row(_ id: String, label: String) -> some View {
        Button {
            choose(id)
            dismiss()
        } label: {
            HStack {
                Text(label).foregroundStyle(.primary)
                Spacer()
                if id == current { Image(systemName: "checkmark").foregroundStyle(Theme.sproutText) }
            }
        }
    }
}
