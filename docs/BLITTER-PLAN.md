# Blitter fill: plan (synchronous version DONE 2026-11-16, see DEVELOPMENT.md; QBlit stretch NOT done: planned for 1.1)

**Start:** after Paul's weekly usage reset, 2026-11-16 at 4 pm PT. Paul asked to hold the work until then.

## Why (measured by the amiga-hw benchmark, see DEVELOPMENT.md)
- Full screen (256x160x4): blitter fill renders ~30% faster than the CPU asm filler
  (ticks/20 frames at rest / twist, KS1.3: 135/143 -> 94/102; KS3.1: 132/140 -> 87/96). Estimated live ~6.3 -> ~8 fps (not measured).
- Window (2 planes): only ~5% -> not worth it. "Blitter for black faces only" is the slowest variant: do not do it.
- The prototype is `src/blitfill.s` (BENCH debug modes 8/16/32 only; the live loop never calls it).

## Scope (synchronous version, ~1.5-2 days)
1. Harden `blitfill.s` (~300 lines): own-blitter clear of the scratch plane, clip in C, handle all quad shapes the asm filler accepts.
2. `render.c` (~40 lines): OwnBlitter/DisownBlitter around a frame (or per quad), CPU filler fallback; runtime choice
   (blitter only for 4-plane full screen, and not on 68020+/fast-RAM machines where the CPU may win).
3. `main.c` (~40 lines): 320-wide scratch and pattern planes per screen bitmap.
4. On-Amiga check (~80 lines): blitter vs CPU frames may differ only at quad edges (known: top row of each quad, line x +-1 px);
   interiors and checker phase identical.
5. Run on KS1.3, KS3.1 and cycle-exact WinUAE; update the checksums and DEVELOPMENT.md; re-run `tests/run_fill_test.sh`.

## Stretch (2-3 more days, uncertain 10-20%)
Interrupt-driven queue (QBlit or own blitter interrupt) so the CPU and blitter work on different stickers in parallel.
Pipelining without a queue gained only 1-3%.

## Risks
- Owning the blitter for 60-90 ms per frame blocks other blitter users, including 1.3 trackdisk MFM decoding: own it per quad or use QBlit.
- The first-dot-to-dummy-word trick is verified only in WinUAE; confirm on real hardware (Paul's A500).
- On an A500 without fast RAM, CPU polling of the blitter steals bus cycles from it.
- Routing by CPU/machine type at runtime.

## Also open (small)
- (Fixed in 1.0: the full-screen title now says "F=window".) KS2.0 untested; no ChangeScreenBuffer path or triple buffering yet.
- Real-hardware "Prove It" run of `rubik FULL` vs `rubik FULL1` (old copy path) to confirm the flicker is gone.
