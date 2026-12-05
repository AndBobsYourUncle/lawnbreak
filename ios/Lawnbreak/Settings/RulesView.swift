import SwiftUI
import LawnbreakKit

/// Settings → Watering rules: the local rules for where this controller is (allowed days, no-watering hours).
/// Set them once and copy them to the other controllers in the same place; Programs then flags anything that
/// breaks them, with a fix.
struct RulesView: View {
    @Environment(FleetStore.self) private var fleet
    let controller: ControllerStore
    @State private var r = WateringRules()
    @State private var loaded = false
    @State private var saving = false
    @State private var error: String?
    @State private var applyTo = false

    private var dirty: Bool { loaded && r != (controller.rules ?? WateringRules()) }

    var body: some View {
        Form {
            Section {
                TextField("Name, e.g. Hillsboro summer rules", text: $r.label)
                    .submitLabel(.done)
                    .onSubmit { if dirty && !saving { save() } }
            } footer: { FootText("Shown when a program breaks them, so you know whose rules they are.") }
            Section {
                Picker("Allowed days", selection: $r.days) {
                    Text("Any day").tag("any")
                    Text("Certain weekdays").tag("weekdays")
                    Text("Odd dates").tag("odd")
                    Text("Even dates").tag("even")
                }
                if r.days == "weekdays" {
                    DayPicker(days: Binding(get: { r.allowedDays },
                                            set: { d in r.weekdays = d.enumerated().reduce(0) { $0 | ($1.element ? 1 << $1.offset : 0) } }))
                }
            } header: { Text("Days") } footer: {
                FootText("Many places give odd or even dates by house number, or set days per neighbourhood.")
            }
            Section {
                Toggle("No watering during the day", isOn: Binding(get: { r.no_from >= 0 }, set: { on in
                    r.no_from = on ? 10 * 60 : -1
                    r.no_to = on ? 18 * 60 : -1
                }))
                if r.no_from >= 0 {
                    DatePicker("From", selection: minutes(\.no_from), displayedComponents: .hourAndMinute)
                    DatePicker("Until", selection: minutes(\.no_to), displayedComponents: .hourAndMinute)
                }
            } header: { Text("Hours") } footer: {
                FootText("A run that would still be going when the window opens counts too, including a whole run order.")
            }
            if let issues = Optional(RuleCheck.check(controller.programs, rules: r, order: controller.order, ownDays: controller.orderOwnDays)), !r.isEmpty {
                Section {
                    if issues.isEmpty {
                        Label("Every program on \(controller.name) fits these rules.", systemImage: "checkmark.circle.fill").foregroundStyle(Theme.sproutText)
                    } else {
                        Label("\(issues.count) thing\(issues.count == 1 ? "" : "s") to change. Save, then fix \(issues.count == 1 ? "it" : "them") on the Programs screen.",
                              systemImage: "exclamationmark.triangle.fill").foregroundStyle(Theme.sun)
                    }
                }
            }
            if fleet.records.count > 1 {
                Section {
                    Button { applyTo = true } label: { Label("Use these rules on other controllers…", systemImage: "square.on.square") }
                        .disabled(dirty)
                } footer: { FootText(dirty ? "Save first." : "Same town or HOA, same rules: set them once for a site or a group.") }
            }
            if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
        }
        .navigationTitle("Watering rules")
        .navigationBarTitleDisplayMode(.inline)
        .toolbar {
            if dirty {
                ToolbarItem(placement: .confirmationAction) {
                    if saving { ProgressView() } else { Button("Save") { save() }.fontWeight(.semibold) }
                }
            }
        }
        .task {
            await controller.loadRules()
            r = controller.rules ?? WateringRules()
            loaded = true
        }
        .sheet(isPresented: $applyTo) {
            ApplyToOthersSheet(source: controller, footer: "The days and hours are copied. Each controller's programs are then checked against them.") { c in
                if let e = await c.setRules(r) { throw ModuleError.refused(e) }
            }
        }
    }

    private func minutes(_ key: WritableKeyPath<WateringRules, Int>) -> Binding<Date> {
        Binding {
            let m = max(r[keyPath: key], 0)
            return Calendar.current.date(bySettingHour: m / 60, minute: m % 60, second: 0, of: Date()) ?? Date()
        } set: { d in
            let c = Calendar.current.dateComponents([.hour, .minute], from: d)
            r[keyPath: key] = (c.hour ?? 0) * 60 + (c.minute ?? 0)
        }
    }

    private func save() {
        endEditing()
        saving = true
        Task {
            error = await controller.setRules(r)
            saving = false
        }
    }
}
