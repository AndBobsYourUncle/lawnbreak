import Foundation
import LawnbreakKit

/// Buttons on Today and the walk test: water, stop, skip, rain delay, zone names and notes.
extension ControllerStore {
    func run(zone: Int, minutes: Int) { perform { try await $0.runZone(zone, minutes: minutes) } }
    func stop() { perform { try await $0.stop() } }
    func advance() { perform { try await $0.advance() } }
    func runProgram(_ p: String) { perform { try await $0.runProgram(p) } }
    func setRainDelay(_ days: Int) { perform { try await $0.rainDelay(days: days) } }
    func rename(zone: Int, to name: String) { perform { try await $0.rename(zone: zone, to: name) } }

    /// Renames the controller on the module itself, so every phone sees the new name.
    func renameController(_ newName: String) async -> String? {
        guard let api else { return "Not connected" }
        do {
            let info = try await api.renameModule(newName)
            update(name: info.name)
            return nil
        } catch {
            return error.localizedDescription
        }
    }

    /// Saves several zone names; returns nil on success or an error message.
    func rename(_ names: [Int: String]) async -> String? {
        for (zone, name) in names.sorted(by: { $0.key < $1.key }) {
            if let e = await perform(async: { try await $0.rename(zone: zone, to: name) }) { return e }
        }
        return nil
    }

    /// Hides or shows several zones; nil on success or an error message.
    func setHidden(_ zones: [Int: Bool]) async -> String? {
        for (zone, hide) in zones.sorted(by: { $0.key < $1.key }) {
            if let e = await perform(async: { try await $0.setHidden(zone: zone, hide) }) { return e }
        }
        return nil
    }

    /// Saves several zones' kinds ("" clears one); nil on success or an error message.
    func setKinds(_ kinds: [Int: String]) async -> String? {
        for (zone, kind) in kinds.sorted(by: { $0.key < $1.key }) {
            if let e = await perform(async: { try await $0.setKind(zone: zone, kind) }) { return e }
        }
        return nil
    }

    /// Flags (or with "" clears) a problem on a zone; nil on success, or the error.
    func flag(zone: Int, _ note: String) async -> String? {
        await perform(async: { try await $0.setNote(zone: zone, note) })
    }
}
