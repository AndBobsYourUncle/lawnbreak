import PhotosUI
import SwiftUI
import LawnbreakKit

/// Zone walk test: each zone runs for a couple of minutes while you walk the yard and mark it good or
/// flag a problem. Problems go on the module as zone notes (every phone sees them); photos stay on this phone.
struct WalkTestView: View {
    @Environment(ControllerStore.self) private var store
    @Environment(\.dismiss) private var dismiss

    enum Mark: Equatable { case good, problem(String), skipped }
    enum Phase: Equatable { case setup, running, ended, summary }

    @State private var phase = Phase.setup
    @State private var chosen: Set<Int> = []
    @State private var minutes = 2
    @State private var queue: [Int] = []
    @State private var index = 0
    @State private var started = Date()
    @State private var tick = Date()   // redraws the countdown between status updates
    @State private var marks: [Int: Mark] = [:]
    @State private var flagging = false
    @State private var note = ""
    @State private var working = false
    @State private var error: String?

    private var zones: [ModuleStatus.Zone] { (store.status?.zones ?? []).filter { !$0.isHidden } }   // not the unused ones
    private var zone: ModuleStatus.Zone? { index < queue.count ? zones.first { $0.zone == queue[index] } : nil }

    var body: some View {
        NavigationStack {
            Group {
                switch phase {
                case .setup: setup
                case .running, .ended: running
                case .summary: summary
                }
            }
            .navigationTitle("Walk test")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    if phase == .running || phase == .ended {
                        Button("Stop test", role: .destructive) { Task { await finish() } }
                    } else {
                        Button(phase == .summary ? "Done" : "Cancel") { dismiss() }
                    }
                }
            }
            .alert("Couldn't do that", isPresented: Binding(get: { error != nil }, set: { if !$0 { error = nil } })) {
                Button("OK", role: .cancel) {}
            } message: { Text(error ?? "") }
        }
        .interactiveDismissDisabled(phase == .running || phase == .ended)
        .onAppear { if chosen.isEmpty { chosen = Set(zones.map(\.zone)) } }
        #if DEBUG
        .task {   // -debugWalk YES: start a 1-minute test of the first 3 zones (simulated controllers only)
            guard UserDefaults.standard.bool(forKey: "debugWalk"), store.id.hasPrefix("sim-") else { return }
            try? await Task.sleep(for: .seconds(1))
            minutes = 1
            chosen = Set(zones.prefix(3).map(\.zone))
            await begin()
        }
        #endif
        .task(id: phase) {
            // once a second: has the zone's time run out (or someone stopped it at the controller)? Then ask how it
            // looked. A few seconds' grace at the start, while the controller picks the run up.
            while phase == .running && !Task.isCancelled {
                try? await Task.sleep(for: .seconds(1))
                tick = Date()
                if store.status?.current?.zone != zone?.zone && Date().timeIntervalSince(started) > 5 { phase = .ended }
            }
        }
        .sheet(isPresented: $flagging) {
            if let z = zone {
                ProblemSheet(controllerID: store.id, zone: z, note: $note) { text in
                    flagging = false
                    Task { await next(.problem(text)) }
                }
            }
        }
    }

    // MARK: setup

    private var setup: some View {
        Form {
            Section {
                Text("Each zone runs on its own while you walk around and look: heads popping up, spray in the right place, no puddles or geysers. Mark it good or flag a problem, and the next one starts.")
                    .font(.callout)
            }
            Section {
                Stepper("\(minutes) min per zone", value: $minutes, in: 1...5)
                LabeledContent("About", value: "\(chosen.count * minutes) min in all")
            }
            Section {
                ForEach(zones) { z in
                    Toggle(isOn: Binding(get: { chosen.contains(z.zone) }, set: { if $0 { chosen.insert(z.zone) } else { chosen.remove(z.zone) } })) {
                        VStack(alignment: .leading, spacing: 1) {
                            Text(z.name)
                            if let n = z.note { Text("⚠︎ " + n).font(.lbCaption).foregroundStyle(Theme.sun) }
                        }
                    }
                }
            } header: { Text("Zones") }
            Section {
                Button {
                    Task { await begin() }
                } label: {
                    if working { ProgressView() } else { Label("Start with \(zones.first { chosen.contains($0.zone) }?.name ?? "")", systemImage: "figure.walk") }
                }
                .disabled(chosen.isEmpty || working || !store.canCommand)
            } footer: {
                if store.status?.current != nil { FootText("Something is watering; the test stops it first.") }
            }
        }
    }

    // MARK: running

    private var running: some View {
        VStack(spacing: 18) {
            Text("Zone \(index + 1) of \(queue.count)").eyebrow()
                .padding(.top, 8)
            if let z = zone {
                Text(z.name).font(Theme.display(34)).multilineTextAlignment(.center)
                if z.name != "Zone \(z.zone)" { Text("Zone \(z.zone)").font(.lbCaption).foregroundStyle(.secondary) }
            }
            ZStack {
                Circle().stroke(Theme.water.opacity(0.15), lineWidth: 14)
                Circle().trim(from: 0, to: progress)
                    .stroke(Theme.water, style: StrokeStyle(lineWidth: 14, lineCap: .round))
                    .rotationEffect(.degrees(-90))
                    .animation(.linear(duration: 1), value: progress)
                VStack(spacing: 4) {
                    if phase == .ended {
                        Image(systemName: "checkmark.circle").font(.system(size: 40)).foregroundStyle(.secondary)
                        Text("Done watering").font(.lbCaption).foregroundStyle(.secondary)
                    } else {
                        Image(systemName: "drop.fill").font(.system(size: 34)).foregroundStyle(Theme.water)
                        Text(remaining.minutesSeconds).font(Theme.display(30)).monospacedDigit()
                    }
                }
            }
            .frame(width: 200, height: 200)
            if let n = zone?.note {
                Label("Flagged before: \(n)", systemImage: "exclamationmark.triangle.fill").font(.lbCaption).foregroundStyle(Theme.sun)
            }
            Text(phase == .ended ? "How did it look?" : "Have a look around.").font(.lbCardTitle)
            Spacer(minLength: 0)
            VStack(spacing: 10) {
                Button { Task { await next(.good) } } label: {
                    Label("Looks good", systemImage: "hand.thumbsup.fill").frame(maxWidth: .infinity).padding(.vertical, 6)
                }
                .buttonStyle(.borderedProminent).tint(Theme.sprout).foregroundStyle(Theme.onSprout)
                Button { note = zone?.note ?? ""; flagging = true } label: {
                    Label("Problem…", systemImage: "exclamationmark.triangle.fill").frame(maxWidth: .infinity).padding(.vertical, 6)
                }
                .buttonStyle(.bordered).tint(Theme.sun)
                HStack {
                    Button("Run again") { Task { await runCurrent() } }
                    Spacer()
                    Button("Skip") { Task { await next(.skipped) } }
                }
                .font(.lbStrong).padding(.horizontal, 6)
            }
            .disabled(working || !store.canCommand)
        }
        .padding()
    }

    private var remaining: Int {
        _ = tick
        if let c = store.status?.current, c.zone == zone?.zone { return c.remaining_s }
        return max(0, minutes * 60 - Int(Date().timeIntervalSince(started)))
    }
    private var progress: Double { phase == .ended ? 1 : 1 - Double(remaining) / Double(max(minutes * 60, 1)) }

    // MARK: summary

    private var summary: some View {
        List {
            Section {
                let bad = marks.values.filter { if case .problem = $0 { return true } else { return false } }.count
                VStack(alignment: .leading, spacing: 4) {
                    Text(bad == 0 ? "All good" : "\(bad) problem\(bad == 1 ? "" : "s") flagged").font(Theme.display(26))
                    Text(bad == 0 ? "Every zone you checked looked fine." : "They're noted on each zone, so everyone with access sees them until they're cleared.")
                        .font(.lbCaption).foregroundStyle(.secondary)
                }
            }
            Section {
                ForEach(queue, id: \.self) { z in
                    let name = zones.first { $0.zone == z }?.name ?? "Zone \(z)"
                    HStack {
                        switch marks[z] {
                        case .good?: Image(systemName: "checkmark.circle.fill").foregroundStyle(Theme.sproutText)
                        case .problem?: Image(systemName: "exclamationmark.triangle.fill").foregroundStyle(Theme.sun)
                        default: Image(systemName: "minus.circle").foregroundStyle(.tertiary)
                        }
                        VStack(alignment: .leading, spacing: 1) {
                            Text(name)
                            if case .problem(let t)? = marks[z] { Text(t).font(.lbCaption).foregroundStyle(.secondary) }
                            if marks[z] == nil || marks[z] == .skipped { Text("Not checked").font(.lbCaption).foregroundStyle(.tertiary) }
                        }
                    }
                }
            }
        }
    }

    // MARK: actions

    private func begin() async {
        queue = zones.map(\.zone).filter { chosen.contains($0) }
        index = 0
        marks = [:]
        await runCurrent()
    }

    private func runCurrent() async {
        guard let z = zone else { return }
        working = true
        if store.status?.current != nil { _ = await store.perform(async: { try await $0.stop() }) }
        if let e = await store.perform(async: { try await $0.runZone(z.zone, minutes: minutes) }) {
            error = e
        } else {
            started = Date()
            phase = .running
        }
        working = false
    }

    private func next(_ m: Mark) async {
        guard let z = zone else { return }
        marks[z.zone] = m
        if case .problem(let text) = m { if let e = await store.flag(zone: z.zone, text) { error = e } }
        index += 1
        if index < queue.count { await runCurrent() } else { await finish() }
    }

    private func finish() async {
        if store.status?.current != nil { _ = await store.perform(async: { try await $0.stop() }) }
        phase = .summary
    }
}
