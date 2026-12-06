# Compatibility

Lawnbreak replaces the LNK2, so it can only work on controllers that take an LNK2. Rain Bird lists nine families.
They share the same 5-pin accessory port, but not the same way of talking over it, so each one needs testing.

**Does yours take an LNK2?** Rain Bird's rule: a compatible controller has the **Wi-Fi symbol on its front panel**.

## The list

### Home controllers, sold now

| Controller | Status | Model ID | Notes |
|---|---|---|---|
| **ESP-Me3** | ✅ **Works** | 9 | Tested on one controller (firmware 3.11.1): status, zones, programs, runs, rain delay, the clock |
| ESP-TM2 | 🛠 Needs firmware work | 5, 10, 266, 20 (reported) | Speaks only the slower 2400-bit Manchester link, with a different checksum and schedule format. The wiring is the same, so the breadboard build and kit should fit. [sjwright/rainbird-esphome](https://github.com/sjwright/rainbird-esphome) talks to it |
| TRU (TRU4I, TRU6I, TRU8O) | 🛠 Likely as the TM2 | 21 (reported) | Rain Bird's newest and cheapest. Same housing and accessory slot as the TM2, and sjwright's project lists its model ID among the TM2's, so it probably speaks the same way |
| ESP-RZXe | ❓ Untested | | Sold outside the US only. Zone-based programming rather than programs |

### Home controllers, older

| Controller | Status | Model ID | Notes |
|---|---|---|---|
| ESP-Me | ❓ Untested | | The Me3's predecessor. Only units built after Nov 2, 2016 take an LNK2; older ones need Rain Bird's "WiFi Enabled" front panel. Probably close to the Me3 |
| ESP-2Wire | ❓ Untested | | A two-wire home controller, on Rain Bird's LNK2 list. No longer on its site |

### Commercial controllers

| Controller | Status | Model ID | Notes |
|---|---|---|---|
| ESP-LXME2, LXME2 Pro | ❓ Untested | | Modular, 12 to 48 stations. Rain Bird added LNK2 support later than for the home models |
| ESP-LXIVM, LXIVM Pro | ❓ Untested | | Two-wire, up to 60 stations (Pro: more), with Smart Valve diagnostics |

The commercial controllers are expensive and have far more stations, flow sensing and features than the app shows
today. If you run one, a read-only report (below) is still very welcome: it tells us whether the link is the Me3's,
the TM2's or something new.

### Not compatible

| Controller | Why |
|---|---|
| ESP-RZX (no "e") | Doesn't take an LNK2. Its 5-pin port carries different signals |
| ARC, RC2 | Wi-Fi built in, with no accessory port |
| ST8-2.0, ESP-BAT-BT | Wi-Fi and Bluetooth timers, with no accessory port |

**Tested yours?** Please [report it](https://github.com/AndBobsYourUncle/lawnbreak/issues/new?template=controller-report.yml),
whatever happened. "It didn't connect" is useful too.

## Test your controller

This first test only **reads**. A module that hasn't been set up in the app never changes anything on the controller:
it does the LNK2's handshake, then asks the controller what it is and reads its zones and programs. Your controller
keeps watering on its own schedule throughout.

**You need** the [breadboard build](../hardware/breadboard/), flashed with the standard firmware. Use the breadboard
build, not the kit: it never touches the controller's 24 V AC, and it's isolated, so a laptop can power it at the
controller. Don't set it up in the app yet.

1. **Not during a watering.** Unplug the LNK2 from the controller's accessory port and keep it safe.
2. Plug in the breadboard build's 3-wire plug (see the guide, step 6). Power the XIAO from a USB charger or a laptop.
3. **Watch it**, either way:
   - **Phone or laptop on Wi-Fi:** join the module's own network, `Lawnbreak-` and four characters, and open
     **http://192.168.4.1/api/status**.
   - **Laptop on USB:** open a serial monitor on the XIAO's port (`idf.py monitor`, or any terminal at 115200).
     Each step of the handshake and every command is logged.
4. Give it **two minutes**, then note:
   - `state` and `error` from `/api/status` (or the last `state:` lines from the serial log)
   - `model`, `protocol` and `firmware`, if they're filled in
   - whether **http://192.168.4.1/api/programs** lists your programs
5. Unplug the module and put the LNK2 back.

**If it connected** (`"connected": true`), there's a second, optional step: set it up in the app, then start one zone
for one minute from the phone and check it stops by itself. This step **writes** to the controller: setup syncs
the controller's clock to your phone's time zone. Only do it if step 1 looked right.

**If it didn't connect**, your report still tells us where it stopped. The handshake's `error` says which step
failed. With a serial log, include the lines from `state: handshake` onwards.

## Going further

A controller that doesn't connect needs its link worked out. The [tap HAT](../hardware/tap-hat/) sits between the
controller and a working LNK2 and records both directions, and [`tools/tap/`](../tools/tap/) has the capture tools.
That's how the Me3 was done: see [`research/`](../research/). If you want to take on a model, open an issue first so
we can compare notes.
