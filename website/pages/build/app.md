---
title: Build the app yourself
description: The Lawnbreak app is free on the App Store. If you'd rather build it from the source, here's how to put it on your own iPhone with Xcode, step by step.
lede: The app is free on the App Store. If you'd rather build it from the source yourself, you can put it on your own iPhone with a Mac.
---

## Before you start: do you need to?

- **The app is [on the App Store](https://apps.apple.com/app/id6843084256), free.** It's the easiest way by far, and it updates itself.
- **You can use Lawnbreak without the app.** The module has its own [web page](/docs/web-page) that works in any
  browser, on a computer, an Android phone or an iPhone. It does setup, watering, programs and settings.
- **You can try the app first** on the built-in demo garden.

If you still want to build it, read on. You don't need to know how to code. You'll copy the project, open it in
Apple's free developer tool, tell it who you are, and press Run.

## What you need

- **A Mac** with a recent macOS, and about 40 GB free for Xcode.
- **Xcode**, free from the Mac App Store.
- **An Apple Account.** A free one works, with limits (below). A paid Apple Developer account ($99 a year) gets
  everything.
- **Your iPhone and a USB cable.** iOS 18 or later.

### Free or paid Apple Account?

- **With a free account**, the core of the app works: watering, programs, history, weather, sharing by link, Home
  Assistant and remote access. A few features need things Apple only gives paid accounts, so you'll switch those
  off while building: **alerts** and **iCloud sharing** (both use iCloud), and the app **joining the module's
  Wi-Fi for you** during setup (you'll join it in Settings yourself). Xcode shows you which ones in step 3. A build
  from a free account also stops opening after **7 days**; plugging in and pressing Run again fixes it.
- **With a paid developer account** ($99 a year), everything works and a build lasts a year.

## 1. Get Xcode

1. Open the **App Store** on your Mac, search for **Xcode**, and install it. It's large, so this can take a while.
2. Open Xcode once. If it asks to install extra components, say yes. When it asks which platforms you want, make
   sure **iOS** is ticked.
3. In Xcode's menu, choose **Xcode → Settings → Accounts**, press **+**, choose **Apple Account**, and sign in.

## 2. Get the Lawnbreak project

1. Go to [Lawnbreak on GitHub](https://github.com/AndBobsYourUncle/lawnbreak).
2. Press the green **Code** button, then **Download ZIP**.
3. Open the downloaded ZIP to unpack it. You'll get a folder called `lawnbreak-main`.
4. Inside it, open the `ios` folder and double-click **Lawnbreak.xcodeproj**. Xcode opens the project.

## 3. Tell Xcode it's yours

Apple needs every app on a phone to be signed by someone. The project is signed by Lawnbreak's own team, so you'll
switch it to yours. It's the same few clicks for each part of the app.

1. In the left-hand column, click the blue **Lawnbreak** project icon at the very top.
2. In the middle, under **Targets**, you'll see five parts: **Lawnbreak**, **Widgets**, **NotificationService**,
   **Watch** and **WatchWidgets**.
3. Click the first one, then the **Signing & Capabilities** tab.
4. Tick **Automatically manage signing**, and set **Team** to your name (it may say *Personal Team*).
5. Change the **Bundle Identifier** so it's unique to you. Replace `com.lawnbreak` at the start with something
   of your own, like `com.yourname.lawnbreak`. Keep the rest the same, so `com.lawnbreak.app.widgets` becomes
   `com.yourname.lawnbreak.app.widgets`.
6. Repeat steps 3 to 5 for each of the other four targets. The beginning of every identifier must match.

### With a free account: remove what it can't sign

Still on **Signing & Capabilities** for the **Lawnbreak** target, you'll see red errors next to some capabilities.
Remove each one Xcode complains about with the small **trash** button (or the **×**) beside its name. These are
usually **Push Notifications**, **iCloud** and **Hotspot Configuration**. Do the same on any other target that
shows a red error.

Then, on every target that has them, update **App Groups** and **Keychain Sharing**: replace `com.lawnbreak` in each
entry with the same prefix you used for the bundle identifiers.

### With a paid account

You can keep every capability. Update **App Groups**, **Keychain Sharing** and the **iCloud** container to your own
names, the same way. Alerts also need your own iCloud container set up; the details are in the project's
[alerts notes](https://github.com/AndBobsYourUncle/lawnbreak/blob/main/docs/alerts.md).

## 4. Put it on your iPhone

1. Plug your iPhone into the Mac and unlock it. If it asks whether to trust this computer, tap **Trust**.
2. At the top of the Xcode window, click the device name next to **Lawnbreak** and choose your iPhone.
3. Press the **Run** button (the triangle), or **⌘R**. The first build takes a few minutes.
4. The first time, your iPhone needs **Developer Mode**: go to **Settings → Privacy & Security → Developer Mode**,
   turn it on, and let the phone restart.
5. With a free account, the phone also asks you to trust the developer: **Settings → General → VPN & Device
   Management**, tap your Apple Account, then **Trust**.
6. Press **Run** again. Lawnbreak opens on your phone.

With a free account, the app stops opening after 7 days. Plug the phone in and press **Run** again: your
controllers and settings are kept.

## 5. Set it up

Open the app and follow [Getting started](/docs/getting-started). To look around first, tap **Try the demo**.

## If something goes wrong

- **"Signing for … requires a development team":** one of the five targets still has no **Team**. Check each.
- **"Failed to register bundle identifier":** that identifier is taken. Change your prefix to something more unique.
- **A capability with a red error:** with a free account, remove it as above.
- **"Untrusted Developer" on the phone:** trust it in **Settings → General → VPN & Device Management**.
- Still stuck? [Ask for help](/support).
