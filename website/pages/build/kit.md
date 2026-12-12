---
title: The module kit
description: A Lawnbreak module you solder yourself: a small through-hole board powered by the controller itself. Board files, the full parts list and a step-by-step guide.
lede: A Lawnbreak module on a small board you solder yourself, powered by the controller. About 15 through-hole parts, nothing surface-mount, nothing to adjust.
---

<div class="actions" markdown="0">
<a class="btn primary" href="/build/kit-guide">Open the build guide</a>
<a class="btn quiet" href="https://github.com/AndBobsYourUncle/lawnbreak/raw/main/hardware/module-kit/fab/module-kit-gerbers.zip">Download the board files (.zip)</a>
</div>

## What it is

A 55 × 36 mm board that plugs into the controller's accessory port, where the LNK2 goes, and carries a XIAO
ESP32S3 in sockets. It takes its power from the controller's 24 VAC, so it needs no outlet nearby. Two
optocouplers pass the controller's data by light, so the controller's side and the module's side share no ground.
It runs the same firmware and works with the same app as every Lawnbreak module.

The first kit is built and running an ESP-Me3. If you'd rather not solder, or not handle the controller's 24 VAC
at all, the [breadboard build](/build/breadboard) uses the same optocouplers and runs from a USB charger.

## Get the board made

The zip has the Gerbers and drill files. Upload it to a board maker such as JLCPCB or PCBWay. It's an ordinary
2-layer board, so the default options are fine. They usually make five; the guide uses a spare for practice.

The KiCad files, and the script that generates the board, are [on GitHub](https://github.com/AndBobsYourUncle/lawnbreak/tree/main/hardware/module-kit).

## The parts

{{bom: hardware/module-kit/bom.csv}}

You'll also want a temperature-controlled iron, lead-free solder, flush cutters, solder wick and a multimeter.
The [build guide](/build/kit-guide) lists everything at the start.

## Build it

The [build guide](/build/kit-guide) goes through it in 16 steps, each with the board drawn to scale and the
step's parts highlighted. It takes about an hour, plus making the cable to the controller. Then
[install the firmware](/build/flash) on the XIAO and set it up from the app.

**Never connect the XIAO's USB to a computer while the board is plugged into the controller.** Flash it on the
bench first; after that it updates over Wi-Fi.
