#if DEBUG
import SwiftUI
import WidgetKit
import LawnbreakKit

/// -debugWidgets YES: the Home Screen and Lock Screen widgets drawn from this phone's HomeSnapshot, at their real
/// sizes, for screenshots (the simulator's Home Screen can't be scripted). Sims only, like the other -debug… switches.
struct DebugWidgetGallery: View {
    @State private var snap = HomeSnapshot.load()
    @State private var now = Date()

    var body: some View {
        ScrollView {
            if let c = snap.controller(nil) {
                let e = HomeEntry(date: now, controller: c, zone: c.zones.first?.zone)
                VStack(alignment: .leading, spacing: 14) {
                    Text("Widgets · \(c.name)").font(.headline)
                    HStack(spacing: 14) {
                        tile(StatusView(e: e, family: .systemSmall), w: 158, h: 158)
                        tile(QuickWaterView(e: e), w: 158, h: 158)
                    }
                    tile(StatusView(e: e, family: .systemMedium), w: 338, h: 158)
                    HStack(spacing: 10) {
                        lock(StatusView(e: e, family: .accessoryCircular), w: 72, h: 72)
                        lock(StatusView(e: e, family: .accessoryRectangular), w: 160, h: 72)
                    }
                    lock(StatusView(e: e, family: .accessoryInline), w: 250, h: 26)
                    Text("Snapshot written \(c.updated.formatted(date: .omitted, time: .standard)) · \(c.upcoming.count) starts ahead")
                        .font(.caption).foregroundStyle(.secondary)
                }
                .padding()
            } else {
                Text("No snapshot yet").padding()
            }
        }
        .task {
            while !Task.isCancelled {
                try? await Task.sleep(for: .seconds(2))
                snap = HomeSnapshot.load()
                now = Date()
            }
        }
    }

    private func tile(_ v: some View, w: CGFloat, h: CGFloat) -> some View {
        v.padding(14).frame(width: w, height: h).background(Color.cardNight, in: RoundedRectangle(cornerRadius: 22)).environment(\.colorScheme, .dark)
    }
    private func lock(_ v: some View, w: CGFloat, h: CGFloat) -> some View {
        v.frame(width: w, height: h).padding(4).background(Color.gray.opacity(0.35), in: RoundedRectangle(cornerRadius: 12))
            .foregroundStyle(.white).environment(\.colorScheme, .dark)
    }
}
#endif
