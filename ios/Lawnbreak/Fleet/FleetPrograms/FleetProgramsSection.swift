import SwiftUI
import LawnbreakKit

/// Fleet section: one card per fleet program ("Lawn"), and a way to make one.
struct FleetProgramsSection: View {
    @Environment(FleetStore.self) private var fleet
    @State private var creating = false

    var body: some View {
        SectionTitle(text: "Fleet programs", trailing: AnyView(
            Button { creating = true } label: { Label("New", systemImage: "plus") }
                .font(.lbStrong)))
        if fleet.tags.isEmpty {
            Card {
                VStack(alignment: .leading, spacing: 6) {
                    Text("Water the same kind of area on the same schedule everywhere.").font(.lbStrong)
                    Text("Tag the lawn program on each controller as Lawn, then set its days and a finish-by time once. Each controller keeps its own zones and run times and works out its own start.")
                        .font(.lbCaption).foregroundStyle(.secondary)
                }
            }
        }
        VStack(spacing: 10) {
            ForEach(fleet.tags, id: \.self) { tag in
                NavigationLink(value: tag) { FleetProgramCard(tag: tag) }.buttonStyle(.plain)
            }
        }
        .sheet(isPresented: $creating) { NewFleetProgramSheet() }
    }
}

struct FleetProgramCard: View {
    @Environment(FleetStore.self) private var fleet
    let tag: String

    var body: some View {
        let plan = fleet.plan(tag)
        let ms = fleet.members(tag)
        let changed = ms.filter { !$0.program.followsFleet }.count
        Card(padding: 14) {
            HStack(spacing: 12) {
                Text(String(tag.prefix(1)))
                    .font(Theme.display(22, relativeTo: .title3))
                    .foregroundStyle(Theme.onSprout)
                    .frame(width: 44, height: 44)
                    .background(Theme.sprout, in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                VStack(alignment: .leading, spacing: 3) {
                    HStack(spacing: 8) {
                        Text(tag).font(.lbCardTitle)
                        Spacer(minLength: 4)
                        if changed > 0 && fleet.plans[tag] != nil {
                            StatusPill(text: "\(changed) changed", color: Theme.sun)
                        } else if fleet.plans[tag] != nil {
                            StatusPill(text: "In step", color: Theme.sproutText)
                        }
                    }
                    Text("\(plan.daysSummary) · \(plan.timingSummary)").font(.lbCaption).foregroundStyle(.secondary)
                    Text("\(ms.count) program\(ms.count == 1 ? "" : "s") on \(Set(ms.map(\.controller.id)).count) controller\(Set(ms.map(\.controller.id)).count == 1 ? "" : "s")"
                         + (plan.seasonal.map { " · \($0)%" } ?? ""))
                        .font(.lbCaption).foregroundStyle(.secondary)
                }
                Image(systemName: "chevron.right").font(.footnote.weight(.semibold)).foregroundStyle(.tertiary)
            }
        }
    }
}
