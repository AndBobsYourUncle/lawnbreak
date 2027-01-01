import SwiftUI
import LawnbreakKit

struct ProgramBadge: View {
    let letter: String
    var active = true
    var body: some View {
        Text(letter)
            .font(Theme.display(22, relativeTo: .title3))
            .foregroundStyle(active ? .white : .secondary)
            .frame(width: 44, height: 44)
            .background(active ? AnyShapeStyle(LinearGradient(colors: [Theme.leaf, Theme.leafDeep], startPoint: .top, endPoint: .bottom))
                               : AnyShapeStyle(Color(.tertiarySystemFill)),
                        in: RoundedRectangle(cornerRadius: 12, style: .continuous))
    }
}

struct ProgramCard: View {
    @Environment(ControllerStore.self) private var store
    let program: Program

    var body: some View {
        Card {
            HStack(alignment: .top, spacing: 14) {
                ProgramBadge(letter: program.program, active: program.isScheduled)
                VStack(alignment: .leading, spacing: 6) {
                    HStack {
                        VStack(alignment: .leading, spacing: 0) {
                            Text(program.title).font(.lbCardTitle)
                            if program.hasName { Text("Program \(program.program)").font(.lbCaption).foregroundStyle(.tertiary) }
                        }
                        Spacer()
                        if program.isSmart {
                            Label("Smart", systemImage: "drop.degreesign").font(.lbCaption.weight(.semibold))
                                .padding(.horizontal, 8).padding(.vertical, 4)
                                .background(Theme.sproutSoft, in: Capsule()).foregroundStyle(Theme.sproutText)
                        }
                        Image(systemName: "chevron.right").font(.footnote.weight(.semibold)).foregroundStyle(.tertiary)
                    }
                    if let pz = program.paused {
                        Label("Paused", systemImage: "pause.circle.fill").font(.lbStrong).foregroundStyle(Theme.sun)
                        Text(([pz.note.isEmpty ? nil : pz.note, "since " + pz.sinceDate.formatted(.dateTime.month(.abbreviated).day())]
                                .compactMap { $0 }).joined(separator: " · "))
                            .font(.lbCaption).foregroundStyle(.secondary)
                        if !pz.starts.isEmpty {
                            FlowChips(items: program.editable.startMinutes.map { $0.clockText }, muted: true)
                        }
                    } else if let f = program.follows, !f.isEmpty {
                        Text(program.daysSummary).font(.lbCaption).foregroundStyle(.secondary)
                        HStack(spacing: 6) {
                            Label("After \(store.programs.first { $0.program == f }?.title ?? "Program \(f)")", systemImage: "arrow.turn.down.right").font(.lbCaption.weight(.semibold))
                                .padding(.horizontal, 8).padding(.vertical, 4)
                                .background(Theme.sproutSoft, in: Capsule()).foregroundStyle(Theme.sproutText)
                            if let m = program.startMinutes.min() { Text(m.clockText).font(.lbData).foregroundStyle(.secondary) }
                        }
                        Text("\(program.run_times.filter { $0.seconds > 0 }.count) zones · \(program.adjustedTotal.durationText)"
                             + (program.seasonal_pct != 100 ? " · \(program.seasonal_pct)%" : ""))
                            .font(.lbCaption).foregroundStyle(.secondary)
                    } else if program.isSmart && !program.days.contains(true) {
                        Text("Nothing due this week").font(.lbCaption).foregroundStyle(.secondary)
                        if !store.programs.contains(where: \.willRun) {
                            Text("The alarm light may blink. That's OK.").font(.lbCaption).foregroundStyle(.secondary)
                        }
                    } else if program.isScheduled {
                        Text(program.daysSummary).font(.lbCaption).foregroundStyle(.secondary)
                        FlowChips(items: program.startMinutes.map { $0.clockText })
                        Text("\(program.run_times.filter { $0.seconds > 0 }.count) zones · \(program.adjustedTotal.durationText)"
                             + (program.seasonal_pct != 100 ? " · \(program.seasonal_pct)%" : ""))
                            .font(.lbCaption).foregroundStyle(.secondary)
                    } else {
                        Text(program.starts.isEmpty ? "Not scheduled: no start times" : "Not scheduled: no zones")
                            .font(.lbCaption).foregroundStyle(.secondary)
                    }
                }
            }
        }
    }
}

struct FlowChips: View {
    let items: [String]
    var muted = false   // a paused program's times: kept, but not running
    var body: some View {
        // rows of as many as fit: a slope's short rounds can take all six
        LazyVGrid(columns: [GridItem(.adaptive(minimum: 84), spacing: 6, alignment: .leading)], alignment: .leading, spacing: 6) {
            ForEach(items, id: \.self) { t in
                Text(t)
                    .font(.lbData).lineLimit(1).minimumScaleFactor(0.7)
                    .padding(.horizontal, 8).padding(.vertical, 4)
                    .background(muted ? AnyShapeStyle(Color(.tertiarySystemFill)) : AnyShapeStyle(Theme.sproutSoft), in: Capsule())
                    .foregroundStyle(muted ? AnyShapeStyle(.secondary) : AnyShapeStyle(Theme.sproutText))
                    .strikethrough(muted, color: .secondary)
            }
        }
    }
}
