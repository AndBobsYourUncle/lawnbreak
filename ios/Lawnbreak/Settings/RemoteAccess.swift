import SwiftUI
import LawnbreakKit

/// Settings → Remote access: point the controller at a relay its owner chose (docs/relay.md).
/// Lawnbreak doesn't run one you have to use: the relay is a blind, swappable pipe.
struct RemoteAccessSection: View {
    let controller: ControllerStore
    private var state: RelayState? { controller.relayState }
    @State private var url = ""
    @State private var working = false
    @State private var error: String?
    @State private var manual = false
    @Environment(\.openSheet) private var openSheet

    private var isOwner: Bool { controller.myGrant?.role == "owner" }

    var body: some View {
        Section {
            if state == nil, let relay = controller.relayURL {   // set up, not read yet: the same rows, waiting
                LabeledContent("Relay") { Text(relay.host() ?? "…").font(.lbData).foregroundStyle(.secondary) }
                LabeledContent("Status") { StatusPill(text: "Checking…", color: .secondary) }
                if isOwner || (controller.access == .unknown && controller.lastAccess == "owner") {
                    Text("Turn off remote access").foregroundStyle(.tertiary)
                }
            } else if let state, !state.url.isEmpty {
                LabeledContent("Relay") {
                    Text(URL(string: state.url)?.host() ?? state.url).font(.lbData).foregroundStyle(.secondary)
                }
                LabeledContent("Status") {
                    let connecting = !state.connected && (state.error.isEmpty || state.error == "connecting")
                    StatusPill(text: state.connected ? "Connected" : connecting ? "Connecting…" : "Not connected",
                               color: state.connected ? Theme.sproutText : connecting ? .secondary : Theme.sun)
                }
                if !state.connected && !state.error.isEmpty && state.error != "connecting" {
                    Text(state.error).font(.lbCaption).foregroundStyle(.secondary)
                }
                if isOwner {
                    Button("Turn off remote access", role: .destructive) { Task { await set("") } }.disabled(working)
                }
            } else if isOwner || (controller.access == .unknown && controller.lastAccess == "owner") {
                if let last = state?.last, !last.isEmpty {
                    Button { Task { await set(last) } } label: {
                        LabeledContent {
                            Text(URL(string: last)?.host() ?? last).font(.lbData).lineLimit(1).truncationMode(.middle)
                        } label: {
                            Label("Turn back on", systemImage: "power").fontWeight(.semibold)
                        }
                    }
                    .disabled(working)
                }
                Button { openSheet(.relaySetup(controller)) } label: {
                    Label("Set up remote access", systemImage: "antenna.radiowaves.left.and.right").fontWeight(.semibold)
                }
                DisclosureGroup("Use a relay you already have", isExpanded: $manual) {
                    TextField("wss://relay.example.com", text: $url)
                        .keyboardType(.URL).textInputAutocapitalization(.never).autocorrectionDisabled()
                        .font(.lbData)
                        .submitLabel(.done)
                        .onSubmit { if !working && (url.hasPrefix("wss://") || url.hasPrefix("ws://")) { Task { await set(url.trimmingCharacters(in: .whitespaces)) } } }
                    Button {
                        Task { await set(url.trimmingCharacters(in: .whitespaces)) }
                    } label: {
                        if working { ProgressView() } else { Text("Turn on") }
                    }
                    .disabled(working || !(url.hasPrefix("wss://") || url.hasPrefix("ws://")))
                    Button("Other ways: Docker, Tailscale…") { openSheet(.relayHelp) }
                }
            } else if controller.access == .unclaimed {
                Text("Claim this controller first.").font(.lbCaption).foregroundStyle(.secondary)
            } else {
                Text("Off. Its owner can turn it on.").font(.lbCaption).foregroundStyle(.secondary)
            }
            if let error { Text(error).font(.lbCaption).foregroundStyle(Theme.alert) }
        } header: { Text("Remote access") } footer: {
            FootText("Your own relay, from anywhere. It's end-to-end encrypted: the relay can't see or change a thing.")
        }
        .task(id: "\(controller.access)|\(controller.relayURL?.absoluteString ?? "")") { await load() }   // again once we know who we are, and after setup (the sheet lives on the Settings screen)
    }

    /// Reads the relay's state, and while it's still connecting (just after setup) keeps reading for a while, so the
    /// status turns to Connected by itself.
    private func load() async {
        guard controller.access != .unclaimed else { return }
        await read()
        for _ in 0..<30 {
            guard let s = state, !s.url.isEmpty, !s.connected, s.error.isEmpty || s.error == "connecting" else { return }
            try? await Task.sleep(for: .seconds(2))
            if Task.isCancelled { return }
            await read()
        }
    }
    private func read() async { if let s = try? await controller.api?.relayState() { controller.take(relay: s) } }

    private func set(_ u: String) async {
        endEditing()
        guard let api = controller.api else { return }
        working = true
        error = nil
        do {
            controller.take(relay: try await api.setRelay(u))
            controller.update(box: nil, relay: u)
            for _ in 0..<12 where !(state?.connected ?? true) && !u.isEmpty {   // watch it connect
                try? await Task.sleep(for: .milliseconds(500))
                await read()
            }
        } catch { self.error = error.localizedDescription }
        working = false
    }
}

/// Three self-serve ways to get a relay, none of them owned by Lawnbreak.
struct RelayHelp: View {
    @Environment(\.dismiss) private var dismiss
    var body: some View {
        NavigationStack {
            List {
                Section {
                    Text("A relay is a tiny program on the internet that your controller and your phone both connect out to, so nothing at home needs opening up. It only ever sees encrypted data. Pick whichever suits you; you can switch any time.")
                        .font(.lbCallout)
                }
                Section {
                    step("Set up remote access", "Back on the Remote access screen: the app installs your relay on a free Cloudflare account for you. One sign-in, one tap, one paste.")
                } header: { Text("Easiest") }
                Section {
                    step("Run it with Docker", "On a NAS, a home server or a small cloud machine: docker run the Lawnbreak relay and put it behind HTTPS. Its address goes here.")
                } header: { Text("Your own hardware") }
                Section {
                    step("No relay: Tailscale", "If your home network is on your tailnet (say, through a Tailscale subnet router at home), add the controller by its number address, like 192.168.1.50: Settings → Add a controller → By address. The module itself can't run Tailscale.")
                } header: { Text("Already use Tailscale?") }
                Section {
                    step("Someone you trust", "Your landscaper or a friend may already run a relay. Theirs works just as well: it can't read anything either.")
                }
            }
            .navigationTitle("Get a relay")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .confirmationAction) { Button("Done") { dismiss() } } }
        }
    }
    private func step(_ title: String, _ text: String) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(title).font(.lbCardTitle)
            Text(text).font(.lbCaption).foregroundStyle(.secondary)
        }
        .padding(.vertical, 2)
    }
}
