import SwiftUI
#if os(iOS)
import AppIntents
#endif

// Brand colours, for the card: the widget can't see the app's Theme.
public extension Color {
    public static let cardSprout = Color(red: 0x4c / 255, green: 0xc3 / 255, blue: 0x8a / 255)
    public static let cardNight = Color(red: 0x07 / 255, green: 0x12 / 255, blue: 0x0c / 255)
    public static let cardWater = Color(red: 0x5a / 255, green: 0xb4 / 255, blue: 0xf0 / 255)
}

/// The Lock Screen card itself. Shared so the app can show the same card as a preview (Settings).
/// Nothing on it needs an update to move: the run's countdown and each zone's bar run off the planned times.
public struct WateringCard: View {
    public let attributes: WateringAttributes
    public let state: WateringAttributes.ContentState
    public var isStale = false
    public var body: some View {
        let s = state
        VStack(alignment: .leading, spacing: 8) {
            HStack(alignment: .firstTextBaseline) {
                Image(systemName: "drop.fill").foregroundStyle(Color.cardWater)
                Text("\(attributes.controllerName) · \(s.label)").font(.subheadline.weight(.semibold)).lineLimit(1)
                Spacer()
                if !isStale {
                    RunCountdown(state: s).font(.title3.weight(.semibold).monospacedDigit()).foregroundStyle(Color.cardSprout)
                        .multilineTextAlignment(.trailing).frame(maxWidth: 90, alignment: .trailing)
                }
            }
            StepRows(steps: s.steps, limit: 3)
            HStack {
                // stale: the run should be over and nothing has confirmed it
                Text(isStale ? "Should have finished at \(s.runEnd.formatted(date: .omitted, time: .shortened))"
                             : "Done at \(s.runEnd.formatted(date: .omitted, time: .shortened))")
                    .font(.caption).foregroundStyle(.secondary)
                Spacer()
                CardButtons(id: attributes.controllerID, canSkip: s.steps.count > 1 && !isStale)
            }
        }
        .padding(14)
        .foregroundStyle(.white)
    }

    public init(attributes: WateringAttributes, state: WateringAttributes.ContentState, isStale: Bool = false) {
        self.attributes = attributes
        self.state = state
        self.isStale = isStale
    }
}

/// Time left in the whole run.
public struct RunCountdown: View {
    public let state: WateringAttributes.ContentState
    public init(state: WateringAttributes.ContentState) { self.state = state }
    public var body: some View {
        Text(timerInterval: state.runStart...max(state.runEnd, state.runStart.addingTimeInterval(1)), countsDown: true)
    }
}

/// One row per zone: its name, a bar that fills while it waters, and its time left. A zone still to come shows
/// its full time and an empty bar; a finished one a full bar and 0:00. So whichever bar is filling is the zone
/// watering now, without the app telling the card.
public struct StepRows: View {
    public let steps: [WateringAttributes.Step]
    public let limit: Int
    public init(steps: [WateringAttributes.Step], limit: Int) {
        self.steps = steps
        self.limit = limit
    }
    /// Programs that run back to back get one row each, so the bar filling is the program watering now; a
    /// single program gets a row per zone.
    private var rows: [WateringAttributes.Step] {
        let programs = WateringAttributes.ContentState.programs(steps)
        guard programs.count > 1 else { return steps }
        return programs.compactMap { p in
            let mine = steps.filter { $0.program == p }
            guard let a = mine.first, let b = mine.last else { return nil }
            return .init(zone: a.zone, name: p, start: a.start, end: b.end, program: p)
        }
    }
    public var body: some View {
        let all = rows
        let shown = all.count > limit ? Array(all.prefix(limit - 1)) : all
        VStack(alignment: .leading, spacing: 5) {
            ForEach(Array(shown.enumerated()), id: \.offset) { _, st in
                let span = st.start...max(st.end, st.start.addingTimeInterval(1))
                HStack(spacing: 8) {
                    Text(st.name).font(.caption).lineLimit(1).frame(width: 104, alignment: .leading)
                    ProgressView(timerInterval: span, countsDown: false) { EmptyView() } currentValueLabel: { EmptyView() }
                        .tint(Color.cardSprout)
                    Text(timerInterval: span, countsDown: true).font(.caption.monospacedDigit()).foregroundStyle(.secondary)
                        .multilineTextAlignment(.trailing).frame(width: 42, alignment: .trailing)
                }
            }
            if all.count > shown.count {
                Text("+\(all.count - shown.count) more \(all.count - shown.count == 1 ? "zone" : "zones"), then done")
                    .font(.caption2).foregroundStyle(.secondary)
            }
        }
    }
}

public struct CardButtons: View {
    public let id: String
    public let canSkip: Bool
    public init(id: String, canSkip: Bool) {
        self.id = id
        self.canSkip = canSkip
    }
    public var body: some View {
        HStack(spacing: 8) {
            #if os(iOS)
            if canSkip {
                Button(intent: SkipZoneIntent(controllerID: id)) { Image(systemName: "forward.end.fill") }
                    .buttonStyle(.bordered).tint(.white)
            }
            Button(intent: StopWateringIntent(controllerID: id)) { Image(systemName: "stop.fill") }
                .buttonStyle(.borderedProminent).tint(Color.cardSprout).foregroundStyle(Color.cardNight)
            #endif
        }
        .font(.callout)
    }
}

public extension WateringAttributes.ContentState {
    /// A believable example, for previews: Back lawn's zones 10-13 from 7:00.
    public static func sample(now: Date = Date()) -> Self {
        let names = ["Front lawn", "Back lawn east", "Back lawn west", "Side strip"]
        let mins = [15, 10, 10, 10]
        var t = now.addingTimeInterval(-6 * 60)
        var steps: [WateringAttributes.Step] = []
        for (i, n) in names.enumerated() {
            let e = t.addingTimeInterval(TimeInterval(mins[i] * 60))
            steps.append(.init(zone: 10 + i, name: n, start: t, end: e))
            t = e
        }
        return .init(label: "Back lawn", steps: steps, runStart: now.addingTimeInterval(-6 * 60), runEnd: t)
    }
}
