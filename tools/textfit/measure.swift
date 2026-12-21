import CoreText
import Foundation
// usage: tools/textfit/check.sh  → for each string, line breaks at common iPhone widths in Instrument Sans 13
let here = URL(fileURLWithPath: #filePath).deletingLastPathComponent()
let fontURL = here.appendingPathComponent("../../ios/Lawnbreak/Resources/Fonts/InstrumentSans-Regular.ttf")
CTFontManagerRegisterFontsForURL(fontURL as CFURL, .process, nil)
// FIT_SIZE: 13 is the default text size; 15 is a step or two larger (many people set that)
let size = CGFloat(Double(ProcessInfo.processInfo.environment["FIT_SIZE"] ?? "13") ?? 13)
let font = CTFontCreateWithName("InstrumentSans-Regular" as CFString, size, nil)
let screens: [CGFloat] = [375, 393, 402, 430, 440]
func lines(_ s: String, _ w: CGFloat) -> [String] {
    let a = NSAttributedString(string: s, attributes: [kCTFontAttributeName as NSAttributedString.Key: font])
    let fs = CTFramesetterCreateWithAttributedString(a)
    let path = CGPath(rect: CGRect(x: 0, y: 0, width: w, height: 10000), transform: nil)
    let fr = CTFramesetterCreateFrame(fs, CFRange(location: 0, length: 0), path, nil)
    return (CTFrameGetLines(fr) as! [CTLine]).map { l in
        let r = CTLineGetStringRange(l); let ns = s as NSString
        return ns.substring(with: NSRange(location: r.location, length: r.length)).trimmingCharacters(in: .whitespacesAndNewlines)
    }
}
func width(_ s: String) -> CGFloat {
    let a = NSAttributedString(string: s, attributes: [kCTFontAttributeName as NSAttributedString.Key: font])
    return CTLineGetTypographicBounds(CTLineCreateWithAttributedString(a), nil, nil, nil)
}
let items = try! JSONSerialization.jsonObject(with: Data(contentsOf: URL(fileURLWithPath: CommandLine.arguments[1]))) as! [[String: Any]]
for it in items {
    let kind = it["kind"] as! String, text = it["text"] as! String
    // grouped-form footer or a form row's text; a full-width page (16 pt margins); a label with an icon in a form;
    // a sheet with 20 pt margins, and a bullet in one; a card subtitle beside an icon and chevron (must stay one line)
    let inset: CGFloat = ["foot": 72, "page": 32, "icon": 104, "sheet": 40, "bullet": 56][kind] ?? 128
    var report: [String] = []
    var bad = false
    for sw in screens {
        let w = sw - inset
        let ls = lines(text, w)
        let last = ls.last ?? ""
        let frac = width(last) / w
        let words = last.split(separator: " ").count
        let flag = (kind == "caption" && ls.count > 1) || (ls.count > 1 && (words <= 2 || frac < 0.22))
        if flag { bad = true }
        report.append("\(Int(sw)):\(ls.count)L/\(Int(frac*100))%\(flag ? "!" : "")")
    }
    print("\(bad ? "FLAG" : "ok  ") \(kind) \(it["file"]!):\(it["line"]!)  \(report.joined(separator: " "))\n      \(text)")
}
