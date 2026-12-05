import SwiftUI
import LawnbreakKit

/// "Back lawn and Program D overlap on Mondays": said plainly, with the one-tap fix when there is one.
struct OverlapCards: View {
    @Environment(ControllerStore.self) private var store
    @State private var working: String?
    @State private var error: String?

    var body: some View {
        ForEach(cards.prefix(3)) { c in
            let a = name(c.first), b = name(c.second)
            Card(padding: 14) {
                VStack(alignment: .leading, spacing: 8) {
                    Label(c.first == c.second ? "\(a)'s start times overlap" : "\(a) and \(b) overlap", systemImage: "exclamationmark.triangle.fill")
                        .font(.lbCardTitle).foregroundStyle(Theme.sun)
                    Text("\(Overlaps.when(c, store.programs).prefix(1).uppercased() + Overlaps.when(c, store.programs).dropFirst()), \(c.from.clockText)–\(c.until.clockText). "
                         + (c.first == c.second
                            ? "A start comes before the previous one has finished, so it waits. Space the start times out."
                            : "The controller waters one zone at a time, so \(b) would wait for \(a) and run late."))
                        .font(.lbCaption).foregroundStyle(.secondary)
                    if let f = fix(c) {
                        Button {
                            working = c.id
                            Task {
                                error = await store.setOrder(f.order, ownDays: f.ownDays)
                                working = nil
                            }
                        } label: {
                            if working == c.id { ProgressView() } else { Label("Run \(name(f.moving)) after \(name(f.after))", systemImage: "arrow.turn.down.right") }
                        }
                        .buttonStyle(.borderedProminent).tint(Theme.sprout).foregroundStyle(Theme.onSprout)
                        .disabled(working != nil || !store.canCommand)
                    }
                    if let error { Text(error).font(.lbCaption).foregroundStyle(Theme.alert) }
                }
            }
        }
    }

    private func name(_ l: String) -> String { store.programs.first { $0.program == l }?.title ?? "Program \(l)" }
    private func fix(_ c: Overlaps.Clash) -> Overlaps.Fix? {
        Overlaps.fix(c, programs: store.programs, order: store.order, ownDays: store.orderOwnDays)
    }
    /// One card per cause: clashes that the same move would fix are shown once.
    private var cards: [Overlaps.Clash] {
        var seen = Set<[String]>()
        return Overlaps.find(store.programs).filter { c in
            guard let f = fix(c) else { return true }
            return seen.insert(f.order).inserted
        }
    }
}
