import CloudKit
import LawnbreakKit
import UserNotifications

/// Alerts arrive from iCloud sealed (docs/alerts.md): this opens each one with this phone's key for that
/// controller, from the keychain group shared with the app, and shows the real text instead of the placeholder.
final class NotificationService: UNNotificationServiceExtension {
    private var deliver: ((UNNotificationContent) -> Void)?
    private var content: UNMutableNotificationContent?

    override func didReceive(_ request: UNNotificationRequest, withContentHandler contentHandler: @escaping (UNNotificationContent) -> Void) {
        deliver = contentHandler
        let c = (request.content.mutableCopy() as? UNMutableNotificationContent) ?? UNMutableNotificationContent()
        content = c
        if let n = CKNotification(fromRemoteNotificationDictionary: request.content.userInfo) as? CKQueryNotification,
           let payload = n.recordFields?["payload"] as? String,
           let (id, m) = AlertCrypto.open(payload, keys: AlertKeys.all()) {
            c.title = (m["title"] as? String) ?? "Lawnbreak"
            c.body = (m["body"] as? String) ?? ""
            if ["started", "finished"].contains(m["kind"] as? String) {   // routine: no sound, the screen stays dark
                c.interruptionLevel = .passive
                c.relevanceScore = 0.1
                c.sound = nil
            }
            if m["kind"] as? String == "started", let ends = (m["ends"] as? NSNumber)?.doubleValue {   // the time as this phone writes it
                c.body = "Done about \(Date(timeIntervalSince1970: ends).formatted(date: .omitted, time: .shortened))."
            }
            c.threadIdentifier = id                                  // one stack per controller
            c.userInfo["controllerID"] = (m["controllerID"] as? String) ?? id   // tapping opens that controller
            c.userInfo["kind"] = m["kind"] as? String ?? ""
            if m["kind"] as? String == "look", let zone = m["zone"] as? String {   // "how does it look?": answer from the notification
                c.categoryIdentifier = LookCheck.category
                c.userInfo["zone"] = zone
            }
        }
        contentHandler(c)
    }

    // out of time: show what we have (the placeholder, if it couldn't be opened)
    override func serviceExtensionTimeWillExpire() {
        if let deliver, let content { deliver(content) }
    }
}
