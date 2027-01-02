import CloudKit
import UIKit
import UserNotifications
import LawnbreakKit

/// The owner's own devices add each other, through their own iCloud: Apple's "approve on your iPhone", made of parts
/// any app can use. Each device keeps its own key in its own Secure Enclave (never synced, never copied); what goes
/// through iCloud is only a request and, back, a normal one-time invite.
///
/// 1. A device with no access (a new Mac, iPad or phone) leaves a request in the owner's *private* iCloud database,
///    which only devices signed in to the same Apple ID can see.
/// 2. A device that owns controllers sees it (opening the app, or woken by a silent iCloud push), makes an invite on
///    each controller it owns, for the same role, and writes the links into the request.
/// 3. The new device redeems them itself, exactly as if the owner had sent the links, and deletes the request.
///
/// It lives in a custom zone, so a database subscription (silent push) and fetching the zone's changes need no
/// queryable fields or Console setup.
@MainActor
enum DevicePairing {
    private static let zone = CKRecordZone.ID(zoneName: "Pairing", ownerName: CKCurrentUserDefaultName)
    private static var db: CKDatabase { CKContainer(identifier: CloudAlerts.containerID).privateCloudDatabase }
    private static var mine: CKRecord.ID { CKRecord.ID(recordName: "device-\(DeviceKey.id)", zoneID: zone) }
    private static var running = false
    private static var again = false   // asked while running: run once more after, with what's known by then
    static weak var fleet: FleetStore?

    /// Does this device need adding? None of its controllers know it (or it has none yet).
    private static func needsAccess(_ fleet: FleetStore) -> Bool {
        if fleet.controllers.isEmpty { return true }
        if fleet.controllers.contains(where: { $0.access == .unknown }) { return false }   // not sure yet: ask later
        return fleet.controllers.contains { $0.noAccess }
    }

    /// Everything, both ways: ask if needed, pick up an answer, answer the owner's other devices. Cheap when
    /// there's nothing to do (one fetch of a zone that's usually empty). Called on opening the app and on a push.
    static func sync() async {
        guard let fleet, CloudAlerts.configured else { log("not set up in this build"); return }
        guard !DeviceKey.id.isEmpty else { log("this device's key can't be read yet"); return }
        if running { again = true; return }
        running = true
        repeat {
            again = false
            await once(fleet)
        } while again
        running = false
    }

    private static func once(_ fleet: FleetStore) async {
        do {
            try await setUp()
            let records = try await all()
            let now = Date()
            // old requests nobody answered (no owner device opened in a week): tidy up
            let stale = records.filter { $0.recordType == "DeviceRequest" && ($0.modificationDate ?? now) < now.addingTimeInterval(-7 * 86400) }.map(\.recordID)
            if !stale.isEmpty { _ = try? await db.modifyRecords(saving: [], deleting: stale) }

            if let me = records.first(where: { $0.recordID == mine }), !fleet.controllers.isEmpty, fleet.controllers.allSatisfy({ $0.myGrant != nil }) {
                // in already (joined another way, or a second answer came after the first): the request has done its job
                log("already added: removing my request")
                _ = try? await db.modifyRecords(saving: [], deleting: [me.recordID])
            } else if let me = records.first(where: { $0.recordID == mine }) {
                if let links = me["links"] as? [String], !links.isEmpty { log("answered: joining \(links.count)"); await redeem(me, links: links, fleet: fleet) }
                else { log("still waiting for an owner device (I'm \(DeviceKey.id); access \(fleet.controllers.map { "\($0.name): \($0.access)" }))") }
            } else if needsAccess(fleet) {
                log("asking the owner's other devices")
                let r = CKRecord(recordType: "DeviceRequest", recordID: mine)
                r["device"] = DeviceKey.id as NSString
                r["kind"] = Device.kind as NSString
                _ = try await db.modifyRecords(saving: [r], deleting: [])
            }
            let added = records.first { $0.recordID == addedID }
            for r in records where r.recordType == "DeviceRequest" && r.recordID != mine && (r["links"] as? [String] ?? []).isEmpty {
                log("a request from a \(r["kind"] as? String ?? "device")")
                await answer(r, added: added, fleet: fleet)
            }
        } catch {
            log("error: \(error.localizedDescription)")
        }
        await ICloudInvites.sync(fleet)   // invites shared with other people through iCloud: the same dance
    }

    static func log(_ s: String) {
        #if DEBUG
        print("pairing:", s)
        #endif
    }

    /// A silent push from the pairing subscription.
    static func handle(_ userInfo: [AnyHashable: Any]) async -> Bool {
        guard let n = CKNotification(fromRemoteNotificationDictionary: userInfo),
              n.subscriptionID == "lawnbreak-pairing" || n.subscriptionID == ICloudInvites.sharedSubscription else { return false }
        await sync()
        return true
    }

    // MARK: answering (a device that owns controllers)

    /// Devices added this way before, kept in the same zone so all the owner's devices know: one the owner then removed
    /// under People asks again (it has no access), and must not be quietly added back.
    private static var addedID: CKRecord.ID { CKRecord.ID(recordName: "added", zoneID: zone) }

    private static func answer(_ r: CKRecord, added: CKRecord?, fleet: FleetStore) async {
        guard let device = r["device"] as? String, device != DeviceKey.id else { return }
        let before = added?["devices"] as? [String] ?? []
        let kind = r["kind"] as? String ?? "device"
        var links: [String] = []
        var names: [String] = []
        var addedTo: [String] = []
        for c in fleet.controllers {
            guard let me = c.myGrant, me.role == "owner" else { log("\(c.name): not the owner here (access \(c.access))"); continue }   // only an owner can invite
            guard let api = c.link == .live ? c.api : await c.routedAPI() else { log("\(c.name): not reachable (\(c.link))"); continue }
            do {
                if try await api.access().grants.contains(where: { $0.id == device }) { log("\(c.name): \(device) is already in"); continue }   // already in
                // per controller ("<controller>:<device>"): added to one controller doesn't mean removed from the next.
                // (Plain "<device>" entries, from before, are ignored: they couldn't tell controllers apart.)
                if before.contains("\(c.id):\(device)") { log("\(c.name): not re-adding a device that was removed"); continue }
                let label = (me.name.isEmpty ? "My" : me.name + "'s") + " " + kind
                let inv = try await api.createInvite(role: me.role, zones: me.zones, accessDays: 0, label: label)
                let base = c.moduleURL ?? URL(string: "http://\(inv.info.local ?? "relay.invalid")")!
                guard let link = Invitation.link(base: base, invite: inv, fallbackID: c.id) else { continue }
                links.append(link.absoluteString)
                names.append(c.name)
                addedTo.append("\(c.id):\(device)")
                r["name"] = label as NSString
            } catch {
                #if DEBUG
                print("pairing: couldn't invite on", c.name, error.localizedDescription)
                #endif
            }
        }
        guard !links.isEmpty else { log("nothing to invite it to (not an owner, or not reachable)"); return }
        log("invited it to \(names.joined(separator: ", "))")
        r["links"] = links as NSArray
        // two of the owner's devices answering at once: the first one wins, the other's invites just expire unused
        let op = try? await db.modifyRecords(saving: [r], deleting: [], savePolicy: .ifServerRecordUnchanged)
        guard (try? op?.saveResults[r.recordID]?.get()) != nil else { return }
        let list = added ?? CKRecord(recordType: "PairingAdded", recordID: addedID)
        list["devices"] = (before + addedTo) as NSArray
        _ = try? await db.modifyRecords(saving: [list], deleting: [], savePolicy: .changedKeys)
        let n = UNMutableNotificationContent()
        n.title = "Added your \(kind)"
        n.body = "It can now use \(ListFormatter.localizedString(byJoining: names)). Remove it any time under People."
        try? await UNUserNotificationCenter.current().add(UNNotificationRequest(identifier: "pairing-\(device)", content: n, trigger: nil))
    }

    // MARK: being added (the new device)

    private static func redeem(_ r: CKRecord, links: [String], fleet: FleetStore) async {
        if await join(links, name: r["name"] as? String ?? "My \(Device.kind)", fleet: fleet) {
            _ = try? await db.modifyRecords(saving: [], deleting: [r.recordID])
        }
    }

    /// Joins with each invite link, as this device, under `name`. False if any couldn't be reached (try again later).
    static func join(_ links: [String], name: String, fleet: FleetStore) async -> Bool {
        var done = true
        for l in links {
            guard let url = URL(string: l), let inv = Invitation(url) else { continue }
            do {
                let got = try await inv.redeem(name: name)
                fleet.add(FleetStore.Found(id: got.info.id ?? inv.moduleID, name: got.info.name, url: inv.url,
                                           box: got.info.box ?? inv.box, relay: got.info.relay ?? inv.relay))
                log("joined \(got.info.name)")
            } catch {
                log("couldn't join \(inv.name): \(error.localizedDescription)")
                // unreachable right now (no Wi-Fi, no relay): keep the request and try again next time
                if (error as? URLError) != nil || error is RelayTunnel.TunnelError { done = false }
            }
        }
        return done
    }

    // MARK: iCloud plumbing

    private static func setUp() async throws {
        guard !UserDefaults.standard.bool(forKey: "pairing.ready") else { return }
        _ = try await db.modifyRecordZones(saving: [CKRecordZone(zoneID: zone)], deleting: [])
        let sub = CKDatabaseSubscription(subscriptionID: "lawnbreak-pairing")
        let info = CKSubscription.NotificationInfo()
        info.shouldSendContentAvailable = true   // silent: wakes the app, shows nothing
        sub.notificationInfo = info
        _ = try await db.modifySubscriptions(saving: [sub], deleting: [])
        UserDefaults.standard.set(true, forKey: "pairing.ready")
    }

    private static func all() async throws -> [CKRecord] {
        do {
            let changes = try await db.recordZoneChanges(inZoneWith: zone, since: nil)
            return changes.modificationResultsByID.values.compactMap { try? $0.get().record }
        } catch let e as CKError where e.code == .zoneNotFound || e.code == .userDeletedZone {
            UserDefaults.standard.set(false, forKey: "pairing.ready")   // set it up again next time
            throw e
        }
    }
}
