import Charts
import SwiftUI
import LawnbreakKit

/// Feeding on a lawn's page (docs/feeding.md): its growing year here, the next feeding and how much to weigh out,
/// and what it's had this year. The module works it out from the grass and the yard's own temperature history.
/// The feeding sheets, shown by the lawn's page itself: a sheet hung on a section inside the Form closes when the
/// list redraws.
enum FeedingSheet: Identifiable {
    case setup(FeedingState.Group), fed(FeedingState.Group), howItWorks
    var id: String {
        switch self {
        case .setup: return "setup"
        case .fed: return "fed"
        case .howItWorks: return "how"
        }
    }
}

struct GroupFeedingSections: View {
    @Environment(ControllerStore.self) private var store
    let name: String
    @Binding var f: FeedingState?
    @Binding var sheet: FeedingSheet?
    var error: String?

    private var g: FeedingState.Group? { f?.group(name) }

    var body: some View {
        // One section that's always there carries the load and the sheets: modifiers on a view whose contents
        // swap (reading, then the plan) get torn down with it, closing a sheet that's open.
        if f == nil || g?.lawn == true {
            Section {
                if f == nil {
                    if let error { Text(error).foregroundStyle(Theme.alert) }
                    else { HStack { ProgressView(); Text("Reading…").foregroundStyle(.secondary) } }
                } else if let g {
                    content(g)
                }
            } header: { Text("Feeding") } footer: {
                VStack(alignment: .leading, spacing: 4) {
                    if f != nil, let error { Text(error).font(.lbCaption).foregroundStyle(Theme.alert) }
                    Button("How feeding works") { sheet = .howItWorks }.font(.lbCaption)
                }
            }
            if let g, g.ok, !g.log.isEmpty { logSection(g) }
        }
    }

    @ViewBuilder private func content(_ g: FeedingState.Group) -> some View {
        if let f, !f.climate.located {
            Text("Set a location in Weather first.").foregroundStyle(.secondary)
        } else if !g.ok {
            if f?.climate.loading == true || g.why == "Learning your yard's year" {
                HStack { ProgressView(); Text("Learning your yard's year…").foregroundStyle(.secondary) }
            } else {
                Text(f?.climate.error ?? g.why ?? "Not planned yet.").foregroundStyle(.secondary)
            }
        } else if let gp = g.gp {
            GrowingYear(gp: gp, plan: g.plan ?? [], today: f?.today ?? "")
                .padding(.vertical, 4)
            nextCard(g)
            if let year = g.year_n, year > 0 {
                let given = g.given_this_year ?? 0
                VStack(alignment: .leading, spacing: 6) {
                    LabeledContent("This year", value: "\(Int((min(given / year, 1) * 100).rounded()))% of its food")
                    ProgressView(value: min(given, year), total: year).tint(Theme.sprout)
                }
            }
            if g.isSetUp {
                Button { sheet = .fed(g) } label: { Label("Fed it", systemImage: "checkmark.circle") }
                Button { sheet = .setup(g) } label: { Label("Lawn size and bag", systemImage: "slider.horizontal.3") }
            } else {
                Button { sheet = .setup(g) } label: { Label("Add its size to see how much", systemImage: "ruler") }
            }
        }
    }

    @ViewBuilder private func nextCard(_ g: FeedingState.Group) -> some View {
        if let next = g.nextFeeding, let day = next.day {
            VStack(alignment: .leading, spacing: 4) {
                Text("Next: around " + day.formatted(.dateTime.month(.wide).day())).font(.lbStrong)
                Text(amount(g, next)).foregroundStyle(.secondary)
                Text(status(g, next)).font(.lbCaption).foregroundStyle(.secondary)
            }
            .padding(.vertical, 2)
        } else {
            Text("Nothing planned in the next year.").foregroundStyle(.secondary)
        }
    }

    private func amount(_ g: FeedingState.Group, _ next: FeedingState.Feeding) -> String {
        if next.lb > 0 {
            return "Weigh out " + Self.lb(next.lb) + " of " + (g.settings.bag?.label ?? "your bag")
        }
        return g.isSetUp ? "Add your bag's numbers to see how much." : "A light feeding."
    }

    private func status(_ g: FeedingState.Group, _ next: FeedingState.Feeding) -> String {
        let days = Calendar.current.dateComponents([.day], from: Calendar.current.startOfDay(for: .now), to: next.day ?? .now).day ?? 0
        if g.resting == true {
            let hot = !g.warm && (f?.climate.month_c?[Calendar.current.component(.month, from: .now) - 1] ?? 0) > 24
            return hot ? "Resting now: too hot to use food." : "Resting now: too cold to use food."
        }
        return days <= 14 ? "A good time to feed." : "Planned for when it grows well."
    }

    /// The first time, the module learns the yard's year (a minute or so): ask again until it has.
    /// `show` gets each answer, so the page can say it's learning meanwhile.
    static func load(_ api: ModuleAPI, show: (FeedingState) -> Void) async throws {
        var r = try await api.feeding()
        show(r)
        for _ in 0..<11 where r.climate.loading {
            try await Task.sleep(for: .seconds(10))
            r = try await api.feeding()
            show(r)
        }
    }

    static func lb(_ v: Double) -> String { v.formatted(.number.precision(.fractionLength(0...1))) + " lb" }

    private func logSection(_ g: FeedingState.Group) -> some View {
        Section {
            ForEach(g.log.reversed()) { e in
                LabeledContent(Date(timeIntervalSince1970: TimeInterval(e.at)).formatted(.dateTime.month().day().year()),
                               value: e.what == "iron" ? "Iron" : (e.lb > 0 ? Self.lb(e.lb) + " of " : "") + e.what)
            }
            .onDelete { idx in
                let items = Array(g.log.reversed())
                for i in idx { Task { await unfed(items[i].at) } }
            }
        } header: { Text("Fed") }
    }

    private func unfed(_ at: Int) async {
        guard let api = store.api else { return }
        if let r = try? await api.unfed(group: name, at: at) { f = r }
    }
}

/// How fast the grass can grow here, month by month (0 to 1, from the yard's own temperatures), with the
/// feedings on it: filled when done, hollow when planned, and today.
struct GrowingYear: View {
    let gp: [Double]
    let plan: [FeedingState.Feeding]
    let today: String

    private struct Point: Identifiable { let x: Double; let y: Double; var id: Double { x } }

    /// Month as a position: January is 0.5 (its middle) through December 11.5.
    private static func x(_ date: String) -> Double? {
        let p = date.split(separator: "-").compactMap { Int($0) }
        guard p.count == 3 else { return nil }
        return Double(p[1] - 1) + (Double(p[2]) - 0.5) / 30.5
    }

    private func y(at x: Double) -> Double {   // between the months' middles
        let m = x - 0.5
        let a = Int(floor(m)), t = m - floor(m)
        let v0 = gp[(a + 12) % 12], v1 = gp[(a + 13) % 12]
        return v0 + (v1 - v0) * t
    }

    private var curve: [Point] {
        // the year wraps: December's value just before January, January's just after December
        [Point(x: 0, y: (gp[11] + gp[0]) / 2)] + gp.enumerated().map { Point(x: Double($0.offset) + 0.5, y: $0.element) } +
            [Point(x: 12, y: (gp[11] + gp[0]) / 2)]
    }

    private var summary: String {
        let best = gp.enumerated().sorted { $0.element > $1.element }.prefix(2).map { Calendar.current.monthSymbols[$0.offset] }
        let feeds = plan.compactMap { $0.day?.formatted(.dateTime.month(.wide)) }
        return "Grows best in \(best.joined(separator: " and ")). Feedings in \(ListFormatter.localizedString(byJoining: feeds))."
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text("Growing season").font(.lbCaption).foregroundStyle(.secondary)
            Chart {
                ForEach(curve) { p in
                    AreaMark(x: .value("Month", p.x), y: .value("Growth", p.y))
                        .interpolationMethod(.catmullRom)
                        .foregroundStyle(LinearGradient(colors: [Theme.sprout.opacity(0.35), Theme.sprout.opacity(0.04)], startPoint: .top, endPoint: .bottom))
                    LineMark(x: .value("Month", p.x), y: .value("Growth", p.y))
                        .interpolationMethod(.catmullRom)
                        .foregroundStyle(Theme.sprout)
                        .lineStyle(StrokeStyle(lineWidth: 2, lineCap: .round))
                }
                if let t = Self.x(today) {
                    RuleMark(x: .value("Today", t))
                        .foregroundStyle(.secondary.opacity(0.6))
                        .lineStyle(StrokeStyle(lineWidth: 1, dash: [3, 3]))
                        .annotation(position: .top, alignment: .center, spacing: 2) {
                            Text("Today").font(.system(size: 10, weight: .medium)).foregroundStyle(.secondary)
                        }
                }
                ForEach(plan) { feed in
                    if let px = Self.x(feed.date) {
                        PointMark(x: .value("Month", px), y: .value("Growth", y(at: px)))
                            .symbol {
                                Circle()
                                    .strokeBorder(Theme.sprout, lineWidth: 2)
                                    .background(Circle().fill(feed.done ? Theme.sprout : Color(.systemBackground)))
                                    .frame(width: 11, height: 11)
                            }
                    }
                }
            }
            .chartXScale(domain: 0...12)
            .chartYScale(domain: 0...1.15)
            .chartYAxis(.hidden)
            .chartXAxis {
                AxisMarks(values: (0..<12).map { Double($0) + 0.5 }) { v in
                    AxisValueLabel {
                        if let d = v.as(Double.self) {
                            Text(Calendar.current.veryShortMonthSymbols[Int(d)]).font(.system(size: 11)).foregroundStyle(.secondary)
                        }
                    }
                }
            }
            .frame(height: 120)
            .accessibilityElement(children: .ignore)
            .accessibilityLabel("Growing season")
            .accessibilityValue(summary)
            HStack(spacing: 14) {
                legend(filled: false, "Planned")
                legend(filled: true, "Done")
            }
            .font(.lbCaption).foregroundStyle(.secondary)
        }
    }

    private func legend(filled: Bool, _ s: String) -> some View {
        HStack(spacing: 5) {
            Circle().strokeBorder(Theme.sprout, lineWidth: 2)
                .background(Circle().fill(filled ? Theme.sprout : .clear))
                .frame(width: 9, height: 9)
            Text(s)
        }
    }
}

/// The lawn's size, clippings and the bag in use.
struct FeedingSetup: View {
    @Environment(ControllerStore.self) private var store
    @Environment(\.dismiss) private var dismiss
    let group: FeedingState.Group
    var saved: (FeedingState) -> Void
    @State private var area = ""
    @State private var clippings = true
    @State private var n = ""
    @State private var p = ""
    @State private var k = ""
    @State private var slow = ""
    @State private var saving = false
    @State private var error: String?

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    LabeledContent("Square feet") {
                        TextField("2000", text: $area).keyboardType(.numberPad).multilineTextAlignment(.trailing)
                    }
                } header: { Text("Lawn size") } footer: {
                    FootText("Pace it out, or measure it in a map app.")
                }
                Section {
                    Toggle("Clippings stay on the lawn", isOn: $clippings)
                } footer: { FootText("They feed it, so it needs a quarter less.") }
                Section {
                    HStack(spacing: 8) {
                        number("N", $n); Text("-").foregroundStyle(.secondary)
                        number("P", $p); Text("-").foregroundStyle(.secondary)
                        number("K", $k)
                    }
                    LabeledContent("Slow-release %") {
                        TextField("Not sure", text: $slow).keyboardType(.numberPad).multilineTextAlignment(.trailing)
                    }
                } header: { Text("Your bag") } footer: {
                    FootText("The big numbers on the bag, like 32-0-10.")
                }
                if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
            }
            .navigationTitle(group.group)
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button("Cancel") { dismiss() } }
                ToolbarItem(placement: .confirmationAction) { Button("Save") { save() }.disabled(saving || Int(area) == nil) }
            }
            .onAppear {
                let s = group.settings
                area = s.area_sqft > 0 ? "\(s.area_sqft)" : ""
                clippings = s.clippings
                if let b = s.bag {
                    n = Self.fmt(b.n); p = Self.fmt(b.p); k = Self.fmt(b.k); slow = b.slow.map { "\($0)" } ?? ""
                }
            }
        }
    }

    static func fmt(_ v: Double) -> String { v.formatted(.number.precision(.fractionLength(0...1)).grouping(.never)) }

    private func number(_ label: String, _ v: Binding<String>) -> some View {
        TextField(label, text: v).keyboardType(.decimalPad).multilineTextAlignment(.center)
            .padding(.vertical, 6).background(RoundedRectangle(cornerRadius: 8).fill(Color(.tertiarySystemFill)))
    }

    private func save() {
        guard let api = store.api, let a = Int(area) else { return }
        var fields: [String: Any] = ["area_sqft": a, "clippings": clippings]
        if let nn = Double(n), nn > 0 {
            var bag: [String: Any] = ["n": nn, "p": Double(p) ?? 0, "k": Double(k) ?? 0]
            bag["slow"] = Int(slow).map { $0 as Any } ?? NSNull()
            fields["bag"] = bag
        }
        saving = true
        Task {
            do { saved(try await api.setFeeding(group: group.group, fields)); dismiss() }
            catch { self.error = error.localizedDescription }
            saving = false
        }
    }
}

/// Log a feeding: how much was weighed out, and how to spread it.
struct FedSheet: View {
    @Environment(ControllerStore.self) private var store
    @Environment(\.dismiss) private var dismiss
    let group: FeedingState.Group
    var saved: (FeedingState) -> Void
    @State private var lb = ""
    @State private var iron = false
    @State private var saving = false
    @State private var error: String?

    private var planned: Double { group.nextFeeding?.lb ?? 0 }

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    Picker("What", selection: $iron) {
                        Text(group.settings.bag?.label ?? "Lawn food").tag(false)
                        Text("Iron").tag(true)
                    }
                    .pickerStyle(.segmented)
                    if !iron {
                        LabeledContent("Pounds weighed out") {
                            TextField("0", text: $lb).keyboardType(.decimalPad).multilineTextAlignment(.trailing)
                        }
                    }
                } footer: {
                    FootText(iron ? "Iron greens it for a few weeks." : "Weighed, it knows what the lawn got.")
                }
                if !iron, let v = Double(lb), v > 0 {
                    Section { SpreadDiagram(each: v / 2) } header: { Text("How to spread it") }
                }
                if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
            }
            .navigationTitle("Fed it")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button("Cancel") { dismiss() } }
                ToolbarItem(placement: .confirmationAction) { Button("Save") { save() }.disabled(saving || (!iron && Double(lb) == nil)) }
            }
            .onAppear { if planned > 0 { lb = FeedingSetup.fmt(planned) } }
        }
    }

    private func save() {
        guard let api = store.api else { return }
        saving = true
        Task {
            do { saved(try await api.fed(group: group.group, lb: iron ? nil : Double(lb), what: iron ? "iron" : nil)); dismiss() }
            catch { self.error = error.localizedDescription }
            saving = false
        }
    }
}

/// Half one way, half across it: even, with no stripes.
struct SpreadDiagram: View {
    let each: Double

    var body: some View {
        HStack(spacing: 16) {
            ZStack {
                RoundedRectangle(cornerRadius: 10).fill(Theme.sprout.opacity(0.18))
                RoundedRectangle(cornerRadius: 10).strokeBorder(Theme.sprout.opacity(0.5), lineWidth: 1)
                VStack(spacing: 10) {
                    ForEach(0..<3, id: \.self) { _ in
                        Image(systemName: "arrow.left.and.right").font(.system(size: 13, weight: .semibold)).foregroundStyle(Theme.sprout)
                    }
                }
                HStack(spacing: 14) {
                    ForEach(0..<3, id: \.self) { _ in
                        Image(systemName: "arrow.up.and.down").font(.system(size: 13, weight: .semibold)).foregroundStyle(Theme.water)
                    }
                }
            }
            .frame(width: 96, height: 78)
            .accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 6) {
                Label(GroupFeedingSections.lb(each) + " this way", systemImage: "arrow.left.and.right").foregroundStyle(Theme.sprout)
                Label(GroupFeedingSections.lb(each) + " across it", systemImage: "arrow.up.and.down").foregroundStyle(Theme.water)
                Text("Dial at about half.").font(.lbCaption).foregroundStyle(.secondary)
            }
            .font(.lbBody)
        }
        .padding(.vertical, 4)
    }
}

/// Feeding, explained in a sheet: the short version of docs/feeding.md.
struct FeedingHowItWorks: View {
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 24) {
                    part("Your yard's year", "chart.line.uptrend.xyaxis") {
                        para("Each grass grows best at its own temperature: fescue in the 60s and 70s, bermuda in the 80s.")
                        para("It learned your yard's year from ten years of temperatures right where you are.")
                    }
                    part("When", "calendar") {
                        para("Food only helps while grass grows, so it feeds in the months it grows best.")
                        para("Cool-season grass rests in winter and in summer heat, so it gets none then.")
                    }
                    part("How much", "scalemass.fill") {
                        para("Each grass needs so much a year. Clippings left on cover a quarter.")
                        para("Sandy soil gets smaller feedings. Weigh it out, then spread half each way.")
                    }
                    part("Which bag", "bag.fill") {
                        para("A big first number and a 0 in the middle, unless a soil test says otherwise.")
                        para("Any brand works. It reads the three numbers on the bag you already have.")
                    }
                }
                .padding(20)
            }
            .navigationTitle("How feeding works")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .confirmationAction) { Button("Done") { dismiss() } } }
        }
        .presentationDetents([.large])
    }

    private func part<C: View>(_ title: String, _ icon: String, @ViewBuilder _ content: () -> C) -> some View {
        VStack(alignment: .leading, spacing: 10) {
            Label(title, systemImage: icon).font(.lbStrong).foregroundStyle(Theme.water)
            content()
        }
    }

    private func para(_ s: String) -> some View {
        Text(s).font(.lbBody).fixedSize(horizontal: false, vertical: true)
    }
}
