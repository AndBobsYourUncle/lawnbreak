import SwiftUI
import LawnbreakKit

/// Setting up a lawn or bed for watering by the weather, for someone who knows nothing about lawns: which zones
/// water it, then a few plain questions about it (each with a "not sure" way out), then what each zone's
/// sprinklers look like, with typical rates so no cup test is needed to start. Zones set up together become
/// one area on the module: they share grass, soil, sun and what's learned, and water together.
struct SmartZoneSetup: View {
    let controller: ControllerStore
    let zone: Int
    /// Zones not set up yet: the ones that could share this lawn or bed.
    let others: [Int]
    let zoneName: (Int) -> String
    @Binding var state: SmartState?
    @Environment(\.dismiss) private var dismiss

    private enum Step: Equatable { case group, what, grass, winter, sun, soil, heads(Int), measured(Int), done }
    @State private var step: Step = .group
    @State private var together: Set<Int> = []
    @State private var area = ""
    @State private var plant = "cool_grass"
    @State private var sun = "full"
    @State private var soil = "loam"
    @State private var sprinklers: [Int: (heads: String, rate: Double)] = [:]
    @State private var measured = ""
    @State private var saving = false
    @State private var error: String?

    private var members: [Int] { [zone] + others.filter { together.contains($0) } }
    private var areaName: String { area.trimmingCharacters(in: .whitespaces) }
    private var title: String { together.isEmpty ? zoneName(zone) : (areaName.isEmpty ? "New area" : areaName) }
    private var it: String { together.isEmpty ? zoneName(zone) : (areaName.isEmpty ? "it" : areaName) }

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
            .navigationTitle(title)
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                if step != .done { ToolbarItem(placement: .cancellationAction) { Button("Cancel") { dismiss() } } }
            }
        }
    }

    @ViewBuilder private var content: some View {
        switch step {
        case .group:
            question("Does another zone water the same lawn or bed as \(zoneName(zone))?",
                     "Zones that cover one patch of grass or one bed are set up together and learn together.")
            ForEach(others, id: \.self) { o in
                Toggle(zoneName(o), isOn: Binding(get: { together.contains(o) }, set: { on in
                    if on { together.insert(o) } else { together.remove(o) }
                }))
                .padding(12)
                .background(RoundedRectangle(cornerRadius: 12).fill(Color(.secondarySystemBackground)))
            }
            if !together.isEmpty {
                TextField("Name it, for example Front lawn", text: $area).textFieldStyle(.roundedBorder)
            }
            Button(together.isEmpty ? "Just this zone" : "Next") { step = .what }
                .buttonStyle(.borderedProminent)
                .disabled(!together.isEmpty && areaName.isEmpty)
        case .what:
            question("What does \(it) water?", "Pick what covers most of it.")
            choice("Lawn", "Grass you mow", "leaf.fill") { step = .grass }
            choice("Flower beds and shrubs", "Bushes, flowers, ground cover", "camera.macro") { plant = "shrubs"; step = .sun }
            choice("Trees", "Mostly trees", "tree.fill") { plant = "trees"; step = .sun }
            choice("Vegetable garden", "Veggies and herbs", "carrot.fill") { plant = "vegetables"; step = .sun }
            choice("Desert or native plants", "Cactus, succulents, natives that need little water", "sun.dust.fill") { plant = "natives"; step = .sun }
        case .grass:
            question("What kind of grass?", "Not sure is fine.")
            choice("Tall fescue", "Coarse, dark green blades. Stays green through summer heat. Very common in the West.", "leaf") { plant = "tall_fescue"; step = .sun }
            choice("Kentucky bluegrass", "Soft, fine, blue-green blades that spread. Thirsty in summer.", "leaf") { plant = "kentucky_bluegrass"; step = .sun }
            choice("Perennial ryegrass", "Fine, shiny blades. Often part of a seed mix.", "leaf") { plant = "perennial_ryegrass"; step = .sun }
            choice("Bermuda", "Fine blades on runners. Turns tan in winter.", "leaf") { plant = "bermuda"; step = .sun }
            choice("St. Augustine", "Wide, flat blades in a thick carpet.", "leaf") { plant = "st_augustine"; step = .sun }
            choice("Zoysia", "Dense and a bit stiff. Turns tan in winter.", "leaf") { plant = "zoysia"; step = .sun }
            choice("Buffalograss", "Low, soft, gray-green. Needs little water.", "leaf") { plant = "buffalograss"; step = .sun }
            choice("Not sure", "One easier question instead.", "questionmark.circle") { step = .winter }
        case .winter:
            question("Does it stay green all winter?", "That's the big difference between the two families of grass.")
            choice("Yes, it stays green", "A cool-season grass, like fescue or bluegrass.", "snowflake") { plant = "cool_grass"; step = .sun }
            choice("No, it goes brown or tan", "A warm-season grass, like Bermuda or zoysia.", "sun.max") { plant = "warm_grass"; step = .sun }
            choice("Not sure", "Starts as cool-season grass. You can change it later.", "questionmark.circle") { plant = "cool_grass"; step = .sun }
        case .sun:
            question("How much sun does \(it) get?", "On a summer day.")
            choice("Full sun", "Sun most of the day.", "sun.max.fill") { sun = "full"; step = .soil }
            choice("Part shade", "Sun about half the day.", "cloud.sun.fill") { sun = "part"; step = .soil }
            choice("Mostly shade", "Under trees or beside the house most of the day.", "cloud.fill") { sun = "shade"; step = .soil }
        case .soil:
            question("What's the soil like?", "Squeeze a handful of damp soil from a few inches down.")
            DisclosureGroup("How to check") {
                VStack(alignment: .leading, spacing: 8) {
                    step(1, "Push a trowel or long screwdriver 3 to 6 inches into the lawn and pry up a small plug. The day after watering is easiest. Press the grass back down after; it recovers.")
                    step(2, "Take a walnut-sized lump, pick out roots and pebbles, and add a few drops of water until it's like damp putty.")
                    step(3, "Squeeze it into a ball. Falls apart and feels gritty: sandy. Holds, but crumbles when poked: loam. Holds firm and feels sticky: go on to 4.")
                    step(4, "Push it out between thumb and finger into a flat ribbon. Breaks before an inch: loam. Longer than an inch and sticky: clay.")
                    Text("Try two or three spots. Puddles or runoff soon after watering also point to clay; drying out within a day points to sand. If you pick wrong, it corrects itself from how the lawn looks.")
                        .font(.lbCaption).foregroundStyle(.secondary)
                }
                .padding(.top, 6)
            }
            .padding(12)
            .background(RoundedRectangle(cornerRadius: 12).fill(Color(.secondarySystemBackground)))
            choice("Gritty, falls apart", "Sandy soil: water drains through fast.", "circle.grid.3x3") { soil = "sand"; step = .heads(0) }
            choice("Holds its shape, crumbles when poked", "Loam: the in-between most yards have.", "square.grid.3x3.fill") { soil = "loam"; step = .heads(0) }
            choice("Sticky, makes a ribbon", "Clay: holds lots of water, soaks it up slowly.", "rectangle.fill") { soil = "clay"; step = .heads(0) }
            choice("Not sure", "Starts as loam, and adjusts from how it looks.", "questionmark.circle") { soil = "loam"; step = .heads(0) }
        case .heads(let i):
            question("What do \(zoneName(members[i]))'s sprinklers look like when they run?",
                     members.count > 1 ? "Run that zone for a minute and watch one. Zone \(i + 1) of \(members.count)." : "Run the zone for a minute and watch one.")
            choice("Spray heads", "Pop up and spray a steady fan of water.", "fan.fill") { pick(i, "spray", 1.5) }
            choice("Rotors", "Pop up and turn slowly, throwing one stream. Often click.", "arrow.clockwise") { pick(i, "rotor", 0.5) }
            choice("Rotary nozzles", "Pop up and turn slowly with lots of thin streams.", "rays") { pick(i, "rotary", 0.4) }
            choice("Drip", "Small tubes or emitters dripping at the plants.", "drop") { pick(i, "drip", 0.5) }
            choice("Bubblers", "Water bubbles up around the base of plants or trees.", "drop.circle") { pick(i, "bubbler", 1.0) }
            choice("I measured it", "With the cup test, in inches per hour.", "ruler") { measured = ""; step = .measured(i) }
        case .measured(let i):
            question("How fast does \(zoneName(members[i])) water?", "Cups out for 15 minutes on a calm morning: the average depth times 4.")
            HStack {
                TextField("For example 1.5", text: $measured).keyboardType(.decimalPad).textFieldStyle(.roundedBorder)
                Text("inches per hour").foregroundStyle(.secondary)
            }
            Button("Next") {
                if let v = Double(measured.replacingOccurrences(of: ",", with: ".")), v >= 0.05, v <= 5 { pick(i, "measured", v) }
                else { error = "That should be between 0.05 and 5." }
            }
            .buttonStyle(.borderedProminent)
        case .done:
            VStack(alignment: .leading, spacing: 12) {
                Image(systemName: "checkmark.seal.fill").font(.system(size: 44)).foregroundStyle(Theme.water)
                Text("\(title) is set up").font(.title2.bold())
                Text(sprinklers.values.allSatisfy { $0.heads == "measured" }
                     ? "Its watering is worked out each day from the weather. Saying how it looks now and then fine-tunes it."
                     : "It starts from what those sprinklers usually put down; a cup test makes it more accurate. Saying how it looks now and then fine-tunes it.")
                    .foregroundStyle(.secondary)
                Button("Done") { dismiss() }.buttonStyle(.borderedProminent)
            }
        }
    }

    private func pick(_ i: Int, _ heads: String, _ rate: Double) {
        sprinklers[members[i]] = (heads, rate)
        error = nil
        if i + 1 < members.count { step = .heads(i + 1) } else { save() }
    }

    private func step(_ n: Int, _ text: String) -> some View {
        HStack(alignment: .firstTextBaseline, spacing: 8) {
            Text("\(n)").font(.lbStrong).foregroundStyle(Theme.water).frame(width: 16)
            Text(text).font(.lbCaption).fixedSize(horizontal: false, vertical: true)
        }
    }

    private func question(_ title: String, _ hint: String) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(title).font(.title3.bold())
            Text(hint).font(.lbCaption).foregroundStyle(.secondary)
        }
        .padding(.bottom, 4)
    }

    private func choice(_ title: String, _ detail: String, _ icon: String, action: @escaping () -> Void) -> some View {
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
        .disabled(saving)
    }

    private func save() {
        guard let api = controller.api else { error = "Not connected"; return }
        saving = true
        let a = together.isEmpty ? "" : areaName
        let zones: [[String: Any]] = members.map { z in
            let s = sprinklers[z] ?? ("spray", 1.5)
            return ["zone": z, "on": true, "area": a, "plant": plant, "sun": sun, "soil": soil, "heads": s.heads, "rate_in_hr": s.rate]
        }
        Task {
            do {
                state = try await api.setSmart(["zones": zones])
                error = nil
                step = .done
            } catch { self.error = error.localizedDescription }
            saving = false
        }
    }
}
