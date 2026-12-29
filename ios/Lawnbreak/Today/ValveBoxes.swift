import CoreLocation
import MapKit
import SwiftUI
import LawnbreakKit

/// Where a zone's valve box is buried (docs/api.md, /api/valves): a map, a note and directions, and marking it from
/// where you're standing. Kept on the module, so whoever services it next finds it.
struct ValveBoxSheet: View {
    @Environment(ControllerStore.self) private var store
    @Environment(\.dismiss) private var dismiss
    let zone: ModuleStatus.Zone
    @Binding var boxes: [ValveBox]
    @State private var editing = false
    @State private var spot: CLLocationCoordinate2D?
    @State private var accuracy: Double?
    @State private var note = ""
    @State private var zones: Set<Int> = []
    @State private var camera: MapCameraPosition = .automatic
    @State private var locator = OneShotLocation()
    @State private var locating = false
    @State private var saving = false
    @State private var removing = false
    @State private var error: String?

    private var box: ValveBox? { boxes.first { $0.zones.contains(zone.zone) } }
    private var mayEdit: Bool { store.may("manager") }
    private var all: [ModuleStatus.Zone] { (store.status?.zones ?? []).filter { !$0.isHidden || zones.contains($0.zone) } }

    var body: some View {
        NavigationStack {
            Form {
                if editing { editor } else if let box { viewer(box) }
                if let error { Section { Text(error).foregroundStyle(Theme.alert) } }
            }
            .navigationTitle("Valve box")
            .navigationBarTitleDisplayMode(.inline)
            .interactiveDismissDisabled(editing && changed)
            .toolbar {
                if editing {
                    ToolbarItem(placement: .cancellationAction) {
                        Button("Cancel") { if box == nil { dismiss() } else { editing = false; error = nil } }
                    }
                    ToolbarItem(placement: .confirmationAction) {
                        if saving { ProgressView() } else {
                            Button("Save") { save() }.fontWeight(.semibold).disabled(!canSave || locating)
                        }
                    }
                } else {
                    if mayEdit { ToolbarItem(placement: .cancellationAction) { Button("Edit") { edit() } } }
                    ToolbarItem(placement: .confirmationAction) { Button("Done") { dismiss() } }
                }
            }
            .confirmationDialog("Remove this valve box?", isPresented: $removing, titleVisibility: .visible) {
                Button("Remove", role: .destructive) { remove() }
            } message: { Text("Everyone loses its place and note.") }
        }
        .onAppear { if box == nil { edit() } }
    }

    // MARK: looking

    @ViewBuilder private func viewer(_ b: ValveBox) -> some View {
        Section {
            if let c = b.coordinate {
                Map(initialPosition: .region(Self.near(c))) {
                    Marker("Valve box", systemImage: "wrench.adjustable.fill", coordinate: c).tint(Theme.water)
                    UserAnnotation()
                }
                .mapStyle(.hybrid)
                .mapControls { MapUserLocationButton(); MapCompass() }
                .frame(height: 280)
                .listRowInsets(EdgeInsets())
                Button { directions(c) } label: { Label("Directions", systemImage: "arrow.triangle.turn.up.right.diamond") }
            }
            if !b.note.isEmpty { Label(b.note, systemImage: "text.alignleft") }
        } footer: {
            if let a = b.accuracy_m, a > 0, b.coordinate != nil { Text("Good to about \(Self.distance(a)).") }
        }
        Section("Zones in this box") {
            ForEach(b.zones, id: \.self) { n in Text(name(n)) }
        }
    }

    private func directions(_ c: CLLocationCoordinate2D) {
        let item = MKMapItem(placemark: MKPlacemark(coordinate: c))
        item.name = "\(store.name) valve box"
        item.openInMaps(launchOptions: [MKLaunchOptionsDirectionsModeKey: MKLaunchOptionsDirectionsModeDefault])
    }

    // MARK: marking

    @ViewBuilder private var editor: some View {
        Section {
            if let spot {
                MapReader { proxy in
                    Map(position: $camera) {
                        Marker("Valve box", systemImage: "wrench.adjustable.fill", coordinate: spot).tint(Theme.water)
                    }
                    .mapStyle(.hybrid)
                    .onTapGesture { p in
                        if let c = proxy.convert(p, from: .local) { self.spot = c; accuracy = nil }   // placed by hand
                    }
                }
                .frame(height: 280)
                .listRowInsets(EdgeInsets())
            }
            Button { useHere() } label: {
                if locating { HStack(spacing: 10) { ProgressView(); Text("Finding you…") } }
                else { Label("Use my location", systemImage: "location.fill") }
            }
            .disabled(locating)
        } footer: {
            Text(spot == nil ? "Stand at the box, then tap." : accuracy.map { "Good to about \(Self.distance($0)). Tap to move it." } ?? "Tap the map to move it.")
        }
        Section {
            TextField("3 ft left of the hose bib", text: Binding(get: { note }, set: { note = Self.fit($0) }), axis: .vertical).lineLimit(1...3)
        } header: { Text("How to find it") } footer: {
            Text("Anyone with these zones can see this.")
        }
        Section {
            ForEach(all) { z in
                Toggle(name(z.zone), isOn: Binding(get: { zones.contains(z.zone) }, set: { if $0 { zones.insert(z.zone) } else { zones.remove(z.zone) } }))
            }
        } header: { Text("Zones in this box") }
        if box != nil {
            Section { Button("Remove this valve box", role: .destructive) { removing = true }.disabled(saving) }
        }
    }

    private var changed: Bool {
        guard let b = box else { return spot != nil || !note.isEmpty }
        return note != b.note || zones != Set(b.zones) || spot?.latitude != b.lat || spot?.longitude != b.lon
    }
    private var trimmed: String { note.trimmingCharacters(in: .whitespacesAndNewlines) }
    private var canSave: Bool { changed && !zones.isEmpty && (spot != nil || !trimmed.isEmpty) }

    private func edit() {
        let b = box
        spot = b?.coordinate
        accuracy = b?.accuracy_m
        note = b?.note ?? ""
        zones = Set(b?.zones ?? [zone.zone])
        if let c = spot { camera = .region(Self.near(c)) }
        error = nil
        editing = true
    }

    private func useHere() {
        locating = true
        error = nil
        Task {
            defer { locating = false }
            guard let l = await locator.fix(accuracy: kCLLocationAccuracyBest) else {
                error = "Couldn't get \(Device.this)'s location. Is Location allowed for Lawnbreak?"
                return
            }
            guard l.horizontalAccuracy >= 0, l.horizontalAccuracy <= 100 else {
                error = "That's only good to \(Self.distance(l.horizontalAccuracy)). Turn on Precise Location for Lawnbreak, or try again outside."
                return
            }
            spot = l.coordinate
            accuracy = l.horizontalAccuracy
            camera = .region(Self.near(l.coordinate))
        }
    }

    private func save() {
        let b = ValveBox(id: box?.id ?? 0, zones: zones.sorted(), lat: spot?.latitude, lon: spot?.longitude, accuracy_m: accuracy, note: trimmed, at: 0)
        send { try await $0.saveValve(b) }
    }
    private func remove() {
        guard let id = box?.id else { return }
        send { try await $0.removeValve(id) }
    }
    private func send(_ op: @escaping (ModuleAPI) async throws -> [ValveBox]) {
        saving = true
        error = nil
        Task {
            defer { saving = false }
            guard let api = await store.routedAPI() else { error = "Couldn't reach \(store.name)."; return }
            do {
                boxes = try await op(api)
                dismiss()
            } catch { self.error = error.localizedDescription }
        }
    }

    // MARK: words

    private func name(_ n: Int) -> String {
        let nm = store.status?.zones.first { $0.zone == n }?.name ?? "Zone \(n)"
        return nm == "Zone \(n)" ? nm : "\(n) · \(nm)"
    }
    /// The module keeps 120 bytes.
    private static func fit(_ s: String) -> String {
        var t = s.replacingOccurrences(of: "\n", with: " ")
        while t.utf8.count > 120 { t.removeLast() }
        return t
    }
    private static func distance(_ m: Double) -> String {
        WaterUnit.gallons ? "\(max(1, Int((m * 3.281).rounded()))) ft" : "\(max(1, Int(m.rounded()))) m"
    }
    private static func near(_ c: CLLocationCoordinate2D) -> MKCoordinateRegion {
        MKCoordinateRegion(center: c, latitudinalMeters: 60, longitudinalMeters: 60)
    }
}

extension ValveBox {
    var coordinate: CLLocationCoordinate2D? {
        guard let lat, let lon else { return nil }
        return CLLocationCoordinate2D(latitude: lat, longitude: lon)
    }
}
