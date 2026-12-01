/* Rubik 1.0: a self-scrambling Rubik's Cube screensaver for AmigaOS 1.3 (V33) and later.
 * Port of rubik.py (after the xscreensaver "rubik" hack by Marcelo Vianna).
 * Written for Paul Seibert. (c) 2026 Desert Palms Software. Freeware.
 *   rubik          open a window on Workbench      F = full screen, Space = pause, Esc/Q = quit
 *   rubik REPORT   self-test: 2000 twists, state dump on stdout (diffed against rubik.py)
 *   rubik BENCH    renderer timings and checksums (+ the bench-only blitter filler, blitfill.s)
 *   rubik FLICKER  full screen, raster lines of the 1.0 copy vs the double-buffered swaps
 *   rubik FULL1    full screen the 1.0 way (single-buffered copy): only to compare, it flickers */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/interrupts.h>
#include <hardware/intbits.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <devices/inputevent.h>
#include <graphics/gfx.h>
#include <graphics/gfxbase.h>
#include <graphics/view.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include "model.h"
#include "render.h"

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static const char version[] __attribute__((used)) =
    "$VER: Rubik 1.0 (14.11.2026) (c) 2026 Desert Palms Software. Freeware.";

/* ---------------------------------------------------------------- random */
static ULONG seed = 12345;
static ULONG rnd(void)
{
    seed = (seed * 1103515245UL + 12345UL) & 0x7FFFFFFFUL;
    return seed >> 8;
}

/* ---------------------------------------------------------------- output helpers */
static BPTR out;
static void puts_out(const char *s)
{
    long n = 0;
    while (s[n]) n++;
    Write(out, (APTR)s, n);
}
static int fmt_int(char *d, int v)
{
    char t[12]; int n = 0, k = 0;
    if (v < 0) { d[k++] = '-'; v = -v; }
    if (v == 0) t[n++] = '0';
    while (v) { t[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) d[k++] = t[--n];
    d[k] = 0;
    return k;
}
static int ap(char *d, int k, const char *s) { while (*s) d[k++] = *s++; d[k] = 0; return k; }
static int api(char *d, int k, int v) { k += fmt_int(d + k, v); return k; }

/* ---------------------------------------------------------------- REPORT (test hook) */
static int cubie_cmp(const Cubie *x, const Cubie *y)
{
    int i;
    for (i = 0; i < 3; i++)
        if (x->pos[i] != y->pos[i])
            return x->pos[i] - y->pos[i];
    return 0;
}

static int report(void)
{
    static Cube cu;
    int i, j, f, n;
    seed = 12345;
    cube_init(&cu);
    for (n = 0; n < 2000; n++) {
        int axis = (int)(rnd() % 3);
        int layer = (int)(rnd() % 3) * 2 - 2;
        int d = (int)(rnd() & 1) ? 1 : -1;
        cube_twist(&cu, axis, layer, d);
    }
    for (i = 1; i < NCUBIES; i++) {          /* insertion sort by position, like the reference */
        Cubie t = cu.c[i];
        for (j = i - 1; j >= 0 && cubie_cmp(&cu.c[j], &t) > 0; j--)
            cu.c[j + 1] = cu.c[j];
        cu.c[j + 1] = t;
    }
    for (i = 0; i < NCUBIES; i++) {
        char line[96]; int k = 0;
        for (j = 0; j < 3; j++) {
            k += fmt_int(line + k, cu.c[i].pos[j]);
            line[k++] = (j < 2) ? ' ' : ':';
        }
        for (f = 0; f < 6; f++)
            if (cu.c[i].st[f] >= 0) {
                line[k++] = ' '; line[k++] = (char)('0' + f);
                line[k++] = '='; line[k++] = (char)('0' + cu.c[i].st[f]);
            }
        line[k++] = '\n'; line[k] = 0;
        puts_out(line);
    }
    return 0;
}

/* ---------------------------------------------------------------- display */
static ULONG now_ticks(void);
static struct BitMap bm;
static struct RastPort crp;
static RCfg cfg;
static Cube cube;

/* ---- bench checksum: proves a renderer change is pixel-identical ---- */
static ULONG bm_sum(const struct BitMap *b, ULONG c)
{
    int p;
    for (p = 0; p < b->Depth; p++) {
        const UWORD *q = (const UWORD *)b->Planes[p];
        long n = (long)b->BytesPerRow * b->Rows / 2;
        while (n-- > 0) { c = ((c << 5) | (c >> 27)) ^ *q++; c += 0x9E37UL; }
    }
    return c;
}

static void put_hex(const char *label, ULONG v)
{
    char line[64]; int k = 0, i;
    while (*label) line[k++] = *label++;
    for (i = 28; i >= 0; i -= 4) line[k++] = "0123456789ABCDEF"[(v >> i) & 15];
    line[k++] = '\n'; line[k] = 0;
    puts_out(line);
}

/* 5 frames at rest, 5 mid-twist, 6 pushed against the edges / close to the camera (clipping,
 * vertices far outside the buffer); the bitmap is folded into the sum after every frame. */
static int sum_dbg;                         /* render_dbg for sum_frames: 0 except in blit_bench */
static ULONG sum_frames(RCfg *cf)
{
    static const short wo[6][3] = {{700, 0, 0}, {-700, 0, 0}, {0, 500, 0}, {0, -500, 0},
                                   {600, -450, 900}, {-300, 200, 1200}};
    extern int render_dbg;
    ULONG c = 0x01234567UL;
    int i;
    render_dbg = sum_dbg;
    for (i = 0; i < 5; i++) {
        render_frame(cf, &cube, 100 + i * 37, 300 + i * 23, 50 + i * 11, 20, -10, 0, -1, 0, 1, 0);
        c = bm_sum(cf->bm, c);
    }
    for (i = 0; i < 5; i++) {
        render_frame(cf, &cube, 140 + i * 53, 210 + i * 31, 70 + i * 13, -15, 12, 30,
                     i % 3, (i % 3) * 2 - 2, (i & 1) ? 1 : -1, 20 + i * 45);
        c = bm_sum(cf->bm, c);
    }
    for (i = 0; i < 6; i++) {
        render_frame(cf, &cube, 333 + i * 71, 123 + i * 45, 600 + i * 29, wo[i][0], wo[i][1], wo[i][2],
                     (i & 1) ? i % 3 : -1, 0, 1, 64 + i * 20);
        c = bm_sum(cf->bm, c);
    }
    return c;
}

/* the filler micro-bench's fixed quads: a 126-row face, a 16-row sticker, a narrow 21-row
 * sliver and a 4-row speck */
static const short bq_x[4][4] = {{20, 250, 240, 30}, {100, 140, 138, 98},
                                 {100, 108, 106, 98}, {50, 54, 53, 49}};
static const short bq_y[4][4] = {{5, 15, 130, 120}, {40, 43, 55, 52},
                                 {40, 41, 60, 59}, {60, 61, 63, 62}};
static const short bq_reps[4] = {100, 1000, 1000, 2000};
static const char *const bq_names[4] = {"big", "sticker", "narrow", "tiny"};
static void blit_bench(void);

static int bench(void)                      /* headless speed test: 20 frames at rest, 20 mid-twist */
{
    int i, pass;
    char line[64]; int k;
    ULONG t0;
    {   /* what does this machine cost per operation? ticks for 20000 of each */
        volatile long a = 12345, b = 77, c = 0; int n;
        t0 = now_ticks();
        for (n = 0; n < 20000; n++) c += a + n;
        k = 0; { const char *p = "add x20000: "; while (*p) line[k++] = *p++; }
        k += fmt_int(line + k, (int)(now_ticks() - t0)); line[k++] = '\n'; line[k] = 0; puts_out(line);
        t0 = now_ticks();
        for (n = 0; n < 20000; n++) c += a * (b + n);
        k = 0; { const char *p = "mul32 x20000: "; while (*p) line[k++] = *p++; }
        k += fmt_int(line + k, (int)(now_ticks() - t0)); line[k++] = '\n'; line[k] = 0; puts_out(line);
        t0 = now_ticks();
        for (n = 0; n < 20000; n++) c += a / (b + n);
        k = 0; { const char *p = "div32 x20000: "; while (*p) line[k++] = *p++; }
        k += fmt_int(line + k, (int)(now_ticks() - t0)); line[k++] = '\n'; line[k] = 0; puts_out(line);
    }
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((CONST_STRPTR)"intuition.library", 33);
    GfxBase = (struct GfxBase *)OpenLibrary((CONST_STRPTR)"graphics.library", 33);
    if (!GfxBase) return 20;
    InitBitMap(&bm, 2, 272, 136);                    /* same size as the Workbench window */
    for (i = 0; i < 2; i++)
        if (!(bm.Planes[i] = AllocRaster(272, 136))) return 20;
    InitRastPort(&crp); crp.BitMap = &bm;
    cfg.bm = &bm; cfg.rp = &crp; cfg.w = 272; cfg.h = 136; cfg.ax = 2; cfg.focal = 160;
    for (i = 0; i < NTARGETS; i++) { cfg.penA[i] = (UBYTE)(i & 3); cfg.penB[i] = (UBYTE)((i + 1) & 3); }
    cfg.penB[13] = cfg.penA[13];
    render_prepare(&cfg);
    cube_init(&cube);
    for (pass = 0; pass < 6; pass++) {
        extern int render_dbg;
        render_dbg = pass >> 1 ? (pass >> 1) : 0;        /* passes 0,1: normal; 2,3: no fills; 4,5: no clear */
        if ((pass >> 1) == 1) render_dbg = 1;
        if ((pass >> 1) == 2) render_dbg = 2;
        t0 = now_ticks();
        for (i = 0; i < 20; i++)
            render_frame(&cfg, &cube, 100 + i * 7, 300 + i * 5, 50, 20, -10, 0,
                         (pass & 1) ? 1 : -1, 2, 1, 100);
        k = 0;
        { const char *p = (pass & 1) ? "moving ticks/20 frames: " : "static ticks/20 frames: ";
          while (*p) line[k++] = *p++; }
        if (pass >> 1) { line[k++] = 'd'; line[k++] = (char)('0' + (pass >> 1)); line[k++] = ' '; }
        k += fmt_int(line + k, (int)(now_ticks() - t0));
        line[k++] = '\n'; line[k] = 0;
        puts_out(line);
    }
    put_hex("checksum 272x136x2: ", sum_frames(&cfg));
    {   /* the filler alone: fixed quads, 68000 filler then the C one (render_dbg 4) */
        const short (*qx)[4] = bq_x, (*qy)[4] = bq_y;
        const short *reps = bq_reps;
        const char *const *names = bq_names;
        extern int render_dbg;
        int q, c, n;
        for (q = 0; q < 4; q++) {
            k = 0;
            { const char *p = "fill "; while (*p) line[k++] = *p++; }
            { const char *p = names[q]; while (*p) line[k++] = *p++; }
            line[k++] = ' ';
            k += fmt_int(line + k, reps[q]);
            { const char *p = "x asm/C ticks: "; while (*p) line[k++] = *p++; }
            for (c = 0; c < 2; c++) {
                render_dbg = c ? 4 : 0;
                t0 = now_ticks();
                for (n = 0; n < reps[q]; n++)
                    render_fill(&cfg, qx[q], qy[q], n & 7);
                k += fmt_int(line + k, (int)(now_ticks() - t0));
                line[k++] = c ? '\n' : ' ';
            }
            line[k] = 0;
            puts_out(line);
        }
        render_dbg = 0;
    }
    for (i = 0; i < 2; i++) FreeRaster(bm.Planes[i], 272, 136);

    /* the full-screen buffer: 256x160, 4 planes, no horizontal stretch, 2-pen checkers */
    InitBitMap(&bm, 4, 256, 160);
    for (i = 0; i < 4; i++)
        if (!(bm.Planes[i] = AllocRaster(256, 160))) return 20;
    InitRastPort(&crp); crp.BitMap = &bm;
    cfg.bm = &bm; cfg.rp = &crp; cfg.w = 256; cfg.h = 160; cfg.ax = 1; cfg.focal = 200;
    for (i = 0; i < NTARGETS; i++) {
        cfg.penA[i] = (UBYTE)((i + 1) & 15);
        cfg.penB[i] = (UBYTE)((i * 5 + 3) & 15);
    }
    cfg.penB[13] = cfg.penA[13];
    render_prepare(&cfg);
    for (pass = 0; pass < 2; pass++) {
        extern int render_dbg;
        render_dbg = 0;
        t0 = now_ticks();
        for (i = 0; i < 20; i++)
            render_frame(&cfg, &cube, 100 + i * 7, 300 + i * 5, 50, 20, -10, 0,
                         pass ? 1 : -1, 2, 1, 100);
        k = 0;
        { const char *p = pass ? "full moving ticks/20 frames: " : "full static ticks/20 frames: ";
          while (*p) line[k++] = *p++; }
        k += fmt_int(line + k, (int)(now_ticks() - t0));
        line[k++] = '\n'; line[k] = 0;
        puts_out(line);
    }
    put_hex("checksum 256x160x4: ", sum_frames(&cfg));
    for (i = 0; i < 4; i++) FreeRaster(bm.Planes[i], 256, 160);
    blit_bench();                                    /* appended: the lines above are unchanged */
    CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}

/* ---------------------------------------------------------------- BENCH: blitter filler
 * The classic blitter polygon fill (src/blitfill.s) against fill.s, bench only: the same four
 * quads and the same two buffers, then real frames drawn by the CPU, by the blitter and by a
 * hybrid, with the pixels each differs from the CPU frame. */
int blit_quad(const short *x __asm("a0"), const short *y __asm("a1"), const UWORD *pw __asm("a2"),
              BlitCfg *bc __asm("a3"));
static BlitCfg bcfg;
static UBYTE *bb_scr, *bb_pat, *bb_shadow, *bb_ref;
static UWORD *bb_rows;
static long bb_psize, bb_plane;
static int bb_d, bb_w, bb_h, bb_dump;

static void outl(char *line, int k) { line[k++] = '\n'; line[k] = 0; puts_out(line); }

static void bb_close(void)
{
    int i;
    render_blit = NULL;
    if (bb_scr) FreeMem(bb_scr, bb_psize);
    if (bb_pat) FreeMem(bb_pat, bb_psize);
    if (bb_rows) FreeMem(bb_rows, (long)(bb_h + 1) * 2);
    if (bb_shadow) FreeMem(bb_shadow, 512);
    if (bb_ref) FreeMem(bb_ref, bb_plane * bb_d);
    bb_scr = bb_pat = bb_shadow = bb_ref = NULL; bb_rows = NULL;
    for (i = 0; i < bb_d; i++)
        if (bm.Planes[i]) { FreeRaster(bm.Planes[i], bb_w, bb_h); bm.Planes[i] = NULL; }
}

static int bb_open(int d, int w, int h, int full)
{
    int i, y, n;
    bb_d = d; bb_w = w; bb_h = h;
    InitBitMap(&bm, d, w, h);
    for (i = 0; i < 8; i++) bm.Planes[i] = NULL;
    for (i = 0; i < d; i++)
        if (!(bm.Planes[i] = AllocRaster(w, h))) return 0;
    InitRastPort(&crp); crp.BitMap = &bm;
    cfg.bm = &bm; cfg.rp = &crp; cfg.w = w; cfg.h = h;
    cfg.ax = full ? 1 : 2; cfg.focal = full ? 200 : 160;
    for (i = 0; i < NTARGETS; i++) {                 /* the same pens as bench() */
        if (full) { cfg.penA[i] = (UBYTE)((i + 1) & 15); cfg.penB[i] = (UBYTE)((i * 5 + 3) & 15); }
        else { cfg.penA[i] = (UBYTE)(i & 3); cfg.penB[i] = (UBYTE)((i + 1) & 3); }
    }
    cfg.penB[13] = cfg.penA[13];
    render_prepare(&cfg);
    bb_plane = (long)bm.BytesPerRow * h;
    bb_psize = bb_plane + bm.BytesPerRow;
    bb_scr = (UBYTE *)AllocMem(bb_psize, MEMF_CHIP | MEMF_CLEAR);
    bb_pat = (UBYTE *)AllocMem(bb_psize, MEMF_CHIP);
    bb_rows = (UWORD *)AllocMem((long)(h + 1) * 2, MEMF_PUBLIC);
    bb_shadow = (UBYTE *)AllocMem(512, MEMF_PUBLIC | MEMF_CLEAR);
    bb_ref = (UBYTE *)AllocMem(bb_plane * d, MEMF_PUBLIC);
    if (!bb_scr || !bb_pat || !bb_rows || !bb_shadow || !bb_ref) return 0;
    for (y = 0; y <= h; y++) {
        UWORD *q = (UWORD *)(bb_pat + (long)y * bm.BytesPerRow);
        for (n = 0; n < bm.BytesPerRow / 2; n++) q[n] = (y & 1) ? 0x5555 : 0xAAAA;
        bb_rows[y] = (UWORD)(y * bm.BytesPerRow);
    }
    for (i = 0; i < 4; i++) bcfg.planes[i] = i < d ? bm.Planes[i] : NULL;
    bcfg.scratch = bb_scr; bcfg.pattern = bb_pat; bcfg.dummy = bb_scr + bb_plane;
    bcfg.custom = (UBYTE *)0xDFF000; bcfg.rowtab = bb_rows;
    bcfg.bpr = bm.BytesPerRow; bcfg.w = w; bcfg.h = h; bcfg.depth = d;
    bcfg.flags = 0; bcfg.waits = 0;
    return 1;
}

/* the micro-bench: asm, then the blitter filler with its register writes going to RAM (the
 * CPU's share alone), waiting for the blitter after each quad, and pipelined */
static void bb_micro(const char *tag)
{
    extern int render_dbg;
    char line[160];
    int q, m, n, k;
    for (q = 0; q < 4; q++) {
        ULONG t, w[3];
        k = ap(line, 0, "blit "); k = ap(line, k, tag); line[k++] = ' ';
        k = ap(line, k, bq_names[q]); line[k++] = ' ';
        k = api(line, k, bq_reps[q]);
        k = ap(line, k, "x asm / cpu-only / serial / pipelined ticks: ");
        render_dbg = 0;
        t = now_ticks();
        for (n = 0; n < bq_reps[q]; n++)
            render_fill(&cfg, bq_x[q], bq_y[q], n & 7);
        k = api(line, k, (int)(now_ticks() - t));
        for (m = 0; m < 3; m++) {
            bcfg.custom = m ? (UBYTE *)0xDFF000 : bb_shadow;
            bcfg.flags = (m == 1);
            bcfg.waits = 0;
            if (m) { OwnBlitter(); WaitBlit(); }
            t = now_ticks();
            for (n = 0; n < bq_reps[q]; n++)
                blit_quad(bq_x[q], bq_y[q], cfg.pw[n & 7][0], &bcfg);
            if (m) WaitBlit();
            t = now_ticks() - t;
            if (m) DisownBlitter();
            line[k++] = ' '; k = api(line, k, (int)t);
            w[m] = bcfg.waits;
        }
        k = ap(line, k, "  busy polls serial/pipelined: ");
        k = api(line, k, (int)w[1]); line[k++] = '/'; k = api(line, k, (int)w[2]);
        outl(line, k);
    }
    bcfg.custom = (UBYTE *)0xDFF000; bcfg.flags = 0;
}

static long bb_diff(void)                  /* pixels where bm differs from bb_ref */
{
    long n = 0, i, words = bb_plane / 2;
    int p;
    for (i = 0; i < words; i++) {
        UWORD x = 0;
        for (p = 0; p < bb_d; p++)
            x |= (UWORD)(((UWORD *)bm.Planes[p])[i] ^ ((UWORD *)(bb_ref + p * bb_plane))[i]);
        while (x) { n++; x &= (UWORD)(x - 1); }
    }
    return n;
}

/* Pixels where bm differs from bb_ref (the CPU frame) that are NOT on an edge of the CPU frame
 * (no pixel of another colour within 2 px sideways / 1 row): the blitter may only differ from
 * the CPU filler on quad edges, interiors and checker phase must be identical. */
static int bb_cpupix(int x, int y)
{
    int p, v = 0;
    long o = (long)y * bm.BytesPerRow + (x >> 3);
    for (p = 0; p < bb_d; p++)
        if (bb_ref[p * bb_plane + o] & (0x80 >> (x & 7))) v |= 1 << p;
    return v;
}

static long bb_interior(void)
{
    long n = 0, wi, wpr = bm.BytesPerRow / 2;
    int y, b, p, dx, dy;
    for (y = 0; y < bb_h; y++)
        for (wi = 0; wi < wpr; wi++) {
            UWORD d = 0;
            long o = (long)y * bm.BytesPerRow;
            for (p = 0; p < bb_d; p++)
                d |= (UWORD)(((UWORD *)(bm.Planes[p] + o))[wi] ^ ((UWORD *)(bb_ref + p * bb_plane + o))[wi]);
            for (b = 0; d && b < 16; b++) {
                int x, v, edge = 0;
                if (!(d & (0x8000 >> b))) continue;
                x = (int)wi * 16 + b;
                v = bb_cpupix(x, y);
                for (dy = -1; dy <= 1 && !edge; dy++)
                    for (dx = -2; dx <= 2; dx++) {
                        int nx = x + dx, ny = y + dy;
                        if (nx < 0 || ny < 0 || nx >= bb_w || ny >= bb_h) continue;
                        if (bb_cpupix(nx, ny) != v) { edge = 1; break; }
                    }
                if (!edge) n++;
            }
        }
    return n;
}

static ULONG bb_sum_blit;                  /* checksum of the all-blitter frames (mode 8) */
static long bb_dif[2], bb_int[2];          /* all-blitter frame vs CPU frame, rest / twist */

static void bb_write(const char *tag, const char *mode, int f)   /* raw planes to Work: */
{
    char name[64]; int k, p; BPTR fh;
    if (!bb_dump) return;
    k = ap(name, 0, "Work:rb-"); k = ap(name, k, tag); name[k++] = '-';
    k = ap(name, k, mode); k = ap(name, k, f ? "-twist.raw" : "-rest.raw");
    if (!(fh = Open((CONST_STRPTR)name, MODE_NEWFILE))) return;
    for (p = 0; p < bb_d; p++) Write(fh, bm.Planes[p], bb_plane);
    Close(fh);
}

static void bb_one(int f)                   /* the bench's real frame: at rest / mid-twist */
{
    render_frame(&cfg, &cube, 100, 300, 50, 20, -10, 0, f ? 1 : -1, 2, 1, 100);
}

static void bb_frames(const char *tag)
{
    static const short dbg[6] = {0, 8, 16, 16, 32, 32}, minr[6] = {9999, 9999, 9999, 20, 9999, 40};
    static const char *const nm[6] = {"cpu", "blit", "hybrid-body", "hybrid-20", "small-all",
                                      "small-40"};
    extern int render_dbg;
    char line[160];
    int m, pass, i, k, f;
    render_blit = &bcfg;
    for (m = 0; m < 6; m++) {
        blit_minrows = minr[m];
        k = ap(line, 0, "blit "); k = ap(line, k, tag); line[k++] = ' ';
        k = ap(line, k, nm[m]); k = ap(line, k, " static/moving ticks/20 frames: ");
        for (pass = 0; pass < 2; pass++) {
            ULONG t;
            render_dbg = dbg[m];
            t = now_ticks();
            for (i = 0; i < 20; i++)
                render_frame(&cfg, &cube, 100 + i * 7, 300 + i * 5, 50, 20, -10, 0,
                             pass ? 1 : -1, 2, 1, 100);
            k = api(line, k, (int)(now_ticks() - t)); line[k++] = ' ';
        }
        if (m) {                              /* pixels unlike the CPU frame */
            k = ap(line, k, " pixels unlike cpu rest/twist: ");
            for (f = 0; f < 2; f++) {
                int p;
                render_dbg = 0; bb_one(f);
                for (p = 0; p < bb_d; p++) CopyMem(bm.Planes[p], bb_ref + p * bb_plane, bb_plane);
                if (m == 1) bb_write(tag, "cpu", f);
                render_dbg = dbg[m]; bb_one(f);
                bb_dif[f] = bb_diff();
                bb_int[f] = m == 1 ? bb_interior() : 0;
                k = api(line, k, (int)bb_dif[f]); line[k++] = f ? ' ' : '/';
                if (m == 1 || m == 4) bb_write(tag, nm[m], f);
            }
        }
        render_dbg = 0;
        outl(line, k);
        sum_dbg = dbg[m];
        k = ap(line, 0, "blit "); k = ap(line, k, tag); line[k++] = ' ';
        k = ap(line, k, nm[m]); k = ap(line, k, " checksum: ");
        line[k] = 0;
        {
            ULONG s = sum_frames(&cfg);
            put_hex(line, s);
            if (m == 1) bb_sum_blit = s;
        }
        sum_dbg = 0;
        render_dbg = 0;
        if (m == 1 && bb_d == 4) {            /* the on-Amiga check: edges only, and not many */
            /* Bresenham vs the CPU's DDA differ by a pixel along slanted edges (~1.5 % of the
             * frame); 2 % is the sanity bound, "not on an edge" is the real test */
            long lim = bb_plane * 16 / 100;
            int ok = bb_int[0] == 0 && bb_int[1] == 0 && bb_dif[0] <= lim && bb_dif[1] <= lim;
            k = ap(line, 0, "blit "); k = ap(line, k, tag);
            k = ap(line, k, " check, all-blitter frame vs CPU frame: diff pixels rest/twist ");
            k = api(line, k, (int)bb_dif[0]); line[k++] = '/'; k = api(line, k, (int)bb_dif[1]);
            k = ap(line, k, " (limit "); k = api(line, k, (int)lim);
            k = ap(line, k, "), not on an edge ");
            k = api(line, k, (int)bb_int[0]); line[k++] = '/'; k = api(line, k, (int)bb_int[1]);
            k = ap(line, k, ok ? ": PASS" : ": FAIL");
            outl(line, k);
        }
    }
    render_blit = NULL;
    blit_minrows = 9999;
}

/* The live path (render_blitter_init: what `rubik FULL` runs) against the CPU filler: on, at
 * least 15 % fewer ticks, and frames identical to the all-blitter bench mode. */
static void bb_live(const char *tag)
{
    extern int render_dbg;
    char line[200];
    ULONG t[2][2], s = 0;
    int m, pass, i, k, on = 0, ok;
    render_dbg = 0;
    for (m = 0; m < 2; m++) {                 /* 0 = CPU filler, 1 = live path */
        if (m) on = render_blitter_init(&cfg);
        for (pass = 0; pass < 2; pass++) {
            ULONG t0 = now_ticks();
            for (i = 0; i < 20; i++)
                render_frame(&cfg, &cube, 100 + i * 7, 300 + i * 5, 50, 20, -10, 0,
                             pass ? 1 : -1, 2, 1, 100);
            t[m][pass] = now_ticks() - t0;
        }
    }
    if (on) s = sum_frames(&cfg);
    render_blitter_exit();
    ok = on && t[1][0] * 100 <= t[0][0] * 85 && t[1][1] * 100 <= t[0][1] * 85 && s == bb_sum_blit;
    k = ap(line, 0, "blit "); k = ap(line, k, tag);
    k = ap(line, k, " live path: on="); k = api(line, k, on);
    k = ap(line, k, " static/moving ticks/20 frames ");
    k = api(line, k, (int)t[1][0]); line[k++] = '/'; k = api(line, k, (int)t[1][1]);
    k = ap(line, k, " (CPU filler "); k = api(line, k, (int)t[0][0]); line[k++] = '/';
    k = api(line, k, (int)t[0][1]);
    k = ap(line, k, "), frames identical to the all-blitter bench mode: ");
    k = ap(line, k, s == bb_sum_blit ? "yes" : "NO");
    k = ap(line, k, ok ? ": PASS" : ": FAIL");
    outl(line, k);
}

static void blit_bench(void)
{
    BPTR l = Lock((CONST_STRPTR)"Work:", ACCESS_READ);
    bb_dump = l != 0;
    if (l) UnLock(l);
    if (bb_open(2, 272, 136, 0)) { bb_micro("272x136x2"); bb_frames("272x136x2"); }
    else puts_out("blit 272x136x2: out of memory\n");
    bb_close();
    if (bb_open(4, 256, 160, 1)) { bb_micro("256x160x4"); bb_frames("256x160x4"); bb_live("256x160x4"); }
    else puts_out("blit 256x160x4: out of memory\n");
    bb_close();
}

static int fullscreen = 0;
static struct Screen *scr;
static struct Window *win;
static UWORD *chipmem;                 /* blank pointer data (chip RAM) */
static int depth, bmw, bmh;
static int offx, offy;
static char titlebuf[64];

/* Full screen is double-buffered: the cube is drawn straight into the hidden one of two screen
 * bitmaps (Intuition's own and scrbm2), which is then shown with MakeScreen + RethinkDisplay
 * (V33, so the same code on 1.3 and 3.x); the new copper list takes over at the next vertical
 * blank, so the beam never shows a half-drawn frame. 1.0 drew off screen and copied the frame
 * into the visible screen after WaitTOF: the 4-plane copy takes longer than the beam needs to
 * reach the cube, so planes 0-1 already showed the new frame while planes 2-3 still showed the
 * old one (`rubik FLICKER` measures it). `rubik FULL1` keeps that 1.0 path for comparison. */
static int single_buf;                 /* FULL1 / FLICKER: the 1.0 single-buffered copy */
static int noblit;                     /* NOBLIT: full screen with the CPU filler only (test) */
static int dbuf_ok;                    /* full screen: double-buffered */
static struct BitMap scrbm2;           /* our second screen bitmap */
static struct BitMap *sbm[2];          /* [0] Intuition's, [1] scrbm2 */
static struct BitMap vbm[2];           /* the cube area inside each (no copy of the planes) */
static struct RastPort vrp[2];
static int back;                       /* the buffer being drawn */
static int bar_dirty;                  /* screen title changed: copy the bar into scrbm2 */
static short *blog;                    /* FLICKER: beam lines logged per frame */
static int blogn, blogmax, nskip;
static long nvb;                       /* FLICKER: vertical blanks spent in the swaps */
static int nstraddle;                  /* FLICKER: ScrollVPort calls that ran into the next frame */
/* How to show the other bitmap (measured by `rubik FLICKER`, WinUAE A500): 1.3's
 * MakeScreen + RethinkDisplay costs ~1.2 vertical blanks per swap, ScrollVPort 1.7; on 3.1
 * RethinkDisplay costs 2.8 (slower than the 1.0 copy), ScrollVPort 1.3. So ScrollVPort from
 * graphics V39 on, RethinkDisplay before (2.0 untested: it takes the safe, slower path). */
static int swap_scroll;                /* set in open_display */
static int swap_force;                 /* FLICKER: 1 = RethinkDisplay, 2 = ScrollVPort */
static int svp_lines = 100;            /* longest ScrollVPort call seen, in raster lines */

/* Vertical blanks, counted by our own VERTB server. RethinkDisplay waits for a vertical blank
 * itself on 1.3 (it returns early in the next frame, with the new copper list running): when
 * one has passed during it, the extra WaitTOF would only waste a frame. */
static volatile ULONG vbcount;
static struct Interrupt vbint;
static int vbint_on;
static LONG vb_server(void)
{
    vbcount++;
    return 0;                          /* Z set: the rest of the chain runs */
}
static void vb_add(void)
{
    if (vbint_on) return;
    vbint.is_Node.ln_Type = NT_INTERRUPT;
    vbint.is_Node.ln_Pri = 0;
    vbint.is_Node.ln_Name = (char *)"Rubik vblank";
    vbint.is_Data = NULL;
    vbint.is_Code = (void (*)())vb_server;
    AddIntServer(INTB_VERTB, &vbint);
    vbint_on = 1;
}
static void vb_rem(void)
{
    if (vbint_on) { RemIntServer(INTB_VERTB, &vbint); vbint_on = 0; }
}

static int beam(void)                  /* raster line now (VPOSR/VHPOSR); FLICKER only */
{
    ULONG v = *(volatile ULONG *)0xDFF004;
    return (int)((v >> 8) & 0x1FF);
}
#define BLOG(k) do { if (blog && blogn < blogmax) blog[blogn * 3 + (k)] = (short)beam(); } while (0)

static void free_scrbm2(void)
{
    int i;
    for (i = 0; i < 8; i++)
        if (scrbm2.Planes[i]) { FreeRaster(scrbm2.Planes[i], 320, 200); scrbm2.Planes[i] = NULL; }
}

static int setup_dbuf(void)
{
    struct BitMap *a = scr->ViewPort.RasInfo->BitMap;
    int i, k, y0 = win->TopEdge + offy;
    InitBitMap(&scrbm2, a->Depth, 320, 200);
    for (i = 0; i < 8; i++) scrbm2.Planes[i] = NULL;
    if (a->Depth != depth || a->BytesPerRow != scrbm2.BytesPerRow || a->Rows < 200)
        return 0;                           /* e.g. an interleaved screen bitmap: copy instead */
    for (i = 0; i < depth; i++)
        if (!(scrbm2.Planes[i] = AllocRaster(320, 200))) { free_scrbm2(); return 0; }
    BltBitMap(a, 0, 0, &scrbm2, 0, 0, 320, 200, 0xC0, 0xFF, NULL);   /* title bar, margins */
    WaitBlit();
    sbm[0] = a; sbm[1] = &scrbm2;
    for (k = 0; k < 2; k++) {
        InitBitMap(&vbm[k], depth, bmw, bmh);
        vbm[k].BytesPerRow = a->BytesPerRow;
        for (i = 0; i < depth; i++)
            vbm[k].Planes[i] = sbm[k]->Planes[i] + (long)y0 * a->BytesPerRow + (offx >> 3);
        InitRastPort(&vrp[k]);
        vrp[k].BitMap = &vbm[k];
    }
    back = 1;                               /* Intuition's bitmap is on show */
    bar_dirty = 0;
    vb_add();
    return 1;
}

static int nearest_pens(struct ViewPort *vp, int ncol, UWORD want, UBYTE *pa, UBYTE *pb)
{
    int i, j, best = 1 << 30;
    int wr = (want >> 8) & 15, wg = (want >> 4) & 15, wb = want & 15;
    for (i = 0; i < ncol; i++) {
        UWORD ci = GetRGB4(vp->ColorMap, i);
        for (j = i; j < ncol; j++) {
            UWORD cj = GetRGB4(vp->ColorMap, j);
            int r = (((ci >> 8) & 15) + ((cj >> 8) & 15)) - 2 * wr;
            int g = (((ci >> 4) & 15) + ((cj >> 4) & 15)) - 2 * wg;
            int b = ((ci & 15) + (cj & 15)) - 2 * wb;
            int e = r * r + g * g + b * b + (i != j);     /* prefer solid pens on a tie */
            if (e < best) { best = e; *pa = (UBYTE)i; *pb = (UBYTE)j; }
        }
    }
    return best;
}

static void close_display(void)
{
    int i;
    render_blitter_exit();
    if (dbuf_ok && scr && scr->ViewPort.RasInfo->BitMap != sbm[0]) {
        scr->ViewPort.RasInfo->BitMap = sbm[0];          /* Intuition's bitmap back on show */
        MakeScreen(scr);
        RethinkDisplay();
    }
    if (win) { CloseWindow(win); win = NULL; }
    if (scr) { CloseScreen(scr); scr = NULL; }
    if (dbuf_ok) { WaitTOF(); free_scrbm2(); dbuf_ok = 0; }
    vb_rem();
    if (bm.Planes[0])
        for (i = 0; i < depth; i++)
            if (bm.Planes[i]) { FreeRaster(bm.Planes[i], bmw, bmh); bm.Planes[i] = NULL; }
}

static int open_display(void)
{
    static struct NewWindow nw;
    static struct NewScreen ns;
    static UWORD pal[16];
    struct Screen *s;
    int i;

    bmw = bmh = 0; depth = 0;
    if (!fullscreen) {
        static struct Screen info;
        UWORD modes;
        if (!GetScreenData((APTR)&info, sizeof(info), WBENCHSCREEN, NULL))
            return 0;
        modes = info.ViewPort.Modes;
        cfg.ax = ((modes & HIRES) && !(modes & LACE)) ? 2 : 1;
        bmh = 136; bmw = 136 * cfg.ax + (cfg.ax == 1 ? 40 : 0);
        cfg.focal = 160;
        depth = info.BitMap.Depth;
        if (depth < 1) depth = 2;
        if (depth > 4) depth = 4;

        nw.LeftEdge = 20; nw.TopEdge = 14;
        nw.Width = bmw + 40; nw.Height = bmh + 30;
        nw.DetailPen = (UBYTE)-1; nw.BlockPen = (UBYTE)-1;
        nw.IDCMPFlags = CLOSEWINDOW | RAWKEY | MOUSEBUTTONS;
        nw.Flags = WINDOWDRAG | WINDOWDEPTH | WINDOWCLOSE | ACTIVATE | SMART_REFRESH | NOCAREREFRESH;
        nw.Title = (UBYTE *)"Rubik";
        nw.Type = WBENCHSCREEN;
        if (!(win = OpenWindow(&nw))) return 0;
        offx = win->BorderLeft; offy = win->BorderTop;
        SizeWindow(win, (offx + bmw + win->BorderRight) - win->Width,
                        (offy + bmh + win->BorderBottom) - win->Height);
        s = win->WScreen;
    } else {
        int wh;
        cfg.ax = 1; bmw = 256; bmh = 160; cfg.focal = 200; depth = 4;
        ns.LeftEdge = 0; ns.TopEdge = 0; ns.Width = 320; ns.Height = 200; ns.Depth = 4;
        ns.DetailPen = 3; ns.BlockPen = 13; ns.ViewModes = 0;   /* white text on the dark body pen */
        ns.Type = CUSTOMSCREEN; ns.DefaultTitle = (UBYTE *)"Rubik";
        if (!(scr = OpenScreen(&ns))) return 0;
        for (i = 0; i < 16; i++)                       /* pen 0 = background, so the margins match */
            pal[i] = 0x111;
        for (i = 0; i < NTARGETS; i++)
            pal[i == 13 ? 0 : i + 1] = target_rgb4[i];
        LoadRGB4(&scr->ViewPort, pal, 16);
        wh = 200 - (scr->BarHeight + 1);
        offx = (320 - bmw) / 2; offy = (wh - bmh) / 2;
        nw.LeftEdge = 0; nw.TopEdge = scr->BarHeight + 1; nw.Width = 320; nw.Height = wh;
        nw.DetailPen = 0; nw.BlockPen = 1;
        nw.IDCMPFlags = RAWKEY | MOUSEBUTTONS;
        nw.Flags = BACKDROP | BORDERLESS | ACTIVATE | SMART_REFRESH | NOCAREREFRESH;
        nw.Title = NULL; nw.Type = CUSTOMSCREEN; nw.Screen = scr;
        if (!(win = OpenWindow(&nw))) return 0;
        SetPointer(win, chipmem + 2, 1, 16, 0, 0);          /* blank pointer */
        s = scr;
        if (!single_buf && setup_dbuf()) {
            dbuf_ok = 1;
            if (swap_force) swap_scroll = swap_force > 1;
            else swap_scroll = GfxBase->LibNode.lib_Version >= 39;
        }
    }

    if (dbuf_ok) {                      /* draw into the hidden screen bitmap */
        cfg.bm = &vbm[back]; cfg.rp = &vrp[back];
    } else {                            /* off-screen bitmap, same depth as the target */
        InitBitMap(&bm, depth, bmw, bmh);
        for (i = 0; i < 8; i++) bm.Planes[i] = NULL;
        for (i = 0; i < depth; i++)
            if (!(bm.Planes[i] = AllocRaster(bmw, bmh))) return 0;
        InitRastPort(&crp);
        crp.BitMap = &bm;
        cfg.bm = &bm; cfg.rp = &crp;
    }
    cfg.w = bmw; cfg.h = bmh;

    for (i = 0; i < NTARGETS; i++) {
        if (fullscreen) cfg.penA[i] = cfg.penB[i] = (UBYTE)(i == 13 ? 0 : i + 1);
        else nearest_pens(&s->ViewPort, 1 << depth, target_rgb4[i], &cfg.penA[i], &cfg.penB[i]);
    }
    cfg.penB[13] = cfg.penA[13];                  /* background is a solid pen (blitter clear) */
    render_prepare(&cfg);
    if (fullscreen && !noblit)                    /* 4 planes: the blitter fills ~30 % faster */
        render_blitter_init(&cfg);
    return 1;
}

/* ---------------------------------------------------------------- simulation (rubik.py: Rotator + Rubik) */
static LONG rot[3], drot[3], wt;       /* rot: 1/1024 circle * 65536 */
static int moving = 0, m_axis, m_layer, m_dir;
static LONG m_angle;                   /* 65536 = 90 degrees */
static int pause_ticks = 0;
static int paused = 0;

static void sim_init(void)
{
    int i;
    cube_init(&cube);
    for (i = 0; i < 3; i++) {
        rot[i] = (LONG)(rnd() % 1024) << 16;
        drot[i] = (LONG)(rnd() % 179000) - 89500;     /* +-0.4 deg per 60 Hz frame */
    }
    wt = (LONG)(rnd() % 1000) << 16;
}

static void sim_tick(void)                             /* one 1/50 s step */
{
    int i;
    for (i = 0; i < 3; i++) {
        rot[i] = (rot[i] + drot[i]) & 0x3FFFFFFL;
        if ((rnd() & 255) == 0) {
            drot[i] += (LONG)(rnd() % 35800) - 17900;
            if (drot[i] > 201000) drot[i] = 201000;
            if (drot[i] < -201000) drot[i] = -201000;
        }
    }
    wt += 27800;
    if (moving) {
        m_angle += 3200;                               /* 220 deg/s */
        if (m_angle >= 65536) {
            cube_twist(&cube, m_axis, m_layer, m_dir);
            moving = 0; m_angle = 0; pause_ticks = 6;
        }
    } else if (pause_ticks > 0) {
        pause_ticks--;
    } else {
        m_axis = (int)(rnd() % 3);
        m_layer = (int)(rnd() % 3) * 2 - 2;
        m_dir = (rnd() & 1) ? 1 : -1;
        m_angle = 0; moving = 1;
    }
}

static void draw_frame(void)
{
    int t1 = (int)(wt >> 16), wx, wy, wz;
    wx = (sintab[(t1 * 100 / 100) & 1023] * 90L) >> 14;
    wy = (sintab[((t1 * 71) / 100 + 212) & 1023] * 64L) >> 14;
    wz = (sintab[((t1 * 49) / 100 + 440) & 1023] * 77L) >> 14;
    render_frame(&cfg, &cube, (int)(rot[0] >> 16) & 1023, (int)(rot[1] >> 16) & 1023,
                 (int)(rot[2] >> 16) & 1023, wx, wy, wz,
                 moving ? m_axis : -1, m_layer, m_dir, (int)(m_angle >> 8));
    if (dbuf_ok) {
        if (bar_dirty && back == 1) {       /* Intuition draws the title into its bitmap only */
            BltBitMap(sbm[0], 0, 0, sbm[1], 0, 0, 320, scr->BarHeight + 1, 0xC0, 0xFF, NULL);
            WaitBlit();
            bar_dirty = 0;
        }
        ULONG vb0 = vbcount;
        BLOG(0);
        scr->ViewPort.RasInfo->BitMap = sbm[back];
        if (swap_scroll) {
            /* ScrollVPort rewrites the bitplane pointers inside the copper lists in place: on
             * 3.1 a steady 76-97 raster lines. Never while the copper may be loading them at
             * the top of the screen, or a frame could start with half the planes from each
             * bitmap: start below the screen top and early enough to finish before the frame
             * ends (the longest call seen so far + margin), under Forbid() so no task switch
             * can stretch the call into the next frame. */
            int top = GfxBase->ActiView->DyOffset + scr->ViewPort.DyOffset, b0, b1, dl;
            int last = 300 - svp_lines;
            if (last < top + 9) last = top + 9;
            for (;;) {
                while ((b0 = beam()) < top + 8 || b0 > last)
                    ;
                Forbid();
                b0 = beam();
                if (b0 >= top + 8 && b0 <= last)
                    break;
                Permit();
            }
            ScrollVPort(&scr->ViewPort);
            b1 = beam();
            Permit();
            dl = b1 - b0;
            if (dl < 0) { dl += 313; nstraddle++; }   /* finished in the next frame: could glitch */
            if (dl > svp_lines) svp_lines = dl;
            if (blog && blogn < blogmax) { blog[blogn * 3] = (short)b0; blog[blogn * 3 + 1] = (short)b1; }
            WaitTOF();                      /* the new pointers are on show from this frame */
        } else {
            MakeScreen(scr);
            RethinkDisplay();               /* new copper list: on show from the next frame */
            BLOG(1);
            if (vbcount == vb0)
                WaitTOF();                  /* ... which has begun: the old one is free now */
            else
                nskip++;
        }
        nvb += vbcount - vb0;
        BLOG(2);
        back ^= 1;
        cfg.bm = &vbm[back]; cfg.rp = &vrp[back];
        render_target(&cfg);
    } else {
        WaitTOF();
        BLOG(0);
        BltBitMapRastPort(&bm, 0, 0, win->RPort, offx, offy, bmw, bmh, 0xC0);
        BLOG(1);
        if (blog) { WaitBlit(); BLOG(2); }  /* FLICKER: when the last plane is done */
    }
    if (blog && blogn < blogmax) blogn++;
}

static ULONG now_ticks(void)
{
    struct DateStamp ds;
    DateStamp(&ds);
    return (ULONG)ds.ds_Minute * 3000UL + (ULONG)ds.ds_Tick;
}

static void set_title(int fps)
{
    int k = 0;
    const char *p = "Rubik ";
    while (*p) titlebuf[k++] = *p++;
    k += fmt_int(titlebuf + k, fps);
    p = fullscreen ? " fps  F=window" : " fps  F=full screen";
    while (*p) titlebuf[k++] = *p++;
    titlebuf[k] = 0;
    if (fullscreen) { SetWindowTitles(win, (UBYTE *)-1, (UBYTE *)titlebuf); bar_dirty = 1; }
    else SetWindowTitles(win, (UBYTE *)titlebuf, (UBYTE *)-1);
}

static int run(void)
{
    int running = 1, frames = 0;
    ULONG last = now_ticks(), mark = last;

    sim_init();
    while (running) {
        struct IntuiMessage *msg;
        ULONG now;
        int dt, k;
        while ((msg = (struct IntuiMessage *)GetMsg(win->UserPort))) {
            ULONG cls = msg->Class; UWORD code = msg->Code;
            ReplyMsg((struct Message *)msg);
            if (cls == CLOSEWINDOW) running = 0;
            else if (cls == MOUSEBUTTONS && fullscreen && (code & IECODE_UP_PREFIX)) running = 0;
            else if (cls == RAWKEY && !(code & IECODE_UP_PREFIX)) {
                if (code == 0x45 || code == 0x10) running = 0;            /* Esc, Q */
                else if (code == 0x40) paused = !paused;                  /* Space */
                else if (code == 0x23) {                                  /* F */
                    close_display();
                    fullscreen = !fullscreen;
                    if (!open_display()) {
                        close_display();
                        fullscreen = 0;
                        if (!open_display()) return 0;
                    }
                    last = mark = now_ticks(); frames = 0;
                }
            }
        }
        now = now_ticks();
        dt = (int)(now - last);
        if (dt < 0 || dt > 25) dt = 1;
        last = now;
        if (!paused)
            for (k = 0; k < dt && k < 5; k++)
                sim_tick();
        draw_frame();
        frames++;
        /* every 2 s; double-buffered only while Intuition's bitmap (where it draws the title)
         * is the hidden one, so the redraw is never on show */
        if ((LONG)(now - mark) >= 100 && !(dbuf_ok && back != 0)) {
            set_title(frames * 50 / (int)(now - mark));
            frames = 0; mark = now;
        }
    }
    return 1;
}

/* ---------------------------------------------------------------- FLICKER (test hook) */

/* min / avg / max of logged column c over n frames; how many are >= lim */
static int col_stats(char *d, int k, int c, int n, int lim, int *over)
{
    int i, lo = 9999, hi = -1; long sum = 0;
    *over = 0;
    for (i = 0; i < n; i++) {
        int v = blog[i * 3 + c];
        if (v < lo) lo = v;
        if (v > hi) hi = v;
        sum += v;
        if (v >= lim) (*over)++;
    }
    k = api(d, k, lo); d[k++] = '/';
    k = api(d, k, (int)(sum / n)); d[k++] = '/';
    k = api(d, k, hi);
    d[k] = 0;
    return k;
}

/* Full screen, 150 frames the 1.0 way (off screen + copy after WaitTOF), then 150 frames
 * double-buffered, logging the raster line at each step: shows whether the beam can see a
 * half-copied frame, and the frame rate of each. */
static int flicker(void)
{
    static short logbuf[3 * 160];
    int mode, i, n = 150, rc = 20;
    static char line[320];
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((CONST_STRPTR)"intuition.library", 33);
    GfxBase = (struct GfxBase *)OpenLibrary((CONST_STRPTR)"graphics.library", 33);
    if (!IntuitionBase || !GfxBase) goto done;
    chipmem = (UWORD *)AllocMem(16, MEMF_CHIP | MEMF_CLEAR);
    if (!chipmem) goto done;
    fullscreen = 1;
    for (mode = 0; mode < 3; mode++) {
        int top, k, over;
        ULONG t0, t1, last;
        single_buf = !mode;
        swap_force = mode;
        if (!open_display()) { close_display(); goto done; }
        top = GfxBase->ActiView->DyOffset + scr->ViewPort.DyOffset + win->TopEdge + offy;
        seed = 777;
        sim_init();
        draw_frame();
        blog = logbuf; blogn = 0; blogmax = n; nskip = 0; nvb = 0; nstraddle = 0;
        t0 = last = now_ticks();
        for (i = 0; i < n; i++) {
            ULONG now = now_ticks();
            int dt = (int)(now - last), s;
            if (dt < 0 || dt > 25) dt = 1;
            last = now;
            for (s = 0; s < dt && s < 5; s++) sim_tick();
            draw_frame();
        }
        t1 = now_ticks();
        k = ap(line, 0, mode == 2 ? "double-buffered, ScrollVPort: " :
                        mode ? "double-buffered, MakeScreen+RethinkDisplay: " :
                        "single-buffered (1.0 copy): ");
        k = api(line, k, n); k = ap(line, k, " frames in ");
        k = api(line, k, (int)(t1 - t0)); k = ap(line, k, " ticks = ");
        k = api(line, k, (int)(n * 500L / (long)(t1 - t0)) / 10); line[k++] = '.';
        k = api(line, k, (int)(n * 500L / (long)(t1 - t0)) % 10);
        k = ap(line, k, " fps; cube on raster lines ");
        k = api(line, k, top); line[k++] = '-'; k = api(line, k, top + bmh - 1);
        line[k++] = '\n'; line[k] = 0; puts_out(line);
        if (!mode) {
            k = ap(line, 0, "  copy starts at line min/avg/max ");
            k = col_stats(line, k, 0, n, top, &over);
            k = ap(line, k, ", last plane done at ");
            k = col_stats(line, k, 2, n, top, &over);
            k = ap(line, k, "\n  frames whose copy was still running when the beam reached the cube: ");
            k = api(line, k, over); line[k++] = '/'; k = api(line, k, n);
        } else {
            int o2;
            k = ap(line, 0, "  swap starts at line min/avg/max ");
            k = col_stats(line, k, 0, n, 9999, &over);
            k = ap(line, k, mode == 2 ? ", ScrollVPort done at " : ", RethinkDisplay done at ");
            k = col_stats(line, k, 1, n, 9999, &over);
            k = ap(line, k, ", WaitTOF back at ");
            k = col_stats(line, k, 2, n, 9999, &o2);
            k = ap(line, k, "\n  vertical blanks per swap: ");
            k = api(line, k, (int)(nvb * 100 / n) / 100); line[k++] = '.';
            k = api(line, k, (int)(nvb * 100 / n) % 100 / 10);
            k = api(line, k, (int)(nvb * 100 / n) % 10);
            if (mode == 1) {
                k = ap(line, k, "; RethinkDisplay spanned a vertical blank (no extra WaitTOF): ");
                k = api(line, k, nskip); line[k++] = '/'; k = api(line, k, n);
            } else {
                int j, shown = 0;
                k = ap(line, k, "; ScrollVPort calls that ran into the next frame: ");
                k = api(line, k, nstraddle); line[k++] = '/'; k = api(line, k, n);
                for (j = 0; j < n && shown < 12; j++)       /* start -> end line of those */
                    if (blog[j * 3 + 1] < blog[j * 3]) {
                        line[k++] = ' '; k = api(line, k, blog[j * 3]); k = ap(line, k, "->");
                        k = api(line, k, blog[j * 3 + 1]); shown++;
                    }
                k = ap(line, k, "\n  ScrollVPort duration in lines min/avg/max: ");
                {
                    int lo = 9999, hi = 0; long s = 0;
                    for (j = 0; j < n; j++) {
                        int dl = blog[j * 3 + 1] - blog[j * 3];
                        if (dl < 0) dl += 313;
                        if (dl < lo) lo = dl;
                        if (dl > hi) hi = dl;
                        s += dl;
                    }
                    k = api(line, k, lo); line[k++] = '/'; k = api(line, k, (int)(s / n));
                    line[k++] = '/'; k = api(line, k, hi);
                }
            }
        }
        line[k++] = '\n'; line[k] = 0; puts_out(line);
        blog = NULL;
        close_display();
    }
    swap_force = 0;
    rc = 0;
done:
    if (chipmem) FreeMem(chipmem, 16);
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    return rc;
}

int main(int argc, char **argv)
{
    int rc = 20;
    out = Output();
    if (argc > 2 && (argv[2][0] & ~0x20) == 'N' && (argv[2][1] & ~0x20) == 'O')
        noblit = 1;                                          /* FULL / FLICKER NOBLIT */
    if (argc > 1) {
        const char *a = argv[1];
        if ((a[0] & ~0x20) == 'R' && (a[1] & ~0x20) == 'E' && (a[2] & ~0x20) == 'P')
            return report();
        if ((a[0] & ~0x20) == 'B' && (a[1] & ~0x20) == 'E')
            return bench();
        if ((a[0] & ~0x20) == 'F' && (a[1] & ~0x20) == 'L')
            return flicker();
        if ((a[0] & ~0x20) == 'F' && (a[1] & ~0x20) == 'U') {
            fullscreen = 1;                                  /* start full screen */
            if (a[2] && a[3] && a[4] == '1')
                single_buf = 1;                              /* FULL1: the 1.0 copy (test) */
        }
        else {
            puts_out("Rubik 1.0 - (c) 2026 Desert Palms Software. Freeware.\nUsage: rubik [FULL]\n"
                     "Keys: F full screen, Space pause, Esc or Q quit\n");
            return 5;
        }
    }
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((CONST_STRPTR)"intuition.library", 33);
    GfxBase = (struct GfxBase *)OpenLibrary((CONST_STRPTR)"graphics.library", 33);
    if (!IntuitionBase || !GfxBase) goto out;
    chipmem = (UWORD *)AllocMem(16, MEMF_CHIP | MEMF_CLEAR);
    if (!chipmem) goto out;
    chipmem[0] = 0xAAAA; chipmem[1] = 0x5555;            /* checker pattern; chipmem+2 = blank pointer */
    if (!open_display()) goto out;
    if (run()) rc = 0;
out:
    close_display();
    if (chipmem) FreeMem(chipmem, 16);
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    return rc;
}
