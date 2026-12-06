---
title: Remote access
description: Use Lawnbreak away from home through your own end-to-end encrypted relay, set up on a free Cloudflare account from the app, or over Tailscale.
order: 11
group: Sharing and connecting
---

At home, the app talks straight to the module over your Wi-Fi. Away from home, it needs a way in. Lawnbreak doesn't run a service you have to use for that. Instead, you choose a **relay**: a small program on the internet that your module and your phone both connect out to.

Nothing at home is opened to the internet. There are no ports to forward on your router. And everything that passes through the relay is end-to-end encrypted between your phone and the module, so the relay can't read or change any of it.

Remote access is optional. Without it, everything works at home as usual.

## How it works

```
 phone ── relay ── module ── controller
   └── end-to-end encrypted ──┘
```

- The module keeps a connection open to the relay.
- When you're away, your phone connects to the same relay and asks for your module.
- Your phone and the module set up an encrypted session between themselves, then talk through it. The relay only passes the scrambled data along.
- Every request is still signed by your phone's own key, so roles and zone limits work exactly as they do at home.

The app picks the way by itself. It tries the module directly first, and if it isn't there, it goes through the relay. At the top of **Today** you'll see **Live · via relay** when it's going through the relay.

## What the relay can and can't see

**It can't:**

- read anything: schedules, zone names, who you are, what's watering,
- send commands or change anything,
- pretend to be your module. Your phone checks the module's own key, so an impostor fails at once.

**It can see** that a module and a phone are connected, when, from which internet addresses, and roughly how much data passes. That's true of any relay, so pick one you're comfortable with. The easiest is your own.

## Set up your own relay from the app

The app can install a relay on your own free Cloudflare account. It takes about a minute, and you don't need to know anything about Cloudflare. Only the owner can do this.

1. Go to **Settings** and find **Remote access**. Tap **Set up remote access**.
2. Tap **Connect Cloudflare**. Cloudflare's page for making an access token opens over the app, with everything it needs already filled in. If you're signed in to Cloudflare in Safari, you're signed in here too.
3. Sign in to Cloudflare, or create a free account.
4. Scroll down, tap **Continue to summary**, then **Create Token**.
5. Tap **Copy**. Cloudflare's page closes by itself and you're back in Lawnbreak.
6. Tap **Paste**. Setup starts straight away.

The app then shows its progress: **Checking the key**, **Installing your relay**, **Giving it an address** and **Connecting the controller**. When it's finished it says **Connected**, and shows your relay's address.

A few things to know:

- **The token is used once.** The app uses it to install the relay, then forgets it. It's never stored on the module or sent anywhere else.
- **A brand-new Cloudflare account** may need one more step. If the app says **One more step on Cloudflare**, tap **Open Workers on Cloudflare**, then **Cancel** at the top once the page has loaded. Setup carries on by itself.
- **Several Cloudflare accounts?** If the token reaches more than one, the app asks **Which Cloudflare account?**. Pick your own.
- **A new address can take a few minutes** to start working. If the app says **Installed** rather than **Connected**, the controller connects by itself when it's ready.
- **Already have a token?** Tap **I already have a key** and paste it. It needs the Workers Scripts: Edit permission.

Cloudflare's free plan is enough for this. An idle module costs nothing.

## Use a relay you already have

If you, or someone you trust, already runs a Lawnbreak relay, go to **Settings** → **Remote access**, open **Use a relay you already have**, paste its address (it starts with `wss://`), and tap **Turn on**.

A relay run by a friend or your landscaper works just as well as your own. It can't read anything either.

For other ways to run one, such as Docker on a home server, tap **Other ways: Docker, Tailscale…**. The technical details are in the [relay documentation](https://github.com/AndBobsYourUncle/lawnbreak/blob/main/docs/relay.md).

## Checking it's working

**Settings** → **Remote access** shows the relay's address and its **Status**: **Connected**, **Connecting…** or **Not connected**, with the reason underneath if there's a problem.

To test it, turn off Wi-Fi on your phone and open the app. The top of **Today** should say **Live · via relay** within a few seconds.

## Other phones

Each phone learns the relay's address from the module the next time it connects at home. Invite links you make after turning on remote access carry the address too, so new people can join from anywhere. See [Sharing](/docs/sharing).

People who aren't owners see **Off. Its owner can turn it on.** until the owner sets it up.

## Turning it off

Go to **Settings** → **Remote access** and tap **Turn off remote access**. The module stops connecting to the relay. The relay itself stays on your Cloudflare account, doing nothing.

To turn it back on, tap **Turn back on** in the same place. The module reconnects to the same relay, so there's no Cloudflare setup to repeat.

## Tailscale

If you already use Tailscale, you may not need a relay at all. When your phone can reach your home network over your tailnet, add the controller by its address: go to **Settings** → **Add a controller** and type it under **By address**. The app then talks to the module directly, as it does at home.

The module itself can't run Tailscale, so your home network needs to be reachable on your tailnet some other way, for example through a Tailscale subnet router on a computer at home. Use the module's number address (like `192.168.1.50`), since names ending in `.local` usually don't work across a tailnet.

## What remote access doesn't cover

- **The web page** only works on your home Wi-Fi. See [The web page](/docs/web-page).
- **Module updates** need you at home, on the same Wi-Fi. See [The module](/docs/the-module).
- **Alerts** don't need a relay. They come through your own iCloud. See [Alerts](/docs/alerts).
