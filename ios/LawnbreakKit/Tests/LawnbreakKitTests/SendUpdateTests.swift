import Foundation
import Network
import Testing
@testable import LawnbreakKit

/// A stand-in module: takes up to `limit` bytes of a request, then hangs up or answers.
private final class FakeModule: @unchecked Sendable {
    let listener: NWListener
    private let limit: Int, reply: String?
    private var got = 0
    init(limit: Int, reply: String?) throws {
        self.limit = limit; self.reply = reply
        let p = NWParameters.tcp
        p.requiredLocalEndpoint = .hostPort(host: "127.0.0.1", port: .any)
        listener = try NWListener(using: p)
    }
    func start() async -> URL {
        listener.newConnectionHandler = { [self] c in c.start(queue: .global()); read(c) }
        await withCheckedContinuation { (k: CheckedContinuation<Void, Never>) in
            listener.stateUpdateHandler = { if case .ready = $0 { k.resume() } }
            listener.start(queue: .global())
        }
        return URL(string: "http://127.0.0.1:\(listener.port!.rawValue)")!
    }
    private func read(_ c: NWConnection) {
        c.receive(minimumIncompleteLength: 1, maximumLength: 65536) { [self] d, _, _, err in
            got += d?.count ?? 0
            if err != nil { return }
            guard got >= limit else { return read(c) }
            guard let reply else { return c.forceCancel() }
            let r = "HTTP/1.1 200 OK\r\nContent-Length: \(reply.utf8.count)\r\nConnection: close\r\n\r\n\(reply)"
            c.send(content: Data(r.utf8), completion: .contentProcessed { _ in c.cancel() })
        }
    }
}

private final class Seen: @unchecked Sendable {
    private let lock = NSLock(); private var v: [Int] = []
    func add(_ p: Int) { lock.withLock { v.append(p) } }
    var all: [Int] { lock.withLock { v } }
}

@Suite struct SendUpdateTests {
    let image = Data(count: 8_000_000)

    @Test func hangingUpPartwayIsNotARestart() async throws {
        let m = try FakeModule(limit: 300_000, reply: nil); let url = await m.start(); defer { m.listener.cancel() }
        do { _ = try await ModuleAPI(base: url).update(image: image); Issue.record("should have failed") }
        catch ModuleError.sendStopped(let percent, _) { #expect(percent < 100) }
    }

    @Test func takingItAllWithoutAnsweringMayBeARestart() async throws {
        let m = try FakeModule(limit: image.count, reply: nil); let url = await m.start(); defer { m.listener.cancel() }
        do { _ = try await ModuleAPI(base: url).update(image: image); Issue.record("should have failed") }
        catch ModuleError.noReply {}
    }

    @Test func progressRisesToAHundred() async throws {
        let m = try FakeModule(limit: image.count, reply: #"{"version":"9.9.9"}"#); let url = await m.start(); defer { m.listener.cancel() }
        let seen = Seen()
        let v = try await ModuleAPI(base: url).update(image: image) { seen.add($0) }
        #expect(v == "9.9.9"); #expect(seen.all.last == 100); #expect(seen.all == seen.all.sorted())
    }
}
