import CoreLocation
import SwiftUI
import LawnbreakKit

/// Copy a setting from one controller to others: by default the ones at the same site (same town, same rules).
struct ApplyToOthersSheet: View {
    @Environment(FleetStore.self) private var fleet
    @Environment(\.dismiss) private var dismiss
    let source: ControllerStore
    let footer: String
    let apply: (ControllerStore) async throws -> Void
    @State private var chosen: Set<String> = []
    @State private var results: [FleetStore.BulkResult]?
    @State private var working = false

    var body: some View {
        NavigationStack {
            List {
                Section {
                    ForEach(fleet.controllers.filter { $0.id != source.id }, id: \.id) { c in
                        Toggle(isOn: Binding(get: { chosen.contains(c.id) }, set: { if $0 { chosen.insert(c.id) } else { chosen.remove(c.id) } })) {
                            VStack(alignment: .leading, spacing: 1) {
                                Text(c.name)
                                let site = fleet.record(c.id)?.site ?? ""
                                if !site.isEmpty { Text(site).font(.lbCaption).foregroundStyle(.secondary) }
                                if let r = results?.first(where: { $0.id == c.id }) {
                                    Text(r.error ?? "Done").font(.lbCaption).foregroundStyle(r.error == nil ? Theme.sproutText : Theme.alert)
                                }
                            }
                        }
                    }
                } footer: { FootText(footer) }
            }
            .navigationTitle("Use on…")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button(results == nil ? "Cancel" : "Done") { dismiss() } }
                ToolbarItem(placement: .confirmationAction) {
                    if working { ProgressView() } else if results == nil {
                        Button("Apply") { run() }.fontWeight(.semibold).disabled(chosen.isEmpty)
                    }
                }
            }
            .onAppear {
                let site = fleet.record(source.id)?.site ?? ""
                if !site.isEmpty { chosen = Set(fleet.controllers.filter { $0.id != source.id && fleet.record($0.id)?.site == site }.map(\.id)) }
            }
        }
    }

    private func run() {
        working = true
        Task {
            var out: [FleetStore.BulkResult] = []
            for id in chosen {
                guard let c = fleet.stores[id] else { continue }
                do {
                    guard c.api != nil else { throw ModuleError.refused("Not connected") }
                    try await apply(c)
                    out.append(.init(id: id, name: c.name, error: nil))
                } catch { out.append(.init(id: id, name: c.name, error: error.localizedDescription)) }
            }
            results = out
            working = false
        }
    }
}
