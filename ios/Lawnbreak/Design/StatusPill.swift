import SwiftUI
import LawnbreakKit

/// A word with a dot: the brand's status pill.
struct StatusPill: View {
    let text: String
    let color: Color
    var pulse = false
    @State private var on = false

    var body: some View {
        HStack(spacing: 6) {
            Circle().fill(color).frame(width: 7, height: 7)
                .scaleEffect(pulse && on ? 1.35 : 1)
                .opacity(pulse && on ? 0.6 : 1)
            Text(text).font(.lbSmallStrong)
        }
        .foregroundStyle(color)
        .padding(.horizontal, 10).padding(.vertical, 5)
        .background(color.opacity(0.13), in: Capsule())
        .onAppear { if pulse { withAnimation(.easeInOut(duration: 0.9).repeatForever()) { on = true } } }
    }
}
