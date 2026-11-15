/* Host stub (tests only). */
#ifndef GRAPHICS_GFX_H
#define GRAPHICS_GFX_H
#include <exec/types.h>
struct BitMap {
    UWORD BytesPerRow;
    UWORD Rows;
    UBYTE Flags;
    UBYTE Depth;
    UWORD pad;
    PLANEPTR Planes[8];
};
#endif
