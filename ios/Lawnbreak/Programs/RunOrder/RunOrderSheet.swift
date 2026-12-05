import SwiftUI
import LawnbreakKit

struct RunOrderSheet: View {
    @Environment(ControllerStore.self) private var store
    @Environment(\.dismiss) private var dismiss
    @State private var order: [String] = []
    @State private var ownDays: Set<String> = []
    @State private var saving = false
    @State private var error: String?

    private var others: [Program] { store.programs.filter { !order.contains($0.program) } }

    var body: some View {
        NavigationStack {
            List {
                Section {
                    ForEach(order, id: \.self) { l in
                        let p = store.programs.first { $0.program == l }
                        HStack(spacing: 12) {
                            ProgramBadge(letter: l, active: p?.paused == nil).scaleEffect(0.8).frame(width: 36, height: 36)
                            VStack(alignment: .leading, spacing: 2) {
                                Text(p?.title ?? "Program \(l)").font(.lbBody)
                                Text(detail(p, first: l == order.first)).font(.lbCaption).foregroundStyle(.secondary)
                            }
                            if l != order.first {
                                Spacer(minLength: 4)
                                Menu {
                                    Picker("Days", selection: Binding(get: { ownDays.contains(l) },
                                                                      set: { if $0 { ownDays.insert(l) } else { ownDays.remove(l) } })) {
                                        Text("Same days as \(firstName)").tag(false)
                                        Text("Its own days" + (p.map { " (\($0.daysSummary))" } ?? "")).tag(true)
                                    }
                                } label: {
                                    Text(ownDays.contains(l) ? "Own days" : "Same days").font(.lbCaption.weight(.semibold))
                                        .padding(.horizontal, 8).padding(.vertical, 4)
                                        .background(Theme.sproutSoft, in: Capsule()).foregroundStyle(Theme.sproutText)
                                }
                            }
                        }
                    }
                    .onMove { order.move(fromOffsets: $0, toOffset: $1) }
                    .onDelete { order.remove(atOffsets: $0) }
                } header: { Text("In order") } footer: {
                    FootText(order.count < 2
                             ? "Add at least two programs. The first one keeps its start times; the rest start when the one before finishes."
                             : "\(firstName) keeps its start times and days. The others start as soon as the one before finishes, on the same days unless set to their own. Drag to reorder.")
                }
                if !others.isEmpty {
                    Section {
                        ForEach(others) { p in
                            Button { order.append(p.program) } label: {
                                HStack {
                                    Label(p.title, systemImage: "plus.circle.fill")
                                    Spacer()
                                    Text(p.run_times.contains { $0.seconds > 0 } ? p.adjustedTotal.durationText : "No zones")
                                        .font(.lbCaption).foregroundStyle(.secondary)
                                }
                            }
                        }
                    } header: { Text("Add") }
                }
                if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
            }
            .environment(\.editMode, .constant(.active))
            .navigationTitle("Run order")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button("Cancel") { dismiss() } }
                ToolbarItem(placement: .confirmationAction) {
                    if saving { ProgressView() } else {
                        Button("Save") { save() }.fontWeight(.semibold)
                            .disabled((order == store.order && ownDays == Set(store.orderOwnDays)) || order.count == 1 || !store.canCommand)
                    }
                }
            }
        }
        .onAppear { order = store.order; ownDays = Set(store.orderOwnDays) }
    }

    private var firstName: String {
        guard let f = order.first else { return "" }
        return store.programs.first { $0.program == f }?.title ?? "Program \(f)"
    }

    private func detail(_ p: Program?, first: Bool) -> String {
        guard let p else { return "" }
        let dur = p.run_times.contains { $0.seconds > 0 } ? p.adjustedTotal.durationText : "no zones"
        if first {
            let starts = p.editable.startMinutes.map(\.clockText).joined(separator: ", ")
            return starts.isEmpty ? "No start time yet · \(dur)" : "Starts \(starts) · \(dur)"
        }
        return "After the one above · \(dur)"
    }

    private func save() {
        saving = true
        Task {
            let own = order.dropFirst().filter { ownDays.contains($0) }
            if let e = await store.setOrder(order.count < 2 ? [] : order, ownDays: Array(own)) { error = e } else { dismiss() }
            saving = false
        }
    }
}
