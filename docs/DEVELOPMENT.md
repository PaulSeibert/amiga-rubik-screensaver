# Rubik: development notes

## Layout
- `src/model.c` cube model (pure C; identical to rubik.py's `Cubie`/`rot90`), `src/render.c` fixed-point 3D +
  painter's algorithm, `src/fill.s` 68000 polygon filler, `src/main.c` Intuition window/screen, loop,
  REPORT/BENCH/FLICKER, `src/blitfill.s` blitter polygon filler (full screen, 4 planes, 68000/68010).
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

## Full screen: double buffering (the 1.0 flicker)
1.0 drew off screen and then, after `WaitTOF()`, copied the 256x160x4 frame into the visible screen with
`BltBitMapRastPort`. graphics copies plane by plane and the copy took ~200 raster lines (start ~line 21,
last plane done ~line 216-241), while the cube starts at raster line 70: in 104-119 of 150 frames
(`rubik FLICKER`, KS1.3 and KS3.1) the beam scanned the cube with planes 0-1 already new and 2-3 still
old. Frame captures show those frames as wrong-colour wrecks for one vertical blank (44 of 300 captures
at 18 fps on KS1.3 were such one-off frames; 0 after the fix). The window (2 planes, 272x136) finishes its
copy before the beam reaches it, so it never flickered.

Now the full screen has two screen bitmaps: Intuition's own and `scrbm2` (same layout; title bar and
margins copied in once). The renderer draws straight into the hidden one (a `BitMap` whose plane
pointers point at the cube area, `render_target()` swaps the planes, `fill_planes()` in fill.s), so
there is no copy at all. The swap sets `RasInfo->BitMap` and then:
- graphics < V39 (1.3): `MakeScreen` + `RethinkDisplay`. It waits for a vertical blank itself (it
  returned after one in 150/150 frames), so the extra `WaitTOF` is skipped then (own VERTB counter).
  1.20 vertical blanks per swap. 1.3's `ScrollVPort` takes 215 raster lines: slower.
- graphics V39+ (3.1): `ScrollVPort`, 76-80 raster lines, then `WaitTOF`. `RethinkDisplay` costs 2.8
  vertical blanks per swap there (slower than the 1.0 copy). `ScrollVPort` pokes the copper lists in
  place, so it must not overlap the copper loading the bitplane pointers at the screen top: it starts
  only between the screen top + 8 and 300 - (longest call seen), under `Forbid()`. Without the end
  limit 8/150 calls ran into the next frame; with it 0/150.
- The screen title (fps) is drawn by Intuition into its own bitmap only: `set_title` marks it, and the
  bar is copied into `scrbm2` before `scrbm2` is shown.
- `rubik FULL1` keeps the 1.0 path for comparisons. 2.0 (V36-V38) is untested: it takes the
  `RethinkDisplay` path, which is correct on both tested Kickstarts.

Full screen live (FLICKER, 150 frames incl. simulation and swaps, WinUAE A500 non-cycle-exact):
| | 1.0 copy | double-buffered (default) |
|---|---|---|
| KS1.3 | 5.8 fps, copy overran the beam in 104/150 | 6.3 fps (RethinkDisplay), 0 torn |
| KS3.1 | 5.9 fps, overran in 119/150 | 6.3 fps (ScrollVPort), 0 straddling swaps |

## Blitter polygon fill (src/blitfill.s, live in full screen)
Live since the blitter integration: `render_blitter_init()` (called by `open_display` for full screen,
`rubik FULL NOBLIT` / `FLICKER NOBLIT` skip it) allocates a chip scratch plane and checker plane at the
screen's 40-byte row pitch and the row table. It declines (CPU filler) unless the bitmap has 4 planes, the
CPU is not a 68020+ (`AttnFlags`), the planes are word aligned and fill.s is usable. `render_frame`
owns the blitter from the first fill to the end of the frame (OwnBlitter/DisownBlitter; the 3D math, the
swap and the WaitTOF run without it), every quad `blit_quad` accepts goes to the blitter, the others
(a vertex outside the buffer, one row, touching row 0) to fill.s after a WaitBlit (painter order).
`render_target` points the blitter at the new back buffer. The vertices on a quad's top row are moved up
one row for the edge lines so a quad keeps its top row (an edge owns rows (top, bottom]).
Measured (WinUAE A500, ticks/20 frames rest/twist, 256x160x4): KS1.3 CPU 135/143 -> blitter 94/103;
KS3.1 128/137 -> 75/83. Live FLICKER (150 frames): KS1.3 6.3 -> 8.8 fps (RethinkDisplay), KS3.1 6.3 -> 9.2
fps (ScrollVPort, 0/150 straddling). The blitter frames equal the CPU frames except on quad edges
(612/396 of 40960 pixels differ, none away from an edge; `rubik BENCH` prints `check ... PASS` and
`live path ... PASS`); blitter frame checksum 5FD7B33F on both Kickstarts (CPU 9FE14195 unchanged).
The blitter is owned for most of each frame (~60 ms): other blitter users (trackdisk MFM decode on 1.3)
wait until the frame ends. Verified only in WinUAE (non-cycle-exact): the dummy-word first dot needs a
real A500 run. `tests/run_fill_test.sh` links blitfill.o (never run under vamos, which has no blitter).

### Prototype measurements (before the integration)
Classic method per quad: the edges as blitter lines (XOR, one dot per row, first dot to a dummy word)
into a scratch plane, area fill (descending, inclusive) of the bounding box, a masked copy into each
plane (`A|C`, `~A&C`, or `AB|~AC` with B = a checkerboard plane for the dithered pens), clear the box.
`rubik BENCH` appends: the same four quads as the asm micro-bench (asm / CPU share only / waiting
after each quad / pipelined), then real frames drawn by the CPU, all-blitter and hybrids, with the
pixels that differ from the CPU frame. Ticks per call count (KS1.3; KS3.1 within a few ticks):

| quad (rows) | 2 planes asm | blitter | 4 planes asm | blitter |
|---|---|---|---|---|
| big face (126) x100 | 52 | 71 | 102 | 105 |
| sticker (16) x1000 | 71 | 59 | 118 | 72 |
| narrow (21) x1000 | 71 | 46 | 120 | 54 |
| tiny (4) x2000 | 76 | 74 | 105 | 83 |

The CPU share of a blitter quad is ~5k cycles whatever its size (4 ticks per 100 big quads): small
quads are CPU-bound, big ones blitter-bound (4 passes over the box per plane against the CPU's one).
Real frames, ticks/20 frames at rest / mid-twist (KS1.3): window 79/89 CPU, 75/85 all-blitter,
75/84 blitter for everything but the body quads, 82/93 blitter for the body quads only; full screen
135/143 CPU, 94/102 all-blitter, 102/112 stickers only, 126/136 body only. The blitter frames differ
from the CPU ones only on quad edges (606/299 of 40960 pixels in the 4-plane rest/twist frames): an
edge owns rows (top, bottom], so each quad loses its top row, and Bresenham x differs from the CPU's
DDA by a pixel; interiors and checker phase are identical. Blitter checksums agree on both Kickstarts.

## Tests
`tests/run_model_test.sh` (C model vs rubik.py, 2000 twists), `tests/run_host_render_test.sh` (renderer checksums on
the PC), `tests/run_fill_test.sh` (asm vs C filler, 300k random quads, vamos, ~10 min), and on WinUAE
`rubik-test.adf` -> `Work:rubik-report.txt` (diff with `build/ref.txt`), `Work:rubik-bench.txt` and
`Work:rubik-flicker.txt` (raster lines of the 1.0 copy and of both swap methods).

## Known limits / ideas
- Workbench window mode uses dithered nearest pens: a 4-colour Workbench cannot show six sticker colours; full screen can.
- The full-screen title still says "F=full screen". No real-hardware run yet. A cycle-exact WinUAE
  run (KS1.3, cycle_exact + blitter_cycle_exact) gave FLICKER and BENCH within 1-2 ticks of the
  numbers above.
- Paul's cube is faster at rest than twisting; cutting twist cost further would need fewer or smaller polygons.
- Double buffering waits ~1 frame per swap for the vertical blank; a third bitmap would remove that wait.
- Window mode still uses the CPU filler (2 planes: blitter only ~5% faster). A 4-plane Workbench window
  is not routed to the blitter either (unmeasured; render_blitter_init would accept it).
- Blitter queue variant (QBlit / blitter interrupt, CPU and blitter on different quads) is not done.
