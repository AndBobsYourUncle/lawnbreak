---
title: Several controllers
description: Run more than one controller from one app: the Fleet view by site, switching controllers, bulk actions, fleet programs and copying settings.
order: 9
group: Sharing and connecting
---

One app can run any number of controllers: the front and back of a big garden, a holiday home, or a landscaper's round of customers. Each controller has its own module, and each one keeps its own schedules. The app adds a few tools for looking after them together.

## Adding another controller

Controllers on the same Wi-Fi as your iPhone show up by themselves. When the app finds one you haven't added, it appears under **Found on this network**. Tap **Add** next to it, or **Add all** if there are several.

To add one yourself, go to **Settings** → **Add a controller** (or tap **+** at the top of the **Fleet** tab). From there you can:

- tap a controller under **Found on this network**,
- tap **Set up a new Lawnbreak module** for a module fresh out of the box (see [Getting started](/docs/getting-started)),
- or type its address under **By address**, such as `192.168.1.50`, with an optional **Site**.

Controllers at other properties usually arrive through an invite link, once their owner has turned on [remote access](/docs/remote-access). See [Sharing](/docs/sharing).

## The Fleet tab

The **Fleet** tab appears once you have more than one controller, or as soon as the app finds a second one. On a Mac it's **All controllers** in the sidebar.

At the top is a summary: how many controllers, how many sites, and how many are **watering**, on a **rain delay** or **offline**.

Below it, controllers are grouped by site. Each row shows what that controller is doing: **Watering** with the zone and time left, **Rain delay**, **Idle** with its next watering, **Off** when the dial is on OFF, or **Offline** and **No controller** when something needs a look. Tap a row to open that controller's **Today** screen.

Touch and hold a row for two quick actions: **Stop watering** and **Rain delay 1 day**.

### Sites and groups

To group controllers, open **Settings** for a controller and fill in the **This controller** section:

- **Name**: stored on the controller's module, so every phone sees the same name.
- **Site**: where it is, like a street or a customer's name. The Fleet tab groups by site.
- **Groups**: any labels you like, separated by commas, like `north route, tuesdays`.

Sites and groups belong to your iPhone only. They're your way of organising, and other people's phones won't see them. They're used to pick controllers for bulk actions.

## Switching controllers

**Today**, **Programs** and **Settings** show one controller at a time. With more than one, a switch button appears at the top right of those screens. Tap it and pick a controller from the list, grouped by site.

## Bulk actions

Bulk actions do one thing on many controllers at once. In the **Fleet** tab, tap the stack button at the top right to open **Bulk actions**.

1. Under **Do this**, pick an action:
   - **Rain delay**: set a number of days, up to 14, or **Clear the rain delay** at 0.
   - **Seasonal**: set **Every program at** a percentage, from 0% to 200%.
   - **Stop**: stop whatever is watering now. Schedules are untouched.
2. Under **On these controllers**, tick the controllers. The chips along the top pick a set in one tap: **All**, a site, or a group (shown as `#group`).
3. Tap **Apply**.

Each controller gets a tick or a warning, and the footer says how many worked. A controller that's offline is reported by name, and the others still go ahead.

## Fleet programs

A fleet program is one schedule shared by programs on several controllers. Say each of five controllers has a program for its lawn. Put them all in a fleet program called **Lawn**, set the days and time once, and apply it everywhere.

Each controller keeps its own zones and run times. The fleet program only sets the days and the start time.

### Making one

1. In the **Fleet** tab, find **Fleet programs** and tap **New**.
2. Give it a name, or pick a suggestion like **Lawn**, **Beds** or **Drip**. Tap **Next**.
3. Tick the program that waters this on each controller, then tap **Add**.

You can also add a single program from its own editor: open it in **Programs**, and under **Fleet**, choose the fleet program.

### Setting the schedule

Tap the fleet program's card to open it.

- **Days**: **Days** of the week, **Odd** or **Even** dates, or **Every N** days.
- **Time**: choose **Finish by** or **Start at**, then the time.
  - **Finish by**: each controller works out its own start time from its own run times, so everything is done by then. Programs on the same controller run back to back.
  - **Start at**: every program starts at the same time and finishes when its own run times are done.
- **Same seasonal adjust everywhere**: turn this on to set one seasonal percentage for all of them. Off, each program keeps its own.

The **Programs** list shows each member, with the times it will run. Then tap **Apply** to write the schedule to every controller.

### Keeping them in step

Each member shows a status:

| Status | Meaning |
|---|---|
| **In step** | It matches the fleet program. |
| **Will update** | It will change when you tap **Apply**. |
| **Changed here** | Someone changed this program on its own controller since the last apply. |
| **Won't fit** | The schedule can't fit, for example a finish time too early for the run times. |
| **Paused** | The program is paused. |

On the fleet program's card, **In step** means everything matches, and a count such as **2 changed** means some don't. Tap **Apply** again to bring them back.

### Pausing, removing and deleting

- **Pause all**: stops every program in the fleet program from running, for a watering ban or a cold snap. You can add a note saying why. Their start times are kept. **Resume all** brings them back.
- **Remove one program**: swipe left on it in the list. Its schedule stays as it is.
- **Delete** the fleet program: tap **Delete** at the bottom. Its programs are untagged, and their schedules don't change.

## Copying settings to other controllers

Some settings are usually the same for every controller at one site. Two of them can be copied:

- **Weather skip**: on its screen, tap **Use these settings on other controllers…**. The location, on or off, and the skip rules are copied. Each controller still checks its own weather each morning. See [Weather](/docs/weather).
- **Watering rules**: on its screen, save first, then tap **Use these rules on other controllers…**. The allowed days and hours are copied, and each controller's programs are checked against them. See [Programs](/docs/programs).

A list of your other controllers opens, with the ones at the same site already ticked. Change the ticks if you like, then tap **Apply**. Each controller then shows **Done** or what went wrong.

These buttons only appear when you have more than one controller.

## Removing a controller from the app

In **Settings** for that controller, tap **Remove from this iPhone** at the bottom. This only takes it off your iPhone. Its schedules keep running, and if it's on your Wi-Fi it shows up again under **Found on this network**. To give up your access as well, see [Sharing](/docs/sharing).
