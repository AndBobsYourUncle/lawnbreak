import SwiftUI
import UIKit
import LawnbreakKit

/// Settings → Calendar: the watering schedule as a calendar feed from the module, for Home Assistant's Remote
/// Calendar or Apple Calendar (not Google Calendar: Google fetches from its own servers, which can't reach a home network). Ahead: what the programs will water; before: what did, and skips.
struct CalendarView: View {
    let controller: ControllerStore
    @State private var info: ModuleAPI.CalendarInfo?
    @State private var error: String?
    @State private var copied: String?
    @State private var confirmReset = false

    private var host: String { controller.shareHost ?? "" }   // the module's network name: survives a new IP address
    private var plainURL: String { info.map { "http://\(host)\($0.path)" } ?? "" }
    private var keyURL: String { info.map { "http://\(host)\($0.path)?key=\($0.key)" } ?? "" }
    /// What Home Assistant calls things: the module fixes the event's id; the calendar's comes from its name.
    private var eventID: String { "event.lawnbreak_" + controller.id.replacingOccurrences(of: "-", with: "_") + "_watering" }
    private var calendarName: String { "\(controller.name) watering" }
    private var calendarID: String {
        "calendar." + calendarName.lowercased().map { $0.isLetter || $0.isNumber ? String($0) : "_" }.joined()
    }
    private var automation: String {
        """
        alias: Refresh the watering calendar
        triggers:
          - trigger: state
            entity_id: \(eventID)
        conditions:
          - condition: template
            value_template: "{{ trigger.to_state.attributes.event_type == 'schedule_changed' }}"
        actions:
          - action: homeassistant.update_entity
            target:
              entity_id: \(calendarID)
        """
    }

    var body: some View {
        Form {
            Section {
                Text("\(controller.name)'s waterings as a calendar: the next two weeks of what the programs will water, and what watered (and any weather skips) over the last two.")
                    .font(.callout)
            }
            if let info {
                Section {
                    Button {
                        if let u = URL(string: keyURL.replacingOccurrences(of: "http://", with: "webcal://")) { UIApplication.shared.open(u) }
                    } label: { Label("Subscribe on this iPhone", systemImage: "calendar.badge.plus") }
                    copyRow("Link with its key", keyURL)
                } header: { Text("Apple Calendar") } footer: {
                    FootText("The link carries the key, so treat it like a password. It only works on your home network, so Google Calendar can't use it: Google fetches calendars from its own servers.")
                }
                Section {
                    copyRow("Calendar name", calendarName)
                    copyRow("Calendar URL", plainURL)
                    copyRow("Username", info.user)
                    copyRow("Password", info.key)
                } header: { Text("Home Assistant") } footer: {
                    FootText("Settings → Devices & services → Add integration → Remote Calendar, then this name (the automation below needs it), the URL, username and password.")
                }
                Section {
                    copyRow("Automation (YAML)", automation, monospaced: true)
                } header: { Text("Keep it current") } footer: {
                    FootText("Remote Calendar refreshes once a day. With MQTT connected, \(controller.name) also sends a \"schedule changed\" event, and this automation refreshes it straight away. Paste it in Settings → Automations → ⋯ → Edit in YAML.")
                }
                if controller.may("manager") {
                    Section {
                        Button("New key", role: .destructive) { confirmReset = true }
                    } footer: { FootText("The old link and login stop working.") }
                }
            } else if let error {
                Section { Text(error).foregroundStyle(Theme.alert) }
            } else {
                Section { HStack { ProgressView(); Text("Reading…").foregroundStyle(.secondary) } }
            }
        }
        .navigationTitle("Calendar")
        .navigationBarTitleDisplayMode(.inline)
        .task { await load() }
        .confirmationDialog("Make a new key?", isPresented: $confirmReset, titleVisibility: .visible) {
            Button("New key", role: .destructive) { Task { info = try? await controller.api?.resetCalendar() } }
        }
    }

    private func copyRow(_ title: String, _ value: String, monospaced: Bool = false) -> some View {
        Button {
            UIPasteboard.general.string = value
            copied = title
            Task { try? await Task.sleep(for: .seconds(2)); if copied == title { copied = nil } }
        } label: {
            VStack(alignment: .leading, spacing: 3) {
                HStack {
                    Text(title).font(.lbCaption).foregroundStyle(.secondary)
                    Spacer()
                    Text(copied == title ? "Copied" : "Copy").font(.lbCaption.weight(.semibold)).foregroundStyle(Theme.sproutText)
                }
                Text(value).font(monospaced ? .system(.caption, design: .monospaced) : .lbData).foregroundStyle(.primary)
                    .lineLimit(monospaced ? nil : 2).textSelection(.enabled)
            }
        }
        .buttonStyle(.plain)
    }

    private func load() async {
        guard let api = controller.api else { error = "Not connected"; return }
        do { info = try await api.calendarInfo() } catch { self.error = error.localizedDescription }
    }
}
