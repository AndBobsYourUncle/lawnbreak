// swift-tools-version: 6.0
// Lawnbreak's logic with no screens: the module's API and models, the encrypted relay tunnel, this phone's
// key, schedule maths (overlaps, rules, fleet plans) and the Lock Screen card's data and view. Shared by the
// app and the widget; tested with `swift test` (on the Mac).
import PackageDescription

let package = Package(
    name: "LawnbreakKit",
    platforms: [.iOS(.v18), .macOS(.v15), .watchOS(.v11)],
    products: [
        .library(name: "LawnbreakKit", targets: ["LawnbreakKit"]),
        // the app's demo controller: the module's own C++ (firmware/) against its simulated controller
        .library(name: "LawnbreakModule", targets: ["LawnbreakModule"]),
    ],
    targets: [
        // Relay/: the relay's two files, which the app installs on the owner's own Cloudflare account
        // (CloudflareRelay.swift). Kept identical to relay/src by RelayFilesTests.
        .target(name: "LawnbreakKit", resources: [.copy("Relay")], swiftSettings: [.swiftLanguageMode(.v5)]),
        // fw -> ../../../../firmware (a symlink): the same core the Pi and the ESP32 run, plus the simulated
        // controller from its tests, served at 127.0.0.1 (firmware/platform/demo)
        .target(name: "LawnbreakModule",
                sources: ["fw/core", "fw/net/http_server.cpp", "fw/platform/demo/demo.cpp", "fw/third_party/micro-ecc/uECC.c"],
                publicHeadersPath: "fw/platform/demo/include",
                cxxSettings: [.headerSearchPath("fw")]),
        .testTarget(name: "LawnbreakKitTests", dependencies: ["LawnbreakKit"], swiftSettings: [.swiftLanguageMode(.v5)]),
    ],
    cxxLanguageStandard: .cxx17
)
