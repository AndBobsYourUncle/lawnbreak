import SwiftUI

/// Smart watering, explained in a sheet: the short version of docs/smart-watering.md.
struct SmartHowItWorks: View {
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 24) {
                    part("How often", "drop.fill") {
                        para("Each zone's roots hold some water, and the plants use it up: faster when it's hot and dry.")
                        para("When about half is used, it waters and fills it back up: deeply, every few days.")
                        season("Summer heat", "every 2 days or so")
                        season("Spring and fall", "every 4 to 5 days")
                        season("Winter", "every 10 days or more")
                        para("For fescue on loam. Sandy soil holds less, so it waters more often; clay holds more.")
                    }
                    part("When", "clock.fill") {
                        para("Each evening it picks tomorrow's start in your window: calm so the spray lands, cool so less dries off.")
                        para("Early morning is best, so the grass is dry by mid-morning. Wet grass overnight invites fungus.")
                    }
                    part("Weather", "cloud.sun.rain.fill") {
                        bullet("Rain coming: it waits, if the lawn can.")
                        bullet("Heat wave coming: it tops up first.")
                        bullet("Windy tomorrow and calm after: it waits.")
                        bullet("Your watering days and hours come first.")
                    }
                    part("Lawns and beds", "leaf.fill") {
                        para("Zones in one lawn share the grass, soil and what it learns, and water on the same mornings.")
                        para("Each zone keeps its own sprinklers and sun, so each gets its own minutes.")
                    }
                    part("Sun", "sun.max.fill") {
                        para("If a house or tree shades a zone, say when the shade gets there today. It works out the rest of the year from the sun's path.")
                    }
                    part("Dry, fine or soggy", "hand.thumbsup.fill") {
                        para("Tell it now and then how a lawn looks. It tunes itself a little with each answer.")
                        para("Sometimes it asks, late in the afternoon.")
                    }
                    part("It's an estimate", "eye.fill") {
                        para("It can't see your lawn. It works from the weather and what you tell it about each zone.")
                        para("So look at the lawn and the plan now and then, most of all in the first few weeks.")
                        para("As a safety net, modules with firmware 0.1.5 or newer won't send a plan that runs a zone for too many hours.")
                    }
                }
                .padding(20)
            }
            .navigationTitle("How it works")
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

    private func bullet(_ s: String) -> some View {
        HStack(alignment: .firstTextBaseline, spacing: 8) {
            Text("•").foregroundStyle(.secondary)
            Text(s).font(.lbBody).fixedSize(horizontal: false, vertical: true)
        }
    }

    private func season(_ when: String, _ how: String) -> some View {
        HStack {
            Text(when).font(.lbBody)
            Spacer()
            Text(how).font(.lbBody).foregroundStyle(.secondary)
        }
        .padding(.vertical, 6)
        .padding(.horizontal, 12)
        .background(RoundedRectangle(cornerRadius: 10).fill(Color(.secondarySystemBackground)))
    }
}
