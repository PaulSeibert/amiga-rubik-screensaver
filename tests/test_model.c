/* Host test: reads "axis layer dir" moves on stdin, prints the cube state in the
 * same format as tools/ref_model.py (diff the two). Also checks invariants. */
#include <stdio.h>
#include <stdlib.h>
#include "../src/model.h"

static int cmp(const void *a, const void *b)
{
    const Cubie *x = a, *y = b;
    int i;
    for (i = 0; i < 3; i++)
        if (x->pos[i] != y->pos[i])
            return x->pos[i] - y->pos[i];
    return 0;
}

int main(void)
{
    Cube cu;
    int axis, layer, d, i, f, count[6] = {0}, total = 0;
    cube_init(&cu);
    while (scanf("%d %d %d", &axis, &layer, &d) == 3)
        cube_twist(&cu, axis, layer, d);
    qsort(cu.c, NCUBIES, sizeof(Cubie), cmp);
    for (i = 0; i < NCUBIES; i++) {
        printf("%d %d %d:", cu.c[i].pos[0], cu.c[i].pos[1], cu.c[i].pos[2]);
        for (f = 0; f < 6; f++)
            if (cu.c[i].st[f] >= 0) {
                printf("%s%d=%d", total || f ? " " : " ", f, cu.c[i].st[f]);
                count[(int)cu.c[i].st[f]]++;
                total++;
            }
        printf("\n");
    }
    for (f = 0; f < 6; f++)
        if (count[f] != 9) {
            fprintf(stderr, "FAIL: colour %d has %d stickers\n", f, count[f]);
            return 1;
        }
    if (total != 54) {
        fprintf(stderr, "FAIL: %d stickers\n", total);
        return 1;
    }
    return 0;
}
