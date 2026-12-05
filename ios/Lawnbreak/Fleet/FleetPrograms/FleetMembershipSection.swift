import SwiftUI
import LawnbreakKit

/// In a controller's program editor: which fleet program this belongs to, and whether it's in step.
struct FleetMembershipSection: View {
    @Environment(FleetStore.self) private var fleet
    @Environment(ControllerStore.self) private var store
    let program: Program

    var body: some View {
        Section {
            Picker("Fleet program", selection: Binding(
                get: { program.fleetTag ?? "" },
                set: { t in Task { _ = await store.setTag(program.program, t) } })) {
                Text("None").tag("")
                ForEach(fleet.tags, id: \.self) { Text($0).tag($0) }
            }
            if let tag = program.fleetTag {
                let plan = fleet.plan(tag)
                if program.followsFleet {
                    Label("Follows \(tag): \(plan.daysSummary), \(plan.timingSummary)", systemImage: "checkmark.circle.fill")
                        .font(.lbCaption).foregroundStyle(Theme.sproutText)
                } else {
                    Label("Its schedule differs from \(tag) (\(plan.daysSummary), \(plan.timingSummary)). Apply \(tag) in the Fleet tab to bring it back in step.",
                          systemImage: "exclamationmark.circle.fill")
                        .font(.lbCaption).foregroundStyle(Theme.sun)
                }
            }
        } header: { Text("Fleet") } footer: {
            FootText("Zones and run times stay yours. The fleet program sets the days and times.")
        }
    }
}
