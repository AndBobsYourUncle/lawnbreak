---
title: Features
description: Everything Lawnbreak does: watering from your phone, watch and Lock Screen, smarter schedules, weather skips, history and water use, sharing, remote access, Home Assistant and an open API.
class: features
lede: Lawnbreak does what Rain Bird's LNK2 does, then keeps going. Here's all of it.
---

## Local first {#local}

![The first screen: Looking for your Lawnbreak module, with a Try the demo button](app/welcome.png)

- **No account, no cloud.** The app finds the module on your Wi-Fi and talks to it directly. Your history and
  settings live on the module, and your schedules in the controller, not on anyone's server.
- **Keeps working when things go down.** The controller waters on its own schedule if the app, the module, your
  Wi-Fi or the internet is down.
- **A web page built into the module.** Any phone, tablet or computer, Android included, can water, edit programs
  and change settings in a browser. No app needed. [The web page](/docs/web-page)
- **Setup from the module's own Wi-Fi.** A new module puts up an open `Lawnbreak-` network: join it, pick your home
  Wi-Fi, done. [Getting started](/docs/getting-started)
- **Updates over Wi-Fi.** The app carries the module's firmware and updates it in about a minute.
- **A demo garden.** Try the whole app on a pretend controller before you build anything.

## Watering, from anywhere {#watering}

![The Today screen while Front lawn waters: a countdown ring, what's up next, and Stop and Next zone buttons](app/today-watering.png)

- **Water a zone, run a program, skip to the next zone, or stop.** From the app, Home Screen widgets, your Apple
  Watch, or Siri and Shortcuts: "Water a zone", "Run a program", "Stop watering", "Set a rain delay", "What's
  watering". [Watering](/docs/watering)
- **A live Lock Screen card** while it waters: which zone, what's next and when it's done. It
  goes away by itself when watering ends. [Lock Screen, widgets and watch](/docs/lock-screen-and-watch)
- **Apple Watch app and complications**, and **Lock Screen widgets**.
- **iPhone, iPad and Mac**, from the same app.
- **Several controllers at once.** Every controller at a glance, grouped by site, with actions across any selection:
  stop everything, or put a whole site on rain delay. [Several controllers](/docs/several-controllers)

## Smarter schedules {#schedules}

![The Programs tab: Lawns and Beds and veggies with their days and start times, and Run programs back to back](app/programs.png)

- **Programs with real names**, start times, watering days, run times for each zone and seasonal adjustment, all
  written to the controller itself. [Programs](/docs/programs)
- **Run order.** Chain programs back to back, so B starts when A ends. Change A's run times and B moves with it.
- **Overlaps in plain words**, like "Back lawn and Program D overlap on Mondays", with a one-tap fix.
- **Your area's watering rules.** Set the allowed days and no-watering hours once. Lawnbreak points out anything
  that breaks them and offers the fix, and copies the rules to your other controllers at the same site.
- **Fleet programs.** One schedule shared across several controllers.

## Weather and the unexpected {#weather}

![The Weather screen: the skip switch, where you are, and the rain, freeze and wind rules](app/weather.png)

- **Weather skips**, decided by the module itself before the day's first watering: after rain, before forecast rain, in a freeze or
  in high wind. Forecasts come from Open-Meteo, with no key or account. It works with every phone switched off.
  [Weather](/docs/weather)
- **Rain delay** for up to 14 days.
- **Keep the lawn dry.** "There's a party on Saturday." Say when, how long before it has to be dry, and which zones.
  The module skips just that watering and leaves your schedules alone, so there's nothing to put back afterwards.

## Knowing what happened {#history}

![History: time watered and water used this week, minutes per day, and each zone's share](app/history.png)

- **History of every watering**: from a schedule, the app or the controller's own buttons, and who started it.
  [History and water use](/docs/history)
- **Water use.** Give each zone a flow rate, from rough presets by sprinkler type or measured at your water meter,
  and see how much each run, each zone and the whole garden uses.
- **Alerts** on your phone through your own iCloud, end-to-end encrypted, with no Lawnbreak server: watering started
  and finished, nothing ran when it should have, the dial left on OFF, the controller out of reach, a weather skip.
  [Alerts](/docs/alerts)
- **Zone walk test.** Each zone runs for a couple of minutes while you walk the garden, mark it good or note a
  problem with a photo. [Walk test](/docs/walk-test)
- **Activity log.** Every change, and who made it.
- **A calendar feed** of what will water and what did, for Apple Calendar, Google Calendar or Home Assistant.
  [Calendar](/docs/calendar)

## Sharing, properly {#sharing}

![The Invite screen: Maria (gardener) as an Operator, limited to Flower beds and Veggie patch](app/invite.png)

- **Invite people with a link**, as an owner, manager, operator or viewer. [Sharing](/docs/sharing)
- **Limit someone to some zones**, like a gardener who only needs the front beds, and **set how long their access
  lasts**.
- **Phones are the keys.** Each phone holds its own key, so there are no passwords to leak. Remove a phone and its
  access ends.
- **iCloud sharing** to family, and an optional password for the module's web page.

## Remote access you own {#remote}

![Remote access: Reach Demo garden from anywhere, with your own private relay on a free Cloudflare account](app/relay.png)

- **End-to-end encrypted, away from home**, through a relay you choose. The app can set one up on your own free
  Cloudflare account in a few taps, or you can use Tailscale. The relay only ever passes along scrambled data, and
  nothing at home is opened to the internet. [Remote access](/docs/remote-access)

## Open to everything else {#open}

![The Home Assistant screen in the app: the MQTT broker's address, port, TLS and login](app/home-assistant.png)

- **Home Assistant, automatically.** Over MQTT with discovery, the controller appears by itself: a valve for each
  zone, program buttons, rain delay, what's watering, the next watering, events for automations, and water use in
  the Energy dashboard. [Home Assistant](/docs/home-assistant)
- **A documented HTTP API** with a live event stream, and **API keys** with roles, zones and an expiry, for
  Homebridge, Node-RED or your own scripts. [Integrations](/docs/integrations)
- **A probe for other controllers.** One button on the module's page asks a controller Lawnbreak doesn't support yet
  a few harmless questions, and writes a report that helps add support for it. [Compatibility](/compatibility)

## Hardware anyone can build {#hardware}

![The breadboard wiring: the XIAO, two optocouplers and three resistors, and three wires to the controller's 5-pin plug](breadboard-wiring.png)

- **The breadboard build:** no soldering, parts from Amazon, powered by a USB charger, about 30 minutes.
  [The build guide](/build/breadboard)
- **The soldered board:** about 15 through-hole parts, powered by the controller, about an hour. [The module kit](/build/kit)
- **Ready-made modules and kits** are on the way. [Get Lawnbreak](/build)
- **Open designs:** boards generated from code, with Gerbers, parts lists and guides, on
  [GitHub](https://github.com/AndBobsYourUncle/lawnbreak/tree/main/hardware).
