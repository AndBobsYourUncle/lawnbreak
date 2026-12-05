import AuthenticationServices
import UIKit

/// Cloudflare's pages in the system sign-in browser (shares Safari's sign-ins; the app can't see inside), closed by
/// the app as soon as the token is copied: it watches the clipboard's change count and asks only what kind of thing
/// was copied (a number, a link), which needs no permission and reads nothing. Sign-in codes are numbers and are
/// ignored. Cloudflare never calls back (it doesn't know us), so closing is the only signal.
@MainActor
final class CloudflareBrowser: NSObject, ASWebAuthenticationPresentationContextProviding {
    enum Closed { case copied, byOwner }

    /// Shows `url`; returns when the owner copies something (if `closeOnCopy`) or closes it.
    static func open(_ url: URL, closeOnCopy: Bool) async -> Closed {
        let b = CloudflareBrowser()
        return await b.run(url, closeOnCopy: closeOnCopy)
    }

    private var session: ASWebAuthenticationSession?

    private func run(_ url: URL, closeOnCopy: Bool) async -> Closed {
        var seen = UIPasteboard.general.changeCount
        var copied = false
        await withCheckedContinuation { (cont: CheckedContinuation<Void, Never>) in
            // closed by the owner: the completion handler runs. Cancelled by us: it doesn't, so we finish ourselves.
            var finished = false
            let done = { if !finished { finished = true; cont.resume() } }
            let s = ASWebAuthenticationSession(url: url, callback: .customScheme("lawnbreak-cf")) { _, _ in
                Task { @MainActor in done() }
            }
            s.presentationContextProvider = self
            s.prefersEphemeralWebBrowserSession = false   // Safari's cookies: already signed in to Cloudflare or Google
            session = s
            s.start()
            guard closeOnCopy else { return }
            Task { @MainActor [weak self] in
                while !finished, let self, let s = self.session {
                    try? await Task.sleep(for: .milliseconds(400))
                    let now = UIPasteboard.general.changeCount
                    guard now != seen else { continue }
                    seen = now
                    guard UIPasteboard.general.hasStrings else { continue }
                    // what kind of thing it is, without reading it (no paste prompt): a sign-in code is a number,
                    // a link is a URL, an email is an email; a Cloudflare token is none of them. (The owner's first try closed on their 2FA code.)
                    let kinds = (try? await UIPasteboard.general.detectedPatterns(for: [\UIPasteboard.DetectedValues.number, \.probableWebURL, \.emailAddresses])) ?? []
                    if !kinds.isEmpty { continue }
                    do {
                        copied = true
                        s.cancel()
                        done()
                        return
                    }
                }
            }
        }
        session = nil
        return copied ? .copied : .byOwner
    }

    nonisolated func presentationAnchor(for session: ASWebAuthenticationSession) -> ASPresentationAnchor {
        MainActor.assumeIsolated {
            UIApplication.shared.connectedScenes.compactMap { $0 as? UIWindowScene }.flatMap(\.windows).first { $0.isKeyWindow } ?? ASPresentationAnchor()
        }
    }
}
