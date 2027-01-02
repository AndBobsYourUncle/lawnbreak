import SwiftUI
import LawnbreakKit

/// Every controller at a glance, grouped by site, with bulk actions across any selection.
struct FleetView: View {
    @Environment(FleetStore.self) private var fleet
    /// Opens one controller (switches to its Today screen).
    let open: (String) -> Void
    @State private var bulk = false
    @State private var adding = UserDefaults.standard.bool(forKey: "debugAdding")
    @State private var importing = false
    @State private var mapping = false
    // -debugFleetProgram Lawn opens that fleet program (screenshots)
    @State private var path: [String] = []

    var body: some View {
        NavigationStack(path: $path) {
            ScrollView {
                VStack(alignment: .leading, spacing: 14) {
                    FleetHero()
                    if fleet.records.contains(where: { Demo.contains($0.id) }) { DemoCard() }
                    if !fleet.found.isEmpty { FoundCard() }
                    NearbyCard()
                    if !fleet.records.isEmpty { FleetProgramsSection() }
                    if fleet.records.isEmpty {
                        Card {
                            HStack(spacing: 12) {
                                SearchingMark()
                                Text("Looking for Lawnbreak controllers on this network…")
                            }
                        }
                    }
                    ForEach(fleet.sites, id: \.name) { site in
                        SectionTitle(text: site.name.isEmpty ? (fleet.sites.count == 1 ? "Controllers" : "No site") : site.name)
                        VStack(spacing: 10) {
                            ForEach(site.controllers, id: \.id) { c in
                                Button { open(c.id) } label: { ControllerRow(controller: c) }
                                    .buttonStyle(.plain)
                                    .contextMenu {
                                        Button("Stop watering", systemImage: "stop.fill") {
                                            Task { _ = await fleet.run(.stop, on: [c.id]) }
                                        }
                                        Button("Rain delay 1 day", systemImage: "cloud.rain") {
                                            Task { _ = await fleet.run(.rainDelay(days: 1), on: [c.id]) }
                                        }
                                    }
                            }
                        }
                    }
                    if !fleet.records.isEmpty {
                        SectionTitle(text: "Map")
                        Button { mapping = true } label: {
                            Card(padding: 14) {
                                HStack(spacing: 12) {
                                    Image(systemName: "map").font(.title2).foregroundStyle(Theme.sproutText).frame(width: 34)
                                    VStack(alignment: .leading, spacing: 2) {
                                        Text("Every property").font(.lbCardTitle)
                                        Text("Controllers and valve boxes.").font(.lbCaption).foregroundStyle(.secondary)
                                    }
                                    Spacer(minLength: 0)
                                    Image(systemName: "chevron.right").font(.footnote.weight(.semibold)).foregroundStyle(.tertiary)
                                }
                            }
                        }
                        .buttonStyle(.plain)
                    }
                    if fleet.controllers.contains(where: { $0.may("manager") }) {
                        Button { importing = true } label: {
                            Card(padding: 14) {
                                HStack(spacing: 12) {
                                    Image(systemName: "mappin.and.ellipse").font(.title2).foregroundStyle(Theme.sproutText).frame(width: 34)
                                    VStack(alignment: .leading, spacing: 2) {
                                        Text("Import from a survey").font(.lbCardTitle)
                                        Text("GPS points in a CSV, for any controller.").font(.lbCaption).foregroundStyle(.secondary)
                                    }
                                    Spacer(minLength: 0)
                                    Image(systemName: "chevron.right").font(.footnote.weight(.semibold)).foregroundStyle(.tertiary)
                                }
                            }
                        }
                        .buttonStyle(.plain)
                    }
                }
                .padding(.horizontal)
                .padding(.bottom, 24)
            }
            .background(Color(.systemGroupedBackground))
            .navigationTitle("Fleet")
            .navigationDestination(for: String.self) { tag in FleetProgramView(tag: tag) }
            .navigationDestination(isPresented: $mapping) { FleetMapView(open: open) }
            .task {
                #if DEBUG
                if UserDefaults.standard.string(forKey: "debugImport") != nil { try? await Task.sleep(for: .seconds(4)); importing = true }
                if UserDefaults.standard.bool(forKey: "debugRemoveDemo") { try? await Task.sleep(for: .seconds(8)); Demo.remove(from: fleet) }   // what Remove demo does
                if UserDefaults.standard.bool(forKey: "debugFleetMap") { try? await Task.sleep(for: .seconds(3)); mapping = true }   // screenshots
                #endif
                if let t = UserDefaults.standard.string(forKey: "debugFleetProgram"), path.isEmpty {
                    try? await Task.sleep(for: .seconds(2))
                    path = [t]
                }
            }
            .toolbar {
                ToolbarItem(placement: .topBarLeading) {
                    Button { adding = true } label: { Label("Add controller", systemImage: "plus") }
                }
                ToolbarItem(placement: .topBarTrailing) {
                    Button { bulk = true } label: { Label("Bulk actions", systemImage: "square.stack.3d.up.fill") }
                        .disabled(fleet.records.isEmpty)
                }
            }
            .sheet(isPresented: $importing) { ValveImportSheet() }
            .sheet(isPresented: $bulk) { BulkSheet() }
            .sheet(isPresented: $adding) { AddControllerSheet() }
        }
    }
}

/// While the demo is in the fleet: says so, and takes it away.
struct DemoCard: View {
    @Environment(FleetStore.self) private var fleet
    @State private var confirming = false
    var body: some View {
        Card(padding: 14) {
            HStack(spacing: 12) {
                Image(systemName: "theatermasks").font(.title2).foregroundStyle(Theme.sproutText).frame(width: 34)
                VStack(alignment: .leading, spacing: 2) {
                    Text("Demo").font(.lbCardTitle)
                    Text("Made-up controllers.").font(.lbCaption).foregroundStyle(.secondary)
                }
                Spacer(minLength: 0)
                Button("Remove demo", role: .destructive) { confirming = true }
                    .font(.lbStrong).foregroundStyle(Theme.alert).buttonStyle(.plain)
            }
        }
        .confirmationDialog("Remove the demo?", isPresented: $confirming, titleVisibility: .visible) {
            Button("Remove demo", role: .destructive) { Demo.remove(from: fleet) }
        } message: {
            Text("Changes you made in it are forgotten.")
        }
    }
}
