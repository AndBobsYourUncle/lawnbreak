# Smart watering

Lawnbreak can work out each lawn's and bed's watering from the weather forecast, every evening, and set the
controller's programs to match. The controller still does the watering, so if the module is ever unplugged, the
controller keeps running the last plan.

Smart watering is a setting on a program: in the app, open a program and turn on Smart watering, then add the
lawns and beds it waters. A lawn or bed is a group of zones you name ("Back lawn"). Each one shows on the Today
screen as its own section, and its name opens what the model knows about it: the water in its roots, what it uses
a day, its next watering and what it has learned. The API is in [api.md](api.md) (`/api/smart`), and the model is in
`firmware/core/smart.cpp`.

A group doesn't need smart watering. On Today, **Group your zones** (or **New group**) makes one from a name, its zones
and its grass, and a lawn then gets its mowing and feeding. Your own programs keep watering it. To water it by the
weather later, open the group and tap Set up smart watering (it asks about sun, soil and sprinklers), then add it to a
smart program.

## How often it waters

Not every day, and not on a fixed every-other-day pattern either. It works like a gardener who checks the soil:

- Each zone's roots hold a certain amount of water: how deep the roots go (from the plants) times how much the
  soil holds.
- Every day the plants use some of it. How much comes from the forecast's evapotranspiration (heat, sun, wind and
  humidity), for those plants, that month, and that zone's sun.
- When about **half** of it is used, it waters, and it **refills it in one go**. That's the usual rule in
  irrigation guides: deep and infrequent, which grows deeper roots, with enough in reserve that the grass doesn't
  get stressed.

So how often depends on the season and the soil. Tall fescue in loam in a hot, dry climate (roots about 8 in,
holding about 1.2 in):

| | Water used a day | Waters | Each time |
|---|---|---|---|
| Summer heat | 0.25–0.3 in | about every 2 days | ~0.6 in |
| Spring, fall | 0.12–0.15 in | every 4–5 days | ~0.6 in |
| Winter | ~0.05 in | every 10 days or more, or the rain does it | ~0.6 in |

Sandy soil holds less than half as much, so it gets lighter waterings more often (in a hot summer, close to
daily). Clay holds more, so it waters less often, in short rounds so it soaks in.

It also:

- **Keeps to your watering rules.** Only the allowed days and hours. If the next allowed day is too far off, it
  waters before the lawn would run short.
- **Waits for rain** when a lawn can wait a day and the forecast rain covers at least half of what it needs.
  Light rain (under 0.1 in) doesn't count; it mostly doesn't reach the roots.
- **Tops up before a heat wave** (100 °F or more in the next two days).
- **Waits out a freeze.** It won't start while it's 34 °F or colder: water freezes on the grass, the walks and
  the pipes. A cold early morning moves the start later in your window. Below freezing all through the window,
  it doesn't water that day ("Too cold to water tomorrow") and waters on the next warmer morning.
- **Waits out the wind**: if tomorrow is windy, the day after is clearly calmer, and every lawn due can wait a
  day, it waits.
- Never puts down more than 1 in at once.


**If the controller's alarm light blinks** and its screen says "NO WATER DAYS" (or "NO START TIMES"), that's usually
fine. When nothing is due, such as in a rainy week, smart watering leaves no watering days on. If no other program can
run either, the controller takes that for a mistake. It stops once a watering is planned.

## When in the day

Each evening it picks tomorrow's start time inside your window ("Start no earlier than / no later than"). It
scores each possible start by:

- **Water lost to wind**, from the hourly wind forecast across the whole run (spray blows away and misses).
- **Water lost to evaporation** while it runs, from the hourly evapotranspiration (hot, sunny hours lose more).
- **How long the grass stays wet before the sun dries it.** Wet leaves overnight invite fungus (brown patch), so
  an evening start costs more than one that ends near sunrise.

The best is usually early morning: cool, calm, and dry by mid-morning. If your water rules only allow evenings,
it still works, but the app warns you.

## Hot afternoons

"Cool hot afternoons" (off by default) adds a short spray, about 0.08 in (2 to 5 minutes), between 1 and 3 pm on
days forecast to reach 100 °F, for cool-season grass (tall fescue, bluegrass, ryegrass). Golf courses call it
syringing: the water on the leaves evaporates and cools them through the worst of the heat. It wets the blades;
it isn't the lawn's watering, which stays in the early morning.

It skips the spray when it's windy (over 12 mph), when rain is on the way, during a rain delay, with the dial off,
and on days or hours your watering rules don't allow.

## New seed or sod

New seed and sod need the top half inch kept damp, not a deep watering every few days. Turn on "New seed or sod"
on the lawn's page and for 3 weeks it waters about 0.1 in (2 to 10 minutes per zone) three times a day, around
9 am, 12:30 and 4 pm. It skips a watering for rain, near freezing, or the midday one on a cool day (under 70 °F).
The lawn is out of the morning plan meanwhile. After 3 weeks it's back to its usual watering, starting full.

The module starts these extras itself, one zone at a time, when nothing else is watering. The controller's
program holds one run time per zone, and that's the morning watering's. If the module is unplugged, the extras
stop and the morning program carries on.

## Keep dry

A smart program waters around Keep dry. It never plans a watering inside the dry time, the hours before included, so the grass is dry when people arrive.

If the lawn can last until the first morning after, it just waits. If the forecast says it would get too dry first (a long event, or a hot week), it tops the lawn up the morning before and says so: "Topping up before Party".

## Lawns and beds

Set up each lawn or bed once, then the zones that water it. Within a lawn, the zones **share** the grass, soil,
fine-tune and what it learns, and water on the same mornings (one that's at least a quarter used goes along
with one that's due, so the lawn stays even). Each zone keeps its **own** sprinklers, sun, and how much water is
left in its roots, so each gets its own minutes.

If two parts are quite different (another grass, or much more sun), make them two lawns: each then learns on its
own.

The app suggests the zones you've already tagged with that kind (Today → Edit zones), and tags untagged ones.

## Sprinklers

How fast a zone puts down water, in inches an hour, turns inches into minutes. You can start with the type
(typical rates: spray heads 1.5, rotors 0.5, rotary nozzles 0.4, drip 0.5, bubblers 1.0), but measuring is
better. The app asks about a rate under 0.25 or over 3, since few sprinklers have one. On the zone's page, **Measure with rain gauges** runs the zone alone for 10 minutes, then asks for the
readings and works out the rate (average depth × 6). Use straight-sided rain gauges (tuna cans work), 4–6 of
them, on a calm morning. Where zones overlap, put them in this zone's own area, up to about halfway to the
next zone's sprinklers, skip any that only caught spray from another zone, and empty them between zones.
10 minutes keeps a fast spray zone under the top of a 1.5 inch gauge.

When sprinklers put water down faster than the soil soaks it in (spray heads on loam or clay), it waters in
rounds (up to 6) with a soak between: 15 minutes for sand, 30 for loam, 60 for clay.

## Slopes

Water runs off a slope sooner, so a sloped zone gets the same water in shorter rounds. Each zone has its own slope, as
a percent: the rise over the run, so 1 foot down in 10 feet along is 10%. Needs module firmware 0.1.5.

| Slope | What it can take at a time, next to flat ground |
|---|---|
| Up to 3% | the same |
| 6.5% | 73% |
| 10% | 55% |
| 15% and up | 40% |

In between, it blends. The 73% and 55% are the averages over soil types in the NRCS table of maximum sprinkler rates
in [UC ANR Publication 8216](https://ccfruitandnuts.ucanr.edu/sites/default/files/2013-04/165622.pdf) (bands of 5–8%
and 8–12%, against 0–5%). The table stops at 12%; the 40% is our estimate.

**Measuring it.** On the zone's page (or while setting up a lawn), **Measure with this phone**: lay a straight board on
the ground pointing downhill, stand the phone on the board on its long edge, hold it still and add the spot. A few
spots are averaged. On its edge, the camera bump doesn't tip it. No board or no iPhone: pick Flat, Slight, Moderate or
Steep. If a zone is part flat and part hill, use the hill, since that's where runoff starts.

**Limits.** The controller takes 6 start times, so 6 rounds is the most, and every zone in the program runs in every
round. When a slope's extra rounds don't fit your watering window, it uses fewer rather than skip the watering. Very
steep clay under spray heads can still run off; drip or slower nozzles are the real fix there.

**Drip and bubblers** put water at the roots, so none is lost to wind or evaporation and the leaves stay dry.
Those zones get no extra minutes for wind, don't wait out a windy day, can run at any hour of the window, and
skip the afternoon cool spray (which works by wetting the blades). For drip under grass, the rate is
231 × emitter gallons an hour ÷ (emitter spacing × line spacing, in inches): 0.6 gph emitters every 12 inches
on lines 12 inches apart is about 0.96 in/hr.

## Sun

Full sun, part shade or mostly shade is enough for most zones. If a house or tree shades a zone part of the day,
pick **By the hour** and say when shade reaches it (and, for morning shade, when the sun does) as you see it
today. From your location and that day's sun, the module works out how high the house or tree reaches in the sky,
then for every other day of the year when the sun drops behind it: earlier in winter, later in summer. Each hour
in shade counts about half as drying as an hour in sun, so afternoon shade (the hottest hours) saves more water
than morning shade.

It doesn't model the sun setting further south in winter, so it's a close estimate, not a 3D model of your yard.

## Telling it how things look

Dry, fine or soggy, on a lawn's page or from a check-in notification. Together with the time since it was last
watered, each answer tunes the lawn, in small steps:

- Dry soon after watering: the soil holds less than thought (sandier, or shallower roots): less water, more often.
- Dry when it should have had plenty: it uses water faster: more water.
- Still fine when it should be nearly out: it holds more, or uses less.
- Soggy the day after watering: that was more than it can take at once: less at a time.

Each zone in a lawn learns on its own. If only part looks off (a strip between pavers, a shady side), choose it
under **Which part** first, and only that part learns from the answer.

**Check-ins**: now and then, between 5 and 7 pm, it asks about one lawn, when the answer teaches it the most (a
lawn that should be nearly due, or one watered the day before). At most one a day, and each lawn less often as it
learns (3 days apart at first, up to 2 weeks). Turn them off in the app or with the notification's Stop asking.

## What to look for

Dry, Fine and Soggy are about how the lawn looks and feels, not whether the blades are wet. Dew and sun change that by the hour.

- **Dry:** footprints stay pressed in instead of springing back, a dull blue-gray tint, blades folded or curled, or straw-colored patches, usually in full sun first.
- **Fine:** green, and footprints spring back within a minute or so.
- **Soggy:** squishy underfoot, puddles or runoff after watering, water standing around heads, mushrooms or moss, or soil still dark and wet a day after watering.

The easiest test is footprints: walk across it late in the day, then look back.

## Soil, by hand

1. Push a trowel or long screwdriver 3–6 in into the ground and pry up a small plug. The day after watering is
   easiest.
2. Take a walnut-sized lump, pick out roots and pebbles, and add a few drops of water until it's like damp putty.
3. Squeeze it into a ball. Falls apart and feels gritty: sandy. Holds but crumbles when poked: loam. Holds firm
   and sticky: step 4.
4. Push it into a ribbon between thumb and finger. Breaks before an inch: loam. Longer and sticky: clay.

Try two or three spots. If you pick wrong, the looks correct it over a few weeks.

## The program

Turn it on for a program you don't use for anything else. While it's on, smart watering sets the program's days,
start times and run times, and the app and the module's web page don't offer to edit them (turn it off first; the
program then keeps the last schedule it was given, as an ordinary program). You can have more than one smart
program, say one for the lawns in the morning and one for the beds, each with its own start window. A lawn or
bed is in one of them at most. The programs are planned in order (A to D), and each fits around the waterings the
ones before it planned, since the controller waters one zone at a time.

Every evening at 8 pm it looks a week ahead: it
runs each lawn forward day by day with the forecast (its use, rain, and the waterings it would do) and finds the
next few waterings. The program gets just those days, with the next watering's start time and minutes (a program
has one set for all its days; each evening refines them as the forecast firms up). So the controller, and the app
("Then likely Sat 26, Tue 29"), always show when it really expects to water, and nothing else. The controller is
only written when something changed. The controller knows weekdays, not dates: the 6 days ahead are 6 different
weekdays, so each is one date. If the module goes away, the controller keeps that weekly pattern (say every
Saturday and Tuesday) with the last minutes until it's back. The app warns you when a zone is also in another program (it would get watered
twice) and can take it out.

## It's an estimate

It can't see your lawn. It works from the weather, published numbers for your plants and soil, and what you tell it
about each zone. When you turn it on, the app shows about how long each zone will water, so you can see if something's
off. Look at the lawn and the plan now and then, most of all in the first few weeks, and say when it looks dry or soggy.

## Limits

Before a plan goes to the controller, one last check looks only at the days, starts and minutes in it. It doesn't use
the planner's math, so a mistake there, or a mistyped sprinkler rate, can't turn into hours of water.

| For each zone | Spray heads | Everything else |
|---|---|---|
| In one day | 90 minutes | 4 hours |
| In a week | 6 hours | 14 hours |

And no more than 5.5 inches in any 7 days, counting what was scheduled, even if the module was off and didn't see it
run. In simulated hot, windy desert Julys, tall fescue took 3.7 to 5 inches a week. Fine-tuning a lawn above 1 raises
its weekly limits to match.

A zone over a limit is left out, and the app shows why ("Check its sprinkler rate"). The other zones water as
planned. Very slow sprinklers (under about 0.3 in/hr) can reach the time limits with nothing wrong; measure the rate
first, and if it's right, water that zone from an ordinary program.

Limits cover the smart waterings only. Programs and runs you set yourself are up to you, and the short sprays for new
lawns and hot afternoons have their own: 10 and 5 minutes each. A rate that's only a little off still gives a little
too much or too little, so measuring is worth it. Needs module firmware 0.1.5.
