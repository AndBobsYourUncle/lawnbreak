# Probe reports

Reports from the module's probe (`POST /api/debug/probe`, or **Run the probe** on its page), one per controller
we've seen. Each is the JSON the probe returns. See [`docs/onboarding-a-controller.md`](../../docs/onboarding-a-controller.md).

| File | Controller | Verdict |
|---|---|---|
| [`esp-me3.json`](esp-me3.json) | ESP-Me3, firmware 3.11.1 | Handshake, then the fast link. Model 9. It also answers `02`, `0B` and `03 00` on the slow link before the switch |
