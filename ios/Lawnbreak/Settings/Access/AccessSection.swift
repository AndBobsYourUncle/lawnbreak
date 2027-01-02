import CoreImage.CIFilterBuiltins
import SwiftUI
import LawnbreakKit

struct AccessSection: View {
    @Environment(FleetStore.self) private var fleet
    let controller: ControllerStore
    @Environment(\.openSheet) private var openSheet
    @State private var confirmLeave = false

    var body: some View {
        Section {
            if DeviceKey.notSaved {
                Label("\(Device.This) couldn't save its key, so it will look new next time the app starts. Restart the phone, then the app.",
                      systemImage: "exclamationmark.triangle.fill").foregroundStyle(Theme.sun)
            }
            switch controller.access {
            case .unknown:   // as many rows as last time, so the page doesn't move when it's read
                let last = controller.lastAccess
                if last == "unclaimed" {
                    Label("Checking access…", systemImage: "lock.open").foregroundStyle(.secondary)
                    Label("Claim this controller", systemImage: "key.fill").foregroundStyle(.tertiary)
                } else {
                    LabeledContent("You") { Text("Checking…").foregroundStyle(.secondary) }
                    Group {
                        if last == "owner" {
                            Label("People with access", systemImage: "person.2.fill")
                            Label("Web page", systemImage: "globe")
                        }
                        Label("Activity", systemImage: "list.bullet.rectangle")
                        Text(last == "owner" ? "Reset access…" : "Leave this controller")
                    }
                    .foregroundStyle(.tertiary)
                }
            case .unclaimed:
                Label("Anyone on this Wi-Fi can control it.", systemImage: "lock.open")
                Button { openSheet(.claim(controller, .claim)) } label: { Label("Claim this controller", systemImage: "key.fill") }
            case .mine(let g):
                LabeledContent("You") { Text("\(g.name) · \(Role.title(g.role))").foregroundStyle(.secondary) }
                if g.role == "owner" {
                    NavigationLink { PeopleView(controller: controller) } label: { Label("People with access", systemImage: "person.2.fill") }
                    NavigationLink { WebPageView(controller: controller) } label: { Label("Web page", systemImage: "globe") }
                }
                NavigationLink { ActivityView(controller: controller) } label: { Label("Activity", systemImage: "list.bullet.rectangle") }
                if g.role != "owner" {
                    Button("Leave this controller", role: .destructive) { confirmLeave = true }
                } else {
                    Button("Reset access…", role: .destructive) { openSheet(.claim(controller, .unclaim)) }
                }
            case .none(let why):
                Label(why, systemImage: "lock.fill").foregroundStyle(Theme.alert)
                Text("Ask the owner for an invite link.").font(.lbCaption).foregroundStyle(.secondary)
                Button { openSheet(.claim(controller, .reset)) } label: { Label("I'm the owner and lost my phone", systemImage: "arrow.counterclockwise") }
                Button("Reset access instead…", role: .destructive) { openSheet(.claim(controller, .unclaim)) }
            }
        } header: { Text("Access") } footer: {
            switch controller.access {
            case .unclaimed: Text("Claiming makes \(Device.this) the owner. After that, only phones you invite can control it, each with its own role.")
            case .mine(let g) where !g.zones.isEmpty:
                Text("Your access covers zones \(g.zones.map(String.init).joined(separator: ", "))" + (g.expires > 0 ? ", until \(Date(timeIntervalSince1970: TimeInterval(g.expires)).formatted(date: .abbreviated, time: .omitted))." : "."))
            case .mine(let g) where g.expires > 0:
                Text("Your access ends \(Date(timeIntervalSince1970: TimeInterval(g.expires)).formatted(date: .abbreviated, time: .omitted)).")
            default: EmptyView()
            }
        }
        .confirmationDialog("Leave \(controller.name)?", isPresented: $confirmLeave, titleVisibility: .visible) {
            Button("Leave", role: .destructive) {
                Task {
                    if let id = controller.myGrant?.id { try? await controller.api?.removeAccess(id) }
                    fleet.remove(controller.id)
                }
            }
        } message: { Text("You'll need a new invite to control it again.") }
    }
}

/// Sheets opened from inside a Settings section are shown by the Settings screen itself: a section is rebuilt
/// whenever what it shows is re-read (access in the first seconds after launch, the relay's state), and a sheet
/// attached to it closed along with it (the claim sheet and "Get your own relay" both did: open, close, open).
enum SettingsSheet: Identifiable {
    case claim(ControllerStore, ClaimSheet.Mode)
    case relaySetup(ControllerStore)
    case relayHelp
    var id: String {
        switch self {
        case .claim(let c, let m): return "claim/\(c.id)/\(m)"
        case .relaySetup(let c): return "relay/\(c.id)"
        case .relayHelp: return "relayHelp"
        }
    }
}

extension EnvironmentValues {
    @Entry var openSheet: (SettingsSheet) -> Void = { _ in }
}
