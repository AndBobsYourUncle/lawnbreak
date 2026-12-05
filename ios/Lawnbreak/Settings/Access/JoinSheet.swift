import CoreImage.CIFilterBuiltins
import SwiftUI
import LawnbreakKit

/// lawnbreak://join?u=<module address>&id=<module id>&n=<name>&s=<secret>
struct Invitation: Identifiable, Equatable {
    let url: URL
    let moduleID: String
    let name: String
    let secret: String
    let relay: String?     // set when the owner has remote access on
    let box: String?
    var id: String { secret }

    init?(_ link: URL) {
        guard link.scheme == "lawnbreak", link.host == "join",
              let q = URLComponents(url: link, resolvingAgainstBaseURL: false)?.queryItems,
              let u = q.first(where: { $0.name == "u" })?.value.flatMap(URL.init(string:)),
              let s = q.first(where: { $0.name == "s" })?.value else { return nil }
        url = u
        secret = s
        moduleID = q.first(where: { $0.name == "id" })?.value ?? u.host() ?? ""
        name = q.first(where: { $0.name == "n" })?.value ?? "Lawnbreak"
        relay = q.first(where: { $0.name == "r" })?.value
        box = q.first(where: { $0.name == "b" })?.value
    }

    /// The link for a new invite: lawnbreak://join?u=…&id=…&n=…&s=…, plus the relay and its key when remote access
    /// is on, so it also works away from home.
    static func link(base: URL, invite inv: CreatedInvite, fallbackID: String) -> URL? {
        var c = URLComponents()
        c.scheme = "lawnbreak"
        c.host = "join"
        c.queryItems = [.init(name: "u", value: base.absoluteString), .init(name: "id", value: inv.info.id ?? fallbackID),
                        .init(name: "n", value: inv.info.name), .init(name: "s", value: inv.secret)]
        if let r = inv.info.relay, !r.isEmpty, let b = inv.info.box {
            c.queryItems! += [.init(name: "r", value: r), .init(name: "b", value: b)]
        }
        return c.url
    }

    /// Joins with this device's key: on the controller's network, else through its relay if the invite has one.
    func redeem(name: String) async throws -> Redeemed {
        do {
            return try await ModuleAPI(base: url).redeem(secret: secret, name: name)
        } catch let e as URLError {
            guard let relay = relay.flatMap(URL.init(string:)), let b = box.flatMap(Data.init(hexString:)) else { throw e }
            let tunnel = RelayTunnel(relay: relay, moduleID: moduleID, box: b)
            defer { Task { await tunnel.close() } }
            return try await ModuleAPI(base: url, tunnel: tunnel).redeem(secret: secret, name: name)
        }
    }
}

struct JoinSheet: View {
    @Environment(FleetStore.self) private var fleet
    @Environment(\.dismiss) private var dismiss
    let invitation: Invitation
    var opened: (String) -> Void
    @State private var name = Me.name
    @State private var error: String?
    @State private var working = false
    @State private var joined: Redeemed?

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    HStack(spacing: 14) {
                        LawnbreakMark(scheme: .dark, small: true).frame(width: 44, height: 44)
                            .background(Theme.night, in: RoundedRectangle(cornerRadius: 10, style: .continuous))
                        VStack(alignment: .leading) {
                            Text(invitation.name).font(.lbCardTitle)
                            Text("You've been invited to this controller.").font(.lbCaption).foregroundStyle(.secondary)
                        }
                    }
                }
                if let joined {
                    Section {
                        Label("You're in, as \(Role.title(joined.you.role).lowercased()).", systemImage: "checkmark.circle.fill")
                            .foregroundStyle(Theme.sproutText)
                        Text(Role.blurb(joined.you.role)).font(.lbCaption).foregroundStyle(.secondary)
                    }
                } else {
                    Section {
                        TextField("Your name", text: $name).textContentType(.name)
                            .submitLabel(.join)
                            .onSubmit { if !working && !name.trimmingCharacters(in: .whitespaces).isEmpty { Task { await join() } } }
                    } footer: { FootText("The owner and the activity log see this name.") }
                    if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
                }
            }
            .navigationTitle("Join")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button(joined == nil ? "Cancel" : "Done") { dismiss() } }
                if joined == nil {
                    ToolbarItem(placement: .confirmationAction) {
                        if working { ProgressView() } else {
                            Button("Join") { Task { await join() } }.fontWeight(.semibold)
                                .disabled(name.trimmingCharacters(in: .whitespaces).isEmpty)
                        }
                    }
                } else {
                    ToolbarItem(placement: .confirmationAction) {
                        Button("Open") { opened(joined!.info.id ?? invitation.moduleID); dismiss() }.fontWeight(.semibold)
                    }
                }
            }
        }
    }

    private func join() async {
        working = true
        defer { working = false }
        Me.name = name.trimmingCharacters(in: .whitespaces)
        do {
            let r = try await invitation.redeem(name: Me.name)
            fleet.add(FleetStore.Found(id: r.info.id ?? invitation.moduleID, name: r.info.name, url: invitation.url,
                                       box: r.info.box ?? invitation.box, relay: r.info.relay ?? invitation.relay))
            joined = r
        } catch {
            self.error = (error as? URLError) != nil
                ? "Couldn't reach \(invitation.name). Join on the same Wi-Fi as the controller, or ask the owner to turn on remote access."
                : error.localizedDescription
        }
    }
}
