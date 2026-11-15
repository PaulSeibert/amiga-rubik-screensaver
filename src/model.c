#include "model.h"

const signed char dirv[6][3] = {
    { 1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}
};

/* rot90() from rubik.py */
static void rot90(const signed char *v, int axis, int d, signed char *o)
{
    signed char x = v[0], y = v[1], z = v[2];
    if (axis == 0) {
        o[0] = x; o[1] = d > 0 ? -z : z; o[2] = d > 0 ? y : -y;
    } else if (axis == 1) {
        o[0] = d > 0 ? z : -z; o[1] = y; o[2] = d > 0 ? -x : x;
    } else {
        o[0] = d > 0 ? -y : y; o[1] = d > 0 ? x : -x; o[2] = z;
    }
}

static int face_index(const signed char *v)
{
    int i;
    for (i = 0; i < 6; i++)
        if (dirv[i][0] == v[0] && dirv[i][1] == v[1] && dirv[i][2] == v[2])
            return i;
    return 0;
}

void cube_init(Cube *cu)
{
    static const signed char coords[3] = {-2, 0, 2};
    int ix, iy, iz, n = 0, f, a;
    for (ix = 0; ix < 3; ix++)
        for (iy = 0; iy < 3; iy++)
            for (iz = 0; iz < 3; iz++) {
                Cubie *c;
                signed char p[3];
                p[0] = coords[ix]; p[1] = coords[iy]; p[2] = coords[iz];
                if (p[0] == 0 && p[1] == 0 && p[2] == 0)
                    continue;               /* buried centre cubie */
                c = &cu->c[n++];
                for (a = 0; a < 3; a++)
                    c->pos[a] = p[a];
                for (f = 0; f < 6; f++)
                    c->st[f] = -1;
                for (a = 0; a < 3; a++) {
                    if (p[a] == 2)
                        c->st[a * 2] = a * 2;
                    else if (p[a] == -2)
                        c->st[a * 2 + 1] = a * 2 + 1;
                }
            }
}

void cube_twist(Cube *cu, int axis, int layer, int d)
{
    int i, f;
    for (i = 0; i < NCUBIES; i++) {
        Cubie *c = &cu->c[i];
        signed char np[3], ns[6], nv[3];
        if (c->pos[axis] != layer)
            continue;
        rot90(c->pos, axis, d, np);
        for (f = 0; f < 6; f++)
            ns[f] = -1;
        for (f = 0; f < 6; f++)
            if (c->st[f] >= 0) {
                rot90(dirv[f], axis, d, nv);
                ns[face_index(nv)] = c->st[f];
            }
        for (f = 0; f < 3; f++)
            c->pos[f] = np[f];
        for (f = 0; f < 6; f++)
            c->st[f] = ns[f];
    }
}
