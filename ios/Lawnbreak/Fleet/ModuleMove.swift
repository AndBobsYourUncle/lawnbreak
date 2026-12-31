import SwiftUI
import LawnbreakKit

/// One module taking another's place (docs/moving-a-module.md): used by the guided setup and by Settings → Backup and move.
@MainActor enum ModuleMove {
    struct Problem: LocalizedError { let text: String; var errorDescription: String? { text } }

    /// Straight to the module on the home network: a whole backup is too big for a relay.
    static func direct(_ c: ControllerStore) -> ModuleAPI? { c.viaRelay ? nil : c.moduleURL.map { ModuleAPI(base: $0) } }

    /// A backup file picked in Files, still locked with its password.
    static func read(_ url: URL) throws -> Data {
        let scoped = url.startAccessingSecurityScopedResource()
        defer { if scoped { url.stopAccessingSecurityScopedResource() } }
        guard try url.resourceValues(forKeys: [.fileSizeKey]).fileSize ?? 0 < 20_000_000 else { throw ModuleBackup.Failure.notABackup }
        return try Data(contentsOf: url)
    }

    /// Put `b` on `controller` and wait for it to come back as the old module. Returns how many photos didn't copy.
    static func restore(_ b: ModuleBackup, on controller: ControllerStore, fleet: FleetStore, say: (String) -> Void) async throws -> Int {
        say("Looking for the old module…")
        guard let api = direct(controller), let url = controller.moduleURL else { throw Problem(text: "Join the module's Wi-Fi first: this doesn't work from away.") }
        // Two modules with one identity would fight over the relay and confuse every phone.
        if b.id != controller.id, let old = fleet.stores[b.id]?.moduleURL, old != url,
           let i = try? await ModuleAPI(base: old).info(), i.id == b.id {
            throw Problem(text: "\(b.name)'s old module is still on. Unplug it, then try again.")
        }
        guard let info = try? await api.info(), let box = info.box else { throw Problem(text: "Couldn't reach the new module.") }
        guard info.supports("restore") else { throw Problem(text: "Update the new module's firmware first.") }
        say("Restoring \(b.name)…")
        try await api.restore(b, box: box)
        say("Restarting…")
        var back: ModuleInfo?
        for _ in 0..<45 where back == nil {
            try? await Task.sleep(for: .seconds(2))
            if let i = try? await api.info(), i.id == b.id { back = i }
        }
        guard let now = back else { throw Problem(text: "It took the backup but hasn't come back yet. Give it a minute, then look for \(b.name).") }
        if !b.photos.isEmpty {
            say("Copying photos…")
            for _ in 0..<60 {   // it turns signed requests down until it knows the time
                if (try? await api.whoami()) != nil { break }
                try? await Task.sleep(for: .seconds(1))
            }
        }
        var lost = 0
        for (box, photo) in b.photos where (try? await api.setValvePhoto(box, photo)) == nil { lost += 1 }
        fleet.add(FleetStore.Found(id: b.id, name: now.name, url: url, box: now.box, relay: now.relay))
        return lost
    }

    /// The new board's own entry goes; the old module's stays, with its site and groups.
    static func tidy(_ fleet: FleetStore, board: String, became id: String) {
        guard board != id else { return }
        fleet.selectedID = id
        fleet.remove(board)
    }

    // MARK: between unplugging the old one and restoring

    /// The old module's backup while the two are swapped, so closing the app in between loses nothing. It holds the
    /// module's keys: only readable while this iPhone is unlocked, never in iCloud backups, and gone once it's restored
    /// (or after a week).
    static var pending: ModuleBackup? {
        guard let d = try? Data(contentsOf: file), let b = try? JSONDecoder().decode(ModuleBackup.self, from: d) else { return nil }
        guard let made = try? file.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate, made.timeIntervalSinceNow > -7 * 86400 else {
            forget()
            return nil
        }
        return b
    }
    static func keep(_ b: ModuleBackup) throws {
        try FileManager.default.createDirectory(at: file.deletingLastPathComponent(), withIntermediateDirectories: true)
        try JSONEncoder().encode(b).write(to: file, options: [.atomic, .completeFileProtection])
        var url = file, v = URLResourceValues()
        v.isExcludedFromBackup = true
        try url.setResourceValues(v)
    }
    static func forget() { try? FileManager.default.removeItem(at: file) }
    private static var file: URL { URL.applicationSupportDirectory.appending(path: "module-move.json") }
}

extension ControllerStore {
    /// A new ESP32 module nobody has claimed: set up only halfway.
    var needsSetup: Bool { access == .unclaimed && takesUpdates && link == .live }
}

extension FleetStore {
    /// Every module starts out as "Lawnbreak": with more than one, tell them apart by the code in their setup network's name.
    func label(_ name: String, _ id: String) -> String {
        guard name == "Lawnbreak", records.count + found.count > 1, id.hasPrefix("lb-") || id.hasPrefix("sim-") else { return name }
        return "Lawnbreak " + id.suffix(4).uppercased()
    }
}


/// On Today, until a new module is claimed.
struct FinishSetupCard: View {
    @Binding var open: Bool     // the sheet is Today's own: this card goes as soon as the module is claimed
    var body: some View {
        Card {
            HStack(spacing: 12) {
                VStack(alignment: .leading, spacing: 2) {
                    Text("Almost set up").font(.lbCardTitle)
                    Text("Anyone on this Wi-Fi can use it.").font(.lbCaption).foregroundStyle(.secondary)
                }
                Spacer(minLength: 8)
                Button("Finish setup") { open = true }
                    .sproutButton()
            }
        }
    }
}
