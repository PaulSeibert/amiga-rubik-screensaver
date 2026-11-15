/* Amiga-side test of src/fill.s, run headless under vamos (tests/run_fill_test.sh).
 *  1. fuzz: random quads (projected rectangles, random points, tiny and huge ones) on several
 *     buffer sizes and depths; the 68000 filler (plus the C fallback where it declines) must
 *     leave every plane byte-identical to the C filler, and must take most quads itself.
 *  2. the `rubik BENCH` checksum frames (same frames as sum_frames() in src/main.c), cleared
 *     here by the CPU instead of RectFill: both sums must equal the C renderer's, recorded on
 *     WinUAE (KS1.3 and KS3.1) before fill.s existed.
 * Build with -DFILL_C to see it fail on the C-only renderer (the asm path is never taken). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/render.c"

struct GfxBase *GfxBase = 0;           /* defined here, so libnix does not open graphics.library */

#ifdef FILL_ASM
extern ULONG fill_stats[3];             /* fill.s assembled with FILLSTATS: quads per path */
#else                                   /* -DFILL_C: the C-only renderer, so this test fails */
static ULONG fill_stats[3];
static int fill_quad_asm(const short *x, const short *y, const UWORD *pw)
{
    (void)x; (void)y; (void)pw;
    return 1;
}
#endif

#define SUM_2PLANES 0xE27F1476UL       /* rubik BENCH, C renderer, 272x136x2 */
#define SUM_4PLANES 0xED0157EDUL       /* rubik BENCH, C renderer, 256x160x4 */

static ULONG rs = 1;
static ULONG rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static int rr(int a, int b) { return a + (int)(rnd() % (ULONG)(b - a + 1)); }

static void gen(short *x, short *y, int w, int h)
{
    static const int sa[4] = {-1, 1, 1, -1}, sb[4] = {-1, -1, 1, 1};
    int k = (int)(rnd() % 10), i;
    if (k == 8) {            /* inside the buffer: the fast path's quads */
        int s = (rnd() & 1) ? 8 : 30, cx = rr(s, w - s), cy = rr(s, h - s);
        int ax = rr(-s, s), ay = rr(-s / 2, s / 2), bx = rr(-s / 2, s / 2), by = rr(-s, s);
        for (i = 0; i < 4; i++) {
            x[i] = (short)(cx + (sa[i] * ax + sb[i] * bx) / 2 + rr(-1, 1));
            y[i] = (short)(cy + (sa[i] * ay + sb[i] * by) / 2 + rr(-1, 1));
        }
        return;
    }
    if (k == 9) {            /* one row (or a point) */
        int cy = rr(-2, h + 1), cx = rr(-20, w + 20), s = (rnd() & 1) ? 0 : 40;
        for (i = 0; i < 4; i++) { x[i] = (short)(cx + rr(-s, s)); y[i] = (short)cy; }
        return;
    }
    if (k < 4) {             /* rectangle-ish: centre, two axes, +-2 pixels of noise */
        int cx = rr(-60, w + 60), cy = rr(-60, h + 60), s = k == 0 ? 300 : k == 1 ? 60 : 20;
        int ax = rr(-s, s), ay = rr(-s, s), bx = rr(-s, s), by = rr(-s, s);
        for (i = 0; i < 4; i++) {
            x[i] = (short)(cx + sa[i] * ax + sb[i] * bx + rr(-2, 2));
            y[i] = (short)(cy + sa[i] * ay + sb[i] * by + rr(-2, 2));
        }
    } else if (k < 6) {      /* any 4 points near the buffer (concave, twisted, ...) */
        for (i = 0; i < 4; i++) { x[i] = (short)rr(-40, w + 40); y[i] = (short)rr(-40, h + 40); }
    } else if (k == 6) {     /* tiny and degenerate: points, lines, shared rows */
        int cx = rr(-3, w + 3), cy = rr(-3, h + 3);
        for (i = 0; i < 4; i++) { x[i] = (short)(cx + rr(-3, 3)); y[i] = (short)(cy + rr(-2, 2)); }
    } else {                 /* far out: the C fallback, and huge quads */
        for (i = 0; i < 4; i++) { x[i] = (short)rr(-1500, 1500); y[i] = (short)rr(-1200, 1200); }
    }
}

static int fuzz(int w, int h, int depth, long n)
{
    static struct BitMap bm;
    static RCfg cf;
    UBYTE *mod[4], *ref[4];
    long q, asm_did = 0, size;
    int p, bpr = ((w + 15) >> 4) * 2;
    size = (long)bpr * h;
    memset(&bm, 0, sizeof bm);
    bm.BytesPerRow = (UWORD)bpr; bm.Rows = (UWORD)h; bm.Depth = (UBYTE)depth;
    for (p = 0; p < depth; p++) {
        mod[p] = malloc(size); ref[p] = malloc(size);
        if (!mod[p] || !ref[p]) { printf("out of memory\n"); return 1; }
        memset(mod[p], 0x5A + p * 0x11, size); memcpy(ref[p], mod[p], size);
        bm.Planes[p] = mod[p];
    }
    memset(&cf, 0, sizeof cf);
    cf.bm = &bm; cf.w = w; cf.h = h;
    for (p = 0; p < NTARGETS; p++) { cf.penA[p] = (UBYTE)(rnd() & 15); cf.penB[p] = (UBYTE)(rnd() & 15); }
    render_prepare(&cf);
    if (!fill_asm_ok) { printf("FAIL %dx%dx%d: fill.s not in use\n", w, h, depth); return 1; }
    for (q = 0; q < n; q++) {
        short x[4], y[4];
        int t = (int)(rnd() % NTARGETS);
        gen(x, y, w, h);
        for (p = 0; p < depth; p++) pl[p] = ref[p];
        fill_quad_c(&cf, x, y, t);
        for (p = 0; p < depth; p++) pl[p] = mod[p];
        render_dbg = 0;
        if (fill_quad_asm(x, y, cf.pw[t][0]))
            fill_quad_c(&cf, x, y, t);
        else
            asm_did++;
        for (p = 0; p < depth; p++)
            if (memcmp(ref[p], mod[p], size)) {
                printf("FAIL %dx%dx%d quad %ld plane %d target %d: (%d,%d) (%d,%d) (%d,%d) (%d,%d)\n",
                       w, h, depth, q, p, t, x[0], y[0], x[1], y[1], x[2], y[2], x[3], y[3]);
                return 1;
            }
    }
    printf("%dx%dx%d: %ld quads identical, %ld by fill.s\n", w, h, depth, n, asm_did);
    for (p = 0; p < depth; p++) { free(mod[p]); free(ref[p]); }
    if (asm_did < n / 3) { printf("FAIL: fill.s took too few quads\n"); return 1; }
    return 0;
}

/* ---- the BENCH checksum frames ---- */
static Cube cube;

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

static void frame(RCfg *cf, int rx, int ry, int rz, int wx, int wy, int wz, int ax, int ly, int d, int an)
{
    int p;
    for (p = 0; p < cf->bm->Depth; p++)       /* the RectFill clear, by the CPU */
        memset(cf->bm->Planes[p], ((cf->penA[13] >> p) & 1) ? 0xFF : 0,
               (long)cf->bm->BytesPerRow * cf->bm->Rows);
    render_dbg = 2;
    render_frame(cf, &cube, rx, ry, rz, wx, wy, wz, ax, ly, d, an);
}

static ULONG sum_frames(RCfg *cf)
{
    static const short wo[6][3] = {{700, 0, 0}, {-700, 0, 0}, {0, 500, 0}, {0, -500, 0},
                                   {600, -450, 900}, {-300, 200, 1200}};
    ULONG c = 0x01234567UL;
    int i;
    for (i = 0; i < 5; i++) {
        frame(cf, 100 + i * 37, 300 + i * 23, 50 + i * 11, 20, -10, 0, -1, 0, 1, 0);
        c = bm_sum(cf->bm, c);
    }
    for (i = 0; i < 5; i++) {
        frame(cf, 140 + i * 53, 210 + i * 31, 70 + i * 13, -15, 12, 30,
              i % 3, (i % 3) * 2 - 2, (i & 1) ? 1 : -1, 20 + i * 45);
        c = bm_sum(cf->bm, c);
    }
    for (i = 0; i < 6; i++) {
        frame(cf, 333 + i * 71, 123 + i * 45, 600 + i * 29, wo[i][0], wo[i][1], wo[i][2],
              (i & 1) ? i % 3 : -1, 0, 1, 64 + i * 20);
        c = bm_sum(cf->bm, c);
    }
    return c;
}

/* the timing passes before each checksum (static frames reuse state from mid-twist ones) */
static void passes(RCfg *cf, int npass)
{
    int pass, i;
    render_dbg = 3;
    for (pass = 0; pass < npass; pass++)
        for (i = 0; i < 20; i++)
            render_frame(cf, &cube, 100 + i * 7, 300 + i * 5, 50, 20, -10, 0,
                         (pass & 1) ? 1 : -1, 2, 1, 100);
}

static int bench_sums(void)
{
    static struct BitMap bm;
    static RCfg cf;
    int i, rc = 0;
    ULONG s;
    cube_init(&cube);
    memset(&bm, 0, sizeof bm);
    bm.BytesPerRow = 34; bm.Rows = 136; bm.Depth = 2;
    for (i = 0; i < 2; i++) bm.Planes[i] = malloc(34 * 136);
    memset(&cf, 0, sizeof cf);
    cf.bm = &bm; cf.w = 272; cf.h = 136; cf.ax = 2; cf.focal = 160;
    for (i = 0; i < NTARGETS; i++) { cf.penA[i] = (UBYTE)(i & 3); cf.penB[i] = (UBYTE)((i + 1) & 3); }
    cf.penB[13] = cf.penA[13];
    render_prepare(&cf);
    passes(&cf, 6);
    s = sum_frames(&cf);
    printf("checksum 272x136x2: %08lX (C renderer: %08lX)\n", (unsigned long)s, (unsigned long)SUM_2PLANES);
    if (s != SUM_2PLANES) rc = 1;

    memset(&bm, 0, sizeof bm);
    bm.BytesPerRow = 32; bm.Rows = 160; bm.Depth = 4;
    for (i = 0; i < 4; i++) bm.Planes[i] = malloc(32 * 160);
    cf.bm = &bm; cf.w = 256; cf.h = 160; cf.ax = 1; cf.focal = 200;
    for (i = 0; i < NTARGETS; i++) {
        cf.penA[i] = (UBYTE)((i + 1) & 15);
        cf.penB[i] = (UBYTE)((i * 5 + 3) & 15);
    }
    cf.penB[13] = cf.penA[13];
    render_prepare(&cf);
    passes(&cf, 2);
    s = sum_frames(&cf);
    printf("checksum 256x160x4: %08lX (C renderer: %08lX)\n", (unsigned long)s, (unsigned long)SUM_4PLANES);
    if (s != SUM_4PLANES) rc = 1;
    if (!fill_asm_ok) { printf("FAIL: fill.s not in use for the bench buffers\n"); rc = 1; }
    return rc;
}

int main(int argc, char **argv)
{
    long n = argc > 1 ? atol(argv[1]) : 20000;
    int rc = 0;
    rc |= fuzz(272, 136, 2, n);
    rc |= fuzz(256, 160, 4, n);
    rc |= fuzz(176, 136, 3, n);
    rc |= fuzz(200, 77, 1, n);
    rc |= fuzz(320, 256, 4, n / 2);
    rc |= fuzz(17, 40, 2, n / 2);
    printf("fill.s paths: fast %lu, generic %lu, one row %lu\n", (unsigned long)fill_stats[0],
           (unsigned long)fill_stats[1], (unsigned long)fill_stats[2]);
    if (!fill_stats[0] || !fill_stats[1] || !fill_stats[2]) { printf("FAIL: a path was never taken\n"); rc = 1; }
    rc |= bench_sums();
    printf("fill.s paths incl. bench frames: fast %lu, generic %lu, one row %lu\n",
           (unsigned long)fill_stats[0], (unsigned long)fill_stats[1], (unsigned long)fill_stats[2]);
    printf(rc ? "fill test FAIL\n" : "fill test PASS\n");
    return rc ? 10 : 0;
}
