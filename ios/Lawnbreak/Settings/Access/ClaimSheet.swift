import CoreImage.CIFilterBuiltins
import SwiftUI
import LawnbreakKit

struct ClaimSheet: View {
    @Environment(\.dismiss) private var dismiss
    let controller: ControllerStore
    enum Mode { case claim, reset, unclaim }
    var mode = Mode.claim
    var closesWhenClaimed = false      // the guided setup carries on by itself
    private var reset: Bool { mode == .reset }        // ownership reset: three turns, everyone else loses access, this phone owns it
    private var unclaim: Bool { mode == .unclaim }    // reset access: three turns, everyone loses access, nobody owns it
    private var threeTurns: Bool { mode != .claim }
    @State private var name = Me.name
    @State private var stage = "start"     // start | turn_off | turn_back | checking | claimed | expired | error
    @State private var secondsLeft = 120
    @State private var turnsLeft = 1
    @State private var error: String?

    var body: some View {
        NavigationStack {
            VStack(spacing: 22) {
                switch stage {
                case "start":
                    Form {
                        if !unclaim {
                            Section {
                                TextField("Your name", text: $name).textContentType(.name)
                                    .submitLabel(.continue)
                                    .onSubmit { if !name.trimmingCharacters(in: .whitespaces).isEmpty { Task { await start() } } }
                            } footer: {
                                FootText("Shown to anyone you invite, and in the activity log.")
                            }
                        }
                        if unclaim {
                            Section {
                                Text("Start over with no owner, as when it was new: for handing over the house, or after losing everything.")
                                    .font(.callout)
                                Label("Everyone is removed, \(Device.this) too: phones, invites, the web page password, alerts, Home Assistant and remote access. The calendar gets a new link.",
                                      systemImage: "exclamationmark.triangle.fill").font(.callout).foregroundStyle(Theme.sun)
                            } footer: {
                                FootText("Programs, zone names, flow rates, weather and history stay. You'll turn the dial to OFF and back to AUTO three times, within 2 minutes.")
                            }
                        } else if reset {
                            Section {
                                Text("To prove you're at the controller, you'll turn its dial to OFF and back to AUTO three times, within 2 minutes.")
                                    .font(.callout)
                                Label("Everyone's access is removed, including any lost phone and open invites. \(Device.This) becomes the owner; invite the others again afterwards.",
                                      systemImage: "exclamationmark.triangle.fill").font(.callout).foregroundStyle(Theme.sun)
                            }
                        } else {
                            Section {
                                Text("To prove you're at the controller, you'll turn its dial to OFF and back to AUTO. Watering isn't affected; schedules stay as they are.")
                                    .font(.callout)
                            }
                        }
                        if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
                    }
                case "turn_off", "turn_back":
                    Spacer()
                    Image(systemName: stage == "turn_off" ? "dial.low" : "dial.high.fill")
                        .font(.system(size: 64, weight: .light)).foregroundStyle(Theme.sproutText)
                        .contentTransition(.symbolEffect(.replace))
                    Text(stage == "turn_off" ? "Turn the dial to OFF" : "Now back to AUTO")
                        .font(Theme.display(28))
                    if threeTurns {
                        Text(turnsLeft == 1 ? "Last turn" : "\(turnsLeft) turns to go").font(.lbCardTitle).foregroundStyle(Theme.sproutText)
                    }
                    Text("On \(controller.name). \(secondsLeft) s left.")
                        .font(.callout).foregroundStyle(.secondary).monospacedDigit()
                    Spacer()
                case "unclaimed":
                    Spacer()
                    Image(systemName: "lock.open").font(.system(size: 54)).foregroundStyle(Theme.sproutText)
                    Text("Access reset").font(Theme.display(28))
                    Text("\(controller.name) has no owner now. Anyone on its Wi-Fi can use it or claim it.")
                        .multilineTextAlignment(.center).foregroundStyle(.secondary)
                    Spacer()
                case "checking":
                    Spacer()
                    ProgressView().controlSize(.large)
                    Text("Got it").font(Theme.display(28))
                    Text("Finishing up…").foregroundStyle(.secondary)
                    Spacer()
                case "error":
                    Spacer()
                    Image(systemName: "exclamationmark.triangle").font(.system(size: 54)).foregroundStyle(Theme.sun)
                    Text("Couldn't confirm it's yours").font(Theme.display(26)).multilineTextAlignment(.center)
                    Text(error ?? "").multilineTextAlignment(.center).foregroundStyle(.secondary)
                    Button("Start over") { error = nil; stage = "start" }.sproutButton()
                    Spacer()
                case "claimed":
                    Spacer()
                    LawnbreakMark(scheme: .dark, spraying: true).frame(width: 96, height: 96)
                    Text("It's yours").font(Theme.display(28))
                    Text(reset ? "Everyone else's access was removed. Invite them again from People with access."
                               : "Only phones you invite can control \(controller.name) now.").multilineTextAlignment(.center).foregroundStyle(.secondary)
                    Spacer()
                default:
                    Spacer()
                    Image(systemName: "clock.badge.exclamationmark").font(.system(size: 54)).foregroundStyle(Theme.sun)
                    Text("Time ran out").font(Theme.display(26))
                    Text(threeTurns ? "The dial has to go OFF and back to AUTO three times within 2 minutes. Nothing was changed."
                               : "The dial has to go OFF and back to AUTO within 2 minutes.").multilineTextAlignment(.center).foregroundStyle(.secondary)
                    Button("Try again") { stage = "start" }.sproutButton()
                    Spacer()
                }
            }
            .padding(.horizontal)
            .navigationTitle(unclaim ? "Reset access" : reset ? "Reset ownership" : "Claim \(controller.name)")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button(stage == "claimed" || stage == "unclaimed" ? "Done" : "Cancel") { dismiss() } }
                if stage == "start" {
                    ToolbarItem(placement: .confirmationAction) {
                        Button(unclaim ? "Reset" : "Start") { Task { await start() } }.fontWeight(.semibold)
                            .tint(unclaim ? Theme.alert : nil)
                            .disabled(!unclaim && name.trimmingCharacters(in: .whitespaces).isEmpty)
                    }
                }
            }
        }
        .interactiveDismissDisabled(["turn_off", "turn_back", "checking"].contains(stage))
        #if DEBUG
        // -debugClaimGo YES: press Start/Reset straight away (sims only), to run the dial flow in the simulator
        .task { if UserDefaults.standard.bool(forKey: "debugClaimGo"), controller.id.hasPrefix("sim-") { if name.isEmpty { name = "Nick" }; await start() } }
        #endif
    }

    private func start() async {
        guard let api = controller.api else { error = "Not connected"; return }
        if !unclaim { Me.name = name.trimmingCharacters(in: .whitespaces) }
        do {
            let s = unclaim ? try await api.unclaim() : try await api.startClaim(name: Me.name, reset: reset)
            stage = s.stage
            secondsLeft = s.seconds_left ?? 120
            turnsLeft = s.turns_left ?? 1
            while stage == "turn_off" || stage == "turn_back" {
                try? await Task.sleep(for: .milliseconds(700))
                guard let c = try? await api.claimState() else { continue }
                secondsLeft = c.seconds_left ?? secondsLeft
                turnsLeft = c.turns_left ?? turnsLeft
                if unclaim {
                    if c.claimed == false && c.turns_left == nil {   // done: nobody owns it
                        await controller.refreshAccess()
                        stage = "unclaimed"
                    } else if c.stage == "expired" || (c.turns_left == nil && c.stage != "turn_off" && c.stage != "turn_back") {
                        stage = "expired"
                    } else {
                        stage = c.stage
                    }
                    continue
                }
                if c.stage == "claimed" || (c.claimed == true && c.turns_left == nil && c.stage != "expired") {
                    stage = "checking"
                    for _ in 0..<60 {   // a new module may not know the time yet, and turns signed requests down until it does
                        await controller.refreshAccess()
                        if controller.myGrant != nil { break }
                        try? await Task.sleep(for: .seconds(1))
                    }
                    stage = controller.myGrant != nil ? "claimed" : "error"
                    // the controller's clock follows this phone's time zone (the person claiming is standing next to it);
                    // changeable in Settings → Controller. Older modules don't know it: ignored.
                    if stage == "claimed" { _ = try? await api.setClock(tz: TimeZone.current.identifier) }
                    if stage == "claimed", closesWhenClaimed { dismiss(); return }
                    if stage == "error" {
                        if case .none(let why) = controller.access { error = why } else { error = "It was claimed, but isn't answering." }
                    }
                } else {
                    stage = c.stage == "unclaimed" ? "expired" : c.stage
                }
            }
        } catch {
            self.error = error.localizedDescription
            stage = "start"
        }
    }
}
