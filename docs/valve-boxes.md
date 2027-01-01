# Valve boxes

Where each box is buried, a photo, how to find it, and which zones' valves are in it. They're kept on the module, so
whoever services the yard next sees them. They're never sent to Home Assistant, and someone limited to some zones only
sees those zones' boxes.

- **From a phone:** Today → Map → +. Stand at the box and tap Use my location. Good to several feet.
- **From a survey:** Fleet → Import from a survey (shown with two or more controllers). Good to whatever the receiver was.

The controller can have a pin too: Today → Map → + → Controller (module firmware 0.1.5). Fleet → Every property shows
each property's controller on one map, and the valve boxes once you're close. A property without a controller pin sits in
the middle of its valve boxes. Someone limited to some zones doesn't get the controller's pin.

Each pin says where it came from (a phone, a survey, or placed by hand) and, when that's known, how close it is.

To try the import without a controller: **Try a demo fleet** on the app's first screen or under
Add controller, then Fleet → Import from a survey, with your own CSV or the sample one.

## The CSV

```
point_id,latitude,longitude,controller_id,zone,description,accuracy_m
V001,27.000100,-82.000100,A,4,Front lawn valve,0.014
V002,27.000200,-82.000200,B,4,Rear lawn valve,0.014
```

Only latitude and longitude are required, in decimal degrees. Columns can be in any order, and others are ignored.

| Column | Also read as | |
|---|---|---|
| `point_id` | `valve_id`, `point`, `name`, `id` | Keep it the same between surveys: it's how a box is recognized (40 chars) |
| `latitude`, `longitude` | `lat`, `lon`, `lng` | WGS84. Points in another datum, such as NAD83, can sit a few feet off |
| `controller_id` | `controller` | Any label. You say which controller each one is; one that matches a controller's name is chosen for you |
| `zone` | `zones`, `station` | `4`, `Zone 4`, or `4;5` for a box with several. Or give each zone its own line with the same point ID |
| `description` | `note`, `desc` | How to find it (120 chars) |
| `accuracy_m` | `accuracy_ft`, `lateral_rms`, `hrms` | Meters, unless the name ends in `_ft` |

Files with only northing and easting are refused: they don't say which grid or units they're in, and a wrong guess
would put every box in the wrong place. Export latitude and longitude instead.

## Importing again

Nothing is saved until you've seen the list. For each point:

- A box with that point ID is updated. Its photo, its note and any zones added in the app stay.
- Otherwise, a box marked from a phone for that zone takes the surveyed place, and keeps its photo and note.
- Otherwise it's a new box. If that takes the last zone out of a box with a photo, the list says so first.

Points without a zone, or with one the controller doesn't have, wait until you choose one. Two points for the same zone
are left out until one is changed.
