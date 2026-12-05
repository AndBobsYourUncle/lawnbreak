import Foundation
import XCTest
@testable import LawnbreakKit

/// The phone's sealing (Seal.swift) against the module's opening (firmware/core/seal.cpp), through the firmware's
/// checker: `make -C firmware build/seal_check` first (skipped without it).
final class SealTests: XCTestCase {
    private var checker: URL {
        URL(fileURLWithPath: #filePath).deletingLastPathComponent().appendingPathComponent("../../../../firmware/build/seal_check").standardizedFileURL
    }
    private func run(_ args: [String]) throws -> (Int32, String) {
        let p = Process()
        p.executableURL = checker
        p.arguments = args
        let out = Pipe()
        p.standardOutput = out
        p.standardError = Pipe()
        try p.run()
        p.waitUntilExit()
        return (p.terminationStatus, String(decoding: out.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self))
    }

    func testSealedOnThePhoneOpensOnTheModule() throws {
        try XCTSkipUnless(FileManager.default.isExecutableFile(atPath: checker.path), "build firmware/build/seal_check first")
        for secret in ["hunter2", "spaces & ünïcødé", String(repeating: "x", count: 63)] {
            let (_, keys) = try run(["keygen"])
            let kp = keys.trimmingCharacters(in: .whitespacesAndNewlines).split(separator: " ").map(String.init)
            let sealed = try Seal.seal(secret, toBox: kp[1])
            let (code, out) = try run(["open", kp[0], kp[1], sealed])
            XCTAssertEqual(code, 0)
            XCTAssertEqual(out.trimmingCharacters(in: .newlines), secret)
        }
    }
}
