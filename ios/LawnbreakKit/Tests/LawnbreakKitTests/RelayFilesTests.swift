import Foundation
import Testing
@testable import LawnbreakKit

/// The relay the app installs on Cloudflare must be the one in relay/src (copy it over after changing the relay).
@Suite struct RelayFilesTests {
    @Test func sameAsRelaySource() throws {
        let src = URL(fileURLWithPath: #filePath).deletingLastPathComponent().appendingPathComponent("../../../../relay/src")
        for name in ["worker.js", "protocol.js"] {
            let bundled = try #require(CloudflareRelay.file(name), "\(name) bundled")
            let original = try String(contentsOf: src.appendingPathComponent(name), encoding: .utf8)
            #expect(bundled == original, "\(name) differs from relay/src: cp relay/src/\(name) ios/LawnbreakKit/Sources/LawnbreakKit/Relay/")
        }
    }
}
