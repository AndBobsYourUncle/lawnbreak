import SwiftUI
import LawnbreakKit

/// Today's way into History: this week's watering at a glance.
struct HistoryCard: View {
    @Environment(ControllerStore.self) private var store
    @State private var week: [HistoryRun]?

    var body: some View {
        Card(padding: 14) {
            HStack(spacing: 12) {
                Image(systemName: "chart.bar.fill").font(.title2).foregroundStyle(Theme.sproutText).frame(width: 34)
                VStack(alignment: .leading, spacing: 2) {
                    Text("History").font(.lbCardTitle)
                    Text(summary).font(.lbCaption).foregroundStyle(.secondary)
                }
                Spacer(minLength: 0)
                Image(systemName: "chevron.right").font(.footnote.weight(.semibold)).foregroundStyle(.tertiary)
            }
        }
        .task(id: store.status?.current?.zone) { week = try? await store.api?.history(days: 7) }
    }

    private var summary: String {
        guard let week else { return "What ran, when, and how much water." }
        if week.isEmpty { return "Nothing watered in the last 7 days." }
        let secs = week.reduce(0) { $0 + $1.s }
        let litres = week.compactMap(\.litres).reduce(0, +)
        return "Last 7 days: " + secs.durationText + (litres > 0 ? " · ≈ " + WaterUnit.text(litres) : "")
    }
}
