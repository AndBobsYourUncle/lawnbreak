"""Tap HAT v2: circuit definition (single source of truth for the PCB).

Each part has: reference, value, KiCad footprint (or a custom one from ./footprints),
and a pin -> net map. Net names starting with "P_" are on the PORT side (isolated
domain, referenced to controller pin 3). Everything else is on the PI side. The
board builder checks that no part except the declared barrier parts touches both.

Behaviour summary:
- J1 (XH-5) goes to the controller. J2 (1x5 right-angle) takes the stock LNK2.
  Pins 2/3/4 pass straight through; pins 1/5 pass through K1's NC contacts.
- U2 LM393 compares pins 2 and 4 against trimmer thresholds at high impedance. Signal on +,
  threshold on - (the v1 polarity jumpers' default, proven on the ME3, so v2 hardwires it).
  J4 brings both thresholds and P_GND out to test pins for setting RV1/RV2.
  The outputs light the LEDs of opto U3/U4, which drive GPIO5/GPIO9 (UART3/4 RX).
- U5 lets GPIO12 (UART5 TX) pull port pin 4 low via jumper JP1 (2-pin header + cap; leave the
  cap OFF while the LNK2 is fitted).
- A1 ADS1115 measures pins 2, 4 (at the comparator inputs, behind 100k) and the AC on pins 1, 5 (1M/47k to VMID).
  It talks to the Pi through A2 ISO1540.
- U1 RB-0505S makes the isolated 5 V.
- K1 HK19F relay: coil off = NC closed = LNK2 powered. GPIO17 high -> Q1 on ->
  coil on -> LNK2 off. D2 (LED) lights while the coil is on, i.e. while the LNK2 is switched off.
"""

# ---- Pi 40-pin header (J3, female, on the bottom side) ----
PI_HEADER = {
    1: "+3V3", 2: "+5V", 4: "+5V",
    3: "GPIO2_SDA", 5: "GPIO3_SCL",
    6: "GND", 9: "GND", 14: "GND", 20: "GND", 25: "GND", 30: "GND", 34: "GND", 39: "GND",
    11: "GPIO17_RELAY", 21: "GPIO9_RX_B", 29: "GPIO5_RX_A", 32: "GPIO12_TX",
}

FP = {
    "R": "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P10.16mm_Horizontal",
    "C100n": "Capacitor_THT:C_Disc_D5.0mm_W2.5mm_P5.00mm",
    "C10u": "Capacitor_THT:CP_Radial_D5.0mm_P2.00mm",
    "DIP8": "Package_DIP:DIP-8_W7.62mm_Socket",
    "TO92": "Package_TO_SOT_THT:TO-92_Inline_Wide",  # 2.54 pitch: proper annular rings (bend the legs)
    "DO35": "Diode_THT:D_DO-35_SOD27_P7.62mm_Horizontal",
    "TRIM": "Potentiometer_THT:Potentiometer_Bourns_3362P_Vertical",
    "XH5": "Connector_JST:JST_XH_B5B-XH-A_1x05_P2.50mm_Vertical",
    "RA5": "Connector_PinHeader_2.54mm:PinHeader_1x05_P2.54mm_Horizontal",
    "HDR2": "Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical",
    "HDR3": "Connector_PinHeader_2.54mm:PinHeader_1x03_P2.54mm_Vertical",
    "LED3": "LED_THT:LED_D3.0mm",
    "PI40": "Connector_PinSocket_2.54mm:PinSocket_2x20_P2.54mm_Vertical",  # placed on bottom
    # custom footprints are generated in build_board.py from docs/pcb/mechanical-refs.md:
    "SIP7": "tap:RECOM_RB_SIP7",
    "RELAY": "tap:Relay_HK19F_DPDT",
    "ADS1115": "tap:Adafruit_ADS1115_1085",
    "ISO1540": "tap:Adafruit_ISO1540_4903",
}

PARTS = [
    # --- connectors ---
    ("J1", "Controller XH-5", "XH5", {1: "P_AC1", 2: "P_CTX", 3: "P_GND", 4: "P_CRX", 5: "P_AC2"}),
    ("J2", "LNK2 1x5 RA", "RA5", {1: "P_AC1_SW", 2: "P_CTX", 3: "P_GND", 4: "P_CRX", 5: "P_AC2_SW"}),
    ("J3", "Pi GPIO 2x20", "PI40", PI_HEADER),

    # --- relay + driver (barrier part: coil Pi side, contacts port side) ---
    ("K1", "HK19F-DC5V-SHG", "RELAY", {
        "COIL+": "+5V", "COIL-": "RELAY_COIL_LO",
        "COM1": "P_AC1", "NC1": "P_AC1_SW", "NO1": None,
        "COM2": "P_AC2", "NC2": "P_AC2_SW", "NO2": None}),
    ("D1", "1N4148", "DO35", {"K": "+5V", "A": "RELAY_COIL_LO"}),
    ("Q1", "2N3904", "TO92", {"E": "GND", "B": "Q1_BASE", "C": "RELAY_COIL_LO"}),
    ("R13", "1k", "R", {1: "GPIO17_RELAY", 2: "Q1_BASE"}),
    ("R14", "10k", "R", {1: "Q1_BASE", 2: "GND"}),
    # relay indicator: lit while the coil is energised (LNK2 off)
    ("R18", "1k", "R", {1: "+5V", 2: "LED_RELAY_A"}),
    ("D2", "LED red 3mm", "LED3", {"A": "LED_RELAY_A", "K": "RELAY_COIL_LO"}),

    # --- isolated power (barrier part) ---
    ("U1", "RB-0505S", "SIP7", {1: "+5V", 2: "GND", 4: None, 5: "P_GND", 6: "P_5V"}),  # RECOM RB pinout (docs/pcb/mechanical-refs.md §4)
    ("C2", "100n", "C100n", {1: "+5V", 2: "GND"}),
    ("C3", "10u", "C10u", {1: "P_5V", 2: "P_GND"}),
    ("C4", "100n", "C100n", {1: "P_5V", 2: "P_GND"}),

    # --- comparator front end (port side) ---
    ("U2", "LM393", "DIP8", {1: "P_CMP_OUT_A", 2: "P_VTH_A", 3: "P_SIG_A", 4: "P_GND",
                             5: "P_SIG_B", 6: "P_VTH_B", 7: "P_CMP_OUT_B", 8: "P_5V"}),
    ("C5", "100n", "C100n", {1: "P_5V", 2: "P_GND"}),
    ("R1", "100k", "R", {1: "P_CTX", 2: "P_SIG_A"}),
    ("R2", "100k", "R", {1: "P_CRX", 2: "P_SIG_B"}),
    ("RV1", "10k", "TRIM", {1: "P_5V", 2: "P_VTH_A", 3: "P_GND"}),
    ("RV2", "10k", "TRIM", {1: "P_5V", 2: "P_VTH_B", 3: "P_GND"}),
    # threshold test pins: 1 = threshold A, 2 = P_GND, 3 = threshold B (meter here to set RV1/RV2)
    ("J4", "THRESH test pins", "HDR3", {1: "P_VTH_A", 2: "P_GND", 3: "P_VTH_B"}),
    ("R3", "470", "R", {1: "P_5V", 2: "P_OPTO_A_ANODE"}),
    ("R4", "470", "R", {1: "P_5V", 2: "P_OPTO_B_ANODE"}),

    # --- sniff optos (barrier parts: LED port side, output Pi side) ---
    ("U3", "6N137", "DIP8", {2: "P_OPTO_A_ANODE", 3: "P_CMP_OUT_A",
                             5: "GND", 6: "GPIO5_RX_A", 7: "+5V", 8: "+5V"}),
    ("U4", "6N137", "DIP8", {2: "P_OPTO_B_ANODE", 3: "P_CMP_OUT_B",
                             5: "GND", 6: "GPIO9_RX_B", 7: "+5V", 8: "+5V"}),
    ("R5", "2.2k", "R", {1: "+3V3", 2: "GPIO5_RX_A"}),
    ("R6", "2.2k", "R", {1: "+3V3", 2: "GPIO9_RX_B"}),
    ("C6", "100n", "C100n", {1: "+5V", 2: "GND"}),
    ("C7", "100n", "C100n", {1: "+5V", 2: "GND"}),

    # --- drive opto (barrier part: LED Pi side, output port side) ---
    ("U5", "6N137", "DIP8", {2: "OPTO_TX_ANODE", 3: "GPIO12_TX",
                             5: "P_GND", 6: "P_TX_OUT", 7: "P_5V", 8: "P_5V"}),
    ("R7", "330", "R", {1: "+3V3", 2: "OPTO_TX_ANODE"}),
    ("C8", "100n", "C100n", {1: "P_5V", 2: "P_GND"}),
    ("JP1", "TX EN jumper", "HDR2", {1: "P_TX_OUT", 2: "P_CRX"}),

    # --- ADC (port side) + I2C isolator (barrier part) ---
    # ADS1115 (STEMMA QT rev, two 1x6 rows). A0/A1 tap the comparator input nodes (already
    # behind 100k, and both inputs are high-Z), so no separate ADC series resistors.
    ("A1", "ADS1115", "ADS1115", {"VIN": "P_5V", "GND": "P_GND", "SCL": "P_SCL", "SDA": "P_SDA",
                                  "ADDR": "P_GND", "ALRT": None, "AP": None, "AN": None,
                                  "A0": "P_SIG_A", "A1": "P_SIG_B", "A2": "P_ADC2", "A3": "P_ADC3"}),
    ("R10", "1M", "R", {1: "P_AC1", 2: "P_ADC2"}),
    ("R11", "47k", "R", {1: "P_ADC2", 2: "P_VMID"}),
    ("R12", "1M", "R", {1: "P_AC2", 2: "P_ADC3"}),
    ("R15", "47k", "R", {1: "P_ADC3", 2: "P_VMID"}),
    ("R16", "10k", "R", {1: "P_5V", 2: "P_VMID"}),
    ("R17", "10k", "R", {1: "P_VMID", 2: "P_GND"}),
    ("C9", "100n", "C100n", {1: "P_VMID", 2: "P_GND"}),
    ("A2", "ISO1540", "ISO1540", {"VCC1": "+3V3", "GND1": "GND", "SDA1": "GPIO2_SDA", "SCL1": "GPIO3_SCL",
                                  "VCC2": "P_5V", "GND2": "P_GND", "SDA2": "P_SDA", "SCL2": "P_SCL"}),
]

# Parts allowed to touch both domains (the isolation barrier).
BARRIER_PARTS = {"K1", "U1", "U3", "U4", "U5", "A2"}


def check():
    """Sanity checks that don't need KiCad: domains, single-pin nets, part count."""
    from collections import defaultdict
    nets = defaultdict(list)
    problems = []
    for ref, _val, _fp, pins in PARTS:
        doms = set()
        for pin, net in pins.items():
            if net is None:
                continue
            nets[net].append(f"{ref}.{pin}")
            doms.add("port" if net.startswith("P_") else "pi")
        if len(doms) > 1 and ref not in BARRIER_PARTS:
            problems.append(f"{ref} touches both domains but is not a barrier part")
        if ref in BARRIER_PARTS and len(doms) < 2:
            problems.append(f"{ref} is listed as a barrier part but touches only {doms}")
    for net, members in sorted(nets.items()):
        if len(members) < 2 and not net.startswith("GPIO") and net not in {"GND", "+5V", "+3V3"}:
            problems.append(f"net {net} has a single connection: {members}")
    return nets, problems


if __name__ == "__main__":
    nets, problems = check()
    print(f"{len(PARTS)} parts, {len(nets)} nets "
          f"({sum(n.startswith('P_') for n in nets)} port-side, {sum(not n.startswith('P_') for n in nets)} Pi-side)")
    for p in problems:
        print("PROBLEM:", p)
    if not problems:
        print("domain check OK: only barrier parts cross the isolation boundary")
