import PhotosUI
import SwiftUI
import LawnbreakKit

/// Note a problem on a zone, with an optional photo (kept on this phone).
struct ProblemSheet: View {
    @Environment(\.dismiss) private var dismiss
    let controllerID: String
    let zone: ModuleStatus.Zone
    @Binding var note: String
    let save: (String) -> Void
    @State private var pick: PhotosPickerItem?
    @State private var camera = false
    @State private var image: UIImage?

    private let quick = ["Broken head", "Leak", "Puddling", "Dry spot", "Spraying the path", "Head stuck down", "Low pressure"]

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    TextField("What's wrong?", text: $note, axis: .vertical).lineLimit(2...4)
                    ScrollView(.horizontal, showsIndicators: false) {
                        HStack {
                            ForEach(quick, id: \.self) { q in
                                Button(q) { note = note.isEmpty ? q : note + ", " + q.lowercased() }
                                    .buttonStyle(.bordered).font(.lbCaption)
                            }
                        }
                    }
                    .listRowInsets(EdgeInsets(top: 6, leading: 12, bottom: 6, trailing: 12))
                } header: { Text(zone.name) }
                Section {
                    if let image {
                        Image(uiImage: image).resizable().scaledToFit().frame(maxHeight: 220)
                            .clipShape(RoundedRectangle(cornerRadius: 12, style: .continuous))
                    }
                    if UIImagePickerController.isSourceTypeAvailable(.camera) {
                        Button { camera = true } label: { Label(image == nil ? "Take a photo" : "Retake", systemImage: "camera.fill") }
                    }
                    PhotosPicker(selection: $pick, matching: .images) { Label("Choose a photo", systemImage: "photo") }
                } footer: { FootText("Photos stay on \(Device.this).") }
            }
            .navigationTitle("Problem")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button("Cancel") { dismiss() } }
                ToolbarItem(placement: .confirmationAction) {
                    Button("Flag it") {
                        if let image { ZonePhotos.save(image, controller: controllerID, zone: zone.zone) }
                        save(note.trimmingCharacters(in: .whitespacesAndNewlines))
                    }
                    .fontWeight(.semibold)
                    .disabled(note.trimmingCharacters(in: .whitespaces).isEmpty)
                }
            }
            .onChange(of: pick) { _, item in
                Task { if let d = try? await item?.loadTransferable(type: Data.self) { image = UIImage(data: d) } }
            }
            .fullScreenCover(isPresented: $camera) { CameraPicker(image: $image).ignoresSafeArea() }
            .onAppear { image = ZonePhotos.load(controller: controllerID, zone: zone.zone) }
        }
    }
}

/// A flagged zone's note and photo, with "Fixed" to clear it.
struct ZoneNoteSheet: View {
    @Environment(ControllerStore.self) private var store
    @Environment(\.dismiss) private var dismiss
    let zone: ModuleStatus.Zone

    var body: some View {
        NavigationStack {
            List {
                Section {
                    Label(zone.note ?? "", systemImage: "exclamationmark.triangle.fill").foregroundStyle(Theme.sun)
                    if let at = zone.note_at {
                        Text("Flagged " + Date(timeIntervalSince1970: TimeInterval(at)).formatted(date: .abbreviated, time: .shortened))
                            .font(.lbCaption).foregroundStyle(.secondary)
                    }
                    if let img = ZonePhotos.load(controller: store.id, zone: zone.zone) {
                        Image(uiImage: img).resizable().scaledToFit().frame(maxHeight: 260)
                            .clipShape(RoundedRectangle(cornerRadius: 12, style: .continuous))
                    }
                }
                Section {
                    Button {
                        Task {
                            if await store.flag(zone: zone.zone, "") == nil {
                                ZonePhotos.delete(controller: store.id, zone: zone.zone)
                                dismiss()
                            }
                        }
                    } label: { Label("Fixed: clear it", systemImage: "checkmark.circle.fill") }
                    .disabled(!store.canCommand)
                }
            }
            .navigationTitle(zone.name)
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .confirmationAction) { Button("Done") { dismiss() } } }
        }
    }
}
