# Module kit build guide

`build-guide.html` is the step-by-step assembly guide for the module kit: every step with a to-scale board view, drawn from
the real board file, and checkboxes that the browser remembers. **[Open it](https://andbobsyouruncle.github.io/lawnbreak/hardware/module-kit/guide/build-guide.html)**.

It uses the same tooling as the tap HAT's guide: `board.json` comes from [`../../tap-hat/guide`](../../tap-hat/guide)'s
`dump_board.py` and `minify_board.py`, and is pasted into `build-guide.template.html` at `__BOARD__`.

```
./make_guide.sh --dump   # after the board changes (needs KiCad's Python)
./make_guide.sh          # after editing the template
```
