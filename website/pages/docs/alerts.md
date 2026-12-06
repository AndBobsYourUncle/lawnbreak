---
title: Alerts
description: Get notified when watering starts or is missed, the dial is left on OFF, the controller goes quiet or the weather skips a day, through your own iCloud.
order: 8
group: Using Lawnbreak
---

Alerts tell you when something needs your attention: a watering that didn't happen, the dial left on OFF, or the controller going quiet. You can also get one each time watering starts and finishes.

## How alerts reach you

There's no Lawnbreak server. The module sends each alert through **your own iCloud**, and Apple delivers it to your devices as a notification.

Each alert is end-to-end encrypted between the module and your devices. Apple, other Lawnbreak users and Lawnbreak itself can't read it. Only your devices can open it.

Alerts are set up per Apple ID. Turn them on once, and they arrive on every device signed in to your Apple ID that has Lawnbreak.

## Turn alerts on

1. Go to **Settings**. In this controller's settings, find **Alerts**.
2. Turn on **Alerts on iPhone**.
3. When iPhone asks whether Lawnbreak may send notifications, tap **Allow**.
4. Wait a few seconds while it connects to iCloud and tells the controller. It then says **Alerts are on**.
5. Tap **Send a test**. A test alert should arrive within a moment.

Once they're on, you'll also see **Last delivered**, the last time the module sent you an alert.

Everyone with access to the controller can turn on alerts for themselves.

### Every watering, or only problems

**When watering starts and ends** sends an alert each time a run starts and finishes. Turn it off if you only want to hear about problems.

These two are delivered quietly, with no sound, and don't light up your screen. Alerts about problems make a sound.

Keeping this on also helps the [Lock Screen card](/docs/lock-screen-and-watch) stay up to date and close at the end of a run. Tapping a "started" alert opens the app on that controller and brings up the card.

## What each alert means

Each alert starts with the controller's name.

| Alert | When it's sent | What to do |
|---|---|---|
| **Started** | A run begins, whether from a program, the app or the controller. It says when it will be done. Only with **When watering starts and ends** on. | Nothing. |
| **Finished** | A run ends. It says how long it watered. Only with **When watering starts and ends** on. | Nothing. |
| **Watering due at** a time **didn't start** | 10 minutes after the day's first scheduled start, nothing has run, and there's no rain delay and the dial is on AUTO. | Check the controller is on AUTO and its clock is right. |
| **The dial has been on OFF for an hour** | The controller's dial has been on OFF for an hour. You get it once, until the dial goes back to AUTO. | Nothing scheduled will water until the dial is back on AUTO. Turn it back if you left it by mistake. |
| **Can't reach the controller** | The module hasn't heard from the controller for 10 minutes. | Check the controller has power and the module is plugged in properly. |
| **The controller is back** | The module can hear the controller again after it couldn't. | Nothing. |
| **Skipping today's watering** | Weather skip has decided to skip today, with the reason, such as rain on the way. See [Weather](/docs/weather). | Nothing. |
| **Test alert** | You tapped **Send a test**. | Nothing. If you got it, alerts work. |

Alerts about problems are also listed in the [activity log](/docs/history#the-activity-log).

## Turn alerts off

Turn off **Alerts on iPhone**. Because alerts are per Apple ID, this turns them off for your other devices too.

## Troubleshooting

**"Sign in to iCloud on iPhone to get alerts."**
Alerts need iCloud. Sign in to iCloud in the Settings app, then try again.

**"Notifications are off for Lawnbreak."**
Open the Settings app, go to Notifications, then Lawnbreak, and turn on **Allow Notifications**.

**"The phone's iCloud sign-in for alerts has lapsed."**
The module sends alerts with a permission from your iCloud account, and that permission runs out if Lawnbreak isn't opened for a while. You'll see this message under **Alerts**. Open Lawnbreak on your iPhone once, and it renews the permission by itself. The app renews it each time you open it.

**"This controller's module is too old for alerts."**
Update the module first. When an update is available, it's offered in **Settings** under **Module**.

**The test says the controller hasn't managed to send it yet.**
The module needs to be online to send alerts. Check that Today says **Live**, then try again.

**An alert arrives but only says "An alert from one of your controllers".**
That device couldn't open the encrypted alert. Make sure iCloud Keychain is turned on for your Apple ID on every device, so they share the key that opens alerts. Opening Lawnbreak on the device and checking that **Alerts on iPhone** (or iPad) shows as on can also help.

**Alerts in the demo garden.**
The demo garden runs inside the app and can't send alerts. You need a real module.
