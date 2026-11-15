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
void render_fill(RCfg *cf, const short *x, const short *y, int t);   /* one quad (bench) */

extern const short sintab[1024];

/* Angles are in 1/1024 of a circle. wx/wy/wz: 8.8 fixed-point offset of the cube.
 * tw_angle: 0..256 (256 = 90 degrees) of the slice turn in progress, tw_axis < 0 = none. */
void render_frame(RCfg *cf, const Cube *cu, int rx, int ry, int rz,
                  int wx, int wy, int wz,
                  int tw_axis, int tw_layer, int tw_dir, int tw_angle);

/* The 14 wanted colours as 4-bit RGB (0xRGB). */
extern const UWORD target_rgb4[NTARGETS];

#endif
