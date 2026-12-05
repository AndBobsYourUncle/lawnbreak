# Lawnbreak on a breadboard

The no-solder module: a XIAO ESP32S3, two PC817 optocouplers and three resistors on a breadboard, powered by a USB
charger. It joins the controller's accessory port through a 5-pin JST-XH plug with wires in the middle three slots
only, so the controller's 24 V AC (pins 1 and 5) never leaves the controller. Every part is on Amazon.

**Step-by-step guide, with the breadboard drawn hole by hole: [`guide.html`](guide.html).** Open it in a browser.

It's the same circuit as the [module kit](../../docs/module-kit.md) and runs the same firmware. The kit adds a
power supply from the controller and a soldered board, for controllers with no outlet nearby.

```
 controller port              breadboard
 pin 2 TX  ── #1 LED ── pin 3       #1 transistor ── XIAO D0, R1 4.7k to 3V3
 pin 4 RX  ── #2 transistor ── pin 3    #2 LED ◄── R2 470 ◄── 3V3, XIAO D1 pulls it low; R3 4.7k to 3V3
 pins 1, 5 (24 VAC): no wires
```

| File | What |
|---|---|
| `guide.html` | **Generated.** The guide to follow |
| `guide-body.html` | The guide's text, with `@@SVG@@` where the drawing goes. Edit this |
| `make_guide.py` | Draws the breadboard and writes `guide.html`: `python3 make_guide.py` |
| `guide-style.html` | The page's styles |
