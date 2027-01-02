import SwiftUI
import LawnbreakKit

struct FoundCard: View {
    @Environment(FleetStore.self) private var fleet
    var body: some View {
        Card {
            VStack(alignment: .leading, spacing: 10) {
                HStack {
                    Label("Found on this network", systemImage: "antenna.radiowaves.left.and.right")
                        .font(.lbStrong).foregroundStyle(Theme.sproutText)
                    Spacer()
                    if fleet.found.count > 1 {
                        Button("Add all") { fleet.found.forEach { fleet.add($0) } }.font(.lbStrong)
                    }
                }
                ForEach(fleet.found) { f in
                    HStack {
                        VStack(alignment: .leading, spacing: 1) {
                            Text(fleet.label(f.name, f.id)).font(.lbBody)
                            Text(f.url.host() ?? "").font(.lbData).foregroundStyle(.secondary)
                        }
                        Spacer()
                        Button("Add") { fleet.add(f) }
                            .sproutButton()
                            .controlSize(.small)
                    }
                }
            }
        }
    }
}

struct AddControllerSheet: View {
    @Environment(FleetStore.self) private var fleet
    @Environment(\.dismiss) private var dismiss
    @State private var address = ""
    @State private var site = ""
    @State private var error: String?
    @State private var working = false
    /// Half the screen fits everything, unless there are found controllers to list too.
    private var heights: Set<PresentationDetent> { fleet.found.isEmpty ? [.medium, .large] : [.large] }
    @State private var settingUp = UserDefaults.standard.string(forKey: "debugSetupBase") != nil   // screenshots

    var body: some View {
        NavigationStack {
            Form {
                if !fleet.found.isEmpty {
                    Section("Found on this network") {
                        ForEach(fleet.found) { f in
                            Button { fleet.add(f, site: site); if fleet.found.isEmpty { dismiss() } } label: {
                                Label(fleet.label(f.name, f.id), systemImage: "plus.circle.fill")
                            }
                        }
                    }
                }
                Section {
                    Button { settingUp = true } label: { Label("Set up a new Lawnbreak module", systemImage: "wifi.router") }
                } footer: { FootText("Fresh out of the box, or just reset.") }
                Section {
                    TextField("For example 192.168.1.50", text: $address)
                        .keyboardType(.URL).textInputAutocapitalization(.never).autocorrectionDisabled()
                        .submitLabel(.go).onSubmit { add() }
                    TextField("Site (optional), e.g. Smith residence", text: $site)
                        .submitLabel(.go).onSubmit { add() }
                } header: { Text("By address") } footer: {
                    if let error { Text(error).foregroundStyle(Theme.alert) }
                    else { FootText("Ones on this Wi-Fi show up by themselves.") }
                }
                if !Demo.ids.allSatisfy({ fleet.record($0) != nil }) {
                    Section {
                        Button {
                            working = true
                            Task { error = await Demo.add(to: fleet, all: true); working = false; if error == nil { dismiss() } }
                        } label: { Label("Try a demo fleet", systemImage: "building.2") }
                        .disabled(working)
                    }
                }
            }
            .navigationDestination(isPresented: $settingUp) { ModuleSetupView(closeAll: { dismiss() }) }
            .navigationTitle("Add controller")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button("Close") { dismiss() } }
                ToolbarItem(placement: .confirmationAction) {
                    if working { ProgressView() } else {
                        Button("Add") { add() }.disabled(address.isEmpty)
                    }
                }
            }
        }
        .presentationDetents(heights)
    }

    private func add() {
        guard !working, !address.isEmpty else { return }
        endEditing()
        working = true
        Task {
            error = await fleet.addAddress(address)
            if error == nil, !site.isEmpty, let id = fleet.records.last?.id { fleet.setSite(id, site) }
            working = false
            if error == nil { dismiss() }
        }
    }
}
