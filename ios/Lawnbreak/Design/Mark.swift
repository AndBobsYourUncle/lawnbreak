import SwiftUI
import LawnbreakKit

/// The Lawnbreak mark, drawn natively from the logo's geometry (96-unit grid):
/// Wi-Fi arcs over a drop whose slices are knocked sideways, with pixels breaking off its edge.
/// `spraying` pulses the arcs outward (the brand's one signature motion); it rests when Reduce Motion is on.
struct LawnbreakMark: View {
    enum Scheme { case dark, light }
    var scheme: Scheme = .dark
    var spraying = false
    /// Below ~48pt use the simplified drop (one torn slice, two pixels); the full one turns to mush.
    var small = false
    @Environment(\.accessibilityReduceMotion) private var reduceMotion

    // geometry, as in the logo
    private static let arcR: [CGFloat] = [11, 20, 29]
    private static let arcOpacity: [Double] = [1, 0.72, 0.46]
    private static let bands: [(CGFloat, CGFloat, CGFloat)] = [(40, 61, 0), (61, 66, -4), (66, 72, 3), (72, 80, 0), (80, 84, -3), (84, 96, 0)]
    private static let pixels: [(CGFloat, CGFloat, CGFloat, Int)] = [(70, 66.3, 5.6, 2), (67.4, 74.2, 4.8, 3), (65.2, 59.6, 4.2, 3), (74.8, 75.6, 3.9, 2), (78, 67.6, 3.7, 2),
                                                                           (73.2, 60.2, 3.3, 2), (81.4, 73.8, 3.1, 6), (84, 64.2, 3, 6), (65.5, 82.3, 3.2, 6)]
    private static let bandsSmall: [(CGFloat, CGFloat, CGFloat)] = [(40, 64, 0), (64, 73, 4), (73, 96, 0)]
    private static let pixelsSmall: [(CGFloat, CGFloat, CGFloat, Int)] = [(69, 62, 6, 1), (73, 73, 5, 1)]

    private var arcColor: Color { scheme == .dark ? Color(hex: 0x4cc38a) : Color(hex: 0x157a4b) }
    /// One per slice; the full mark's last is for the far pixels.
    private var bandColors: [Color] {
        switch (scheme, small) {
        case (.dark, false): return [0xeaf3ec, 0xbfe8d1, 0x4cc38a, 0xd9f1e3, 0x9fdcbd, 0xeaf3ec, 0x2c7d55].map { Color(hex: $0) }
        case (.light, false): return [0x07120c, 0x1f4a33, 0x157a4b, 0x0f2418, 0x2f6b4c, 0x07120c, 0x63b78e].map { Color(hex: $0) }
        case (.dark, true): return [0xeaf3ec, 0x4cc38a, 0xeaf3ec].map { Color(hex: $0) }
        case (.light, true): return [0x07120c, 0x157a4b, 0x07120c].map { Color(hex: $0) }
        }
    }

    var body: some View {
        TimelineView(.animation(paused: !spraying || reduceMotion)) { tl in
            Canvas { ctx, size in
                let s = min(size.width, size.height) / 96
                ctx.translateBy(x: (size.width - 96 * s) / 2, y: (size.height - 96 * s) / 2)
                ctx.scaleBy(x: s, y: s)
                let t = tl.date.timeIntervalSinceReferenceDate
                for (i, r) in Self.arcR.enumerated() {
                    var opacity = Self.arcOpacity[i]
                    var scale: CGFloat = 1
                    if spraying && !reduceMotion {
                        // 2.6 s loop, each arc 0.35 s behind the one inside it
                        let ph = ((t - Double(i) * 0.35).truncatingRemainder(dividingBy: 2.6) + 2.6).truncatingRemainder(dividingBy: 2.6) / 2.6
                        opacity *= ph < 0.3 ? 0.15 + ph / 0.3 * 0.85 : 1 - (ph - 0.3) / 0.7 * 0.85
                        scale = 0.88 + 0.18 * ph
                    }
                    var arc = Path()
                    arc.addArc(center: CGPoint(x: 48, y: 42), radius: r * scale,
                               startAngle: .degrees(-140), endAngle: .degrees(-40), clockwise: false)
                    ctx.stroke(arc, with: .color(arcColor.opacity(opacity)),
                               style: StrokeStyle(lineWidth: 5.5, lineCap: .round))
                }
                let colors = bandColors
                for (j, b) in (small ? Self.bandsSmall : Self.bands).enumerated() {
                    var band = ctx
                    band.clip(to: Path(CGRect(x: 0, y: b.0, width: 96, height: b.1 - b.0)))
                    band.translateBy(x: b.2, y: 0)
                    band.fill(Self.drop, with: .color(colors[j]))
                }
                for p in small ? Self.pixelsSmall : Self.pixels {
                    ctx.fill(Path(CGRect(x: p.0, y: p.1, width: p.2, height: p.2)), with: .color(colors[p.3]))
                }
            }
        }
        .accessibilityLabel("Lawnbreak")
    }

    private static let drop: Path = {
        var p = Path()
        p.move(to: CGPoint(x: 48, y: 43))
        p.addCurve(to: CGPoint(x: 65, y: 75), control1: CGPoint(x: 52, y: 51), control2: CGPoint(x: 65, y: 61))
        p.addArc(center: CGPoint(x: 48, y: 75), radius: 17, startAngle: .degrees(0), endAngle: .degrees(180), clockwise: false)
        p.addCurve(to: CGPoint(x: 48, y: 43), control1: CGPoint(x: 31, y: 61), control2: CGPoint(x: 44, y: 51))
        p.closeSubpath()
        return p
    }()
}

/// Mark plus wordmark, for the Settings footer and empty states.
struct LawnbreakLockup: View {
    var size: CGFloat = 34
    @Environment(\.colorScheme) private var colorScheme
    var body: some View {
        HStack(spacing: size * 0.18) {
            LawnbreakMark(scheme: colorScheme == .dark ? .dark : .light, small: size < 40)
                .frame(width: size * 1.33, height: size * 1.33)
            (Text("Lawnbreak")
                .font(.custom("BricolageGrotesque-72ptExtraBold", size: size))
                .kerning(-size * 0.02)
             + Text("™").font(.system(size: size * 0.32, weight: .semibold)).baselineOffset(size * 0.5))
        }
        .accessibilityElement(children: .combine)
        .accessibilityLabel("Lawnbreak")
    }
}

/// Branded "looking for…" state: the mark's arcs pulse instead of a spinner.
struct SearchingMark: View {
    var size: CGFloat = 44
    @Environment(\.colorScheme) private var colorScheme
    var body: some View {
        LawnbreakMark(scheme: colorScheme == .dark ? .dark : .light, spraying: true)
            .frame(width: size, height: size)
    }
}
