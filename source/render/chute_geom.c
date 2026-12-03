// chute_geom.c - how several parachutes fan out. See chute_geom.h.
#include "chute_geom.h"
#include "../sim/parts.h"
#include "../sim/simint.h"

static int is_open(const Part *p) {
    return g_parts[p->def].kind == PK_CHUTE && part_alive(p) && (p->state & PS_ACTIVE);
}

float chute_lean(const Craft *c, const Part *p, float side) {
    int n = 0, before = 0, me = (int)(p - c->parts);
    float step;
    if (me < 0 || me >= c->nparts || !is_open(p)) return 0.0f;
    for (int i = 0; i < c->nparts; i++) {
        const Part *o = &c->parts[i];
        if (!is_open(o)) continue;
        n++;
        // Left to right across the craft; part order settles two on the same line.
        if (o->x < p->x || (o->x == p->x && i < me)) before++;
    }
    if (n < 2) return 0.0f;
    step = 2.0f * CHUTE_FAN / (float)(n - 1);
    if (step > CHUTE_LEAN) step = CHUTE_LEAN;
    return side * step * (0.5f * (float)(n - 1) - (float)before);
}
