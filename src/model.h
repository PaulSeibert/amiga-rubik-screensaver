/* Rubik: cube model, a straight port of Cubie/rot90 from rubik.py (3x3x3 only).
 * Pure C, no Amiga headers, so the host test can compile it too. */
#ifndef MODEL_H
#define MODEL_H

#define NCUBIES 26

/* Face / colour index: 0 +x red, 1 -x orange, 2 +y white, 3 -y yellow, 4 +z green, 5 -z blue */
typedef struct {
    signed char pos[3];   /* centred coords: -2, 0 or 2 */
    signed char st[6];    /* st[face] = colour index, or -1 when no sticker there */
} Cubie;

typedef struct {
    Cubie c[NCUBIES];
} Cube;

extern const signed char dirv[6][3];   /* outward unit vector of each face index */

void cube_init(Cube *cu);
/* Quarter turn of the slice with centred coordinate `layer` on `axis` (0=x,1=y,2=z),
 * d = +1 or -1 (right-hand rule), exactly as Rubik._finish_move. */
void cube_twist(Cube *cu, int axis, int layer, int d);

#endif
