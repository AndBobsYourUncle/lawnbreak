---
title: Troubleshooting
description: Fixes for common Lawnbreak problems, what the app's connection messages mean, and answers to frequent questions.
order: 17
group: The module
---

Most problems come down to one of two links: your phone to the module (over Wi-Fi or a relay), or the module to the controller (the cable in the accessory port). The app tells you which.

Whatever's wrong, remember the controller keeps watering on its own schedule. Nothing here stops your garden being watered.

## Reading the connection line

The small line at the top of **Today** says how the app is connected. If it has an info symbol, tap it for the reason.

| It says | What it means |
|---|---|
| **Live** | All's well. The app is talking to the module at home. |
| **Live · via relay** | All's well, through your [relay](/docs/remote-access). |
| **Connecting…** or **Reconnecting…** | Normal for a moment after opening the app. |
| **Looking for** *name*… | The app can't find the module on this network yet. |
| **Offline** | The app can't reach the module. What you see is the last known state. |
| **Module can't reach the controller** | The app reaches the module, but the module can't talk to the controller. |

**Settings** → **Connection** shows the same thing as a **Status**: **Connected**, **Connecting**, **Offline** or **No controller**.

## The module can't reach the controller

The app shows **The module can't reach the controller**, with the module's reason underneath. Here's what each reason means.

| Reason | Likely cause | What to do |
|---|---|---|
| no answer to the handshake (06) | The controller isn't hearing the module at all. | Check the plug is pushed fully onto the accessory port, the right way round, and that the controller is powered. Check your build's wiring against its guide. |
| no answer after *N* tries; line quiet for 60 s, as if unplugged | It's tried about ten times without an answer, and is resting for a minute before trying again. | As above. It keeps trying by itself. |
| the controller's T(A) didn't match, or the controller did not accept T(B) | The controller answered, but differently from an ESP-Me3. | Probably a controller Lawnbreak doesn't support yet. Run the probe: see [The module](/docs/the-module#controllers-lawnbreak-doesnt-support-yet). |
| handshake done, but no replies on the serial link | The start-up worked, but the controller doesn't answer the way an ESP-Me3 does. | As above: run the probe. |
| the controller stopped answering | It was working, then stopped. | A loose plug, a power cut, or the controller restarting. It reconnects by itself when the controller answers again. |

If the reason is empty, the module is reconnecting. Give it a minute.

## The app can't find the module

The app finds modules on your Wi-Fi by itself. If it shows **Looking for** your controller, or **Offline** with **Can't reach the module.**:

- **Is your phone on your home Wi-Fi?** Not mobile data, a guest network, or a VPN. Away from home, you need [remote access](/docs/remote-access).
- **Has Lawnbreak got Local Network permission?** In the iPhone Settings app, go to **Privacy & Security** → **Local Network** and turn on **Lawnbreak**. Without it, the app can't see anything on your network.
- **Is the module powered and on your Wi-Fi?** Look at your Wi-Fi list for a **Lawnbreak-** network. If it's there, the module has lost your Wi-Fi: see the next section.
- **Is the controller far from your router?** A weak signal at the controller can make the module drop off now and then. A Wi-Fi extender or mesh point nearby helps.
- **Try its address.** Go to **Settings** → **Add a controller** and type its address under **By address**.

## The Wi-Fi changed

New router, new Wi-Fi name, or a new password? The module keeps trying the network it knows. After two minutes without it, it puts up its own **Lawnbreak-** network as well.

Connect it to the new network from the app: **Settings** → **Add a controller** → **Set up a new Lawnbreak module**. Or join the **Lawnbreak-** network from any device and use its [web page](/docs/web-page). Nothing else changes: your settings, history and people are kept. More in [The module](/docs/the-module#changing-its-wi-fi).

If you just restarted your router, you don't need to do anything. The module rejoins by itself when it comes back.

## Remote access isn't working

- Check **Settings** → **Remote access**. It should say **Connected**. If it says **Not connected**, the reason is underneath.
- Right after setting up a new Cloudflare account, the address can take a few minutes to start working.
- The module needs an internet connection to reach the relay.
- "The controller isn't connected to its relay right now" means the module is offline from the relay's side: check it's powered and on your Wi-Fi.
- Each phone learns the relay's address when it's at home. A phone that hasn't been home since remote access was turned on won't know it yet.

## Alerts aren't arriving

Start with **Settings** → **Alerts** → **Send a test**. The app tells you whether the module managed to send it.

- **Notifications are off for Lawnbreak.** Turn them on in the iPhone Settings app, under **Notifications** → **Lawnbreak**.
- **Sign in to iCloud.** Alerts come through your own iCloud, so your device needs to be signed in.
- **The module needs the internet** to send alerts. If your Wi-Fi works but the internet is down, alerts can't get through.
- **Look for a warning under the switches.** If the module couldn't deliver, it says why. **Last delivered** shows when the last one got through.
- **Watering started and finished alerts are silent on purpose.** They don't make a sound or light the screen. Alerts about problems do.
- **The module needs an update for alerts.** If the app says so, see [The module](/docs/the-module#updating-the-firmware).

Some alerts wait on purpose: **controller out of reach** after 10 minutes, **dial left on OFF** after an hour, and a **missed watering** 10 minutes after the day's first start. More in [Alerts](/docs/alerts).

## The Lock Screen card is stuck

The card moves by the clock and is set to disappear 10 seconds after the watering's planned end. If watering was stopped early or changed while the app was closed, the card may carry on as planned until then.

- **Open the app.** It corrects the card, or ends it, straight away.
- **Turn on alerts with When watering starts and ends.** The finished alert also helps close the card.
- **To clear it now**, go to **Settings** → **Lock Screen** and turn off **Show watering on the Lock Screen**. That ends every card at once. Turn it back on afterwards.

See [Lock Screen and Watch](/docs/lock-screen-and-watch).

## Who's the owner?

The owner is whoever claimed the controller first, plus anyone they made an owner. To check, go to **Settings** → **Access**. Next to **You** it shows your name and role. Owners also see **People with access**, with everyone's role.

If nobody you know is the owner:

- **Find out without changing anything.** Open the module's [web page](/docs/web-page). If it has no password yet, tap **Set a password at the controller** and turn the dial to OFF and back to AUTO three times within 2 minutes. The page gets owner access and can show **People with access**. Nobody loses access. If the page already has a password, **Forgot password?** does the same, but it changes the password for everyone who uses the page.
- **Take over as the only owner.** On a device with no access, tap **I'm the owner and lost my phone**. Everyone else is removed. See [Sharing](/docs/sharing#if-you-lose-your-phone).
- **Start again with no owner.** Use **Reset access**. See [Sharing](/docs/sharing#starting-over).

## My device says it isn't on the controller

The **Today** screen says your device "isn't on" the controller yet when it reaches the module but has no access. If it's your controller, open Lawnbreak on another of your devices, signed in to the same Apple ID. It adds the new one through your iCloud. Otherwise, ask the owner for an invite.

## The programs look out of date

If someone changed a program at the controller's own panel, the app picks it up within about a minute. To read them straight away, tap **Re-read programs from the controller** at the bottom of **Settings**.

## FAQ

### Does the controller still work without Lawnbreak?

Yes. The controller keeps its own programs and runs them itself. If the module is unplugged, restarting or off the Wi-Fi, or your phone is switched off, watering carries on as scheduled. The front panel works as before.

### Do I need the internet?

Not for the basics. At home, the app talks straight to the module over your Wi-Fi. The internet is only used for:

- **weather skip**, to fetch the forecast,
- **alerts**, which go through your iCloud,
- **remote access**, through your relay,
- **setting the clock**, which the module checks against an internet time server.

If the internet goes down, everything else keeps working.

### Is there a subscription?

No. There's no account and no Lawnbreak service to pay for. Remote access runs on a free Cloudflare account of your own, or on one you already have.

### Which controllers does it work with?

The Rain Bird ESP-Me3. Other controllers that take the same Wi-Fi module are untested or need more work. See [Compatibility](/compatibility).

### Can I go back to the original Wi-Fi module?

Yes, any time. Unplug the Lawnbreak module when nothing is watering, and plug the original back in. Your programs are in the controller, so they're still there.

### Is my data private?

There are no Lawnbreak servers. Your schedules are in the controller, and your history and settings are on the module in your home. See [How it works](/docs/how-it-works#privacy).

### Where do I get help?

See [Support](/support).
