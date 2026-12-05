import ActivityKit
import AppIntents
import SwiftUI
import WidgetKit
import LawnbreakKit

@main
struct LawnbreakWidgets: WidgetBundle {
    var body: some Widget {
        WateringLiveActivity()
        StatusWidget()
        QuickWaterWidget()
    }
}

struct WateringLiveActivity: Widget {
    var body: some WidgetConfiguration {
        ActivityConfiguration(for: WateringAttributes.self) { context in
            WateringCard(attributes: context.attributes, state: context.state, isStale: context.isStale)
                .activityBackgroundTint(Color.cardNight)
                .activitySystemActionForegroundColor(Color.cardSprout)
        } dynamicIsland: { context in
            let s = context.state
            return DynamicIsland {
                // the zone watering now can't change without an update, so the island names the run, and the
                // rows (which run off the clock) show the zone
                DynamicIslandExpandedRegion(.leading) {
                    Label { Text(s.label).font(.headline).lineLimit(1) } icon: {
                        Image(systemName: "drop.fill").foregroundStyle(Color.cardWater)
                    }
                }
                DynamicIslandExpandedRegion(.trailing) {
                    if !context.isStale {
                        RunCountdown(state: s).font(.headline.monospacedDigit()).multilineTextAlignment(.trailing).frame(maxWidth: 70)
                    }
                }
                DynamicIslandExpandedRegion(.bottom) {
                    VStack(spacing: 8) {
                        StepRows(steps: s.steps, limit: 2)
                        HStack {
                            Text(context.attributes.controllerName).font(.caption).foregroundStyle(.secondary).lineLimit(1)
                            Spacer()
                            CardButtons(id: context.attributes.controllerID, canSkip: s.steps.count > 1 && !context.isStale)
                        }
                    }
                }
            } compactLeading: {
                Image(systemName: "drop.fill").foregroundStyle(Color.cardWater)
            } compactTrailing: {
                RunCountdown(state: s).monospacedDigit().frame(maxWidth: 44).foregroundStyle(Color.cardSprout)
            } minimal: {
                Image(systemName: "drop.fill").foregroundStyle(Color.cardWater)
            }
            .keylineTint(Color.cardSprout)
        }
    }
}

