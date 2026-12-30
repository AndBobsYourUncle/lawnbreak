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
            Button { choosing = true } label: { Label(chosen == nil ? "Choose a backup" : "Choose another", systemImage: "doc") }
            if chosen != nil {
                if let b = opened {
                    LabeledContent(b.name, value: Date(timeIntervalSince1970: TimeInterval(b.at)).formatted(date: .abbreviated, time: .shortened))
                    Button("Restore it here") { confirming = true }
                } else {
                    SecureField("Its password", text: $password).textContentType(.password).onSubmit { Task { await open() } }
                    Button("Open") { Task { await open() } }.disabled(password.isEmpty)
                }
            }
        } header: { Text("Move to this module") } footer: {
            FootText("Unplug the old module first.")
        }
    }

    private func read(_ url: URL) {
        let scoped = url.startAccessingSecurityScopedResource()
        defer { if scoped { url.stopAccessingSecurityScopedResource() } }
        do {
            let size = try url.resourceValues(forKeys: [.fileSizeKey]).fileSize ?? 0
            guard size < 20_000_000 else { throw ModuleBackup.Failure.notABackup }
            chosen = try Data(contentsOf: url)
            opened = nil
            password = ""
            again = ""
        } catch { self.error = error.localizedDescription }
    }

    private func open() async {
        guard let chosen else { return }
        let pw = password
        do {
            opened = try await Task.detached { try ModuleBackup(file: chosen, password: pw) }.value
            password = ""
        } catch { self.error = error.localizedDescription }
    }

    private func move() async {
        guard let b = opened, let api = direct, let url = controller.moduleURL, let box = info?.box else { return }
        working = "Looking for the old module…"
        defer { working = nil }
        // Two modules with one identity would fight over the relay and confuse every phone.
        if b.id != controller.id, let old = fleet.stores[b.id]?.moduleURL, old != url,
           let i = try? await ModuleAPI(base: old).info(), i.id == b.id {
            error = "\(b.name)'s old module is still on. Unplug it, then try again."
            return
        }
        do {
            working = "Restoring \(b.name)…"
            try await api.restore(b, box: box)
            working = "Restarting…"
            guard let now = await back(at: url, as: b.id) else {
                error = "It took the backup but hasn't come back yet. Give it a minute, then look for \(b.name)."
                return
            }
            working = b.photos.isEmpty ? working : "Copying photos…"
            var lost = 0
            for (box, photo) in b.photos {
                if (try? await ModuleAPI(base: url).setValvePhoto(box, photo)) == nil { lost += 1 }
            }
            fleet.add(FleetStore.Found(id: b.id, name: now.name, url: url, box: now.box, relay: now.relay))
            moved = lost == 0 ? "This is \(now.name) now." : "This is \(now.name) now, but \(lost) of \(b.photos.count) photos didn't copy."
        } catch { self.error = error.localizedDescription }
    }

    /// Wait for it to restart as the other module, at the same address.
    private func back(at url: URL, as id: String) async -> ModuleInfo? {
        for _ in 0..<45 {
            try? await Task.sleep(for: .seconds(2))
            if let i = try? await ModuleAPI(base: url).info(), i.id == id { return i }
        }
        return nil
    }

    /// The new board's own entry goes; the old module's stays, with its site and groups.
    private func finish() {
        let old = controller.id, new = opened?.id
        dismiss()
        if let new, new != old {
            fleet.selectedID = new
            fleet.remove(old)
        }
    }

    // MARK: reaching it

    #if DEBUG
    @MainActor private static var debugMoved = false
    #endif

    private var direct: ModuleAPI? { controller.viaRelay ? nil : controller.moduleURL.map { ModuleAPI(base: $0) } }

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
