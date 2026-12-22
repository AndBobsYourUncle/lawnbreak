import SwiftUI
import LawnbreakKit

/// Mowing on a lawn's page (docs/mowing.md): how high to cut it, about when it's next due, and Mowed it, which
/// teaches the module how fast this lawn grows. The page shows its sheet and question (see FeedingSheet).
struct GroupMowingSections: View {
    @Environment(ControllerStore.self) private var store
    let name: String
    @Binding var m: MowingState?
    @Binding var asking: Bool       // how much came off?
    @Binding var howItWorks: Bool
    @State private var error: String?

    var body: some View {
        if let m, let g = m.group(name), g.lawn, g.ok, let height = g.height, let mowAt = g.mow_at {
            Section {
                VStack(alignment: .leading, spacing: 10) {
                    MowDrawing(height: height, mowAt: mowAt, now: g.now_in)
                    Text(headline(g, hot: m.hot)).font(.lbStrong)
                    Text("Cut at \(Self.inches(height)). Mow when it reaches \(Self.inches(mowAt)).")
                        .font(.lbCaption).foregroundStyle(.secondary)
                    if g.raised == true, g.own_height != true {
                        Text("Half an inch higher for the summer heat.").font(.lbCaption).foregroundStyle(.secondary)
                    }
                }
                .padding(.vertical, 4)
                Button { asking = true } label: { Label("Mowed it", systemImage: "checkmark.circle") }
                Picker("Cutting height", selection: Binding(get: { g.own_height == true ? height : 0 }, set: { set($0) })) {
                    Text("Recommended").tag(0.0)
                    ForEach(choices(g), id: \.self) { Text(Self.inches($0)).tag($0) }
                }
            } header: { Text("Mowing") } footer: {
                VStack(alignment: .leading, spacing: 4) {
                    if let error { Text(error).font(.lbCaption).foregroundStyle(Theme.alert) }
                    Button("How mowing works") { howItWorks = true }.font(.lbCaption)
                }
            }
            if !g.log.isEmpty {
                let recent = Array(g.log.suffix(5).reversed())
                Section {
                    ForEach(recent) { e in
                        LabeledContent(Date(timeIntervalSince1970: TimeInterval(e.at)).formatted(.dateTime.month().day().year()),
                                       value: ["tips": "Just the tips", "third": "About a third", "more": "More than a third"][e.cut] ?? "")
                    }
                    .onDelete { idx in for i in idx { undo(recent[i].at) } }
                } header: { Text("Mowed") }
            }
        }
    }

    private func headline(_ g: MowingState.Group, hot: Bool) -> String {
        let days = g.days ?? 0
        switch g.state {
        case "due", "late":
            if hot { return "Ready, but wait for a cooler day." }
            return g.state == "due" ? "Good time to mow." : "It's probably ready for a mow."
        case "resting": return "Resting. No need to mow."
        case "wait":
            if let a = MowingState.day(g.from), let b = MowingState.day(g.to) {
                return "Next: around " + (a..<max(b, a.addingTimeInterval(86400))).formatted(.interval.month(.abbreviated).day())
            }
            return ""
        default:
            return days > 35 ? "Barely growing. Mow only if it's long." : "About every \(days) days right now."
        }
    }

    /// The range for the grass, in half inches, and the owner's own if it's outside it.
    private func choices(_ g: MowingState.Group) -> [Double] {
        var out = Array(stride(from: g.low ?? 1, through: g.top ?? 4, by: 0.5))
        if g.own_height == true, let h = g.height, !out.contains(h) { out.append(h); out.sort() }
        return out
    }

    private func set(_ h: Double) {
        guard let api = store.api else { return }
        Task {
            do { m = try await api.setMowing(group: name, ["height": h > 0 ? h as Any : NSNull()]); error = nil }
            catch { self.error = error.localizedDescription }
        }
    }

    private func undo(_ at: Int) {
        guard let api = store.api else { return }
        Task {
            do { m = try await api.unmowed(group: name, at: at); error = nil } catch { self.error = error.localizedDescription }
        }
    }

    /// "3½ in"
    static func inches(_ v: Double) -> String {
        let q = Int((v * 4).rounded()), part = ["", "¼", "½", "¾"][q % 4]
        return (q < 4 && !part.isEmpty ? part : "\(q / 4)\(part)") + " in"
    }
}

/// Grass against a ruler: the cut height, the height to mow at, and about how tall it is now.
struct MowDrawing: View {
    let height: Double
    let mowAt: Double
    let now: Double?   // nil until a mowing is logged: drawn at the cut height

    var body: some View {
        let top = mowAt * 1.3
        let tall = min(now ?? height, top * 0.95)
        Canvas { ctx, size in
            let y = { (v: Double) in size.height * (1 - v / top) }
            let right = size.width - 58   // room for the labels
            var x = 2.0, i = 0
            while x < right - 4 {
                let r = abs(sin(Double(i) * 12.9898) * 43758.5453).truncatingRemainder(dividingBy: 1)   // steady from frame to frame
                let wobble = r * 2 - 1
                let tip = CGPoint(x: x + wobble * 9, y: y(tall * (0.95 + 0.05 * sin(Double(i) * 2.3))))
                var blade = Path()
                blade.move(to: CGPoint(x: x, y: size.height))
                blade.addQuadCurve(to: tip, control: CGPoint(x: x - wobble * 2, y: (size.height + tip.y) / 2))
                ctx.stroke(blade, with: .color(Theme.sprout.opacity(i % 2 == 0 ? 0.9 : 0.55)), style: StrokeStyle(lineWidth: 2.5, lineCap: .round))
                x += 4 + 2 * r
                i += 1
            }
            for (v, label, dash) in [(height, "Cut", []), (mowAt, "Mow", [4.0, 4.0])] as [(Double, String, [CGFloat])] {
                var line = Path()
                line.move(to: CGPoint(x: 0, y: y(v)))
                line.addLine(to: CGPoint(x: right, y: y(v)))
                ctx.stroke(line, with: .color(.secondary), style: StrokeStyle(lineWidth: 1, dash: dash))
                ctx.draw(Text("\(label) \(GroupMowingSections.inches(v).dropLast(3))″").font(.system(size: 11)).foregroundStyle(.secondary),
                         at: CGPoint(x: right + 6, y: y(v)), anchor: .leading)
            }
        }
        .frame(height: 96)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("Cut at \(GroupMowingSections.inches(height)), mow at \(GroupMowingSections.inches(mowAt))"
                            + (now.map { ". About \(GroupMowingSections.inches($0)) now" } ?? ""))
    }
}

/// Mowing, explained in a sheet: the short version of docs/mowing.md.
struct MowingHowItWorks: View {
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 24) {
                    part("How high", "ruler") {
                        para("Each grass has a height it likes. Taller means deeper roots and fewer weeds.")
                        para("In summer it goes up half an inch, so the grass shades its own roots.")
                    }
                    part("How often", "calendar") {
                        para("Never cut more than a third at once, so mow at one and a half times its height.")
                        para("The date is a rough guess at first. Mowed it teaches it how fast yours grows.")
                    }
                    part("Good habits", "leaf.fill") {
                        para("Mow it dry, with a sharp blade, and leave the clippings: they feed the lawn.")
                        para("On a very hot day, wait. A fresh cut is one more thing for it to recover from.")
                    }
                }
                .padding(20)
            }
            .navigationTitle("How mowing works")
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
