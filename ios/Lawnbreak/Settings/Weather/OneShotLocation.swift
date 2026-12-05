import CoreLocation
import SwiftUI
import LawnbreakKit

/// One location fix, then stop.
@MainActor
final class OneShotLocation: NSObject, CLLocationManagerDelegate {
    private let m = CLLocationManager()
    private var cont: CheckedContinuation<CLLocationCoordinate2D?, Never>?
    func get() async -> CLLocationCoordinate2D? {
        m.delegate = self
        m.desiredAccuracy = kCLLocationAccuracyKilometer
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
        let c = locations.last?.coordinate
        Task { @MainActor in self.finish(c) }
    }
    nonisolated func locationManager(_ manager: CLLocationManager, didFailWithError error: Error) {
        Task { @MainActor in self.finish(nil) }
    }
    private func finish(_ c: CLLocationCoordinate2D?) {
        cont?.resume(returning: c)
        cont = nil
    }
}
