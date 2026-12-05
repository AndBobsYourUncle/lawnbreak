import SwiftUI
import LawnbreakKit

struct ProgramsView: View {
    @Environment(ControllerStore.self) private var store
    @State private var path: [String] = {
        #if DEBUG
        if let e = UserDefaults.standard.string(forKey: "debugEdit") { return [e] }
        #endif
        return []
    }()

    var body: some View {
        NavigationStack(path: $path) {
            ScrollView {
                VStack(spacing: 12) {
                    if store.programs.isEmpty {
                        Card {
                            HStack(spacing: 12) {
                                ProgressView()
                                Text("Reading the programs from your controller…")
                            }
                        }
                    }
                    RuleCards()
                    OverlapCards()
                    if store.programs.count > 1 { RunOrderCard() }
                    ForEach(store.programs) { p in
                        NavigationLink(value: p.program) { ProgramCard(program: p) }
                            .buttonStyle(.plain)
                    }
                    Text("Programs live in the controller, so they keep running even if this app, the module or the WiFi is down.")
                        .font(.lbCaption).foregroundStyle(.secondary)
                        .padding(.horizontal, 4)
                }
                .padding(.horizontal)
                .padding(.bottom, 24)
            }
            .background(Color(.systemGroupedBackground))
            .navigationTitle("Programs")
            .toolbar { ControllerSwitcher() }
            .navigationDestination(for: String.self) { letter in ProgramEditor(letter: letter) }
            .refreshable { await store.refreshPrograms(); await store.loadRules() }
            .task { await store.loadRules() }
        }
    }
}
