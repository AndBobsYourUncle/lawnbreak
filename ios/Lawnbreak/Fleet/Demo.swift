import SwiftUI
import Foundation
import LawnbreakKit
import LawnbreakModule

/// The demo: the module's own code (firmware/platform/demo) running inside the app against simulated ESP-Me3s, at
/// 127.0.0.1. For App Review and for anyone trying Lawnbreak before they have a module. A home garden, and a fleet of
/// three properties for whoever looks after several. They're ordinary controllers to the rest of the app; removing one
/// from the fleet is how it goes away.
enum Demo {
    /// The home garden, then the fleet's other two, in the order the module code numbers them.
    static let ids = ["demo", "demo-2", "demo-3"]
    static let id = ids[0]
    private static let sites = ["Home", "Oak Street", "Hillcrest HOA"]
    static func contains(_ id: String) -> Bool { ids.contains(id) }

    /// In place of a screen the demo can't do (people): it runs inside the app, so nothing reaches it.
    static var needsModule: some View {
        ContentUnavailableView("Needs a real Lawnbreak module", systemImage: "antenna.radiowaves.left.and.right",
                               description: Text("The demo runs inside this app, so sharing and the rest that reach outside it are off here."))
    }

    private static var folder: URL { FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0] }
    /// Its settings (names, programs) survive a relaunch.
    private static func file(_ id: String) -> String { id == Demo.id ? "demo-controller.txt" : id + ".txt" }

    /// Starts one (once per launch) and returns its address.
    @discardableResult
    static func start(_ id: String) -> URL? {
        guard let n = ids.firstIndex(of: id) else { return nil }
        try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        let port = lawnbreak_demo_start(Int32(n), folder.appendingPathComponent(file(id)).path)
        return port > 0 ? URL(string: "http://127.0.0.1:\(port)") : nil
    }

    /// Adds the home garden, or all three, and selects the garden. Nil, or what went wrong.
    @MainActor
    static func add(to fleet: FleetStore, all: Bool = false) async -> String? {
        let new = (all ? ids : [id]).filter { fleet.record($0) == nil }
        let urls = new.compactMap { start($0) }
        guard urls.count == new.count else { return "The demo couldn't start." }
        // each answers once its zones are named and its programs written
        for url in urls {
            for _ in 0..<40 {
                if (try? await ModuleAPI(base: url).info()) != nil { break }
                try? await Task.sleep(for: .milliseconds(250))
            }
        }
        for (n, url) in zip(new, urls) {
            if let err = await fleet.addAddress("127.0.0.1:\(url.port ?? 0)") { return err }
            if all, let i = ids.firstIndex(of: n) { fleet.setSite(n, sites[i]) }
        }
        if all, fleet.record(id)?.site == "" { fleet.setSite(id, sites[0]) }   // the garden was here first, on its own
        if fleet.record(id) != nil { fleet.selectedID = id }
        return nil
    }

    /// Removed from the fleet: forget its settings too, so a later demo starts fresh.
    static func forget(_ id: String) {
        let all = (try? FileManager.default.contentsOfDirectory(atPath: folder.path)) ?? []
        for f in all where f == file(id) || f.hasPrefix(file(id) + ".") {   // its settings, programs and photos
            try? FileManager.default.removeItem(at: folder.appendingPathComponent(f))
        }
    }

    /// Takes every demo property out of the fleet; real controllers stay.
    @MainActor
    static func remove(from fleet: FleetStore) { for id in ids where fleet.record(id) != nil { fleet.remove(id) } }

    /// A survey to try the import with: made-up points for the fleet's two properties, as a GPS rover's CSV has them.
    static let survey = """
    point_id,latitude,longitude,controller_id,zone,description,accuracy_m
    OS-01,35.353340,-119.101340,Oak Street office,1,Left of the front steps,0.014
    OS-02,35.353400,-119.100980,Oak Street office,2;3,By the street sign,0.016
    OS-03,35.353080,-119.101060,Oak Street office,5,Courtyard under the bench,0.021
    HC-01,35.349250,-119.099470,Hillcrest entrance,1,Behind the gate pillar,0.013
    HC-02,35.349530,-119.099120,Hillcrest entrance,2,Top of the north slope,0.015
    HC-03,35.349110,-119.098980,Hillcrest entrance,3,Foot of the south slope,0.015
    HC-04,35.348940,-119.099620,Hillcrest entrance,6;7,In the flower bed,0.018
    """
}
