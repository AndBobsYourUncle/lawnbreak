#!/usr/bin/env python3
"""The module's ESPHome API against Home Assistant's own client library (aioesphomeapi), on the simulator.

    python3 -m venv /tmp/esph && /tmp/esph/bin/pip install aioesphomeapi
    make sim && /tmp/esph/bin/python test/esphome_test.py

Starts ./build/rbmod-sim with the ESPHome API on, then: a wrong key and no key are refused the way Home Assistant
expects, the device info and entities read back, a valve goes opening -> open and waters the zone, the watering
events arrive, and the command is logged as Home Assistant's.
"""
import asyncio, json, os, subprocess, sys, time, urllib.request

from aioesphomeapi import APIClient, InvalidEncryptionKeyAPIError, RequiresEncryptionAPIError, ValveInfo

HTTP, PORT = 18199, 16153
failed = 0


def check(ok, what):
    global failed
    print(("ok   " if ok else "FAIL ") + what)
    failed += not ok


def get(path):
    return json.load(urllib.request.urlopen(f"http://127.0.0.1:{HTTP}{path}"))


async def main():
    key = get("/api/esphome")["key"]
    try:
        await APIClient("127.0.0.1", PORT, None, noise_psk="A" * 43 + "=").connect(login=True)
        check(False, "a wrong key is refused")
    except InvalidEncryptionKeyAPIError:
        check(True, "a wrong key is refused (Home Assistant: invalid key)")
    try:
        await APIClient("127.0.0.1", PORT, None).connect(login=True)
        check(False, "no key is refused")
    except RequiresEncryptionAPIError:
        check(True, "no key is refused (Home Assistant: asks for the key)")

    cli = APIClient("127.0.0.1", PORT, None, noise_psk=key)
    await cli.connect(login=True)
    di = await cli.device_info()
    check(di.name == "sim-esphtest" and di.friendly_name == "Test yard" and di.manufacturer == "Lawnbreak", "device info")
    ents, _ = await cli.list_entities_services()
    valves = [e for e in ents if isinstance(e, ValveInfo)]
    check(len(valves) == 13 and valves[0].name == "Zone 1", "a valve per zone")
    states, events = {}, []

    def on_state(s):
        states[s.key] = s
        if type(s).__name__ == "Event":
            events.append(s.event_type)

    cli.subscribe_states(on_state)
    await asyncio.sleep(1)
    check(len(states) > 20, "states arrive")
    v = valves[0]
    cli.valve_command(v.key, position=1.0)
    seen = []
    for _ in range(40):
        await asyncio.sleep(0.25)
        s = states.get(v.key)
        t = (s.position, int(s.current_operation)) if s else None
        if not seen or seen[-1] != t:
            seen.append(t)
        if t == (1.0, 0):
            break
    check(seen[-2:] == [(0.0, 1), (1.0, 0)], f"the valve goes opening, then open {seen}")
    await asyncio.sleep(1)
    cli.valve_command(v.key, position=0.0)
    for _ in range(20):   # the module's history notices runs once a second
        await asyncio.sleep(0.5)
        if len(events) >= 2:
            break
    check(states[v.key].position == 0.0, "and closes")
    check(events[:2] == ["started", "finished"], f"watering events {events}")
    act = get("/api/activity")
    act = act if isinstance(act, list) else act.get("activity", [])
    check(any(a.get("who") == "Home Assistant" and "Ran Zone 1" in a.get("what", "") for a in act), "logged as Home Assistant")
    await cli.disconnect()


here = os.path.dirname(os.path.abspath(__file__))
sim = subprocess.Popen([os.path.join(here, "..", "build", "rbmod-sim"), str(HTTP), "sim-esphtest", "Test yard"],
                       env={**os.environ, "LB_SIM_ESPHOME": str(PORT)}, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    for _ in range(50):
        try:
            get("/api/esphome")
            break
        except Exception:
            time.sleep(0.1)
    time.sleep(2)   # the simulated controller connects
    asyncio.run(main())
finally:
    sim.terminate()
print("all passed" if not failed else f"{failed} failed")
sys.exit(1 if failed else 0)
