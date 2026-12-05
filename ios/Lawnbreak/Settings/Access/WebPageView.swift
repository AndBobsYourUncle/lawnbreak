import SwiftUI
import LawnbreakKit

/// Settings → Access → Web page: a password for the module's own page, for someone without the app (a partner,
/// an Android phone, a laptop). The page is the "Web page" member of the access list, with a role like anyone.
struct WebPageView: View {
    let controller: ControllerStore
    @State private var state: ModuleAPI.WebState?
    @State private var role = "operator"
    @State private var password = ""
    @FocusState private var againFocused: Bool?
    @State private var again = ""
    @State private var changing = false
    @State private var working = false
    @State private var error: String?
    @State private var confirmOff = false

    private var on: Bool { state?.password_set ?? false }
    /// The module's network name when it has one ("http://pi-tap.local:8080"): it keeps working when the router
    /// hands out a new address. Android's browsers don't always know these names, so the number is shown too.
    private var address: String? { controller.shareHost.map { "http://\($0)" } }
    private var numericAddress: String? {
        guard let ip = controller.ipHost, ip != controller.shareHost, !controller.viaRelay else { return nil }
        return "http://\(ip)"
    }

    var body: some View {
        Form {
            if let state {
                if on && !changing {
                    Section {
                        LabeledContent("Web page") { Text("On").foregroundStyle(Theme.sproutText) }
                        if let address {
                            LabeledContent("Address") {
                                Text(address).textSelection(.enabled).foregroundStyle(.secondary)
                            }
                            if let numericAddress {
                                LabeledContent("On Android") {
                                    Text(numericAddress).textSelection(.enabled).foregroundStyle(.secondary)
                                }
                            }
                            ShareLink(item: address) { Label("Share the address", systemImage: "square.and.arrow.up") }
                        }
                    } footer: {
                        FootText("Anyone with the password can open the page from this Wi-Fi and use \(controller.name) as \(Role.title(state.role).lowercased()). It doesn't work from away from home.")
                    }
                    Section {
                        rolePicker(Binding(get: { role }, set: { r in role = r; saveRole(r) }))
                    } header: { Text("It can") } footer: { FootText(Role.blurb(role) + ". Changes save as you make them.") }
                    Section {
                        Button("Change the password") { password = ""; again = ""; changing = true }
                        Button("Turn off the web page password", role: .destructive) { confirmOff = true }
                    } footer: {
                        FootText("Changing it logs out every browser. Anyone at the controller can also set a new one from the page by turning the dial OFF and back to AUTO three times.")
                    }
                } else {
                    if !on {
                        Section {
                            Text("Give \(controller.name)'s own web page a password, for someone who doesn't have the app: a partner, an Android phone, a laptop. They open the page on your Wi-Fi and log in.")
                                .font(.callout)
                        }
                    }
                    Section {
                        SecureField("Password", text: $password).textContentType(.newPassword)
                            .focused($againFocused, equals: false).submitLabel(.next).onSubmit { againFocused = true }
                        SecureField("Again", text: $again).textContentType(.newPassword)
                            .focused($againFocused, equals: true).submitLabel(.done)
                            .onSubmit { if !working && password.count >= state.min_length && password == again { save() } }
                    } header: { Text(on ? "New password" : "Password") } footer: {
                        FootText("At least \(state.min_length) characters. The page isn't encrypted like the app, so pick one you don't use anywhere else.")
                    }
                    if !on {
                        Section { rolePicker($role) } header: { Text("It can") } footer: { FootText(Role.blurb(role) + ".") }
                    }
                    Section {
                        Button {
                            save()
                        } label: {
                            HStack { Spacer(); if working { ProgressView() } else { Text(on ? "Change password" : "Turn on").fontWeight(.semibold) }; Spacer() }
                        }
                        .disabled(working || password.count < state.min_length || password != again)
                        if changing { Button("Cancel") { endEditing(); password = ""; again = ""; changing = false; error = nil }.frame(maxWidth: .infinity) }
                    }
                }
                if let error { Section { Label(error, systemImage: "exclamationmark.triangle.fill").foregroundStyle(Theme.sun) } }
            } else if let error {
                Section { Text(error).foregroundStyle(Theme.alert) }
            } else {
                Section { HStack { ProgressView(); Text("Reading the settings…").foregroundStyle(.secondary) } }
            }
        }
        .navigationTitle("Web page")
        .navigationBarTitleDisplayMode(.inline)
        .task {
            await load()
            #if DEBUG
            // -debugWebPassword PW: turn it on with this password (sims only, screenshots)
            if let pw = UserDefaults.standard.string(forKey: "debugWebPassword"), controller.id.hasPrefix("sim-"), state?.password_set == false {
                password = pw; again = pw; save()
            }
            #endif
        }
        .confirmationDialog("Turn off the web page password?", isPresented: $confirmOff, titleVisibility: .visible) {
            Button("Turn off", role: .destructive) { turnOff() }
        } message: { Text("Everyone using the page is logged out, and the Web page member is removed from People.") }
    }

    private func rolePicker(_ b: Binding<String>) -> some View {
        Picker("Role", selection: b) {
            ForEach(Role.all.reversed(), id: \.self) { Text(Role.title($0)).tag($0) }
        }
    }

    private func load() async {
        guard let api = controller.api else { error = "Not connected"; return }
        do {
            let s = try await api.web()
            state = s
            if s.password_set { role = s.role }
        } catch {
            self.error = error.localizedDescription.lowercased().contains("not found")
                ? "\(controller.name)'s module needs an update for the web page password." : error.localizedDescription
        }
    }

    private func save() {
        guard let api = controller.api else { return }
        endEditing()
        working = true
        error = nil
        Task {
            do {
                try await api.setWeb(password: password, role: on ? (state?.role ?? role) : role)
                password = ""; again = ""; changing = false
                await load()
            } catch { self.error = error.localizedDescription }
            working = false
        }
    }

    private func saveRole(_ r: String) {
        guard let api = controller.api else { return }
        Task {
            do { try await api.setRole(ModuleAPI.webPageID, role: r); await load() }
            catch { self.error = error.localizedDescription; await load() }
        }
    }

    private func turnOff() {
        guard let api = controller.api else { return }
        Task {
            do { try await api.disableWeb(); await load() } catch { self.error = error.localizedDescription }
        }
    }
}
