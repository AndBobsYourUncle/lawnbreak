import CloudKit
import CryptoKit
import UIKit
import UserNotifications
import LawnbreakKit

/// Alerts through the user's own iCloud (docs/alerts.md). The module writes "Alert" and "Tick" records into this
/// user's private CloudKit database (CloudKit Web Services, with a token this app hands it); this app subscribes
/// to them, so Apple delivers real Lawnbreak notifications. No Lawnbreak server, and no push key on the module.
@MainActor
enum CloudAlerts {
    static let containerID = "iCloud.com.lawnbreak.app"
    /// CloudKit API tokens belong to one environment: Xcode builds use development, TestFlight and the App Store production.
    static var apiToken: String {
        let key = environment == "production" ? "LBCloudKitAPITokenProduction" : "LBCloudKitAPIToken"
        return (Bundle.main.object(forInfoDictionaryKey: key) as? String ?? "").trimmingCharacters(in: .whitespaces)
    }
    static var configured: Bool { !apiToken.isEmpty }
    static var environment: String {
        #if DEBUG
        return "development"
        #else
        return "production"
        #endif
    }
    private static var container: CKContainer { CKContainer(identifier: containerID) }

    /// Where alerts go: one id per Apple ID (a hash of this app's iCloud user record name), since iCloud delivers to
    /// every device on the account. Read afresh when iCloud answers (a different Apple ID gets its own), else the last one.
    static var dest: String? { UserDefaults.standard.string(forKey: "alerts.dest") }
    static func accountDest() async throws -> String {
        guard let name = try? await container.userRecordID().recordName else {
            if let d = dest { return d }
            throw Problem.noICloud
        }
        let d = SHA256.hash(data: Data(("lawnbreak alerts " + name).utf8)).prefix(8).map { String(format: "%02x", $0) }.joined()
        UserDefaults.standard.set(d, forKey: "alerts.dest")
        return d
    }

    /// Is this phone signed up for alerts from `id`? (This phone's choice; the module keeps the token.)
    static func isOn(_ id: String) -> Bool { UserDefaults.standard.bool(forKey: "alerts.\(id)") }
    static func wantsStarted(_ id: String) -> Bool { UserDefaults.standard.object(forKey: "alerts.started.\(id)") as? Bool ?? true }

    enum Problem: LocalizedError {
        case notSetUp, noICloud, denied, noBox, needsIndex
        var errorDescription: String? {
            switch self {
            case .notSetUp: return "Alerts aren't set up in this build yet (no CloudKit API token)."
            case .noICloud: return "Sign in to iCloud on \(Device.this) to get alerts."
            case .denied: return "Notifications are off for Lawnbreak. Turn them on in the Settings app."
            case .noBox: return "This controller's module is too old for alerts: update it first."
            case .needsIndex: return "iCloud isn't ready for alerts yet. Try again in a little while."   // the dest index is missing (docs/alerts.md)
            }
        }
    }

    /// Turns alerts on for one controller: permission, the iCloud subscriptions, and the token for the module.
    /// `step` says what it's doing, for the screen ("Connecting to iCloud…"): it takes a few seconds.
    static func turnOn(_ c: ControllerStore, started: Bool, step: (String) -> Void = { _ in }) async throws {
        guard configured else { throw Problem.notSetUp }
        step("Checking iCloud…")
        guard try await container.accountStatus() == .available else { throw Problem.noICloud }
        step("Asking permission…")
        guard try await UNUserNotificationCenter.current().requestAuthorization(options: [.alert, .sound]) else { throw Problem.denied }
        UIApplication.shared.registerForRemoteNotifications()
        step("Connecting to iCloud…")
        try await subscribe()
        UserDefaults.standard.set(true, forKey: "alerts.\(c.id)")
        UserDefaults.standard.set(started, forKey: "alerts.started.\(c.id)")
        step("Telling \(c.name)…")
        try await register(c)
    }

    static func turnOff(_ c: ControllerStore) async throws {
        UserDefaults.standard.set(false, forKey: "alerts.\(c.id)")
        AlertKeys.remove(controller: c.id)
        guard let api = c.api else { return }
        _ = try? await api.alertsSignOff(DeviceKey.id)   // an old one-per-device sign-up, if there is one
        do { _ = try await api.alertsSignOff(try await accountDest()) }   // for every device on this Apple ID
        catch ModuleError.refused(let m) where m.lowercased().contains("not signed up") {}   // already off
    }

    /// Hands the module a fresh token. Called when alerts are turned on, and each time the app opens, so the
    /// module's access to this user's alerts never lapses as long as the app is used now and then.
    static func register(_ c: ControllerStore) async throws {
        guard configured, let api = c.api else { return }
        // this controller's alert key: ECDH(this phone's alert key, the module's box key); the module derives the same
        var box = c.box
        if box == nil, let hex = try await api.info().box { box = Data(hexString: hex) }
        guard let box else { throw Problem.noBox }
        let phone = try AlertKeys.phone()
        try AlertKeys.save(try AlertCrypto.key(phone: phone, box: box, moduleID: c.id), controller: c.id)
        if UserDefaults.standard.integer(forKey: "alerts.subscriptions") != subscriptionsVersion {   // changed since saved
            try await subscribe()
            UserDefaults.standard.set(subscriptionsVersion, forKey: "alerts.subscriptions")
        }
        let token = try await webToken()
        let dest = try await accountDest()
        // the old one-per-device sign-up (and one an older module made of this sign-up, not knowing "dest"): retire it
        if (try? await api.alerts())?.destinations.contains(where: { $0.id == DeviceKey.id }) == true {
            _ = try? await api.alertsSignOff(DeviceKey.id)
        }
        _ = try await api.alertsSignUp(["dest": dest, "container": containerID, "env": environment, "api_token": apiToken, "web_token": token,
                                        "name": Me.name.isEmpty ? "iPhone" : "\(Me.name)'s iPhone", "phone": DeviceKey.id,
                                        "alert_pub": phone.publicKey.rawRepresentation.map { String(format: "%02x", $0) }.joined(),
                                        "started": wantsStarted(c.id)])
    }

    /// Refresh every controller this phone wants alerts from (on app open), once it's reachable: asked at the moment
    /// the app opened, the request went to the home address before the connection (direct or relay) was chosen, failed
    /// quietly, and the module's pass lapsed ("the phone's iCloud sign-in for alerts has lapsed" with the app open).
    static func refreshAll(_ fleet: FleetStore) async {
        guard configured else { return }
        for c in fleet.controllers where isOn(c.id) {
            for _ in 0..<40 where c.link != .live { try? await Task.sleep(for: .milliseconds(500)) }
            try? await register(c)
        }
    }

    private static func webToken() async throws -> String {
        try await withCheckedThrowingContinuation { cont in
            let op = CKFetchWebAuthTokenOperation(apiToken: apiToken)
            op.fetchWebAuthTokenResultBlock = { result in
                switch result {
                case .success(let t): cont.resume(returning: t)
                case .failure(let e): cont.resume(throwing: e)
                }
            }
            container.privateCloudDatabase.add(op)
        }
    }

    /// The two subscriptions, on the app's public database and filtered on Apple's side to records addressed to
    /// this Apple ID (`dest`), so no one else's phone is woken for them; iCloud brings them to each device on it. "Alert" records become notifications that the
    /// notification service extension decrypts before they're shown; "Tick" records are silent.
    /// Bump when the subscriptions change, so every device saves them again the next time it opens.
    /// 2: one per Apple ID; alerts also wake the app ("finished" ends the card).
    private static let subscriptionsVersion = 2

    private static func subscribe() async throws {
        let db = container.publicCloudDatabase
        try await ensureRecordTypes(db)
        let dest = try await accountDest()
        let mine = NSPredicate(format: "dest == %@", dest)
        let alert = CKQuerySubscription(recordType: "Alert", predicate: mine, subscriptionID: "lawnbreak-alerts-\(dest)",
                                        options: [.firesOnRecordCreation])
        let a = CKSubscription.NotificationInfo()
        a.title = "Lawnbreak"
        a.alertBody = "An alert from one of your controllers"   // replaced with the decrypted text before it's shown
        a.shouldSendMutableContent = true
        a.soundName = "default"
        a.desiredKeys = ["payload", "dest"]
        a.shouldSendContentAvailable = true   // also wakes the app: "finished" ends the Lock Screen card (handle, below)
        alert.notificationInfo = a
        let tick = CKQuerySubscription(recordType: "Tick", predicate: mine, subscriptionID: "lawnbreak-ticks-\(dest)",
                                       options: [.firesOnRecordCreation])
        let t = CKSubscription.NotificationInfo()
        t.shouldSendContentAvailable = true
        t.desiredKeys = ["payload", "dest"]
        tick.notificationInfo = t
        do {
            // the same ids from each of this person's devices: one subscription each for the Apple ID, not one per device.
            // The old per-device ones go (each device on the account got every alert twice through them).
            _ = try await db.modifySubscriptions(saving: [alert, tick], deleting: [])
            _ = try? await db.modifySubscriptions(saving: [], deleting: ["lawnbreak-alerts-\(DeviceKey.id)", "lawnbreak-ticks-\(DeviceKey.id)"])
        } catch let e as CKError where e.code == .invalidArguments || e.localizedDescription.lowercased().contains("queryable") {
            throw Problem.needsIndex
        }
    }

    /// In the development environment, record types come into being when first saved: save one of each (then
    /// delete it). Production gets its schema from the Console.
    private static func ensureRecordTypes(_ db: CKDatabase) async throws {
        guard environment == "development", !UserDefaults.standard.bool(forKey: "alerts.schema.public") else { return }
        var made: [CKRecord] = []
        for type in ["Alert", "Tick"] {
            let r = CKRecord(recordType: type)
            r["dest"] = "schema" as NSString
            r["payload"] = "" as NSString
            made.append(r)
        }
        let saved = try await db.modifyRecords(saving: made, deleting: [])
        _ = try await db.modifyRecords(saving: [], deleting: Array(saved.saveResults.keys))
        UserDefaults.standard.set(true, forKey: "alerts.schema.public")
    }

    /// Records delivered to this phone are of no use once they've arrived: remove ones older than a day, so the
    /// public database doesn't fill up. (Each record can only be deleted by the iCloud account that created it.)
    static func cleanUp() async {
        guard configured, UserDefaults.standard.dictionaryRepresentation().keys.contains(where: { $0.hasPrefix("alerts.") }) else { return }
        let db = container.publicCloudDatabase
        let cutoff = Date().addingTimeInterval(-86400)
        for type in ["Alert", "Tick"] {
            guard let dest else { return }
            let q = CKQuery(recordType: type, predicate: NSPredicate(format: "dest == %@", dest))
            guard let (results, _) = try? await db.records(matching: q, resultsLimit: 200) else { continue }
            let old = results.compactMap { id, r in (try? r.get())?.creationDate.map { $0 < cutoff ? id : nil } ?? nil }
            if !old.isEmpty { _ = try? await db.modifyRecords(saving: [], deleting: old) }
        }
    }

    // MARK: incoming

    /// A silent "Tick": move the Lock Screen card to what's watering now (or end it).
    static func handle(_ userInfo: [AnyHashable: Any]) -> Bool {
        // "… finished": a visible alert that also wakes the app, so the card ends even when iOS holds back the silent
        // update (it rations those; a visible alert's wake-up is what it lets through). The notification service can't
        // end the card itself: it can't see the app's Live Activities.
        if let n = CKNotification(fromRemoteNotificationDictionary: userInfo) as? CKQueryNotification,
           n.subscriptionID?.hasPrefix("lawnbreak-alerts") == true, let payload = n.recordFields?["payload"] as? String,
           let (id, m) = AlertCrypto.open(payload, keys: AlertKeys.all()), m["kind"] as? String == "finished" {
            LiveActivities.apply(controllerID: id, running: false, steps: [], program: nil,
                                 at: ((m["at"] as? NSNumber)?.doubleValue).map { Date(timeIntervalSince1970: $0) })
            Snapshots.apply(controllerID: id, running: false, steps: [], program: nil)
            return true
        }
        guard let n = CKNotification(fromRemoteNotificationDictionary: userInfo) as? CKQueryNotification,
              n.subscriptionID?.hasPrefix("lawnbreak-ticks") == true, let payload = n.recordFields?["payload"] as? String,
              let (id, f) = AlertCrypto.open(payload, keys: AlertKeys.all()) else { return false }
        let running = (f["running"] as? NSNumber)?.intValue == 1
        let steps: [WateringAttributes.Step] = ((f["steps"] as? String) ?? "").split(separator: ";").compactMap { s in
            let p = s.split(separator: ":", omittingEmptySubsequences: false)
            guard p.count == 4, let z = Int(p[0]), let a = Double(p[2]), let b = Double(p[3]) else { return nil }
            return .init(zone: z, name: String(p[1]), start: Date(timeIntervalSince1970: a), end: Date(timeIntervalSince1970: b))
        }
        LiveActivities.apply(controllerID: id, running: running, steps: steps, program: f["program"] as? String,
                             skipped: (f["skipped"] as? NSNumber)?.intValue == 1,
                             at: ((f["at"] as? NSNumber)?.doubleValue).map { Date(timeIntervalSince1970: $0) })
        Snapshots.apply(controllerID: id, running: running, steps: steps, program: f["program"] as? String)
        return true
    }
}
