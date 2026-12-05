import SwiftUI
import LawnbreakKit

/// On Programs: each way the programs break the local rules, in words, with the fix.
struct RuleCards: View {
    @Environment(ControllerStore.self) private var store
    @State private var working: String?
    @State private var error: String?

    var body: some View {
        ForEach(store.ruleIssues) { i in
            Card(padding: 14) {
                VStack(alignment: .leading, spacing: 8) {
                    Label(i.title, systemImage: "building.columns.fill").font(.lbCardTitle).foregroundStyle(Theme.sun)
                    Text(i.detail).font(.lbCaption).foregroundStyle(.secondary)
                    if let fix = i.fix {
                        Button {
                            working = i.id
                            Task { error = await store.apply(fix); working = nil }
                        } label: {
                            if working == i.id { ProgressView() } else { Label(i.fixTitle, systemImage: "wand.and.stars") }
                        }
                        .buttonStyle(.borderedProminent).tint(Theme.sprout).foregroundStyle(Theme.onSprout)
                        .disabled(working != nil || !store.canCommand)
                    }
                    if let error { Text(error).font(.lbCaption).foregroundStyle(Theme.alert) }
                }
            }
        }
    }
}
