import CoreLocation
import ImageIO
import MapKit
import PhotosUI
import SwiftUI
import UniformTypeIdentifiers
import LawnbreakKit

/// Which box to open: a zone's (or a new one for it), one from the map, or a new one.
enum ValveBoxPick: Hashable, Identifiable {
    case zone(Int), box(Int), new
    var id: Self { self }
}

/// Where a valve box is buried (docs/api.md, /api/valves): a map, a photo, a note and directions, and marking it from
/// where you're standing. Kept on the module, so whoever services it next finds it.
struct ValveBoxSheet: View {
    @Environment(ControllerStore.self) private var store
    @Environment(\.dismiss) private var dismiss
    let pick: ValveBoxPick
    @Binding var boxes: [ValveBox]
    @State private var editing = false
    @State private var spot: CLLocationCoordinate2D?
    @State private var accuracy: Double?
    @State private var source: String?
    @State private var note = ""
    @State private var zones: Set<Int> = []
    @State private var camera: MapCameraPosition = .automatic
    @State private var locator = OneShotLocation()
    @State private var locating = false
    @State private var saving = false
    @State private var removing = false
    @State private var photo: UIImage?          // the one it has, once loaded
    @State private var photoLost = false        // it has one, but it couldn't be loaded
    @State private var newPhoto: UIImage?
    @State private var dropPhoto = false
    @State private var picked: PhotosPickerItem?
    @State private var taking = false
    @State private var error: String?

    private var box: ValveBox? {
        switch pick {
        case .zone(let z): boxes.first { $0.zones.contains(z) }
        case .box(let id): boxes.first { $0.id == id }
        case .new: nil
        }
    }
    private var mayEdit: Bool { store.may("manager") }
    private var all: [ModuleStatus.Zone] { (store.status?.zones ?? []).filter { !$0.isHidden || zones.contains($0.zone) } }

    var body: some View {
        NavigationStack {
            Form {
                if editing { editor } else if let box { viewer(box) }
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
            } message: { Text("Everyone loses its place, photo and note.") }
        }
        .onAppear { if box == nil { edit() } }
        .task(id: box?.photo) { await loadPhoto() }
        .onChange(of: picked) { _, item in
            Task { if let d = try? await item?.loadTransferable(type: Data.self), let i = UIImage(data: d) { newPhoto = i } }
        }
        .alert("That didn't work", isPresented: Binding(get: { error != nil }, set: { if !$0 { error = nil } })) {
            Button("OK", role: .cancel) {}
        } message: { Text(error ?? "") }
        .fullScreenCover(isPresented: $taking) { CameraPicker(image: $newPhoto).ignoresSafeArea() }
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
            if let p = b.point { LabeledContent("Survey point", value: p) }
        } footer: {
            if let t = b.trust { Text(t) }
        }
        if b.photo != nil {
            Section {
                if let photo { picture(photo) } else if photoLost { Text("Couldn't load the photo.").foregroundStyle(.secondary) } else { HStack { ProgressView(); Text("Loading the photo…").foregroundStyle(.secondary) } }
            } footer: {
                if let at = b.photo { Text("Taken " + Date(timeIntervalSince1970: TimeInterval(at)).formatted(date: .abbreviated, time: .omitted)) }
            }
        }
        Section("Zones in this box") {
            ForEach(b.zones, id: \.self) { n in Text(name(n)) }
        }
    }

    private func picture(_ i: UIImage) -> some View {
        Image(uiImage: i).resizable().scaledToFit().frame(maxWidth: .infinity)
            .listRowInsets(EdgeInsets())
            .accessibilityLabel("Photo of the valve box")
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
                        if let c = proxy.convert(p, from: .local) { self.spot = c; accuracy = nil; source = "map" }   // placed by hand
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
            Text(spot == nil ? "Stand at the box, then tap." : accuracy.map { "Good to about \(ValveBox.distance($0)). Tap to move it." } ?? "Tap the map to move it.")
        }
        Section {
            if let shown = newPhoto ?? (dropPhoto ? nil : photo) { picture(shown) }
            if UIImagePickerController.isSourceTypeAvailable(.camera) {
                Button { taking = true } label: { Label("Take a photo", systemImage: "camera.fill") }
            }
            PhotosPicker(selection: $picked, matching: .images) { Label("Choose a photo", systemImage: "photo") }
            if newPhoto != nil || (box?.photo != nil && !dropPhoto) {
                Button(role: .destructive) { newPhoto = nil; picked = nil; dropPhoto = box?.photo != nil } label: { Label("Remove the photo", systemImage: "trash") }
            }
        } footer: {
            Text(newPhoto != nil && spot == nil && trimmed.isEmpty ? "Add its location or a note too." : "Step back so a landmark is in it.")
        }
        Section {
            TextField("3 ft left of the hose bib", text: Binding(get: { note }, set: { note = Self.fit($0) }), axis: .vertical).lineLimit(1...3)
        } header: { Text("How to find it") } footer: {
            Text("Anyone with these zones can see this.")
        }
        Section {
            ForEach(all) { z in
                Toggle(isOn: Binding(get: { zones.contains(z.zone) }, set: { if $0 { zones.insert(z.zone) } else { zones.remove(z.zone) } })) {
                    Text(name(z.zone))
                    if boxes.contains(where: { $0.id != box?.id && $0.zones.contains(z.zone) }) {
                        Text(zones.contains(z.zone) ? "Moves here from another box" : "In another box")
                    }
                }
            }
        } header: { Text("Zones in this box") }
        if box != nil {
            Section { Button("Remove this valve box", role: .destructive) { removing = true }.disabled(saving) }
        }
    }

    private var changed: Bool {
        if newPhoto != nil || dropPhoto { return true }
        guard let b = box else { return spot != nil || !note.isEmpty }
        return note != b.note || zones != Set(b.zones) || spot?.latitude != b.lat || spot?.longitude != b.lon
    }
    private var trimmed: String { note.trimmingCharacters(in: .whitespacesAndNewlines) }
    private var canSave: Bool { changed && !zones.isEmpty && (spot != nil || !trimmed.isEmpty) }

    private func edit() {
        let b = box
        spot = b?.coordinate
        accuracy = b?.accuracy_m
        source = b?.source
        note = b?.note ?? ""
        if let b { zones = Set(b.zones) } else if case .zone(let z) = pick { zones = [z] } else { zones = [] }
        newPhoto = nil
        picked = nil
        dropPhoto = false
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
                error = "That's only good to \(ValveBox.distance(l.horizontalAccuracy)). Turn on Precise Location for Lawnbreak, or try again outside."
                return
            }
            spot = l.coordinate
            accuracy = l.horizontalAccuracy
            source = "phone"
            camera = .region(Self.near(l.coordinate))
        }
    }

    /// The box first, then its photo: the module keeps them apart.
    private func save() {
        let b = ValveBox(id: box?.id ?? 0, zones: zones.sorted(), lat: spot?.latitude, lon: spot?.longitude, accuracy_m: accuracy, source: source, note: trimmed, at: 0)
        let image = newPhoto, drop = dropPhoto && box?.photo != nil
        send { api in
            var all = try await api.saveValve(b)
            guard image != nil || drop, let id = all.first(where: { $0.zones == b.zones })?.id else { return all }
            var data: Data?
            if let image {
                data = await Task.detached { ValvePhoto.shrink(image) }.value
                if data == nil { throw ModuleError.refused("Saved, but not the photo: it couldn't be read.") }
            }
            do { all = try await api.setValvePhoto(id, data) }
            catch {
                boxes = all
                throw ModuleError.refused("Saved, but not the photo: \(error.localizedDescription)")
            }
            return all
        }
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
                let all = try await op(api)
                dismiss()
                boxes = all
            } catch { self.error = error.localizedDescription }
        }
    }

    private func loadPhoto() async {
        guard let b = box, let at = b.photo else { photo = nil; return }
        let key = "\(store.id)/\(b.id)/\(at)" as NSString
        if let i = ValvePhoto.seen.object(forKey: key) { photo = i; return }
        photo = nil
        photoLost = false
        guard let d = try? await store.routedAPI()?.valvePhoto(b.id), let i = UIImage(data: d) else {
            if !Task.isCancelled { photoLost = true }
            return
        }
        ValvePhoto.seen.setObject(i, forKey: key)
        photo = i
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
    private static func near(_ c: CLLocationCoordinate2D) -> MKCoordinateRegion {
        MKCoordinateRegion(center: c, latitudinalMeters: 60, longitudinalMeters: 60)
    }
}

extension ValveBox {
    var coordinate: CLLocationCoordinate2D? {
        guard let lat, let lon else { return nil }
        return CLLocationCoordinate2D(latitude: lat, longitude: lon)
    }
    /// How much to trust the pin: where it came from, and how close it is.
    var trust: String? {
        guard coordinate != nil else { return nil }
        let from = ["phone": "From a phone.", "map": "Placed by hand.", "survey": "Surveyed."][source ?? ""]
        let good = accuracy_m.flatMap { $0 > 0 ? "Good to about \(Self.distance($0))." : nil }
        return from == nil && good == nil ? nil : [from, good].compactMap { $0 }.joined(separator: " ")
    }
    /// A survey is good to an inch, a phone to a few yards.
    static func distance(_ m: Double) -> String {
        if WaterUnit.gallons {
            let inches = m * 39.37
            return inches < 11.5 ? "\(max(1, Int(inches.rounded()))) in" : "\(max(1, Int((m * 3.281).rounded()))) ft"
        }
        return m < 0.95 ? "\(max(1, Int((m * 100).rounded()))) cm" : "\(Int(m.rounded())) m"
    }
}

enum ValvePhoto {
    /// Photos already loaded, by controller, box and when it was taken.
    nonisolated(unsafe) static let seen = NSCache<NSString, UIImage>()   // NSCache is thread-safe

    /// Small enough for the module: as big and as sharp as fits, in HEIC (about twice as good as JPEG at this size).
    /// Drawing it again also leaves out what the camera recorded, its location included.
    nonisolated static func shrink(_ image: UIImage) -> Data? {
        let longest = max(image.size.width, image.size.height)
        guard longest > 0 else { return nil }
        for side in [1280.0, 1024, 900, 800, 720, 640, 560, 480, 360, 240] as [CGFloat] {
            let k = min(1, side / longest)
            let size = CGSize(width: (image.size.width * k).rounded(), height: (image.size.height * k).rounded())
            let format = UIGraphicsImageRendererFormat()
            format.scale = 1
            format.opaque = true
            format.preferredRange = .standard
            let small = UIGraphicsImageRenderer(size: size, format: format).image { _ in image.draw(in: CGRect(origin: .zero, size: size)) }
            guard let cg = small.cgImage else { return nil }
            for q in [0.6, 0.45, 0.35] {
                if let d = encode(cg, q), d.count <= ValveBox.maxPhoto { return d }
            }
        }
        return nil
    }

    private nonisolated static func encode(_ cg: CGImage, _ quality: Double) -> Data? {
        for type in [UTType.heic, .jpeg] {
            let out = NSMutableData()
            guard let dest = CGImageDestinationCreateWithData(out, type.identifier as CFString, 1, nil) else { continue }
            CGImageDestinationAddImage(dest, cg, [kCGImageDestinationLossyCompressionQuality: quality] as CFDictionary)
            if CGImageDestinationFinalize(dest) { return out as Data }
        }
        return nil
    }
}

/// Every valve box on one map, from Today.
struct ValveMapView: View {
    @Environment(ControllerStore.self) private var store
    @State private var boxes: [ValveBox]?
    @State private var error: String?
    @State private var selected: Int?
    @State private var open: ValveBoxPick?

    var body: some View {
        Group {
            if let boxes {
                let placed = boxes.filter { $0.coordinate != nil }, unplaced = boxes.filter { $0.coordinate == nil }
                if boxes.isEmpty {
                    ContentUnavailableView("No valve boxes yet", systemImage: "mappin.slash",
                                           description: Text(store.may("manager") ? "Stand at one and tap +." : "A manager can mark them."))
                } else {
                    VStack(spacing: 0) {
                        if !placed.isEmpty {
                            Map(selection: $selected) {
                                ForEach(placed) { b in
                                    Marker(names(b), systemImage: "wrench.adjustable.fill", coordinate: b.coordinate!).tint(Theme.water).tag(b.id)
                                }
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
                                                Text(names(b)).foregroundStyle(.primary)
                                                Text(b.note).font(.lbCaption).foregroundStyle(.secondary)
                                            }
                                        }
                                        .tint(.primary)
                                    }
                                }
                            }
                            .frame(maxHeight: placed.isEmpty ? .infinity : 220)
                        }
                    }
                }
            } else if let error {
                ContentUnavailableView("Couldn't load them", systemImage: "wifi.exclamationmark", description: Text(error))
            } else {
                ProgressView().frame(maxWidth: .infinity, maxHeight: .infinity)
            }
        }
        .navigationTitle("Valve boxes")
        .navigationBarTitleDisplayMode(.inline)
        .toolbar {
            if boxes != nil, store.may("manager") {
                ToolbarItem(placement: .primaryAction) { Button("Add a valve box", systemImage: "plus") { open = .new } }
            }
        }
        .task {
            guard let api = await store.routedAPI() else { error = "Couldn't reach \(store.name)."; return }
            do { boxes = try await api.valves() } catch { self.error = error.localizedDescription }
        }
        .onChange(of: selected) { _, id in if let id { open = .box(id) } }
        .sheet(item: $open, onDismiss: { selected = nil }) { p in
            ValveBoxSheet(pick: p, boxes: Binding(get: { boxes ?? [] }, set: { boxes = $0 })).environment(store)
        }
    }

    /// Its zones by name; just the numbers when there are several.
    private func names(_ b: ValveBox) -> String {
        if b.zones.count == 1, let z = store.status?.zones.first(where: { $0.zone == b.zones[0] }) { return z.name }
        return "Zones " + b.zones.map(String.init).joined(separator: ", ")
    }
}
