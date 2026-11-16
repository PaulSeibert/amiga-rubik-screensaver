# Rubik: SPEC

A self-scrambling Rubik's Cube screensaver for the Commodore Amiga, in C. A port of
`rubik.py` (itself a Python/PyOpenGL take on the xscreensaver "rubik" hack by Marcelo Vianna).

## Behaviour (must match rubik.py)
- 3x3x3 cube, 26 visible cubies, 54 stickers, standard colours (red/orange/white/yellow/green/blue).
- Forever: pick a random slice (axis 0-2, layer -2/0/2, direction +-1), turn it 90 degrees at
  220 deg/s, commit the turn (positions and sticker directions permuted exactly as `rot90`), pause
  0.12 s, repeat.
- The whole cube spins on three slowly drifting angular rates and wanders on sines.
- Keys: Esc/Q quit, Space pause, F toggle window / full screen. Close gadget quits. In full screen a mouse click quits.

## Platform
- Kickstart 1.3+, 68000, 512K chip, no FPU. V33 APIs only (`-mcrt=nix13`).
- Default: a window on Workbench (uses the Workbench palette: colours are dithered to the
  nearest pen pairs, so a 4-colour 1.3 Workbench gets a 4-pen approximation).
- `F`: 320x200x4 custom screen, true 14-colour palette with lit/shaded variants. Double-buffered:
  the cube is drawn into the hidden one of two screen bitmaps, which is shown from a vertical
  blank on, so the beam never shows a half-drawn or half-copied frame (no flicker).
- `rubik FULL` starts full screen. `rubik REPORT` prints the cube state after 2000 scripted twists
  (diffed against rubik.py by tests/run_model_test.sh). `rubik BENCH` times the renderer headlessly.

## Targets
- Move model identical to rubik.py (proved: 2000-twist state dump equal, on the host and on the emulated Amiga).
- Frame rate: >= 10 fps in the Workbench window on a stock A500; the twist must look smooth.
- Starts with one double-click / one `.cmd`; no ROMs or Commodore files in the repo.

## Tests (TDD)
- `tests/run_model_test.sh`: C model vs the real `rubik.py` model, 2000 twists, host.
- `rubik REPORT` on WinUAE (KS1.3 + KS3.1) diffed with the same reference.
- `rubik BENCH` ticks per 20 frames, recorded in docs/DEVELOPMENT.md.
- `rubik FLICKER` (full screen, raster lines logged per frame): the double-buffered swap must never
  run into the top of the next frame; the 1.0 single-buffered copy is measured alongside as the
  failing reference (its copy is still running when the beam reaches the cube in ~75% of frames).
