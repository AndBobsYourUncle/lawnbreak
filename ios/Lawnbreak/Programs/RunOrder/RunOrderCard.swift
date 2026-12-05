import SwiftUI
import LawnbreakKit

/// Run order on one controller: programs back to back from the first one's start times, the way people
/// group zones into programs and then chain them. The module keeps the later start times right
/// (firmware Api::reconcile_order), so changing A's run times moves B, and the controller still runs it all
/// on its own.
struct RunOrderCard: View {
    @Environment(ControllerStore.self) private var store
    @State private var editing = false

    var body: some View {
        let progs = store.order.compactMap { l in store.programs.first { $0.program == l } }
        Button { editing = true } label: {
            Card(padding: 14) {
                if progs.count < 2 {
                    HStack(spacing: 12) {
                        Image(systemName: "arrow.right.circle").font(.title2).foregroundStyle(Theme.sproutText)
                        VStack(alignment: .leading, spacing: 2) {
                            Text("Run programs back to back").font(.lbCardTitle)
                            Text("Set one start time; each program starts when the one before it finishes.")
                                .font(.lbCaption).foregroundStyle(.secondary)
                        }
                        Spacer(minLength: 0)
                        Image(systemName: "chevron.right").font(.footnote.weight(.semibold)).foregroundStyle(.tertiary)
                    }
                } else {
                    VStack(alignment: .leading, spacing: 10) {
                        HStack {
                            Text("Run order").eyebrow()
                            Spacer()
                            Text("Edit").font(.lbStrong).foregroundStyle(Theme.sproutText)
                        }
                        HStack(spacing: 8) {
                            ForEach(Array(progs.enumerated()), id: \.element.program) { i, p in
                                if i > 0 { Image(systemName: "arrow.right").font(.caption.weight(.bold)).foregroundStyle(.tertiary) }
                                ProgramBadge(letter: p.program, active: p.paused == nil).scaleEffect(0.8).frame(width: 36, height: 36)
                            }
                            Spacer(minLength: 0)
                        }
                        if !store.orderProblem.isEmpty {
                            Label(store.orderProblem, systemImage: "exclamationmark.triangle.fill").font(.lbCaption).foregroundStyle(Theme.sun)
                        } else if let s = RunOrder.timeline(progs, ownDays: store.orderOwnDays) {
                            Text(s).font(.lbData).foregroundStyle(.secondary)
                        }
                    }
                }
            }
        }
        .buttonStyle(.plain)
        .sheet(isPresented: $editing) { RunOrderSheet().environment(store) }
    }
}

enum RunOrder {
    /// "7:00 AM A → 7:45 AM B → done 8:25 AM", from the first start of each (paused ones take no time).
    static func timeline(_ progs: [Program], ownDays: [String] = []) -> String? {
        guard var t = progs.first?.editable.startMinutes.min() else { return nil }
        var parts: [String] = []
        for p in progs {
            if p.paused != nil { parts.append("\(p.program) paused"); continue }
            parts.append("\(t.clockText) \(p.program)" + (ownDays.contains(p.program) ? " (\(p.daysSummary))" : ""))
            t += (p.adjustedTotal + 59) / 60
        }
        return (parts + ["done \(t.clockText)"]).joined(separator: " → ")
    }
}
