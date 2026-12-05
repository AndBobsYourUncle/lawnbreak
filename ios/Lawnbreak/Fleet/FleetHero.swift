import SwiftUI
import LawnbreakKit

/// Night-lawn summary: how many controllers, and what needs attention.
struct FleetHero: View {
    @Environment(FleetStore.self) private var fleet

    var body: some View {
        let cs = fleet.controllers
        let watering = cs.filter { $0.status?.current != nil }.count
        let delayed = cs.filter { ($0.status?.rain_delay_days ?? 0) > 0 }.count
        let offline = cs.filter { $0.health == .offline }.count
        VStack(alignment: .leading, spacing: 12) {
            Text("\(cs.count) controller\(cs.count == 1 ? "" : "s")")
                .font(Theme.display(30))
            Text(fleet.siteNames.isEmpty ? "On this network" : "\(fleet.siteNames.count) site\(fleet.siteNames.count == 1 ? "" : "s")")
                .font(.lbCallout).opacity(0.8)
            HStack(spacing: 8) {
                HeroStat(value: watering, label: "watering", icon: "drop.fill")
                HeroStat(value: delayed, label: "rain delay", icon: "cloud.rain.fill")
                HeroStat(value: offline, label: "offline", icon: "wifi.slash")
            }
        }
        .foregroundStyle(.white)
        .padding(20)
        .frame(maxWidth: .infinity, alignment: .leading)
        .overlay(alignment: .topTrailing) {
            // the mark sprays while anything in the fleet is watering
            LawnbreakMark(spraying: watering > 0)
                .frame(width: 64, height: 64)
                .padding(.top, 10).padding(.trailing, 12)
        }
        .background(LinearGradient(colors: [Theme.leaf, Theme.leafDeep], startPoint: .topLeading, endPoint: .bottomTrailing),
                    in: RoundedRectangle(cornerRadius: Theme.corner, style: .continuous))
    }
}

private struct HeroStat: View {
    let value: Int
    let label: String
    let icon: String
    var body: some View {
        HStack(spacing: 6) {
            Image(systemName: icon).font(.lbSmallStrong)
            Text("\(value)").font(.lbData)
            Text(label).font(.lbSmall).opacity(0.85)
        }
        .padding(.horizontal, 10).padding(.vertical, 6)
        .background(.white.opacity(value > 0 ? 0.2 : 0.1), in: Capsule())
    }
}
