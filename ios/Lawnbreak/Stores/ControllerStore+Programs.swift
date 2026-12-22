import Foundation
import LawnbreakKit

/// Programs: reading and saving them, pause, names, run order, fleet writes, and when the next one starts.
extension ControllerStore {
    /// Tags a program as part of a fleet program ("Lawn"), or untags it with "".
    func setTag(_ letter: String, _ tag: String) async -> String? {
        guard let api else { return "Not connected" }
        do {
            take(try await api.setProgramMeta(letter, tag: tag, applied: tag.isEmpty ? "" : nil))
            return nil
        } catch { return error.localizedDescription }
    }

    /// Pause or resume one program; nil on success, or the error.
    func pause(_ letter: String, note: String, starts: [String]? = nil) async -> String? {
        guard let api else { return "Not connected" }
        do { take(try await api.pause(letter, note: note, starts: starts)); return nil } catch { return error.localizedDescription }
    }
    func resume(_ letter: String, starts: [String]? = nil) async -> String? {
        guard let api else { return "Not connected" }
        do { take(try await api.resume(letter, starts: starts)); return nil } catch { return error.localizedDescription }
    }

    /// Writes a program's new schedule from its fleet program, then records it as applied.
    func applyFleet(_ q: Program) async -> String? {
        guard let api else { return "Not connected" }
        if let e = await save(q) { return e }
        guard let stored = programs.first(where: { $0.program == q.program }) else { return "Program missing after write" }
        do {
            take(try await api.setProgramMeta(q.program, applied: stored.scheduleKey))
            return nil
        } catch { return error.localizedDescription }
    }

    /// Sets the seasonal adjust on every program (heat wave, cool spell). Returns nil or an error.
    func setSeasonal(_ pct: Int) async -> String? {
        guard api != nil else { return "Not connected" }
        if programs.isEmpty { await loadPrograms() }
        if programs.isEmpty { return "Programs not read yet" }
        for p in programs where p.seasonal_pct != pct {
            var q = p
            q.seasonal_pct = pct
            if let e = await save(q) { return e }
        }
        return nil
    }

    /// Names a program (kept on the module, so every phone sees it); "" removes the name.
    func rename(program letter: String, to name: String) async -> String? {
        guard let api else { return "Not connected" }
        do { take(try await api.setProgramMeta(letter, name: name)); return nil } catch { return error.localizedDescription }
    }

    /// Smart watering on one program ("on", "win_from", "win_to", "groups"); nil on success, or the error.
    func setSmart(program letter: String, _ fields: [String: Any]) async -> String? {
        guard let api else { return "Not connected" }
        do { take(try await api.setProgramSmart(letter, fields)); return nil } catch { return error.localizedDescription }
    }

    /// Sets the run order; nil on success, or the error.
    func setOrder(_ o: [String], ownDays: [String] = []) async -> String? {
        guard let api else { return "Not connected" }
        do { take(try await api.setOrder(o, ownDays: ownDays)); return nil } catch { return error.localizedDescription }
    }

    func loadPrograms() async {
        guard let api, let p = try? await api.programs() else { return }
        take(p)
    }

    /// Re-read the programs from the controller (after front-panel edits).
    func refreshPrograms() async {
        guard let api else { return }
        if let p = try? await api.refreshPrograms() { take(p) }
    }

    /// Saves a program; returns nil on success or an error message.
    func save(_ p: Program) async -> String? {
        guard let api else { return "Not connected" }
        do {
            take(try await api.save(p))
            return nil
        } catch {
            return error.localizedDescription
        }
    }

    /// The next time a program starts by itself, worked out from the programs (phone clock).
    var nextRun: (date: Date, program: Program)? {
        guard let n = upcoming(limit: 1).first, let p = programs.first(where: { $0.program == n.program }) else { return nil }
        return (date: n.date, program: p)
    }

    func upcoming(limit: Int = 8) -> [Schedule.Start] {
        Schedule.upcoming(programs, rainDelayDays: status?.rain_delay_days ?? 0, dialOff: status?.dialOff == true, limit: limit)
    }
}
