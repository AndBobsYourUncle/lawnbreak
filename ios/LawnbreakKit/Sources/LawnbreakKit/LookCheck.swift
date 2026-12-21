import UserNotifications

/// "How's the back lawn looking?" check-ins from smart watering (firmware core/api_smart.cpp): the module asks
/// when a look teaches it the most, and the answer can be given right from the notification.
public enum LookCheck {
    public static let category = "lb.look"
    public static let answers: [(id: String, title: String)] = [("lb.look.dry", "Dry"), ("lb.look.fine", "Fine"), ("lb.look.soggy", "Soggy")]

    public static let stop = "lb.look.stop"

    public static var notificationCategory: UNNotificationCategory {
        UNNotificationCategory(identifier: category,
                               actions: answers.map { UNNotificationAction(identifier: $0.id, title: $0.title, options: []) }
                                   + [UNNotificationAction(identifier: stop, title: "Stop asking", options: [.destructive])],
                               intentIdentifiers: [], options: [])
    }

    /// "dry", "fine" or "soggy" for a tapped button; nil for anything else (a plain tap opens the app).
    public static func looks(for action: String) -> String? {
        answers.first { $0.id == action }.map { $0.title.lowercased() }
    }
}
