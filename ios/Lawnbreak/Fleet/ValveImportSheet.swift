import MapKit
import SwiftUI
import UniformTypeIdentifiers
import LawnbreakKit

/// Valve boxes for the whole fleet from a GPS survey's CSV (docs/valve-boxes.md): choose the file, say which controller
/// each name in it is, check what will change, then save it to each controller.
struct ValveImportSheet: View {
    @Environment(FleetStore.self) private var fleet
    @Environment(\.dismiss) private var dismiss
    @State private var file: ValveImport?
    @State private var choosing = false
    @State private var match: [String: String] = [:]          // a name in the file: a controller's id ("" leaves it out)
    @State private var boxes: [String: [ValveBox]] = [:]      // each controller's, as they are now
    @State private var unreachable: Set<String> = []
    @State private var saving = false
    @State private var results: [String]?
    @State private var error: String?

    private var mine: [ControllerStore] { fleet.controllers.filter { $0.may("manager") } }
    private var chosen: [String] { Array(Set(match.values.filter { !$0.isEmpty })).sorted() }

    var body: some View {
        NavigationStack {
            Form {
                if let results { summary(results) } else if let file { preview(file) } else { start }
            }
            .navigationTitle("Import valve boxes")
            .navigationBarTitleDisplayMode(.inline)
            .interactiveDismissDisabled(saving)
            .toolbar {
                if results != nil {
                    ToolbarItem(placement: .confirmationAction) { Button("Done") { dismiss() } }
                } else {
                    ToolbarItem(placement: .cancellationAction) { Button("Cancel") { dismiss() }.disabled(saving) }
                    if file != nil {
                        ToolbarItem(placement: .confirmationAction) {
                            if saving { ProgressView() } else {
                                Button(count == 0 ? "Import" : "Import \(count)") { save() }.fontWeight(.semibold).disabled(count == 0)
                            }
                        }
                    }
                }
            }
        }
        .fileImporter(isPresented: $choosing, allowedContentTypes: [.commaSeparatedText, .tabSeparatedText, .plainText]) { r in
            switch r {
            case .success(let url): read(url)
            case .failure(let e): error = e.localizedDescription
            }
        }
        .alert("That didn't work", isPresented: Binding(get: { error != nil }, set: { if !$0 { error = nil } })) {
            Button("OK", role: .cancel) {}
        } message: { Text(error ?? "") }
        .task(id: chosen) { await load() }
        #if DEBUG
        .task {   // -debugImport /path/to.csv: open it (simulator only)
            if let p = UserDefaults.standard.string(forKey: "debugImport"), file == nil { p == "sample" ? read(csv: Demo.survey) : read(URL(fileURLWithPath: p)) }
            if UserDefaults.standard.bool(forKey: "debugImportSave"), fleet.records.allSatisfy({ $0.id.hasPrefix("sim-") || Demo.contains($0.id) }) {
                try? await Task.sleep(for: .seconds(4))
                save()
            }
        }
        #endif
    }

    // MARK: steps

    private var start: some View {
        Section {
            Button { choosing = true } label: { Label("Choose a CSV", systemImage: "doc.text") }
            if fleet.records.contains(where: { $0.id != Demo.id && Demo.contains($0.id) }) {
                Button { read(csv: Demo.survey) } label: { Label("Use a sample survey", systemImage: "sparkles") }
            }
        } footer: {
            Text("It needs latitude and longitude columns.")
        }
    }

    @ViewBuilder private func preview(_ f: ValveImport) -> some View {
        Section {
            Map {
                ForEach(f.rows) { r in
                    Marker(r.point, systemImage: "wrench.adjustable.fill", coordinate: CLLocationCoordinate2D(latitude: r.lat, longitude: r.lon))
                        .tint((match[r.controller] ?? "").isEmpty ? .gray : Theme.water)
                }
            }
            .mapStyle(.hybrid)
            .frame(height: 240)
            .listRowInsets(EdgeInsets())
        }
        Section("Controllers") {
            ForEach(f.controllers, id: \.self) { name in
                Picker(name.isEmpty ? "All points" : "“\(name)” is", selection: Binding(get: { match[name] ?? "" }, set: { match[name] = $0 })) {
                    Text("Leave out").tag("")
                    ForEach(mine, id: \.id) { c in Text(c.name).tag(c.id) }
                }
            }
        }
        .disabled(saving)
        ForEach(chosen, id: \.self) { id in
            Section(fleet.stores[id]?.name ?? id) {
                if unreachable.contains(id) {
                    Label("Couldn't reach it, so it's left out.", systemImage: "wifi.exclamationmark").foregroundStyle(Theme.alert)
                } else if boxes[id] == nil {
                    HStack { ProgressView(); Text("Checking its boxes…").foregroundStyle(.secondary) }
                } else {
                    ForEach(steps(id).sorted { $0.id < $1.id }) { row($0, in: id) }
                }
            }
            .disabled(saving)
        }
        if !f.skipped.isEmpty {
            Section("Left out") { ForEach(Array(f.skipped.enumerated()), id: \.offset) { Text($1).foregroundStyle(.secondary) } }
        }
    }

    private func row(_ s: ValveImport.Step, in id: String) -> some View {
        HStack {
            VStack(alignment: .leading, spacing: 2) {
                Text([s.box.point, s.box.note].compactMap { $0 }.filter { !$0.isEmpty }.joined(separator: " · "))
                Group {
                    switch s.kind {
                    case .new: Text("New box")
                    case .update(let m): Text(m.map { $0 < 0.02 ? "Updates its box" : "Updates its box, moved \(ValveBox.distance($0))" } ?? "Adds the place to its box")
                    case .same: Text("Already in")
                    case .problem(let why): Text(why).foregroundStyle(Theme.alert)
                    }
                }
                .font(.lbCaption).foregroundStyle(.secondary)
                if s.losesPhoto { Text("Replaces a box that has a photo").font(.lbCaption).foregroundStyle(Theme.alert) }
            }
            Spacer(minLength: 8)
            Menu {
                ForEach(fleet.stores[id]?.status?.zones ?? []) { z in
                    Button(z.name == "Zone \(z.zone)" ? z.name : "\(z.zone) · \(z.name)") { setZone(z.zone, row: s.id) }
                }
            } label: {
                Text(s.box.zones.isEmpty ? "Zone" : (s.box.zones.count == 1 ? "Zone " : "Zones ") + s.box.zones.map(String.init).joined(separator: ", "))
            }
        }
    }

    @ViewBuilder private func summary(_ lines: [String]) -> some View {
        Section { ForEach(Array(lines.enumerated()), id: \.offset) { Text($1) } } footer: {
            Text("They're under Valve boxes on Today.")
        }
    }

    // MARK: work

    private func read(_ url: URL) {
        let scoped = url.startAccessingSecurityScopedResource()
        defer { if scoped { url.stopAccessingSecurityScopedResource() } }
        do {
            let size = try url.resourceValues(forKeys: [.fileSizeKey]).fileSize ?? 0
            guard size < 2_000_000 else { error = "That file is too big to be a list of valves."; return }
            let data = try Data(contentsOf: url)
            read(csv: String(data: data, encoding: .utf8) ?? String(data: data, encoding: .windowsCP1252) ?? "")
        } catch { self.error = error.localizedDescription }
    }

    private func read(csv: String) {
        do {
            let f = try ValveImport(csv: csv)
            match = Dictionary(uniqueKeysWithValues: f.controllers.map { name in
                let same = mine.filter { $0.name.compare(name, options: [.caseInsensitive, .diacriticInsensitive]) == .orderedSame || $0.id == name }
                return (name, same.count == 1 ? same[0].id : "")
            })
            file = f
        } catch { self.error = error.localizedDescription }
    }

    private func load() async {
        await withTaskGroup(of: (String, [ValveBox]?).self) { group in
            for id in chosen where boxes[id] == nil {
                guard let c = fleet.stores[id] else { continue }
                group.addTask { (id, try? await c.routedAPI()?.valves()) }
            }
            for await (id, all) in group {
                if Task.isCancelled { return }
                boxes[id] = all
                if all == nil || fleet.stores[id]?.status == nil { unreachable.insert(id) } else { unreachable.remove(id) }
            }
        }
    }

    private func steps(_ id: String) -> [ValveImport.Step] {
        guard let file, let have = boxes[id], !unreachable.contains(id) else { return [] }
        return ValveImport.plan(file.rows.filter { match[$0.controller] == id }, boxes: have, zones: fleet.stores[id]?.status?.zones.map(\.zone) ?? [])
    }
    private var count: Int { chosen.reduce(0) { $0 + steps($1).filter(\.saves).count } }

    private func setZone(_ zone: Int, row: Int) {
        guard let i = file?.rows.firstIndex(where: { $0.id == row }) else { return }
        file?.rows[i].zones = [zone]
    }

    private func save() {
        let work = chosen.map { ($0, steps($0).filter(\.saves)) }.filter { !$0.1.isEmpty }
        guard !work.isEmpty else { return }
        saving = true
        Task {
            var lines: [String] = []
            for (id, todo) in work {
                guard let c = fleet.stores[id] else { continue }
                var saved = 0, failed: String?
                if let api = await c.routedAPI() {
                    for s in todo {
                        do { _ = try await api.saveValve(s.box); saved += 1 }
                        catch { failed = "\(s.box.point ?? "a point"): \(error.localizedDescription)"; break }
                    }
                } else { failed = "couldn't reach it" }
                lines.append(failed.map { "\(c.name): \(saved) of \(todo.count) saved. Stopped at \($0)" } ?? "\(c.name): \(saved) saved")
            }
            saving = false
            results = lines
        }
    }
}
