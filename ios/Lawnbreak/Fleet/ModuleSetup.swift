import NetworkExtension
import SwiftUI
import LawnbreakKit

/// Setting up a new ESP32 module from the app: iOS joins its open "Lawnbreak-…" network
/// (asking first), the app shows the networks the module sees, sends the chosen one's password sealed to the
/// module's key, lets go of the setup network, and adds the module once it turns up on the home Wi-Fi. Claiming it
/// (the dial) is the usual next step on Today.
struct ModuleSetupView: View {
    @Environment(FleetStore.self) private var fleet
    @Environment(\.dismiss) private var dismiss

    enum Step { case start, joining, networks, sending, finding, done }
    @State private var step: Step = .start
    @State private var info: ModuleInfo?
    @State private var networks: [WifiNetwork] = []
    @State private var chosen: WifiNetwork?
    @State private var other = ""
    @State private var password = ""
    @State private var message: String?
    @State private var problem: String?
    @FocusState private var typing: Bool

    /// The module on its own network; -debugSetupBase http://localhost:8199 tries the screens against a simulator
    /// (LB_SIM_WIFI=1) without joining anything.
    private var base: URL {
        URL(string: UserDefaults.standard.string(forKey: "debugSetupBase") ?? "http://192.168.4.1")!
    }
    private var debugging: Bool { UserDefaults.standard.string(forKey: "debugSetupBase") != nil }
    private var api: ModuleAPI { ModuleAPI(base: base) }
    private var ssid: String { chosen?.ssid ?? other.trimmingCharacters(in: .whitespaces) }

    var body: some View {
        Form {
            switch step {
            case .start: startSection
            case .joining: Section { HStack { ProgressView(); Text("Joining its network…").padding(.leading, 8) } }
            case .networks: networksSection
            case .sending, .finding, .done: progressSection
            }
            if let problem { Section { Text(problem).foregroundStyle(Theme.alert) } }
        }
        .navigationTitle("New module")
        .navigationBarTitleDisplayMode(.inline)
        .onDisappear { leaveSetupNetwork() }
        .task { if debugging && UserDefaults.standard.bool(forKey: "debugSetupAuto") { await joinModule() } }
    }

    // MARK: steps

    private var startSection: some View {
        Section {
            Label("Plug the module into the controller's accessory port, where a Wi-Fi module goes.", systemImage: "1.circle")
            Label("Give it half a minute to start its own Wi-Fi, \u{201C}Lawnbreak-…\u{201D}.", systemImage: "2.circle")
            Label("Then iPhone joins it for a moment to set it up.", systemImage: "3.circle")
            Button { Task { await joinModule() } } label: { Label("Find it", systemImage: "wifi") }
                .buttonStyle(.borderedProminent).tint(Theme.sprout).foregroundStyle(Theme.onSprout)
        } footer: {
            FootText("iPhone asks before joining. Its network is open only for setup: your Wi-Fi password is sent encrypted to the module's own key.")
        }
    }

    private var networksSection: some View {
        Group {
            Section {
                ForEach(networks) { n in
                    Button {
                        chosen = n; other = ""; password = ""
                        if n.secure { typing = true }
                    } label: {
                        HStack {
                            Image(systemName: chosen == n ? "checkmark.circle.fill" : "circle")
                                .foregroundStyle(chosen == n ? Theme.sproutText : .secondary)
                            Text(n.ssid).foregroundStyle(.primary)
                            Spacer()
                            if n.secure { Image(systemName: "lock.fill").font(.caption).foregroundStyle(.secondary) }
                            Image(systemName: n.rssi > -60 ? "wifi" : n.rssi > -72 ? "wifi" : "wifi.exclamationmark")
                                .foregroundStyle(n.rssi > -72 ? Color.secondary : Theme.alert)
                        }
                    }
                }
                TextField("Another network", text: $other)
                    .textInputAutocapitalization(.never).autocorrectionDisabled()
                    .onChange(of: other) { if !other.isEmpty { chosen = nil } }
            } header: { Text("The networks \(info?.name ?? "it") can see") } footer: {
                FootText("Pick the network the controller should use: usually your home Wi-Fi. If its signal is weak where the controller is, the module may drop off now and then.")
            }
            if chosen?.secure ?? !other.isEmpty {
                Section {
                    SecureField("Password", text: $password).focused($typing).submitLabel(.join).onSubmit { send() }
                }
            }
            Section {
                Button("Join \(ssid.isEmpty ? "it" : ssid)") { send() }
                    .disabled(ssid.isEmpty || ((chosen?.secure ?? true) && password.isEmpty))
            }
        }
    }

    private var progressSection: some View {
        Section {
            HStack(alignment: .top, spacing: 10) {
                if step != .done { ProgressView() } else { Image(systemName: "checkmark.circle.fill").foregroundStyle(Theme.sproutText) }
                Text(message ?? "").fixedSize(horizontal: false, vertical: true)
            }
            if step == .done { Button("Done") { dismiss() }.fontWeight(.semibold) }
        }
    }

    // MARK: work

    private func joinModule() async {
        problem = nil
        step = .joining
        if !debugging {
            let cfg = NEHotspotConfiguration(ssidPrefix: "Lawnbreak-")
            cfg.joinOnce = true
            do { try await NEHotspotConfigurationManager.shared.apply(cfg) } catch {
                let code = (error as NSError).code
                if code != NEHotspotConfigurationError.alreadyAssociated.rawValue {
                    step = .start
                    problem = code == NEHotspotConfigurationError.userDenied.rawValue ? "iPhone didn't join it." :
                        "Couldn't find a \u{201C}Lawnbreak-…\u{201D} network. Is the module plugged in, and has it had half a minute?"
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
                _ = try? await api.setClock(tz: TimeZone.current.identifier)
                _ = try await api.joinWifi(ssid: ssid, password: password, box: box)
                message = "\(info?.name ?? "The module") is joining \(ssid)…"
                // the module answers on its own network for as long as this phone stays on it
                // (if this phone loses it, it most likely joined and moved: go and look for it at home)
                for _ in 0..<20 {
                    try? await Task.sleep(for: .seconds(2))
                    guard let w = try? await api.wifi() else { break }
                    if let n = w.note, !n.hasPrefix("Joining") {
                        if w.joined != true || w.ssid != ssid { throw SetupError(n) }   // still on its own network, and why
                        break
                    }
                }
                await findAtHome()
            } catch {
                step = .networks
                problem = (error as? SetupError)?.text ?? error.localizedDescription
            }
        }
    }

    private func findAtHome() async {
        step = .finding
        message = "It's on \(ssid). Bringing iPhone back to your Wi-Fi and finding it there…"
        leaveSetupNetwork()
        guard let id = info?.id else { return }
        for _ in 0..<45 {   // Bonjour, once iPhone is back on the home network
            if fleet.record(id) != nil { break }
            if let f = fleet.found.first(where: { $0.id == id }) { fleet.add(f); break }
            try? await Task.sleep(for: .seconds(1))
        }
        if fleet.record(id) != nil {
            fleet.selectedID = id
            step = .done
            message = "\(info?.name ?? "The module") is set up and added. Next, on Today: claim it as yours (turn the dial to OFF and back)."
        } else {
            step = .done
            message = "It joined \(ssid), but this iPhone hasn't found it there yet. Make sure iPhone is on \(ssid): it'll show under \u{201C}Found on this network\u{201D}."
        }
    }

    /// joinOnce already drops it when the app goes to the background; this lets iPhone go home straight away
    private func leaveSetupNetwork() {
        guard !debugging, info != nil else { return }
        NEHotspotConfigurationManager.shared.getConfiguredSSIDs { ssids in
            for s in ssids where s.hasPrefix("Lawnbreak-") { NEHotspotConfigurationManager.shared.removeConfiguration(forSSID: s) }
        }
    }

    private struct SetupError: Error { let text: String; init(_ t: String) { text = t } }
}
