import Foundation

/// The widgets asking the controller themselves, so they stay right without the app opening: each time iOS
/// refreshes a widget (a few times an hour), it reads the status (and the programs, if they changed) directly on
/// the home network, else through the relay, signed with this phone's key, and folds it into HomeSnapshot.
/// Anything that fails just leaves the snapshot as it was.
public enum WidgetRefresh {
    /// Recently written (by the app or another widget): good enough, don't ask again.
    static let freshFor: TimeInterval = 60

    public static func refresh(_ id: String?) async -> HomeSnapshot {
        var snap = HomeSnapshot.load()
        guard var c = snap.controller(id), Date().timeIntervalSince(c.updated) > freshFor else { return snap }
        guard let api = await route(c) else { return snap }
        do {
            let s = try await api.status()
            var programs: [Program]?
            if s.programs_stamp != c.programsStamp || c.schedule == nil { programs = try? await api.programs().programs }
            c.apply(status: s, programs: programs, now: Date())
            if programs != nil { c.programsStamp = s.programs_stamp }
            snap = HomeSnapshot.load().with(c)   // re-read: the app may have written meanwhile
            snap.save()
        } catch {
            #if DEBUG
            print("widget refresh:", c.id, error.localizedDescription)
            #endif
        }
        await api.tunnel?.close()
        return snap
    }

    /// Direct if it answers within 2 s, else the relay (if remote access is on).
    private static func route(_ c: HomeSnapshot.Controller) async -> ModuleAPI? {
        if let s = c.url, let url = URL(string: s) {
            var req = URLRequest(url: url.appendingPathComponent("api/info"))
            req.timeoutInterval = 2
            if let (_, r) = try? await URLSession.shared.data(for: req), (r as? HTTPURLResponse)?.statusCode == 200 {
                return ModuleAPI(base: url)
            }
        }
        guard let r = c.relay, !r.isEmpty, let relay = URL(string: r), let hex = c.box, let box = Data(hexString: hex), box.count == 64 else { return nil }
        return ModuleAPI(base: URL(string: c.url ?? "http://relay.invalid")!, tunnel: RelayTunnel(relay: relay, moduleID: c.id, box: box))
    }
}
