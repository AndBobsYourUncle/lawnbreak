import AuthenticationServices
import SwiftUI
import LawnbreakKit

/// Remote access in one sign-in, one tap and one paste: the app installs the relay on the owner's own free
/// Cloudflare account (LawnbreakKit/CloudflareRelay.swift) and points the module at it. Nobody else's server is
/// in between, and the key is used once and dropped.
struct RelaySetupSheet: View {
    @Environment(\.dismiss) private var dismiss
    // Cloudflare in the system's sign-in browser (ASWebAuthenticationSession): it shares Safari's cookies, so the
    // owner is usually already signed in (to Cloudflare, or Google), AutoFill and passkeys work, and the app can't
    // see inside. (Safari's in-app view keeps its own cookies, so nobody was ever signed in there.)
    /// The token page closes by itself once the token is copied (CloudflareBrowser); the Workers page when closed.
    @State private var justCopied = false
    @State private var haveKey = false   // came by "I already have a key": no how-to-make-one steps
    private func openCloudflare(_ url: URL, closeOnCopy: Bool = true) async {
        justCopied = await CloudflareBrowser.open(url, closeOnCopy: closeOnCopy) == .copied
    }
    let controller: ControllerStore

    private enum Phase: Equatable { case intro, paste, working, pickAccount([CloudflareRelay.Account]), needsWorkers, done(String, Bool), failed(String) }
    @State private var account: CloudflareRelay.Account?   // chosen when the key reaches several accounts
    @State private var phase = Phase.intro
    @State private var key = ""
    @State private var step: Int = -1          // CloudflareRelay.Step.rawValue, then 3 = connecting the controller

    private let steps = CloudflareRelay.Step.allCases.map(\.title) + ["Connecting the controller"]

    var body: some View {
        NavigationStack {
            Form {
                switch phase {
                case .intro: intro
                case .paste: paste
                case .working: progress
                case .pickAccount(let list):
                    Section {
                        ForEach(list) { a in
                            Button { account = a; Task { await install() } } label: {
                                HStack { Text(a.name).foregroundStyle(.primary); Spacer(); Image(systemName: "chevron.right").foregroundStyle(.tertiary) }
                            }
                        }
                    } header: { Text("Which Cloudflare account?") } footer: {
                        FootText("That key reaches more than one account. Pick your own: the relay goes there.")
                    }
                case .needsWorkers:
                    Section {
                        Text("One more step on Cloudflare").font(.lbCardTitle)
                        Text("Your account is new, so it doesn't have its Workers address yet. Cloudflare makes it the first time you open its Workers page. Open it, then tap Cancel at the top: setup carries on by itself.")
                            .font(.callout)
                    }
                    Section {
                        Button { Task { await openCloudflare(CloudflareRelay.workersPage, closeOnCopy: false); await install() } } label: {
                            HStack { Spacer(); Text("Open Workers on Cloudflare").fontWeight(.semibold); Spacer() }
                        }
                    }
                case .done(let host, let connected): done(host, connected)
                case .failed(let why):
                    Section { Label(why, systemImage: "exclamationmark.triangle.fill").foregroundStyle(Theme.sun) }
                    Section {
                        Button("Try again") { Task { await install() } }.disabled(key.isEmpty)
                        Button("Paste a different key") { key = ""; account = nil; phase = .paste }
                    }
                }
            }
            .navigationTitle("Remote access")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    if case .done = phase { Button("Done") { key = ""; dismiss() } } else if phase != .working { Button("Cancel") { key = ""; account = nil; dismiss() } }
                }
            }
            .interactiveDismissDisabled(phase == .working)

            #if DEBUG
            .task { if UserDefaults.standard.bool(forKey: "debugRelayPaste") { phase = .paste } }   // screenshots of step 2
            .task {
                if UserDefaults.standard.bool(forKey: "debugRelayCloudflare") {
                    await openCloudflare(CloudflareRelay.tokenPage)
                    print("debugRelay: browser closed, copied =", justCopied)
                    if phase == .intro { phase = .paste }
                }
            }
            #endif
        }
    }

    private var intro: some View {
        Group {
            Section {
                VStack(alignment: .leading, spacing: 10) {
                    Image(systemName: "antenna.radiowaves.left.and.right").font(.system(size: 34)).foregroundStyle(Theme.sproutText)
                    Text("Reach \(controller.name) from anywhere").font(Theme.display(24))
                    Text("Your own private relay, on a free Cloudflare account. The app sets it up for you.").font(.callout)
                }
                .padding(.vertical, 6)
            }
            Section {
                Label("End-to-end encrypted: nobody, Cloudflare or us, can see or change anything.", systemImage: "lock.fill")
                Label("Free, and yours: no subscription, no Lawnbreak server.", systemImage: "checkmark.seal.fill")
                Label("About a minute: sign in, tap Create, paste.", systemImage: "clock")
            }
            .font(.callout)
            Section {
                Button {
                    Task { await openCloudflare(CloudflareRelay.tokenPage); phase = .paste }
                } label: {
                    HStack { Spacer(); Text("Connect Cloudflare").fontWeight(.semibold); Spacer() }
                }
                Button("I already have a key") { haveKey = true; phase = .paste }.frame(maxWidth: .infinity)
            } footer: {
                FootText("Cloudflare opens here, with the key filled in. Copy it and you're back here.")
            }
        }
    }

    private var paste: some View {
        Group {
            if !justCopied && !haveKey { Section {
                step(1, "Sign in to Cloudflare, or create a free account.")
                step(2, "Scroll down, tap Continue to summary, then Create Token.")
                step(3, "Tap Copy: this comes back by itself.")
            } header: { Text("On Cloudflare") } }
            Section {
                if justCopied { Label("Token copied", systemImage: "checkmark.circle.fill").foregroundStyle(Theme.sproutText) }
                else if haveKey { Text("Paste your Cloudflare token (it needs Workers Scripts: Edit).").font(.callout) }
                SecureField("Paste the token", text: $key).textInputAutocapitalization(.never).autocorrectionDisabled().font(.lbData)
                PasteButton(payloadType: String.self) { strings in
                    key = strings.first?.trimmingCharacters(in: .whitespacesAndNewlines) ?? key
                    if key.count >= 30 { Task { await install() } }   // a token: set up straight away
                }
                .labelStyle(.titleAndIcon)
            } footer: {
                FootText(justCopied ? "Tap Paste: setup starts straight away. The token is used once, then forgotten."
                                    : "Used once to install your relay, then forgotten.")
            }
            Section {
                Button { Task { await install() } } label: {
                    HStack { Spacer(); Text("Set up").fontWeight(.semibold); Spacer() }
                }
                .disabled(key.trimmingCharacters(in: .whitespaces).count < 20)
                Button(haveKey ? "Make a new token on Cloudflare" : "Open Cloudflare again") { haveKey = false; Task { await openCloudflare(CloudflareRelay.tokenPage) } }.frame(maxWidth: .infinity)
            }
        }
    }

    private var progress: some View {
        Section {
            ForEach(Array(steps.enumerated()), id: \.offset) { i, title in
                HStack(spacing: 12) {
                    Group {
                        if i < step { Image(systemName: "checkmark.circle.fill").foregroundStyle(Theme.sproutText) }
                        else if i == step { ProgressView() }
                        else { Image(systemName: "circle").foregroundStyle(.tertiary) }
                    }
                    .frame(width: 22)
                    Text(title).foregroundStyle(i <= step ? .primary : .secondary)
                }
            }
        } footer: {
            FootText(step == 2 ? "A new Cloudflare address can take a minute to start working. If it takes longer, the controller connects by itself when it's ready."
                               : "This takes about a minute. Keep the app open.")
        }
    }

    private func done(_ host: String, _ connected: Bool) -> some View {
        Section {
            VStack(spacing: 10) {
                LawnbreakMark(scheme: .dark, spraying: true).frame(width: 72, height: 72)
                Text(connected ? "Connected" : "Installed").font(Theme.display(26))
                Text(connected ? "\(controller.name) is reachable from anywhere, through your relay."
                               : "\(controller.name) will connect to your relay within a few minutes. A new Cloudflare address can take a moment to appear.")
                    .multilineTextAlignment(.center).foregroundStyle(.secondary)
                Text(host).font(.lbData).foregroundStyle(.secondary)
            }
            .frame(maxWidth: .infinity).padding(.vertical, 10)
        }
    }

    private func step(_ n: Int, _ text: String) -> some View {
        HStack(alignment: .firstTextBaseline, spacing: 10) {
            Text("\(n)").font(.lbStrong).foregroundStyle(Theme.sproutText).frame(width: 18)
            Text(text).font(.callout)
        }
    }

    private func install() async {
        guard let api = controller.api else { phase = .failed("Not connected to \(controller.name)."); return }
        phase = .working
        step = 0
        do {
            if account == nil {   // which account: the only one, or the owner picks
                let all = try await CloudflareRelay.accounts(token: key)
                if all.count > 1 { phase = .pickAccount(all); return }
                account = all.first
            }
            let url = try await CloudflareRelay.install(token: key, account: account) { s in await MainActor.run { step = s.rawValue } }
            key = ""
            step = 3
            _ = try await api.setRelay(url.absoluteString)
            controller.update(box: nil, relay: url.absoluteString)
            var connected = false
            for _ in 0..<40 where !connected {   // up to 20 s; a brand-new workers.dev name can take longer
                try? await Task.sleep(for: .milliseconds(500))
                connected = (try? await api.relayState())?.connected ?? false
            }
            step = 4
            phase = .done(url.host() ?? url.absoluteString, connected)
        } catch is CloudflareRelay.NeedsWorkersPage {
            phase = .needsWorkers   // keep the key: setup carries on after the Workers page
        } catch {
            phase = .failed(error.localizedDescription)   // the key stays (in memory only) for Try again
        }
    }
}
