import Foundation

/// Valve boxes from a GPS survey (docs/valve-boxes.md): reads the CSV, then works out what each point does to a
/// controller's boxes. A point already imported updates its box, so running the same file twice changes nothing.
public struct ValveImport: Equatable {
    public struct Row: Identifiable, Equatable {
        public var id: Int            // the line it came from
        public var point: String
        public var lat: Double
        public var lon: Double
        public var accuracy_m: Double?
        public var controller: String // as the file has it ("" without a column)
        public var zones: [Int]       // empty: not said, or not readable
        public var note: String
    }
    public struct Failure: LocalizedError, Equatable {
        public let message: String
        public var errorDescription: String? { message }
    }

    public var rows: [Row]
    /// Lines left out, and why.
    public var skipped: [String]
    /// The controllers the file names, in the order they appear.
    public var controllers: [String] {
        rows.reduce(into: []) { if !$0.contains($1.controller) { $0.append($1.controller) } }
    }

    // MARK: reading

    private static let names: [(String, [String])] = [
        ("point", ["pointid", "valveid", "point", "pointname", "pointnumber", "ptid", "name", "id"]),
        ("lat", ["latitude", "lat", "latitudewgs84", "latwgs84", "latitudedeg"]),
        ("lon", ["longitude", "lon", "long", "lng", "longitudewgs84", "lonwgs84", "longitudedeg"]),
        ("controller", ["controllerid", "controller", "controllername"]),
        ("zone", ["zone", "zones", "zoneid", "zonenumber", "station", "stationnumber"]),
        ("note", ["description", "note", "notes", "desc"]),
        ("accuracy", ["accuracym", "accuracy", "horizontalaccuracy", "horizontalaccuracym", "lateralrms", "hrms", "hrmsm"]),
        ("accuracyft", ["accuracyft", "horizontalaccuracyft", "hrmsft"]),
    ]

    public init(csv: String) throws {
        let lines = Self.table(csv)
        guard let head = lines.first else { throw Failure(message: "That file is empty.") }
        let keys = head.cells.map { $0.lowercased().filter { $0.isLetter || $0.isNumber } }
        var column: [String: Int] = [:]
        for (field, aliases) in Self.names { column[field] = aliases.lazy.compactMap { keys.firstIndex(of: $0) }.first }
        guard column["lat"] != nil, column["lon"] != nil else {
            if keys.contains(where: { $0.hasPrefix("easting") || $0.hasPrefix("northing") }) {
                throw Failure(message: "This file has northing and easting. Export it with latitude and longitude (WGS84).")
            }
            throw Failure(message: "No latitude and longitude columns in the first line.")
        }
        rows = []
        skipped = []
        for line in lines.dropFirst() {
            func cell(_ f: String) -> String {
                guard let i = column[f], i < line.cells.count else { return "" }
                return line.cells[i]
            }
            func number(_ f: String) -> Double? { Double(cell(f)).flatMap { $0.isFinite ? $0 : nil } }
            let point = String(Self.fit(cell("point"), 40))
            let what = point.isEmpty ? "Line \(line.number)" : point
            guard let lat = number("lat"), let lon = number("lon"), abs(lat) <= 90, abs(lon) <= 180, lat != 0 || lon != 0 else {
                skipped.append("\(what): no usable latitude and longitude")
                continue
            }
            var accuracy = number("accuracy") ?? number("accuracyft").map { $0 * 0.3048 }
            if let a = accuracy, a <= 0 || a > 10_000 { accuracy = nil }
            let zones = Self.zones(cell("zone")), controller = cell("controller")
            // a line per zone, for a box with several
            if !point.isEmpty, let i = rows.firstIndex(where: { $0.point == point && $0.controller == controller }) {
                if abs(rows[i].lat - lat) < 1e-6, abs(rows[i].lon - lon) < 1e-6 {
                    if zones.isEmpty || rows[i].zones.isEmpty { skipped.append("\(what): in the file twice, once without a zone") }
                    rows[i].zones = Array(Set(rows[i].zones + zones)).sorted()
                } else { skipped.append("\(what): in the file twice, in different places (line \(line.number) left out)") }
                continue
            }
            rows.append(Row(id: line.number, point: point, lat: lat, lon: lon, accuracy_m: accuracy, controller: controller,
                            zones: zones, note: Self.fit(cell("note"), 120)))
        }
        if rows.isEmpty { throw Failure(message: skipped.isEmpty ? "No points in that file." : "No point in that file has a usable latitude and longitude.") }
    }

    /// "4", "Zone 4", "4;5", "4 & 5". Anything else ("4-6", "front") is left for a person to say.
    static func zones(_ s: String) -> [Int] {
        var t = s.lowercased()
        for w in ["zones", "zone", "stations", "station", "and", "#"] { t = t.replacingOccurrences(of: w, with: " ") }
        let parts = t.split { " ,;/&+".contains($0) }
        let ns = parts.compactMap { Int($0) }.filter { $0 > 0 }
        return ns.count == parts.count ? Array(Set(ns)).sorted() : []
    }

    /// The module counts bytes.
    static func fit(_ s: String, _ bytes: Int) -> String {
        var t = s
        while t.utf8.count > bytes { t.removeLast() }
        return t
    }

    /// Quoted cells, any line ending, and commas, semicolons or tabs between cells.
    static func table(_ csv: String) -> [(number: Int, cells: [String])] {
        let text = csv.replacingOccurrences(of: "\r\n", with: "\n").replacingOccurrences(of: "\r", with: "\n").replacingOccurrences(of: "\u{FEFF}", with: "")
        let first = text.split(separator: "\n").first ?? ""
        let comma = [",", ";", "\t"].map { Character($0) }.max { a, b in first.filter { $0 == a }.count < first.filter { $0 == b }.count }!
        var out: [(number: Int, cells: [String])] = []
        var cells: [String] = [], cell = "", quoted = false, line = 1, start = 1
        func endCell() { cells.append(cell.split(whereSeparator: \.isWhitespace).joined(separator: " ")); cell = "" }
        func endRow() {
            endCell()
            if cells.contains(where: { !$0.isEmpty }) { out.append((start, cells)) }
            cells = []
        }
        var i = text.startIndex
        while i < text.endIndex {
            let c = text[i], next = text.index(after: i)
            if quoted {
                if c == "\"" {
                    if next < text.endIndex, text[next] == "\"" { cell.append("\""); i = text.index(after: next); continue }
                    quoted = false
                } else { cell.append(c) }
            } else if c == "\"" { quoted = true }
            else if c == comma { endCell() }
            else if c == "\n" { endRow() }
            else { cell.append(c) }
            if c == "\n" { line += 1; if !quoted { start = line } }
            i = next
        }
        endRow()
        return out
    }

    // MARK: planning

    public struct Step: Identifiable, Equatable {
        public enum Kind: Equatable { case new, update(moved_m: Double?), same, problem(String) }
        public var id: Int            // its row
        public var box: ValveBox      // as it would be saved (id 0: a new one)
        public var kind: Kind
        /// Another box this leaves without zones, so it goes, and it has a photo.
        public var losesPhoto = false
        public var saves: Bool { switch kind { case .new, .update: true; default: false } }
    }

    /// What these rows do to one controller, in an order that's safe to save them in. `zones`: the ones it has.
    public static func plan(_ rows: [Row], boxes: [ValveBox], zones: [Int]) -> [Step] {
        let taken = Dictionary(rows.flatMap { r in r.zones.map { ($0, r.id) } }, uniquingKeysWith: { a, _ in a })
        var claimed: Set<Int> = [], steps: [Step] = []
        // its point id first; then, for a box marked from a phone, its zone
        let byPoint = Dictionary(uniqueKeysWithValues: rows.compactMap { r in
            r.point.isEmpty ? nil : boxes.first { $0.point == r.point && claimed.insert($0.id).inserted }.map { (r.id, $0) }
        })
        for r in rows {
            var box = ValveBox(id: 0, zones: r.zones, lat: r.lat, lon: r.lon, accuracy_m: r.accuracy_m, source: "survey",
                               point: r.point.isEmpty ? nil : r.point, note: r.note, at: 0)
            var why: String?
            if r.zones.isEmpty { why = "Choose its zone" }
            else if let z = r.zones.first(where: { !zones.contains($0) }) { why = "No zone \(z) on this controller" }
            else if let z = r.zones.first(where: { z in rows.contains { $0.id != r.id && $0.zones.contains(z) } }) { why = "Zone \(z) is on two points" }
            if let why { steps.append(Step(id: r.id, box: box, kind: .problem(why))); continue }
            let old = byPoint[r.id] ?? boxes.first { b in
                !claimed.contains(b.id) && (b.point ?? "").isEmpty && b.zones.contains { r.zones.contains($0) }
            }
            guard let old else { steps.append(Step(id: r.id, box: box, kind: .new)); continue }
            claimed.insert(old.id)
            box.id = old.id
            box.photo = old.photo
            if !old.note.isEmpty { box.note = old.note }   // what someone wrote standing there beats the survey's label
            if old.zones.contains(where: { r.zones.contains($0) }) {   // zones added to it in the app stay
                box.zones = Array(Set(r.zones + old.zones.filter { taken[$0] == nil })).sorted()
            }
            let moved = old.lat.flatMap { a in old.lon.map { metres(a, $0, r.lat, r.lon) } }
            let same = box.zones == old.zones && box.note == old.note && (box.point ?? "") == (old.point ?? "") && old.source == "survey" && (moved ?? 1) < 0.02
                && abs((box.accuracy_m ?? 0) - (old.accuracy_m ?? 0)) < 0.06
            steps.append(Step(id: r.id, box: box, kind: same ? .same : .update(moved_m: moved)))
        }
        return ordered(steps, boxes)
    }

    /// Saving a box takes its zones out of the others, and an empty one goes, photo and all. So a box that's still to be
    /// updated must not be emptied first; two that swap zones can't be done one at a time.
    private static func ordered(_ steps: [Step], _ boxes: [ValveBox]) -> [Step] {
        var left = steps.filter(\.saves), out: [Step] = [], now = boxes
        while !left.isEmpty {
            let waiting = Set(left.map(\.box.id)).subtracting([0])
            func emptied(_ s: Step) -> [ValveBox] { now.filter { b in b.id != s.box.id && b.zones.allSatisfy { s.box.zones.contains($0) } } }
            guard let i = left.firstIndex(where: { s in !emptied(s).contains { waiting.contains($0.id) } }) else {
                out += left.map { var s = $0; s.kind = .problem("Swaps zones with another box"); return s }
                break
            }
            var s = left.remove(at: i)
            let gone = emptied(s)
            s.losesPhoto = gone.contains { $0.photo != nil }
            now.removeAll { b in (b.id == s.box.id && b.id != 0) || gone.contains { $0.id == b.id } }
            for j in now.indices { now[j].zones.removeAll { s.box.zones.contains($0) } }
            var saved = s.box
            if saved.id == 0 { saved.id = -s.id }
            now.append(saved)
            out.append(s)
        }
        return out + steps.filter { !$0.saves }
    }

    static func metres(_ aLat: Double, _ aLon: Double, _ bLat: Double, _ bLon: Double) -> Double {
        let r = Double.pi / 180, k = 6_371_000.0
        let dy = (bLat - aLat) * r * k, dx = (bLon - aLon) * r * k * cos((aLat + bLat) / 2 * r)
        return (dx * dx + dy * dy).squareRoot()
    }
}
