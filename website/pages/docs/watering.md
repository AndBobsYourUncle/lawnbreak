---
title: Watering
description: Use the Today screen to see what's watering, start and stop zones, run a program, name your zones and set a rain delay.
order: 2
group: Using Lawnbreak
---

The **Today** tab is where you water by hand and see what your controller is doing right now. It shows one controller at a time, named at the top.

## The connection line

The small line at the very top of Today tells you whether what you see is live.

| It says | What it means |
|---|---|
| **Live** | The app is connected to the module, and the module to the controller. |
| **Live · via relay** | Connected from away from home, through remote access. |
| **Connecting…** or **Reconnecting…** | The app is reaching the module. This usually takes a moment, for example when you come back to the app. |
| **Looking for** your controller **· last known state** | The app is searching your network for the module. |
| **Offline · showing last known state** | The app can't reach the module. The screen is dimmed and shows what it last knew. |
| **Module can't reach the controller** | The module is on your Wi-Fi but isn't hearing from the controller. Check it's plugged in and the controller has power. |

When there's an info symbol next to the words, tap the line to see why.

Your controller keeps watering on its own schedule whatever this line says. The app only needs a connection to change things.

## The big card

The card under the connection line shows the most useful thing right now.

- **Next watering**: when the next scheduled watering is, which program, and how long it runs.
- **Rain delay**: a rain delay is on, and how many days until watering resumes.
- **Keeping dry**: a [Keep the lawn dry](/docs/weather#keep-the-lawn-dry) event is on for the whole garden.
- **Controller is off**: the dial on the controller is set to OFF, so nothing scheduled will water.
- **All quiet**: nothing is scheduled.

### While a zone is watering

When something is watering, the card turns blue and shows **Watering now**, with:

- the zone's name and a countdown ring for the time left,
- which program is running, or **Manual run** if someone started the zone by hand,
- **Up next**, listing the zones still to come in this run.

Two buttons sit underneath:

- **Stop** ends the watering straight away. Nothing else in the run waters.
- **Next zone** ends the current zone early and moves on to the next one in the run.

![Today while Front lawn waters: the countdown ring, Up next, Stop and Next zone](app/today-watering.png)

## Water a zone

Your zones are listed under **Zones**, as cards. A zone that's watering turns blue and shows its time left.

1. Tap a zone.
2. Pick how many minutes: 1, 2, 3, 5, 10, 15, 20, 30, 45 or 60. The app remembers your last choice.
3. Tap **Water for** (the button shows the minutes).

If something is already watering, your zone goes after it.

If the app is still connecting, it says so under the button and sends the request as soon as the controller answers.

### More options for a zone

Touch and hold a zone card for more:

- **Water…** opens the same minutes sheet.
- **Rename…** gives the zone a name. Leave it empty to go back to "Zone 3" and so on.
- **Hide (not in use)** hides a zone you don't use. **Show this zone** brings it back.
- **Waters** sets what the zone waters, such as Lawn or Beds.
- **Flag a problem…** notes something wrong with the zone. See [Walk test](/docs/walk-test).

## Run a program

To run a whole program now, open the **Programs** tab, tap the program, and tap **Run Program A now** (with your program's letter). Confirm with **Run now**. It waters every zone in the program once, using its run times.

You can also ask Siri to run a program. See [Lock Screen, widgets and Apple Watch](/docs/lock-screen-and-watch).

## Edit zones

**Edit zones**, next to the **Zones** heading, lets you set up every zone in one list.

- **Names.** Type a name for each zone, like "Front lawn" or "Veg beds". Names are stored on the module, so every phone and the module's web page see them.
- **Kind.** Tap **Kind** at the end of a row to say what the zone waters: **Lawn**, **Beds**, **Planters**, **Drip** or **Trees**, or make your own with **New kind…**. This lets [Keep the lawn dry](/docs/weather#keep-the-lawn-dry) keep just the lawn dry.
- **Hide.** Tap the eye to hide a zone you don't use.

Tap **Save** when you're done.

Hidden zones drop out of the zone list and the walk test, and out of the program editor unless a program still waters them. A line under the zones says how many are hidden. Tap it to show them for a moment. A hidden zone still appears if it starts watering from the controller.

## Rain delay

A rain delay holds off all scheduled watering for a number of days. Use it after a good soaking, or when you'll be away and the garden doesn't need water.

Tap the **Rain delay** card and choose **1 day**, **2 days**, **3 days**, **5 days**, **7 days** or **14 days**. To end it early, choose **No delay**.

The controller keeps the delay itself, so you'll see it on the controller's own screen too. When the delay is over, watering goes back to normal by itself.

Weather skip uses a one-day rain delay when it decides to skip. See [Weather](/docs/weather).

## More on Today

Below your zones are two more cards:

- **History**: what's watered in the last 7 days. See [History and water use](/docs/history).
- **Walk test**: run each zone briefly and check it works. See [Walk test](/docs/walk-test).

## If you have more than one controller

Use the **Switch controller** button at the top of Today, Programs and Settings to move between them. The **Fleet** tab shows them all at once. See [Several controllers](/docs/several-controllers).
