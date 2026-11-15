/* Host test: the renderer (src/render.c, C paths) built for the PC with stubbed Amiga headers.
 * Prints the same two bitmap checksums as `rubik BENCH` (same frames as sum_frames() in
 * src/main.c - keep the two in step), so the C renderer's output can be checked off the Amiga.
 *   host_render          -> "checksum 272x136x2: XXXXXXXX" and "checksum 256x160x4: XXXXXXXX" */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/render.c"

struct GfxBase *GfxBase;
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

static ULONG sum_frames(RCfg *cf)
{
    static const short wo[6][3] = {{700, 0, 0}, {-700, 0, 0}, {0, 500, 0}, {0, -500, 0},
                                   {600, -450, 900}, {-300, 200, 1200}};
    ULONG c = 0x01234567UL;
    int i;
    render_dbg = 0;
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

/* The timing passes of `rubik BENCH`, replayed so the renderer state matches: static frames
 * reuse the sticker offsets of the last mid-twist frame (derive(full=0) leaves os[] as it was). */
static void bench_passes(RCfg *cf, int npass, int full)
{
    int pass, i;
    for (pass = 0; pass < npass; pass++) {
        render_dbg = full ? 0 : (pass >> 1);
        for (i = 0; i < 20; i++)
            render_frame(cf, &cube, 100 + i * 7, 300 + i * 5, 50, 20, -10, 0,
                         (pass & 1) ? 1 : -1, 2, 1, 100);
    }
}

static void setup(struct BitMap *bm, struct RastPort *rp, RCfg *cf, int w, int h, int d)
{
    int i;
    memset(bm, 0, sizeof(*bm));
    bm->BytesPerRow = (UWORD)(((w + 15) >> 4) * 2);
    bm->Rows = (UWORD)h;
    bm->Depth = (UBYTE)d;
    for (i = 0; i < d; i++)
        bm->Planes[i] = calloc(1, (size_t)bm->BytesPerRow * h);
    rp->BitMap = bm;
    memset(cf, 0, sizeof(*cf));
    cf->bm = bm; cf->rp = rp; cf->w = w; cf->h = h;
}

int main(void)
{
    static struct BitMap bm2, bm4;
    static struct RastPort rp2, rp4;
    static RCfg c2, c4;
    int i;
    cube_init(&cube);
    setup(&bm2, &rp2, &c2, 272, 136, 2);
    c2.ax = 2; c2.focal = 160;
    for (i = 0; i < NTARGETS; i++) { c2.penA[i] = (UBYTE)(i & 3); c2.penB[i] = (UBYTE)((i + 1) & 3); }
    c2.penB[13] = c2.penA[13];
    render_prepare(&c2);
    bench_passes(&c2, 6, 0);
    printf("checksum 272x136x2: %08X\n", (unsigned)sum_frames(&c2));
    setup(&bm4, &rp4, &c4, 256, 160, 4);
    c4.ax = 1; c4.focal = 200;
    for (i = 0; i < NTARGETS; i++) {
        c4.penA[i] = (UBYTE)((i + 1) & 15);
        c4.penB[i] = (UBYTE)((i * 5 + 3) & 15);
    }
    c4.penB[13] = c4.penA[13];
    render_prepare(&c4);
    bench_passes(&c4, 2, 1);
    printf("checksum 256x160x4: %08X\n", (unsigned)sum_frames(&c4));
    return 0;
}
