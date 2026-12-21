import SwiftUI
import LawnbreakKit

/// Setting up a zone for watering by the weather, for someone who knows nothing about lawns: a few plain
/// questions, each with a "not sure" way out, and typical sprinkler rates so no cup test is needed to start.
struct SmartZoneSetup: View {
    let controller: ControllerStore
    let zone: Int
    let name: String
    @Binding var state: SmartState?
    @Environment(\.dismiss) private var dismiss

    private enum Step { case what, grass, winter, heads, measured, sun, soil, done }
    @State private var step: Step = .what
    @State private var plant = "cool_grass"
    @State private var heads = "spray"
    @State private var rate = 1.5
    @State private var measured = ""
    @State private var sun = "full"
    @State private var soil = "loam"
    @State private var saving = false
    @State private var error: String?

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 16) {
                    switch step {
                    case .what:
                        question("What does \(name) water?", "Pick what covers most of it.")
                        choice("Lawn", "Grass you mow", "leaf.fill") { step = .grass }
                        choice("Flower beds and shrubs", "Bushes, flowers, ground cover", "camera.macro") { plant = "shrubs"; step = .heads }
                        choice("Trees", "Mostly trees", "tree.fill") { plant = "trees"; step = .heads }
                        choice("Vegetable garden", "Veggies and herbs", "carrot.fill") { plant = "vegetables"; step = .heads }
                        choice("Desert or native plants", "Cactus, succulents, natives that need little water", "sun.dust.fill") { plant = "natives"; step = .heads }
                    case .grass:
                        question("What kind of grass?", "If you're not sure, that's fine: I'll ask something easier.")
                        choice("Tall fescue", "Coarse, dark green blades. Stays green through summer heat. Very common in the West.", "leaf") { plant = "tall_fescue"; step = .heads }
                        choice("Kentucky bluegrass", "Soft, fine, blue-green blades that spread. Thirsty in summer.", "leaf") { plant = "kentucky_bluegrass"; step = .heads }
                        choice("Perennial ryegrass", "Fine, shiny blades. Often part of a seed mix.", "leaf") { plant = "perennial_ryegrass"; step = .heads }
                        choice("Bermuda", "Fine blades on runners. Turns tan in winter.", "leaf") { plant = "bermuda"; step = .heads }
                        choice("St. Augustine", "Wide, flat blades in a thick carpet.", "leaf") { plant = "st_augustine"; step = .heads }
                        choice("Zoysia", "Dense and a bit stiff. Turns tan in winter.", "leaf") { plant = "zoysia"; step = .heads }
                        choice("Buffalograss", "Low, soft, gray-green. Needs little water.", "leaf") { plant = "buffalograss"; step = .heads }
                        choice("Not sure", "I'll ask one easy question instead.", "questionmark.circle") { step = .winter }
                    case .winter:
                        question("Does it stay green all winter?", "That's the big difference between the two families of grass.")
                        choice("Yes, it stays green", "A cool-season grass, like fescue or bluegrass.", "snowflake") { plant = "cool_grass"; step = .heads }
                        choice("No, it goes brown or tan", "A warm-season grass, like Bermuda or zoysia.", "sun.max") { plant = "warm_grass"; step = .heads }
                        choice("Not sure", "I'll start with cool-season grass. You can change it later.", "questionmark.circle") { plant = "cool_grass"; step = .heads }
                    case .heads:
                        question("What do the sprinklers look like when they run?", "Run the zone for a minute and watch one.")
                        choice("Spray heads", "Pop up and spray a steady fan of water.", "fan.fill") { pick("spray", 1.5) }
                        choice("Rotors", "Pop up and turn slowly, throwing one stream. Often click.", "arrow.clockwise") { pick("rotor", 0.5) }
                        choice("Rotary nozzles", "Pop up and turn slowly with lots of thin streams.", "rays") { pick("rotary", 0.4) }
                        choice("Drip", "Small tubes or emitters dripping at the plants.", "drop") { pick("drip", 0.5) }
                        choice("Bubblers", "Water bubbles up around the base of plants or trees.", "drop.circle") { pick("bubbler", 1.0) }
                        choice("I measured it", "With the cup test, in inches per hour.", "ruler") { step = .measured }
                    case .measured:
                        question("How fast does it water?", "Cups out for 15 minutes on a calm morning: the average depth times 4.")
                        HStack {
                            TextField("For example 1.5", text: $measured).keyboardType(.decimalPad).textFieldStyle(.roundedBorder)
                            Text("inches per hour").foregroundStyle(.secondary)
                        }
                        Button("Next") {
                            if let v = Double(measured.replacingOccurrences(of: ",", with: ".")), v >= 0.05, v <= 5 { pick("measured", v) }
                            else { error = "That should be between 0.05 and 5." }
                        }
                        .buttonStyle(.borderedProminent)
                    case .sun:
                        question("How much sun does it get?", "On a summer day.")
                        choice("Full sun", "Sun most of the day.", "sun.max.fill") { sun = "full"; step = .soil }
                        choice("Part shade", "Sun about half the day.", "cloud.sun.fill") { sun = "part"; step = .soil }
                        choice("Mostly shade", "Under trees or beside the house most of the day.", "cloud.fill") { sun = "shade"; step = .soil }
                    case .soil:
                        question("What's the soil like?", "Squeeze a handful of damp soil from a few inches down.")
                        choice("Gritty, falls apart", "Sandy soil: water drains through fast.", "circle.grid.3x3") { soil = "sand"; save() }
                        choice("Holds its shape, crumbles when poked", "Loam: the in-between most yards have.", "square.grid.3x3.fill") { soil = "loam"; save() }
                        choice("Sticky, makes a ribbon", "Clay: holds lots of water, soaks it up slowly.", "rectangle.fill") { soil = "clay"; save() }
                        choice("Not sure", "I'll start with loam, and learn the rest from how it looks.", "questionmark.circle") { soil = "loam"; save() }
                    case .done:
                        VStack(alignment: .leading, spacing: 12) {
                            Image(systemName: "checkmark.seal.fill").font(.system(size: 44)).foregroundStyle(Theme.water)
                            Text("All set! I'll look after \(name).").font(.title2.bold())
                            Text(heads == "measured"
                                 ? "I'll work out what it needs each day from the weather, and you can tell me now and then how it looks."
                                 : "I'm starting from what \(headsName) usually put down. If you ever do the cup test, it gets even more accurate. Tell me now and then how it looks, and I'll fine-tune it.")
                                .foregroundStyle(.secondary)
                            Button("Done") { dismiss() }.buttonStyle(.borderedProminent)
                        }
                    }
                    if saving { ProgressView() }
                    if let error { Text(error).foregroundStyle(Theme.alert).font(.lbCaption) }
                }
                .padding()
            }
            .navigationTitle(name)
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                if step != .done { ToolbarItem(placement: .cancellationAction) { Button("Cancel") { dismiss() } } }
            }
        }
    }

    private var headsName: String {
        switch heads {
        case "rotor": "rotors"
        case "rotary": "rotary nozzles"
        case "drip": "drip lines"
        case "bubbler": "bubblers"
        default: "spray heads"
        }
    }

    private func pick(_ h: String, _ r: Double) {
        heads = h
        rate = r
        error = nil
        step = .sun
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
        Task {
            do {
                state = try await api.setSmart(["zones": [["zone": zone, "on": true, "plant": plant, "heads": heads, "rate_in_hr": rate,
                                                           "sun": sun, "soil": soil]]])
                error = nil
                step = .done
            } catch { self.error = error.localizedDescription }
            saving = false
        }
    }
}
