import SwiftUI
import LawnbreakKit

@main
struct LawnbreakApp: App {
    @State private var fleet: FleetStore
    @UIApplicationDelegateAdaptor(AppDelegate.self) private var delegate
    @Environment(\.scenePhase) private var phase

    init() {
        Theme.applyNavigationAppearance()
        let f = FleetStore()
        _fleet = State(initialValue: f)
        LiveActivities.wire(f)   // the Lock Screen card's Stop/Skip run in this process, possibly without a window
        IntentRunner.wire(f)     // so do Siri, Shortcuts and the Home Screen widgets' buttons
        Snapshots.fleet = f
        DevicePairing.fleet = f
        WatchLink.shared.start()   // the Apple Watch app works through this phone
    }

    var body: some Scene {
        WindowGroup {
            RootView()
                .environment(fleet)
                .task { delegate.fleet = fleet }
        }
        .onChange(of: phase) { _, p in
            switch p {
            case .active:
                fleet.activate()
                Task {
                    await CloudAlerts.refreshAll(fleet)   // keep each module's iCloud pass fresh
                    await CloudAlerts.cleanUp()           // delivered records don't need keeping
                    try? await Task.sleep(for: .seconds(4)) // long enough to learn whether each controller knows us
                    await DevicePairing.sync()            // the owner's own devices adding each other
                }
            case .background:
                fleet.deactivate()
                BackgroundRefresh.schedule()
            default: break
            }
        }
    }
}
