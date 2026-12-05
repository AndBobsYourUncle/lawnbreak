import SwiftUI
import LawnbreakKit

struct RainDelayCard: View {
    @Environment(ControllerStore.self) private var store
    let days: Int
    var body: some View {
        Menu {
            ForEach([0, 1, 2, 3, 5, 7, 14], id: \.self) { d in
                Button(d == 0 ? "No delay" : "\(d) day\(d == 1 ? "" : "s")") { store.setRainDelay(d) }
            }
        } label: {
            Card(padding: 14) {
                HStack(spacing: 12) {
                    Image(systemName: days > 0 ? "cloud.rain.fill" : "cloud.sun.fill")
                        .font(.title3)
                        .foregroundStyle(days > 0 ? Theme.sun : Theme.sproutText)
                        .frame(width: 30)
                    VStack(alignment: .leading, spacing: 1) {
                        Text("Rain delay").font(.lbStrong).foregroundStyle(.primary)
                        Text(days == 0 ? "Off" : "\(days) day\(days == 1 ? "" : "s")").font(.lbCaption).foregroundStyle(.secondary)
                    }
                    Spacer()
                    if store.waitingForLink { ProgressView() }
                    Image(systemName: "chevron.up.chevron.down").font(.lbCaption).foregroundStyle(.tertiary)
                }
            }
        }
        .tint(.primary)
        .disabled(!store.canAsk)
    }
}
