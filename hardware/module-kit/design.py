"""Lawnbreak module kit: circuit definition (stage one: before layout). See docs/module-kit.md.

The build-it-yourself module. Every part is through-hole on a single-sided board, the XIAO ESP32S3 sits in sockets, and nothing needs adjusting. Two
PC817-class optocouplers are wired straight to the controller's pins, the way the LNK2 does it.

Nets:
- "P_..." is the PORT side, referenced to controller pin 3 (P_GND). Nothing here is powered: pin 2 lights U2's LED
  directly (the controller limits the current: 3.2 V behind ~600 ohms, about 3.5 mA, measured 2026-11-29), and
  U3's transistor pulls pin 4 low against the controller's own pull-up.
- "AC..." is the controller's 24 VAC (pins 1 and 5), through the fuse to the bridge.
- everything else is the MODULE side: the bridge's DC, referenced to its minus terminal (GND).
Only the optocouplers touch both the port and module sides.

Behaviour:
- Power: J1 pins 1/5 -> F1 (PTC) -> D1 (bridge) -> VRAW (~41 V peak) on C1/C2 -> U1 (RECOM R-78HB,
  9-72 V in) -> 5 V -> D2 -> the XIAO's 5V pin (Seeed asks for a diode there); the XIAO makes its own 3.3 V.
- Receive: pin 2 -> U2 LED -> pin 3. U2's transistor pulls RX (D0, GPIO1) low while lit, R1 pulls it up: the
  signal arrives inverted, and the firmware sees that and inverts the UART back.
- Send: D1 (GPIO2) low -> current through R2 and U3's LED -> U3 pulls pin 4 low. R3 holds D1 high
  while the XIAO boots, so the controller sees an idle line.
- XIAO pins: D0 receive, D1 send. The standard ESP32 firmware runs as is.

U2/U3: PC817C (the grade adidooo used on an ME3) or Vishay VO617A in DIP-4, same pinout: 1 anode, 2 cathode,
3 emitter, 4 collector. Their footprint takes a DIP-4 socket, so the grade can be swapped without desoldering.
"""

FP = {
    "R": "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P10.16mm_Horizontal",   # lying flat: the bands stay readable
    "C10u": "Capacitor_THT:CP_Radial_D5.0mm_P2.00mm",
    "C100u": "Capacitor_THT:CP_Radial_D10.0mm_P5.00mm",
    "DIP4": "Package_DIP:DIP-4_W7.62mm_Socket",
    "BRIDGE": "Diode_THT:Diode_Bridge_DIP-4_W7.62mm_P5.08mm",   # DF04M (DF-M): 1 +, 2 -, 3 ~, 4 ~ (+ and - side by side)
    "R78": "Converter_DCDC:Converter_DCDC_RECOM_R-78HB-0.5_THT",  # 1 Vin, 2 GND, 3 Vout
    "XH5": "Connector_JST:JST_XH_B5B-XH-A_1x05_P2.50mm_Vertical",
    "SOCK7": "Connector_PinSocket_2.54mm:PinSocket_1x07_P2.54mm_Vertical",
    "DIODE": "Diode_THT:D_DO-41_SOD81_P7.62mm_Horizontal",
    "PTC": "tap:Littelfuse_RXEF_P5.1",                          # custom footprint (build_board.py)
}

# (ref, value, footprint key, {pin: net}, note)
PARTS = [
    # --- the controller ---
    ("J1", "Controller XH-5", "XH5", {1: "AC1", 2: "P_CTX", 3: "P_GND", 4: "P_CRX", 5: "AC2"}, ""),

    # --- power ---
    ("F1", "RXEF030", "PTC", {1: "AC1", 2: "AC1F"}, ""),
    ("D1", "DF04M", "BRIDGE", {1: "VRAW", 2: "GND", 3: "AC2", 4: "AC1F"}, "square pad is +"),
    ("C1", "100u 63V", "C100u", {1: "VRAW", 2: "GND"}, ""),
    ("C2", "10u 63V", "C10u", {1: "VRAW", 2: "GND"}, ""),
    ("U1", "R-78HB5.0-0.5", "R78", {1: "VRAW", 2: "GND", 3: "+5V"}, ""),
    ("C3", "10u 63V", "C10u", {1: "+5V", 2: "GND"}, ""),
    ("D2", "1N5819", "DIODE", {"A": "+5V", "K": "XIAO_5V"}, ""),

    # --- receive: pin 2 lights U2 -> D0, inverted ---
    ("U2", "PC817C / VO617A", "DIP4", {1: "P_CTX", 2: "P_GND", 3: "GND", 4: "RX"}, "LED straight on pins 2-3"),
    ("R1", "4.7k (from the PC817 test)", "R", {1: "+3V3", 2: "RX"}, "RX pull-up"),

    # --- send: D1 low -> U3 pulls pin 4 low ---
    ("R2", "470", "R", {1: "+3V3", 2: "TX_LED"}, "~4 mA through U3's LED"),
    ("U3", "PC817C / VO617A", "DIP4", {1: "TX_LED", 2: "TX", 3: "P_GND", 4: "P_CRX"}, ""),
    ("R3", "4.7k", "R", {1: "+3V3", 2: "TX"}, "holds D1 high (LED dark) while the XIAO boots"),

    # --- the XIAO ESP32S3 in two 1x7 sockets ---
    ("J3", "XIAO left (D0-D6)", "SOCK7", {1: "RX", 2: "TX", 3: None, 4: None, 5: None, 6: None, 7: None}, ""),
    ("J4", "XIAO right (5V GND 3V3)", "SOCK7",
     {1: "XIAO_5V", 2: "GND", 3: "+3V3", 4: None, 5: None, 6: None, 7: None}, ""),
]

BARRIER_PARTS = {"U2", "U3"}


def domain(net):
    if net.startswith("P_"):
        return "port"
    if net.startswith("AC"):
        return "ac"
    return "module"


def check():
    """Domains, single-pin nets, and that every part is a known one."""
    from collections import defaultdict
    nets = defaultdict(list)
    problems = []
    for ref, _val, fp, pins, _note in PARTS:
        if fp not in FP:
            problems.append(f"{ref}: no footprint {fp}")
        doms = set()
        for pin, net in pins.items():
            if net is None:
                continue
            nets[net].append(f"{ref}.{pin}")
            if domain(net) != "ac":
                doms.add(domain(net))
        if len(doms) > 1 and ref not in BARRIER_PARTS:
            problems.append(f"{ref} touches both sides but is not a barrier part")
        if ref in BARRIER_PARTS and len(doms) < 2:
            problems.append(f"{ref} is listed as a barrier part but touches only {doms}")
    for net, members in sorted(nets.items()):
        if len(members) < 2:
            problems.append(f"net {net} has a single connection: {members}")
    smd = [ref for ref, _v, fp, _p, _n in PARTS if "SMD" in FP.get(fp, "")]
    if smd:
        problems.append(f"not through-hole: {smd}")
    return nets, problems


if __name__ == "__main__":
    nets, problems = check()
    print(f"{len(PARTS)} parts, all through-hole, {len(nets)} nets "
          f"({sum(domain(n) == 'port' for n in nets)} port, {sum(domain(n) == 'module' for n in nets)} module, "
          f"{sum(domain(n) == 'ac' for n in nets)} AC)")
    for p in problems:
        print("PROBLEM:", p)
    if not problems:
        print("domain check OK: only U2 and U3 cross between the port and module sides")
