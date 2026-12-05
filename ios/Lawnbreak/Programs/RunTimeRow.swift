import SwiftUI
import LawnbreakKit

struct RunTimeRow: View {
    @Binding var runTime: Program.RunTime
    /// The zone's name as the controller has it now. The program carries the name from when it was read, so a
    /// zone renamed since still showed "Zone 12" here.
    var name: String? = nil
    private var shown: String { name ?? runTime.name }
    private var minutes: Int { runTime.seconds / 60 }

    var body: some View {
        HStack {
            VStack(alignment: .leading, spacing: 1) {
                Text(shown).foregroundStyle(minutes > 0 ? .primary : .secondary)
                if shown != "Zone \(runTime.zone)" {
                    Text("Zone \(runTime.zone)").font(.lbSmall).foregroundStyle(.secondary)
                }
            }
            Spacer()
            Button { step(-1) } label: { Image(systemName: "minus.circle.fill") }
                .disabled(minutes == 0)
            Text(minutes == 0 ? "Off" : "\(minutes) min")
                .monospacedDigit()
                .frame(minWidth: 62)
                .foregroundStyle(minutes > 0 ? Theme.water : .secondary)
            Button { step(1) } label: { Image(systemName: "plus.circle.fill") }
                .disabled(minutes >= 199)
        }
        .font(.lbBody)
        .buttonStyle(.borderless)
        .imageScale(.large)
    }

    private func step(_ dir: Int) {
        // 1-minute steps up to 10, then 5-minute steps
        let m = minutes
        let next = dir > 0 ? (m < 10 ? m + 1 : m + 5) : (m <= 10 ? m - 1 : m - 5)
        runTime.seconds = max(0, min(199, next)) * 60
    }
}
