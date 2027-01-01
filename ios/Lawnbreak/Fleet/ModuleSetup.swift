import Network
import NetworkExtension
import SwiftUI
import LawnbreakKit

/// Setting up a new ESP32 module from the app, over Bluetooth: the app shows the networks the module sees, sends the
/// chosen one's password sealed to the module's key, and adds the module once it turns up on the home Wi-Fi. Without
/// Bluetooth, iOS joins the module's own open "Lawnbreak-…" network for that instead (its button pressed twice). Then the dial
/// claims it. Replacing a module: the old one is backed up first, while it's still plugged in, and the new one becomes it
/// at the end. `finishing`: one already on the Wi-Fi (set up from its own page, or left halfway).
struct ModuleSetupView: View {
    @Environment(FleetStore.self) private var fleet
    @Environment(\.dismiss) private var dismiss

    var finishing: ControllerStore?
    var picked: BluetoothSetup.Nearby?      // already found over Bluetooth, by `bluetooth`
    var closeAll: (() -> Void)?      // pushed inside Add controller: Done closes that too
    enum Step { case kind, saving, start, joining, networks, sending, finding, claim, restoring, name, done }
    @State private var step: Step?
    @State private var moving: ModuleBackup?       // the module this one replaces
    @State private var target: ControllerStore?    // the new one, once it's on the home Wi-Fi
    @State private var claiming = false
    @State private var became: String?             // restored: whose place it took
    @State private var newName = ""
    @State private var choosing = false           // a backup file, and what was picked
    @State private var file: Data?
    enum Asking { case file, wifi, otherWifi }
    @State private var asking: Asking?            // which password pop-up is up
    @State private var fileNote = ""
    @State private var info: ModuleInfo?
    @State private var networks: [WifiNetwork] = []
    @State private var chosen: WifiNetwork?
    @State private var other = ""
    @State private var password = ""
    @State private var message: String?
    @State private var problem: String?

    /// The module on its own network; -debugSetupBase http://localhost:8199 tries the screens against a simulator
    /// (LB_SIM_WIFI=1) without joining anything.
    private var base: URL {
        URL(string: UserDefaults.standard.string(forKey: "debugSetupBase") ?? "http://192.168.4.1")!
    }
    private var debugging: Bool { UserDefaults.standard.string(forKey: "debugSetupBase") != nil }
    @State var bluetooth = BluetoothSetup()
    @State private var overBluetooth = false
    private var api: SetupLink { overBluetooth ? bluetooth : ModuleAPI(base: base) }
    private var ssid: String { chosen?.ssid ?? other.trimmingCharacters(in: .whitespaces) }

    var body: some View {
        Form {
            switch step {
            case nil: EmptyView()
            case .kind: kindSection
            case .saving: Section { HStack { ProgressView(); Text(message ?? "").padding(.leading, 8) } }
            case .start: startSection
            case .joining: Section { HStack { ProgressView(); Text(overBluetooth ? "Connecting…" : "Joining its network…").padding(.leading, 8) } }
            case .networks: networksSection
            case .claim: claimSection
            case .restoring: restoringSection
            case .name: nameSection
            case .sending, .finding, .done: progressSection
            }
            if let problem { Section { Text(problem).foregroundStyle(Theme.alert) } }
        }
        .navigationTitle(finishing == nil ? "New module" : "Finish setup")
        .navigationBarTitleDisplayMode(.inline)
        .toolbar { if closeAll == nil { ToolbarItem(placement: .cancellationAction) { Button("Close") { close() } } } }
        .interactiveDismissDisabled(step == .saving || (step == .restoring && problem == nil))
        .fileImporter(isPresented: $choosing, allowedContentTypes: [.json]) { r in
            do {
                file = try ModuleMove.read(r.get())
                problem = nil
                askForFile("The one you chose when you saved it.")
            } catch { problem = error.localizedDescription }
        }
        .alert("Backup password", isPresented: asks(.file)) {
            SecureField("Password", text: $password)
            Button("Cancel", role: .cancel) { file = nil; password = "" }
            Button("Open") { Task { await openFile() } }
        } message: { Text(fileNote) }
        .alert(chosen?.ssid ?? "", isPresented: asks(.wifi)) {
            SecureField("Password", text: $password)
            Button("Cancel", role: .cancel) { password = "" }
            Button("Join") { send() }
        } message: { Text("This network's password.") }
        .alert("Another network", isPresented: asks(.otherWifi)) {
            TextField("Its name", text: $other).textInputAutocapitalization(.never).autocorrectionDisabled()
            SecureField("Password, if it has one", text: $password)
            Button("Cancel", role: .cancel) { password = "" }
            Button("Join") { send() }
        }
        .sheet(isPresented: $claiming, onDismiss: { if target?.myGrant?.role == "owner" { claimed() } }) {
            if let target { ClaimSheet(controller: target, closesWhenClaimed: true) }
        }
        .onDisappear {
            leaveSetupNetwork()
            bluetooth.stop()
            if let board = target?.id, let became { ModuleMove.tidy(fleet, board: board, became: became) }   // however it was closed
        }
        .task { await begin() }
    }

    // MARK: steps

    /// Modules this one could take over from.
    private var replaceable: [ControllerStore] {
        fleet.controllers.filter { $0.id != finishing?.id && !Demo.contains($0.id) && $0.myGrant?.role == "owner" && ($0.takesUpdates || $0.moduleURL?.port == nil) }
    }

    /// Nothing here to replace: straight to plugging it in, with the backup file as an aside.
    private var noChoice: Bool { replaceable.isEmpty && finishing == nil }

    private var kindSection: some View {
        Section {
            Button { onward() } label: { Label("It's for a new controller", systemImage: "plus") }
            ForEach(replaceable, id: \.id) { c in
                Button { Task { await save(c) } } label: { Label("It replaces \(fleet.label(c.name, c.id))", systemImage: "arrow.triangle.swap") }
            }
            backupButton
        } header: { Text("What's this module for?") } footer: {
            if !replaceable.isEmpty { FootText("Replacing keeps every phone, setting and photo. Leave the old one in for now.") }
        }
    }

    private var backupButton: some View {
        Button { choosing = true } label: { Label("I have a backup file", systemImage: "doc") }
    }

    private var claimSection: some View {
        Section {
            if let moving, finishing != nil { Label("Unplug \(moving.name)'s old module, if you haven't.", systemImage: "powerplug") }
            Label("Go to the controller: turning its dial proves it's yours.", systemImage: "dial.low")
            Button("Claim it") { claiming = true }
                .sproutButton()
        } header: { Text("Make it yours") } footer: { FootText("Watering isn't affected.") }
    }

    private var restoringSection: some View {
        Section {
            if problem == nil { HStack { ProgressView(); Text(message ?? "").padding(.leading, 8) } }
            else { Button("Try again") { Task { await restore() } } }
        }
    }

    private var nameSection: some View {
        Section {
            TextField("Home", text: $newName).submitLabel(.done).onSubmit { Task { await rename() } }
            Button("Save") { Task { await rename() } }.disabled(newName.trimmingCharacters(in: .whitespaces).isEmpty)
            Button("Skip") { finish("It's set up, and it's yours.") }
        } header: { Text("Name this controller") }
    }

    private var startSection: some View {
        Group {
            if let moving {
                Section {
                    LabeledContent("Restoring") {
                        Text("\(moving.name), \(Date(timeIntervalSince1970: TimeInterval(moving.at)).formatted(.dateTime.month(.abbreviated).day().hour().minute()))")
                    }
                    Button("Start over") { ModuleMove.forget(); self.moving = nil; step = noChoice ? .start : .kind }
                }
            }
            Section {
                Label(moving.map { "Unplug \($0.name)'s old module and plug the new one in its place." }
                      ?? "Plug the module into the controller's accessory port, where a Wi-Fi module goes.", systemImage: "1.circle")
                Label("Wait for its light to blink slowly.", systemImage: "2.circle")
                ForEach(bluetooth.nearby) { n in
                    Button { Task { await connect(n) } } label: { Label("Set up \(n.name)", systemImage: "wave.3.right") }
                        .sproutButton()
                }
                if bluetooth.nearby.isEmpty {
                    switch bluetooth.radio {
                    case .starting, .on: HStack { ProgressView(); Text("Looking for it…").padding(.leading, 8) }
                    case .off: Label("Turn Bluetooth on to find it.", systemImage: "exclamationmark.triangle").foregroundStyle(Theme.sun)
                    case .refused:
                        Label("Lawnbreak isn't allowed to use Bluetooth.", systemImage: "exclamationmark.triangle").foregroundStyle(Theme.sun)
                        if let url = URL(string: UIApplication.openSettingsURLString) { Link("Open Settings", destination: url) }
                    }
                }
                if moving == nil, noChoice { backupButton }
            }
            Section {
                Button { Task { await joinModule() } } label: { Label("Use its own Wi-Fi", systemImage: "wifi") }
            } header: { Text("Not finding it?") } footer: {
                FootText("Press the module's button twice, quickly. Its light gives two quick pulses, then tap here.")
            }
        }
        .task {
            if !debugging { bluetooth.start() }
            #if DEBUG
            switch UserDefaults.standard.string(forKey: "debugAsk") {   // screenshots of the pop-ups
            case "file": askForFile("The one you chose when you saved it.")
            case "wifi":
                networks = (try? await api.wifiScan()) ?? []
                chosen = networks.first { $0.secure }
                step = .networks
                try? await Task.sleep(for: .seconds(1))
                asking = .wifi
            default: break
            }
            #endif
        }
    }

    private var networksSection: some View {
        Section {
            ForEach(networks) { n in
                Button {
                    chosen = n; other = ""; password = ""
                    if n.secure { asking = .wifi } else { send() }
                } label: {
                    HStack {
                        Text(n.ssid).foregroundStyle(.primary)
                        Spacer()
                        if n.secure { Image(systemName: "lock.fill").font(.caption).foregroundStyle(.secondary) }
                        Image(systemName: n.rssi > -72 ? "wifi" : "wifi.exclamationmark")
                            .foregroundStyle(n.rssi > -72 ? Color.secondary : Theme.alert)
                    }
                }
            }
            Button("Another network…") { chosen = nil; other = ""; password = ""; asking = .otherWifi }
        } header: { Text("Choose your Wi-Fi") } footer: {
            FootText("These are the ones the module can see from where it is.")
        }
    }

    private func asks(_ a: Asking) -> Binding<Bool> { Binding(get: { asking == a }, set: { if !$0, asking == a { asking = nil } }) }

    /// After a moment: the file picker, or the last pop-up, has to be gone before another can come up.
    private func askForFile(_ note: String) {
        password = ""
        fileNote = note
        Task { try? await Task.sleep(for: .milliseconds(600)); asking = .file }
    }

    private var progressSection: some View {
        Section {
            HStack(alignment: .top, spacing: 10) {
                if step != .done { ProgressView() } else { Image(systemName: "checkmark.circle.fill").foregroundStyle(Theme.sproutText) }
                Text(message ?? "").fixedSize(horizontal: false, vertical: true)
            }
            if step == .done { Button("Done") { close() }.fontWeight(.semibold) }
        }
    }

    // MARK: work

    private func begin() async {
        guard step == nil else { return }
        target = finishing
        moving = ModuleMove.pending
        step = moving == nil && (!noChoice || picked != nil) ? .kind : finishing == nil ? .start : .claim
        #if DEBUG
        // -debugSetupAuto YES [-debugSetupReplace ID]: goes through it all against simulators, dial aside
        guard UserDefaults.standard.bool(forKey: "debugSetupAuto"), debugging || finishing?.id.hasPrefix("sim-") == true else { return }
        if let id = UserDefaults.standard.string(forKey: "debugSetupReplace"), id.hasPrefix("sim-"), moving == nil {
            for _ in 0..<20 where fleet.stores[id]?.myGrant == nil { try? await Task.sleep(for: .seconds(1)) }
            if let c = fleet.stores[id] { await save(c) }
        }
        // -debugSetupFile PATH: a backup file, with password "test-password"; a wrong one first
        if let p = UserDefaults.standard.string(forKey: "debugSetupFile"), moving == nil {
            try? await Task.sleep(for: .seconds(3))
            file = try? Data(contentsOf: URL(fileURLWithPath: p))
            password = "wrong-password"; await openFile()
            try? await Task.sleep(for: .seconds(4))
            password = "test-password"; await openFile()
        }
        if step == .kind { try? await Task.sleep(for: .seconds(6)); step = finishing == nil ? .start : .claim }
        if step == .start { try? await Task.sleep(for: .seconds(4)); await joinModule() }
        if step == .networks { password = "right-password"; send() }
        if step == .claim { claiming = true }
        #endif
    }

    /// The old module's backup, taken while it's still on.
    private func save(_ c: ControllerStore) async {
        problem = nil
        message = "Saving everything from \(c.name)…"
        step = .saving
        do {
            guard let base = ModuleMove.direct(c), let i = try? await base.info(), i.id == c.id else {
                throw SetupError("\(c.name)'s old module isn't answering on this Wi-Fi. Plug it back in, or use a backup file.")
            }
            guard i.supports("backup") else { throw SetupError("Update \(c.name)'s firmware first, in Settings.") }
            let b = try await base.backup()
            try ModuleMove.keep(b)
            moving = b
            step = finishing == nil ? .start : .claim
        } catch {
            step = .kind
            problem = (error as? SetupError)?.text ?? error.localizedDescription
        }
    }

    private func openFile() async {
        guard let file else { return }
        let pw = password, before = step
        password = ""   // the Wi-Fi's is typed in the same place later
        problem = nil
        message = "Opening the backup…"
        step = .saving
        do {
            let b = try await Task.detached { try ModuleBackup(file: file, password: pw) }.value
            try ModuleMove.keep(b)
            moving = b
            self.file = nil
            onward()
        } catch ModuleBackup.Failure.password {
            step = before
            askForFile("That password doesn't open it. Try again.")
        } catch {
            step = before
            problem = error.localizedDescription
        }
    }

    private func claimed() {
        problem = nil
        if moving != nil { Task { await restore() } }
        else if target?.name == "Lawnbreak" { step = .name }
        else { finish("It's set up, and it's yours.") }
    }

    private func restore() async {
        guard let b = moving, let target else { return }
        problem = nil
        step = .restoring
        do {
            let lost = try await ModuleMove.restore(b, on: target, fleet: fleet) { message = $0 }
            ModuleMove.forget()
            moving = nil
            finish(lost == 0 ? "This is \(b.name) now. Keep the old module unplugged." : "This is \(b.name) now, but \(lost) of \(b.photos.count) photos didn't copy.")
            became = b.id
        } catch {
            problem = error.localizedDescription
            #if DEBUG
            if UserDefaults.standard.bool(forKey: "debugSetupAuto"), target.id.hasPrefix("sim-") { try? await Task.sleep(for: .seconds(5)); await restore() }
            #endif
        }
    }

    private func rename() async {
        let n = newName.trimmingCharacters(in: .whitespaces)
        guard let id = target?.id, !n.isEmpty else { return }
        if let e = await fleet.rename(id, to: n) { problem = e } else { problem = nil; finish("\(n) is set up, and it's yours.") }
    }

    private func finish(_ text: String) { message = text; step = .done }

    /// Switching to it, and dropping the board's own entry, come last: this screen may be sitting on another controller's.
    private func close() {
        if let closeAll { closeAll() } else { dismiss() }
        if became == nil, let board = target?.id { fleet.selectedID = board }
    }

    private func joinModule() async {
        problem = nil
        step = .joining
        overBluetooth = false
        let hello = debugging ? nil : Task { await sayHello() }   // until the module has answered
        defer { hello?.cancel() }
        if !debugging {
            let cfg = NEHotspotConfiguration(ssidPrefix: "Lawnbreak-")
            cfg.joinOnce = true
            do { try await NEHotspotConfigurationManager.shared.apply(cfg) } catch {
                let code = (error as NSError).code
                if code != NEHotspotConfigurationError.alreadyAssociated.rawValue {
                    step = .start
                    problem = code == NEHotspotConfigurationError.userDenied.rawValue ? "iPhone didn't join it." :
                        "Couldn't find its Wi-Fi. Press the module's button twice, quickly, then try again."
                    return
                }
            }
        }
        // the network can take a few seconds to carry traffic after joining
        for _ in 0..<15 {
            if let i = try? await api.info() { info = i; break }
            try? await Task.sleep(for: .seconds(1))
        }
        guard let info, info.box != nil else { step = .start; problem = "Joined, but the module didn't answer. Try again in a moment."; return }
        networks = (try? await api.wifiScan()) ?? []
        chosen = networks.first
        step = .networks
    }

    /// Past the first question: to the module that was picked, or to plugging one in.
    private func onward() {
        problem = nil
        if finishing != nil { step = .claim } else if let picked { Task { await connect(picked) } } else { step = .start }
    }

    private func connect(_ n: BluetoothSetup.Nearby) async {
        problem = nil
        overBluetooth = true
        step = .joining
        do {
            try await bluetooth.connect(n)
            info = try await bluetooth.info()
            networks = try await bluetooth.wifiScan()
            chosen = networks.first
            step = .networks
        } catch {
            problem = error.localizedDescription
            step = .start
        }
    }

    /// Tell the module the app is here, from the very moment this iPhone is on its network. iOS checks a new network for
    /// internet and opens the module's web page on top of the app, unless the module knows (firmware/core/api_wifi.cpp).
    private func sayHello() async {
        while !Task.isCancelled {
            await Self.hello()
            try? await Task.sleep(for: .milliseconds(200))
        }
    }

    /// Over Wi-Fi by name: until iOS has finished that check, ordinary requests go out over cellular.
    private static func hello() async {
        let p = NWParameters.tcp
        p.requiredInterfaceType = .wifi
        let c = NWConnection(host: "192.168.4.1", port: 80, using: p)
        c.start(queue: .global())
        c.send(content: Data("POST /api/wifi/app HTTP/1.1\r\nHost: 192.168.4.1\r\nContent-Length: 0\r\n\r\n".utf8), completion: .idempotent)
        try? await Task.sleep(for: .milliseconds(600))
        c.cancel()
    }

    private func send() {
        guard let box = info?.box, !ssid.isEmpty else { return }
        endEditing()
        problem = nil
        step = .sending
        message = "Sending the password to \(info?.name ?? "the module")…"
        Task {
            do {
                // this phone's time zone, so the module keeps the controller's clock in local time (it won't touch the
                // clock without one); skipped quietly if the module doesn't know it
                try? await api.setZone(TimeZone.current.identifier)
                _ = try await api.joinWifi(ssid: ssid, password: password, box: box)
                message = "\(info?.name ?? "The module") is joining \(ssid)…"
                // over Bluetooth it says how it went; losing it there means nothing either way
                var sure = !overBluetooth
                // the module answers on its own network for as long as this phone stays on it
                // (if this phone loses it, it most likely joined and moved: go and look for it at home)
                for _ in 0..<20 {
                    try? await Task.sleep(for: .seconds(2))
                    guard let w = try? await api.wifi() else { break }
                    if let n = w.note, !n.hasPrefix("Joining") {
                        if w.joined != true || w.ssid != ssid { throw SetupError(n) }   // still on its own network, and why
                        sure = true
                        break
                    }
                }
                try? await api.wifiDone()   // its setup network can go now
                await findAtHome(sure: sure)
            } catch {
                step = .networks
                problem = (error as? SetupError)?.text ?? error.localizedDescription
            }
        }
    }

    private func findAtHome(sure: Bool) async {
        step = .finding
        message = !sure ? "Lost touch with it. Checking \(ssid)…" : overBluetooth ? "It's on \(ssid). Finding it there…" : "It's on \(ssid). Bringing iPhone back to your Wi-Fi and finding it there…"
        bluetooth.stop()
        leaveSetupNetwork()
        guard let id = info?.id else { return }
        if debugging { fleet.add(.init(id: id, name: info?.name ?? id, url: base, box: info?.box, relay: info?.relay)) }
        for _ in 0..<45 {   // Bonjour, once iPhone is back on the home network
            if fleet.record(id) != nil { break }
            if let f = fleet.found.first(where: { $0.id == id }) { fleet.add(f); break }
            try? await Task.sleep(for: .seconds(1))
        }
        if fleet.record(id) != nil {
            target = fleet.stores[id]
            for _ in 0..<10 where target?.access == .unknown { try? await Task.sleep(for: .seconds(1)) }
            if target?.access == .unclaimed { step = .claim; claiming = true }
            else if target?.myGrant?.role == "owner" { claimed() }
            else { finish("It's on \(ssid) and added.") }
        } else if !sure {
            problem = "It didn't get on \(ssid). Try again."
            step = .start
            bluetooth.start()
        } else {
            step = .done
            message = "It joined \(ssid), but this iPhone hasn't found it there yet. Make sure iPhone is on \(ssid): it'll show in Fleet, where you can finish setting it up."
        }
    }

    /// joinOnce already drops it when the app goes to the background; this lets iPhone go home straight away
    private func leaveSetupNetwork() {
        guard !debugging, !overBluetooth, info != nil else { return }
        NEHotspotConfigurationManager.shared.getConfiguredSSIDs { ssids in
            for s in ssids where s.hasPrefix("Lawnbreak-") { NEHotspotConfigurationManager.shared.removeConfiguration(forSSID: s) }
        }
    }

    private struct SetupError: Error { let text: String; init(_ t: String) { text = t } }
}
