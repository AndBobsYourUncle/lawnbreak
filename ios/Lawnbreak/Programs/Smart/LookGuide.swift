import SwiftUI

/// What Dry, Fine and Soggy look like, in a sheet: the short version of "What to look for" in docs/smart-watering.md.
struct LookGuide: View {
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 24) {
                    part("Dry", "sun.max.fill", Theme.sun) {
                        bullet("Footprints stay pressed in.")
                        bullet("A dull, blue-gray tint.")
                        bullet("Blades fold or curl up.")
                        bullet("Straw-colored patches in full sun.")
                    }
                    part("Fine", "leaf.fill", Theme.water) {
                        bullet("Green, and footprints spring back.")
                    }
                    part("Soggy", "drop.triangle.fill", .blue) {
                        bullet("Squishy underfoot.")
                        bullet("Puddles or runoff after watering.")
                        bullet("Mushrooms or moss.")
                        bullet("Still wet a day after watering.")
                    }
                    part("Easiest test", "shoeprints.fill", .secondary) {
                        para("Walk across it, then look back.")
                        para("Not whether the blades feel wet: dew and sun change that by the hour.")
                    }
                }
                .padding(20)
            }
            .navigationTitle("What to look for")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .confirmationAction) { Button("Done") { dismiss() } } }
        }
        .presentationDetents([.large])
    }

    private func part<C: View>(_ title: String, _ icon: String, _ tint: Color, @ViewBuilder _ content: () -> C) -> some View {
        VStack(alignment: .leading, spacing: 10) {
            Label(title, systemImage: icon).font(.lbStrong).foregroundStyle(tint)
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
}
