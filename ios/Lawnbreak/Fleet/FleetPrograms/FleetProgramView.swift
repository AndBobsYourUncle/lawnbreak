import SwiftUI
import LawnbreakKit

/// One fleet program: its shared schedule, and what it will do on each controller.
struct FleetProgramView: View {
    @Environment(FleetStore.self) private var fleet
    @Environment(\.dismiss) private var dismiss
    let tag: String
    @State private var plan = FleetPlan(tag: "")
    @State private var loaded = false
    @State private var applying = false
    @State private var results: [FleetStore.BulkResult]?
    @State private var adding = false
    @State private var confirmDelete = false
    @State private var askPause = false
    @State private var pauseNote = ""

    var body: some View {
        Form {
            Section {
                Picker("Water on", selection: $plan.mode) {
                    Text("Days").tag("custom")
                    Text("Odd").tag("odd")
                    Text("Even").tag("even")
                    Text("Every N").tag("cyclic")
                }
                .pickerStyle(.segmented)
                .listRowSeparator(.hidden)
                switch plan.mode {
                case "custom": DayPicker(days: $plan.days)
                case "cyclic": Stepper("Every \(plan.cycleDays) day\(plan.cycleDays == 1 ? "" : "s")", value: $plan.cycleDays, in: 1...14)
                default:
                    Text(plan.mode == "odd" ? "1st, 3rd, 5th… of each month (not the 31st)" : "2nd, 4th, 6th… of each month")
                        .font(.lbCaption).foregroundStyle(.secondary)
                }
            } header: { Text("Days") }

            Section {
                Picker("Timing", selection: $plan.timing) {
                    Text("Finish by").tag(FleetPlan.Timing.finishBy)
                    Text("Start at").tag(FleetPlan.Timing.startAt)
                }
                .pickerStyle(.segmented)
                .listRowSeparator(.hidden)
                DatePicker(plan.timing == .finishBy ? "Done by" : "Starts at", selection: timeBinding, displayedComponents: .hourAndMinute)
            } header: { Text("Time") } footer: {
                FootText(plan.timing == .finishBy
                     ? "Each controller starts early enough to finish by then, from its own run times. Programs on the same controller run back to back."
                     : "Every program starts at the same time, and finishes when its own run times are done.")
            }

            Section {
                Toggle("Same seasonal adjust everywhere", isOn: Binding(
                    get: { plan.seasonal != nil }, set: { plan.seasonal = $0 ? (plan.seasonal ?? 100) : nil }))
                if let pct = plan.seasonal {
                    VStack(alignment: .leading) {
                        HStack { Text("Seasonal adjust"); Spacer(); Text("\(pct)%").monospacedDigit().foregroundStyle(.secondary) }
                        Slider(value: Binding(get: { Double(pct) }, set: { plan.seasonal = Int($0) }), in: 0...200, step: 5)
                    }
                }
            } footer: { FootText("Off: each program keeps its own seasonal adjust.") }

            Section {
                let members = fleet.members(tag)
                if members.isEmpty {
                    Text("No programs yet. Add the program that waters this on each controller.").foregroundStyle(.secondary)
                }
                ForEach(members) { m in
                    MemberRow(member: m, plan: plan, result: results?.first { $0.id == m.controller.id + m.program.program })
                        .swipeActions {
                            Button("Remove", role: .destructive) {
                                Task { _ = await fleet.setTag(m.controller.id, m.program.program, "") }
                            }
                        }
                }
                Button { adding = true } label: { Label("Add programs", systemImage: "plus.circle.fill") }
            } header: { Text("Programs") } footer: {
                if let results {
                    let bad = results.filter { $0.error != nil }
                    Text(bad.isEmpty ? "Applied to all \(results.count)." :
                         "\(results.count - bad.count) of \(results.count) applied. " + bad.map { "\($0.name): \($0.error!)" }.joined(separator: " · "))
                } else {
                    Text("Zones and run times stay as each controller has them. Swipe to take a program out of \(tag).")
                }
            }

            pauseAllSection

            Section {
                Button("Delete \(tag)", role: .destructive) { confirmDelete = true }
            } footer: { FootText("Untags its programs; their schedules don't change.") }
        }
        .navigationTitle(tag)
        .toolbar {
            ToolbarItem(placement: .confirmationAction) {
                if applying { ProgressView() } else {
                    Button("Apply") {
                        applying = true
                        Task { results = await fleet.apply(plan); applying = false }
                    }
                    .fontWeight(.semibold)
                    .disabled(fleet.members(tag).isEmpty)
                }
            }
        }
        .onAppear { if !loaded { plan = fleet.plan(tag); loaded = true } }
        .onChange(of: plan) { results = nil }
        .sheet(isPresented: $adding) { PickProgramsSheet(tag: tag) }
        .alert("Pause all \(tag)?", isPresented: $askPause) {
            TextField("Why? e.g. watering ban", text: $pauseNote)
            Button("Pause all") { setPaused(true) }
            Button("Cancel", role: .cancel) {}
        } message: { Text("Every \(tag) program stops running until resumed. Their start times are kept.") }
        .confirmationDialog("Delete \(tag)?", isPresented: $confirmDelete, titleVisibility: .visible) {
            Button("Delete", role: .destructive) { Task { await fleet.deletePlan(tag); dismiss() } }
        }
    }

    @ViewBuilder private var pauseAllSection: some View {
        let ms = fleet.members(tag)
        let paused = ms.filter { $0.program.paused != nil }.count
        if !ms.isEmpty {
            Section {
                if paused < ms.count {
                    Button { pauseNote = ""; askPause = true } label: { Label("Pause all \(tag)", systemImage: "pause.circle") }
                        .disabled(applying)
                }
                if paused > 0 {
                    Button { setPaused(false) } label: { Label("Resume all \(tag)", systemImage: "play.circle") }
                        .disabled(applying)
                }
            } footer: {
                FootText(paused > 0 ? "\(paused) of \(ms.count) paused. Applying a schedule to a paused program changes what it resumes with."
                                    : "For a watering ban or a cold snap: stops every \(tag) program without losing its times.")
            }
        }
    }

    private func setPaused(_ on: Bool) {
        applying = true
        Task {
            results = await fleet.setPaused(tag, on, note: pauseNote.trimmingCharacters(in: .whitespaces))
            applying = false
        }
    }

    private var timeBinding: Binding<Date> {
        Binding {
            Calendar.current.date(bySettingHour: plan.minutes / 60, minute: plan.minutes % 60, second: 0, of: Date()) ?? Date()
        } set: { d in
            let c = Calendar.current.dateComponents([.hour, .minute], from: d)
            plan.minutes = (c.hour ?? 0) * 60 + (c.minute ?? 0)
        }
    }
}

/// One program in a fleet program: where it is, and what the plan will make it do.
private struct MemberRow: View {
    let member: FleetStore.Member
    let plan: FleetPlan
    let result: FleetStore.BulkResult?

    var body: some View {
        let slot = FleetScheduler.slots(for: plan, programs: member.controller.programs).first { $0.program == member.program.program }
        let zones = member.program.run_times.filter { $0.seconds > 0 }.count
        HStack(alignment: .top, spacing: 10) {
            VStack(alignment: .leading, spacing: 3) {
                Text(member.controller.name).font(.lbBody)
                Text("\(member.program.title) · \(zones) zone\(zones == 1 ? "" : "s")")
                    .font(.lbSmall).foregroundStyle(.secondary)
                if let s = slot, let start = s.start, let end = s.finish {
                    Text("\(start.clockText) → \(end.clockText) · \((s.duration * 60).durationText)")
                        .font(.lbData).foregroundStyle(Theme.sproutText)
                } else if let problem = slot?.problem {
                    Text(problem).font(.lbSmall).foregroundStyle(Theme.alert)
                }
            }
            Spacer(minLength: 8)
            pill(slot)
        }
        .padding(.vertical, 2)
    }

    @ViewBuilder private func pill(_ slot: FleetScheduler.Slot?) -> some View {
        if let r = result {
            StatusPill(text: r.error == nil ? "Applied" : "Failed", color: r.error == nil ? Theme.sproutText : Theme.alert)
        } else if member.program.paused != nil {
            StatusPill(text: "Paused", color: Theme.sun)
        } else if slot?.problem != nil {
            StatusPill(text: "Won't fit", color: Theme.alert)
        } else if let s = slot, let q = FleetScheduler.applying(plan, slot: s, to: member.program),
                  q.scheduleKey == member.program.scheduleKey && member.program.followsFleet {
            StatusPill(text: "In step", color: Theme.sproutText)
        } else if !member.program.followsFleet && !(member.program.applied ?? "").isEmpty {
            StatusPill(text: "Changed here", color: Theme.sun)
        } else {
            StatusPill(text: "Will update", color: Theme.water)
        }
    }
}
