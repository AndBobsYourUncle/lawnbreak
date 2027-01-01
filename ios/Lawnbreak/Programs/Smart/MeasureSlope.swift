import CoreMotion
import SwiftUI

/// The plain answers to "how steep is it?", each saved as a percent in its range (rise over run: 1 foot in 10 is 10%).
enum Slope {
    struct Step { let percent: Int; let name: String; let detail: String; let icon: String }
    static let steps = [
        Step(percent: 0, name: "Flat", detail: "Looks level. Up to 3%.", icon: "minus"),
        Step(percent: 6, name: "Slight", detail: "You notice it, but it's an easy walk. 4 to 7%.", icon: "line.diagonal"),
        Step(percent: 10, name: "Moderate", detail: "About like a wheelchair ramp. 8 to 12%.", icon: "triangle"),
        Step(percent: 20, name: "Steep", detail: "Steeper than that. Over 12%.", icon: "mountain.2"),
    ]
}

/// The phone as a level: how far its long side is from level, as a percent grade. Only the long side counts, so it can
/// stand on its edge (best: the camera bump would tip it lying down) and lean to either side.
@Observable final class Level {
    private(set) var percent: Double?
    private(set) var steady = false
    /// Which way to turn the number so it reads upright with the phone on its edge.
    private(set) var turn = 0.0
    let works: Bool
    private let motion = CMMotionManager()
    private var recent: [Double] = []

    init() {
        #if targetEnvironment(simulator)
        works = true
        #else
        works = motion.isDeviceMotionAvailable
        #endif
    }

    static func grade(_ y: Double) -> Double { min(100, 100 * tan(asin(min(1, abs(y))))) }

    func start() {
        #if targetEnvironment(simulator)
        (percent, steady) = (UserDefaults.standard.object(forKey: "debugGrade") as? Double ?? 7.4, true)
        #else
        motion.deviceMotionUpdateInterval = 0.05
        motion.startDeviceMotionUpdates(to: .main) { [weak self] m, _ in
            guard let self, let g = m?.gravity else { return }
            recent.append(Self.grade(g.y))
            if recent.count > 20 { recent.removeFirst(recent.count - 20) }   // the last second
            percent = recent.reduce(0, +) / Double(recent.count)
            steady = recent.count == 20 && (recent.max() ?? 0) - (recent.min() ?? 0) < 1
            if abs(g.x) > 0.7 { turn = g.x > 0 ? -90 : 90 } else if abs(g.x) < 0.4 { turn = 0 }
        }
        #endif
    }
    func stop() { motion.stopDeviceMotionUpdates() }
}

/// Measuring a slope: a straight board down the hill, the phone's long edge on it, a few spots, averaged.
struct MeasureSlope: View {
    let name: String
    let save: (Int) -> Void
    @Environment(\.dismiss) private var dismiss
    @State private var level = Level()
    @State private var spots: [Double] = []

    private var average: Int { Int((spots.reduce(0, +) / Double(max(spots.count, 1))).rounded()) }

    var body: some View {
        NavigationStack {
            Form {
                if level.works { content } else {
                    Section { Text("This device can't measure a slope.") } footer: { FootText("Use an iPhone, or pick from the list.") }
                }
            }
            .navigationTitle("Measure the slope")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .cancellationAction) { Button("Close") { dismiss() } } }
        }
        .onAppear { level.start(); UIApplication.shared.isIdleTimerDisabled = true }
        .onDisappear { level.stop(); UIApplication.shared.isIdleTimerDisabled = false }
        .sensoryFeedback(.success, trigger: spots.count) { $1 > $0 }
    }

    @ViewBuilder private var content: some View {
        Section {
            Label("Lay a straight board on the ground, pointing downhill.", systemImage: "1.circle")
            Label("Stand the phone on the board, on its long edge.", systemImage: "2.circle")
            Label("Hold it still and add the spot. Try a few.", systemImage: "3.circle")
        }
        Section {
            Text(level.percent.map { "\(Int($0.rounded()))%" } ?? "…")
                .font(.custom("JetBrainsMonoRoman-Medium", size: 64, relativeTo: .largeTitle)).monospacedDigit()
                .rotationEffect(.degrees(level.turn))
                .animation(.snappy, value: level.turn)
                .frame(maxWidth: .infinity, minHeight: 170)
                .accessibilityLabel("Slope").accessibilityValue(level.percent.map { "\(Int($0.rounded())) percent" } ?? "")
            Button {
                if let p = level.percent { spots.append(p) }
            } label: {
                Text(level.steady ? "Add this spot" : "Hold still…").frame(maxWidth: .infinity)
            }
            .sproutButton()
            .disabled(!level.steady)
        }
        if !spots.isEmpty {
            Section {
                ForEach(spots.indices, id: \.self) { i in
                    LabeledContent("Spot \(i + 1)", value: "\(Int(spots[i].rounded()))%")
                }
                .onDelete { spots.remove(atOffsets: $0) }
                if spots.count > 1 { LabeledContent("Average", value: "\(average)%").fontWeight(.semibold) }
                Button("Use \(average)% for \(name)") { save(average); dismiss() }
            } footer: {
                FootText("Part flat, part hill? Measure the hill.")
            }
        }
    }
}
