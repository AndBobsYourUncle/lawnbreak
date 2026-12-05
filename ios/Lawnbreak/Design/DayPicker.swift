import SwiftUI
import LawnbreakKit

struct DayPicker: View {
    @Binding var days: [Bool]
    var body: some View {
        HStack(spacing: 6) {
            ForEach(0..<7, id: \.self) { i in
                Button {
                    days[i].toggle()
                } label: {
                    Text(Program.dayLetters[i])
                        .font(.lbStrong)
                        .frame(maxWidth: .infinity, minHeight: 40)
                        .foregroundStyle(days[i] ? Theme.onSprout : .primary)
                        .background(days[i] ? AnyShapeStyle(Theme.sprout) : AnyShapeStyle(Color(.tertiarySystemFill)), in: Circle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel(Program.dayNames[i])
                .accessibilityAddTraits(days[i] ? .isSelected : [])
            }
        }
        .padding(.vertical, 4)
    }
}
