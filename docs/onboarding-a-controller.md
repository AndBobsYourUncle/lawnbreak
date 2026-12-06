# Onboarding a controller

How to take a Rain Bird controller from "nobody's tried it" to "works", for a person, or for a person with an AI
agent (Claude Code or similar) doing the legwork. It's written to be followed by either. Everything happens through
the module's debug API ([`api.md`](api.md#debugging-the-link)), over Wi-Fi, from wherever your computer is.

## What you need

- The [breadboard build](../hardware/breadboard/), flashed with the standard firmware, plugged into the controller in
  place of the LNK2. Keep the LNK2 safe.
- A computer on the same network as the module: your home Wi-Fi once the module has joined it, or the module's own
  `Lawnbreak-` network. Find its address in the app, or use `http://lawnbreak-XXXX.local` (the last four characters
  of its network name).
- If the module is **claimed**, a key for your computer. In the app: Settings → People with access → Invite, role **Manager**.
  Then `tools/lb.py URL join '<invite link>' "My laptop"`, and use `tools/lb.py URL call POST /api/debug/...`
  instead of `curl` below. An **unclaimed** module is open, so plain `curl` works.

## Ground rules

These hold for a person and doubly for an agent:

1. **Read before writing.** Questions don't change anything. Anything that isn't a known question is a write: say
   what it is and why, and get the person's OK first.
2. **One minute of water at most.** Test a zone run with 1 minute, and send `40` (stop everything) afterwards.
3. **The module refuses firmware-update messages** (`0C` to object manager `0D`), so don't try to get round that.
4. **Before the first write the module keeps a backup** at `GET /api/debug/backup`. Note what's in it.
5. **Finish with `POST /api/debug/end`**, so the module goes back to its normal session.
6. Write down every question and answer. That record is the contribution.

## Step 1: the probe

```
curl -X POST http://MODULE/api/debug/probe
```

It takes about six seconds and answers with a `verdict`. Then:

| Verdict starts | What it means | Next |
|---|---|---|
| Talks like the ESP-Me3 | It's an ME3, or speaks like one | It should just work. If it doesn't, the `error` in `/api/status` says where it stops: open an issue |
| Talks like the ESP-TM2 | The handshake works, and it answers on the slow link | Step 2 |
| The handshake works, but it didn't answer | Session opens, then nothing on either link | Step 2, but also try `listen` straight after the handshake: it may answer at a different speed |
| It answered the handshake, but with a different calculation | The challenge-response differs | Step 4 |
| Something came back, but not in a form we decode | Unfamiliar signalling | Step 4 |
| Nothing heard | Wiring, or the controller is off | Check slots 2, 3 and 4, then probe again |

For comparison, [an ESP-Me3's report](../research/probe-reports/esp-me3.json). Share yours either way: [open a controller report](https://github.com/AndBobsYourUncle/lawnbreak/issues/new?template=controller-report.yml).

## Step 2: map what it answers (slow link)

Open a session, then ask the standard questions one at a time:

```
curl -X POST http://MODULE/api/debug/handshake          # a TM2-like controller ignores the switch to the fast link, so its session stays on the slow one
curl -X POST http://MODULE/api/debug/manchester -d '{"frames":"02"}'
```

Work through these reads ([`research/02-protocol.md`](../research/02-protocol.md) §4 has what each reply means):

| Ask | What it is |
|---|---|
| `02` | model and protocol version |
| `0B` | controller firmware |
| `03 00` | which zones exist (bit mask) |
| `05` | serial number |
| `10`, `12` | the controller's time and date |
| `36` | rain delay |
| `3E` | rain sensor |
| `3F 00` | zones running now |
| `3B 00`, `3B 01` | the run queue |
| `48` | dial on AUTO or OFF |
| `04 xx` | "do you support command xx?" Handy for mapping the rest |
| `20 00 00`, `20 00 10`… | the TM2's schedule pages (global, programs, start times, run times) |

For each, note the reply and whether it matches what the controller's panel shows.

## Step 3: one write, with the person watching

With the person's OK, and only after Step 2 worked:

```
curl -X POST http://MODULE/api/debug/manchester -d '{"frames":"39 00 01 01"}'   # zone 1 for 1 minute
curl -X POST http://MODULE/api/debug/manchester -d '{"frames":"40"}'            # stop everything
```

The person confirms the zone came on and went off, on the panel or in the garden. That's enough to know manual
control works.

## Step 4: when the handshake or signalling differs

The module can't guess its way through an unfamiliar challenge-response. What helps:

- `POST /api/debug/listen` with the line idle, and the `edges` from the probe's handshake: the gaps between edges
  show the signalling. Around 104 µs is 9600 baud; 208 and 416 µs is the 2400-bit Manchester; 417 µs is 2400 baud.
- Several probe reports in a row: different challenges and their answers.
- The real answer is watching an LNK2 talk to the controller. That needs a listener that doesn't load the line,
  like the [tap HAT](../hardware/tap-hat/) and [`tools/tap/`](../tools/tap/). Open an issue: this is where it's
  worth comparing notes.

## Step 5: turn findings into support

The code side, for whoever writes it:

- `firmware/core/controller.cpp`: `request()` sends every question; for a slow-link controller it would use
  `manchester_exchange` instead of `uart_request`, and `run()` would pick the link by model ID after the handshake.
- `firmware/test/sim_link.hpp`: the simulated controller. `tm2 = true` gives a TM2-like one to build against.
- `firmware/test/test_core.cpp`: add checks for the new controller; `make test` runs them.
- Update [`compatibility.md`](compatibility.md) with what's now known, and open a pull request.

## For agents: quick reference

- Base URL: the module's address. All debug routes are under `/api/debug`. Bodies are JSON; frames are hex payloads,
  comma-separated for a burst; the module adds framing and checksums.
- `GET /api/debug` shows the pause, the newest probe, whether a backup exists, and the last 300 log lines.
- A step pauses the module's own session for two minutes; `POST /api/debug/end` ends it early.
- Replies to a question have the opcode plus `0x80` (`02` → `82`). `01 xx` is an ACK, `00 xx cc` a NAK
  (`cc`: 01 not supported, 02 bad length, 04 bad data).
- Ask the person before anything that isn't in the read table above.
