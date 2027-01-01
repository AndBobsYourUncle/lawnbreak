import CoreLocation
import SwiftUI
import LawnbreakKit

/// Settings → Weather: skip watering after or before rain, in a freeze, or in wind. The controller's module
/// decides on its own each morning (firmware core/weather.*), so it works with every phone switched off.
struct WeatherView: View {
    @Environment(FleetStore.self) private var fleet
    let controller: ControllerStore
    @State private var w: WeatherState?
    @State private var place = ""
    @State private var search = ""
    @State private var working = false
    @State private var error: String?
    @State private var applyTo = false
    @State private var locator = OneShotLocation()

    private var metric: Bool { !WaterUnit.gallons }
    private var demo: Bool { Demo.contains(controller.id) }   // its weather is made up, inside the app

    var body: some View {
        Form {
            if let w {
                Section {
                    Toggle("Skip watering for the weather", isOn: Binding(get: { w.enabled }, set: { v in save(["enabled": v]) }))
                        .disabled(!w.hasLocation || working)
                } footer: {
                    FootText(w.hasLocation
                             ? "Half an hour before the day's first watering, the controller checks the forecast. If it says skip, it sets a one-day rain delay, which you'll see on the controller too. Manual runs aren't affected."
                             : "Set a location first.")
                }
                if demo {
                    Section { Label("The demo's weather is made up", systemImage: "theatermasks") }
                } else { Section {
                    if w.hasLocation {
                        LabeledContent("Location", value: place.isEmpty ? String(format: "%.2f, %.2f", w.lat, w.lon) : place)
                    }
                    Button { useHere() } label: { Label("Use \(Device.this)'s location", systemImage: "location.fill") }
                    HStack {
                        TextField("Or a town or postcode", text: $search).submitLabel(.search).onSubmit { lookUp() }
                        if !search.isEmpty { Button("Find") { lookUp() } }
                    }
                } header: { Text("Where") } footer: {
                    FootText("Only a rough location (about a kilometre) is kept, on the controller. Once a day it's sent to Open-Meteo, a free weather service, or MET Norway as a fallback.")
                } }
                Section {
                    Stepper(value: Binding(get: { w.rain_mm }, set: { save(["rain_mm": $0]) }), in: metric ? 1...30 : 2.54...25.4, step: metric ? 1 : 2.54) {
                        LabeledContent("Rain", value: rainText(w.rain_mm))
                    }
                    Picker("Freeze", selection: Binding(get: { w.freeze_c }, set: { save(["freeze_c": $0]) })) {
                        ForEach([4.0, 2.0, 0.0, -2.0], id: \.self) { c in Text("At \(tempText(c)) or colder").tag(c) }
                    }
                    Picker("Wind", selection: Binding(get: { w.wind_kmh }, set: { save(["wind_kmh": $0]) })) {
                        Text("Don't check").tag(0.0)
                        ForEach([20.0, 30.0, 40.0], id: \.self) { k in Text("Over \(windText(k))").tag(k) }
                    }
                } header: { Text("Skip when") } footer: {
                    FootText("Rain counts the past day's rain and the next day's forecast. Freeze looks six hours ahead; wind, three.")
                }
                Section {
                    Button { check() } label: {
                        if working { ProgressView() } else { Label("Check now", systemImage: "cloud.sun") }
                    }
                    .disabled(!w.hasLocation || working)
                    if w.last.at > 0 {
                        if w.last.ok {
                            Label {
                                VStack(alignment: .leading, spacing: 2) {
                                    Text(w.last.skip ? "Would skip: \(w.last.reason)" : "Would water").font(.lbStrong)
                                    Text((w.last.knows_past == false ? "" : "\(rainText(w.last.rain_past)) in the last day · ")
                                         + "\(rainText(w.last.rain_next)) forecast · low \(tempText(w.last.min_temp))"
                                         + (w.wind_kmh > 0 ? " · wind \(windText(w.last.max_wind))" : ""))
                                        .font(.lbCaption).foregroundStyle(.secondary)
                                    if let src = w.last.source, !src.isEmpty, !demo {
                                        Text("From \(src)" + (w.last.knows_past == false ? ", which only forecasts: rain that already fell isn't counted" : ""))
                                            .font(.lbCaption).foregroundStyle(.tertiary)
                                    }
                                    Text("Checked " + Date(timeIntervalSince1970: TimeInterval(w.last.at)).formatted(.relative(presentation: .named)))
                                        .font(.lbCaption).foregroundStyle(.tertiary)
                                }
                            } icon: { Image(systemName: w.last.skip ? "cloud.rain.fill" : "sun.max.fill").foregroundStyle(w.last.skip ? Theme.water : Theme.sun) }
                        } else {
                            Label(w.last.error, systemImage: "exclamationmark.triangle.fill").foregroundStyle(Theme.sun)
                        }
                    }
                    if !w.last.action.isEmpty { Text(w.last.action).font(.lbCaption).foregroundStyle(.secondary) }
                } header: { Text("Today") }
                if fleet.records.count > 1 {
                    Section {
                        Button { applyTo = true } label: { Label("Use these settings on other controllers…", systemImage: "square.on.square") }
                    } footer: { FootText("Same town, same weather: set it once for a site.") }
                }
            } else if let error {
                Section { Text(error).foregroundStyle(Theme.alert) }
            } else {
                Section { HStack { ProgressView(); Text("Reading the settings…").foregroundStyle(.secondary) } }
            }
            if let error, w != nil { Section { Text(error).foregroundStyle(Theme.alert) } }
        }
        .navigationTitle("Weather")
        .navigationBarTitleDisplayMode(.inline)
        .task(id: controller.status == nil) { await load() }   // again once it answers, if it was opened first
        .sheet(isPresented: $applyTo) {
            if let w {
                ApplyToOthersSheet(source: controller, footer: "Location, on/off and the skip rules are copied. Each controller then checks its own weather each morning.") { c in
                    _ = try await c.api?.setWeather(["lat": w.lat, "lon": w.lon, "rain_mm": w.rain_mm, "freeze_c": w.freeze_c, "wind_kmh": w.wind_kmh, "enabled": w.enabled])
                }
            }
        }
    }

    // MARK: units: the controller works in mm, °C, km/h

    private func rainText(_ mm: Double) -> String {
        metric ? String(format: "%.0f mm", mm) : String(format: "%.2f in", (mm / 25.4 * 20).rounded() / 20)   // to the nearest 0.05 in
    }
    private func tempText(_ c: Double) -> String { metric ? String(format: "%.0f °C", c) : String(format: "%.0f °F", c * 9 / 5 + 32) }
    private func windText(_ k: Double) -> String { metric ? String(format: "%.0f km/h", k) : String(format: "%.0f mph", k / 1.609) }

    // MARK: actions

    private func load() async {
        guard let api = controller.api else { error = "Not connected"; return }
        do {
            w = try await api.weather()
            error = nil
            await name()
        } catch { self.error = error.localizedDescription }
    }

    private func save(_ fields: [String: Any]) {
        guard let api = controller.api else { return }
        working = true
        Task {
            do { w = try await api.setWeather(fields); error = nil } catch { self.error = error.localizedDescription }
            working = false
        }
    }

    private func check() {
        guard let api = controller.api else { return }
        working = true
        Task {
            do { w = try await api.checkWeather(); error = nil } catch { self.error = error.localizedDescription }
            working = false
        }
    }

    private func set(_ c: CLLocationCoordinate2D) {
        save(["lat": c.latitude, "lon": c.longitude])
        Task { try? await Task.sleep(for: .milliseconds(600)); await name() }
    }

    private func useHere() {
        working = true
        Task {
            if let c = await locator.get() { set(c) } else { error = "Couldn't get \(Device.this)'s location. Is Location allowed for Lawnbreak?" }
            working = false
        }
    }

    private func lookUp() {
        let q = search.trimmingCharacters(in: .whitespaces)
        guard !q.isEmpty else { return }
        Task {
            if let c = try? await CLGeocoder().geocodeAddressString(q).first?.location?.coordinate { set(c); search = "" }
            else { error = "Couldn't find \"\(q)\"." }
        }
    }

    /// The place's name for display, worked out on this phone (Apple's geocoder); never stored.
    private func name() async {
        guard let w, w.hasLocation else { return }
        let p = try? await CLGeocoder().reverseGeocodeLocation(CLLocation(latitude: w.lat, longitude: w.lon)).first
        place = [p?.locality, p?.administrativeArea].compactMap { $0 }.joined(separator: ", ")
    }
}
