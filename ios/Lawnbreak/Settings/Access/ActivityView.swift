import CoreImage.CIFilterBuiltins
import SwiftUI
import LawnbreakKit

struct ActivityView: View {
    let controller: ControllerStore
    @State private var items: [ActivityEntry]?
    @State private var error: String?

    var body: some View {
        List {
            if let items {
                if items.isEmpty { Text("Nothing yet.").foregroundStyle(.secondary) }
                ForEach(items) { a in
                    VStack(alignment: .leading, spacing: 3) {
                        Text(a.what)
                        Text("\(a.who) · \(Date(timeIntervalSince1970: TimeInterval(a.t)).formatted(.relative(presentation: .named)))")
                            .font(.lbSmall).foregroundStyle(.secondary)
                    }
                }
            } else if let error {
                Text(error).foregroundStyle(Theme.alert)
            } else {
                ProgressView()
            }
        }
        .navigationTitle("Activity")
        .task { await load() }
        .refreshable { await load() }
    }

    private func load() async {
        do { items = try await controller.api?.activity(); error = nil } catch { self.error = error.localizedDescription }
    }
}
