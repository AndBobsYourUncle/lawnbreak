import CoreLocation
import SwiftUI
import LawnbreakKit

/// One location fix, then stop.
@MainActor
final class OneShotLocation: NSObject, CLLocationManagerDelegate {
    private let m = CLLocationManager()
    private var cont: CheckedContinuation<CLLocation?, Never>?
    /// Roughly here: enough for the weather.
    func get() async -> CLLocationCoordinate2D? { await fix(accuracy: kCLLocationAccuracyKilometer)?.coordinate }
    func fix(accuracy: CLLocationAccuracy) async -> CLLocation? {
        m.desiredAccuracy = accuracy
        m.delegate = self
        return await withCheckedContinuation { c in
            cont = c
            if m.authorizationStatus == .notDetermined { m.requestWhenInUseAuthorization() } else { m.requestLocation() }
        }
    }
    nonisolated func locationManagerDidChangeAuthorization(_ manager: CLLocationManager) {
        Task { @MainActor in
            switch manager.authorizationStatus {
            case .authorizedWhenInUse, .authorizedAlways: manager.requestLocation()
            case .denied, .restricted: self.finish(nil)
            default: break
            }
        }
    }
    nonisolated func locationManager(_ manager: CLLocationManager, didUpdateLocations locations: [CLLocation]) {
        let c = locations.last
        Task { @MainActor in self.finish(c) }
    }
    nonisolated func locationManager(_ manager: CLLocationManager, didFailWithError error: Error) {
        Task { @MainActor in self.finish(nil) }
    }
    private func finish(_ c: CLLocation?) {
        cont?.resume(returning: c)
        cont = nil
    }
}
