# Module kit

A single-sided, all through-hole board that carries a XIAO ESP32S3 and powers it from the controller. **How it works,
the parts and the board: [`docs/module-kit.md`](../../docs/module-kit.md).** **Build it: [open the guide](https://andbobsyouruncle.github.io/lawnbreak/hardware/module-kit/guide/build-guide.html)**, step by step with the board drawn to scale.

| File | What |
|---|---|
| `design.py` | **Source of truth:** every part, footprint and net. `python3 design.py` checks the isolation domains |
| `build_board.py` | Placement, footprints, rules, pours and silkscreen (KiCad pcbnew API) |
| `build.sh` | Full rebuild: place → Freerouting → import → DRC → isolation and silkscreen checks → renders → fab zip |
| `check_isolation.py`, `check_silk.py`, `crt_check.py`, `drc_summary.py` | The checks `build.sh` runs |
| `module-kit.kicad_pcb` | The board. Open it in KiCad to inspect |
| `fab/module-kit-gerbers.zip` | **Upload this to JLCPCB** (Gerbers and drill files) |
| `bom.csv` | Parts, part numbers and sources |
| `renders/` | 3D renders, top and bottom |
| `guide/` | The build guide: `build-guide.html` and the files it's made from |
