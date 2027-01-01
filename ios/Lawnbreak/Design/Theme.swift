import SwiftUI
import UIKit
import LawnbreakKit

/// Lawnbreak brand colours and type. Values come from the brand tokens (dark value, light value);
/// keep them in step with it.
enum Theme {
    // identity
    static let forest = Color(hex: 0x1e7a4c)                       // a controller's pin: white shows on it, over a satellite map
    static let sprout = Color(hex: 0x4cc38a)                       // brand green; label on it is onSprout
    static let onSprout = Color(hex: 0x04140b)
    static let night = Color(hex: 0x07120c)
    static let sproutText = Color(dark: 0x6fd6a3, light: 0x157a4b) // green text and icons
    static let sproutSoft = Color(dark: 0x12382a, light: 0xddf2e6) // tint behind sproutText
    // meanings, as text/icons on the system backgrounds
    static let water = Color(dark: 0x5cb3ff, light: 0x0a62b8)      // watering right now
    static let sun = Color(dark: 0xf2b84b, light: 0x8a5200)        // rain delay, caution
    static let alert = Color(dark: 0xff8a7a, light: 0xb3261e)      // stop, errors, offline

    // hero card grounds: deep enough for white text in both themes
    static let leaf = Color(hex: 0x17573a)      // night-lawn hero (idle)
    static let leafDeep = Color(hex: 0x0a2418)
    static let waterFill = Color(hex: 0x0a62b8) // watering hero, running zone tile
    static let waterDeep = Color(hex: 0x063f78)
    static let sunFill = Color(hex: 0x8a5200)   // rain delay hero
    static let sunDeep = Color(hex: 0x4a2c00)
    static let rain = Color(hex: 0x3f4f62)      // controller switched off
    static let rainDeep = Color(hex: 0x222c38)

    static let corner: CGFloat = 22             // radius-lg, continuous corners

    /// Bricolage Grotesque for titles and hero figures; scales with Dynamic Type.
    static func display(_ size: CGFloat, bold: Bool = true, relativeTo style: Font.TextStyle = .title2) -> Font {
        .custom(bold ? "BricolageGrotesque-72ptExtraBold" : "BricolageGrotesque-24ptSemiBold", size: size, relativeTo: style)
    }

    /// Navigation bar titles in the display face.
    static func applyNavigationAppearance() {
        let large = UIFont(name: "BricolageGrotesque-72ptExtraBold", size: 34) ?? .systemFont(ofSize: 34, weight: .heavy)
        let inline = UIFont(name: "BricolageGrotesque-24ptSemiBold", size: 17) ?? .systemFont(ofSize: 17, weight: .semibold)
        let a = UINavigationBar.appearance()
        a.largeTitleTextAttributes = [.font: UIFontMetrics(forTextStyle: .largeTitle).scaledFont(for: large), .kern: -0.6]
        a.titleTextAttributes = [.font: UIFontMetrics(forTextStyle: .headline).scaledFont(for: inline)]
    }
}

/// The Lawnbreak type scale. Every size scales with Dynamic Type.
/// Titles are Bricolage Grotesque and carry the hierarchy; supporting text is smaller Instrument Sans;
/// readings (times, durations, addresses) are JetBrains Mono.
extension Font {
    /// Card and row titles: a zone, a controller, a program.
    static let lbCardTitle = Font.custom("BricolageGrotesque-24ptSemiBold", size: 20, relativeTo: .headline)
    static let lbBody = Font.custom("InstrumentSans-Regular", size: 16, relativeTo: .body)
    static let lbStrong = Font.custom("InstrumentSans-SemiBold", size: 15, relativeTo: .subheadline)
    static let lbCallout = Font.custom("InstrumentSans-Regular", size: 15, relativeTo: .subheadline)
    /// Subtitles and footnotes: deliberately small and quiet.
    static let lbCaption = Font.custom("InstrumentSans-Regular", size: 13, relativeTo: .footnote)
    static let lbSmall = Font.custom("InstrumentSans-Regular", size: 12, relativeTo: .caption)
    static let lbSmallStrong = Font.custom("InstrumentSans-SemiBold", size: 12, relativeTo: .caption)
    /// Readings: 7:00 AM, 12:34, 45 min, 192.168.1.220.
    static let lbData = Font.custom("JetBrainsMonoRoman-Medium", size: 13, relativeTo: .footnote)
    /// Uppercase label above a title ("NEXT WATERING"); use with .eyebrow().
    static let lbEyebrow = Font.custom("InstrumentSans-SemiBold", size: 11, relativeTo: .caption2)
}

/// A section footer in the brand's small text (the app-wide body font would otherwise make it body-sized).
func FootText(_ s: String) -> Text { Text(s.noOrphan).font(.lbCaption) }

extension String {
    /// Joins the last few words with no-break spaces, so a paragraph never ends on a stub of a line ("Access).",
    /// "a thing."): words are joined from the end until the tail is about 14 characters, at most three words.
    /// Works at any text size, since the tail moves to the next line as one piece.
    var noOrphan: String {
        var s = self
        var tail = 0, joined = 0
        while joined < 2, let i = s[..<s.index(s.endIndex, offsetBy: -tail)].lastIndex(of: " ") {
            tail = s.distance(from: i, to: s.endIndex)
            if tail > 22 { break }   // a long tail can wrap on its own
            s.replaceSubrange(i...i, with: "\u{00A0}")
            joined += 1
            if tail >= 14 { break }
        }
        return s
    }
}

extension View {
    /// Small uppercase tracked label above a title.
    func eyebrow() -> some View { font(.lbEyebrow).textCase(.uppercase).kerning(1.5) }
}

extension Color {
    init(hex: UInt32) {
        self.init(red: Double((hex >> 16) & 0xff) / 255, green: Double((hex >> 8) & 0xff) / 255, blue: Double(hex & 0xff) / 255)
    }
    /// A colour that follows light and dark mode.
    init(dark: UInt32, light: UInt32) {
        self.init(uiColor: UIColor { t in
            let h = t.userInterfaceStyle == .dark ? dark : light
            return UIColor(red: CGFloat((h >> 16) & 0xff) / 255, green: CGFloat((h >> 8) & 0xff) / 255, blue: CGFloat(h & 0xff) / 255, alpha: 1)
        })
    }
}

extension View {
    /// The filled green button: dark, semibold words (white or regular weight is hard to read on this green).
    func sproutButton() -> some View {
        buttonStyle(.borderedProminent).tint(Theme.sprout).foregroundStyle(Theme.onSprout).font(.lbStrong)
    }
}
