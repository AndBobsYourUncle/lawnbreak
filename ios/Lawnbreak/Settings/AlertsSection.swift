import SwiftUI
import LawnbreakKit

/// Settings → this controller → Alerts: notifications through this phone's own iCloud (CloudAlerts.swift).
struct AlertsSection: View {
    let controller: ControllerStore
    @State private var on: Bool
    @State private var started: Bool
    private var state: ModuleAPI.AlertsState? { controller.alertsState }
    @State private var working = false
    @State private var step = ""                // what turning alerts on or off is doing right now
    @State private var testing = false
    @State private var testResult: (ok: Bool, text: String)?
    @State private var error: String?

    init(controller: ControllerStore) {   // on from the start, not once it has scrolled in
        self.controller = controller
        _on = State(initialValue: CloudAlerts.isOn(controller.id))
        _started = State(initialValue: CloudAlerts.wantsStarted(controller.id))
    }

    private var mine: ModuleAPI.AlertsState.Dest? { state?.destinations.first { $0.id == CloudAlerts.dest } }

    var body: some View {
        Section {
            Toggle(isOn: Binding(get: { on }, set: { v in set(v) })) {
                HStack(spacing: 8) {
                    Text("Alerts on \(Device.this)")
                    if working { ProgressView().controlSize(.small) }
                }
            }
            .disabled(working)
            if working {
                Text(step).font(.lbCaption).foregroundStyle(.secondary).contentTransition(.opacity)
            }
            if on && !working {
                Toggle("When watering starts and ends", isOn: Binding(get: { started }, set: { v in
                    started = v
                    UserDefaults.standard.set(v, forKey: "alerts.started.\(controller.id)")
                    Task { try? await CloudAlerts.register(controller) }
                }))
                if let m = mine, !m.last_error.isEmpty {
                    Label(m.last_error, systemImage: "exclamationmark.triangle.fill").font(.lbCaption).foregroundStyle(Theme.sun)
                } else {   // there from the start, so the page doesn't move when it's read
                    LabeledContent("Last delivered", value: mine.map { $0.last_ok > 0 ? Date(timeIntervalSince1970: TimeInterval($0.last_ok)).formatted(.relative(presentation: .named)) : "Not yet" } ?? (state == nil ? "…" : "Not yet"))
                }
                Button { sendTest() } label: {
                    HStack(spacing: 8) {
                        if testing { ProgressView().controlSize(.small) }
                        Text(testing ? "Sending…" : "Send a test")
                    }
                }
                .disabled(testing)
                if let r = testResult {
                    Label(r.text, systemImage: r.ok ? "checkmark.circle.fill" : "exclamationmark.triangle.fill")
                        .font(.lbCaption).foregroundStyle(r.ok ? Theme.sproutText : Theme.sun)
                }
            }
            if let error { Text(error).font(.lbCaption).foregroundStyle(Theme.alert) }
        } header: { Text("Alerts") } footer: {
            FootText("The dial left on OFF, the controller out of reach, a missed watering, a weather skip and, if you like, every watering (which keeps the Lock Screen card current and closes it at the end). Sent via your own iCloud, not a Lawnbreak server, to every device on your Apple ID.")
        }
        .task(id: controller.id) {
            on = CloudAlerts.isOn(controller.id)
            started = CloudAlerts.wantsStarted(controller.id)
            await load()
        }
    }

    private func load() async {
        if let a = try? await controller.api?.alerts() { controller.take(alerts: a) }
        // alerts are per Apple ID: turned on from another of this person's devices, they're on here too
        if !working, mine != nil, !on {
            on = true
            UserDefaults.standard.set(true, forKey: "alerts.\(controller.id)")
            try? await CloudAlerts.register(controller)   // this device's copy of the key, to open them
        }
    }

    private func set(_ v: Bool) {
        working = true
        error = nil
        testResult = nil
        step = v ? "Setting up…" : "Turning off…"
        Task {
            do {
                if v { try await CloudAlerts.turnOn(controller, started: started) { s in withAnimation { step = s } } }
                else { try await CloudAlerts.turnOff(controller) }
                on = v
            } catch { self.error = error.localizedDescription }
            await load()
            working = false
            if v && on { testResult = (true, "Alerts are on. Try Send a test.") }
        }
    }

    /// Asks the module for a test alert, then watches until it reports the delivery to iCloud (or a problem).
    private func sendTest() {
        testing = true
        testResult = nil
        let before = mine?.last_ok ?? 0
        Task {
            defer { testing = false }
            do {
                _ = try await controller.api?.alertsTest()
            } catch {
                testResult = (false, error.localizedDescription)
                return
            }
            for _ in 0..<15 {
                try? await Task.sleep(for: .seconds(1))
                await load()
                if let m = mine, !m.last_error.isEmpty { testResult = (false, m.last_error); return }
                if let m = mine, m.last_ok > before { testResult = (true, "Sent: it should arrive in a moment."); return }
            }
            testResult = (false, "The controller hasn't managed to send it yet. Is it online?")
        }
    }
}
