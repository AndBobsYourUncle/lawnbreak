---
title: Calendar
description: Subscribe to your watering schedule as a calendar in Apple Calendar or Home Assistant: two weeks ahead, and what watered over the last two.
order: 14
group: Sharing and connecting
---

The module publishes your watering as a calendar feed. Subscribe to it and your waterings sit next to everything else in your calendar, so you can see at a glance that the lawn waters before Saturday's party, not during it.

The calendar shows:

- **The next two weeks** of planned waterings, worked out from your programs, run order, pauses, rain delay and the controller's dial.
- **The last two weeks** of what actually watered, one event per watering.
- **Weather skips**, as all-day notes.

It updates as your schedule changes. Each calendar app checks the feed now and then, so a change may take a while to show up.

## Finding the calendar

In the app, go to **Settings** and tap **Calendar**, under **Smart watering**. Anyone with access to the controller can open it.

The calendar is only reachable on your home network. A calendar app needs to be on your Wi-Fi to fetch it.

## Apple Calendar

**On your iPhone or iPad**, tap **Subscribe on this iPhone**. Calendar opens and asks to subscribe. Tap **Subscribe**, then choose how it looks.

**On a Mac**, tap **Copy** next to **Link with its key** on your iPhone, or copy the link from the module's [web page](/docs/web-page) under **Settings** → **Calendar**. Then in the Calendar app, choose **File** → **New Calendar Subscription** and paste it. Set its location to **On My Mac**, so your Mac fetches it itself, rather than iCloud's servers, which can't reach your home network.

The link carries a key, which works like a password for the calendar. Treat it the same way: share it only with people you'd let see your schedule.

## Google Calendar

Google Calendar fetches subscribed calendars from Google's own servers, not from your phone. Those servers can't reach your home network, so a subscription in Google Calendar can't load the feed. Apple Calendar, which fetches from your own device, is the better choice.

## Home Assistant

Home Assistant can show the schedule through its built-in **Remote Calendar** integration.

1. In Home Assistant, go to **Settings** → **Devices & services** → **Add integration**, and choose **Remote Calendar**.
2. In the Lawnbreak app's **Calendar** screen, under **Home Assistant**, copy each value into Home Assistant: the **Calendar name**, the **Calendar URL**, the **Username** and the **Password**.

Use the calendar name exactly as the app gives it. The automation below relies on it.

### Keeping it current

Remote Calendar refreshes once a day by itself. To refresh it as soon as your schedule changes, add the automation the app gives you under **Keep it current**:

1. Copy the **Automation (YAML)** from the app.
2. In Home Assistant, go to **Settings** → **Automations**, create a new automation, then choose **⋯** → **Edit in YAML** and paste it.

It listens for the "schedule changed" event the controller sends over MQTT, so it needs the [Home Assistant](/docs/home-assistant) connection set up as well.

## Making a new key

If the link has gone somewhere it shouldn't, a manager or owner can tap **New key** at the bottom of the **Calendar** screen. The old link and the old Home Assistant login stop working at once. Subscribe again with the new link.

[Resetting access](/docs/sharing#starting-over) also gives the calendar a new key.
