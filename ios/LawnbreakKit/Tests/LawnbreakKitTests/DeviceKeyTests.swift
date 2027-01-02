import Security
import Testing
@testable import LawnbreakKit

@Suite struct DeviceKeyTests {
    @Test func onlyAnAbsentKeyIsReplaced() {
        #expect(DeviceKey.isMissing(shared: nil, anywhere: errSecItemNotFound))
        #expect(DeviceKey.isMissing(shared: errSecItemNotFound, anywhere: errSecItemNotFound))
        #expect(DeviceKey.isMissing(shared: errSecMissingEntitlement, anywhere: errSecItemNotFound))
        // locked since a restart, or "Deny" on a Mac: it's there, just not readable now
        #expect(!DeviceKey.isMissing(shared: errSecInteractionNotAllowed, anywhere: errSecItemNotFound))
        #expect(!DeviceKey.isMissing(shared: errSecItemNotFound, anywhere: errSecInteractionNotAllowed))
        #expect(!DeviceKey.isMissing(shared: nil, anywhere: errSecAuthFailed))
        #expect(!DeviceKey.isMissing(shared: nil, anywhere: errSecUserCanceled))
    }

    @Test func theKeyStaysTheSame() {
        #expect(DeviceKey.publicKeyHex.count == 128)
        #expect(DeviceKey.publicKeyHex == DeviceKey.publicKeyHex)
    }
}
