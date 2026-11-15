/* Host stub (tests only). */
#ifndef GRAPHICS_RASTPORT_H
#define GRAPHICS_RASTPORT_H
#include <graphics/gfx.h>
struct RastPort {
    struct BitMap *BitMap;
    int pen;
};
#endif
