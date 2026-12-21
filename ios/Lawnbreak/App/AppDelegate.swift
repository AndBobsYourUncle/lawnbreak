import CloudKit
import UIKit
import UserNotifications
import LawnbreakKit

/// Push registration, silent "Tick"s in the background, and opening the right controller from a notification.
final class AppDelegate: NSObject, UIApplicationDelegate, UNUserNotificationCenterDelegate {
    weak var fleet: FleetStore?

    func application(_ application: UIApplication, didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey: Any]? = nil) -> Bool {
        UNUserNotificationCenter.current().delegate = self
        UNUserNotificationCenter.current().setNotificationCategories([LookCheck.notificationCategory])
        BackgroundRefresh.register()
        application.registerForRemoteNotifications()   // silent iCloud pushes: alerts' ticks, and device pairing
        return true
    }

    func application(_ application: UIApplication, didReceiveRemoteNotification userInfo: [AnyHashable: Any],
                     fetchCompletionHandler done: @escaping (UIBackgroundFetchResult) -> Void) {
        if MainActor.assumeIsolated({ CloudAlerts.handle(userInfo) }) {   // UIKit calls this on the main thread
            // the card's update or end runs in a Task: give it a moment before iOS suspends the app again
            Task { try? await Task.sleep(for: .seconds(2)); done(.newData) }
            return
        }
        Task { @MainActor in done(await DevicePairing.handle(userInfo) ? .newData : .noData) }
    }

    // our own scene delegate, only to hear about accepted iCloud shares (SwiftUI still makes the window)
    func application(_ application: UIApplication, configurationForConnecting session: UISceneSession,
                     options: UIScene.ConnectionOptions) -> UISceneConfiguration {
        let c = UISceneConfiguration(name: nil, sessionRole: session.role)
        c.delegateClass = SceneDelegate.self
        return c
    }

    // a notification while the app is open: still show it
    func userNotificationCenter(_ center: UNUserNotificationCenter, willPresent notification: UNNotification) async -> UNNotificationPresentationOptions {
        [.banner, .sound, .list]
    }

    // tapped: open that controller's Today (where a running watering also starts the Lock Screen card)
    func userNotificationCenter(_ center: UNUserNotificationCenter, didReceive response: UNNotificationResponse) async {
        // the notification service extension put the (decrypted) controller id in userInfo
        guard let id = response.notification.request.content.userInfo["controllerID"] as? String else { return }
        if response.actionIdentifier == LookCheck.stop {
            await LookCheck.stopAsking(fleet: fleet, controllerID: id)
            return
        }
        if let looks = LookCheck.looks(for: response.actionIdentifier),
           let zone = Int(response.notification.request.content.userInfo["zone"] as? String ?? "") {
            await LookCheck.answer(fleet: fleet, controllerID: id, zone: zone, looks: looks)
            return
        }
        await MainActor.run { fleet?.open(id) }
    }
}

/// Someone tapped an iCloud share of a controller (Messages, Mail): accept it, and the device asks to join.
final class SceneDelegate: NSObject, UIWindowSceneDelegate {
    func scene(_ scene: UIScene, willConnectTo session: UISceneSession, options: UIScene.ConnectionOptions) {
        if let m = options.cloudKitShareMetadata { Task { @MainActor in await ICloudInvites.accept(m) } }   // opened by the tap
    }
    func windowScene(_ windowScene: UIWindowScene, userDidAcceptCloudKitShareWith metadata: CKShare.Metadata) {
        Task { @MainActor in await ICloudInvites.accept(metadata) }
    }
}
