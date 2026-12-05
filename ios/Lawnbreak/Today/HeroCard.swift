import SwiftUI
import LawnbreakKit

struct HeroCard: View {
    @Environment(ControllerStore.self) private var store

    var body: some View {
        let s = store.status
        Group {
            if let run = s?.current {
                watering(run, queue: s?.queue ?? [])
            } else if let s, s.rain_delay_days > 0 {
                idle(colors: [Theme.sunFill, Theme.sunDeep], icon: "cloud.rain.fill",
                     title: "Rain delay", detail: "Watering resumes in \(s.rain_delay_days) day\(s.rain_delay_days == 1 ? "" : "s")")
            } else if let s, let d = s.dry, d.zones.isEmpty {
                idle(colors: [Theme.sunFill, Theme.sunDeep], icon: "sun.max.fill", title: "Keeping dry",
                     detail: "Until \(Date(timeIntervalSince1970: TimeInterval(d.until)).formatted(date: .omitted, time: .shortened))",
                     extra: d.label)
            } else if let s, s.dialOff {
                idle(colors: [Theme.rain, Theme.rainDeep], icon: "power",
                     title: "Controller is off", detail: "The dial on the controller is set to OFF")
            } else if let next = store.nextRun {
                idle(colors: [Theme.leaf, Theme.leafDeep], icon: nil, title: "Next watering",
                     detail: next.date.wateringText,
                     extra: "\(next.program.title) · \(next.program.adjustedTotal.durationText)")
            } else if s == nil {
                idle(colors: [Theme.leaf, Theme.leafDeep], icon: nil, title: "Today", detail: "Connecting…")
            } else if store.programs.isEmpty {
                idle(colors: [Theme.leaf, Theme.leafDeep], icon: nil, title: "Next watering", detail: "Checking…")
            } else {
                idle(colors: [Theme.leaf, Theme.leafDeep], icon: nil, title: "All quiet", detail: "Nothing scheduled")
            }
        }
        .animation(.smooth, value: s?.current?.zone)
    }

    /// `icon` nil shows the Lawnbreak mark: the resting, all-is-well state.
    private func idle(colors: [Color], icon: String?, title: String, detail: String, extra: String? = nil) -> some View {
        HStack(spacing: 16) {
            Group {
                if let icon {
                    Image(systemName: icon).font(.system(size: 30, weight: .semibold))
                } else {
                    LawnbreakMark(scheme: .dark).frame(width: 46, height: 46)
                }
            }
            .frame(width: 58, height: 58)
            .background(.white.opacity(icon == nil ? 0.1 : 0.18), in: Circle())
            VStack(alignment: .leading, spacing: 4) {
                Text(title).eyebrow().opacity(0.8)
                Text(detail).font(Theme.display(30)).lineLimit(1).minimumScaleFactor(0.6)   // one line: same height whatever it says
                // always takes its line, so the card is the same height before and after the schedule is read
                Text(extra ?? " ").font(.lbData).opacity(extra == nil ? 0 : 0.75)
            }
            Spacer(minLength: 0)
        }
        .foregroundStyle(.white)
        .padding(20)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(LinearGradient(colors: colors, startPoint: .topLeading, endPoint: .bottomTrailing),
                    in: RoundedRectangle(cornerRadius: Theme.corner, style: .continuous))
    }

    private func watering(_ run: ModuleStatus.Run, queue: [ModuleStatus.Run]) -> some View {
        let total = max(store.runLength[run.zone] ?? run.remaining_s, 1)
        let progress = 1 - Double(run.remaining_s) / Double(total)
        return VStack(alignment: .leading, spacing: 18) {
            HStack(spacing: 18) {
                ZStack {
                    Circle().stroke(.white.opacity(0.22), lineWidth: 9)
                    Circle()
                        .trim(from: 0, to: progress)
                        .stroke(.white, style: StrokeStyle(lineWidth: 9, lineCap: .round))
                        .rotationEffect(.degrees(-90))
                        .animation(.linear(duration: 1), value: progress)
                    Text(run.remaining_s.minutesSeconds)
                        .font(.system(size: 22, weight: .bold, design: .rounded))
                        .monospacedDigit()
                        .contentTransition(.numericText(countsDown: true))
                        .animation(.default, value: run.remaining_s)
                }
                .frame(width: 96, height: 96)
                VStack(alignment: .leading, spacing: 4) {
                    Label("Watering now", systemImage: "sprinkler.and.droplets.fill")
                        .font(.lbStrong).opacity(0.85)
                    Text(run.name ?? "Zone \(run.zone)").font(Theme.display(26)).lineLimit(2)
                    Text(run.program == "manual" ? "Manual run" : (store.programs.first { $0.program == run.program }?.title ?? "Program \(run.program)"))
                        .font(.lbCallout).opacity(0.85)
                }
                Spacer(minLength: 0)
            }
            if queue.count > 1 {
                Text("Up next: " + queue.dropFirst().prefix(4).map { q in store.status?.zones.first { $0.zone == q.zone }?.name ?? "zone \(q.zone)" }.joined(separator: ", "))
                    .font(.lbCaption).opacity(0.85)
            }
            HStack(spacing: 10) {
                Button { store.stop() } label: {
                    if store.waitingForLink { HStack(spacing: 6) { ProgressView().tint(.white); Text("Connecting…") } }
                    else { Label("Stop", systemImage: "stop.fill") }
                }
                .buttonStyle(HeroButtonStyle())
                Button { store.advance() } label: { Label("Next zone", systemImage: "forward.fill") }
                    .buttonStyle(HeroButtonStyle(filled: false))
            }
            .disabled(!store.canAsk)
        }
        .foregroundStyle(.white)
        .padding(20)
        .background(LinearGradient(colors: [Theme.waterFill, Theme.waterDeep], startPoint: .topLeading, endPoint: .bottomTrailing),
                    in: RoundedRectangle(cornerRadius: Theme.corner, style: .continuous))
    }
}
