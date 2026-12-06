---
title: Weather
description: Skip watering after rain, before rain, in a freeze or in wind, hold off with a rain delay, and keep the lawn dry for a party.
order: 4
group: Using Lawnbreak
---

Lawnbreak gives you three ways to stop watering when you don't want it: weather skip, which decides for you each day; rain delay, which you set by hand; and Keep the lawn dry, for a party or event.

## Weather skip

Weather skip stops a day's watering when it has rained, rain is on the way, it's about to freeze, or it's too windy.

The module makes the decision by itself, half an hour before the day's first watering. It doesn't need your phone, so it works with every phone switched off. If it decides to skip, it sets a one-day rain delay on the controller, which you'll also see on the controller's own screen. Zones you start by hand still water.

The forecast comes from Open-Meteo, a free weather service, with MET Norway as a fallback. You don't need an account or a key.

### Turn it on

Go to **Settings**, then **Weather skip**.

1. Under **Where**, set the location. Tap **Use iPhone's location**, or type a town or postcode and tap **Find**.
2. Turn on **Skip watering for the weather**. (It can't be turned on until there's a location.)

Only a rough location, to about a kilometre, is kept, on the controller. Once a day it's sent to the weather service to get the forecast.

![The Weather screen: the skip switch, where you are, and the rain, freeze and wind rules](app/weather.png)

### Choose when to skip

Under **Skip when**:

| Setting | What it does | Choices |
|---|---|---|
| **Rain** | Skips if this much rain fell in the past day, or this much is forecast for the next day. | 1 to 30 mm (0.1 to 1 in), 6 mm (0.25 in) to start with |
| **Freeze** | Skips if the next six hours will get this cold. | 4, 2, 0 or −2 °C (39, 36, 32 or 28 °F), 2 °C (36 °F) to start with |
| **Wind** | Skips if the next three hours will be this windy. | **Don't check**, or over 20, 30 or 40 km/h (12, 19 or 25 mph). Off to start with |

Units follow your iPhone's region settings.

### See what it would do today

Under **Today**, tap **Check now**. The app asks the module to look at the forecast without changing anything, and shows either **Would water** or **Would skip** with the reason, such as "8 mm of rain on the way". Underneath you'll see the past day's rain, the forecast, the low temperature and, if you check wind, the wind speed.

### When it skips

On a skipped day:

- the controller has a one-day rain delay,
- **History** shows **Skipped for the weather** with the reason,
- if you have [alerts](/docs/alerts) on, you get one saying it's skipping today's watering.

### Several controllers

If you have more than one controller, **Use these settings on other controllers…** copies the location, the skip settings and whether it's on. Each controller then checks its own weather each day.

## Rain delay

A rain delay holds off all scheduled watering for a number of days, from 1 to 14. On the **Today** tab, tap the **Rain delay** card and pick the days, or **No delay** to end it. See [Watering](/docs/watering#rain-delay).

You can also set or end one with Siri, a widget, or your Apple Watch. See [Lock Screen, widgets and Apple Watch](/docs/lock-screen-and-watch).

## Keep the lawn dry

Having a party on the lawn on Saturday? Keep the lawn dry skips the watering that would wet it, from a few hours before until it's over. It doesn't change any of your programs, so there's nothing to put back afterwards.

![A new Keep dry event: when it starts and ends, how long before it has to be dry, which zones, and what it will skip](app/keep-dry.png)

### Add an event

1. On the **Today** tab, tap **Keep the lawn dry**.
2. Tap **New event**.
3. Say what it is, such as "Party", and when it **Starts** and **Ends**.
4. Set **Dry from**: how many hours before the start it must be dry. Wet grass takes a few hours to dry, and 8 hours covers a morning watering before an afternoon party.
5. Set **Until**: when it ends, or a few hours after.
6. Under **Where**, choose what to keep dry: **The lawn**, another kind of zone you've marked, **Every zone**, or **Choose zones** to tick them yourself.
7. Check **It will skip**, which lists exactly which scheduled waterings will be skipped.
8. Tap **Save**.

To use **The lawn**, mark which zones are lawn first, in **Edit zones** on Today. See [Watering](/docs/watering#edit-zones).

Watering you start yourself still goes ahead during an event.

### During and after

The next event shows on the Keep the lawn dry card. While an event is on, Today says **Keeping dry**. When it's over, watering goes back to normal by itself.

To cancel an event, open **Keep the lawn dry** and swipe left on it, then tap **Remove**.

Adding and removing events needs manager access or higher.
