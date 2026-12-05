import PhotosUI
import SwiftUI
import LawnbreakKit

/// Problem photos, one per zone per controller, in this app's own storage (never uploaded).
enum ZonePhotos {
    private static var dir: URL {
        let d = URL.applicationSupportDirectory.appending(path: "ZonePhotos")
        try? FileManager.default.createDirectory(at: d, withIntermediateDirectories: true)
        return d
    }
    private static func url(_ c: String, _ z: Int) -> URL { dir.appending(path: "\(c)-\(z).jpg") }
    static func save(_ img: UIImage, controller: String, zone: Int) {
        try? img.jpegData(compressionQuality: 0.7)?.write(to: url(controller, zone))
    }
    static func load(controller: String, zone: Int) -> UIImage? { UIImage(contentsOfFile: url(controller, zone).path()) }
    static func delete(controller: String, zone: Int) { try? FileManager.default.removeItem(at: url(controller, zone)) }
}

struct CameraPicker: UIViewControllerRepresentable {
    @Binding var image: UIImage?
    @Environment(\.dismiss) private var dismiss
    func makeUIViewController(context: Context) -> UIImagePickerController {
        let p = UIImagePickerController()
        p.sourceType = .camera
        p.delegate = context.coordinator
        return p
    }
    func updateUIViewController(_ vc: UIImagePickerController, context: Context) {}
    func makeCoordinator() -> Coordinator { Coordinator(self) }
    final class Coordinator: NSObject, UIImagePickerControllerDelegate, UINavigationControllerDelegate {
        let parent: CameraPicker
        init(_ p: CameraPicker) { parent = p }
        func imagePickerController(_ picker: UIImagePickerController, didFinishPickingMediaWithInfo info: [UIImagePickerController.InfoKey: Any]) {
            parent.image = info[.originalImage] as? UIImage
            parent.dismiss()
        }
        func imagePickerControllerDidCancel(_ picker: UIImagePickerController) { parent.dismiss() }
    }
}
