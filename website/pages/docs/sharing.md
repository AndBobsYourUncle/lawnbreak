---
title: Sharing
description: Give family, a gardener or a neighbour access to your controller, choose what they can do, and get back in if you lose your phone.
order: 10
group: Sharing and connecting
---

When you claim a controller, you become its owner, and from then on only the devices you let in can use it. You can invite as many people as you like, each with their own role. You can limit them to some zones and set when their access ends.

There are no Lawnbreak accounts and no passwords. Each phone, iPad or Mac makes its own key the first time you open the app, and that key is what the module recognises.

## Roles

Every person has one of four roles.

| Role | What they can do |
|---|---|
| **Owner** | Everything, including who has access, the web page, remote access, Home Assistant and module updates. |
| **Manager** | Run, stop, rain delay and edit schedules. Also zone and program names, pausing programs, weather skip, watering rules and keeping the lawn dry. |
| **Operator** | Run and stop zones, and set a rain delay. Schedules are read-only. |
| **Viewer** | See status and activity only. |

A controller can have more than one owner. The last owner can't be removed.

## Inviting someone

You need to be the owner. Go to **Settings** → **Access** → **People with access**, then tap **Invite** at the top.

1. Type who it's for, like "Gardener". This is for your list, so you can tell invites apart.
2. Pick a **Role**. A line underneath says what that role can do.
3. For an operator or a viewer, you can turn off **All zones** and tick just the zones they need. See [Limiting someone to some zones](#limiting-someone-to-some-zones).
4. Choose **Access for**: **No end date**, **1 day**, **1 week**, **30 days** or **1 year**.
5. Choose how to send it: **Share with iCloud** or **Make an invite link**. Both are explained below.

### Invite links

Tap **Make an invite link**. The app shows a QR code and a **Send invite link** button, so you can let them scan it with their camera or send it in a message.

- A link works **once**, for whoever opens it first, on one device.
- It works for **7 days**. After that, make a new one.
- They need to be on the same Wi-Fi as the controller to join, unless you've turned on [remote access](/docs/remote-access) first. With remote access on, the link works from anywhere.

When they open the link, Lawnbreak shows **Join**. They type their name, which you'll see in your list and in the activity log, and tap **Join**. The app confirms "You're in" with their role, and **Open** takes them to the controller.

Links that haven't been used yet are listed under **Invites not used yet**, with the date each one stops working. Swipe left and tap **Cancel** to withdraw one.

### iCloud sharing

Tap **Share with iCloud** to share through Apple's own sharing, by Messages, Mail or a name from your contacts.

- Only the person you share with can use it. Apple checks who opens it.
- It covers all their devices: every iPhone, iPad and Mac signed in to their Apple ID joins by itself.
- Each of their devices shows up under **People**, named after them.

Behind the scenes, one of your own devices answers each of their devices with an ordinary invite. That happens when you open Lawnbreak, or soon after, so if they're waiting, opening the app on your iPhone speeds it up. You'll get a notification such as "Added Sam's iPad".

Shares appear in their own section, **Shared through iCloud**, showing whether each person has accepted. Tap one to open Apple's sharing screen. Swipe left and tap **Stop sharing** to remove everyone who joined through it.

### Your own iPad and Mac

You don't need to invite yourself. Open Lawnbreak on your new iPad or Mac, signed in to the same Apple ID as your iPhone. It asks your other devices through your own iCloud, and the next time Lawnbreak opens on your iPhone, it adds the new device with the same role. You'll see a notification such as "Added your iPad".

Each device still has its own key. Keys never leave the device, and they aren't copied through iCloud.

## Limiting someone to some zones

An operator or viewer can be limited to some zones, like a gardener who only looks after the front beds. In the invite, turn off **All zones** and tick the zones they should have.

They'll only see and water those zones. Running a whole program needs access to every zone, so someone limited to some zones can't start programs.

## How long access lasts

Pick the length when you make the invite, under **Access for**. It counts from when you make the invite, not from when they join. When it ends, their access stops and they show as **Expired** under **People**.

The app doesn't change someone's role, zones or end date after they've joined. To change them, remove the person and send a new invite.

## Seeing who has access

**Settings** → **Access** → **People with access** lists everyone, with their role, their zones and any end date. Your own device is marked. The same screen has API keys for apps and scripts, under **Integrations**: see [Integrations](/docs/integrations).

**Settings** → **Access** → **Activity** shows every change and who made it. Anyone with access can see it.

## Removing someone

Go to **People with access**, swipe left on the person and tap **Remove**. Their access ends at once. If they joined through iCloud sharing, removing one of their devices keeps that device out, even if they ask again. To remove all their devices, stop the share.

If you're not the owner and want to leave, go to **Settings** → **Access** and tap **Leave this controller**. You'll need a new invite to get back in.

## Phones are the keys

Each device holds its own private key, kept in the device's secure hardware. Every request it sends to the module is signed with that key, and the module checks the signature against its list of people. There's no password to guess, leak or forget.

This also means:

- A device that's removed stops working at once, even if someone else has it.
- A new phone isn't the old phone. Restoring from a backup doesn't bring the key across, so a new phone needs adding. If you still have another device with access, such as an iPad, open Lawnbreak on both and it's added through your iCloud, as above.

The module's own [web page](/docs/web-page) is the one exception: it uses a password, because a browser can't hold a key the same way.

## If you lose your phone

**If you have another device with access**, use it to remove the lost phone under **People with access**. Then set up the new phone: open Lawnbreak on it and it's added through your iCloud.

**If the lost phone was your only way in**, you can take ownership back at the controller. The proof is turning the controller's dial, so only someone standing at the controller can do it.

1. On your new phone, on the same Wi-Fi as the controller, open Lawnbreak and go to **Settings** → **Access**. It says your device has no access.
2. Tap **I'm the owner and lost my phone**.
3. Type your name and tap **Start**.
4. Turn the controller's dial to OFF and back to AUTO, three times, within 2 minutes. The app counts the turns for you.

Your new phone becomes the owner. Everyone else's access is removed, including the lost phone and any open invites, so invite the others again afterwards. Your schedules and watering aren't affected.

## Starting over

**Reset access** removes everyone and leaves the controller with no owner, as when it was new. Use it when you hand the house over, or when nobody can get in.

The owner finds it at **Settings** → **Access** → **Reset access…**. A device with no access sees **Reset access instead…**. Either way, you turn the dial to OFF and back to AUTO three times within 2 minutes.

| Removed | Kept |
|---|---|
| Every phone, iPad and Mac, including yours | Programs and schedules |
| Open invites | Zone names |
| The web page password | Flow rates |
| Alerts | Weather settings |
| The Home Assistant connection | History |
| Remote access | |

The calendar also gets a new link. Afterwards, anyone on the controller's Wi-Fi can use it or claim it.

The module's web page can do the same, and can also give its own page owner access after three dial turns, for an owner without the app. See [The web page](/docs/web-page).

### The last resort

Holding the module's BOOT button for 10 seconds wipes the module completely: its Wi-Fi, everyone's access, its settings, its history and its key. The controller's own programs stay. It's rarely needed, since the dial-turn resets above cover lost phones. See [The module](/docs/the-module#the-reset-button).
