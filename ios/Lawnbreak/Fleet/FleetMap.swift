import CoreLocation
import MapKit
import SwiftUI
import LawnbreakKit

/// Every property on one map, from Fleet: a pin for each controller, and its valve boxes once you're close.
struct FleetMapView: View {
    @Environment(FleetStore.self) private var fleet
    /// Opens one controller (switches to its Today screen).
    let open: (String) -> Void

    private enum Pin: Hashable { case property(String), box(String, Int) }
    private struct BoxPick: Identifiable { let store: ControllerStore; let box: Int; var id: String { "\(store.id)/\(box)" } }
    @State private var places: [String: PropertyPlaces] = [:]
    @State private var loading = true
    @State private var selected: Pin?
    @State private var pick: BoxPick?
    @State private var close = false
    private static let closeUp = 1500.0   // metres up: about a few blocks across

    var body: some View {
        let spots = fleet.controllers.compactMap { c in spot(c).map { (c, $0) } }
        let missing = fleet.controllers.filter { spot($0) == nil }
        Group {
            if spots.isEmpty {
                if loading { ProgressView().frame(maxWidth: .infinity, maxHeight: .infinity) } else {
                    ContentUnavailableView("Nothing on the map yet", systemImage: "mappin.slash",
                                           description: Text("Mark a controller from its Today screen, under Map."))
                }
            } else {
                Map(selection: $selected) {
                    ForEach(spots, id: \.0.id) { c, at in
                        Marker(fleet.label(c.name, c.id), systemImage: c.health == .watering ? "drop.fill" : ControllerSpotSheet.icon, coordinate: at)
                            .tint(c.health == .watering ? Theme.water : c.health == .offline || c.health == .noController ? Theme.alert : Theme.forest)
                            .tag(Pin.property(c.id))
                    }
                    if close {
                        ForEach(spots, id: \.0.id) { c, _ in
                            ForEach((places[c.id]?.valves ?? []).filter { $0.coordinate != nil }) { b in
                                Marker(b.names(in: c), systemImage: "wrench.adjustable.fill", coordinate: b.coordinate!).tint(Theme.water).tag(Pin.box(c.id, b.id))
                            }
                        }
                    }
                    UserAnnotation()
                }
                .mapStyle(.hybrid)
                .mapControls { MapUserLocationButton(); MapCompass(); MapScaleView() }
                .onMapCameraChange { close = $0.camera.distance < Self.closeUp }
                .safeAreaInset(edge: .bottom) { card(missing) }
            }
        }
        .navigationTitle("Map")
        .navigationBarTitleDisplayMode(.inline)
        .task(id: fleet.records.map(\.id)) { await load() }
        .onChange(of: selected) { _, p in
            if case .box(let id, let box) = p, let c = fleet.stores[id] { pick = BoxPick(store: c, box: box) }
        }
        .sheet(item: $pick, onDismiss: { selected = nil }) { p in
            ValveBoxSheet(pick: .box(p.box), boxes: Binding(get: { places[p.store.id]?.valves ?? [] }, set: { places[p.store.id]?.valves = $0 })).environment(p.store)
        }
    }

    /// The chosen property, or the ones that aren't placed.
    @ViewBuilder private func card(_ missing: [ControllerStore]) -> some View {
        if case .property(let id) = selected, let c = fleet.stores[id], let at = spot(c) {
            VStack(spacing: 8) {
                Button { open(id) } label: { ControllerRow(controller: c) }.buttonStyle(.plain)
                Button { at.directions(to: c.name) } label: { Label("Directions", systemImage: "arrow.triangle.turn.up.right.diamond").frame(maxWidth: .infinity) }
                    .sproutButton().controlSize(.large)
            }
            .padding(.horizontal).padding(.bottom, 8)
        } else if !loading, !missing.isEmpty {
            Text("Not on the map: " + missing.map { fleet.label($0.name, $0.id) }.joined(separator: ", "))
                .font(.lbCaption).lineLimit(2)
                .padding(.horizontal, 14).padding(.vertical, 8)
                .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 14, style: .continuous))
                .padding(.horizontal).padding(.bottom, 8)
        }
    }

    /// Its controller's place, or else the middle of its valve boxes.
    private func spot(_ c: ControllerStore) -> CLLocationCoordinate2D? {
        guard let p = places[c.id] else { return nil }
        if let at = p.controller { return at.coordinate }
        let boxes = p.valves.compactMap(\.coordinate)
        guard !boxes.isEmpty else { return nil }
        return CLLocationCoordinate2D(latitude: boxes.map(\.latitude).reduce(0, +) / Double(boxes.count),
                                      longitude: boxes.map(\.longitude).reduce(0, +) / Double(boxes.count))
    }

    private func load() async {
        await withTaskGroup(of: (String, PropertyPlaces?).self) { group in
            for c in fleet.controllers { group.addTask { (c.id, try? await c.routedAPI()?.places()) } }
            for await (id, p) in group { if let p { places[id] = p } }
        }
        loading = false
        #if DEBUG
        if let id = UserDefaults.standard.string(forKey: "debugMapPick") { selected = .property(id) }   // screenshots
        #endif
    }
}
