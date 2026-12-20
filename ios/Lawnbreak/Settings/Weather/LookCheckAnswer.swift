import UserNotifications
import LawnbreakKit

extension LookCheck {
    /// Answered from the notification: send it to the controller, and say thanks with what it learned.
    static func answer(fleet: FleetStore?, controllerID: String, zone: Int, looks: String) async {
        let api = await MainActor.run { fleet?.stores[controllerID]?.api }
        let n = UNMutableNotificationContent()
        n.threadIdentifier = controllerID
        n.interruptionLevel = .passive
        do {
            guard let api else { throw URLError(.notConnectedToInternet) }
            let r = try await api.reportSmart(zone: zone, looks: looks)
            n.title = "Thanks for looking!"
            n.body = r.learned
        } catch {
            n.title = "Couldn't reach the controller"
            n.body = "Open Lawnbreak to tell it how the zone looks."
        }
        try? await UNUserNotificationCenter.current().add(UNNotificationRequest(identifier: "look-\(controllerID)-\(zone)", content: n, trigger: nil))
    }
}
