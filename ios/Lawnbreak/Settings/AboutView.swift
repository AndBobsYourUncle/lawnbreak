import SwiftUI
import LawnbreakKit

/// About Lawnbreak: what it is, the privacy promise, links, and credits.
struct AboutView: View {
    private var version: String {
        let v = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? ""
        let b = Bundle.main.object(forInfoDictionaryKey: "CFBundleVersion") as? String ?? ""
        return "\(v) (\(b))"
    }

    var body: some View {
        Form {
            Section {
                VStack(spacing: 10) {
                    LawnbreakLockup(size: 34)
                    Text("Your sprinklers, off the leash.")
                        .font(Theme.display(18, bold: false, relativeTo: .headline))
                        .foregroundStyle(.secondary)
                }
                .frame(maxWidth: .infinity)
                .padding(.vertical, 18)
                .listRowBackground(Color.clear)
            }

            Section("What it is") {
                Text("A small module that plugs into the controller already on your wall, and this app. Your schedules stay in the controller, so watering carries on even if the app, the module or the Wi-Fi is down.")
            }

            Section {
                Label("No account. Nothing to sign up for.", systemImage: "person.crop.circle.badge.xmark")
                Label("No Lawnbreak cloud. The app talks to your controllers directly, or through your own relay and iCloud when you turn those on.", systemImage: "icloud.slash")
                Label("No tracking or analytics in this app.", systemImage: "eye.slash")
            } header: { Text("Privacy") }

            Section {
                Link(destination: URL(string: "https://lawnbreak.com")!) {
                    Label("lawnbreak.com", systemImage: "safari")
                }
                Link(destination: URL(string: "https://lawnbreak.com/privacy")!) {
                    Label("Privacy policy", systemImage: "hand.raised")
                }
            }

            Section {
                credit("Bricolage Grotesque", "The Bricolage Grotesque Project Authors")
                credit("Instrument Sans", "The Instrument Sans Project Authors")
                credit("JetBrains Mono", "The JetBrains Mono Project Authors")
            } header: { Text("Fonts") } footer: {
                FootText("Used under the SIL Open Font License 1.1. The licence ships inside the app.")
            }

            Section {
                credit("micro-ecc", "© 2014 Kenneth MacKay. BSD 2-Clause licence. Checks every signed request.")
                credit("OpenSSL", "The OpenSSL Project. Apache License 2.0. Encrypted connections on the Raspberry Pi module.")
            } header: { Text("In the module") } footer: {
                FootText("The app's demo runs the module's own code, micro-ecc included.")
            }

            Section {
                credit("adidooo", "Whose public work on the ESP-Me3's link (the handshake and the command table) made this possible. Their tools are MIT licensed.")
            } header: { Text("Thanks") }

            Section {
                LabeledContent("Version", value: version)
            } footer: {
                FootText("© 2026 Lawnbreak™. Lawnbreak and its mark are trademarks. Not made by or affiliated with Rain Bird. Rain Bird and ESP-Me3 are trademarks of Rain Bird Corporation, named here only to say what Lawnbreak works with.")
            }
        }
        .navigationTitle("About")
        .navigationBarTitleDisplayMode(.inline)
    }

    private func credit(_ name: String, _ by: String) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(name)
            Text(by).font(.lbSmall).foregroundStyle(.secondary)
        }
    }
}
