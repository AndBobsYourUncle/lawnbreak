import CoreImage.CIFilterBuiltins
import SwiftUI
import LawnbreakKit

struct InviteSheet: View {
    @Environment(\.dismiss) private var dismiss
    let controller: ControllerStore
    @State private var label = ""
    @State private var role = "operator"
    @State private var allZones = true
    @State private var zones: Set<Int> = []
    @State private var days = 0
    @State private var link: URL?
    @State private var error: String?
    @State private var working = false

    var body: some View {
        NavigationStack {
            Form {
                if let link {
                    Section {
                        VStack(spacing: 14) {
                            QRCode(text: link.absoluteString).frame(width: 220, height: 220)
                            Text("Scan with their camera, or send the link.").font(.lbCaption).foregroundStyle(.secondary)
                            ShareLink(item: link, subject: Text("Lawnbreak invite"),
                                      message: Text("Here's access to \(controller.name) in Lawnbreak. Open this on your iPhone, on the same Wi-Fi as the controller:")) {
                                Label("Send invite link", systemImage: "square.and.arrow.up")
                            }
                            .buttonStyle(.borderedProminent).tint(Theme.sprout).foregroundStyle(Theme.onSprout)
                        }
                        .frame(maxWidth: .infinity)
                        .padding(.vertical, 8)
                    } footer: {
                        FootText(controller.canUseRelay ? "Works once, within 7 days, from anywhere." : "Works once, within 7 days. They need to be on the controller's Wi-Fi to join, unless you turn on remote access first.")
                    }
                } else {
                    Section {
                        TextField("Who is it for? e.g. Maria (gardener)", text: $label)
                    }
                    Section {
                        Picker("Role", selection: $role) {
                            ForEach(Role.all, id: \.self) { Text(Role.title($0)).tag($0) }
                        }
                        Text(Role.blurb(role)).font(.lbCaption).foregroundStyle(.secondary)
                    }
                    if role == "operator" || role == "viewer" {
                        Section {
                            Toggle("All zones", isOn: $allZones)
                            if !allZones, let zs = controller.status?.zones {
                                ForEach(zs.filter { !$0.isHidden }) { z in
                                    Button {
                                        if zones.contains(z.zone) { zones.remove(z.zone) } else { zones.insert(z.zone) }
                                    } label: {
                                        HStack {
                                            Image(systemName: zones.contains(z.zone) ? "checkmark.circle.fill" : "circle")
                                                .foregroundStyle(zones.contains(z.zone) ? Theme.sproutText : .secondary)
                                            Text(z.name).foregroundStyle(.primary)
                                        }
                                    }
                                }
                            }
                        } footer: { FootText("Limit them to some zones, say the front beds only.") }
                    }
                    Section {
                        Picker("Access for", selection: $days) {
                            Text("No end date").tag(0)
                            Text("1 day").tag(1)
                            Text("1 week").tag(7)
                            Text("30 days").tag(30)
                            Text("1 year").tag(365)
                        }
                    }
                    Section {
                        // only the person it's shared with can open it, and it covers all their Apple devices
                        ShareLink(item: AccessShareItem(terms: terms),
                                  preview: SharePreview("\(controller.name) in Lawnbreak", image: Image("LaunchMark"))) {
                            Label("Share with iCloud", systemImage: "person.crop.circle.badge.plus").fontWeight(.semibold)
                        }
                        .disabled(!canCreate)
                        Button { Task { await create() } } label: { Label("Make an invite link", systemImage: "link") }
                            .disabled(!canCreate || working)
                    } footer: {
                        FootText("iCloud: only the person you share with can use it, on all their iPhones, iPads and Macs. A link works for whoever opens it first, on one device.")
                    }
                    if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
                }
            }
            .navigationTitle("Invite")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button(link == nil ? "Cancel" : "Done") { dismiss() } }
                if link == nil && working {
                    ToolbarItem(placement: .confirmationAction) { ProgressView() }
                }
            }
        }
    }

    private var canCreate: Bool { allZones || zones.count > 0 || !(role == "operator" || role == "viewer") }
    private var terms: ICloudInvites.Terms {
        .init(controllerID: controller.id, controllerName: controller.name, role: role,
              zones: (role == "operator" || role == "viewer") && !allZones ? zones.sorted() : [], days: days, label: label)
    }

    private func create() async {
        guard let api = controller.api, let base = controller.moduleURL else { error = "Not connected"; return }
        working = true
        defer { working = false }
        do {
            let z = (role == "operator" || role == "viewer") && !allZones ? zones.sorted() : []
            let inv = try await api.createInvite(role: role, zones: z, accessDays: days, label: label)
            link = Invitation.link(base: base, invite: inv, fallbackID: controller.id)
        } catch { self.error = error.localizedDescription }
    }
}

struct QRCode: View {
    let text: String
    var body: some View {
        if let img = Self.make(text) {
            Image(uiImage: img).interpolation(.none).resizable().scaledToFit()
                .padding(10).background(.white, in: RoundedRectangle(cornerRadius: 14, style: .continuous))
        }
    }
    static func make(_ s: String) -> UIImage? {
        let f = CIFilter.qrCodeGenerator()
        f.message = Data(s.utf8)
        f.correctionLevel = "M"
        guard let out = f.outputImage, let cg = CIContext().createCGImage(out, from: out.extent) else { return nil }
        return UIImage(cgImage: cg)
    }
}
