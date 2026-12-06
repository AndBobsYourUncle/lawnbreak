import Charts
import SwiftUI
import LawnbreakKit

/// Each zone's flow, for water use. Most people don't know theirs, so: rough presets by head type, or measure
/// it with the water meter.
struct FlowRatesView: View {
    @Environment(ControllerStore.self) private var store
    @State private var error: String?

    private let presets: [(String, Double)] = [("Spray heads", 10), ("Rotors", 8), ("Drip", 1.5), ("Bubblers", 4)]   // gal/min, a typical zone

    var body: some View {
        Form {
            Section {
                ForEach((store.status?.zones ?? []).filter { !$0.isHidden }) { z in   // hidden = not in use
                    HStack {
                        Text(z.name)
                        Spacer()
                        Menu {
                            ForEach(presets, id: \.0) { p in
                                Button("\(p.0) (about \(WaterUnit.rate(p.1 * 3.785)))") { set(z.zone, p.1 * 3.785) }
                            }
                            Menu("Exact") {
                                ForEach(exacts, id: \.self) { v in Button(WaterUnit.rate(v)) { set(z.zone, v) } }
                            }
                            if (z.flow_lpm ?? 0) > 0 { Button("Clear", role: .destructive) { set(z.zone, 0) } }
                        } label: {
                            Text((z.flow_lpm ?? 0) > 0 ? WaterUnit.rate(z.flow_lpm!) : "Set").font(.lbData)
                        }
                    }
                }
            } footer: {
                FootText("Presets are typical for a whole zone of that kind. For the real number: note your water meter, run one zone for 5 minutes (nothing else using water), note it again, and divide the difference by 5.")
            }
            if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
        }
        .navigationTitle("Flow rates")
        .navigationBarTitleDisplayMode(.inline)
    }

    /// 0.5 to 30 gal/min (or 2 to 110 L/min), in steps that make sense either way.
    private var exacts: [Double] {
        WaterUnit.gallons ? stride(from: 0.5, through: 30, by: 0.5).map { $0 * 3.785 } : stride(from: 2.0, through: 110, by: 2).map { $0 }
    }

    private func set(_ zone: Int, _ lpm: Double) {
        Task { if let e = await store.perform(async: { try await $0.setFlow(zone: zone, lpm: lpm) }) { error = e } }
    }
}
