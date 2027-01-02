import CryptoKit
import SwiftUI
import LawnbreakKit

/// The module firmware that ships inside this app (Firmware/module-firmware.bin, copied from
/// firmware/platform/esp32/build/lawnbreak.bin for each release). Each app version carries the firmware that goes
/// with it, and offers it to modules running something older.
enum ModuleFirmware {
    static let image: Data? = Bundle.main.url(forResource: "module-firmware", withExtension: "bin")
        .flatMap { try? Data(contentsOf: $0, options: .mappedIfSafe) }

    /// Read from the image itself: an ESP32 app image starts 0xE9, and its app description (magic 0xABCD5432 at
    /// byte 32) holds the version string at bytes 48–79.
    static let version: String? = image.flatMap { d in
        guard d.count > 80, d[d.startIndex] == 0xE9,
              d[d.startIndex + 32 ..< d.startIndex + 36] == Data([0x32, 0x54, 0xCD, 0xAB]) else { return nil }
        let raw = d[d.startIndex + 48 ..< d.startIndex + 80].prefix { $0 != 0 }
        return String(data: Data(raw), encoding: .utf8)
    }

    /// "0.1.1+cf7ef72" is newer than "0.1.0+3ed1dd4": only a higher release number counts; the build (commit)
    /// after "+" is ignored, as the module does, so a module already on a later or equal release isn't offered this one.
    static func isNewer(_ a: String, than b: String) -> Bool {
        func nums(_ v: String) -> [Int] {
            (v.split(separator: "+", maxSplits: 1).first ?? "").split(separator: ".").map { Int($0) ?? 0 }
        }
        var x = nums(a), y = nums(b)
        let n = max(x.count, y.count)
        x += Array(repeating: 0, count: n - x.count); y += Array(repeating: 0, count: n - y.count)
        return y.lexicographicallyPrecedes(x)
    }
}

/// A firmware update for a module, and how it gets there.
struct ModuleUpdateOffer: Equatable {
    enum Source: Equatable {
        case module                     // the module downloads the published release itself
        case phone(PublishedRelease)    // this phone downloads it and sends it (the module can't reach the internet)
        case bundled                    // the copy inside this app (offline, or the newest there is)
    }
    let version: String
    let source: Source
    let notes: String?
}

/// The published firmware release (website/firmware/release.json, written by tools/release-firmware.py): the same
/// file modules check (firmware/core/api_release.cpp).
struct PublishedRelease: Decodable, Equatable {
    let version: String
    let url: String
    let size: Int
    let sha256: String
    let notes: String?

    static let address = URL(string: "https://raw.githubusercontent.com/AndBobsYourUncle/lawnbreak/main/website/firmware/release.json")!
    @MainActor private static var cached: (at: Date, release: PublishedRelease?)?

    /// Looked up at most once an hour; nil when it can't be reached.
    @MainActor static func latest() async -> PublishedRelease? {
        if let c = cached, Date().timeIntervalSince(c.at) < 3600 { return c.release }
        var r: PublishedRelease?
        if let (data, resp) = try? await URLSession.shared.data(from: address), (resp as? HTTPURLResponse)?.statusCode == 200 {
            r = try? JSONDecoder().decode(PublishedRelease.self, from: data)
            if let v = r, !(v.url.hasPrefix("https://") && v.sha256.count == 64 && v.size > 0) { r = nil }
        }
        cached = (Date(), r)
        return r
    }

    /// Downloads the image and checks it is exactly the one released.
    func image() async throws -> Data {
        guard let u = URL(string: url) else { throw ModuleError.refused("The release has no download address.") }
        let (data, resp) = try await URLSession.shared.data(from: u)
        guard (resp as? HTTPURLResponse)?.statusCode == 200 else { throw ModuleError.refused("Couldn't download the update.") }
        let hash = SHA256.hash(data: data).map { String(format: "%02x", $0) }.joined()
        guard data.count == size, hash == sha256.lowercased() else { throw ModuleError.refused("The download doesn't match the release (damaged?). Try again.") }
        return data
    }
}

/// Settings → this controller → Module: its firmware, and the newest update for it.
struct ModuleUpdateSection: View {
    let controller: ControllerStore
    /// At the top of Settings while an update is waiting: it explains the badge on the Settings tab.
    var prominent = false
    @State private var working = false
    @State private var step = ""
    @State private var result: (ok: Bool, text: String)?
    @State private var confirm = false

    /// Fixed while updating: the module's own view of the release changes as it installs.
    @State private var started: ModuleUpdateOffer?
    private var offer: ModuleUpdateOffer? { started ?? controller.updateOffer }

    var body: some View {
        if prominent { callout } else { plain }
    }

    /// The update as a call to action: what it is, how long, and one big button.
    private var callout: some View {
        Section {
            VStack(alignment: .leading, spacing: 10) {
                if result?.ok == true {
                    // done: say so where it was tapped; the card goes when Settings is left
                    Label("Module updated", systemImage: "checkmark.circle.fill")
                        .font(.headline).foregroundStyle(Theme.sproutText)
                    Text("\(controller.name)'s module is now on:").font(.callout)
                    Text(controller.moduleVersion ?? "").font(.lbData)
                } else {
                    Label("Module update available", systemImage: "arrow.down.circle.fill")
                        .font(.headline).foregroundStyle(Theme.sproutText)
                    Text(offer?.source == .bundled ? "This version of the app brings new firmware for \(controller.name)'s module:"
                                                   : "New firmware is out for \(controller.name)'s module:").font(.callout)
                    Text("\(controller.moduleVersion ?? "…") → \(offer?.version ?? "")").font(.lbData)
                    if let notes = offer?.notes, !notes.isEmpty { Text(notes).font(.callout) }
                    Text("It takes a minute or two. The module restarts; the controller keeps watering on its own schedules meanwhile.")
                        .font(.lbCaption).foregroundStyle(.secondary)
                    if let r = result {
                        Label(r.text, systemImage: "exclamationmark.triangle.fill")
                            .font(.lbCaption).foregroundStyle(Theme.sun)
                    }
                }
                if controller.updateOffered || working {
                    Button { confirm = true } label: {
                        HStack(spacing: 8) {
                            if working { ProgressView().controlSize(.small).tint(Theme.night) }
                            Text(working ? step : "Update the module").fontWeight(.semibold).lineLimit(1)
                        }
                        .frame(maxWidth: .infinity)
                    }
                    .sproutButton().controlSize(.large)
                    .allowsHitTesting(!working)   // not .disabled: its gray made the step unreadable
                    .accessibilityRemoveTraits(working ? .isButton : [])
                    .padding(.top, 4)
                }
            }
            .padding(.vertical, 6)
        }
        .listRowBackground(Theme.sproutText.opacity(0.12))
        .modifier(UpdateActions(confirm: $confirm, controller: controller, update: update))
    }

    private var plain: some View {
        Section {
            LabeledContent("Firmware", value: controller.moduleVersion ?? "…")
            if controller.moduleAPI > knownModuleAPI {
                Label("This module's firmware is newer than this app understands. Update the Lawnbreak app.", systemImage: "exclamationmark.triangle.fill")
                    .font(.lbCaption).foregroundStyle(Theme.sun)
            }
            if controller.updateOffered || working {
                Button { confirm = true } label: {
                    HStack(spacing: 8) {
                        if working { ProgressView().controlSize(.small) }
                        Text(working ? step : "Update to \(offer?.version ?? "")")
                    }
                }
                .disabled(working)
            }
            if let r = result {
                Label(r.text, systemImage: r.ok ? "checkmark.circle.fill" : "exclamationmark.triangle.fill")
                    .font(.lbCaption).foregroundStyle(r.ok ? Theme.sproutText : Theme.sun)
            }
        } header: { Text("Module") } footer: {
            if controller.updateOffered && !working {
                FootText(offer?.source == .bundled
                         ? "An update for the module comes with this version of the app. It takes a minute or two: the module restarts, and the controller keeps watering meanwhile."
                         : "New firmware is out for the module. It takes a minute or two: the module restarts, and the controller keeps watering meanwhile.")
            }
        }
        .modifier(UpdateActions(confirm: $confirm, controller: controller, update: update))
    }

    private func update() {
        guard !working, let offer = controller.updateOffer, let api = controller.api else { return }
        let target = offer.version, before = controller.moduleVersion
        started = offer
        working = true
        result = nil
        Task {
            // a locked phone pauses the app mid-send and the module throws the half-sent image away
            // (seen 2026-12-06): the screen stays on until the update is done
            awake(true)
            defer { working = false; started = nil; awake(false) }
            switch offer.source {
            case .module:
                step = "Starting…"
                do { try await api.installRelease() } catch { result = (false, error.localizedDescription); return }
                step = "Installing…"
            case .phone(let release):
                step = "Downloading…"
                let image: Data
                do { image = try await release.image() } catch { result = (false, error.localizedDescription); return }
                if let e = await send(image, api) { result = (false, e); return }
                step = "Restarting…"
            case .bundled:
                guard let image = ModuleFirmware.image else { return }
                if let e = await send(image, api) { result = (false, e); return }
                step = "Restarting…"
            }
            // it restarts; a new build that doesn't make it through its first minute rolls back on the next start
            for i in 0..<60 {
                try? await Task.sleep(for: .seconds(3))
                await controller.refreshInfo()
                if controller.moduleVersion == target {
                    result = (true, "Updated to \(target).")
                    return
                }
                // the module gave up (it logs why) and is still on the old firmware
                if offer.source == .module, i >= 3, controller.moduleVersion == before, let r = controller.moduleRelease, r.busy == false {
                    let why = r.error ?? ""
                    result = (false, why.isEmpty ? "The module couldn't install it. Its activity log says why." : "The module couldn't install it: \(why)")
                    return
                }
            }
            result = controller.moduleVersion == before
                ? (false, "The module is back, still on \(before ?? "its old firmware"): the update didn't take.")
                : (false, "The module hasn't come back yet. Give it a minute, then check here again.")
        }
    }

    /// Sends an image over the home network; nil when all of it went, else why not.
    private func send(_ image: Data, _ api: ModuleAPI) async -> String? {
        step = "Sending…"
        // if the phone is locked or the app left anyway, iOS is asked for the time to finish sending
        let time = BackgroundTime("Module update")
        defer { time.end() }
        do {
            _ = try await api.update(image: image) { percent in
                Task { @MainActor in
                    guard working, step.hasPrefix("Sending") else { return }
                    step = percent < 100 ? "Sending… \(percent)%" : "Checking…"
                }
            }
        } catch ModuleError.noReply {
            // the reply can be lost as the module restarts (seen 2026-12-04: it updated, the app said "timed out"):
            // whether it took is told by the version it comes back with
        } catch {
            return error.localizedDescription
        }
        return nil
    }

    private func awake(_ on: Bool) {
        #if os(iOS)
        UIApplication.shared.isIdleTimerDisabled = on
        #endif
    }
}

/// The confirmation and the version check both forms of the update section share.
private struct UpdateActions: ViewModifier {
    @Binding var confirm: Bool
    let controller: ControllerStore
    let update: () -> Void

    func body(content: Content) -> some View {
        content
            .confirmationDialog("Update the module?", isPresented: $confirm, titleVisibility: .visible) {
                Button("Update") { update() }
            } message: {
                Text("It restarts on the new firmware, about a minute. Watering carries on: the controller runs its own schedules.")
            }
            .task(id: controller.id) { await controller.refreshInfo() }
    }
}

/// Time iOS grants to finish work after the app leaves the screen (typically around 30 seconds), ended as soon
/// as the work is done, or when iOS says the time is up.
@MainActor private final class BackgroundTime {
    #if os(iOS)
    private var id = UIBackgroundTaskIdentifier.invalid
    init(_ name: String) {
        id = UIApplication.shared.beginBackgroundTask(withName: name) { [weak self] in self?.end() }
    }
    func end() {
        guard id != .invalid else { return }
        UIApplication.shared.endBackgroundTask(id)
        id = .invalid
    }
    #else
    init(_ name: String) {}
    func end() {}
    #endif
}
