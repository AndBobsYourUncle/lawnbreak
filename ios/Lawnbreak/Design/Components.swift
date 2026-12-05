import SwiftUI
import UIKit
import LawnbreakKit

/// A rounded card on the grouped background.
struct Card<Content: View>: View {
    var padding: CGFloat = 16
    @ViewBuilder var content: Content
    var body: some View {
        content
            .padding(padding)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(Color(.secondarySystemGroupedBackground), in: RoundedRectangle(cornerRadius: Theme.corner, style: .continuous))
    }
}

struct SectionTitle: View {
    let text: String
    var trailing: AnyView? = nil
    var body: some View {
        HStack {
            Text(text).font(Theme.display(23, relativeTo: .title2))
            Spacer()
            trailing
        }
        .padding(.horizontal, 4)
        .padding(.top, 8)
    }
}

/// White-on-color capsule button for the hero card.
struct HeroButtonStyle: ButtonStyle {
    var filled = true
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.subheadline.weight(.semibold))
            .padding(.vertical, 10)
            .frame(maxWidth: .infinity)
            .foregroundStyle(filled ? Color.black.opacity(0.8) : .white)
            .background(filled ? AnyShapeStyle(.white) : AnyShapeStyle(.white.opacity(0.18)), in: Capsule())
            .opacity(configuration.isPressed ? 0.7 : 1)
    }
}
