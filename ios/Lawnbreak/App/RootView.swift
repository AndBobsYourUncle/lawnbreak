import SwiftUI
import LawnbreakKit

struct RootView: View {
    @Environment(FleetStore.self) private var fleet
    // Debug builds accept launch arguments for screenshots: -debugTab 2 opens Programs, -debugEdit A an editor.
    // Starts on Today: selecting the Fleet tab while it's hidden is a crash, so Fleet is chosen in onAppear once
    // we know it's shown.
    @State private var tab = 1
    @State private var settingsVisit = 0   // counts leaving Settings: a finished module update card goes then
    private let debugTab = UserDefaults.standard.object(forKey: "debugTab") != nil ? UserDefaults.standard.integer(forKey: "debugTab") : nil
    @State private var invitation: Invitation?
    @State private var bluetooth = BluetoothSetup()     // new modules nearby, on the first screen
    @State private var picked: BluetoothSetup.Nearby?
    @State private var settingUp = UserDefaults.standard.bool(forKey: "debugWelcomeSetup")   // from the first screen, which goes as soon as there's a module
    private var showsFleet: Bool { fleet.records.count > 1 || !fleet.found.isEmpty }
    /// Hiding the tab you're on is a crash too, so Fleet stays until you leave it.
    private var keepsFleet: Bool { showsFleet || tab == 0 }

    var body: some View {
        shell
        .tint(Theme.sproutText)
        .font(.lbBody)   // every Text without its own font: Instrument Sans
        // invite links: lawnbreak://join?... (from the QR code or a shared link); a widget: lawnbreak://controller/<id>
        .onOpenURL { url in
            if url.host == "controller", let id = url.pathComponents.dropFirst().first, fleet.stores[id] != nil {
                fleet.selectedID = id
                tab = 1
            } else {
                invitation = Invitation(url)
            }
        }
        .sheet(isPresented: $settingUp) { NavigationStack { ModuleSetupView(picked: picked, bluetooth: bluetooth) }.tint(Theme.sproutText).font(.lbBody) }
        .sheet(item: $invitation) { inv in
            JoinSheet(invitation: inv, opened: { id in fleet.selectedID = id; tab = 1 }).tint(Theme.sproutText).font(.lbBody)
        }
        .onChange(of: fleet.opening) { _, id in   // a notification was tapped
            if id != nil { tab = 1; fleet.opening = nil }
        }
        .task {   // after the first frame: the tab view ignores a selection made while it first appears
            let want = debugTab ?? (fleet.records.count > 1 ? 0 : 1)
            tab = want == 0 && !showsFleet ? 1 : want
            #if DEBUG
            print("root: debugTab", debugTab as Any, "showsFleet", showsFleet, "-> tab", tab)
            #endif
        }
        .onChange(of: fleet.records.isEmpty) { _, none in if none { tab = 1 } }   // the next one added opens on Today
        .onChange(of: tab) { old, _ in if old == 3 { settingsVisit += 1 } }
        #if DEBUG
        // -debugLeaveFleet YES: opens Today after -debugRemoveDemo (the tab hides as it's left)
        .task { if UserDefaults.standard.bool(forKey: "debugLeaveFleet") { try? await Task.sleep(for: .seconds(20)); tab = 1 } }
        // -debugDemo YES: press "Try the demo" (checks the demo controller end to end)
        .task {
            let all = UserDefaults.standard.bool(forKey: "debugDemoFleet")   // and -debugDemoFleet YES: the fleet, or the rest of it
            guard UserDefaults.standard.bool(forKey: "debugDemo"), all || fleet.record(Demo.id) == nil else { return }
            print("debugDemo:", await Demo.add(to: fleet, all: all) ?? "added")
        }
        // -debugDemoProgram A: run that program on the demo controller (App Store screenshots of a watering)
        .task {
            guard let p = UserDefaults.standard.string(forKey: "debugDemoProgram") else { return }
            for _ in 0..<30 where fleet.stores[Demo.id]?.status == nil { try? await Task.sleep(for: .seconds(1)) }
            try? await Task.sleep(for: .seconds(8))   // the demo writes its programs first
            fleet.stores[Demo.id]?.runProgram(p)   // only ever the demo controller
        }
        // -debugBulkRain N: run a bulk rain delay of N days on every controller (exercises the bulk path end to end)
        .task {
            guard UserDefaults.standard.object(forKey: "debugBulkRain") != nil else { return }
            try? await Task.sleep(for: .seconds(4))
            let sims = fleet.records.map(\.id).filter { $0.hasPrefix("sim-") }   // never a real controller
            let r = await fleet.run(.rainDelay(days: UserDefaults.standard.integer(forKey: "debugBulkRain")), on: sims)
            print("debugBulkRain:", r.map { "\($0.name)=\($0.error ?? "ok")" }.joined(separator: ", "))
        }
        // -debugWidgets YES: the widgets drawn from the snapshot (screenshots); -debugIntent "status" / "water 3 2" /
        // "stop" / "rain 1" / "program A": run a Siri action on the selected sim and print what Siri would say
        .sheet(isPresented: .constant(UserDefaults.standard.bool(forKey: "debugWidgets") && fleet.selected?.id.hasPrefix("sim-") == true)) {
            DebugWidgetGallery()
        }
        .task {
            guard let cmd = UserDefaults.standard.string(forKey: "debugIntent"), let c = fleet.selected, c.id.hasPrefix("sim-") else { return }
            try? await Task.sleep(for: .seconds(3))
            for one in cmd.split(separator: ";") {
                let w = one.split(separator: " ").map(String.init)
                let command: LawnbreakCommand
                switch w.first {
                case "water": command = .water(controller: c.id, zone: Int(w[1]) ?? 1, minutes: Int(w[2]) ?? 1)
                case "stop": command = .stop(controller: c.id)
                case "rain": command = .rainDelay(controller: c.id, days: Int(w[1]) ?? 1)
                case "program": command = .runProgram(controller: c.id, program: w[1])
                default: command = .status(controller: c.id)
                }
                do { print("debugIntent:", one, "->", try await LawnbreakIntents.run!(command)) }
                catch { print("debugIntent:", one, "failed:", error.localizedDescription) }
                try? await Task.sleep(for: .seconds(2))
            }
        }
        // -debugWidgetRefresh YES: what a widget does by itself. With the app's snapshot writer unhooked, start a
        // zone behind the snapshot's back, then let WidgetRefresh find it (signed, like the widget extension)
        .task {
            guard UserDefaults.standard.bool(forKey: "debugWidgetRefresh"), let c = fleet.selected, c.id.hasPrefix("sim-"), let api = c.api else { return }
            try? await Task.sleep(for: .seconds(4))
            Snapshots.fleet = nil
            var snap = HomeSnapshot.load()
            guard var e = snap.controller(c.id) else { print("debugWidgetRefresh: no snapshot"); return }
            e.updated = .distantPast
            e.steps = []
            snap.with(e).save()
            _ = try? await api.runZone(3, minutes: 2)
            print("debugWidgetRefresh: before", HomeSnapshot.load().controller(c.id)?.steps.map(\.name) ?? [])
            let after = await WidgetRefresh.refresh(c.id).controller(c.id)
            print("debugWidgetRefresh: after", after?.steps.map { "\($0.name) until \($0.end.formatted(date: .omitted, time: .standard))" } ?? [],
                  "next", after?.upcoming.first.map { "\($0.title) \($0.date)" } ?? "-", "url", after?.url ?? "-")
            let again = await WidgetRefresh.refresh(c.id).controller(c.id)
            print("debugWidgetRefresh: again within a minute skipped:", again?.updated == after?.updated)
            _ = try? await api.stop()
            Snapshots.fleet = fleet
        }
        // -debugClaim NAME: claim the selected controller (sims only), printing each stage; turn the sim's dial
        // with curl -X POST -d '{"off":true}' http://127.0.0.1:PORT/sim/dial
        .task {
            guard let name = UserDefaults.standard.string(forKey: "debugClaim"), let c = fleet.selected, c.id.hasPrefix("sim-"),
                  let api = c.api else { return }
            try? await Task.sleep(for: .seconds(3))
            Me.name = name
            do {
                var s = try await api.startClaim(name: name)
                print("debugClaim: started", s.stage)
                while s.claimed != true && s.stage != "unclaimed" && s.stage != "expired" {
                    try? await Task.sleep(for: .milliseconds(500))
                    s = try await api.claimState()
                }
                await c.refreshAccess()
                print("debugClaim: done", s.stage, c.myGrant.map { "\($0.name) \($0.role)" } ?? "no grant")
                if let role = UserDefaults.standard.string(forKey: "debugInvite") {
                    let inv = try await api.createInvite(role: role, zones: [1, 2], accessDays: 30, label: "Maria (gardener)")
                    var u = URLComponents(); u.scheme = "lawnbreak"; u.host = "join"
                    u.queryItems = [.init(name: "u", value: c.moduleURL!.absoluteString), .init(name: "id", value: c.id),
                                    .init(name: "n", value: c.name), .init(name: "s", value: inv.secret)]
                    print("debugInvite:", u.url!.absoluteString)
                }
            } catch { print("debugClaim: error", error.localizedDescription) }
        }
        // -debugJoin LINK: redeem an invite link without tapping (sim controllers only), e.g. to test joining via relay
        .task {
            guard let raw = UserDefaults.standard.string(forKey: "debugJoin"), let inv = Invitation(URL(string: raw)!),
                  inv.moduleID.hasPrefix("sim-") else { return }
            Me.name = "Sim iPhone"
            do {
                var r: Redeemed
                do { r = try await ModuleAPI(base: inv.url).redeem(secret: inv.secret, name: Me.name); print("debugJoin: joined directly") }
                catch is URLError {
                    let t = RelayTunnel(relay: URL(string: inv.relay!)!, moduleID: inv.moduleID, box: Data(hexString: inv.box!)!)
                    r = try await ModuleAPI(base: inv.url, tunnel: t).redeem(secret: inv.secret, name: Me.name)
                    await t.close()
                    print("debugJoin: joined through the relay")
                }
                fleet.add(FleetStore.Found(id: inv.moduleID, name: r.info.name, url: inv.url, box: r.info.box ?? inv.box, relay: r.info.relay ?? inv.relay))
                fleet.selectedID = inv.moduleID
                try? await Task.sleep(for: .seconds(8))
                if let c = fleet.selected { print("debugJoin: link", c.link, "viaRelay", c.viaRelay, "zones", c.status?.zones.count ?? -1, "access", c.myGrant?.role ?? "?") }
            } catch { print("debugJoin: error", error.localizedDescription) }
        }
        // -debugLawnFinishBy MINUTES: apply "Lawn, Mon/Wed/Fri, finish by" across the fleet (sim fleets only!)
        .task {
            guard UserDefaults.standard.object(forKey: "debugLawnFinishBy") != nil else { return }
            guard fleet.records.allSatisfy({ $0.id.hasPrefix("sim-") }) else {   // never a real controller
                print("debugLawn: refused, the fleet has non-simulated controllers (launch with -debugSimOnly YES)")
                return
            }
            try? await Task.sleep(for: .seconds(5))
            var plan = FleetPlan(tag: "Lawn")
            plan.minutes = UserDefaults.standard.integer(forKey: "debugLawnFinishBy")
            let r = await fleet.apply(plan)
            print("debugLawn:", r.map { "\($0.name)=\($0.error ?? "ok")" }.joined(separator: ", "))
        }
        #endif
    }

    /// Which shell: a Mac gets a sidebar that stays a sidebar. The adaptable tab view there could turn into a tab
    /// bar along the top and back (its button, or resizing the window), and that change was the jank.
    @ViewBuilder private var shell: some View {
        if Device.kind == "Mac" { sidebarShell } else { tabShell }
    }

    private var tabShell: some View {
        TabView(selection: $tab) {
            // a one-controller home doesn't need a fleet; the tab shows with a second controller (or one found).
            // Hidden rather than removed, so the selected tab never jumps when it appears.
            Tab("Fleet", systemImage: "square.grid.2x2.fill", value: 0) {
                FleetView(open: { id in fleet.selectedID = id; tab = 1 })
            }
            .hidden(!keepsFleet)
            Tab("Today", systemImage: "drop.fill", value: 1) { controller { TodayView() } }
            Tab("Programs", systemImage: "calendar", value: 2) { controller { ProgramsView() } }
            Tab("Settings", systemImage: "gearshape", value: 3) { SettingsView(visit: settingsVisit) }
                .badge(fleet.controllers.filter(\.updateOffered).count)   // a module update this app carries
        }
        .tabViewStyle(.sidebarAdaptable)   // tabs on a phone; a sidebar (or tabs, the person's choice) on an iPad
    }

    private var sidebarShell: some View {
        NavigationSplitView(columnVisibility: .constant(.all)) {
            MacSidebar(tab: $tab, showsFleet: keepsFleet)
                .navigationSplitViewColumnWidth(min: 220, ideal: 250, max: 320)
            .toolbar(removing: .sidebarToggle)   // nothing to toggle: it's always there
        } detail: {
            switch tab {
            case 0: FleetView(open: { id in fleet.selectedID = id; tab = 1 })
            case 2: controller { ProgramsView() }
            case 3: SettingsView(visit: settingsVisit)
            case MacSidebar.history: controller { NavigationStack { HistoryView() } }
            case MacSidebar.weather: controller { NavigationStack { if let c = fleet.selected { WeatherView(controller: c) } } }
            case MacSidebar.people: controller { NavigationStack { if let c = fleet.selected { if Demo.contains(c.id) { Demo.needsModule } else { PeopleView(controller: c) } } } }
            default: controller { TodayView() }
            }
        }
        .navigationSplitViewStyle(.balanced)
    }

    /// A per-controller screen for the selected controller, rebuilt when the selection changes.
    @ViewBuilder
    private func controller<V: View>(@ViewBuilder _ content: () -> V) -> some View {
        if let c = fleet.selected {
            content().environment(c).id(c.id)
        } else {
            NavigationStack {
                ContentUnavailableView {
                    Label { Text(bluetooth.nearby.isEmpty ? "Looking for your Lawnbreak module" : "Found a new module") } icon: { SearchingMark(size: 96) }
                } description: {
                    if let name = ICloudInvites.waiting.names.first {
                        Text("Joining \(name), shared with you through iCloud. It finishes by itself once the owner's iPhone has added \(Device.this).")
                    } else {
                        Text(bluetooth.nearby.isEmpty ? "Plug it into your sprinkler controller, and it shows up here." : "Ready to set up.")
                    }
                } actions: {
                    VStack(spacing: 28) {
                        if bluetooth.nearby.isEmpty {
                            Button("Not showing up?") { picked = nil; settingUp = true }.font(.lbStrong)
                        }
                        ForEach(bluetooth.nearby) { n in
                            Button("Set up \(n.name)") { picked = n; settingUp = true }.sproutButton().controlSize(.large)
                        }
                        DemoButton()
                    }
                }
                .onAppear { if ICloudInvites.waiting.names.isEmpty { bluetooth.listing = true } }   // iOS asks here, right after the local network
                .onDisappear { bluetooth.listing = false; if !settingUp { bluetooth.stop() } }
            }
        }
    }
}

/// "Try the demo": a pretend garden, or a fleet of three properties, run by the module's own code inside the app, for
/// trying Lawnbreak without a module (and for App Review).
struct DemoButton: View {
    @Environment(FleetStore.self) private var fleet
    @State private var working = false
    @State private var error: String?
    var body: some View {
        VStack(spacing: 8) {
            Button { add(all: false) } label: {
                if working { ProgressView() } else { Text("Try the demo") }
            }
            .buttonStyle(.bordered).font(.lbStrong)
            Text(error ?? "No module yet? Play with a pretend garden.")
                .font(.footnote).foregroundStyle(error == nil ? .secondary : Theme.alert).multilineTextAlignment(.center)
            Button("Look after several? Try a demo fleet") { add(all: true) }.font(.footnote.weight(.semibold)).padding(.top, 4)
        }
        .disabled(working)
    }

    private func add(all: Bool) {
        working = true
        Task { error = await Demo.add(to: fleet, all: all); working = false }
    }
}
