# Lawnbreak (iOS)

The SwiftUI app for the Lawnbreak module (`firmware/`, API in `docs/api.md`). It finds modules over Bonjour (`_lawnbreak._tcp`), or reaches them through a relay (`docs/relay.md`). It keeps each controller's live status open, and covers:
- **Today:** watering, zones, the walk test, history.
- **Programs:** run order, pause, overlaps, local rules.
- **Fleet:** many controllers, fleet programs.
- **Settings:** access and sharing, remote access, weather skip, alerts, the Lock Screen card.
- **Siri, Shortcuts and widgets:** what's watering, water a zone, stop, run a program, rain delay (`App/Shortcuts.swift`, `LawnbreakKit/Intents.swift`); Home Screen and Lock Screen widgets drawn from a snapshot the app keeps in the app group (`Stores/Snapshots.swift`, `Widgets/HomeWidgets.swift`).

iOS 18 or later.

## Layout

```
ios/
  Lawnbreak.xcodeproj
  Lawnbreak/            the app (a synchronized folder: any file added here is in the app)
    App/                LawnbreakApp, RootView, AppDelegate
    Stores/             ControllerStore (+Commands, +Programs, +Rules), FleetStore: the observable state screens read
    Design/             Theme, the mark, shared components
    Today/  History/  Programs/  Fleet/  Settings/  Alerts/
    Resources/          assets, fonts, strings
  Widgets/              the widget extension: the Lock Screen / Dynamic Island card, the Home Screen widgets
  LawnbreakKit/         a local Swift package with everything that has no screens: the module's API and models,
                        the relay tunnel, this phone's key, schedule maths (overlaps, rules, fleet plans), and the
                        Lock Screen card's data and view. Used by the app and the widget.
  Config/               Info.plist, entitlements
```

Screens read shared observable stores (`FleetStore`, one `ControllerStore` per controller) rather than having a view model each. Logic that can be tested without a screen lives in `LawnbreakKit`.

## Build, run, test

- **Run:** open `Lawnbreak.xcodeproj`, pick your iPhone, Run. Set your own team under Signing & Capabilities for each target, and change the bundle ids if Xcode asks (they must be unique to your team). The app name is **Lawnbreak** and the bundle id is `com.lawnbreak.app`.
- **Command-line build (simulator, no signing):** `xcodebuild -project Lawnbreak.xcodeproj -scheme Lawnbreak -destination 'generic/platform=iOS Simulator' build`
- **Tests:** `cd LawnbreakKit && DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer swift test`. It runs on the Mac, using Swift Testing, and needs Xcode's toolchain (this Mac's default is the bare command-line tools).
- **Simulated controllers:** `tools/sim-fleet.sh` starts five. Run the app with `-debugSimOnly YES` so it only ever talks to them. The other `-debug…` launch arguments, which open a given screen for screenshots, are sim-only too.
- **Config:** `Config/Info.plist` holds the Bonjour service type, the local-network HTTP allowance, the fonts, the invite URL scheme and the CloudKit API token for alerts (`docs/alerts.md`). The rest of the Info.plist is generated from build settings.
