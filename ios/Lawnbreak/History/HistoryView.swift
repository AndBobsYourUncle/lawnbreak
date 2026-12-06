import Charts
import SwiftUI
import LawnbreakKit

/// Watering history: what ran, when, for how long, who or what started it, and roughly how much water.
/// The module records every zone run (firmware Api::history_tick), whether it came from the schedule,
/// this app or the controller's own panel.
struct HistoryView: View {
    @Environment(ControllerStore.self) private var store
    @State private var days = 7
    @State private var runs: [HistoryRun]?
    @State private var error: String?
    @State private var picked: Date?

    private var cal: Calendar { .current }
    private var since: Date { cal.date(byAdding: .day, value: -(days - 1), to: cal.startOfDay(for: Date()))! }
    private var all: [HistoryRun] { (runs ?? []).filter { $0.date >= since } }
    private var shown: [HistoryRun] { all.filter { $0.zone > 0 } }   // zone runs; zone 0 is a weather skip
    private var hasFlow: Bool { store.status?.zones.contains { ($0.flow_lpm ?? 0) > 0 } ?? false }

    var body: some View {
        List {
            Section {
                Picker("Range", selection: $days) {
                    Text("7 days").tag(7)
                    Text("30 days").tag(30)
                }
                .pickerStyle(.segmented)
                .listRowBackground(Color.clear).listRowInsets(EdgeInsets())
            }
            if let error {
                Section { Text(error).foregroundStyle(Theme.alert) }
            } else if runs == nil {
                Section { HStack { ProgressView(); Text("Reading the history…").foregroundStyle(.secondary) } }
            } else {
                tiles
                chart
                byZone
                list
            }
        }
        .navigationTitle("History")
        .task(id: days) { await load() }
        .refreshable { await load() }
    }

    private func load() async {
        guard let api = store.api else { error = "Not connected"; return }
        do { runs = try await api.history(days: max(days, 30)); error = nil } catch { self.error = error.localizedDescription }
    }

    // MARK: totals

    private var tiles: some View {
        let secs = shown.reduce(0) { $0 + $1.s }
        let litres = shown.compactMap(\.litres).reduce(0, +)
        return Section {
            HStack(spacing: 10) {
                Tile(title: "Watered", value: secs.durationText)
                Tile(title: "Water", value: hasFlow ? "≈ " + WaterUnit.text(litres) : "–")
                Tile(title: "Runs", value: "\(runCount)")
            }
            .listRowBackground(Color.clear).listRowInsets(EdgeInsets())
        } footer: {
            NavigationLink { FlowRatesView() } label: {
                Text(hasFlow ? "Flow rates →" : "Add flow rates to see water use →").font(.lbCaption)
            }
        }
    }

    /// Zones back to back (within 2 minutes) are one run.
    private var runCount: Int {
        var n = 0, end = Int.min
        for r in shown.sorted(by: { $0.t < $1.t }) {
            if r.t > end + 120 { n += 1 }
            end = max(end, r.t + r.s)
        }
        return n
    }

    // MARK: minutes per day

    private var perDay: [(day: Date, minutes: Double)] {
        (0..<days).map { i in
            let d = cal.date(byAdding: .day, value: i, to: since)!
            let m = shown.filter { cal.isDate($0.date, inSameDayAs: d) }.reduce(0) { $0 + $1.s }
            return (d, Double(m) / 60)
        }
    }

    private var chart: some View {
        let data = perDay
        let sel = picked.flatMap { p in data.first { cal.isDate($0.day, inSameDayAs: p) } }
        return Section {
            Chart {
                ForEach(data, id: \.day) { d in
                    BarMark(x: .value("Day", d.day, unit: .day), y: .value("Minutes", d.minutes), width: .ratio(days == 7 ? 0.5 : 0.7))
                        .clipShape(UnevenRoundedRectangle(topLeadingRadius: 4, topTrailingRadius: 4))
                        .foregroundStyle(sel == nil || cal.isDate(sel!.day, inSameDayAs: d.day) ? Theme.sproutText : Theme.sproutText.opacity(0.35))
                }
                if let sel {
                    RuleMark(x: .value("Day", sel.day, unit: .day))
                        .foregroundStyle(.secondary.opacity(0.3))
                        .annotation(position: .top, overflowResolution: .init(x: .fit, y: .disabled)) {
                            VStack(spacing: 1) {
                                Text(sel.day.formatted(.dateTime.weekday(.abbreviated).month(.abbreviated).day())).font(.lbCaption).foregroundStyle(.secondary)
                                Text(sel.minutes == 0 ? "No watering" : Int(sel.minutes * 60).durationText).font(.lbData)
                            }
                            .padding(6).background(.background, in: RoundedRectangle(cornerRadius: 8))
                        }
                }
            }
            .chartXSelection(value: $picked)
            .chartYAxis { AxisMarks(position: .leading) { _ in AxisGridLine().foregroundStyle(.quaternary); AxisValueLabel() } }
            .chartXAxis {
                AxisMarks(values: .stride(by: .day, count: days == 7 ? 1 : 7)) { _ in
                    AxisValueLabel(format: days == 7 ? .dateTime.weekday(.narrow) : .dateTime.month(.abbreviated).day())
                }
            }
            .frame(height: 170)
            .padding(.vertical, 6)
            .accessibilityLabel("Minutes watered per day")
        } header: { Text("Minutes per day") }
    }

    // MARK: by zone

    private var byZone: some View {
        let groups = Dictionary(grouping: shown, by: \.zone).map { (zone: $0.key, secs: $0.value.reduce(0) { $0 + $1.s }, litres: $0.value.compactMap(\.litres).reduce(0, +)) }
            .sorted { $0.secs > $1.secs }
        let top = Double(groups.first?.secs ?? 1)
        return Section {
            if groups.isEmpty { Text("Nothing watered in this time.").foregroundStyle(.secondary) }
            ForEach(groups, id: \.zone) { g in
                VStack(alignment: .leading, spacing: 5) {
                    HStack {
                        Text(zoneName(g.zone))
                        Spacer()
                        Text(g.secs.durationText + (g.litres > 0 ? " · " + WaterUnit.text(g.litres) : "")).font(.lbData).foregroundStyle(.secondary)
                    }
                    GeometryReader { geo in
                        Capsule().fill(Theme.sproutText).frame(width: max(4, geo.size.width * Double(g.secs) / top), height: 4)
                    }
                    .frame(height: 4)
                }
            }
        } header: { Text("By zone") }
    }

    // MARK: every run

    private var list: some View {
        let byDay = Dictionary(grouping: all.reversed(), by: { cal.startOfDay(for: $0.date) }).sorted { $0.key > $1.key }
        return ForEach(byDay, id: \.key) { day, rs in
            Section {
                ForEach(rs) { r in
                    if r.zone == 0 {
                        Label {
                            VStack(alignment: .leading, spacing: 2) {
                                Text("Skipped for the weather")
                                Text(r.who).font(.lbCaption).foregroundStyle(.secondary)
                            }
                        } icon: { Image(systemName: "cloud.rain.fill").foregroundStyle(Theme.water) }
                    } else {
                    HStack(alignment: .firstTextBaseline) {
                        Text(r.date.formatted(date: .omitted, time: .shortened)).font(.lbData).foregroundStyle(.secondary).frame(width: 74, alignment: .leading)
                        VStack(alignment: .leading, spacing: 2) {
                            Text(zoneName(r.zone))
                            Text(sourceText(r)).font(.lbCaption).foregroundStyle(.secondary)
                        }
                        Spacer()
                        VStack(alignment: .trailing, spacing: 2) {
                            Text(r.running == true ? "Watering" : r.s.durationText).font(.lbData)
                            if let l = r.litres { Text(WaterUnit.text(l)).font(.lbCaption).foregroundStyle(.secondary) }
                        }
                    }
                    }
                }
            } header: { Text(day.formatted(.dateTime.weekday(.wide).month(.abbreviated).day())) }
        }
    }

    private func zoneName(_ z: Int) -> String { store.status?.zones.first { $0.zone == z }?.name ?? "Zone \(z)" }
    private func sourceText(_ r: HistoryRun) -> String {
        let prog = r.program == "manual" ? nil : store.programs.first { $0.program == r.program }?.title ?? "Program \(r.program)"
        switch r.source {
        case "schedule": return "Schedule" + (prog.map { " · \($0)" } ?? "")
        case "app": return (r.who.isEmpty ? "From the app" : "From the app · \(r.who)") + (prog.map { " · \($0)" } ?? "")
        default: return "At the controller" + (prog.map { " · \($0)" } ?? "")
        }
    }
}

private struct Tile: View {
    let title: String
    let value: String
    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(title).eyebrow()
            Text(value).font(Theme.display(22, relativeTo: .title3)).lineLimit(1).minimumScaleFactor(0.6)
        }
        .padding(12)
        .frame(maxWidth: .infinity, minHeight: 72, alignment: .topLeading)
        .background(Color(.secondarySystemGroupedBackground), in: RoundedRectangle(cornerRadius: 14, style: .continuous))
    }
}
