---
title: Integrations
description: Connect Lawnbreak to your own tools with API keys, the module's HTTP API and live event stream, and the lb.py command-line client.
order: 15
group: Sharing and connecting
---

Every module has a documented HTTP API on your home network. The app, the web page and Home Assistant all use it, and so can your own tools: Homebridge, Node-RED, a shell script, or anything else that can make a web request.

This page is the short version. The full reference, with every request and reply, is [docs/api.md on GitHub](https://github.com/AndBobsYourUncle/lawnbreak/blob/main/docs/api.md).

For Home Assistant, you don't need any of this: see [Home Assistant](/docs/home-assistant).

## API keys

Once a controller is claimed, every request must come from someone with access. For a script or another app, that's an **API key**: a long secret that works like a person's access, with its own role, zones and end date.

### Making a key

You need to be the owner.

1. Go to **Settings** → **Access** → **People with access**.
2. Under **Integrations**, tap **New API key**.
3. Say what it's for, like "Homebridge". The name shows in the activity log whenever the key is used.
4. Pick a **Role**: **Viewer**, **Operator** or **Manager**. A key can't be an owner: managing access stays with people.
5. For a viewer or operator, you can turn off **All zones** and pick some.
6. Choose how long it **Works**: **Until revoked**, **30 days**, **90 days** or **1 year**.
7. Tap **Create**.

The key is shown **once**. Tap **Copy key** and keep it somewhere safe. Lawnbreak keeps only a fingerprint of it, so a lost key can't be shown again: revoke it and make another.

The owner can also make keys on the module's [web page](/docs/web-page), under **Settings** → **People with access** → **Integrations**.

### Revoking a key

In **People with access**, swipe left on the key under **Integrations** and tap **Revoke**. Anything using it stops working at once.

## Using a key

Send the key with each request, in a header:

```
curl -H 'Authorization: Bearer lbk_…' http://lawnbreak-1a2b.local/api/status
```

Use your module's own address. The app's **Try it** section shows the exact command for your controller.

Keys work on your home network. From away, a script needs to go through the relay's encrypted tunnel, which [lb.py](#lbpy) can do.

## What the API can do

Every reply is JSON. Commands wait for the controller to confirm, and reply with the fresh status. Some of the most useful requests:

| Request | What it does |
|---|---|
| `GET /api/status` | Everything now: what's watering, the queue, the dial, the rain delay, every zone. |
| `GET /api/events` | The live event stream (below). |
| `POST /api/zones/3/run` with `{"minutes":5}` | Water zone 3 for 5 minutes. |
| `POST /api/stop` | Stop all watering. |
| `POST /api/advance` | Skip to the next zone. |
| `POST /api/programs/A/run` | Run program A now. |
| `PUT /api/rain-delay` with `{"days":2}` | Set a rain delay. |
| `GET /api/programs` | All the programs, with their days, start times and run times. |
| `GET /api/history/7` | Every watering over the last 7 days. |

What a key may do depends on its role, as for a person:

| Role | Allows |
|---|---|
| Viewer | Reading everything. |
| Operator | Also running, stopping and skipping zones, and rain delay. Limited to its zones, if you picked some. |
| Manager | Also programs, zone names and the other settings a manager can change. |

A refused request comes back with an error saying why.

## Live events

`GET /api/events` is a stream of Server-Sent Events. It sends the full status straight away, then again on every change. The status includes the controller's clock, so that's about once a second. It's how the app and the web page stay live, and it's the easiest way to react to watering starting and stopping.

Browsers' built-in event source can't send headers, so add the key to the address instead:

```
http://lawnbreak-1a2b.local/api/events?api_key=lbk_…
```

## Homebridge, Node-RED and scripts

There's no dedicated Homebridge plugin or Node-RED node. Anything that can make an HTTP request with a header can use a key:

- **Node-RED**: an http request node with the `Authorization` header, for example to stop watering when a rain sensor trips.
- **Homebridge**: a plugin that maps switches to web requests, pointed at the run and stop requests above.
- **Scripts**: `curl` in a shell script or a scheduled task.

Give each tool its own key, with the smallest role and fewest zones it needs. Then you can revoke one without touching the others, and the activity log shows which one did what.

## lb.py

`lb.py` is a small command-line client included in the project's `tools` folder. Rather than an API key, it makes its own key, like another phone, and joins with an invite link. It can also reach the module from anywhere, through your relay.

```
lb.py URL join 'lawnbreak://join?…' "My laptop"     join with an invite link
lb.py URL status                                   what's happening now
lb.py URL run 4 10                                 water zone 4 for 10 minutes
lb.py URL get /api/activity                        any GET request
lb.py URL call PUT /api/rain-delay '{"days":1}'    any request
```

`URL` is the module's address, such as `http://lawnbreak-1a2b.local`. From away, give `-` as the address and add `--relay`, `--box` and `--id`, and it goes through your relay's encrypted tunnel. To invite it, make an invite link in the app (see [Sharing](/docs/sharing)) and pass it to `join`. It needs Python 3 and `pip install cryptography websockets`. The source and full usage are in [tools/lb.py on GitHub](https://github.com/AndBobsYourUncle/lawnbreak/blob/main/tools/lb.py).
