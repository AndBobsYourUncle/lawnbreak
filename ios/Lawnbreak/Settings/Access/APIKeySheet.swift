import SwiftUI
import LawnbreakKit

/// A new API key for an integration: a name, a role (never owner: managing access stays with people), optionally
/// some zones and an expiry. The token is shown once; the module keeps only its hash.
struct NewAPIKeySheet: View {
    @Environment(\.dismiss) private var dismiss
    let controller: ControllerStore
    @State private var name = ""
    @State private var role = "operator"
    @State private var allZones = true
    @State private var zones: Set<Int> = []
    @State private var days = 0
    @State private var made: CreatedAPIKey?
    @State private var copied = false
    @State private var error: String?
    @State private var working = false
    @FocusState private var naming: Bool

    private static let roles = ["viewer", "operator", "manager"]
    private var valid: Bool { !name.trimmingCharacters(in: .whitespaces).isEmpty && (allZones || !zones.isEmpty) }

    var body: some View {
        NavigationStack {
            Form {
                if let made { result(made) } else { form }
                if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
            }
            .navigationTitle(made == nil ? "New API key" : "API key")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                if made == nil {
                    ToolbarItem(placement: .cancellationAction) { Button("Cancel") { dismiss() } }
                    ToolbarItem(placement: .confirmationAction) {
                        if working { ProgressView() } else { Button("Create") { create() }.fontWeight(.semibold).disabled(!valid) }
                    }
                } else {
                    ToolbarItem(placement: .confirmationAction) { Button("Done") { dismiss() } }
                }
            }
        }
    }

    @ViewBuilder private var form: some View {
        Section {
            TextField("What's it for? e.g. Homebridge", text: $name)
                .focused($naming).submitLabel(.done).onSubmit { endEditing() }
        }
        Section {
            Picker("Role", selection: $role) {
                ForEach(Self.roles, id: \.self) { Text(Role.title($0)).tag($0) }
            }
            Text(Role.blurb(role)).font(.lbCaption).foregroundStyle(.secondary)
        }
        if role != "manager" {
            Section {
                Toggle("All zones", isOn: $allZones)
                if !allZones {
                    ForEach((controller.status?.zones ?? []).filter { !$0.isHidden }) { z in
                        Button {
                            if zones.contains(z.zone) { zones.remove(z.zone) } else { zones.insert(z.zone) }
                        } label: {
                            HStack {
                                Image(systemName: zones.contains(z.zone) ? "checkmark.circle.fill" : "circle")
                                    .foregroundStyle(zones.contains(z.zone) ? Theme.sproutText : .secondary)
                                Text(z.name).foregroundStyle(.primary)
                            }
                        }
                    }
                }
            }
        }
        Section {
            Picker("Works", selection: $days) {
                Text("Until revoked").tag(0)
                Text("30 days").tag(30)
                Text("90 days").tag(90)
                Text("1 year").tag(365)
            }
        } footer: {
            FootText("The key is shown once, when it's made. Lawnbreak keeps only a fingerprint of it, so if it's lost, revoke it and make another.")
        }
    }

    @ViewBuilder private func result(_ k: CreatedAPIKey) -> some View {
        Section {
            Text(k.token).font(.system(.callout, design: .monospaced)).textSelection(.enabled)
            Button {
                UIPasteboard.general.string = k.token
                copied = true
            } label: { Label(copied ? "Copied" : "Copy key", systemImage: copied ? "checkmark" : "doc.on.doc") }
        } header: { Text(k.key.name) } footer: {
            FootText("\(Role.title(k.key.role)), \(k.key.zones.isEmpty ? "all zones" : "zones " + k.key.zones.map(String.init).joined(separator: ", ")). Copy it now: it won't be shown again.")
        }
        Section {
            Text(example(k.token)).font(.system(.caption, design: .monospaced)).textSelection(.enabled)
        } header: { Text("Try it") } footer: {
            FootText("Send it as \"Authorization: Bearer …\" with each request, or add ?api_key=… to /api/events for the live stream. On the controller's network.")
        }
    }

    private func example(_ token: String) -> String {
        let base = controller.moduleURL?.absoluteString.trimmingCharacters(in: CharacterSet(charactersIn: "/")) ?? "http://<controller>:8080"
        return "curl -H 'Authorization: Bearer \(token)' \(base)/api/status"
    }

    private func create() {
        endEditing()
        working = true
        error = nil
        Task {
            do {
                made = try await controller.api?.createAPIKey(name: name.trimmingCharacters(in: .whitespaces), role: role,
                                                             zones: allZones || role == "manager" ? [] : zones.sorted(), expiresDays: days)
            } catch { self.error = error.localizedDescription }
            working = false
        }
    }
}
