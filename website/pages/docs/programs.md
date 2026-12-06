---
title: Programs
description: Name and edit your controller's programs, chain them with a run order, fix overlaps, and keep to local watering rules.
order: 3
group: Using Lawnbreak
---

A program is a schedule: which days to water, what time to start, and how long each zone runs. Your controller has four programs, A to D.

Programs are stored in the controller itself, not in the app or on a server. When you save a program in Lawnbreak, it's written to the controller. So your garden keeps watering on schedule even if your phone is off, the module is unplugged, or your Wi-Fi is down.

## The Programs tab

The **Programs** tab shows a card for each program. Each card shows:

- the program's letter and name,
- which days it waters, and its start times,
- how many zones it waters and for how long in total, and the seasonal adjustment if it isn't 100%.

A program with no start times or no zones says **Not scheduled**, and its letter is greyed out. A paused program shows **Paused**, with your note. A program in a run order shows **After** and the name of the program it follows.

Above the program cards, the tab may show cards for overlaps, rule problems and the run order. They're explained below.

![The Programs tab: the Run programs back to back card, then a card for each program](app/programs.png)

## Edit a program

Tap a program card to open it. Change what you need, then tap **Save** at the top. **Cancel** puts everything back.

### Name

Give the program a name, like "Back lawn" or "Beds". Every phone sees it. The controller's own screen still calls it Program A, B, C or D.

### Days

Under **Water on**, choose how the program picks its days:

- **Days**: pick the days of the week.
- **Odd**: the 1st, 3rd, 5th and so on of each month (not the 31st).
- **Even**: the 2nd, 4th, 6th and so on.
- **Every N**: every so many days, from every day up to every 14 days.

### Start times

Each start time runs every zone in the program once, in zone order. Tap **Add start time** to add one, up to six. Swipe left on a start time to remove it.

### Run times

Set how long each zone waters, using the minus and plus buttons. It goes up a minute at a time to 10 minutes, then 5 minutes at a time. **Off** means the program skips that zone. The total per start is shown underneath.

### Seasonal adjust

**Seasonal adjust** scales every run time in the program at once. At 50% each zone waters for half its time. At 120%, a little longer. It goes from 0% to 200%. This is the easy way to water less in spring and autumn and more in a heatwave, without changing every zone.

![Editing the Lawns program: its name, Pause, the Days picker and start times](app/program-editor.png)

### Run it now

**Run Program A now** (with the program's letter) waters every zone in the program once, straight away. If you've made changes, save them first.

### Pause a program

**Pause Program A** stops a program running without losing its start times. It's useful for a leak, a repair, or a newly seeded lawn. You can add a note about why. The start times are kept, and **Resume** puts them back.

## Run order

A run order runs programs back to back. The first program keeps its own start times. Each of the others starts as soon as the one before it finishes.

This suits gardens where zones are grouped into programs, for example lawn zones in one and beds in another. You set one start time, and the rest follow. If you change the first program's run times, the later ones move with it.

To set one up, tap **Run programs back to back** on the Programs tab (or **Edit** on the **Run order** card once you have one).

1. Under **Add**, tap the programs you want, in order.
2. Drag to reorder them.
3. For each program after the first, choose **Same days** (it runs on the first program's days) or **Own days** (it keeps its own days, and only its start time is set for it).
4. Tap **Save**.

The **Run order** card then shows the timeline, such as "6:00 AM A → 6:45 AM B → done 7:20 AM".

A program that follows another can't have its own start times. In its editor, it says when it starts and which program it follows.

The controller still runs everything on its own. Lawnbreak sets the later start times for you and keeps them right.

## Overlaps

Your controller waters one zone at a time. If two programs would water at the same time, the later one waits and runs late. Lawnbreak looks two weeks ahead and warns you in plain words, for example "Back lawn and Beds overlap" on Mondays, with the times.

When there's a simple fix, the card has a button such as **Run Beds after Back lawn**. Tap it to add the program to the run order, so it starts when the other finishes.

If one program's own start times are too close together, the card says its start times overlap. Space them out in the program's editor.

The program editor also warns you while you edit, before you save, if your changes would cause an overlap.

## Watering rules

Many towns, water companies and HOAs limit when you can water. Watering rules let you write those limits down once, so Lawnbreak can check your programs against them.

Go to **Settings**, then **Watering rules**.

- **Name**: whose rules they are, like "Hillsboro summer rules". It's shown when a program breaks them.
- **Allowed days**: **Any day**, **Certain weekdays** (then pick the days), **Odd dates** or **Even dates**.
- **No watering during the day**: turn on to set hours when watering isn't allowed, with **From** and **Until**. A run that would still be going when the window opens counts too.

Tap **Save**. The screen tells you whether every program fits.

If you have more than one controller, **Use these rules on other controllers…** copies the same rules to the others, for example everything at one site.

### Rule cards

When a program breaks your rules, a card on the Programs tab says what's wrong and offers a fix. For example:

- "Back lawn waters on Mon and Thu", with a button such as **Water on Tue and Sat instead**.
- A program that runs from 9:30 to 10:15 AM when watering isn't allowed after 10:00 AM, with a button to start earlier: **Start at 9:15 AM, done by 10:00 AM**.

Tap the button to change the program. The program editor shows the same warning while you edit.

## Changes made at the controller

If you edit a program on the controller's own panel, go to **Settings** and tap **Re-read programs from the controller** so the app shows the change.
