import Foundation
import Testing
@testable import LawnbreakKit

@Suite struct ValveImportTests {
    let sample = """
    point_id,latitude,longitude,controller_id,zone,description
    V001,27.000100,-82.000100,A,4,Front lawn valve
    V002,27.000200,-82.000200,B,4,Rear lawn valve
    """
    func rows(_ body: String) throws -> [ValveImport.Row] { try ValveImport(csv: "point_id,lat,lon,zone,notes\n" + body).rows }
    func box(_ id: Int, _ zones: [Int], point: String? = nil, note: String = "", photo: Int? = nil) -> ValveBox {
        var b = ValveBox(id: id, zones: zones, lat: 27, lon: -82, accuracy_m: 4, source: point == nil ? "phone" : "survey", point: point, note: note, at: 1)
        b.photo = photo
        return b
    }

    @Test func twoControllersBothWithZone4() throws {
        let f = try ValveImport(csv: sample)
        #expect(f.controllers == ["A", "B"] && f.skipped.isEmpty)
        #expect(f.rows.map(\.point) == ["V001", "V002"] && f.rows.map(\.zones) == [[4], [4]])
        #expect(f.rows[0].lat == 27.0001 && f.rows[0].lon == -82.0001 && f.rows[0].note == "Front lawn valve")
        let a = ValveImport.plan(f.rows.filter { $0.controller == "A" }, boxes: [], zones: [1, 2, 3, 4])
        #expect(a.count == 1 && a[0].kind == .new && a[0].box.source == "survey" && a[0].box.point == "V001")
    }

    @Test func otherWaysToWriteIt() throws {
        let f = try ValveImport(csv: "\u{FEFF}Name;Easting;Northing;Longitude;Latitude;Lateral RMS;Description\r\n\"P;1\";1;2;-82.5;27.5;0.014;\"By the \"\"old\"\" gate\nthen left\"\r\n\r\nP2;1;2;;;0.01;x\r\n")
        #expect(f.rows.count == 1 && f.rows[0].point == "P;1" && f.rows[0].lat == 27.5 && f.rows[0].accuracy_m == 0.014)
        #expect(f.rows[0].note == "By the \"old\" gate then left" && f.rows[0].zones.isEmpty)
        #expect(f.skipped == ["P2: no usable latitude and longitude"])
        #expect(ValveImport.zones("Zone 4") == [4] && ValveImport.zones("5; 4") == [4, 5] && ValveImport.zones("4-6").isEmpty && ValveImport.zones("front").isEmpty)
        let ft = try ValveImport(csv: "lat,lon,accuracy_ft\n27,-82,1")
        #expect(ft.rows[0].accuracy_m == 0.3048 && ft.controllers == [""])
    }

    @Test func filesItCantRead() {
        #expect(throws: ValveImport.Failure(message: "This file has northing and easting. Export it with latitude and longitude (WGS84).")) {
            try ValveImport(csv: "Point,Easting,Northing,Elevation\nV1,500000,4000000,10")
        }
        #expect(throws: ValveImport.Failure.self) { try ValveImport(csv: "") }
        #expect(throws: ValveImport.Failure.self) { try ValveImport(csv: "a,b\n1,2") }
        #expect(throws: ValveImport.Failure.self) { try ValveImport(csv: "lat,lon\n4000000,500000") }
    }

    @Test func oneBoxOnSeveralLines() throws {
        let f = try rows("V1,27,-82,4,\nV1,27,-82,5,\nV2,27,-82,6,\nV2,28,-82,7,")
        #expect(f.map(\.zones) == [[4, 5], [6]])
    }

    @Test func importingAgain() throws {
        let r = try rows("V1,27.0001,-82,4,Front")
        var saved = ValveImport.plan(r, boxes: [], zones: [4, 5])[0].box
        saved.id = 9
        #expect(ValveImport.plan(r, boxes: [saved], zones: [4, 5])[0].kind == .same)
        // a zone, a note and a photo added in the app stay when the point is surveyed again
        saved.zones = [4, 5]; saved.note = "3 ft left of the hose bib"; saved.photo = 7
        let again = ValveImport.plan(try rows("V1,27.0002,-82,4,Front"), boxes: [saved], zones: [4, 5])[0]
        #expect(again.box.id == 9 && again.box.zones == [4, 5] && again.box.note == "3 ft left of the hose bib" && again.box.lat == 27.0002)
        if case .update(let m?) = again.kind { #expect(abs(m - 11.1) < 0.1) } else { Issue.record("not an update") }
    }

    @Test func aBoxMarkedFromAPhone() throws {
        let boxes = [box(3, [4, 5], note: "By the gate", photo: 1)]
        let one = ValveImport.plan(try rows("V1,27,-82,4,Front"), boxes: boxes, zones: [4, 5])
        #expect(one.count == 1 && one[0].box.id == 3 && one[0].box.zones == [4, 5] && one[0].box.point == "V1" && !one[0].losesPhoto)
        // surveyed as two boxes: the first keeps it, the second is new
        let two = ValveImport.plan(try rows("V1,27,-82,4,\nV2,27.1,-82,5,"), boxes: boxes, zones: [4, 5])
        #expect(two.map(\.box.id) == [3, 0] && two.map(\.box.zones) == [[4], [5]])
        // another survey point's box isn't taken over by its zone, and the photo it would lose is flagged
        let other = ValveImport.plan(try rows("V2,27,-82,4,"), boxes: [box(3, [4], point: "V1", photo: 1)], zones: [4])
        #expect(other[0].kind == .new && other[0].losesPhoto)
    }

    @Test func problems() throws {
        let p = ValveImport.plan(try rows("V1,27,-82,4,\nV2,27,-82,4,\nV3,27,-82,9,\nV4,27,-82,,\nV5,27,-82,5,"), boxes: [], zones: [4, 5])
        let by = Dictionary(uniqueKeysWithValues: p.map { ($0.box.point!, $0.kind) })
        #expect(by["V1"] == .problem("Zone 4 is on two points") && by["V2"] == .problem("Zone 4 is on two points"))
        #expect(by["V3"] == .problem("No zone 9 on this controller") && by["V4"] == .problem("Choose its zone") && by["V5"] == .new)
    }

    @Test func aSafeOrder() throws {
        let boxes = [box(1, [4], point: "V1", photo: 1), box(2, [5], point: "V2", photo: 2)]
        // V1 takes zone 5, so V2 has to move to 6 first
        let chain = ValveImport.plan(try rows("V1,27,-82,5,\nV2,27,-82,6,"), boxes: boxes, zones: [4, 5, 6])
        #expect(chain.map(\.box.id) == [2, 1] && chain.allSatisfy { $0.saves && !$0.losesPhoto })
        let swap = ValveImport.plan(try rows("V1,27,-82,5,\nV2,27,-82,4,"), boxes: boxes, zones: [4, 5])
        #expect(swap.count == 2 && swap.allSatisfy { $0.kind == .problem("Swaps zones with another box") })
    }
}
