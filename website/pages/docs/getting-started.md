---
title: Getting started
description: What you need for Lawnbreak, how to plug the module in, and how to set it up and claim it from the app.
order: 1
group: Using Lawnbreak
---

Lawnbreak has two parts. The **module** is a small board that plugs into your sprinkler controller, in the port where a Wi-Fi module goes. The **app** runs on your iPhone, iPad, Mac and Apple Watch, and talks to the module over your home Wi-Fi. There's no account to make and no cloud service in between.

The controller still does the watering. It keeps its own programs and its front panel works as before. If you unplug the module, the controller carries on with its schedule.

## What you need

- **A module.** You can build one yourself: see [Build](/build). Premade modules and kits are coming soon.
- **A compatible controller.** Lawnbreak works with the Rain Bird ESP-Me3. For other models, see [Compatibility](/compatibility).
- **The app.** It's free [on the App Store](https://apps.apple.com/app/id6843084256). You can also build it yourself: see [Build the app](/build/app).
- **Your home Wi-Fi name and password**, and a Wi-Fi signal where the controller is.

> **Tip:** No module yet? You can try the whole app first with the demo garden. See [Try the demo](#try-the-demo) below.

## Plug in the module

Do this when nothing is watering.

1. If the controller has a Wi-Fi module in its accessory port, unplug it and keep it somewhere safe. It goes back in if you ever remove Lawnbreak.
2. Push the module's plug onto the port's pins. It only fits one way.
3. Power the module. A module powered by USB goes into its charger. A module that takes its power from the controller needs nothing else.
4. Give it about half a minute to start.

Follow the guide for the module you built, as it has the exact steps and checks for that board. Two rules apply to every build:

- Never put a wire in the two end slots of the plug. They carry the controller's 24 V AC.
- If your module is powered by the controller, never connect it to a computer by USB while it's plugged into the controller. Update or flash it on the bench, then fit it.

## Set up the module

A new module, or one that has been reset, starts its own open Wi-Fi network called **Lawnbreak-** followed by a few letters. The app joins that network for a moment to give the module your home Wi-Fi details. Your Wi-Fi password is sent encrypted to the module's own key.

Stand near the controller with your iPhone, then:

1. Open Lawnbreak and go to **Settings**, then **Add a controller**.
2. Tap **Set up a new Lawnbreak module**.
3. On the **New module** screen, tap **Find it**. iPhone asks before it joins the module's network. Allow it.
4. You'll see a list of the networks the module can see. Pick your home Wi-Fi, or type a name under **Another network**.
5. Enter the Wi-Fi password and tap **Join** (the button shows your network's name).
6. Wait while the app sends the password, the module joins your Wi-Fi, and your iPhone goes back to your home network and finds the module there. This takes up to a minute or two.
7. When it says the module is set up and added, tap **Done**.

The app also sets the controller's clock to your iPhone's time zone during setup.

### If setup doesn't finish

- **"Couldn't find a Lawnbreak- network."** Check the module is plugged in and powered, wait half a minute, and tap **Find it** again.
- **"Joined, but the module didn't answer."** Try again in a moment.
- **It joined your Wi-Fi, but iPhone hasn't found it there yet.** Make sure your iPhone is back on the same Wi-Fi. The module will appear under **Found on this network**.
- If the module's Wi-Fi signal is weak where the controller is, the module may drop off now and then.

## Claim it as yours

Until you claim a controller, anyone on your Wi-Fi can control it. Claiming makes your iPhone the owner. After that, only phones you invite can control it, each with its own role.

To prove you're standing at the controller, you turn its dial to OFF and back to AUTO. Watering isn't affected, and your schedules stay as they are.

1. Go to **Settings**. In the **Access** section, tap **Claim this controller**.
2. Enter your name. It's shown to anyone you invite, and in the activity log.
3. Tap **Start**.
4. When the app says **Turn the dial to OFF**, turn the controller's dial to OFF.
5. When it says **Now back to AUTO**, turn the dial back to AUTO.

You have 2 minutes. When it works you'll see **It's yours**. If the time runs out, nothing changes: tap **Try again**.

## Adding a controller that's already on your network

The app looks for Lawnbreak modules on your Wi-Fi by itself.

- **Your first one** is added automatically, and opens on the **Today** tab.
- **More than one?** The app shows a **Fleet** tab once you have a second controller, or once it finds one you haven't added. Modules it finds appear under **Found on this network**, each with an **Add** button.
- **By address:** in **Settings**, tap **Add a controller**, type the module's address under **By address**, and tap **Add**. You can give it a site name too, such as the name of the property.

If someone else already owns the controller, ask them for an invite link. Open the link on your iPhone to join. See [Sharing](/docs/sharing).

## Try the demo

The demo garden is a pretend controller with six zones and two programs. It runs inside the app, so you can try watering, programs, history and the walk test before you have a module.

When the app hasn't found a controller, it shows **Looking for your Lawnbreak module** with a **Try the demo** button. Tap it, and the demo garden opens on **Today**.

![The first screen: Looking for your Lawnbreak module, with a Try the demo button](app/welcome.png)

Some things need a real module because they reach outside the app: weather skip, the calendar, Home Assistant, alerts, sharing with other people, the web page and remote access. These are greyed out in the demo.

To remove the demo, go to **Settings** and tap **Remove from iPhone**. Its settings are forgotten, so the next demo starts fresh.

## Next steps

- [Watering](/docs/watering): start and stop zones, and use rain delay.
- [Programs](/docs/programs): set up your schedule.
- [Weather](/docs/weather): skip watering when it rains.
