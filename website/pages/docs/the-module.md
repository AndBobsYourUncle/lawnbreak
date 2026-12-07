---
title: The module
description: Looking after the Lawnbreak module: updating its firmware, changing its Wi-Fi, its own setup network, the reset button, unplugging it, and the probe.
order: 16
group: The module
---

The module is the small board in your controller's accessory port. It talks to the controller, keeps your history and settings, and serves the app, the web page and Home Assistant. Most of the time you can forget it's there. This page covers the times you can't.

## Updating the firmware

Each version of the app carries the module firmware that goes with it. When your module is running something older, the app offers the update. You'll see a badge on the **Settings** tab.

1. Go to **Settings**. At the top, **Module update available** shows the firmware it's on now and the new version.
2. Tap **Update the module**.
3. Confirm with **Update**.

The app shows **Sending the update…**, then **Restarting…**, and the card turns into **Module updated**. It takes about a minute. The card goes away when you leave **Settings**. The module's current **Firmware** is always shown in the **Module** section further down.

- **You can put the phone down.** The screen stays on while the update runs, and if you lock the phone or switch apps, the app still finishes sending it.

- **Watering carries on.** The controller runs its own schedules while the module restarts.
- **It's safe.** The module checks the file is Lawnbreak firmware for its chip before installing it. If the new firmware doesn't run cleanly for its first minute, the module goes back to the old one by itself.
- **You need to be the owner, and at home**, on the same Wi-Fi as the module. Updates aren't offered through remote access.

If the app says the module is back but still on its old firmware, the update didn't take, and it's still running the old version safely. Try again. If it says the module hasn't come back yet, give it a minute and look again.

### From the web page or Home Assistant

Modules on firmware from December 2026 or later also check for new releases themselves, every 6 hours. Each release is signed, and the module only installs one that's signed by Lawnbreak and matches what was published.

- **On the web page:** go to **Settings** → **About**. When there's a new version, it says **Update available**. Tap **Install the update**. The module downloads it, checks it and restarts with it, in about a minute.
- **In Home Assistant:** the module's **Firmware** update shows in **Settings** → **Updates**, like any other device's, with what changed. Click **Install**. Home Assistant needs to be allowed at least **Water and stop**. See [Home Assistant](/docs/home-assistant).

The same safety applies: watering carries on, and if the new firmware doesn't run cleanly it goes back to the old one by itself.

The owner can also install a firmware file by hand: on the web page, **Settings** → **About** → **Update from a file…**. That's mostly for people who build their own.

## Changing its Wi-Fi

The module remembers one Wi-Fi network. To move it to another, such as a new router or a mesh network with a new name:

**While it's still on your old network**, use the module's [web page](/docs/web-page). Go to **Settings** → **Wi-Fi** → **Change network**, pick the new network, type its password and tap **Join**. The module tries it for up to 25 seconds. If it can't join, it stays on the network it had and tells you why. Once claimed, only the owner can do this.

**If the old network has already gone**, the module brings up its own network after two minutes without Wi-Fi (see below). Then either:

- in the app, go to **Settings** → **Add a controller** → **Set up a new Lawnbreak module** and follow the steps, as for a new module, or
- join its network from any device, open its page, and choose the new network there. Once the controller is claimed, this needs the web page password with owner access.

Your settings, history and people are all kept. Only the Wi-Fi changes.

## Its own Wi-Fi network

The module has its own open Wi-Fi network called **Lawnbreak-** and four characters, like **Lawnbreak-1A2B**. It's for setting up, and it's only there when needed:

- **A new module** puts it up straight away, because it has no network of yours yet.
- **A module that loses your Wi-Fi** for two minutes puts it up too, and keeps trying your network in the background. When your Wi-Fi comes back, it rejoins and the setup network goes away. A router restart needs nothing from you.

While you're connected to it, any web address you open shows the module's page. Its address on that network is `http://192.168.4.1`.

The network is open so anything can join it to set up. Your Wi-Fi password is never sent across it in the clear: the app and the page encrypt it to the module's own key first.

## Its name on your network

On your Wi-Fi, the module answers to `lawnbreak-1a2b.local`, where `1a2b` matches the end of its own network's name. The app finds it by itself, so you rarely need this, but it's handy for the [web page](/docs/web-page) and [integrations](/docs/integrations).

## The reset button

The module's small XIAO board has a **BOOT** button. Holding it for 10 seconds wipes the module and starts it over as new. It's the last resort, for a module you're giving away or can't get into any other way.

While you hold it, the board's small orange light blinks slowly, then quickly for the last 3 seconds. Let go before then if you change your mind.

**What it forgets:**

- its Wi-Fi network,
- everyone's access: phones, the web page password, API keys, invites,
- its settings: names, flow rates, weather skip, watering rules, alerts, Home Assistant, remote access, the calendar key,
- its history and activity log,
- its own key, so it's a new module as far as phones are concerned.

**What it keeps:** the controller's programs, because they live in the controller, not the module.

Afterwards it puts up its own network, ready to set up again. See [Getting started](/docs/getting-started).

> **Tip:** Lost phone, or forgot the web page password? You don't need the button. The dial-turn resets in [Sharing](/docs/sharing#if-you-lose-your-phone) and [The web page](/docs/web-page#forgot-the-password) keep your history and settings.

## Unplugging it

The controller doesn't depend on the module. It keeps its programs, its front panel works as normal, and it waters on schedule whether the module is plugged in, unplugged, restarting or without Wi-Fi.

Unplug and plug in the module when nothing is watering. When you plug it back in, it reconnects by itself and picks up where it left off. Its history won't include anything that watered while it was unplugged.

You can put the original Wi-Fi module back at any time. Your programs are in the controller, so they're all still there. Names, history and other settings stay on the Lawnbreak module, ready for when you plug it back in.

## Controllers Lawnbreak doesn't support yet

Lawnbreak works with the Rain Bird ESP-Me3. Other controllers that take the same Wi-Fi module may talk differently. See [Compatibility](/compatibility) for where each stands.

If the module can't reach your controller, its web page offers a **probe**: a few read-only questions, the same ones the original module asks when it starts, plus its model, firmware and zones. It never changes anything on the controller, and the report holds nothing personal.

1. Open the module's [web page](/docs/web-page). If it can't reach the controller, the **Today** tab says so and offers **Run the probe**. Otherwise it's in **Settings** → **About** → **Probe the controller…**.
2. Wait about ten seconds.
3. Tap **Copy the report** and paste it into a controller report on GitHub. There's a link right below it.

The probe pauses the module's normal connection to the controller for two minutes, then it reconnects by itself. If a controller never answers, the module also runs a probe by itself, and the page shows it when you open it.

If you'd like to go further and help add support, with or without an AI assistant on your computer, see [Onboarding a controller](https://github.com/AndBobsYourUncle/lawnbreak/blob/main/docs/onboarding-a-controller.md).
