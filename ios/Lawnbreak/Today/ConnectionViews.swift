import SwiftUI
import LawnbreakKit

/// One quiet line above the hero: is this live, reconnecting, or the last known state? It never changes
/// height, so a reconnect (e.g. coming back from the background) doesn't shift the screen.
struct LinkStrip: View {
    @Environment(ControllerStore.self) private var store
    @State private var showWhy = false

    private var state: (text: String, color: Color, why: String?) {
        let relay = store.viaRelay ? " · via relay" : ""
        switch store.link {
        case .live where store.status?.connected == false:
            return ("Module can't reach the controller", Theme.sun, store.status?.error.isEmpty == false ? store.status!.error : nil)
        case .live: return ("Live" + relay, Theme.sproutText, nil)
        case .connecting: return (store.status == nil ? "Connecting…" : "Reconnecting…", .secondary, nil)   // "via relay" only once it's live that way
        case .searching: return (store.status == nil ? "Connecting…" : "Looking for \(store.name)… · last known state", .secondary, nil)
        case .offline(let why): return (store.status == nil ? "Offline" : "Offline · showing last known state", Theme.sun, why)
        }
    }

    var body: some View {
        let st = state
        Button { if st.why != nil { showWhy = true } } label: {
            HStack(spacing: 7) {
                Circle().fill(st.color).frame(width: 7, height: 7)
                    .opacity(store.link == .connecting ? 0.5 : 1)
                Text(st.text).lineLimit(1).truncationMode(.tail)
                    .contentTransition(.opacity)
                if st.why != nil { Image(systemName: "info.circle").imageScale(.small) }
                Spacer(minLength: 0)
            }
            .font(.lbCaption).foregroundStyle(.secondary)
            .frame(height: 18)
        }
        .buttonStyle(.plain)
        .animation(.easeInOut(duration: 0.25), value: st.text)
        .alert(st.text, isPresented: $showWhy) { Button("OK", role: .cancel) {} } message: { Text(st.why ?? "") }
        .accessibilityLabel("Connection: \(st.text)")
    }
}

struct ConnectionBanner: View {
    @Environment(ControllerStore.self) private var store
    var body: some View {
        Card {
            HStack(spacing: 12) {
                switch store.link {
                case .searching:
                    SearchingMark()
                    Text("Looking for \(store.name)…")
                case .connecting:
                    SearchingMark()
                    Text("Connecting…")
                case .offline where store.noAccess:
                    // reached it, and it said no: not a connection problem, so no "retrying"
                    Image(systemName: "person.badge.key").foregroundStyle(Theme.sproutText).font(.title3)
                    VStack(alignment: .leading, spacing: 3) {
                        Text("\(Device.This) isn't on \(store.name) yet").font(.lbCardTitle)
                            .fixedSize(horizontal: false, vertical: true)
                        Text("If it's yours, open Lawnbreak on \(Device.kind == "iPhone" ? "another of your devices" : "your iPhone"): it adds \(Device.this) by itself, through your iCloud. Otherwise, ask the owner for an invite.")
                            .font(.lbCaption).foregroundStyle(.secondary)
                    }
                    .task { await DevicePairing.sync() }
                case .offline(let why):
                    Image(systemName: "wifi.exclamationmark").foregroundStyle(.orange).font(.title3)
                    VStack(alignment: .leading) {
                        Text(why)
                        Text(store.canUseRelay ? "Retrying." : "Retrying. Is \(Device.this) on your Wi-Fi?").font(.lbCaption).foregroundStyle(.secondary)
                    }
                case .live:
                    Image(systemName: "exclamationmark.triangle.fill").foregroundStyle(.orange).font(.title3)
                    VStack(alignment: .leading) {
                        Text("The module can't reach the controller")
                        Text(store.status?.error.isEmpty == false ? store.status!.error : "Reconnecting…")
                            .font(.lbCaption).foregroundStyle(.secondary)
                    }
                }
            }
        }
    }
}
