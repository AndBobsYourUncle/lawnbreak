import SwiftUI
import LawnbreakKit

/// Title-bar menu for switching which controller Today, Programs and Settings show.
struct ControllerSwitcher: ToolbarContent {
    @Environment(FleetStore.self) private var fleet
    var body: some ToolbarContent {
        ToolbarItem(placement: .topBarTrailing) {
            if fleet.records.count > 1 {
                Menu {
                    ForEach(fleet.sites, id: \.name) { site in
                        Section(site.name) {
                            ForEach(site.controllers, id: \.id) { c in
                                Button { fleet.selectedID = c.id } label: {
                                    if c.id == fleet.selectedID { Label(c.name, systemImage: "checkmark") } else { Text(c.name) }
                                }
                            }
                        }
                    }
                } label: {
                    Label("Switch controller", systemImage: "arrow.left.arrow.right.circle")
                }
            }
        }
    }
}
