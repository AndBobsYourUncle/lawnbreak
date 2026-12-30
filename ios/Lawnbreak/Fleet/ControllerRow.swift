import SwiftUI
import LawnbreakKit

extension ControllerStore {
    enum Health { case ok, watering, delay, off, noController, offline, connecting }

    var health: Health {
        switch link {
        case .offline: return .offline
        case .searching, .connecting: return status == nil ? .connecting : .offline
        case .live: break
        }
        guard let s = status else { return .connecting }
        if !s.connected { return .noController }
        if s.current != nil { return .watering }
        if s.rain_delay_days > 0 { return .delay }
        if s.dialOff { return .off }
        return .ok
    }
}

struct ControllerRow: View {
    @Environment(FleetStore.self) private var fleet
    let controller: ControllerStore

    var body: some View {
        Card(padding: 14) {
            HStack(spacing: 12) {
                Image(systemName: icon)
                    .font(.system(size: 18, weight: .semibold))
                    .foregroundStyle(tint)
                    .frame(width: 42, height: 42)
                    .background(tint.opacity(0.14), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                VStack(alignment: .leading, spacing: 3) {
                    Text(fleet.label(controller.name, controller.id)).font(.lbCardTitle).lineLimit(1)
                    Text((controller.viaRelay ? "Via relay · " : "") + detail).font(.lbCaption).foregroundStyle(.secondary).lineLimit(1)
                }
                Spacer(minLength: 8)
                StatusPill(text: pill, color: tint, pulse: controller.health == .watering)
            }
        }
    }

    private var icon: String {
        switch controller.health {
        case .watering: return "drop.fill"
        case .delay: return "cloud.rain.fill"
        case .offline, .noController: return "wifi.exclamationmark"
        case .off: return "power"
        default: return "leaf.fill"
        }
    }

    private var tint: Color {
        switch controller.health {
        case .watering: return Theme.water
        case .delay: return Theme.sun
        case .offline, .noController: return Theme.alert
        case .off, .connecting: return .secondary
        case .ok: return controller.needsSetup ? Theme.sun : Theme.sproutText
        }
    }

    private var pill: String {
        switch controller.health {
        case .watering: return "Watering"
        case .delay: return "Rain delay"
        case .offline: return "Offline"
        case .noController: return "No controller"
        case .off: return "Off"
        case .connecting: return "Connecting"
        case .ok: return controller.needsSetup ? "New" : "Idle"
        }
    }

    private var detail: String {
        let s = controller.status
        switch controller.health {
        case .watering:
            if let r = s?.current { return "\(r.name ?? "Zone \(r.zone)") · \(r.remaining_s.minutesSeconds) left" }
        case .delay:
            if let d = s?.rain_delay_days { return "Resumes in \(d) day\(d == 1 ? "" : "s")" }
        case .ok:
            if controller.needsSetup { return "Open it to finish setup" }
            if let n = controller.nextRun {
                return "Next: " + n.date.formatted(.dateTime.weekday(.abbreviated).hour().minute()) + " · \(n.program.title)"
            }
            return "\(s?.zones.count ?? 0) zones · nothing scheduled"
        case .offline: return "Last seen on this network"
        default: break
        }
        return "\(s?.zones.count ?? 0) zones"
    }
}
