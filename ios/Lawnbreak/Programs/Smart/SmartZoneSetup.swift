import SwiftUI
import LawnbreakKit

/// Adding a lawn or bed to smart watering, for someone who knows nothing about lawns: what it is, which
/// zones water it (the zones already tagged that kind are suggested), a few plain questions about it once (each
/// with a "not sure" way out), then what each zone's sprinklers look like, with typical rates so no cup test is
/// needed to start. On the module it's one group: its zones share grass, soil and what's learned, and water together;
/// sprinklers and sun stay per zone. Zones with no kind yet get this one (Today → Edit zones, Keep dry).
///
/// From Today it only makes the group (`watering` false): what it is, its zones, its grass. Smart watering asks the
/// rest when it's turned on for that group (`finishing`).
struct SmartZoneSetup: View {
    let controller: ControllerStore
    /// Zones in no lawn or bed yet: the ones this one can take.
    let free: [Int]
    /// Names already used, so a second lawn gets its own.
    let taken: [String]
    @Binding var state: SmartState?
    /// Saved: its name (the program adds it to its lawns).
    var added: (String) -> Void
    /// False: just the group, with nothing about its watering.
    let watering: Bool
    @Environment(\.dismiss) private var dismiss

    init(controller: ControllerStore, free: [Int], taken: [String], state: Binding<SmartState?>, watering: Bool = true,
         finishing: ZoneGroup? = nil, added: @escaping (String) -> Void = { _ in }) {
        self.controller = controller
        self.free = free
        self.taken = taken
        self._state = state
        self.watering = watering
        self.added = added
        if let g = finishing {   // a group made earlier: only its sun, soil and sprinklers are left to ask
            _step = State(initialValue: .sun)
            _name = State(initialValue: g.name)
            _plant = State(initialValue: g.lead.plant)
            _chosen = State(initialValue: g.zones.map(\.zone))
        }
    }

    private enum Step: Equatable { case what, zones, grass, winter, sun, soil, slope, heads(Int), measured(Int), done }
    @State private var step: Step = .what
    @State private var kind = ""          // ZoneKind raw value for the zones' tag ("" = leave their kind alone)
    @State private var picked: Set<Int> = []
    @State private var name = ""
    @State private var plant = "cool_grass"
    @State private var sun = "full"
    @State private var soil = "loam"
    @State private var slope = 0
    @State private var takesSlope = false   // its firmware knows slopes (0.1.5)
    @State private var measuringSlope = false
    @State private var sprinklers: [Int: (heads: String, rate: Double)] = [:]
    @State private var measured = ""
    @State private var askRate: Double?
    @State private var saving = false
    @State private var error: String?

    /// The zones it waters, fixed at Next: saving takes them out of `free`, which would empty this mid-step.
    @State private var chosen: [Int]?
    private var members: [Int] { chosen ?? free.filter { picked.contains($0) } }
    private var cleanName: String { name.trimmingCharacters(in: .whitespaces) }
    private var nameTaken: Bool { taken.contains { $0.caseInsensitiveCompare(cleanName) == .orderedSame } }
    private func zoneName(_ z: Int) -> String { controller.status?.zones.first { $0.zone == z }?.name ?? "Zone \(z)" }
    private func zoneKind(_ z: Int) -> String { controller.status?.zones.first { $0.zone == z }?.kind ?? "" }
    private var it: String { cleanName.isEmpty ? "it" : cleanName }

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 16) {
                    content
                    if saving { ProgressView() }
                    if let error { Text(error).foregroundStyle(Theme.alert).font(.lbCaption) }
                }
                .padding()
            }
            .navigationTitle(cleanName.isEmpty || step == .what ? (watering ? "Add a lawn or bed" : "New group") : cleanName)
            .navigationBarTitleDisplayMode(.inline)
            .task { takesSlope = (try? await controller.api?.info())?.supports("slope") == true }
            .sheet(isPresented: $measuringSlope) {
                MeasureSlope(name: cleanName) { slope = $0; step = .heads(0) }
            }
            #if DEBUG
            .task {   // -debugGroupZones "1,2": answers for a lawn of those zones (simulator)
                let z = (UserDefaults.standard.string(forKey: "debugGroupZones") ?? "").split(separator: ",").compactMap { Int($0) }
                if step == .sun, UserDefaults.standard.bool(forKey: "debugGroupRest"), controller.id.hasPrefix("sim-") {   // the rest, for smart watering
                    try? await Task.sleep(for: .seconds(4))
                    (sun, soil) = ("full", "sand")
                    if UserDefaults.standard.bool(forKey: "debugSlope") { step = .slope; return }
                    for i in members.indices { pick(i, "rotor", 0.5) }
                }
                guard !z.isEmpty, controller.id.hasPrefix("sim-"), step == .what else { return }
                begin("lawn", "cool_grass", "Back lawn")
                picked = Set(z)
                try? await Task.sleep(for: .seconds(4))
                chosen = members
                step = .grass
                try? await Task.sleep(for: .seconds(4))
                planted("tall_fescue")
            }
            #endif
            .toolbar {
                if step != .done { ToolbarItem(placement: .cancellationAction) { Button("Cancel") { dismiss() } } }
            }
        }
    }

    @ViewBuilder private var content: some View {
        switch step {
        case .what:
            question("What does it water?", "Pick what covers most of it.")
            choice("Lawn", "Grass you mow", "leaf.fill") { begin("lawn", "cool_grass", "Lawn") }
            choice("Flower beds and shrubs", "Bushes, flowers, ground cover", "camera.macro") { begin("beds", "shrubs", "Flower beds") }
            choice("Trees", "Mostly trees", "tree.fill") { begin("trees", "trees", "Trees") }
            choice("Vegetable garden", "Veggies and herbs", "carrot.fill") { begin("", "vegetables", "Vegetable garden") }
            choice("Desert or native plants", "Cactus, succulents, natives that need little water", "sun.dust.fill") { begin("beds", "natives", "Native plants") }
        case .zones:
            question("Which zones water it?", watering ? "Two quite different parts? Make them separate lawns, so each one learns on its own." : "Two quite different parts? Make them separate groups.")
            ForEach(free, id: \.self) { z in
                Toggle(isOn: Binding(get: { picked.contains(z) }, set: { on in
                    if on { picked.insert(z) } else { picked.remove(z) }
                })) {
                    VStack(alignment: .leading, spacing: 2) {
                        Text(zoneName(z))
                        if !zoneKind(z).isEmpty {
                            Label(ZoneKind.title(zoneKind(z)), systemImage: ZoneKind.symbol(zoneKind(z))).font(.lbCaption).foregroundStyle(.secondary)
                        }
                    }
                }
                .padding(12)
                .background(RoundedRectangle(cornerRadius: 12).fill(Color(.secondarySystemBackground)))
            }
            VStack(alignment: .leading, spacing: 4) {
                Text("Name").font(.lbCaption).foregroundStyle(.secondary)
                TextField("For example Front lawn", text: $name).textFieldStyle(.roundedBorder)
                if nameTaken { Text("Already taken. Try Front lawn or Back lawn.").font(.lbCaption).foregroundStyle(Theme.sun) }
            }
            Button(watering || kind == "lawn" ? "Next" : "Save") {
                chosen = free.filter { picked.contains($0) }
                if kind == "lawn" { step = .grass } else { planted(plant) }
            }
                .sproutButton()
                .disabled(saving || members.isEmpty || cleanName.isEmpty || nameTaken)
        case .grass:
            question("What kind of grass?", "Not sure is fine.")
            choice("Tall fescue", "Coarse, dark green blades. Stays green through summer heat. Very common in the West.", "leaf") { planted("tall_fescue") }
            choice("Kentucky bluegrass", "Soft, fine, blue-green blades that spread. Thirsty in summer.", "leaf") { planted("kentucky_bluegrass") }
            choice("Perennial ryegrass", "Fine, shiny blades. Often part of a seed mix.", "leaf") { planted("perennial_ryegrass") }
            choice("Bermuda", "Fine blades on runners. Turns tan in winter.", "leaf") { planted("bermuda") }
            choice("St. Augustine", "Wide, flat blades in a thick carpet.", "leaf") { planted("st_augustine") }
            choice("Zoysia", "Dense and a bit stiff. Turns tan in winter.", "leaf") { planted("zoysia") }
            choice("Buffalograss", "Low, soft, gray-green. Needs little water.", "leaf") { planted("buffalograss") }
            choice("Not sure", "One easier question instead.", "questionmark.circle") { step = .winter }
        case .winter:
            question("Does it stay green all winter?", "That's the big difference between the two families of grass.")
            choice("Yes, it stays green", "A cool-season grass, like fescue or bluegrass.", "snowflake") { planted("cool_grass") }
            choice("No, it goes brown or tan", "A warm-season grass, like Bermuda or zoysia.", "sun.max") { planted("warm_grass") }
            choice("Not sure", "Starts as cool-season grass. You can change it later.", "questionmark.circle") { planted("cool_grass") }
        case .sun:
            question("How much sun does \(it) get?", members.count > 1 ? "On a summer day. You can change a single zone later." : "On a summer day.")
            choice("Full sun", "Sun most of the day.", "sun.max.fill") { sun = "full"; step = .soil }
            choice("Part shade", "Sun about half the day.", "cloud.sun.fill") { sun = "part"; step = .soil }
            choice("Mostly shade", "Under trees or beside the house most of the day.", "cloud.fill") { sun = "shade"; step = .soil }
        case .soil:
            question("What's the soil like?", "Squeeze some damp soil from a few inches down.")
            DisclosureGroup("How to check") {
                VStack(alignment: .leading, spacing: 8) {
                    howTo(1, "Push a trowel or long screwdriver 3 to 6 inches into the ground and pry up a small plug. The day after watering is easiest. Press the grass back down after; it recovers.")
                    howTo(2, "Take a walnut-sized lump, pick out roots and pebbles, and add a few drops of water until it's like damp putty.")
                    howTo(3, "Squeeze it into a ball. Falls apart and feels gritty: sandy. Holds, but crumbles when poked: loam. Holds firm and feels sticky: go on to 4.")
                    howTo(4, "Push it out between thumb and finger into a flat ribbon. Breaks before an inch: loam. Longer than an inch and sticky: clay.")
                    Text("Try two or three spots. Puddles or runoff soon after watering also point to clay; drying out within a day points to sand. If you pick wrong, it corrects itself from how it looks.")
                        .font(.lbCaption).foregroundStyle(.secondary)
                }
                .padding(.top, 6)
            }
            .padding(12)
            .background(RoundedRectangle(cornerRadius: 12).fill(Color(.secondarySystemBackground)))
            choice("Gritty, falls apart", "Sandy soil: water drains through fast.", "circle.grid.3x3") { soil = "sand"; soilDone() }
            choice("Holds its shape, crumbles when poked", "Loam: the in-between most yards have.", "square.grid.3x3.fill") { soil = "loam"; soilDone() }
            choice("Sticky, makes a ribbon", "Clay: holds lots of water, soaks it up slowly.", "rectangle.fill") { soil = "clay"; soilDone() }
            choice("Not sure", "Starts as loam, and adjusts from how it looks.", "questionmark.circle") { soil = "loam"; soilDone() }
        case .slope:
            question("How steep is \(it)?", members.count > 1 ? "The steepest good-sized part. You can change a single zone later." : "The steepest good-sized part.")
            choice("Measure it", "With this phone and a straight board.", "level") { measuringSlope = true }
            ForEach(Slope.steps, id: \.percent) { s in
                choice(s.name, s.detail, s.icon) { slope = s.percent; step = .heads(0) }
            }
        case .heads(let i):
            question("What do \(zoneName(members[i]))'s sprinklers look like when they run?",
                     members.count > 1 ? "Run that zone a minute and watch one. Zone \(i + 1) of \(members.count)." : "Run the zone for a minute and watch one.")
            SprinklerChoices(choice: choice) { heads, rate in
                if let rate { pick(i, heads, rate) } else { measured = ""; step = .measured(i) }
            }
        case .measured(let i):
            question("How fast does \(zoneName(members[i])) water?", "Put rain gauges out and run it for 10 minutes. The rate is their average depth × 6.")
            HStack {
                TextField("For example 1.5", text: $measured).keyboardType(.decimalPad).textFieldStyle(.roundedBorder)
                Text("inches per hour").foregroundStyle(.secondary)
            }
            Button("Next") {
                if let v = Double(measured.replacingOccurrences(of: ",", with: ".")), v >= 0.05, v <= 5 {
                    if SprinklerRate.unusual(v) { askRate = v } else { pick(i, "measured", v) }
                } else { error = "That should be between 0.05 and 5." }
            }
            .sproutButton()
            .asksAboutRate($askRate) { pick(i, "measured", $0) }
        case .done:
            VStack(alignment: .leading, spacing: 12) {
                Image(systemName: "checkmark.seal.fill").font(.system(size: 44)).foregroundStyle(Theme.water)
                Text("\(cleanName) is set up").font(.title2.bold())
                Text(sprinklers.values.allSatisfy { $0.heads == "measured" }
                     ? "Does this look right? It's how long each zone waters when it's due."
                     : "Does this look right? It's how long each zone waters when it's due. Measuring a zone from its page gets closer.")
                    .foregroundStyle(.secondary)
                UsualMinutes(zones: (state?.zones ?? []).filter { $0.group == cleanName }, zoneName: zoneName)
                Button { dismiss() } label: { Text("Looks right").frame(maxWidth: .infinity) }
                    .sproutButton().controlSize(.large)
            }
        }
    }

    /// What it is: suggests the zones already tagged that kind, and a name (its own, if that one's taken).
    private func begin(_ k: String, _ p: String, _ suggested: String) {
        kind = k
        plant = p
        let tagged = free.filter { !k.isEmpty && zoneKind($0) == k }
        picked = Set(tagged)
        name = taken.contains { $0.caseInsensitiveCompare(suggested) == .orderedSame } ? "" : suggested
        chosen = nil
        step = .zones
    }

    /// The plants are known: on to its watering, or done if this is only the group.
    private func planted(_ p: String) {
        plant = p
        if watering { step = .sun } else { save() }
    }

    /// Soil answered: on to the slope, if the module can use it.
    private func soilDone() { step = takesSlope ? .slope : .heads(0) }

    private func pick(_ i: Int, _ heads: String, _ rate: Double) {
        sprinklers[members[i]] = (heads, rate)
        error = nil
        if i + 1 < members.count { step = .heads(i + 1) } else { save() }
    }

    private func question(_ title: String, _ hint: String) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(title).font(.title3.bold())
            Text(hint).font(.lbCaption).foregroundStyle(.secondary)
        }
        .padding(.bottom, 4)
    }

    private func howTo(_ n: Int, _ text: String) -> some View {
        HStack(alignment: .firstTextBaseline, spacing: 8) {
            Text("\(n)").font(.lbStrong).foregroundStyle(Theme.water).frame(width: 16)
            Text(text).font(.lbCaption).fixedSize(horizontal: false, vertical: true)
        }
    }

    private func choice(_ title: String, _ detail: String, _ icon: String, action: @escaping () -> Void) -> AnyView {
        AnyView(SetupChoice(title: title, detail: detail, icon: icon, action: action).disabled(saving))
    }

    private func save() {
        guard let api = controller.api else { error = "Not connected"; return }
        saving = true
        let zones: [[String: Any]] = members.map { z in
            guard watering else { return ["zone": z, "group": cleanName, "plant": plant] }
            let s = sprinklers[z] ?? ("spray", 1.5)
            var f: [String: Any] = ["zone": z, "group": cleanName, "plant": plant, "sun": sun, "soil": soil, "heads": s.heads, "rate_in_hr": s.rate]
            if takesSlope { f["slope"] = slope }
            return f
        }
        Task {
            do {
                state = try await api.setSmart(["zones": zones])
                if !kind.isEmpty {   // tag zones that have no kind yet; a kind the owner chose stays
                    for z in members where zoneKind(z).isEmpty { controller.apply(try? await api.setKind(zone: z, kind)) }
                }
                error = nil
                added(cleanName)
                if watering { step = .done } else { dismiss() }
            } catch { self.error = error.localizedDescription }
            saving = false
        }
    }
}

/// One big tappable answer in the setup questions.
struct SetupChoice: View {
    let title: String
    let detail: String
    let icon: String
    let action: () -> Void
    var body: some View {
        Button(action: action) {
            HStack(alignment: .top, spacing: 12) {
                Image(systemName: icon).font(.title3).frame(width: 28).foregroundStyle(Theme.water)
                VStack(alignment: .leading, spacing: 2) {
                    Text(title).font(.lbStrong).foregroundStyle(.primary)
                    Text(detail).font(.lbCaption).foregroundStyle(.secondary).multilineTextAlignment(.leading)
                }
                Spacer(minLength: 0)
                Image(systemName: "chevron.right").font(.caption).foregroundStyle(.tertiary)
            }
            .padding(12)
            .background(RoundedRectangle(cornerRadius: 12).fill(Color(.secondarySystemBackground)))
        }
        .buttonStyle(.plain)
    }
}

/// The sprinkler question's answers, with each kind's typical rate; nil rate: "I measured it".
struct SprinklerChoices: View {
    let choice: (String, String, String, @escaping () -> Void) -> AnyView
    let picked: (String, Double?) -> Void
    var body: some View {
        choice("Spray heads", "Pop up and spray a steady fan of water.", "fan.fill") { picked("spray", 1.5) }
        choice("Rotors", "Pop up and turn slowly, throwing one stream. Often click.", "arrow.clockwise") { picked("rotor", 0.5) }
        choice("Rotary nozzles", "Pop up and turn slowly with lots of thin streams.", "rays") { picked("rotary", 0.4) }
        choice("Drip", "Small tubes or emitters dripping at the plants.", "drop") { picked("drip", 0.5) }
        choice("Bubblers", "Water bubbles up around the base of plants or trees.", "drop.circle") { picked("bubbler", 1.0) }
        choice("I measured it", "With rain gauges, in inches per hour.", "ruler") { picked("measured", nil) }
    }
}
