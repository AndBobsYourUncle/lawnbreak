---
title: Home Assistant
description: Add Lawnbreak to Home Assistant: it's discovered by itself, you paste its key, and the controller appears as a device with valves, buttons, sensors, a calendar and water use. No broker needed.
order: 13
group: Sharing and connecting
---

Home Assistant finds a Lawnbreak module by itself. You paste its key once, and your controller appears as a device, with a valve for each zone, a Stop button, the rain delay, what's watering and more. There's no custom integration and no MQTT broker to set up, and everything stays on your home network.

Behind the scenes the module speaks the same encrypted protocol as ESPHome devices, so Home Assistant adds it through its built-in **ESPHome** integration. If you'd rather use MQTT, that works too: see [Using MQTT instead](#using-mqtt-instead).

## Adding it

1. Open the module's [web page](/docs/web-page) as the owner, go to **Settings**, and find **Home Assistant**. Copy the **encryption key**.
2. In Home Assistant, open **Settings** → **Devices & services**. Your controller shows under **Discovered**, named after it. Click **Add**.
3. When Home Assistant asks for the encryption key, paste it and submit.

The controller appears as a device under the ESPHome integration a moment later.

If it isn't listed under Discovered, add it by hand: **Add integration** → **ESPHome**, with the module's address (such as `lawnbreak-1a2b.local`) and port `6053`. Home Assistant then asks for the key.

The module needs firmware from December 2026 or later for this. See [updating the module](/docs/the-module#updating-the-firmware).

## Choosing what Home Assistant can do

Home Assistant gets its own access, like a person. On the module's web page, under **Home Assistant**:

- **Home Assistant may**: **Only watch**, **Water and stop**, or **Water, stop and change programs**. **Water and stop** to start with.
- **Valves run**: how long a zone waters when you open its valve from Home Assistant, from 1 to 120 minutes. 10 minutes to start with.

Tap **Save**. Home Assistant reconnects by itself and picks up the change. Anything Home Assistant does shows as **Home Assistant** in the activity log and in the history.

Firmware updates show up in Home Assistant too: the module's **Firmware** entity appears in **Settings** → **Updates** when there's a new release, and **Install** updates it. See [Updating the firmware](/docs/the-module#updating-the-firmware).

**New key** makes a new key and disconnects Home Assistant until you give it the new one. Turning off **Home Assistant can find and connect to it** stops it from connecting at all. Resetting access at the controller also makes a new key.

## What appears in Home Assistant

One device per controller, with these entities:

| Entity | What it does |
|---|---|
| A **valve** for each zone | Open waters the zone for the **Valve run length**. Close stops it. Named after the zone. |
| **Stop watering** | A button that stops whatever is running. |
| **Run** *program* | A button for each program. Only when Home Assistant has every zone. |
| **Rain delay** | A number from 0 to 14 days. |
| **Valve run length** | How long a valve opened from Home Assistant runs. |
| **Watering** | The zone watering now, or Idle. |
| **Time left** | Time left on the current zone. |
| **Next watering** | When the next scheduled watering starts. |
| **Dial on AUTO** | On when the controller's dial is on AUTO. |
| **Controller connected** | Whether the module can reach the controller. |
| **Weather skip** | Off, or what the weather check decided. |
| **Water used** | Total litres, for the Energy dashboard. Only when zones have flow rates. |
| **Zone problems** | How many zones have a problem noted. |
| *Zone* **last watered** | When each zone last watered. Turned off at first: turn on the ones you want. |
| **Watering** event | Fires when watering starts, finishes or is skipped, and when the schedule changes. Handy for automations. |
| **Skip for the weather** and **Pause** *program* | Switches. Only with **Water, stop and change programs**. |

With **Only watch**, each zone appears as a sensor instead of a valve, and there are no buttons.

## Automations

The **Watering** event is the easiest thing to build on. It fires with one of these types:

- `started` and `finished`, for each watering,
- `skipped`, when the weather or a keep-dry event skips a watering,
- `schedule_changed`, when programs change.

For example, you could flash a light when the back lawn starts, or send a message to your phone when a weather skip happens.

## Water use in the Energy dashboard

Home Assistant's **Energy** dashboard can track water, and Lawnbreak's **Water used** sensor fits straight in.

1. In the Lawnbreak app, give your zones flow rates. Open **History** from **Today** and tap **Add flow rates to see water use**. See [History](/docs/history).
2. In Home Assistant, open the Energy settings and add **Water used** as a water source.

Water used is an estimate, from each zone's flow rate and how long it ran.

## The calendar

Home Assistant can also show your watering schedule as a calendar, through its built-in **Remote Calendar** integration. The calendar shows the next two weeks of planned waterings and the last two weeks of what actually watered. Setting it up is on the [Calendar](/docs/calendar#home-assistant) page.

## Using MQTT instead

If you already run an MQTT broker, Lawnbreak can connect to it and appear through Home Assistant's **MQTT** integration instead, with the same entities. Use one or the other, not both, or the controller shows up twice.

You'll need the broker's address and a user name and password for it. A broker user just for Lawnbreak is best.

1. In the Lawnbreak app, go to **Settings** and tap **Home Assistant**, under **Smart watering**. Or, on the module's web page, open **Use MQTT instead** under **Home Assistant**.
2. Fill in the broker's **Address**, such as `192.168.1.10` or `homeassistant.local`, the **Port** (`1883` normally, or `8883` with **Encrypted (TLS)** turned on), and the **User name** and **Password**.
3. Tap **Connect**.

![The Home Assistant screen in the app: the MQTT broker's address, port, TLS and login](app/home-assistant.png)

After a few seconds it shows **Connected**, and the device appears under the MQTT integration. The password stays on the module, and it's never shown again. Over MQTT, **Next watering** also carries the program and zones, and **Zone problems** carries the notes.

To pause MQTT, turn off the switch at the top of the app's Home Assistant screen. To remove it, tap **Forget this connection**.

## If it won't connect

- **Not under Discovered:** Home Assistant and the module need to be on the same network for discovery. Add it by hand instead, as under [Adding it](#adding-it).
- **"Invalid encryption key":** copy the key again from the web page. Someone may have made a new one, or reset access at the controller.
- **Entities go Unavailable:** the module is off the network, or it restarted. They come back by themselves.
- **MQTT not connected:** the app or the page shows the reason. Check the broker's address and port and the login. A broker on a separate network segment, such as a different VLAN, can drop the connection every minute or so; using the broker's address on the module's own network fixed this when it was seen.

The full technical reference, with the protocol and every MQTT topic, is in [docs/home-assistant.md](https://github.com/AndBobsYourUncle/lawnbreak/blob/main/docs/home-assistant.md) on GitHub.
