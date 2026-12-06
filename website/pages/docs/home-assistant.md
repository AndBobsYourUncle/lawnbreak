---
title: Home Assistant
description: Connect Lawnbreak to Home Assistant over MQTT: the controller appears as a device by itself, with valves, buttons, sensors, a calendar and water use.
order: 13
group: Sharing and connecting
---

Lawnbreak connects to Home Assistant through MQTT, the messaging system Home Assistant already uses for lots of devices. Once it's connected, your controller appears in Home Assistant by itself as a device, with a valve for each zone, a Stop button, the rain delay, what's watering and more. There's no custom integration to install, and everything stays on your home network.

## What you need

- Home Assistant with the **MQTT** integration set up. Most people use the **Mosquitto broker** add-on. You'll find it in Home Assistant under **Settings** → **Devices & services** → **MQTT**.
- A user name and password for the broker. A user just for Lawnbreak is best.
- To be the controller's owner in the Lawnbreak app.

## Setting it up

1. In the Lawnbreak app, go to **Settings** and tap **Home Assistant**, under **Smart watering**.
2. Under **MQTT broker**, fill in:
   - the broker's **Address**, such as `192.168.1.10` or `homeassistant.local`,
   - the **Port**: `1883` normally, or `8883` with **Encrypted (TLS)** turned on,
   - the **User name** and **Password**.
3. Tap **Connect**.

![The Home Assistant screen in the app: the MQTT broker's address, port, TLS and login](app/home-assistant.png)

After a few seconds the top of the screen shows **Connected**, and a device named after your controller appears in Home Assistant, under the MQTT integration.

The password stays on the module. The app never shows it again, and the module never sends it back.

## Choosing what Home Assistant can do

Home Assistant gets its own access, like a person. Under **What it can do**:

- **Home Assistant may**: **Only watch**, **Water and stop**, or **Water, stop and change programs**.
- **All zones**: turn it off to pick only some zones. Home Assistant won't see the others.
- **Valves run**: how long a zone waters when you open its valve from Home Assistant, from 1 to 120 minutes. 10 minutes to start with.

Changes save as you make them. Anything Home Assistant does shows as **Home Assistant** in the app's activity log and in the history.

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
| **Next watering** | When the next scheduled watering starts, with the program and zones. |
| **Dial on AUTO** | On when the controller's dial is on AUTO. |
| **Controller connected** | Whether the module can reach the controller. |
| **Weather skip** | Off, or what the weather check decided. |
| **Water used** | Total litres, for the Energy dashboard. Only when zones have flow rates. |
| **Zone problems** | How many zones have a problem noted, with the notes. |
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

## Pausing or removing the connection

- To pause it, turn off the switch at the top of the Home Assistant screen. Home Assistant can't see or control the controller while it's off, and your settings are kept.
- To change the broker, tap **Edit** under **Broker**, then **Save and reconnect**.
- To remove it, tap **Forget this connection**. Home Assistant loses the device, and the module forgets the broker and its password.

## If it won't connect

The screen shows **Not connected** with the reason underneath. If it's still not connected after 15 seconds, the app asks whether the controller's network can reach the broker. Check:

- the broker's address and port, and that the user name and password work,
- that the module and Home Assistant are on the same network. A broker on a separate network segment, such as a different VLAN, can drop the connection every minute or so, so entities keep going **Unavailable**. Using the broker's address on the module's own network fixed this when it was seen.
- If the app says the module needs an update for Home Assistant, update it first. See [The module](/docs/the-module#updating-the-firmware).

The full technical reference, with every MQTT topic, is in [docs/home-assistant.md](https://github.com/AndBobsYourUncle/lawnbreak/blob/main/docs/home-assistant.md) on GitHub.
