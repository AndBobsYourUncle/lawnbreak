import BackgroundTasks
import Foundation
import LawnbreakKit

/// iOS wakes the app now and then (when it decides; usually a few times a day for an app that's used) to read
/// each controller's status and programs, so the widgets and Siri start from something recent. The widgets also
/// ask for themselves (WidgetRefresh); this tops them up, and picks up controllers no widget shows.
@MainActor
enum BackgroundRefresh {
    static let id = "com.lawnbreak.app.refresh"

    /// At launch, before it finishes (BGTaskScheduler's rule).
    nonisolated static func register() {
        BGTaskScheduler.shared.register(forTaskWithIdentifier: id, using: .main) { task in
            MainActor.assumeIsolated { run(task) }
        }
    }

    static func schedule() {
        let r = BGAppRefreshTaskRequest(identifier: id)
        r.earliestBeginDate = Date().addingTimeInterval(30 * 60)
        try? BGTaskScheduler.shared.submit(r)
    }

    private static func run(_ task: BGTask) {
        schedule()   // the next one
        let work = Task {
            guard let fleet = Snapshots.fleet else { return }
            await withTaskGroup(of: Void.self) { g in
                for c in fleet.controllers {
                    g.addTask { @MainActor in
                        try? await c.perform(routed: { try await $0.status() })
                        try? await c.perform(routed: { api in c.take(try await api.programs()); return nil })
                    }
                }
            }
            Snapshots.write()
        }
        task.expirationHandler = { work.cancel() }
        Task {
            await work.value
            task.setTaskCompleted(success: !work.isCancelled)
        }
    }
}
