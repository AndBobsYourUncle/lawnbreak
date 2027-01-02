import CloudKit
import SwiftUI
import UserNotifications
import LawnbreakKit

/// Inviting people through iCloud sharing: Apple's "Share with…", and the same dance as DevicePairing, across two
/// Apple IDs. Each share is a zone in the owner's private database holding the terms (controller, role, zones, how
/// long), shared as a whole with read-write access:
///
/// 1. The owner shares it (Messages, Mail, by name). Only the people it's shared with can open it: Apple checks.
/// 2. Each of their devices that accepted (all of them, since it's their Apple ID) leaves a request in the zone.
/// 3. An owner device answers each with an ordinary one-time invite on those terms, named after their iCloud name.
/// 4. Their device joins with its own key, like a link invite.
///
/// Stopping the share (Apple's screen or People) removes every device that joined through it. A device the owner
/// removed by hand under People isn't added back when it asks again.
@MainActor
enum ICloudInvites {
    static let sharedSubscription = "lawnbreak-shared"
    nonisolated static var container: CKContainer { CKContainer(identifier: "iCloud.com.lawnbreak.app") }   // CloudAlerts.containerID
    private static var priv: CKDatabase { container.privateCloudDatabase }
    private static var shared: CKDatabase { container.sharedCloudDatabase }
    private static let prefix = "Access-"
    private static func termsID(_ z: CKRecordZone.ID) -> CKRecord.ID { CKRecord.ID(recordName: "terms", zoneID: z) }
    private static func shareID(_ z: CKRecordZone.ID) -> CKRecord.ID { CKRecord.ID(recordName: CKRecordNameZoneWideShare, zoneID: z) }

    /// Shown on a guest device while it waits to be added: the controllers' names.
    static let waiting = Waiting()
    @Observable final class Waiting { var names: [String] = [] }

    struct Terms: Sendable {
        let controllerID: String, controllerName: String, role: String, zones: [Int], days: Int, label: String
    }

    // MARK: the owner

    /// A new share for these terms, ready for the share sheet.
    static func makeShare(_ t: Terms) async throws -> CKShare {
        let zone = CKRecordZone(zoneID: .init(zoneName: prefix + UUID().uuidString, ownerName: CKCurrentUserDefaultName))
        _ = try await priv.modifyRecordZones(saving: [zone], deleting: [])
        let r = CKRecord(recordType: "AccessTerms", recordID: termsID(zone.zoneID))
        r["controller"] = t.controllerID as NSString
        r["controllerName"] = t.controllerName as NSString
        r["role"] = t.role as NSString
        r["zones"] = t.zones.map(String.init).joined(separator: ",") as NSString
        r["days"] = t.days as NSNumber
        r["label"] = t.label as NSString
        // "granted" (who it added) is left out until there's someone in it: iCloud won't make a new field from an empty list
        let share = CKShare(recordZoneID: zone.zoneID)
        share[CKShare.SystemFieldKey.title] = "\(t.controllerName) in Lawnbreak" as NSString
        share.publicPermission = .none   // only the people it's shared with
        let res = try await priv.modifyRecords(saving: [r, share], deleting: [])
        guard case .success(let saved as CKShare)? = res.saveResults[share.recordID] else {
            #if DEBUG
            for (id, result) in res.saveResults { if case .failure(let e) = result { print("share: \(id.recordName) failed:", e) } }
            #endif
            throw ModuleError.refused("iCloud didn't save the share. Is \(Device.this) signed in to iCloud?")
        }
        await setUpSubscriptions()
        return saved
    }

    struct Shared: Identifiable {
        let id: CKRecordZone.ID
        let label: String
        let role: String
        let share: CKShare
        var people: [(name: String, accepted: Bool)] {
            share.participants.filter { $0.role != .owner }.map { p in
                (p.userIdentity.nameComponents.map { PersonNameComponentsFormatter.localizedString(from: $0, style: .default) }
                    ?? p.userIdentity.lookupInfo?.emailAddress ?? p.userIdentity.lookupInfo?.phoneNumber ?? "Someone",
                 p.acceptanceStatus == .accepted)
            }
        }
    }

    /// The owner's shares for one controller, for People.
    static func shares(for controllerID: String) async -> [Shared] {
        guard let zones = try? await priv.allRecordZones() else { return [] }
        var out: [Shared] = []
        for z in zones where z.zoneID.zoneName.hasPrefix(prefix) {
            guard let terms = try? await priv.record(for: termsID(z.zoneID)), terms["controller"] as? String == controllerID,
                  let share = try? await priv.record(for: shareID(z.zoneID)) as? CKShare else { continue }
            out.append(Shared(id: z.zoneID, label: terms["label"] as? String ?? "", role: terms["role"] as? String ?? "", share: share))
        }
        return out
    }

    /// Stop sharing: everyone it added loses access, and the share goes.
    static func stop(_ zone: CKRecordZone.ID, controller c: ControllerStore) async throws {
        if let terms = try? await priv.record(for: termsID(zone)) { await removeGranted(terms, controller: c) }
        _ = try await priv.modifyRecordZones(saving: [], deleting: [zone])
    }

    private static func removeGranted(_ terms: CKRecord, controller c: ControllerStore) async {
        guard let api = c.link == .live ? c.api : await c.routedAPI() else { return }
        for id in terms["granted"] as? [String] ?? [] { try? await api.removeAccess(id) }
    }

    // MARK: both sides, on opening the app and on a push (called from DevicePairing.sync)

    static func sync(_ fleet: FleetStore) async {
        await setUpSubscriptions()
        if fleet.controllers.contains(where: { $0.myGrant?.role == "owner" }) { await answer(fleet) }
        await ask(fleet)
    }

    /// Owner: answer requests in each share; tidy up shares that were stopped in Apple's screen.
    private static func answer(_ fleet: FleetStore) async {
        guard let zones = try? await priv.allRecordZones() else { return }
        for z in zones where z.zoneID.zoneName.hasPrefix(prefix) {
            guard let records = try? await all(priv, z.zoneID),
                  let terms = records.first(where: { $0.recordType == "AccessTerms" }),
                  let cid = terms["controller"] as? String, let c = fleet.stores[cid], c.myGrant?.role == "owner" else { continue }
            guard let share = try? await priv.record(for: shareID(z.zoneID)) as? CKShare else {
                DevicePairing.log("a share of \(c.name) was stopped: removing who it added")
                await removeGranted(terms, controller: c)
                _ = try? await priv.modifyRecordZones(saving: [], deleting: [z.zoneID])
                continue
            }
            for req in records where req.recordType == "DeviceRequest" && (req["links"] as? [String] ?? []).isEmpty {
                await answer(req, terms: terms, share: share, controller: c)
            }
        }
    }

    private static func answer(_ req: CKRecord, terms: CKRecord, share: CKShare, controller c: ControllerStore) async {
        guard let device = req["device"] as? String, let api = c.link == .live ? c.api : await c.routedAPI() else { return }
        let granted = terms["granted"] as? [String] ?? []
        do {
            let grants = try await api.access().grants
            if grants.contains(where: { $0.id == device }) { return }                  // already in
            if granted.contains(device) { DevicePairing.log("not re-adding a removed device"); return }   // removed by hand: stays out
            let person = share.participants.first { $0.userIdentity.userRecordID == req.creatorUserRecordID }?
                .userIdentity.nameComponents.map { PersonNameComponentsFormatter.localizedString(from: $0, style: .short) }
            let who = person ?? (terms["label"] as? String).flatMap { $0.isEmpty ? nil : $0 } ?? "Guest"
            let kind = req["kind"] as? String ?? "device"
            let label = "\(who)'s \(kind)"
            let role = terms["role"] as? String ?? "viewer"
            let zones = (terms["zones"] as? String ?? "").split(separator: ",").compactMap { Int($0) }
            let inv = try await api.createInvite(role: role, zones: zones, accessDays: (terms["days"] as? NSNumber)?.intValue ?? 0, label: label)
            let base = c.moduleURL ?? URL(string: "http://\(inv.info.local ?? "relay.invalid")")!
            guard let link = Invitation.link(base: base, invite: inv, fallbackID: c.id) else { return }
            req["links"] = [link.absoluteString] as NSArray
            req["name"] = label as NSString
            let res = try await priv.modifyRecords(saving: [req], deleting: [], savePolicy: .ifServerRecordUnchanged)
            guard (try? res.saveResults[req.recordID]?.get()) != nil else { return }   // another owner device got there first
            terms["granted"] = (granted + [device]) as NSArray
            _ = try? await priv.modifyRecords(saving: [terms], deleting: [], savePolicy: .changedKeys)
            DevicePairing.log("shared access: invited \(label) to \(c.name)")
            let n = UNMutableNotificationContent()
            n.title = "Added \(label)"
            n.body = "\(Role.title(role)) on \(c.name), through iCloud sharing. Remove it any time under People."
            try? await UNUserNotificationCenter.current().add(UNNotificationRequest(identifier: "share-\(device)", content: n, trigger: nil))
        } catch {
            DevicePairing.log("shared access: couldn't invite on \(c.name): \(error.localizedDescription)")
        }
    }

    // MARK: the guest

    /// The person's side: a request in each share whose controller this device isn't on yet; join when answered.
    private static func ask(_ fleet: FleetStore) async {
        guard !DeviceKey.id.isEmpty else { return }   // the key can't be read yet
        guard let zones = try? await shared.allRecordZones() else { return }
        var waitingFor: [String] = []
        for z in zones {
            guard let records = try? await all(shared, z.zoneID),
                  let terms = records.first(where: { $0.recordType == "AccessTerms" }),
                  let cid = terms["controller"] as? String else { continue }
            let mineID = CKRecord.ID(recordName: "device-\(DeviceKey.id)", zoneID: z.zoneID)
            let req = records.first { $0.recordID == mineID }
            if fleet.stores[cid]?.myGrant != nil {   // in already
                if let req, !(req["links"] as? [String] ?? []).isEmpty { _ = try? await shared.modifyRecords(saving: [], deleting: [req.recordID]) }
                continue
            }
            let name = terms["controllerName"] as? String ?? "a controller"
            if let req, let links = req["links"] as? [String], !links.isEmpty {
                DevicePairing.log("shared access: joining \(name)")
                if await DevicePairing.join(links, name: req["name"] as? String ?? "Guest", fleet: fleet) {
                    _ = try? await shared.modifyRecords(saving: [], deleting: [req.recordID])
                } else { waitingFor.append(name) }
            } else {
                waitingFor.append(name)
                if req == nil {
                    DevicePairing.log("shared access: asking to join \(name)")
                    let r = CKRecord(recordType: "DeviceRequest", recordID: mineID)
                    r["device"] = DeviceKey.id as NSString
                    r["kind"] = Device.kind as NSString
                    _ = try? await shared.modifyRecords(saving: [r], deleting: [])
                }
            }
        }
        waiting.names = waitingFor
    }

    /// Tapped an iCloud share link (Messages, Mail): accept it, then ask to join straight away.
    static func accept(_ metadata: CKShare.Metadata) async {
        do {
            _ = try await container.accept(metadata)
            DevicePairing.log("shared access: accepted")
        } catch {
            DevicePairing.log("shared access: couldn't accept: \(error.localizedDescription)")
        }
        await DevicePairing.sync()
    }

    // MARK: plumbing

    private static func setUpSubscriptions() async {
        guard !UserDefaults.standard.bool(forKey: "shared.ready") else { return }
        let sub = CKDatabaseSubscription(subscriptionID: sharedSubscription)
        let info = CKSubscription.NotificationInfo()
        info.shouldSendContentAvailable = true
        sub.notificationInfo = info
        if (try? await shared.modifySubscriptions(saving: [sub], deleting: [])) != nil {
            UserDefaults.standard.set(true, forKey: "shared.ready")
        }
    }

    private static func all(_ db: CKDatabase, _ zone: CKRecordZone.ID) async throws -> [CKRecord] {
        let changes = try await db.recordZoneChanges(inZoneWith: zone, since: nil)
        return changes.modificationResultsByID.values.compactMap { try? $0.get().record }
    }
}

/// For the share sheet: makes the share the moment the person picks how to send it.
struct AccessShareItem: Transferable {
    let terms: ICloudInvites.Terms
    static var transferRepresentation: some TransferRepresentation {
        CKShareTransferRepresentation { item in
            .prepareShare(container: ICloudInvites.container,
                          allowedSharingOptions: CKAllowedSharingOptions(allowedParticipantPermissionOptions: .readWrite,
                                                                         allowedParticipantAccessOptions: .specifiedRecipientsOnly)) {
                do {
                    await DevicePairing.log("share: making one for \(item.terms.controllerName)")
                    let s = try await ICloudInvites.makeShare(item.terms)
                    await DevicePairing.log("share: ready, \(s.url?.absoluteString ?? "no url yet")")
                    return s
                } catch {
                    await DevicePairing.log("share: failed: \(error)")
                    throw error
                }
            }
        }
    }
}

/// Apple's screen for a share: who's in, who hasn't accepted, add people, stop sharing.
struct ShareManager: UIViewControllerRepresentable {
    let share: CKShare
    var stopped: () -> Void
    func makeCoordinator() -> Coordinator { Coordinator(stopped: stopped) }
    func makeUIViewController(context: Context) -> UICloudSharingController {
        let c = UICloudSharingController(share: share, container: ICloudInvites.container)
        c.availablePermissions = [.allowReadWrite, .allowPrivate]
        c.delegate = context.coordinator
        return c
    }
    func updateUIViewController(_ vc: UICloudSharingController, context: Context) {}
    final class Coordinator: NSObject, UICloudSharingControllerDelegate {
        let stopped: () -> Void
        init(stopped: @escaping () -> Void) { self.stopped = stopped }
        func cloudSharingController(_ c: UICloudSharingController, failedToSaveShareWithError error: Error) {}
        func itemTitle(for c: UICloudSharingController) -> String? { c.share?[CKShare.SystemFieldKey.title] as? String }
        func cloudSharingControllerDidStopSharing(_ c: UICloudSharingController) { stopped() }
    }
}
