# Tap HAT build guides

**[Open the v2 guide](https://andbobsyouruncle.github.io/lawnbreak/hardware/tap-hat/guide/v2/build-guide.html).**

One interactive HTML guide per board revision. Each step's board diagram is drawn to scale from the
real board file, via `board.json`.

`v2/`: built from `../tap-hat.kicad_pcb` (pin headers, LED, threshold test pins). v1, the first board, isn't published.

## Files
- `<ver>/build-guide.template.html`: **edit this.** The page with `__BOARD__` where the board data goes.
- `<ver>/board.json`: the board data, made by `dump_board.py` (KiCad's Python) and `minify_board.py`.
- `<ver>/build-guide.html`: **generated.** This is the file that gets published.

## Rebuild
```
./make_guide.sh v2 --dump   # after the board changes: re-dump board.json, then build
./make_guide.sh v2          # after editing only the template
```
