import SwiftUI
import LawnbreakKit

struct BulkSheet: View {
    @Environment(FleetStore.self) private var fleet
    @Environment(\.dismiss) private var dismiss

    enum Kind: String, CaseIterable { case rain = "Rain delay", seasonal = "Seasonal", stop = "Stop" }
    @State private var kind: Kind = .rain
    @State private var days = 1
    @State private var pct = 100.0
    @State private var picked: Set<String> = []
    @State private var running = false
    @State private var results: [FleetStore.BulkResult]?

    private var action: FleetStore.BulkAction {
        switch kind {
        case .rain: return .rainDelay(days: days)
        case .seasonal: return .seasonal(pct: Int(pct))
        case .stop: return .stop
        }
    }

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    Picker("Action", selection: $kind) {
                        ForEach(Kind.allCases, id: \.self) { Text($0.rawValue).tag($0) }
                    }
                    .pickerStyle(.segmented)
                    .listRowSeparator(.hidden)
                    switch kind {
                    case .rain:
                        Stepper(days == 0 ? "Clear the rain delay" : "\(days) day\(days == 1 ? "" : "s")", value: $days, in: 0...14)
                    case .seasonal:
                        VStack(alignment: .leading) {
                            HStack {
                                Text("Every program at")
                                Spacer()
                                Text("\(Int(pct))%").monospacedDigit().foregroundStyle(.secondary)
                            }
                            Slider(value: $pct, in: 0...200, step: 5)
                        }
                    case .stop:
                        Text("Stops whatever is watering now. Schedules are untouched.")
                            .font(.lbCaption).foregroundStyle(.secondary)
                    }
                } header: { Text("Do this") }

                Section {
                    ScrollView(.horizontal, showsIndicators: false) {
                        HStack(spacing: 8) {
                            chip("All") { Set(fleet.records.map(\.id)) }
                            ForEach(fleet.siteNames, id: \.self) { s in
                                chip(s) { Set(fleet.records.filter { $0.site == s }.map(\.id)) }
                            }
                            ForEach(fleet.groupNames, id: \.self) { g in
                                chip("#\(g)") { Set(fleet.records.filter { $0.groups.contains(g) }.map(\.id)) }
                            }
                        }
                        .padding(.vertical, 2)
                    }
                    .listRowInsets(EdgeInsets(top: 8, leading: 16, bottom: 8, trailing: 16))
                    ForEach(fleet.records) { r in
                        Button {
                            if picked.contains(r.id) { picked.remove(r.id) } else { picked.insert(r.id) }
                        } label: {
                            HStack {
                                Image(systemName: picked.contains(r.id) ? "checkmark.circle.fill" : "circle")
                                    .foregroundStyle(picked.contains(r.id) ? Theme.sproutText : .secondary)
                                VStack(alignment: .leading, spacing: 1) {
                                    Text(r.name).foregroundStyle(.primary)
                                    if !r.site.isEmpty { Text(r.site).font(.lbSmall).foregroundStyle(.secondary) }
                                }
                                Spacer()
                                if let res = results?.first(where: { $0.id == r.id }) {
                                    Image(systemName: res.error == nil ? "checkmark" : "exclamationmark.triangle.fill")
                                        .foregroundStyle(res.error == nil ? Theme.sproutText : Theme.alert)
                                }
                            }
                        }
                    }
                } header: { Text("On these controllers (\(picked.count))") } footer: {
                    if let results { Text(summary(results)) }
                }
            }
            .navigationTitle("Bulk actions")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button(results == nil ? "Cancel" : "Done") { dismiss() } }
                ToolbarItem(placement: .confirmationAction) {
                    if running { ProgressView() } else {
                        Button("Apply") {
                            running = true
                            Task {
                                results = await fleet.run(action, on: Array(picked))
                                running = false
                            }
                        }
                        .fontWeight(.semibold)
                        .disabled(picked.isEmpty)
                    }
                }
            }
            .onAppear { if picked.isEmpty { picked = Set(fleet.records.map(\.id)) } }
            .onChange(of: kind) { results = nil }
        }
    }

    private func chip(_ title: String, _ ids: @escaping () -> Set<String>) -> some View {
        let set = ids()
        let on = !set.isEmpty && set == picked
        return Button { picked = set; results = nil } label: {
            Text(title).font(.lbStrong)
                .padding(.horizontal, 12).padding(.vertical, 6)
                .foregroundStyle(on ? Theme.onSprout : Theme.sproutText)
                .background(on ? AnyShapeStyle(Theme.sprout) : AnyShapeStyle(Theme.sproutSoft), in: Capsule())
        }
        .buttonStyle(.plain)
    }

    private func summary(_ r: [FleetStore.BulkResult]) -> String {
        let bad = r.filter { $0.error != nil }
        if bad.isEmpty { return "\(action.title): done on all \(r.count)." }
        return "\(action.title): \(r.count - bad.count) of \(r.count) done. " +
            bad.map { "\($0.name): \($0.error!)" }.joined(separator: " · ")
    }
}
