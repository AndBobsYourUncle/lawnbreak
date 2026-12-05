import SwiftUI
import LawnbreakKit

/// Keep dry: "I'm throwing a party on the lawn. It needs to be dry." One card on Today, and a sheet to say when, how
/// long before it must be dry, and which zones. The module skips scheduled watering of those zones for that long and
/// touches no schedule, so there's nothing to put back afterwards (firmware/core/api_dry.cpp).
typealias StatusDryNow = ModuleStatus.DryNow

struct KeepDryCard: View {
    @Environment(ControllerStore.self) private var store
    @State private var events: [DryEvent] = []
    @State private var open = UserDefaults.standard.string(forKey: "debugKeepDry") != nil   // -debugKeepDry list|new (screenshots)

    /// The next event: not one that's on now (the hero shows that), unless it covers only some zones.
    private var next: DryEvent? { events.first { $0.untilDate > Date() && $0.id != store.status?.dry?.id } }
    private var showNow: StatusDryNow? { store.status?.dry.flatMap { $0.zones.isEmpty ? nil : $0 } }   // part of the lawn: the hero doesn't say

    var body: some View {
        Button { open = true } label: {
            Card(padding: 14) {
                HStack(spacing: 12) {
                    Image(systemName: showNow != nil ? "sun.max.fill" : "party.popper")
                        .font(.title3)
                        .foregroundStyle(showNow != nil ? Theme.sun : Theme.sproutText)
                        .frame(width: 30)
                    VStack(alignment: .leading, spacing: 1) {
                        if let d = showNow {
                            Text("Keeping dry for \(d.label)").font(.lbStrong).foregroundStyle(.primary).lineLimit(1)
                            Text("Until \(Date(timeIntervalSince1970: TimeInterval(d.until)).formatted(date: .omitted, time: .shortened))")
                                .font(.lbCaption).foregroundStyle(.secondary)
                        } else if let e = next {
                            Text(e.label).font(.lbStrong).foregroundStyle(.primary).lineLimit(1)
                            Text(KeepDry.when(e)).font(.lbCaption).foregroundStyle(.secondary).lineLimit(1)
                        } else {
                            Text("Keep the lawn dry").font(.lbStrong).foregroundStyle(.primary)
                            Text("For a party or an event").font(.lbCaption).foregroundStyle(.secondary)
                        }
                    }
                    Spacer()
                    Image(systemName: "chevron.right").font(.footnote.weight(.semibold)).foregroundStyle(.tertiary)
                }
            }
        }
        .buttonStyle(.plain)
        .task(id: store.status?.dry?.id) { await load() }
        .sheet(isPresented: $open, onDismiss: { Task { await load() } }) {
            KeepDrySheet().environment(store).unredacted()   // the card sits among Today's greyed-out placeholders while connecting
        }
    }

    private func load() async {
        if let list = try? await store.api?.dryEvents() { events = list }
    }
}

enum KeepDry {
    /// "Sat 4:00–11:00 PM · dry from 8:00 AM"
    static func when(_ e: DryEvent) -> String {
        let day = e.startDate.formatted(.dateTime.weekday(.abbreviated))
        let span = e.startDate.formatted(date: .omitted, time: .shortened) + "–" + e.endDate.formatted(date: .omitted, time: .shortened)
        let dryFrom = e.before_s > 0 ? " · dry from \(e.fromDate.formatted(Calendar.current.isDate(e.fromDate, inSameDayAs: e.startDate) ? .dateTime.hour().minute() : .dateTime.weekday(.abbreviated).hour().minute()))" : ""
        return "\(day) \(span)\(dryFrom)"
    }

    static func skip(_ s: DryEvent.Skip, zoneName: (Int) -> String) -> String {
        let date = Date(timeIntervalSince1970: TimeInterval(s.start))
        let when = date.formatted(.dateTime.weekday(.abbreviated).hour().minute())
        return s.whole ? "\(s.title), \(when)" : "\(s.title), \(when): \(s.zones.map(zoneName).joined(separator: ", "))"
    }
}

/// The events, and a new one.
struct KeepDrySheet: View {
    @Environment(ControllerStore.self) private var store
    @Environment(\.dismiss) private var dismiss
    @State private var events: [DryEvent] = []
    @State private var adding = UserDefaults.standard.string(forKey: "debugKeepDry") == "new"
    @State private var error: String?

    var body: some View {
        NavigationStack {
            Form {
                if !events.isEmpty {
                    Section {
                        ForEach(events) { e in
                            VStack(alignment: .leading, spacing: 3) {
                                HStack {
                                    Text(e.label).font(.lbStrong)
                                    if e.active { StatusPill(text: "Now", color: Theme.sun) }
                                }
                                Text(KeepDry.when(e)).font(.lbCaption).foregroundStyle(.secondary)
                                Text(skipsLine(e)).font(.lbCaption).foregroundStyle(.secondary)
                            }
                            .swipeActions {
                                if store.may("manager") {
                                    Button("Remove", role: .destructive) { Task { await remove(e) } }
                                }
                            }
                        }
                    } footer: { FootText("Swipe to remove one. Watering goes back to normal by itself when it's over.") }
                }
                if store.may("manager") {
                    Section {
                        Button { adding = true } label: { Label("New event", systemImage: "plus.circle.fill") }
                    } footer: {
                        FootText("Pick when and where. Lawnbreak skips any watering there from a few hours before until it's over, and your schedules stay as they are.")
                    }
                }
                if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
            }
            .navigationTitle("Keep dry")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .confirmationAction) { Button("Done") { dismiss() } } }
            .navigationDestination(isPresented: $adding) { NewDryEvent { e in events.append(e); events.sort { $0.start < $1.start }; adding = false } }
            .task { await load() }
        }
    }

    private func skipsLine(_ e: DryEvent) -> String {
        if e.skips.isEmpty { return "Nothing scheduled to skip" }
        return "Skips " + e.skips.prefix(3).map { KeepDry.skip($0, zoneName: zoneName) }.joined(separator: "; ") + (e.skips.count > 3 ? "…" : "")
    }
    private func zoneName(_ z: Int) -> String { store.status?.zones.first { $0.zone == z }?.name ?? "Zone \(z)" }

    private func load() async {
        do { events = try await store.api?.dryEvents() ?? [] } catch { self.error = error.localizedDescription }
    }
    private func remove(_ e: DryEvent) async {
        do { try await store.api?.removeDry(e.id); events.removeAll { $0.id == e.id } } catch { self.error = error.localizedDescription }
    }
}

/// When, how long before, which zones; and a live preview of what it'll skip.
private struct NewDryEvent: View {
    @Environment(ControllerStore.self) private var store
    let saved: (DryEvent) -> Void
    @State private var label = ""
    @State private var start = NewDryEvent.defaultStart
    @State private var end = NewDryEvent.defaultStart.addingTimeInterval(5 * 3600)
    @State private var before = 8
    @State private var after = 0
    /// A ZoneKind's raw value ("lawn": every zone marked lawn), "all", or "pick" (the zones ticked below).
    @State private var area: String?
    @State private var zones: Set<Int> = []
    @State private var preview: DryEvent?
    @State private var saving = false
    @State private var error: String?
    @FocusState private var naming: Bool

    /// The next Saturday at 4 PM: a guess that's often right for a party, and easy to change.
    static var defaultStart: Date {
        let cal = Calendar.current
        let sat = cal.nextDate(after: Date(), matching: DateComponents(weekday: 7), matchingPolicy: .nextTime) ?? Date()
        return cal.date(bySettingHour: 16, minute: 0, second: 0, of: sat) ?? sat
    }

    private var request: ModuleAPI.DryNew {
        .init(label: label.trimmingCharacters(in: .whitespaces).isEmpty ? "Event" : label.trimmingCharacters(in: .whitespaces),
              start: start, end: end, beforeHours: before, afterHours: after, zones: area == "all" ? [] : chosen)
    }
    private var allZones: [ModuleStatus.Zone] { store.status?.zones ?? [] }
    /// The kinds in use on this controller, lawn first, the owner's own after.
    private var kinds: [String] { ZoneKind.inUse(allZones).filter { $0 != "all" && $0 != "pick" } }
    private var where_: String { area ?? (kinds.contains(ZoneKind.lawn.rawValue) ? ZoneKind.lawn.rawValue : "all") }
    private var chosen: [Int] {
        switch where_ {
        case "all": allZones.map(\.zone)
        case "pick": zones.sorted()
        case let k: allZones.filter { $0.kind == k }.map(\.zone)
        }
    }
    private var valid: Bool { end > start && !chosen.isEmpty && end > Date() }

    var body: some View {
        Form {
            Section {
                TextField("What is it? e.g. Party", text: $label)
                    .focused($naming).submitLabel(.done)
                DatePicker("Starts", selection: $start, in: Date()...)
                    .onChange(of: start) { old, new in end = end.addingTimeInterval(new.timeIntervalSince(old)) }   // keep its length
                DatePicker("Ends", selection: $end, in: start...)
            }
            Section {
                Stepper(value: $before, in: 0...24) {
                    LabeledContent("Dry from", value: before == 0 ? "the start" : "\(before) h before")
                }
                Stepper(value: $after, in: 0...12) {
                    LabeledContent("Until", value: after == 0 ? "it ends" : "\(after) h after")
                }
            } footer: {
                FootText("Wet grass takes a few hours to dry; 8 hours covers a morning watering before an afternoon party.")
            }
            Section {
                Picker("Keep dry", selection: Binding(get: { where_ }, set: { area = $0 })) {
                    ForEach(kinds, id: \.self) { k in Text(k == ZoneKind.lawn.rawValue ? "The lawn" : ZoneKind.title(k)).tag(k) }
                    Text("Every zone").tag("all")
                    Text("Choose zones").tag("pick")
                }
                if where_ == "pick" {
                    ForEach(allZones.filter { !$0.isHidden || zones.contains($0.zone) }) { z in
                        Button {
                            if zones.contains(z.zone) { zones.remove(z.zone) } else { zones.insert(z.zone) }
                        } label: {
                            HStack {
                                Image(systemName: zones.contains(z.zone) ? "checkmark.circle.fill" : "circle")
                                    .foregroundStyle(zones.contains(z.zone) ? Theme.sproutText : .secondary)
                                Text(z.name).foregroundStyle(.primary)
                            }
                        }
                    }
                }
            } header: { Text("Where") } footer: {
                FootText(whereFooter)
            }
            Section {
                if let p = preview {
                    if p.skips.isEmpty {
                        Label("Nothing scheduled there in that time.", systemImage: "checkmark.circle").foregroundStyle(.secondary)
                    } else {
                        ForEach(p.skips, id: \.self) { s in
                            Label(KeepDry.skip(s, zoneName: zoneName), systemImage: "drop.triangle").font(.callout)
                        }
                    }
                } else if valid {
                    ProgressView()
                }
            } header: { Text("It will skip") } footer: {
                FootText("Watering you start yourself still goes ahead.")
            }
            if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
        }
        .navigationTitle("New event")
        .navigationBarTitleDisplayMode(.inline)
        .toolbar {
            ToolbarItem(placement: .confirmationAction) {
                if saving { ProgressView() } else {
                    Button("Save") { save() }.fontWeight(.semibold).disabled(!valid)
                }
            }
        }
        .task(id: "\(label)|\(start)|\(end)|\(before)|\(after)|\(where_)|\(chosen)") {   // a fresh preview whenever anything changes (a beat after the last change)
            guard valid else { preview = nil; return }
            try? await Task.sleep(for: .milliseconds(350))
            if Task.isCancelled { return }
            preview = try? await store.api?.dryPreview(request)
        }
    }

    private func zoneName(_ z: Int) -> String { store.status?.zones.first { $0.zone == z }?.name ?? "Zone \(z)" }

    private var whereFooter: String {
        switch where_ {
        case "pick": return "Only these zones stay dry; the rest water as usual."
        case "all": return kinds.isEmpty
            ? "Every zone, beds and drips too. Mark which zones are lawn (Today → Edit zones) to keep just the lawn dry."
            : "Every zone, beds and drips too."
        default:
            let names = chosen.map(zoneName).joined(separator: ", ")
            return chosen.isEmpty ? "No zones are marked that way." : "\(names). The rest water as usual."
        }
    }

    private func save() {
        endEditing()
        saving = true
        Task {
            do {
                if let e = try await store.api?.addDry(request) { saved(e) }
            } catch { self.error = error.localizedDescription }
            saving = false
        }
    }
}
