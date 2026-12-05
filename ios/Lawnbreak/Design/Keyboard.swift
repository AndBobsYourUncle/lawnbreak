import UIKit

/// One rule for every text field: the keyboard's Done does what the screen's Save (or Join, Start, Add…) does, and
/// tapping that button (or Cancel, which also puts the text back) puts the keyboard away, as Done would.
@MainActor
func endEditing() {
    UIApplication.shared.sendAction(#selector(UIResponder.resignFirstResponder), to: nil, from: nil, for: nil)
}
