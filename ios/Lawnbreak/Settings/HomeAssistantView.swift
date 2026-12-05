import SwiftUI
import LawnbreakKit

/// Settings → Home Assistant: connect the module to the owner's MQTT broker. The controller then appears in Home
/// Assistant by itself (MQTT discovery), with what it's allowed to do set here, like a person's access.
///
/// Not set up: the broker form and one Connect button. Set up: the live status with an on/off switch, the broker
/// (Edit to change it), and the access settings, which save as they change.
struct HomeAssistantView: View {
    let controller: ControllerStore
    @State private var saved: ModuleAPI.MqttState?   // what the module has, and its real connection state
    // the broker form
    @State private var host = ""
    @State private var portText = "1883"
    @State private var tls = false
    @State private var user = ""
    @State private var password = ""
    @State private var editingBroker = false
    // what Home Assistant may do
    @State private var role = "operator"
    @State private var allZones = true
    @State private var zones: [Int] = []
    @State private var minutes = 10
    @State private var working = false
    @State private var error: String?
    @State private var confirmForget = false

    private var setUp: Bool { !(saved?.host.isEmpty ?? true) }
    private var controllerZones: [ModuleStatus.Zone] { controller.status?.zones ?? [] }

    var body: some View {
        Form {
            if let st = saved {
                if setUp && !editingBroker {
                    statusSection(st)
                    Section {
                        LabeledContent("Address", value: "\(st.host):\(st.port)" + (st.tls ? " · TLS" : ""))
                        if !st.user.isEmpty { LabeledContent("User", value: st.user) }
                        Button("Edit") { fillBroker(st); editingBroker = true }
                    } header: { Text("Broker") }
                    accessSection
                    Section {
                        Button("Forget this connection", role: .destructive) { confirmForget = true }
                    } footer: { FootText("Home Assistant loses the device; the controller forgets the broker and its password.") }
                } else {
                    brokerForm(st)
                }
                if let error { Section { Label(error, systemImage: "exclamationmark.triangle.fill").foregroundStyle(Theme.sun) } }
            } else if let error {
                Section { Text(error).foregroundStyle(Theme.alert) }
            } else {
                Section { HStack { ProgressView(); Text("Reading the settings…").foregroundStyle(.secondary) } }
            }
        }
        .navigationTitle("Home Assistant")
        .navigationBarTitleDisplayMode(.inline)
        .task { await load() }
        .confirmationDialog("Forget the Home Assistant connection?", isPresented: $confirmForget, titleVisibility: .visible) {
            Button("Forget", role: .destructive) { send(["enabled": false, "host": "", "user": "", "pass": ""], watch: false) }
        }
    }

    // MARK: not set up (or editing): the broker, and Connect

    @ViewBuilder private func brokerForm(_ st: ModuleAPI.MqttState) -> some View {
        Section {
            Text("\(controller.name) shows up in Home Assistant by itself as a device, with a valve for each zone, Stop, rain delay, what's watering and more. It uses Home Assistant's MQTT integration and stays on your network.")
                .font(.callout)
        }
        Section {
            TextField("Address, e.g. 192.168.1.10 or homeassistant.local", text: $host)
                .keyboardType(.URL).textInputAutocapitalization(.never).autocorrectionDisabled()
            LabeledContent("Port") {
                TextField("1883", text: $portText).keyboardType(.numberPad).multilineTextAlignment(.trailing)
            }
            Toggle("Encrypted (TLS)", isOn: $tls)
                .onChange(of: tls) { _, on in if portText == "1883" || portText == "8883" { portText = on ? "8883" : "1883" } }
            TextField("User name", text: $user).textInputAutocapitalization(.never).autocorrectionDisabled()
            SecureField(st.has_password ? "Password (saved; type to change)" : "Password", text: $password)
                .submitLabel(.done)
                .onSubmit { if !working && !host.trimmingCharacters(in: .whitespaces).isEmpty { connect() } }
        } header: { Text("MQTT broker") } footer: {
            FootText("In Home Assistant: Settings → Devices & services → MQTT, usually the Mosquitto add-on. Best with its own user. The password stays on the controller.")
        }
        Section {
            Button {
                connect()
            } label: {
                HStack {
                    Spacer()
                    if working { ProgressView() } else { Text(setUp ? "Save and reconnect" : "Connect").fontWeight(.semibold) }
                    Spacer()
                }
            }
            .disabled(working || host.trimmingCharacters(in: .whitespaces).isEmpty)
            if setUp {
                Button("Cancel") { endEditing(); editingBroker = false; error = nil }.frame(maxWidth: .infinity)
            }
        }
    }

    // MARK: set up: status, on/off

    private func statusSection(_ st: ModuleAPI.MqttState) -> some View {
        Section {
            Toggle(isOn: Binding(get: { st.enabled }, set: { on in send(["enabled": on]) })) {
                Group {
                    if working {
                        HStack { ProgressView(); Text("Saving…").foregroundStyle(.secondary) }
                    } else if !st.enabled {
                        Label("Off", systemImage: "pause.circle").foregroundStyle(.secondary)
                    } else if st.connected {
                        Label("Connected", systemImage: "checkmark.circle.fill").foregroundStyle(Theme.sproutText)
                    } else if !st.error.isEmpty {
                        Label("Not connected", systemImage: "exclamationmark.triangle.fill").foregroundStyle(Theme.sun)
                    } else {
                        HStack { ProgressView(); Text("Connecting…").foregroundStyle(.secondary) }
                    }
                }
            }
            .disabled(working)
            if st.enabled && !st.connected && !st.error.isEmpty {
                Text(st.error).font(.lbCaption).foregroundStyle(.secondary)
            }
        } footer: {
            FootText(st.enabled ? "Topics under \(st.topic). Switch off to pause Home Assistant's access without losing the settings."
                                : "Home Assistant can't see or control \(controller.name) while this is off.")
        }
    }

    // MARK: what it may do (saves as it changes)

    private var accessSection: some View {
        Section {
            Picker("Home Assistant may", selection: Binding(get: { role }, set: { role = $0; send(["role": $0], watch: false) })) {
                Text("Only watch").tag("viewer")
                Text("Water and stop").tag("operator")
                Text("Water, stop and change programs").tag("manager")
            }
            Toggle("All zones", isOn: Binding(get: { allZones }, set: { allZones = $0; saveZones() }))
            if !allZones {
                ForEach(controllerZones) { z in
                    Toggle(z.name, isOn: Binding(get: { zones.contains(z.zone) },
                                                 set: { on in zones = on ? (zones + [z.zone]).sorted() : zones.filter { $0 != z.zone }; saveZones() }))
                }
            }
            Stepper("Valves run \(minutes) min", value: Binding(get: { minutes }, set: { minutes = $0; send(["run_minutes": $0], watch: false) }), in: 1...120)
        } header: { Text("What it can do") } footer: {
            FootText("Like a person: it sees only the zones you pick, whole programs need all zones, and it's \"Home Assistant\" in the activity log. Changes save as you go.")
        }
    }

    // MARK: actions

    private func fillBroker(_ st: ModuleAPI.MqttState) {
        host = st.host
        portText = String(st.port)
        tls = st.tls
        user = st.user
        password = ""
    }

    private func load() async {
        guard let api = controller.api else { error = "Not connected"; return }
        do {
            let st = try await api.mqtt()
            saved = st
            fillBroker(st)
            role = st.role
            zones = st.zones
            allZones = st.zones.isEmpty
            minutes = st.run_minutes
        } catch {
            // an older module doesn't have /api/mqtt at all
            self.error = error.localizedDescription.lowercased().contains("not found")
                ? "\(controller.name)'s module needs an update for Home Assistant." : error.localizedDescription
        }
    }

    private func saveZones() {
        if !allZones && zones.isEmpty { return }   // waiting for the first zone to be picked
        send(["zones": allZones ? "" : zones.map(String.init).joined(separator: ",")], watch: false)
    }

    private func connect() {
        endEditing()
        var f: [String: Any] = ["enabled": true, "host": host.trimmingCharacters(in: .whitespaces), "port": Int(portText) ?? 1883,
                                "tls": tls, "user": user]
        if !password.isEmpty { f["pass"] = password }
        if !setUp { f["role"] = role; f["run_minutes"] = minutes }
        send(f) { editingBroker = false }
    }

    /// Saves `fields` on the module, then (if it's meant to connect) follows the real connection for a while.
    private func send(_ fields: [String: Any], watch: Bool = true, done: @escaping () -> Void = {}) {
        guard let api = controller.api else { return }
        working = true
        error = nil
        Task {
            do {
                saved = try await api.setMqtt(fields)
                password = ""
                done()
            } catch {
                self.error = error.localizedDescription
                working = false
                return
            }
            working = false
            guard watch else { return }
            for _ in 0..<15 where saved?.enabled == true && saved?.connected == false && (saved?.error ?? "").isEmpty {
                try? await Task.sleep(for: .seconds(1))
                if let n = try? await api.mqtt() { saved = n }
            }
            if saved?.enabled == true, saved?.connected == false, (saved?.error ?? "").isEmpty {
                error = "Still not connected after 15 seconds. Can the controller's network reach \(saved?.host ?? "the broker") on port \(saved?.port ?? 1883)?"
            }
        }
    }
}
