import SwiftUI
import UniformTypeIdentifiers
import LawnbreakKit

/// Save everything a module keeps to a file, and put it on another module (docs/moving-a-module.md). The new one becomes
/// the old one to every phone, so nobody is invited again.
struct BackupView: View {
    @Environment(FleetStore.self) private var fleet
    @Environment(\.dismiss) private var dismiss
    let controller: ControllerStore
    @State private var info: ModuleInfo?
    @State private var problem: String?          // why neither can be done here
    @State private var password = ""
    @State private var again = ""
    @State private var working: String?
    @State private var file: BackupFile?
    @State private var saving = false
    @State private var saved = false
    @State private var choosing = false
    @State private var chosen: Data?
    @State private var opened: ModuleBackup?
    @State private var confirming = false
    @State private var asking = false           // the file's password
    @State private var note = ""
    @State private var moved: String?            // done: what to say
    @State private var error: String?

    var body: some View {
        Form {
            if let moved {
                Section {
                    Label(moved, systemImage: "checkmark.circle.fill").foregroundStyle(Theme.sproutText)
                    Button("Done") { finish() }
                }
            } else if let working {
                Section { HStack(spacing: 10) { ProgressView(); Text(working) } }
            } else if let problem {
                Section { Text(problem).foregroundStyle(.secondary) }
            } else if info != nil {
                save
                if info?.supports("restore") == true { restore }
            } else {
                Section { HStack(spacing: 10) { ProgressView(); Text("Checking the module…") } }
            }
        }
        .navigationTitle("Backup and move")
        .navigationBarTitleDisplayMode(.inline)
        .navigationBarBackButtonHidden(working != nil || moved != nil)
        .task { await check() }
        .fileExporter(isPresented: $saving, document: file, contentType: .json, defaultFilename: file?.name ?? "Lawnbreak backup") { r in
            file = nil
            switch r {
            case .success: saved = true; password = ""; again = ""
            case .failure(let e): error = e.localizedDescription
            }
        }
        .fileImporter(isPresented: $choosing, allowedContentTypes: [.json]) { r in
            switch r {
            case .success(let url): read(url)
            case .failure(let e): error = e.localizedDescription
            }
        }
        .confirmationDialog("Replace everything on this module?", isPresented: $confirming, titleVisibility: .visible) {
            Button("Restore \(opened?.name ?? "")", role: .destructive) { Task { await move() } }
        } message: { Text("It becomes \(opened?.name ?? "the old module"). Keep the old module unplugged from now on.") }
        .alert("Backup password", isPresented: $asking) {
            SecureField("Password", text: $password)
            Button("Cancel", role: .cancel) { password = ""; chosen = nil }
            Button("Open") { Task { await open() } }
        } message: { Text(note) }
        .alert("That didn't work", isPresented: Binding(get: { error != nil }, set: { if !$0 { error = nil } })) {
            Button("OK", role: .cancel) {}
        } message: { Text(error ?? "") }
    }

    // MARK: saving

    private var save: some View {
        Section {
            SecureField("Password for the file", text: $password).textContentType(.newPassword)
            SecureField("Again", text: $again).textContentType(.newPassword)
            Button { Task { await makeFile() } } label: { Label("Save a backup", systemImage: "square.and.arrow.down") }
                .disabled(password.count < ModuleBackup.minPassword || password != again)
        } header: { Text("Save") } footer: {
            FootText(saved ? "Saved. Don't lose the password."
                     : !again.isEmpty && password != again ? "Those don't match."
                     : !password.isEmpty && password.count < ModuleBackup.minPassword ? "\(ModuleBackup.minPassword) characters or more."
                     : "Access, settings, history and photos.")
        }
    }

    private func makeFile() async {
        guard let api = direct else { return }
        working = "Reading the module…"
        defer { working = nil }
        do {
            let b = try await api.backup(), pw = password
            let data = try await Task.detached { try b.file(password: pw) }.value
            let day = Date().formatted(.iso8601.year().month().day())
            file = BackupFile(data: data, name: "\(b.name.replacingOccurrences(of: "/", with: "-")) backup \(day)")
            saving = true
        } catch { self.error = error.localizedDescription }
    }

    // MARK: restoring

    @ViewBuilder private var restore: some View {
        Section {
            Button { choosing = true } label: { Label(opened == nil ? "Choose a backup" : "Choose another", systemImage: "doc") }
            if let b = opened {
                LabeledContent(b.name, value: Date(timeIntervalSince1970: TimeInterval(b.at)).formatted(date: .abbreviated, time: .shortened))
                Button("Restore it here") { confirming = true }
            }
        } header: { Text("Move to this module") } footer: {
            FootText("Unplug the old module first.")
        }
    }

    private func read(_ url: URL) {
        do {
            chosen = try ModuleMove.read(url)
            opened = nil
            again = ""
            ask("The one you chose when you saved it.")
        } catch { self.error = error.localizedDescription }
    }

    /// After a moment: the file picker, or the last pop-up, has to be gone first.
    private func ask(_ text: String) {
        password = ""
        note = text
        Task { try? await Task.sleep(for: .milliseconds(600)); asking = true }
    }

    private func open() async {
        guard let chosen else { return }
        let pw = password
        do {
            opened = try await Task.detached { try ModuleBackup(file: chosen, password: pw) }.value
            password = ""
        } catch ModuleBackup.Failure.password { ask("That password doesn't open it. Try again.")
        } catch { self.error = error.localizedDescription }
    }

    private func move() async {
        guard let b = opened else { return }
        defer { working = nil }
        do {
            let lost = try await ModuleMove.restore(b, on: controller, fleet: fleet) { working = $0 }
            moved = lost == 0 ? "This is \(b.name) now." : "This is \(b.name) now, but \(lost) of \(b.photos.count) photos didn't copy."
        } catch { self.error = error.localizedDescription }
    }

    private func finish() {
        let board = controller.id, id = opened?.id
        dismiss()
        if let id { ModuleMove.tidy(fleet, board: board, became: id) }
    }

    // MARK: reaching it

    #if DEBUG
    @MainActor private static var debugMoved = false
    #endif

    private var direct: ModuleAPI? { ModuleMove.direct(controller) }

    private func check() async {
        guard info == nil, problem == nil else { return }
        guard let api = direct else { problem = "Join the module's Wi-Fi first: this doesn't work from away."; return }
        guard let i = try? await api.info() else { problem = "Couldn't reach \(controller.name)."; return }
        guard i.supports("backup") else { problem = "Update this module's firmware first."; return }
        guard controller.myGrant?.role == "owner" else { problem = "Claim this module first, under People."; return }
        info = i
        #if DEBUG
        // -debugMove /path: with password "test-password", save a backup there, or restore the one that's there (simulators only)
        if let p = UserDefaults.standard.string(forKey: "debugMove"), controller.id.hasPrefix("sim-"), !Self.debugMoved {
            Self.debugMoved = true
            if let d = try? Data(contentsOf: URL(fileURLWithPath: p)) {
                chosen = d; password = "test-password"; await open(); await move()
                if moved != nil { try? await Task.sleep(for: .seconds(8)); finish() }
            } else if let b = try? await api.backup() { try? b.file(password: "test-password").write(to: URL(fileURLWithPath: p)); saved = true }
        }
        #endif
    }
}

private struct BackupFile: FileDocument {
    static let readableContentTypes: [UTType] = [.json]
    var data: Data
    var name: String
    init(data: Data, name: String) { self.data = data; self.name = name }
    init(configuration: ReadConfiguration) throws { data = configuration.file.regularFileContents ?? Data(); name = "" }
    func fileWrapper(configuration: WriteConfiguration) throws -> FileWrapper { FileWrapper(regularFileWithContents: data) }
}
