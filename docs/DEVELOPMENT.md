# Rubik: development notes

## Layout
- `src/model.c` cube model (pure C; identical to rubik.py's `Cubie`/`rot90`), `src/render.c` fixed-point 3D +
  painter's algorithm, `src/fill.s` 68000 polygon filler, `src/main.c` Intuition window/screen, loop, REPORT/BENCH.
- `build.sh` builds `rubik`, `rubik.adf` (just runs the cube), `rubik-test.adf` (REPORT + BENCH then the cube),
  `rubik-full.adf` (starts full screen) and copies them to `J:\amiga\share`.
- Presets: `J:\amiga\presets\rubik-{,test-,full-}ks13|ks31.uae`; launchers `J:\amiga\Rubik (KS1.3|KS3.1).cmd`.

## Performance lessons (stock 68000)
- 32-bit multiply ~400 cycles, 32-bit divide ~570: the per-vertex math uses adds, `muls.w`, one `divs.w` per vertex.
- The OS `Area*` fill costs ~10 ms per polygon: replaced by our own planar scanline filler (C reference
  `fill_quad_c`, asm `fill.s`, pixel-identical, fuzz-tested on the 68000 under vamos).
- The clear is a blitter `RectFill`; `WaitBlit()` before the first CPU fill (the blit overlaps the 3D math).
- At rest the cube is black face quads + stickers; mid-twist the turning slice is one black slab (one quad per visible slab face) with its stickers sharing the slab face depth key.

## Measured (WinUAE A500, ticks of 1/50 s per 20 frames, 272x136x2 window buffer)
| | KS1.3 | KS3.1 |
|---|---|---|
| at rest | 79 (~13 fps) | 76 |
| mid-twist | 89 (~11 fps) | 85 |
| full screen 256x160x4, at rest / twist | 134 / 142 | 128 / 136 |
Before the asm filler: 95-333 for the window. Bench checksums (both Kickstarts and the host C build agree):
`272x136x2: 562F1CAF`, `256x160x4: 9FE14195`.

## Tests
`tests/run_model_test.sh` (C model vs rubik.py, 2000 twists), `tests/run_host_render_test.sh` (renderer checksums on
the PC), `tests/run_fill_test.sh` (asm vs C filler, 300k random quads, vamos, ~10 min), and on WinUAE
`rubik-test.adf` -> `Work:rubik-report.txt` (diff with `build/ref.txt`) and `Work:rubik-bench.txt`.

## Known limits / ideas
- Workbench window mode uses dithered nearest pens: a 4-colour Workbench cannot show six sticker colours; full screen can.
- The full-screen title still says "F=full screen". Real-hardware and cycle-exact runs not done.
- Paul's cube is faster at rest than twisting; cutting twist cost further would need fewer or smaller polygons.
