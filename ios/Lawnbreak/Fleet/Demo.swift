import SwiftUI
import Foundation
import LawnbreakKit
import LawnbreakModule

/// The demo controller: the module's own code (firmware/platform/demo) running inside the app against a
/// simulated ESP-Me3, at 127.0.0.1. For App Review and for anyone trying Lawnbreak before they have a module.
/// It's an ordinary controller to the rest of the app; removing it from the fleet is how it goes away.
enum Demo {
    static let id = "demo"

    /// In place of a screen the demo can't do (weather, people): it runs inside the app, so nothing reaches it.
    static var needsModule: some View {
        ContentUnavailableView("Needs a real Lawnbreak module", systemImage: "antenna.radiowaves.left.and.right",
                               description: Text("The demo garden runs inside this app, so weather, sharing and the rest that reach outside it are off here."))
    }

    /// Its settings (names, programs) survive a relaunch.
    private static var statePath: String {
        let dir = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        return dir.appendingPathComponent("demo-controller.txt").path
    }

    /// Starts it (once per launch) and returns its address.
    @discardableResult
    static func start() -> URL? {
        let port = lawnbreak_demo_start(statePath)
        return port > 0 ? URL(string: "http://127.0.0.1:\(port)") : nil
    }

    /// Adds it to the fleet and selects it. Nil, or what went wrong.
    @MainActor
    static func add(to fleet: FleetStore) async -> String? {
        guard let url = start() else { return "The demo couldn't start." }
        // its first start takes a moment to name the garden and its programs
        for _ in 0..<40 {
            if (try? await ModuleAPI(base: url).info()) != nil { break }
            try? await Task.sleep(for: .milliseconds(250))
        }
        try? await Task.sleep(for: .seconds(2))
        let err = await fleet.addAddress("127.0.0.1:\(url.port ?? 0)")
        if err == nil { fleet.selectedID = id }
        return err
    }

    /// Removed from the fleet: forget its settings too, so a later demo starts fresh.
    static func forget() { try? FileManager.default.removeItem(atPath: statePath) }
}
