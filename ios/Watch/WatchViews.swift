import SwiftUI
import LawnbreakKit

@main
struct LawnbreakWatchApp: App {
    @State private var store: WatchStore
    @Environment(\.scenePhase) private var phase

    init() {
        // listening from launch, also when woken in the background to receive news for the complications
        let s = WatchStore()
        s.start()
        _store = State(initialValue: s)
    }

    var body: some Scene {
        WindowGroup {
            RootView()
                .environment(store)
                .task {
                    #if DEBUG
                    // -debugWatchRoute zones | minutes | rain: open that screen (screenshots)
                    if let r = UserDefaults.standard.string(forKey: "debugWatchRoute"), r != "faces", let id = store.snapshot.controllers.first?.id {
                        store.path = r == "zones" ? [.zones(id)] : r == "rain" ? [.rain(id)] : [.zones(id), .minutes(id, 3)]
                    }
                    // -debugWatch "water 3 2" | "stop" | "rain 1": send that for the first controller, as if tapped (simulator tests)
                    if let cmd = UserDefaults.standard.string(forKey: "debugWatch"), let id = store.snapshot.controllers.first?.id {
                        try? await Task.sleep(for: .seconds(4))
                        let w = cmd.split(separator: " ").compactMap { Int($0) }
                        var m: [String: Any] = ["cmd": String(cmd.split(separator: " ").first ?? ""), "c": id]
                        if m["cmd"] as? String == "water" { m["z"] = w.first ?? 1; m["m"] = w.dropFirst().first ?? 1 }
                        if m["cmd"] as? String == "rain" { m["d"] = w.first ?? 1 }
                        print("debugWatch:", cmd, "->", await store.send(m), store.said ?? "")
                    }
                    #endif
                }
        }
        .onChange(of: phase) { _, p in
            if p == .active { store.refresh() }
            if p == .background { Task { await WatchStore.scheduleCatchUp() } }
        }
        // the phone sent news while the app wasn't open: take it (the complications redraw)
        .backgroundTask(.watchConnectivity) { await store.receivePending() }
        // and every 15 minutes or so, a look for anything that arrived meanwhile: complications can't be woken by
        // the phone (Apple: WatchConnectivity doesn't update WidgetKit complications), so this bounds how stale a face gets
        .backgroundTask(.appRefresh("catchUp")) {
            await store.receivePending()
            await WatchStore.scheduleCatchUp()
        }
    }
}

private struct RootView: View {
    @Environment(WatchStore.self) private var store

    var body: some View {
        @Bindable var store = store
        NavigationStack(path: $store.path) {
            Group {
                let cs = store.snapshot.controllers
                if cs.isEmpty {
                    VStack(spacing: 8) {
                        Image(systemName: "iphone").font(.title2).foregroundStyle(.secondary)
                        Text("Open Lawnbreak on your iPhone once, and your controllers show up here.")
                            .font(.footnote).multilineTextAlignment(.center)
                    }
                } else if UserDefaults.standard.string(forKey: "debugWatchRoute") == "faces" {
                    #if DEBUG
                    ComplicationGallery()
                    #endif
                } else if cs.count == 1 {
                    ControllerView(id: cs[0].id)
                } else {
                    List(cs) { c in
                        NavigationLink(value: WatchStore.Route.controller(c.id)) {
                            VStack(alignment: .leading, spacing: 2) {
                                Text(c.name).font(.headline)
                                TimelineView(.periodic(from: .now, by: 30)) { ctx in
                                    Text(oneLine(c, at: ctx.date)).font(.footnote).foregroundStyle(.secondary)
                                }
                            }
                        }
                    }
                    .navigationTitle("Lawnbreak")
                }
            }
            .navigationDestination(for: WatchStore.Route.self) { r in
                switch r {
                case .controller(let id): ControllerView(id: id)
                case .zones(let id): ZonesView(id: id)
                case .minutes(let id, let zone): MinutesView(id: id, zone: zone)
                case .rain(let id): RainDelayView(id: id)
                }
            }
        }
        .overlay(alignment: .bottom) {
            if let said = store.said {
                Text(said).font(.footnote).multilineTextAlignment(.center)
                    .padding(8).frame(maxWidth: .infinity)
                    .background(.ultraThinMaterial, in: RoundedRectangle(cornerRadius: 12))
                    .padding(.horizontal, 4)
                    .transition(.move(edge: .bottom).combined(with: .opacity))
                    .onTapGesture { store.said = nil }
            }
        }
        .animation(.smooth, value: store.said)
    }
}

/// One line for a controller in the list.
private func oneLine(_ c: HomeSnapshot.Controller, at now: Date) -> String {
    if let s = c.watering(at: now) { return "Watering \(s.name)" }
    let rain = c.rainDelay(at: now)
    if rain > 0 { return "Rain delay · \(rain) day\(rain == 1 ? "" : "s")" }
    if c.dialOff { return "Dial is OFF" }
    if let n = c.next(after: now) { return "Next: " + n.date.watchText }
    return "Nothing scheduled"
}

extension Date {
    /// "Today 7:00", "Tomorrow 7:00", "Sat 6:00".
    var watchText: String {
        let cal = Calendar.current
        let time = formatted(date: .omitted, time: .shortened)
        if cal.isDateInToday(self) { return "Today \(time)" }
        if cal.isDateInTomorrow(self) { return "Tomorrow \(time)" }
        return formatted(.dateTime.weekday(.abbreviated)) + " " + time
    }
}

/// A controller at a glance: what's watering (countdown, Stop) or what's next, then the actions.
private struct ControllerView: View {
    @Environment(WatchStore.self) private var store
    let id: String

    var body: some View {
        if let c = store.snapshot.controller(id) {
            TimelineView(.periodic(from: .now, by: 1)) { ctx in
                List {
                    Section { now(c, at: ctx.date) }
                    if c.canWater {
                        NavigationLink(value: WatchStore.Route.zones(c.id)) { Label("Water a zone", systemImage: "drop.fill") }
                        NavigationLink(value: WatchStore.Route.rain(c.id)) {
                            Label(c.rainDelay(at: ctx.date) > 0 ? "Rain delay: \(c.rainDelay(at: ctx.date)) d" : "Rain delay",
                                  systemImage: "cloud.rain.fill")
                        }
                    }
                    Section {} footer: {
                        VStack(alignment: .leading, spacing: 4) {
                            Text("Updated \(c.updated.formatted(.relative(presentation: .named)))").font(.footnote)
                            #if DEBUG
                            let faces = UserDefaults(suiteName: HomeSnapshot.appGroup)?.dictionary(forKey: "debug.faces") as? [String: String] ?? [:]
                            Text(faces.isEmpty ? "Face: never drawn" : faces.sorted { $0.key < $1.key }.map { "\($0.key): \($0.value)" }.joined(separator: "\n"))
                                .font(.system(size: 11)).foregroundStyle(.orange)
                            #endif
                        }
                    }
                }
            }
            .navigationTitle(c.name)
        }
    }

    @ViewBuilder private func now(_ c: HomeSnapshot.Controller, at date: Date) -> some View {
        if let step = c.watering(at: date) {
            VStack(alignment: .leading, spacing: 4) {
                Text("WATERING").font(.caption2.weight(.semibold)).foregroundStyle(.blue)
                Text(step.name).font(.headline).lineLimit(2)
                Text(timerInterval: date...max(step.end, date), countsDown: true)
                    .font(.system(.title, design: .rounded).monospacedDigit().weight(.semibold))
                let left = c.steps.filter { $0.start >= step.end }.count
                if left > 0 { Text("Then \(left) more").font(.footnote).foregroundStyle(.secondary) }
            }
            if c.canWater {
                Button(role: .destructive) {
                    Task { await store.send(["cmd": "stop", "c": c.id]) }
                } label: {
                    if store.busy { ProgressView() } else { Label("Stop", systemImage: "stop.fill").frame(maxWidth: .infinity) }
                }
                .disabled(store.busy)
            }
        } else if let p = c.planned(at: date) {
            // by the schedule; the phone hasn't said otherwise (yet)
            VStack(alignment: .leading, spacing: 4) {
                Text("WATERING · SCHEDULED").font(.caption2.weight(.semibold)).foregroundStyle(.blue)
                Text(p.title).font(.headline).lineLimit(2)
                Text(timerInterval: date...p.end, countsDown: true)
                    .font(.system(.title, design: .rounded).monospacedDigit().weight(.semibold))
            }
            if c.canWater {
                Button(role: .destructive) {
                    Task { await store.send(["cmd": "stop", "c": c.id]) }
                } label: {
                    if store.busy { ProgressView() } else { Label("Stop", systemImage: "stop.fill").frame(maxWidth: .infinity) }
                }
                .disabled(store.busy)
            }
        } else {
            VStack(alignment: .leading, spacing: 3) {
                let rain = c.rainDelay(at: date)
                if rain > 0 {
                    Text("RAIN DELAY").font(.caption2.weight(.semibold)).foregroundStyle(.orange)
                    Text("\(rain) day\(rain == 1 ? "" : "s") left").font(.headline)
                } else if c.dialOff {
                    Text("OFF").font(.caption2.weight(.semibold)).foregroundStyle(.secondary)
                    Text("The dial is set to OFF").font(.headline)
                } else if let n = c.next(after: date) {
                    Text("NEXT WATERING").font(.caption2.weight(.semibold)).foregroundStyle(.tint)
                    Text(n.date.watchText).font(.headline)
                    Text("\(n.title) · \(max(1, n.seconds / 60)) min").font(.footnote).foregroundStyle(.secondary)
                } else {
                    Text("ALL QUIET").font(.caption2.weight(.semibold)).foregroundStyle(.tint)
                    Text("Nothing scheduled").font(.headline)
                }
            }
        }
    }
}

private struct ZonesView: View {
    @Environment(WatchStore.self) private var store
    let id: String

    var body: some View {
        if let c = store.snapshot.controller(id) {
            List(c.zones.filter { c.mayRun(zone: $0.zone) }, id: \.zone) { z in
                NavigationLink(value: WatchStore.Route.minutes(c.id, z.zone)) {
                    HStack {
                        if z.name != "Zone \(z.zone)" {   // a named zone: its number too, as on the controller
                            Text("\(z.zone)").font(.footnote.monospacedDigit()).foregroundStyle(.blue).frame(width: 22)
                        }
                        Text(z.name).lineLimit(2)
                    }
                }
            }
            .navigationTitle("Water")
        }
    }
}

/// How long: turn the Digital Crown, then Start.
private struct MinutesView: View {
    @Environment(WatchStore.self) private var store
    let id: String
    let zone: Int
    @State private var crown = 5.0

    var body: some View {
        let minutes = Int(crown.rounded())
        let name = store.snapshot.controller(id)?.zoneName(zone) ?? "Zone \(zone)"
        VStack(spacing: 6) {
            if name != "Zone \(zone)" { Text(name).font(.footnote).foregroundStyle(.secondary).lineLimit(1) }   // the title already says "Zone 3"
            Text("\(minutes)")
                .font(.system(size: 52, weight: .semibold, design: .rounded).monospacedDigit())
                .contentTransition(.numericText(value: crown))
                .focusable()
                .digitalCrownRotation($crown, from: 1, through: 60, by: 1, sensitivity: .medium, isContinuous: false, isHapticFeedbackEnabled: true)
            Text(minutes == 1 ? "minute" : "minutes").font(.footnote).foregroundStyle(.secondary)
            Button {
                Task {
                    if await store.send(["cmd": "water", "c": id, "z": zone, "m": minutes]) { store.path = Array(store.path.prefix { if case .controller = $0 { return true }; return false }) }
                }
            } label: {
                if store.busy { ProgressView() } else { Label("Start", systemImage: "play.fill").frame(maxWidth: .infinity) }
            }
            .tint(.blue)
            .disabled(store.busy)
        }
        .navigationTitle("Zone \(zone)")
        .animation(.snappy, value: minutes)
    }
}

private struct RainDelayView: View {
    @Environment(WatchStore.self) private var store
    let id: String

    var body: some View {
        let current = store.snapshot.controller(id)?.rainDelay(at: Date()) ?? 0
        List {
            ForEach([0, 1, 2, 3, 7], id: \.self) { d in
                Button {
                    Task { if await store.send(["cmd": "rain", "c": id, "d": d]) { _ = store.path.popLast() } }
                } label: {
                    HStack {
                        Text(d == 0 ? "Off" : "\(d) day\(d == 1 ? "" : "s")")
                        Spacer()
                        if d == current { Image(systemName: "checkmark").foregroundStyle(.tint) }
                    }
                }
                .disabled(store.busy)
            }
        }
        .navigationTitle("Rain delay")
    }
}

#if DEBUG
/// -debugWatchRoute faces: each complication shape at about its size on a face, for screenshots (the real ones are
/// in WatchWidgets/, drawn by the same AccessoryStatus).
struct ComplicationGallery: View {
    @Environment(WatchStore.self) private var store
    var body: some View {
        if let c = store.snapshot.controllers.first {
            TimelineView(.periodic(from: .now, by: 1)) { ctx in
                ScrollView {
                    VStack(spacing: 10) {
                        AccessoryStatus(date: ctx.date, controller: c, family: .accessoryRectangular)
                            .frame(width: 184, height: 74).padding(4).border(.gray.opacity(0.4))
                        HStack(spacing: 10) {
                            AccessoryStatus(date: ctx.date, controller: c, family: .accessoryCircular)
                                .frame(width: 54, height: 54)
                            AccessoryStatus(date: ctx.date, controller: c, family: .accessoryInline)
                                .font(.footnote).lineLimit(1)
                        }
                    }
                }
            }
        }
    }
}
#endif
