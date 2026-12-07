---
title: How it works
description: For the curious: how the module talks to the controller, where your schedules and history are kept, how privacy and encryption work, and the licence.
order: 18
group: The module
---

This page is for anyone who wants to know what's going on underneath. You don't need any of it to use Lawnbreak.

## On the accessory port

Compatible Rain Bird controllers have a 5-pin accessory port for a Wi-Fi module. The Lawnbreak module plugs in there and does that job, speaking the controller's own language over the port.

- **Starting a session.** The module opens a session the way the original module does: a short handshake over a slow signalling link, then a switch to a faster serial link.
- **Polling.** From then on, the module keeps asking the controller what it's doing: which zone is running and for how long, the run queue, the rain delay, the dial position and its clock. That's why the app's countdown moves every second.
- **Reading programs.** It reads the controller's programs when it connects, then once a minute, so changes made at the front panel show up in the app within about a minute.
- **Writing.** When you change something, the module sends it to the controller and waits for the controller to confirm, then reads it back. If the controller refuses, you see the error.
- **Keeping the clock right.** The module gets the time from the internet and, every 10 minutes, compares it with the controller's clock. If they're more than 90 seconds apart, it sets the controller's clock, never in the middle of watering. You can turn this off under **Settings** → **Controller** → **Keep the clock right**.

Signals pass between the module and the controller through optocouplers, small parts that carry a signal across a gap with light. The build guides explain the details: see [Build](/build).

## Who does what

The controller stays in charge of watering. Lawnbreak adds to it, but never replaces it.

| | The controller | The module |
|---|---|---|
| Runs the valves | Yes | No. It asks the controller. |
| Runs the schedules | Yes, on its own | No |
| Keeps working if the other is unplugged | Yes | It waits and reconnects |
| Weather skip | | Decides each morning, then sets a one-day rain delay on the controller |
| Run order | | Works out the follow-on start times and writes them to the controller |
| Pausing a program | | Keeps the start times and clears them on the controller until you resume |
| Keep the lawn dry | | Skips just those waterings as they start, without changing the schedule |
| History and alerts | | Watches every watering, however it started |

Because the schedules are written into the controller itself, the controller runs them whether or not the module is there.

## Where things are kept

**In the controller:** the programs themselves: their days, start times, run times and seasonal adjust. Also the rain delay and the clock.

**On the module:**

- names for the controller, zones and programs, and what each zone waters,
- flow rates and problem notes,
- the history of every watering, up to the last 4,000 zone runs,
- the activity log of changes and who made them,
- weather skip, watering rules, run order, paused programs and keep-dry events,
- who has access, the web page password (stored in a form that can't be turned back into the password), API keys (only a fingerprint),
- the Home Assistant, calendar, alerts and remote access settings,
- its own key.

Because these are on the module, every phone sees the same names and history.

**On your devices:** each device's own key, sites and groups for organising several controllers, fleet program schedules, and walk-test photos.

**In your iCloud:** only if you use them, the alerts (encrypted), and the requests that add your own devices or people you've shared with.

## Privacy

There are no Lawnbreak servers. Nothing you do goes to us.

- **No accounts.** You don't sign up for anything. Your devices hold keys, and the module keeps a list of which keys may do what.
- **Signed requests.** Every request from a phone is signed with that phone's key. The module checks the signature and the person's role and zones before doing anything. Each signature works only once, so a recorded request can't be replayed.
- **End-to-end encryption away from home.** Through a [relay](/docs/remote-access), your phone and the module set up an encrypted session between themselves. The relay only passes scrambled data. Each session uses fresh keys, so even a recording of it can't be opened later.
- **Alerts through your own iCloud.** The module seals each alert so that only your devices can open it, then hands it to Apple's iCloud to deliver. Apple, other Lawnbreak users and Lawnbreak itself see only scrambled bytes. See [Alerts](/docs/alerts).
- **Weather** comes from Open-Meteo, with MET Norway as a fallback. The module sends only your location, rounded to about 1 km. No key or account is needed.
- **The app** has no tracking or analytics.

The few things that go to the internet, all optional except the clock: the forecast, alerts, your relay, and the time.

## Open source and licence

All of Lawnbreak is public: the module's firmware, the app, the relay, the board designs and the build guides, on [GitHub](https://github.com/AndBobsYourUncle/lawnbreak).

Lawnbreak is **open source**. Anyone may use, build, change and sell it, including commercially.

- **Software** (firmware, app, relay, tools) is under the Apache License 2.0.
- **Hardware designs** (board files, schematics, BOMs) are under the CERN Open Hardware Licence v2, Weakly Reciprocal (CERN-OHL-W 2.0). If you sell or share a board made from a changed design, share your changes to the design.
- **Documentation** is under CC BY 4.0.
- **The Lawnbreak name and logo** aren't licensed, so only the project's own boards and kits are sold as Lawnbreak. You're welcome to sell your own builds under your own name, and saying yours is "based on Lawnbreak" is fine.

The details are in [LICENSE.md](https://github.com/AndBobsYourUncle/lawnbreak/blob/main/LICENSE.md).

The work on the controller's protocol builds on public research by others in the community. The project's [references](https://github.com/AndBobsYourUncle/lawnbreak/blob/main/docs/references.md) say who found what.

Lawnbreak isn't affiliated with or endorsed by Rain Bird. Rain Bird and ESP-Me3 are Rain Bird Corporation's trademarks, used here only to say what Lawnbreak works with.
