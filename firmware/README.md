# rbmod: the module firmware

Replaces the LNK2. It opens and keeps the session with the ESP-Me3, polls it like the LNK2 does, and serves
the API (`docs/api.md`) plus a built-in web page. It runs on the Pi + tap HAT today. The ESP32 port only
replaces `platform/`.

| Dir | What | Portable? |
|---|---|---|
| `core/` | protocol, Manchester encode/decode, session + polling + commands (`Controller`), API | yes (C++17, no OS calls) |
| `net/` | small HTTP server + Server-Sent Events on POSIX sockets | yes (POSIX sockets exist on ESP-IDF) |
| `web/` | the built-in page (embedded at build time) | yes |
| `platform/linux/` | Pi link: GPIO12 bit-bang / UART5, GPIO5 capture / UART3; `main.cpp` | Pi only |
| `test/` | simulated ME3 (`sim_link.hpp`), core tests, and the whole module against the simulator | host |
| `deploy/` | systemd unit, Bonjour advert, `install.sh` | Pi |

```
make test                     # any machine: 37 checks against the simulated controller
make sim && ./build/rbmod-sim 8099   # the full module + web page against the simulator
./deploy/install.sh           # on the Pi: build, install, start at boot (port 8080)
journalctl -u rbmod -f        # its log on the Pi
```

Hardware: the tap HAT with the TX path enabled (v1: SJ5 bridged; v2: cap on JP1) and **the LNK2 off J2**.
Only one program may talk to the controller, so `install.sh` stops `sniff.py`/`talk.py`. To use the
capture tools again: `sudo systemctl stop rbmod`.
