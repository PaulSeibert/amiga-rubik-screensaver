/* Host stub (tests only): the graphics.library calls render.c makes, done in C.
 * Planes are handled as native UWORDs (bit 15 = leftmost pixel), as render.c sees them, so a
 * checksum over UWORDs matches the Amiga's. */
#ifndef PROTO_GRAPHICS_H
#define PROTO_GRAPHICS_H
#include <graphics/rastport.h>
struct GfxBase { int dummy; };
static inline void SetAPen(struct RastPort *rp, int pen) { rp->pen = pen; }
static inline void SetDrMd(struct RastPort *rp, int mode) { (void)rp; (void)mode; }
static inline void RectFill(struct RastPort *rp, int x0, int y0, int x1, int y1)
{
    struct BitMap *b = rp->BitMap;
    int p, x, y;
    for (p = 0; p < b->Depth; p++)
        for (y = y0; y <= y1; y++)
            for (x = x0; x <= x1; x++) {
                UWORD *q = (UWORD *)(b->Planes[p] + y * b->BytesPerRow) + (x >> 4);
                UWORD m = (UWORD)(0x8000 >> (x & 15));
                if ((rp->pen >> p) & 1) *q |= m; else *q &= (UWORD)~m;
            }
}
static inline void WaitBlit(void) { }
#endif
