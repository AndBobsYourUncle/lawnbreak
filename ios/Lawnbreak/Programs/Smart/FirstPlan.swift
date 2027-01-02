import SwiftUI
import LawnbreakKit

/// About how long each zone will water, to check by eye before smart watering takes over.
struct UsualMinutes: View {
    let zones: [SmartState.Zone]
    let zoneName: (Int) -> String

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            VStack(spacing: 0) {
                ForEach(zones) { z in
                    VStack(alignment: .leading, spacing: 2) {
                        HStack {
                            Text(zoneName(z.zone))
                            Spacer()
                            Text(Self.length(z)).foregroundStyle(z.usualIsTooLong ? Theme.sun : .secondary)
                        }
                        if z.usualIsTooLong {
                            Text("Too long. Check its sprinkler rate.").font(.lbCaption).foregroundStyle(Theme.sun)
                        }
                    }
                    .padding(.vertical, 10)
                    if z.id != zones.last?.id { Divider() }
                }
            }
            .padding(.horizontal, 12)
            .background(RoundedRectangle(cornerRadius: 12).fill(Color(.secondarySystemBackground)))
            Text("It's an estimate. Check your lawn the first few weeks, and say if it looks dry or soggy.")
                .font(.lbCaption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
        }
    }

    static func length(_ z: SmartState.Zone) -> String {
        guard let m = z.usualMinutes else { return "Not set up" }
        return m < 90 ? "About \(m) min" : "About \(m / 60) h" + (m % 60 > 0 ? " \(m % 60) min" : "")
    }
}

/// Smart watering was just turned on for lawns set up before: a look at what it will do.
struct FirstPlanSheet: View {
    let zones: [SmartState.Zone]
    let zoneName: (Int) -> String
    let turnOff: () -> Void
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 16) {
                    Text("How long each zone waters when it's due.").font(.lbCaption).foregroundStyle(.secondary)
                    UsualMinutes(zones: zones, zoneName: zoneName)
                }
                .padding()
            }
            .safeAreaInset(edge: .bottom) {
                VStack(spacing: 14) {
                    Button { dismiss() } label: { Text("Looks right").frame(maxWidth: .infinity) }
                        .sproutButton().controlSize(.large)
                    Button("Turn it off") { turnOff(); dismiss() }
                }
                .padding(.horizontal).padding(.top, 8).padding(.bottom, 12)
            }
            .navigationTitle("Does this look right?")
            .navigationBarTitleDisplayMode(.inline)
        }
        .interactiveDismissDisabled()
        .presentationDetents(zones.count > 4 || zones.contains(where: \.usualIsTooLong) ? [.large] : [.medium, .large])
    }
}

extension View {
    /// Asks about a rate few sprinklers have, before it's saved.
    func asksAboutRate(_ rate: Binding<Double?>, fix: @escaping () -> Void = {}, save: @escaping (Double) -> Void) -> some View {
        alert("Is \(String(format: "%.2f", rate.wrappedValue ?? 0)) in/hr right?",
              isPresented: Binding(get: { rate.wrappedValue != nil }, set: { if !$0 { rate.wrappedValue = nil } }),
              presenting: rate.wrappedValue) { r in
            Button("Yes, use it") { save(r) }
            Button("Change it", role: .cancel) { fix() }
        } message: { _ in
            Text("Most sprinklers put down 0.3 to 2 inches an hour. A wrong rate waters far too much or too little.")
        }
    }
}
