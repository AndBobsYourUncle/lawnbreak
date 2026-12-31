# Compatibility

Lawnbreak replaces the LNK2, so it can only work on controllers that take an LNK2. Rain Bird lists nine families.
They share the same 5-pin accessory port, but not the same way of talking over it, so each one needs testing.

**Does yours take an LNK2?** Rain Bird's rule: a compatible controller has the **Wi-Fi symbol on its front panel**.

## Where each one stands

Support comes in stages. Each one is a box someone can tick, and most need nothing more than the
[breadboard build](../hardware/breadboard/) and a few minutes at the controller.

| Stage | What it means |
|---|---|
| **Probed** | Someone ran the probe on a real one and shared the report |
| **Connects** | The module opens a session and keeps it |
| **Runs** | Status, starting and stopping zones, rain delay |
| **Programs** | Reading and changing the schedules |

✅ confirmed on a real controller · 🧪 firmware written, needs someone to try it · 🔍 we have a good guess · — not yet

### Home controllers, sold now

| Controller | Talks like | Probed | Connects | Runs | Programs | Notes |
|---|---|---|---|---|---|---|
| **ESP-Me3** | itself | ✅ | ✅ | ✅ | ✅ | Model 9. Tested on one controller (firmware 3.11.1). [Its probe report](../research/probe-reports/esp-me3.json): it answers on the slow link too, before the switch |
| ESP-TM2 | 🔍 TM2 | — | — | — | — | Model 5, 10, 266 or 20 (reported). The handshake is the Me3's, then it stays on the slow 2400-bit link, with its own schedule format. [sjwright/rainbird-esphome](https://github.com/sjwright/rainbird-esphome) talks to it. The breadboard build and kit should fit unchanged |
| TRU (TRU4I, TRU6I, TRU8O) | 🔍 TM2 | — | — | — | — | Model 21 (reported). Rain Bird's newest and cheapest, in the TM2's housing. From $68: the cheapest way to own a test controller |
| ESP-RZXe | ? | — | — | — | — | Sold outside the US only. Zone-based programming rather than programs |

### Home controllers, older

| Controller | Talks like | Probed | Connects | Runs | Programs | Notes |
|---|---|---|---|---|---|---|
| ESP-Me | 🔍 Me3? | — | — | — | — | The Me3's predecessor. Only units built after Nov 2, 2016 take an LNK2; older ones need Rain Bird's "WiFi Enabled" front panel |
| ESP-2Wire | ? | — | — | — | — | A two-wire home controller on Rain Bird's LNK2 list, no longer on its site |

### Commercial controllers

| Controller | Talks like | Probed | Connects | Runs | Programs | Notes |
|---|---|---|---|---|---|---|
| ESP-LXME2, LXME2 Pro | ? | — | — | — | — | Modular, 12 to 48 stations. Model 12 (pyrainbird) |
| ESP-LXIVM, LXIVM Pro | ? | — | — | — | — | Two-wire, up to 60 stations, with Smart Valve diagnostics. Models 13 and 14 (pyrainbird) |

The commercial controllers have far more stations, flow sensing and features than the app shows today. A probe
report from one is still very welcome: it tells us whether the link is the Me3's, the TM2's or something new.

### Not compatible

| Controller | Why |
|---|---|
| ESP-RZX (no "e") | Doesn't take an LNK2. Its 5-pin port carries different signals |
| ARC, RC2 | Wi-Fi built in, with no accessory port |
| ST8-2.0, ESP-BAT-BT | Wi-Fi and Bluetooth timers, with no accessory port |

## How to help

Pick whichever fits. Each one moves a controller along the table.

1. **Run the probe** (10 minutes, no code). Build the [breadboard build](../hardware/breadboard/), plug it in where
   the LNK2 goes, open the module's page, press **Run the probe**, and paste the report into a
   [controller report](https://github.com/AndBobsYourUncle/lawnbreak/issues/new?template=controller-report.yml).
   It only asks questions. Even "nothing heard" is useful.
2. **Map your controller** (an afternoon, with or without an AI agent). Follow
   [`onboarding-a-controller.md`](onboarding-a-controller.md): the module's debug API lets you, or a Claude on your
   laptop, ask the controller anything over Wi-Fi and write down what it says.
3. **Write the support** (code). The same doc ends with where the code goes, and the simulator has a TM2-like mode
   to build against. Open an issue first so we can compare notes.

## Run the probe

**You need** the [breadboard build](../hardware/breadboard/), flashed with the standard firmware. Use the breadboard
build, not the kit: it never touches the controller's 24 V AC.

1. **Not during a watering.** Unplug the LNK2 from the controller's accessory port and keep it safe.
2. Plug in the breadboard build's 3-wire plug (the guide's step 6) and power the XIAO from a USB charger.
3. Press the module's button twice, quickly. On your phone or laptop, join its own Wi-Fi, `Lawnbreak-` and four characters. Its page opens by itself
   (or go to **http://192.168.4.1**).
4. If the module can't reach the controller, the page says so and offers **Run the probe**. (Otherwise it's in
   Settings → About → **Probe the controller**.) It takes about ten seconds. If you wait a few minutes first, the
   module runs one by itself and shows it when you open the page.
5. Press **Copy the report** and paste it into a
   [controller report](https://github.com/AndBobsYourUncle/lawnbreak/issues/new?template=controller-report.yml).
6. Unplug the module and put the LNK2 back.

The probe sends only what an LNK2 sends when it starts, plus three questions: model, firmware and zones. It never
changes anything on the controller, and the report holds nothing personal.

## Going further

A controller whose handshake or signalling is new needs an LNK2 watched while it talks, which needs a listener that
doesn't load the line: the [tap HAT](../hardware/tap-hat/) and [`tools/tap/`](../tools/tap/). That's how the Me3 was
done: see [`research/`](../research/). [`onboarding-a-controller.md`](onboarding-a-controller.md), step 4, has more.
