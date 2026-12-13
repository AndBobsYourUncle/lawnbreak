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

/// Settings → this controller → Module: its firmware, and the update this app carries.
struct ModuleUpdateSection: View {
    let controller: ControllerStore
    /// At the top of Settings while an update is waiting: it explains the badge on the Settings tab.
    var prominent = false
    @State private var working = false
    @State private var step = ""
    @State private var result: (ok: Bool, text: String)?
    @State private var confirm = false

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
                    Text("This version of the app brings new firmware for \(controller.name)'s module:").font(.callout)
                    Text("\(controller.moduleVersion ?? "…") → \(ModuleFirmware.version ?? "")").font(.lbData)
                    Text("It takes about a minute. The module restarts; the controller keeps watering on its own schedules meanwhile.")
                        .font(.lbCaption).foregroundStyle(.secondary)
                    if let r = result {
                        Label(r.text, systemImage: "exclamationmark.triangle.fill")
                            .font(.lbCaption).foregroundStyle(Theme.sun)
                    }
                }
                if controller.updateOffered || working {
                    Button { confirm = true } label: {
                        HStack(spacing: 8) {
                            if working { ProgressView().controlSize(.small) }
                            Text(working ? step : "Update the module").fontWeight(.semibold)
                        }
                        .frame(maxWidth: .infinity)
                    }
                    .buttonStyle(.borderedProminent).tint(Theme.sprout).foregroundStyle(Theme.onSprout).controlSize(.large)
                    .disabled(working)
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
            if controller.updateOffered || working {
                Button { confirm = true } label: {
                    HStack(spacing: 8) {
                        if working { ProgressView().controlSize(.small) }
                        Text(working ? step : "Update to \(ModuleFirmware.version ?? "")")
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
                FootText("An update for the module comes with this version of the app. It takes about a minute: the module restarts, and the controller keeps watering meanwhile.")
            }
        }
        .modifier(UpdateActions(confirm: $confirm, controller: controller, update: update))
    }

    private func update() {
        guard let image = ModuleFirmware.image, let target = ModuleFirmware.version, let api = controller.api else { return }
        let before = controller.moduleVersion
        working = true
        result = nil
        Task {
            // a locked phone pauses the app mid-send and the module throws the half-sent image away
            // (seen 2026-12-06): the screen stays on until the update is done, and if the phone is locked
            // or the app left anyway, iOS is asked for the time to finish sending (the waiting after can pause)
            awake(true)
            defer { working = false; awake(false) }
            step = "Sending the update…"
            let time = BackgroundTime("Module update")
            do { _ = try await api.update(image: image) }
            catch is URLError {
                // the reply can be lost as the module restarts (seen 2026-12-04: it updated, the app said "timed out"):
                // whether it took is told by the version it comes back with, below
            } catch {
                time.end()
                result = (false, error.localizedDescription)
                return
            }
            time.end()
            // it restarts; a new build that doesn't make it through its first minute rolls back on the next start
            step = "Restarting…"
            for _ in 0..<40 {
                try? await Task.sleep(for: .seconds(3))
                await controller.refreshInfo()
                if controller.moduleVersion == target {
                    result = (true, "Updated to \(target).")
                    return
                }
            }
            result = controller.moduleVersion == before
                ? (false, "The module is back, still on \(before ?? "its old firmware"): the update didn't take.")
                : (false, "The module hasn't come back yet. Give it a minute, then check here again.")
        }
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
