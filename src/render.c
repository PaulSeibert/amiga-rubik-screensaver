/* Rubik renderer. On a 68000 a 32-bit multiply costs ~400 cycles and a divide ~570, so the
 * per-vertex math is adds, 16x16 muls (muls.w), one divs.w per vertex and lookup tables. */
#include <exec/types.h>
#include <graphics/gfx.h>
#include <proto/graphics.h>
#if defined(__m68k__) && !defined(FILL_C)
#include <exec/memory.h>
#include <exec/execbase.h>
#include <proto/exec.h>
#endif
#include "render.h"

extern struct GfxBase *GfxBase;

const UWORD target_rgb4[NTARGETS] = {
    0xC22, 0xF80, 0xFFF, 0xFE1, 0x1A3, 0x24D,      /* red orange white yellow green blue, lit */
    0x711, 0x950, 0x999, 0x980, 0x062, 0x128,      /* the same, in shade */
    0x111,                                         /* black plastic body */
    0x111                                          /* background: same as the body */
};

#define ONE   16384                 /* 2.14 */
#define HB    120                   /* 0.47 in 8.8: black body half size */
#define HS    97                    /* 0.38: sticker half size */
#define HP    128                   /* 0.50: sticker plane */
#define BIGP  384                   /* 1.50: plane of the whole cube face */
#define BIGH  376                   /* 1.47: half size of the black face quad */
#define DIST  2048                  /* camera distance 8.0 in 8.8 */
#define MAXFACES 200
#define MAXH 256

typedef struct {
    short m[3][3];                  /* 2.14 rotation, m[row][col] */
    short mc[3][3];                 /* m >> 6: half a cubie pitch in 8.8 */
    short ob[6][4][3];              /* body face corner offsets from the cubie centre, 8.8 */
    short os[6][4][3];              /* sticker corner offsets */
    short oz[6][4][3];              /* offsets from the cube centre for the big black faces */
    short zb[6], zs[6];             /* face-centre z offsets (body, sticker) */
    UBYTE vis[6], bright[6];
} Mx;

static short fx[MAXFACES][4], fy[MAXFACES][4], fkey[MAXFACES];
static UBYTE ftgt[MAXFACES], order[MAXFACES];
static Mx mxa, mxb;
static short xl[MAXH], xr[MAXH];
static short recip[MAXH + 1];       /* 32767 / n */
static long rowoff[MAXH];
static int tables_for_bpr = -1;
static UBYTE *pl[4];                /* plane pointers of the target bitmap */
static int depthc;

static const signed char SA[4] = {-1, 1, 1, -1}, SB[4] = {-1, -1, 1, 1};

static short isin(int a) { return sintab[a & 1023]; }
static short icos(int a) { return sintab[(a + 256) & 1023]; }
static inline short sg(int s, short v) { return s > 0 ? v : (short)-v; }

static void rotmat(short r[3][3], int axis, int ang)
{
    short c = icos(ang), s = isin(ang);
    int i, j, a = (axis + 1) % 3, b = (axis + 2) % 3;
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            r[i][j] = 0;
    r[axis][axis] = ONE;
    r[a][a] = c; r[a][b] = -s;
    r[b][a] = s; r[b][b] = c;
}

static void mmul(short o[3][3], short a[3][3], short b[3][3])
{
    short t[3][3];
    int i, j;
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            t[i][j] = (short)((((long)a[i][0] * b[0][j]) + ((long)a[i][1] * b[1][j]) +
                               ((long)a[i][2] * b[2][j])) >> 14);
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            o[i][j] = t[i][j];
}

#define LX 5875     /* light direction (3,5,6)/|.| in 2.14 */
#define LY 9791
#define LZ 11749

/* body = 1: body + sticker offsets; body = 0: the big black faces instead */
static void derive(Mx *x, int full)
{
    short cb[3][3], cs[3][3], cp[3][3], cB[3][3], cH[3][3];
    int j, i, f, v;
    for (j = 0; j < 3; j++)
        for (i = 0; i < 3; i++) {
            long m = x->m[i][j];            /* column j = image of axis j */
            x->mc[i][j] = (short)(x->m[i][j] >> 6);
            cb[j][i] = (short)((m * HB) >> 14);
            cs[j][i] = (short)((m * HS) >> 14);
            cp[j][i] = (short)((m * HP) >> 14);
            cB[j][i] = (short)((m * BIGP) >> 14);
            cH[j][i] = (short)((m * BIGH) >> 14);
        }
    for (f = 0; f < 6; f++) {
        int k = f >> 1, s = (f & 1) ? -1 : 1, a = (k + 1) % 3, b = (k + 2) % 3;
        long ndl = ((long)x->m[0][k] * LX + (long)x->m[1][k] * LY + (long)x->m[2][k] * LZ) >> 14;
        x->vis[f] = (s > 0 ? x->m[2][k] : -x->m[2][k]) > 0;
        x->bright[f] = (s > 0 ? ndl : -ndl) > 8000;
        x->zb[f] = sg(s, cb[k][2]);
        x->zs[f] = sg(s, cp[k][2]);
        if (!x->vis[f])
            continue;
        for (v = 0; v < 4; v++)
            for (j = 0; j < 3; j++) {
                x->os[f][v][j] = sg(s, cp[k][j]) + sg(SA[v], cs[a][j]) + sg(SB[v], cs[b][j]);
                if (!full) {
                    x->oz[f][v][j] = sg(s, cB[k][j]) + sg(SA[v], cH[a][j]) + sg(SB[v], cH[b][j]);
                }
            }
    }
}

/* The 68000 filler (src/fill.s): same pixels as fill_quad_c(), ~3x faster. Build with
 * -DFILL_C to use only the C version (host builds always do). */
#if defined(__m68k__) && !defined(FILL_C)
#define FILL_ASM 1
int fill_setup(UBYTE **planes __asm("a0"), const short *rcp __asm("a1"), long bpr __asm("d0"),
               long w __asm("d1"), long h __asm("d2"), long depth __asm("d3"));
int fill_quad_asm(const short *x __asm("a0"), const short *y __asm("a1"),
                  const UWORD *pw __asm("a2"));
void fill_planes(UBYTE **planes __asm("a0"));
int blit_quad(const short *x __asm("a0"), const short *y __asm("a1"), const UWORD *pw __asm("a2"),
              BlitCfg *bc __asm("a3"));
#endif
static int fill_asm_ok;
BlitCfg *render_blit;
int blit_minrows = 9999;
int render_blit_on = 1;
#ifdef FILL_ASM
static BlitCfg live_bc;              /* the live blitter filler (render_blitter_init) */
static int live_ready;
static UBYTE *lv_scr, *lv_pat;       /* chip: scratch plane + dummy row, checker pattern plane */
static UWORD *lv_rows;
static long lv_size;
#endif

void render_prepare(RCfg *cf)
{
    int t, p, i;
    for (t = 0; t < NTARGETS; t++)
        for (p = 0; p < 4; p++) {
            int a = (cf->penA[t] >> p) & 1, b = (cf->penB[t] >> p) & 1;
            cf->pw[t][0][p] = (UWORD)((a ? 0xAAAA : 0) | (b ? 0x5555 : 0));
            cf->pw[t][1][p] = (UWORD)((a ? 0x5555 : 0) | (b ? 0xAAAA : 0));
        }
    depthc = cf->bm->Depth;
    for (p = 0; p < 4 && p < depthc; p++)
        pl[p] = cf->bm->Planes[p];
    if (tables_for_bpr != cf->bm->BytesPerRow) {
        long o = 0;
        for (i = 0; i < MAXH; i++) { rowoff[i] = o; o += cf->bm->BytesPerRow; }
        recip[0] = 0;
        for (i = 1; i <= MAXH; i++) recip[i] = (short)(32767L / i);
        tables_for_bpr = cf->bm->BytesPerRow;
    }
    fill_asm_ok = 0;
#ifdef FILL_ASM
    if (cf->h <= MAXH)
        fill_asm_ok = fill_setup(pl, recip, cf->bm->BytesPerRow, cf->w, cf->h, depthc);
#endif
}

void render_target(RCfg *cf)
{
    int p;
    for (p = 0; p < 4 && p < depthc; p++)
        pl[p] = cf->bm->Planes[p];
#ifdef FILL_ASM
    if (fill_asm_ok)
        fill_planes(pl);
    if (live_ready)
        for (p = 0; p < 4; p++)
            live_bc.planes[p] = pl[p];
#endif
}

/* ---- own planar scanline filler (the OS Area* calls cost ~10 ms per polygon here) ---- */
static const UWORD LM[16] = {0xFFFF, 0x7FFF, 0x3FFF, 0x1FFF, 0x0FFF, 0x07FF, 0x03FF, 0x01FF,
                             0x00FF, 0x007F, 0x003F, 0x001F, 0x000F, 0x0007, 0x0003, 0x0001};
static const UWORD RM[16] = {0x8000, 0xC000, 0xE000, 0xF000, 0xF800, 0xFC00, 0xFE00, 0xFF00,
                             0xFF80, 0xFFC0, 0xFFE0, 0xFFF0, 0xFFF8, 0xFFFC, 0xFFFE, 0xFFFF};
static inline void fill_span(RCfg *cf, int y, int x0, int x1, int t)
{
    int p, w0 = x0 >> 4, w1 = x1 >> 4, depth = depthc;
    UWORD m0 = LM[x0 & 15];
    UWORD m1 = RM[x1 & 15];
    long off = rowoff[y];
    const UWORD *pw = cf->pw[t][y & 1];
    for (p = 0; p < depth; p++) {
        UWORD *row = (UWORD *)(pl[p] + off);
        UWORD pat = pw[p];
        if (w0 == w1) {
            UWORD m = m0 & m1;
            row[w0] = (UWORD)((row[w0] & ~m) | (pat & m));
        } else {
            int w;
            row[w0] = (UWORD)((row[w0] & ~m0) | (pat & m0));
            for (w = w0 + 1; w < w1; w++)
                row[w] = pat;
            row[w1] = (UWORD)((row[w1] & ~m1) | (pat & m1));
        }
    }
}

/* The reference filler: what fill.s must match pixel for pixel, and the fallback for the
 * quads fill.s leaves to it (far outside the buffer, taller than MAXH, not y-monotone). */
static void fill_quad_c(RCfg *cf, const short *x, const short *y, int t)
{
    int ymin = y[0], ymax = y[0], i, yy, h = cf->h, w = cf->w;
    for (i = 1; i < 4; i++) {
        if (y[i] < ymin) ymin = y[i];
        if (y[i] > ymax) ymax = y[i];
    }
    if (ymax < 0 || ymin >= h)
        return;
    if (ymin < 0) ymin = 0;
    if (ymax > h - 1) ymax = h - 1;
    for (yy = ymin; yy <= ymax; yy++) { xl[yy] = 32767; xr[yy] = -32768; }
    for (i = 0; i < 4; i++) {
        int j = (i + 1) & 3, x0 = x[i], y0 = y[i], x1 = x[j], y1 = y[j];
        long xf, slope;
        if (y0 == y1) {
            if (y0 >= 0 && y0 < h) {
                if (x0 < xl[y0]) xl[y0] = (short)x0;
                if (x1 < xl[y0]) xl[y0] = (short)x1;
                if (x0 > xr[y0]) xr[y0] = (short)x0;
                if (x1 > xr[y0]) xr[y0] = (short)x1;
            }
            continue;
        }
        if (y0 > y1) { int tx = x0, ty = y0; x0 = x1; y0 = y1; x1 = tx; y1 = ty; }
        {
            short dx = (short)(x1 - x0), dy = (short)(y1 - y0);
            if (dy > MAXH) dy = MAXH;
            slope = ((long)dx * recip[dy]) >> 7;                   /* x step per row, 24.8 */
        }
        xf = ((long)x0 << 8) + 128;
        if (y0 < 0) { xf += slope * (-y0); y0 = 0; }
        for (yy = y0; yy <= y1 && yy < h; yy++) {
            int xi = (int)(xf >> 8);
            if (xi < xl[yy]) xl[yy] = (short)xi;
            if (xi > xr[yy]) xr[yy] = (short)xi;
            xf += slope;
        }
    }
    for (yy = ymin; yy <= ymax; yy++) {
        int x0 = xl[yy], x1 = xr[yy];
        if (x0 > x1) continue;
        if (x0 < 0) x0 = 0;
        if (x1 > w - 1) x1 = w - 1;
        if (x0 <= x1)
            fill_span(cf, yy, x0, x1, t);
    }
}

#ifdef FILL_ASM
/* The blitter filler (src/blitfill.s). Live (render_blitter_init): every quad it accepts goes
 * to the blitter, the rest (clipped, one row, touching row 0) to the CPU filler. Bench only:
 * render_dbg 8 sends every quad to the blitter filler, 16 only the black body quads and quads
 * at least blit_minrows tall, 32 only the others. The blitter works behind the CPU's back, so
 * before the CPU fills anything itself it waits for the blits queued so far (painter order). */
extern int render_dbg;
static int blit_pending, blit_owned;
static void blit_sync(void)
{
    if (blit_pending) { WaitBlit(); blit_pending = 0; }
}
static BlitCfg *blit_cfg(void)               /* which blitter set-up draws this frame, if any */
{
    if (render_blit && (render_dbg & 56))
        return render_blit;
    return (live_ready && render_blit_on) ? &live_bc : NULL;
}
static int blit_try(RCfg *cf, const short *x, const short *y, int t)
{
    BlitCfg *bc = blit_cfg();
    if (!bc || !blit_owned)
        return 0;
    if (bc == render_blit && (render_dbg & 48)) {
        int i, y0 = y[0], y1 = y[0], big;
        for (i = 1; i < 4; i++) { if (y[i] < y0) y0 = y[i]; if (y[i] > y1) y1 = y[i]; }
        big = t == 12 || y1 - y0 + 1 >= blit_minrows;
        if ((render_dbg & 16) ? !big : big)    /* 16: big ones by blitter; 32: small ones */
            return 0;
    }
    if (blit_quad(x, y, cf->pw[t][0], bc))
        return 0;                            /* clipped or one row: the CPU does it */
    blit_pending = 1;
    return 1;
}

void render_blitter_exit(void)
{
    live_ready = 0;
    if (lv_scr) { FreeMem(lv_scr, lv_size); lv_scr = NULL; }
    if (lv_pat) { FreeMem(lv_pat, lv_size); lv_pat = NULL; }
    if (lv_rows) { FreeMem(lv_rows, (long)sizeof(UWORD) * (lv_size / live_bc.bpr)); lv_rows = NULL; }
}

/* The blitter wins on 4 planes (30 % fewer ticks per frame on a stock A500) and loses on 2
 * (5 %), and a 68020+ runs the CPU filler faster than the blitter can be fed. */
int render_blitter_init(RCfg *cf)
{
    long bpr = cf->bm->BytesPerRow, rows = (long)cf->h + 1, y, n;
    int p;
    render_blitter_exit();
    if (!fill_asm_ok || depthc != 4 || cf->h > MAXH)
        return 0;
    if (SysBase->AttnFlags & AFF_68020)
        return 0;
    if ((bpr & 1) || rows * bpr > 65535L)       /* word aligned, 16-bit row offsets */
        return 0;
    for (p = 0; p < 4; p++)
        if ((ULONG)pl[p] & 1)
            return 0;
    live_bc.bpr = bpr;
    lv_size = rows * bpr;
    lv_scr = (UBYTE *)AllocMem(lv_size, MEMF_CHIP | MEMF_CLEAR);
    lv_pat = (UBYTE *)AllocMem(lv_size, MEMF_CHIP);
    lv_rows = (UWORD *)AllocMem(rows * (long)sizeof(UWORD), MEMF_PUBLIC);
    if (!lv_scr || !lv_pat || !lv_rows) {
        render_blitter_exit();
        return 0;
    }
    for (y = 0; y < rows; y++) {
        UWORD *q = (UWORD *)(lv_pat + y * bpr);
        for (n = 0; n < bpr / 2; n++)
            q[n] = (y & 1) ? 0x5555 : 0xAAAA;
        lv_rows[y] = (UWORD)(y * bpr);
    }
    for (p = 0; p < 4; p++)
        live_bc.planes[p] = pl[p];
    live_bc.scratch = lv_scr;
    live_bc.pattern = lv_pat;
    live_bc.dummy = lv_scr + (long)cf->h * bpr;       /* the extra row after the plane */
    live_bc.custom = (UBYTE *)0xDFF000;
    live_bc.rowtab = lv_rows;
    live_bc.w = cf->w; live_bc.h = cf->h; live_bc.depth = 4;
    live_bc.flags = 0; live_bc.waits = 0;
    live_ready = 1;
    render_blit_on = 1;
    return 1;
}
#else
int render_blitter_init(RCfg *cf) { return 0; }
void render_blitter_exit(void) { }
#endif

static void fill_quad(RCfg *cf, const short *x, const short *y, int t)
{
    extern int render_dbg;
    if (render_dbg & 1)
        return;
#ifdef FILL_ASM
    if (blit_try(cf, x, y, t))
        return;
    blit_sync();
    if (fill_asm_ok && !(render_dbg & 4) && !fill_quad_asm(x, y, cf->pw[t][0]))
        return;
#endif
    fill_quad_c(cf, x, y, t);
}

void render_fill(RCfg *cf, const short *x, const short *y, int t)     /* bench hook */
{
    fill_quad(cf, x, y, t);
}

int render_dbg;          /* bench only: 1 = skip polygon fills, 2 = skip the clear, 4 = C filler only */

/* Solid background pen, done by the blitter. RectFill returns while the blit still runs, so
 * the CPU must not draw into the bitmap before clear_wait(): render_frame starts the clear
 * first and waits just before the first quad, so the blit overlaps the 3D math. */
static void clear_bg(RCfg *cf)
{
    if (render_dbg & 2)
        return;
    SetAPen(cf->rp, cf->penA[13]);
    SetDrMd(cf->rp, JAM1);
    RectFill(cf->rp, 0, 0, cf->w - 1, cf->h - 1);
}

static void clear_wait(void)
{
    if (!(render_dbg & 2))
        WaitBlit();
#ifdef FILL_ASM
    if (blit_cfg() && !blit_owned) {   /* own the blitter from the first fill to frame_end() */
        OwnBlitter();
        WaitBlit();
        blit_owned = 1;
    }
#endif
}

static void frame_end(void)
{
#ifdef FILL_ASM
    if (blit_owned) {
        WaitBlit();
        DisownBlitter();
        blit_owned = blit_pending = 0;
    }
#endif
}

static inline short div_q(long n, short d)      /* 32/16 -> 16: one divs.w, not __divsi3 */
{
#ifdef __m68k__
    __asm__("divs %2,%0" : "=d"(n) : "0"(n), "dmi"(d));
    return (short)n;
#else                                           /* host test build (tests/host_render.c) */
    return (short)(n / d);
#endif
}

static inline void project(const RCfg *cf, short vx, short vy, short vz, short *ox, short *oy)
{
    short den = (short)(DIST - vz);
    short qs = div_q((long)cf->focal << 14, den);
    long px = ((long)vx * qs) >> 14;
    if (cf->ax > 1) px <<= 1;
    *ox = (short)(cf->w / 2 + px);
    *oy = (short)(cf->h / 2 - (((long)vy * qs) >> 14));
}

static void centre(const Mx *x, const Cubie *cb, int wx, int wy, int wz, short *C)
{
    int j, i;
    for (j = 0; j < 3; j++) {
        short v = (short)(j == 0 ? wx : j == 1 ? wy : wz);
        for (i = 0; i < 3; i++) {
            if (cb->pos[i] > 0) v += x->mc[j][i];
            else if (cb->pos[i] < 0) v -= x->mc[j][i];
        }
        C[j] = v;
    }
}

/* Cube at rest: one black quad per visible cube face, then the stickers. */
static void render_static(RCfg *cf, const Cube *cu, int wx, int wy, int wz)
{
    const Mx *x = &mxa;
    short X[4], Y[4];
    int f, i, v, waited = 0;

    for (f = 0; f < 6; f++) {
        if (!x->vis[f])
            continue;
        for (v = 0; v < 4; v++)
            project(cf, (short)(x->oz[f][v][0] + wx), (short)(x->oz[f][v][1] + wy),
                    (short)(x->oz[f][v][2] + wz), &X[v], &Y[v]);
        if (!waited) { clear_wait(); waited = 1; }
        fill_quad(cf, X, Y, 12);
    }
    for (i = 0; i < NCUBIES; i++) {
        const Cubie *cb = &cu->c[i];
        short C[3];
        centre(x, cb, wx, wy, wz, C);
        for (f = 0; f < 6; f++) {
            if (cb->st[f] < 0 || !x->vis[f])
                continue;
            for (v = 0; v < 4; v++)
                project(cf, (short)(C[0] + x->os[f][v][0]), (short)(C[1] + x->os[f][v][1]),
                        (short)(C[2] + x->os[f][v][2]), &X[v], &Y[v]);
            fill_quad(cf, X, Y, cb->st[f] + (x->bright[f] ? 0 : 6));
        }
    }
}

void render_frame(RCfg *cf, const Cube *cu, int rx, int ry, int rz,
                  int wx, int wy, int wz,
                  int tw_axis, int tw_layer, int tw_dir, int tw_angle)
{
    short rxm[3][3], rym[3][3], rzm[3][3], t[3][3];
    int nf = 0, i, f, n;

    clear_bg(cf);                          /* the blitter clears while the CPU does the math */
    rotmat(rxm, 0, rx);
    rotmat(rym, 1, ry);
    rotmat(rzm, 2, rz);
    mmul(t, rxm, rym);
    mmul(mxa.m, t, rzm);
    if (tw_axis < 0) {
        derive(&mxa, 0);
        render_static(cf, cu, wx, wy, wz);
        frame_end();
        return;
    }
    derive(&mxa, 1);
    rotmat(rxm, tw_axis, tw_angle * tw_dir);
    mmul(mxb.m, mxa.m, rxm);
    derive(&mxb, 1);

    /* The turning slice is one black slab (3 x 3 x 1 cubies): a single black quad per visible
     * slab face instead of a body face per cubie. Its stickers share their slab face's depth key
     * and are queued right after it, so the stable sort draws them on top of it. Fixed cubies are
     * bare stickers on the near-black background. */
    {
        short cw[3][3], S[3];
        short slabkey[6];
        int j, v;
        for (j = 0; j < 3; j++) {
            int hh = (j == tw_axis) ? HB : BIGH;
            for (i = 0; i < 3; i++)
                cw[j][i] = (short)(((long)mxb.m[i][j] * hh) >> 14);
        }
        for (i = 0; i < 3; i++)
            S[i] = (short)((i == 0 ? wx : i == 1 ? wy : wz) +
                           (tw_layer > 0 ? mxb.mc[i][tw_axis] : tw_layer < 0 ? -mxb.mc[i][tw_axis] : 0));
        for (f = 0; f < 6; f++) {
            int k = f >> 1, s = (f & 1) ? -1 : 1, a = (k + 1) % 3, b = (k + 2) % 3;
            slabkey[f] = 0;
            if (!mxb.vis[f])
                continue;
            for (v = 0; v < 4; v++) {
                short p[3];
                for (j = 0; j < 3; j++)
                    p[j] = sg(s, cw[k][j]) + sg(SA[v], cw[a][j]) + sg(SB[v], cw[b][j]) + S[j];
                project(cf, p[0], p[1], p[2], &fx[nf][v], &fy[nf][v]);
            }
            slabkey[f] = (short)(S[2] + sg(s, cw[k][2]));
            fkey[nf] = slabkey[f];
            ftgt[nf] = 12;
            nf++;
        }
        for (i = 0; i < NCUBIES; i++) {
            const Cubie *cb = &cu->c[i];
            const Mx *x = &mxa;
            short C[3];
            int moving = 0;

            if (cb->pos[tw_axis] == tw_layer) {
                x = &mxb; moving = 1;
            }
            centre(x, cb, wx, wy, wz, C);
            for (f = 0; f < 6 && nf < MAXFACES; f++) {
                if (cb->st[f] < 0 || !x->vis[f])
                    continue;
                for (v = 0; v < 4; v++)
                    project(cf, (short)(C[0] + x->os[f][v][0]), (short)(C[1] + x->os[f][v][1]),
                            (short)(C[2] + x->os[f][v][2]), &fx[nf][v], &fy[nf][v]);
                fkey[nf] = moving ? slabkey[f] : (short)(C[2] + x->zs[f]);
                ftgt[nf] = (UBYTE)(cb->st[f] + (x->bright[f] ? 0 : 6));
                nf++;
            }
        }
    }

    /* painter's algorithm: insertion sort, far (small z) first */
    for (n = 0; n < nf; n++) {
        int p = n;
        short k = fkey[n];
        while (p > 0 && fkey[order[p - 1]] > k) {
            order[p] = order[p - 1];
            p--;
        }
        order[p] = (UBYTE)n;
    }

    clear_wait();
    for (n = 0; n < nf; n++)
        fill_quad(cf, fx[order[n]], fy[order[n]], ftgt[order[n]]);
    frame_end();
}
