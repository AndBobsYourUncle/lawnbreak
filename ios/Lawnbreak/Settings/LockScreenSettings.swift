import SwiftUI
import LawnbreakKit

/// Settings → Lock Screen: the watering card on/off, and what it looks like.
struct LockScreenSettings: View {
    @State private var on = LiveActivities.enabled
    var body: some View {
        Form {
            Section {
                Toggle("Show watering on the Lock Screen", isOn: $on)
                    .onChange(of: on) { _, v in LiveActivities.enabled = v }
            } footer: {
                FootText("While a controller waters, the Lock Screen shows each zone's progress and when the run ends, with Skip and Stop. The card goes away by itself when the run is over.")
            }
            Section {
                WateringCard(attributes: .init(controllerID: "preview", controllerName: "Home"), state: .sample())
                    .background(Color.cardNight, in: RoundedRectangle(cornerRadius: 22, style: .continuous))
                    .listRowInsets(EdgeInsets()).listRowBackground(Color.clear)
                    .allowsHitTesting(false)
            } header: { Text("The card") } footer: {
                FootText(scheduledNote)
            }
        }
        .navigationTitle("Lock Screen")
        .navigationBarTitleDisplayMode(.inline)
    }

    private var scheduledNote: String {
        let moves = "The card moves from zone to zone by the clock, so it keeps going with the app closed; the app corrects it after a skip or a stop."
        if #available(iOS 26.0, *) {
            return moves + " Scheduled waterings bring it up by themselves at their start time."
        }
        return moves + " On iOS 26 and later, scheduled waterings also bring it up by themselves."
    }
}
