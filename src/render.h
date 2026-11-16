/* Rubik renderer: fixed-point 3D, flat-shaded quads via the Area* functions. */
#ifndef RENDER_H
#define RENDER_H

#include <exec/types.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include "model.h"

#define NTARGETS 14      /* 0-5 bright colours, 6-11 dim colours, 12 body, 13 background */

typedef struct {
    struct BitMap *bm;       /* off-screen bitmap (planar) */
    struct RastPort *rp;     /* rastport on that bitmap, only used for the blitter clear */
    int w, h;                /* buffer size */
    int ax;                  /* horizontal pixel stretch (2 on hires non-interlaced) */
    int focal;               /* projection scale in pixels */
    UBYTE penA[NTARGETS];    /* fill = penA, or a 2-pen checker of penA/penB */
    UBYTE penB[NTARGETS];
    UWORD pw[NTARGETS][2][4];   /* per target, row parity, plane: 16-pixel pattern word */
} RCfg;

void render_prepare(RCfg *cf);   /* call after penA/penB/bm/w/h are set */
void render_target(RCfg *cf);    /* cf->bm now has other planes (same size, BytesPerRow, depth):
                                    the double-buffered full screen switches buffers with it */
void render_fill(RCfg *cf, const short *x, const short *y, int t);   /* one quad (bench) */

/* Bench only (rubik BENCH, src/blitfill.s): the blitter polygon filler's setup. The field
 * offsets are used by blitfill.s - keep them in step. */
typedef struct {
    UBYTE *planes[4];        /*  0 destination planes */
    UBYTE *scratch;          /* 16 chip: one plane, h + 1 rows, all zero */
    UBYTE *pattern;          /* 20 chip: h + 1 rows of $AAAA (even rows) / $5555 (odd rows) */
    UBYTE *dummy;            /* 24 chip: the first dot of each edge line is written here */
    UBYTE *custom;           /* 28 $DFF000, or a zeroed RAM block: CPU cost only, no blits */
    UWORD *rowtab;           /* 32 byte offset of each row, h + 1 entries */
    long bpr, w, h, depth;   /* 36 40 44 48 */
    long flags;              /* 52 bit 0: wait for the blitter at the end of each quad */
    ULONG waits;             /* 56 blitter-busy polls (CPU time spent waiting) */
} BlitCfg;
extern BlitCfg *render_blit;     /* bench: render_dbg 8 = all quads by the blitter, 16 = hybrid */
extern int blit_minrows;         /* hybrid: the blitter takes body quads and quads this tall */

/* Live blitter filler (full screen, 4 planes, 68000/68010 only; src/blitfill.s): call after
 * render_prepare(). Returns 1 when on. The bitmap's planes must be word aligned. */
int render_blitter_init(RCfg *cf);
void render_blitter_exit(void);
extern int render_blit_on;       /* 0 = CPU filler even when initialised (tests, NOBLIT) */

extern const short sintab[1024];

/* Angles are in 1/1024 of a circle. wx/wy/wz: 8.8 fixed-point offset of the cube.
 * tw_angle: 0..256 (256 = 90 degrees) of the slice turn in progress, tw_axis < 0 = none. */
void render_frame(RCfg *cf, const Cube *cu, int rx, int ry, int rz,
                  int wx, int wy, int wz,
                  int tw_axis, int tw_layer, int tw_dir, int tw_angle);

/* The 14 wanted colours as 4-bit RGB (0xRGB). */
extern const UWORD target_rgb4[NTARGETS];

#endif
