---
title: The web page
description: The module's own web page: how to open it from any phone, tablet or computer, what it can do, and how its password works.
order: 12
group: Sharing and connecting
---

The module serves its own web page. Any phone, tablet or computer on your Wi-Fi can open it in a browser, with nothing to install. It's for people without the app: someone with an Android phone, a laptop, or a partner who'd rather not install anything. It's also how you set up a module without an iPhone.

The page works on your home Wi-Fi only. It isn't reachable from away from home, even with [remote access](/docs/remote-access) on.

## Opening the page

Type the module's address into a browser on the same Wi-Fi:

- **By name:** `http://lawnbreak-1a2b.local`, where `1a2b` is the last four characters of the module's own network name (**Lawnbreak-1A2B**). The name keeps working if your router gives the module a new number address.
- **By number:** like `http://192.168.1.50`. Some Android browsers don't understand names ending in `.local`, so use the number there.

The owner can find both in the app: **Settings** → **Access** → **Web page** shows the **Address**, and **On Android** shows the number. **Share the address** sends it to someone. Anyone can also see the module's address under **Settings** → **Connection** → **Address**.

### On the module's own Wi-Fi

A new module, or one that can't find your Wi-Fi, puts up its own open network called **Lawnbreak-** and four characters. Join it from a phone or computer and the page opens by itself. If it doesn't, go to `http://192.168.4.1`.

On a new module, the page starts with **Set up your Lawnbreak module**. Tap **Choose your Wi-Fi**, pick your network, type its password and tap **Join**. The password is encrypted on your device to the module's own key before it's sent, even though the setup network itself is open. When the module has joined, its network disappears and your device goes back to your Wi-Fi. To look around first, tap **Show the full controller page instead**.

## What it can do

The page has four tabs.

**Today**

- See what's watering now, the time left, or the next watering.
- Water any zone for 1 to 60 minutes. Zones queue up behind each other.
- **Stop**, and **Skip zone** when more are waiting.
- **Run** a program.
- Set a **Rain delay** of up to 14 days.
- Tap a zone to rename it, give it a flow rate, or note a problem like a broken head.

**Programs**

- Edit a program's name, days, start times (up to six), seasonal adjust and run times.
- **Pause…** and **Resume** a program, and **Run now**.
- Set up a run order, so programs run back to back.
- See warnings about overlaps and your watering rules.
- **Re-read** the programs after editing at the controller.

**History**

- Every watering over the last 7, 14 or 35 days.

**Settings**

- Rename the controller.
- **Wi-Fi**: see the network and signal. The owner can **Change network**.
- **Weather skip**, **Local watering rules** and the **Calendar** link.
- **Home Assistant** and **People with access**, for owners. The owner can change someone's role or remove them, and make and revoke API keys.
- **This page**: the password, and logging out.
- **Activity**: the latest changes and who made them.
- **About**: the controller's model and firmware, the module's version, **Update the module…** and **Probe the controller…**.

### What needs the app

The page can't:

- invite people. Invites carry a key that only a phone can hold.
- send alerts, or show the Lock Screen card, widgets or the Apple Watch app.
- set up remote access, keep the lawn dry, or run a walk test. It does show a keep-dry event that's on.
- run several controllers together. Each module has its own page.

## Who can use it

**Before anyone claims the controller**, the page is open to anyone on your Wi-Fi. A banner says so. You can claim it in the app, or protect the page with a password (below).

**Once it's claimed**, the page needs a password. Without one it just says the controller has an owner, and points to the app.

## The web page password

The page has one password, shared by everyone who uses it, with one role. In the list of people it appears as **Web page**, and anything done from the page shows as **Web page** in the activity log.

### Turning it on from the app

The owner sets it up in the app:

1. Go to **Settings** → **Access** → **Web page**.
2. Type a **Password**, at least 6 characters, and type it again.
3. Under **It can**, pick a role: **Viewer**, **Operator**, **Manager** or **Owner**. **Operator** is a good choice for most people.
4. Tap **Turn on**.

Then give the person the address and the password. They log in once, and the browser stays logged in for 30 days.

The page isn't encrypted the way the app is, so choose a password you don't use anywhere else.

From the same screen you can change the role (it saves as you change it), **Change the password**, which logs out every browser, or **Turn off the web page password**, which logs everyone out and removes the **Web page** from your list.

### Setting a password from the page

If nobody has claimed the controller yet, the page can claim it for itself: tap **here** in the banner, or **Protect with a password** in **Settings**. Choose a password, then turn the controller's dial to OFF and back to AUTO within 2 minutes. The page becomes the owner.

> **Tip:** If you'll use the app too, claim the controller in the app first, then turn on the page's password from the app. A page can't invite phones.

### Forgot the password

On the log-in card, tap **Forgot password?**. Choose a new password, then turn the controller's dial to OFF and back to AUTO three times within 2 minutes, to prove you're there. Every browser is logged out, and you're logged in with the new password.

After five wrong passwords in a row, the page refuses log-ins for a minute.

### For an owner without the app

On a claimed controller with no page password, the page shows **Set a password at the controller**. Choose a password and turn the dial to OFF and back to AUTO three times within 2 minutes. The page then has owner access, and can remove a lost phone from **People with access**. Nobody else loses access.

### Reset access

A claimed page also offers **Reset access**. It removes everyone and leaves the controller with no owner, after three turns of the dial. Programs, zone names, flow rates, weather and history stay. See [Sharing](/docs/sharing#starting-over).

## Using it from Android or a computer

There's nothing to install. Open the address in any modern browser, such as Chrome, Firefox, Edge or Safari, and log in. On a phone, adding the page to your home screen gives you one-tap access.

If the page won't open:

- Check the device is on the same Wi-Fi as the controller, not mobile data or a guest network.
- Try the number address instead of the `.local` name.
- See [Troubleshooting](/docs/troubleshooting).
