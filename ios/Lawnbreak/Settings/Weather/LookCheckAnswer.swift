import UserNotifications
import LawnbreakKit

extension LookCheck {
    /// "Stop asking" on the notification: check-ins off for that controller (back on in Water by the weather).
    static func stopAsking(fleet: FleetStore?, controllerID: String) async {
        let api = await MainActor.run { fleet?.stores[controllerID]?.api }
        let n = UNMutableNotificationContent()
        n.threadIdentifier = controllerID
        n.interruptionLevel = .passive
        do {
            guard let api else { throw URLError(.notConnectedToInternet) }
            _ = try await api.setSmart(["check_ins": false])
            n.title = "Check-ins off"
            n.body = "You can turn them back on in Water by the weather."
        } catch {
            n.title = "Couldn't reach the controller"
            n.body = "Turn check-ins off in Water by the weather."
        }
        try? await UNUserNotificationCenter.current().add(UNNotificationRequest(identifier: "look-stop-\(controllerID)", content: n, trigger: nil))
    }

    /// Answered from the notification: send it to the controller, and say thanks with what it learned.
    static func answer(fleet: FleetStore?, controllerID: String, zone: Int, looks: String) async {
        let api = await MainActor.run { fleet?.stores[controllerID]?.api }
        let n = UNMutableNotificationContent()
        n.threadIdentifier = controllerID
        n.interruptionLevel = .passive
        do {
            guard let api else { throw URLError(.notConnectedToInternet) }
            let r = try await api.reportSmart(zone: zone, looks: looks)
            n.title = "Got it"
            n.body = r.learned
        } catch {
            n.title = "Couldn't reach the controller"
            n.body = "Open Lawnbreak to tell it how the zone looks."
        }
        try? await UNUserNotificationCenter.current().add(UNNotificationRequest(identifier: "look-\(controllerID)-\(zone)", content: n, trigger: nil))
    }
}
