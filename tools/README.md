# Tools

| Tool | What |
|---|---|
| [`lb.py`](lb.py) | A command-line Lawnbreak client with its own key, signing requests like the app. For scripts, tests and a second "phone" |
| [`release-firmware.py`](release-firmware.py) | Publishes the ESP32 build as the latest release modules update to ([`docs/releases.md`](../docs/releases.md)) |
| [`sim-fleet.sh`](sim-fleet.sh) | Starts five simulated controllers on this machine, advertised over Bonjour so the app finds them |
| [`fake_broker.py`](fake_broker.py) | A stand-in MQTT broker, for testing the Home Assistant link without one |
| [`gen_tz.py`](gen_tz.py) | Regenerates `firmware/core/tz_table.cpp` from the tz database |
| [`probe_lnk.py`](probe_lnk.py) | A read-only probe of a stock Rain Bird LNK module (uses pyrainbird) |
| [`tap/`](tap/) | The tap HAT's capture and analysis tools, run on the Pi. See [its README](tap/README.md) |
| [`textfit/`](textfit/) | Checks how the app's captions wrap at common iPhone widths |
