import SwiftUI
import LawnbreakKit

/// Measuring a zone's rate with rain gauges: run it alone for 10 minutes, read the gauges in its own area,
/// and the average × 6 is inches an hour. 10 minutes keeps a fast spray zone under a 1.5 in gauge's top.
struct MeasureRate: View {
    let controller: ControllerStore
    let zone: Int
    let name: String
    let save: (Double) -> Void
    @Environment(\.dismiss) private var dismiss
    @State private var step = Step.ready
    @State private var readings = ["", "", ""]
    @FocusState private var focus: Int?
    @State private var endsAt: Date?
    @State private var askRate: Double?

    private func use(_ r: Double) { save(r); step = .done(r) }

    private enum Step { case ready, running, read, done(Double) }
    private static let minutes = 10

    private var values: [Double] {
        readings.compactMap { Double($0.replacingOccurrences(of: ",", with: ".")) }.filter { $0 >= 0 }
    }
    private var average: Double? { values.isEmpty ? nil : values.reduce(0, +) / Double(values.count) }
    private var runningHere: ModuleStatus.Run? {
        guard let c = controller.status?.current, c.zone == zone else { return nil }
        return c
    }

    var body: some View {
        NavigationStack {
            Form { content }
                .navigationTitle("Measure \(name)")
                .navigationBarTitleDisplayMode(.inline)
                .toolbar { ToolbarItem(placement: .cancellationAction) { Button("Close") { dismiss() } } }
        }
        .interactiveDismissDisabled(isRunning)
        .onChange(of: runningHere?.remaining_s, initial: true) { _, r in
            if let r, isRunning, endsAt == nil { endsAt = .now.addingTimeInterval(TimeInterval(r)) }
        }
        .onChange(of: runningHere == nil) { _, stopped in
            if stopped, isRunning { step = .read; focus = 0 }   // it finished (or was stopped elsewhere)
        }
    }

    private var isRunning: Bool { if case .running = step { true } else { false } }

    @ViewBuilder private var content: some View {
        switch step {
        case .ready:
            Section {
                Label("Spread gauges over this zone's own area, up to halfway to the next zone's sprinklers.", systemImage: "1.circle")
                Label("It runs \(name) alone for \(Self.minutes) minutes.", systemImage: "2.circle")
                Label("Then you read the gauges here.", systemImage: "3.circle")
            } footer: {
                FootText("A calm morning gives the truest number.")
            }
            Section {
                Button {
                    controller.run(zone: zone, minutes: Self.minutes)
                    step = .running
                } label: {
                    Text("Start \(Self.minutes) minutes").frame(maxWidth: .infinity)
                }
                .sproutButton()
                .disabled(!controller.canCommand)
                .listRowBackground(Color.clear).listRowInsets(EdgeInsets())
                Button("Already ran it? Enter readings") { step = .read; focus = 0 }.font(.lbCaption)
                    .frame(maxWidth: .infinity).listRowBackground(Color.clear)
            }
        case .running:
            Section {
                VStack(spacing: 8) {
                    if let endsAt, runningHere != nil {
                        TimelineView(.periodic(from: .now, by: 1)) { t in
                            Text(Duration.seconds(max(0, Int(endsAt.timeIntervalSince(t.date).rounded()))).formatted(.time(pattern: .minuteSecond)))
                                .font(.custom("JetBrainsMonoRoman-Medium", size: 44, relativeTo: .largeTitle)).monospacedDigit()
                        }
                        Text("\(name) is watering").font(.lbCaption).foregroundStyle(.secondary)
                    } else {
                        ProgressView()
                        Text("Starting \(name)…").font(.lbCaption).foregroundStyle(.secondary)
                    }
                }
                .frame(maxWidth: .infinity).padding(.vertical, 12)
            } footer: {
                FootText("You can leave this screen; it keeps going.")
            }
            Section {
                Button("Stop early", role: .destructive) { controller.stop(); step = .ready; endsAt = nil }
            }
        case .read:
            Section {
                ForEach(readings.indices, id: \.self) { i in
                    HStack {
                        Text("Gauge \(i + 1)")
                        TextField("0.25", text: $readings[i]).keyboardType(.decimalPad).multilineTextAlignment(.trailing)
                            .focused($focus, equals: i)
                        Text("in").foregroundStyle(.secondary)
                    }
                }
                Button("Add a gauge") { readings.append(""); focus = readings.count - 1 }
            } header: { Text("Readings") } footer: {
                if values.contains(where: { $0 >= 1.45 }) {
                    FootText("A gauge is full, so it may have overflowed.")
                } else {
                    FootText("Skip any that only caught spray from another zone.")
                }
            }
            if let a = average {
                Section {
                    LabeledContent("Average", value: String(format: "%.2f in", a))
                    LabeledContent("Rate", value: String(format: "%.2f in/hr", a * 60 / Double(Self.minutes)))
                    Button("Use this rate") {
                        let r = a * 60 / Double(Self.minutes)
                        if SprinklerRate.unusual(r) { askRate = r } else { use(r) }
                    }
                    .disabled(a <= 0)
                    .asksAboutRate($askRate) { use($0) }
                }
            }
        case .done(let r):
            Section {
                Label(String(format: "Saved: %.2f in/hr", r), systemImage: "checkmark.circle.fill").foregroundStyle(Theme.water)
            } footer: {
                FootText("Empty the gauges before measuring the next zone.")
            }
            Section { Button("Done") { dismiss() } }
        }
    }
}
