import CoreImage.CIFilterBuiltins
import SwiftUI
import LawnbreakKit

struct PeopleView: View {
    let controller: ControllerStore
    @State private var list: AccessList?
    @State private var error: String?
    @State private var inviting = false
    @State private var makingKey = false
    @State private var shares: [ICloudInvites.Shared] = []
    @State private var managing: ICloudInvites.Shared?

    var body: some View {
        List {
            if let list {
                Section("People") {
                    ForEach(list.grants.filter { !$0.isAPIKey }) { g in
                        VStack(alignment: .leading, spacing: 3) {
                            HStack {
                                Text(g.name + (g.id == DeviceKey.id ? " (\(Device.this))" : ""))
                                Spacer()
                                StatusPill(text: g.expired ? "Expired" : Role.title(g.role),
                                           color: g.expired ? Theme.alert : g.role == "owner" ? Theme.sproutText : Theme.water)
                            }
                            Text(detail(zones: g.zones, until: g.expires)).font(.lbSmall).foregroundStyle(.secondary)
                        }
                        .swipeActions {
                            if g.id != DeviceKey.id {
                                Button("Remove", role: .destructive) { Task { await remove(g.id) } }
                            }
                        }
                    }
                }
                let keys = list.grants.filter(\.isAPIKey)
                Section {
                    ForEach(keys) { g in
                        VStack(alignment: .leading, spacing: 3) {
                            HStack {
                                Label(g.name, systemImage: "key.horizontal")
                                Spacer()
                                StatusPill(text: g.expired ? "Expired" : Role.title(g.role), color: g.expired ? Theme.alert : Theme.water)
                            }
                            Text(detail(zones: g.zones, until: g.expires) + " · made \(date(g.at))").font(.lbSmall).foregroundStyle(.secondary)
                        }
                        .swipeActions { Button("Revoke", role: .destructive) { Task { await remove(g.id) } } }
                    }
                    Button { makingKey = true } label: { Label("New API key", systemImage: "plus.circle.fill") }
                } header: { Text("Integrations") } footer: {
                    FootText("API keys let Homebridge, Node-RED or your own scripts use this controller, with the role and zones you pick. Swipe to revoke one.")
                }
                if !shares.isEmpty {
                    Section {
                        ForEach(shares) { s in
                            Button { managing = s } label: {
                                VStack(alignment: .leading, spacing: 3) {
                                    Text(s.people.map(\.name).joined(separator: ", ").nonEmpty ?? (s.label.isEmpty ? "Shared" : s.label))
                                        .foregroundStyle(.primary)
                                    Text("\(Role.title(s.role)) · " + (s.people.contains { !$0.accepted } ? "not accepted yet" : "accepted"))
                                        .font(.lbSmall).foregroundStyle(.secondary)
                                }
                            }
                            .swipeActions {
                                Button("Stop sharing", role: .destructive) {
                                    Task { try? await ICloudInvites.stop(s.id, controller: controller); await load() }
                                }
                            }
                        }
                    } header: { Text("Shared through iCloud") } footer: {
                        FootText("Each of their devices joins by itself and shows under People. Stopping a share removes them all.")
                    }
                }
                if !list.invites.isEmpty {
                    Section("Invites not used yet") {
                        ForEach(list.invites) { i in
                            VStack(alignment: .leading, spacing: 3) {
                                Text(i.label.isEmpty ? "Invite" : i.label)
                                Text("\(Role.title(i.role)) · \(detail(zones: i.zones, until: i.access_expires)) · link works until \(date(i.redeem_by))")
                                    .font(.lbSmall).foregroundStyle(.secondary)
                            }
                            .swipeActions {
                                Button("Cancel", role: .destructive) { Task { try? await controller.api?.cancelInvite(i.id); await load() } }
                            }
                        }
                    }
                }
            } else if let error {
                Text(error).foregroundStyle(Theme.alert)
            } else {
                ProgressView()
            }
        }
        .navigationTitle("People")
        .toolbar {
            ToolbarItem(placement: .confirmationAction) {
                Button { inviting = true } label: { Label("Invite", systemImage: "person.badge.plus") }
            }
        }
        .task { await load() }
        .refreshable { await load() }
        .sheet(isPresented: $inviting, onDismiss: { Task { await load() } }) { InviteSheet(controller: controller) }
        .sheet(isPresented: $makingKey, onDismiss: { Task { await load() } }) { NewAPIKeySheet(controller: controller) }
        .sheet(item: $managing, onDismiss: { Task { await DevicePairing.sync(); await load() } }) { s in
            ShareManager(share: s.share) { managing = nil }.ignoresSafeArea()
        }
    }

    private func load() async {
        do { list = try await controller.api?.access(); error = nil } catch { self.error = error.localizedDescription }
        shares = await ICloudInvites.shares(for: controller.id)
    }
    private func remove(_ id: String) async {
        do { try await controller.api?.removeAccess(id) } catch { self.error = error.localizedDescription }
        await load()
    }
    private func detail(zones: [Int], until: Int) -> String {
        (zones.isEmpty ? "All zones" : "Zones " + zones.map(String.init).joined(separator: ", ")) + (until > 0 ? " · until \(date(until))" : "")
    }
    private func date(_ t: Int) -> String { Date(timeIntervalSince1970: TimeInterval(t)).formatted(date: .abbreviated, time: .omitted) }
}

private extension String { var nonEmpty: String? { isEmpty ? nil : self } }
