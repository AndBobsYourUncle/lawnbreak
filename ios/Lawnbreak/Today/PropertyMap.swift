import CoreLocation
import MapKit
import SwiftUI
import LawnbreakKit

/// One property's map, from Today: its controller and every valve box.
struct PropertyMapView: View {
    @Environment(ControllerStore.self) private var store
    @State private var boxes: [ValveBox]?
    @State private var place: ControllerPlace?
    @State private var takesPlace = true   // the module can keep the controller's place
    @State private var error: String?
    @State private var selected: Int?      // a box's id; 0 is the controller
    @State private var open: ValveBoxPick?
    @State private var placing = false

    var body: some View {
        Group {
            if let boxes {
                let placed = boxes.filter { $0.coordinate != nil }, unplaced = boxes.filter { $0.coordinate == nil }
                if boxes.isEmpty && place == nil {
                    ContentUnavailableView("Nothing on the map yet", systemImage: "mappin.slash",
                                           description: Text(store.may("manager") ? "Stand at the controller or a valve box and tap +." : "A manager can mark the controller and valve boxes."))
                } else {
                    VStack(spacing: 0) {
                        if !placed.isEmpty || place != nil {
                            Map(selection: $selected) {
                                ForEach(placed) { b in
                                    Marker(b.names(in: store), systemImage: "wrench.adjustable.fill", coordinate: b.coordinate!).tint(Theme.water).tag(b.id)
                                }
                                if let place { Marker("Controller", systemImage: ControllerSpotSheet.icon, coordinate: place.coordinate).tint(Theme.forest).tag(0) }
                                UserAnnotation()
                            }
                            .mapStyle(.hybrid)
                            .mapControls { MapUserLocationButton(); MapCompass(); MapScaleView() }
                        }
                        if !unplaced.isEmpty {
                            List {
                                Section("Not on the map") {
                                    ForEach(unplaced) { b in
                                        Button { open = .box(b.id) } label: {
                                            VStack(alignment: .leading, spacing: 2) {
                                                Text(b.names(in: store)).foregroundStyle(.primary)
                                                Text(b.note).font(.lbCaption).foregroundStyle(.secondary)
                                            }
                                        }
                                        .tint(.primary)
                                    }
                                }
                            }
                            .frame(maxHeight: placed.isEmpty && place == nil ? .infinity : 220)
                        }
                    }
                }
            } else if let error {
                ContentUnavailableView("Couldn't load it", systemImage: "wifi.exclamationmark", description: Text(error))
            } else {
                ProgressView().frame(maxWidth: .infinity, maxHeight: .infinity)
            }
        }
        .navigationTitle("Map")
        .navigationBarTitleDisplayMode(.inline)
        .toolbar {
            if boxes != nil, store.may("manager") {
                ToolbarItem(placement: .primaryAction) {
                    if place == nil {
                        Menu("Add to the map", systemImage: "plus") {
                            Button("Valve box", systemImage: "wrench.adjustable") { open = .new }
                            Button { placing = true } label: {
                                Label("Controller", systemImage: ControllerSpotSheet.icon)
                                if !takesPlace { Text("Needs newer module firmware") }
                            }
                            .disabled(!takesPlace)
                        }
                    } else {
                        Button("Add a valve box", systemImage: "plus") { open = .new }
                    }
                }
            }
        }
        .task {
            guard let api = await store.routedAPI() else { error = "Couldn't reach \(store.name)."; return }
            do {
                let all = try await api.places()
                place = all.controller
                boxes = all.valves
            } catch { self.error = error.localizedDescription }
            if let i = try? await api.info() { takesPlace = i.supports("place") }
            #if DEBUG
            if UserDefaults.standard.bool(forKey: "debugPlacing") { placing = true }   // screenshots
            #endif
        }
        .onChange(of: selected) { _, id in
            guard let id else { return }
            if id == 0 { placing = true } else { open = .box(id) }
        }
        .sheet(item: $open, onDismiss: { selected = nil }) { p in
            ValveBoxSheet(pick: p, boxes: Binding(get: { boxes ?? [] }, set: { boxes = $0 })).environment(store)
        }
        .sheet(isPresented: $placing, onDismiss: { selected = nil }) { ControllerSpotSheet(place: $place).environment(store) }
    }
}

/// Where the controller itself is: a map, a note and directions, and marking it. Kept on the module, like the boxes.
struct ControllerSpotSheet: View {
    static let icon = "sprinkler.and.droplets.fill"
    @Environment(ControllerStore.self) private var store
    @Environment(\.dismiss) private var dismiss
    @Binding var place: ControllerPlace?
    @State private var editing = false
    @State private var spot: CLLocationCoordinate2D?
    @State private var accuracy: Double?
    @State private var source: String?
    @State private var note = ""
    @State private var locating = false
    @State private var saving = false
    @State private var error: String?

    private var trimmed: String { note.trimmingCharacters(in: .whitespacesAndNewlines) }
    private var changed: Bool { spot?.latitude != place?.lat || spot?.longitude != place?.lon || trimmed != (place?.note ?? "") }

    var body: some View {
        NavigationStack {
            Form {
                if editing {
                    SpotSection(title: "Controller", icon: Self.icon, tint: Theme.forest, prompt: "Stand at the controller, then tap.",
                                spot: $spot, accuracy: $accuracy, source: $source, locating: $locating, error: $error)
                    Section("How to find it") {
                        TextField("Garage, left of the door", text: Binding(get: { note }, set: { note = ValveBox.fit($0) }), axis: .vertical).lineLimit(1...3)
                    }
                    if place != nil {
                        Section { Button("Take it off the map", role: .destructive) { send(nil) }.disabled(saving) }
                    }
                } else if let place {
                    Section {
                        Map(initialPosition: .region(ValveBox.near(place.coordinate))) {
                            Marker("Controller", systemImage: Self.icon, coordinate: place.coordinate).tint(Theme.forest)
                            UserAnnotation()
                        }
                        .mapStyle(.hybrid)
                        .mapControls { MapUserLocationButton(); MapCompass() }
                        .frame(height: 280)
                        .listRowInsets(EdgeInsets())
                        Button { place.coordinate.directions(to: store.name) } label: { Label("Directions", systemImage: "arrow.triangle.turn.up.right.diamond") }
                        if !place.note.isEmpty { Label(place.note, systemImage: "text.alignleft") }
                    } footer: {
                        if let t = ValveBox.trust(place.source, place.accuracy_m) { Text(t) }
                    }
                }
            }
            .navigationTitle(editing ? "Controller" : store.name)
            .navigationBarTitleDisplayMode(.inline)
            .interactiveDismissDisabled(editing && changed)
            .toolbar {
                if editing {
                    ToolbarItem(placement: .cancellationAction) { Button("Cancel") { if place == nil { dismiss() } else { editing = false } } }
                    ToolbarItem(placement: .confirmationAction) {
                        if saving { ProgressView() } else {
                            Button("Save") {
                                if let spot { send(ControllerPlace(lat: spot.latitude, lon: spot.longitude, accuracy_m: accuracy, source: source, note: trimmed)) }
                            }
                            .fontWeight(.semibold).disabled(spot == nil || !changed || locating)
                        }
                    }
                } else {
                    if store.may("manager") { ToolbarItem(placement: .cancellationAction) { Button("Edit") { edit() } } }
                    ToolbarItem(placement: .confirmationAction) { Button("Done") { dismiss() } }
                }
            }
        }
        .onAppear { if place == nil { edit() } }
        .alert("That didn't work", isPresented: Binding(get: { error != nil }, set: { if !$0 { error = nil } })) {
            Button("OK", role: .cancel) {}
        } message: { Text(error ?? "") }
    }

    private func edit() {
        spot = place?.coordinate
        accuracy = place?.accuracy_m
        source = place?.source
        note = place?.note ?? ""
        editing = true
    }

    private func send(_ p: ControllerPlace?) {
        saving = true
        Task {
            defer { saving = false }
            guard let api = await store.routedAPI() else { error = "Couldn't reach \(store.name)."; return }
            do {
                let all = try await api.setPlace(p)
                dismiss()
                place = all.controller
            } catch { self.error = error.localizedDescription }
        }
    }
}
