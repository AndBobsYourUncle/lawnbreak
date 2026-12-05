import SwiftUI
import LawnbreakKit

/// The Mac's sidebar: places, then screens, then now.
/// - Controllers, each with a live line (watering, next watering, rain delay, offline). Click one to open it.
/// - The open controller's screens, including ones a phone keeps inside Settings (History, Weather skip, People).
/// - At the bottom, what's happening right now on the open controller, with Stop.
/// Every controller's stream is open while the app is (FleetStore.activate), so the lines are live.
struct MacSidebar: View {
    @Environment(FleetStore.self) private var fleet
    @Binding var tab: Int
    let showsFleet: Bool

    // the screens: RootView's detail column shows the same numbers
    static let today = 1, programs = 2, settings = 3, history = 4, weather = 5, people = 6, fleetTab = 0

    var body: some View {
        List(selection: Binding<Int?>(get: { tab }, set: { if let t = $0 { tab = t } })) {
            Section("Controllers") {
                if showsFleet { Label("All controllers", systemImage: "square.grid.2x2.fill").tag(Self.fleetTab) }
                ForEach(fleet.controllers, id: \.id) { c in
                    Button {
                        fleet.selectedID = c.id
                        if tab == Self.fleetTab { tab = Self.today }
                    } label: { SidebarControllerRow(controller: c, selected: c.id == fleet.selectedID) }
                    .buttonStyle(.plain)
                }
            }
            if let c = fleet.selected {
                Section(c.name) {
                    Label("Today", systemImage: "drop.fill").tag(Self.today)
                    Label("Programs", systemImage: "calendar").tag(Self.programs)
                    Label("History", systemImage: "chart.bar.fill").tag(Self.history)
                    Label("Weather skip", systemImage: "cloud.sun.rain").tag(Self.weather)
                    if c.myGrant?.role == "owner" { Label("People", systemImage: "person.2.fill").tag(Self.people) }
                    Label("Settings", systemImage: "gearshape").tag(Self.settings)
                }
            } else {
                Label("Settings", systemImage: "gearshape").tag(Self.settings)
            }
        }
        .safeAreaInset(edge: .bottom) {
            if let c = fleet.selected { NowCard(controller: c).padding(12) }
        }
        .onChange(of: fleet.selected?.myGrant?.role) { _, role in
            if tab == Self.people && role != "owner" { tab = Self.today }   // People is for owners
        }
    }
}

/// One controller: its name, a dot for the connection, and one line of what it's doing.
private struct SidebarControllerRow: View {
    let controller: ControllerStore
    let selected: Bool

    var body: some View {
        HStack(alignment: .firstTextBaseline, spacing: 8) {
            Circle().fill(dot).frame(width: 8, height: 8)
            VStack(alignment: .leading, spacing: 1) {
                Text(controller.name).font(.lbStrong).lineLimit(1)
                Text(line).font(.lbCaption).foregroundStyle(.secondary).lineLimit(1)
                    .contentTransition(.opacity)
            }
            Spacer(minLength: 0)
        }
        .padding(.vertical, 3)
        .contentShape(Rectangle())
        .opacity(selected ? 1 : 0.8)
    }

    private var dot: Color {
        switch controller.link {
        case .live: return controller.status?.current != nil ? Theme.water : Theme.sproutText
        case .offline: return Theme.sun
        default: return .secondary.opacity(0.5)
        }
    }

    private var line: String {
        guard let s = controller.status else {
            if controller.noAccess { return "Not added yet" }
            if case .offline = controller.link { return "Offline" }
            return "Connecting…"
        }
        if let run = s.current {
            let zone = s.zones.first { $0.zone == run.zone }?.name ?? "Zone \(run.zone)"
            return "Watering \(zone) · \(max(1, (run.remaining_s + 59) / 60)) min"
        }
        if s.rain_delay_days > 0 { return "Rain delay · \(s.rain_delay_days) day\(s.rain_delay_days == 1 ? "" : "s")" }
        if s.dialOff { return "Dial is OFF" }
        if let next = controller.nextRun { return "Next: " + next.date.wateringText }
        return "Nothing scheduled"
    }
}

/// What's happening on the open controller right now: watering (countdown and Stop), or what's next.
private struct NowCard: View {
    let controller: ControllerStore

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text("NOW").font(.lbCaption.weight(.semibold)).tracking(1).foregroundStyle(.secondary)
            if let s = controller.status, let run = s.current {
                let zone = s.zones.first { $0.zone == run.zone }?.name ?? "Zone \(run.zone)"
                HStack(alignment: .firstTextBaseline) {
                    Text(zone).font(.lbStrong).lineLimit(1)
                    Spacer(minLength: 4)
                    Text(run.remaining_s.minutesSeconds).font(.lbData).monospacedDigit()
                        .contentTransition(.numericText(countsDown: true))
                }
                if !s.queue.isEmpty {
                    Text("Then \(s.queue.count) more").font(.lbCaption).foregroundStyle(.secondary)
                }
                Button { controller.stop() } label: {
                    if controller.busy { ProgressView().frame(maxWidth: .infinity) }
                    else { Label("Stop", systemImage: "stop.fill").frame(maxWidth: .infinity) }
                }
                .buttonStyle(.borderedProminent).tint(Theme.alert)
                .disabled(!controller.canCommand)
            } else if let s = controller.status {
                Text(s.rain_delay_days > 0 ? "Rain delay, \(s.rain_delay_days) day\(s.rain_delay_days == 1 ? "" : "s") left"
                     : s.dialOff ? "The dial is set to OFF"
                     : controller.nextRun.map { "Next: \($0.program.title), \($0.date.wateringText)" } ?? "Nothing scheduled")
                    .font(.lbCaption).foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            } else {
                Text(controller.noAccess ? "Not added yet" : "Connecting…").font(.lbCaption).foregroundStyle(.secondary)
            }
        }
        .padding(12)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(.background.secondary, in: RoundedRectangle(cornerRadius: 12, style: .continuous))
        .animation(.smooth, value: controller.status?.current?.zone)
    }
}

extension Date {
    /// "Today 7:00 AM", "Tomorrow 7:00 AM", "Saturday 6:00 AM".
    var wateringText: String {
        let cal = Calendar.current
        let time = formatted(date: .omitted, time: .shortened)
        if cal.isDateInToday(self) { return "Today \(time)" }
        if cal.isDateInTomorrow(self) { return "Tomorrow \(time)" }
        return formatted(.dateTime.weekday(.wide)) + " " + time
    }
}
