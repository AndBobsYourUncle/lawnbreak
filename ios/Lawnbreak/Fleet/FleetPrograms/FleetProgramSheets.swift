import SwiftUI
import LawnbreakKit

struct NewFleetProgramSheet: View {
    @Environment(FleetStore.self) private var fleet
    @Environment(\.dismiss) private var dismiss
    @State private var name = ""
    private let suggestions = ["Lawn", "Beds", "Drip", "Trees", "Shrubs", "Garden"]

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    TextField("Name, e.g. Lawn", text: $name)
                    ScrollView(.horizontal, showsIndicators: false) {
                        HStack(spacing: 8) {
                            ForEach(suggestions.filter { !fleet.tags.contains($0) }, id: \.self) { s in
                                Button(s) { name = s }
                                    .font(.lbStrong)
                                    .padding(.horizontal, 12).padding(.vertical, 6)
                                    .foregroundStyle(name == s ? Theme.onSprout : Theme.sproutText)
                                    .background(name == s ? AnyShapeStyle(Theme.sprout) : AnyShapeStyle(Theme.sproutSoft), in: Capsule())
                                    .buttonStyle(.plain)
                            }
                        }
                    }
                } header: { Text("What does it water?") } footer: {
                    FootText("Next, pick its program on each controller.")
                }
            }
            .navigationTitle("New fleet program")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button("Cancel") { dismiss() } }
                ToolbarItem(placement: .confirmationAction) {
                    NavigationLink("Next") { PickProgramsSheet(tag: name.trimmingCharacters(in: .whitespaces), onDone: { dismiss() }) }
                        .disabled(name.trimmingCharacters(in: .whitespaces).isEmpty)
                }
            }
        }
    }
}

/// Pick programs across the fleet to put into a fleet program.
struct PickProgramsSheet: View {
    @Environment(FleetStore.self) private var fleet
    @Environment(\.dismiss) private var dismiss
    let tag: String
    var onDone: (() -> Void)? = nil
    @State private var picked: Set<String> = []
    @State private var saving = false
    @State private var error: String?

    var body: some View {
        let list = Form {
            ForEach(fleet.controllers.sorted { $0.name < $1.name }, id: \.id) { c in
                Section(c.name) {
                    if c.programs.isEmpty { Text("Programs not read yet").foregroundStyle(.secondary) }
                    ForEach(c.programs) { p in
                        let key = c.id + "/" + p.program
                        let zones = p.run_times.filter { $0.seconds > 0 }
                        Button {
                            if picked.contains(key) { picked.remove(key) } else { picked.insert(key) }
                        } label: {
                            HStack {
                                Image(systemName: picked.contains(key) ? "checkmark.circle.fill" : "circle")
                                    .foregroundStyle(picked.contains(key) ? Theme.sproutText : .secondary)
                                VStack(alignment: .leading, spacing: 2) {
                                    Text(p.title).foregroundStyle(.primary)
                                    Text(zones.isEmpty ? "No zones" : zones.map(\.name).joined(separator: ", "))
                                        .font(.lbSmall).foregroundStyle(.secondary).lineLimit(1)
                                }
                                Spacer()
                                if let t = p.fleetTag, t != tag { Text(t).font(.lbSmallStrong).foregroundStyle(Theme.sproutText) }
                            }
                        }
                        .disabled(zones.isEmpty)
                    }
                }
            }
            if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
        }
        .navigationTitle("Programs for \(tag)")
        .navigationBarTitleDisplayMode(.inline)
        .toolbar {
            ToolbarItem(placement: .confirmationAction) {
                if saving { ProgressView() } else {
                    Button("Add \(picked.count)") {
                        saving = true
                        Task {
                            for key in picked.sorted() {
                                let parts = key.split(separator: "/").map(String.init)
                                if let e = await fleet.setTag(parts[0], parts[1], tag) { error = e }
                            }
                            if fleet.plans[tag] == nil { fleet.savePlan(fleet.plan(tag)) }
                            saving = false
                            if error == nil { onDone?(); dismiss() }
                        }
                    }
                    .fontWeight(.semibold)
                    .disabled(picked.isEmpty)
                }
            }
        }
        .onAppear {
            picked = Set(fleet.members(tag).map { $0.controller.id + "/" + $0.program.program })
        }
        if onDone == nil { NavigationStack { list } } else { list }
    }
}
