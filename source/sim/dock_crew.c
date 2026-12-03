// dock_crew.c - which pod each crew member sits in (Part.seated), and moving crew between pods.
// Craft.crew stays the authority for how many are aboard; crew_sync re-seats them lazily, so
// old saves (no seats stored) and launches (all seats empty) need no special case.
#include "dock.h"
#include "simint.h"

static int seats_of(const Part *p) {
    return part_alive(p) ? (int)g_parts[p->def].crew : 0;
}

void crew_sync(Craft *c) {
    int i, total = 0, want = c->crew > 0 ? c->crew : 0;
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        if ((int)p->seated > seats_of(p)) p->seated = (uint8_t)seats_of(p);
        total += p->seated;
    }
    for (i = 0; i < c->nparts && total < want; i++) {   // fill free seats in part order
        Part *p = &c->parts[i];
        int add = seats_of(p) - (int)p->seated;
        if (add <= 0) continue;
        if (add > want - total) add = want - total;
        p->seated = (uint8_t)(p->seated + add);
        total += add;
    }
    for (i = c->nparts - 1; i >= 0 && total > want; i--) {   // too many: leave the last pods first
        Part *p = &c->parts[i];
        int take = (int)p->seated < total - want ? (int)p->seated : total - want;
        p->seated = (uint8_t)(p->seated - take);
        total -= take;
    }
}

int crew_in_pod(const Craft *c, int i) {
    if (i < 0 || i >= c->nparts || seats_of(&c->parts[i]) == 0) return 0;
    return c->parts[i].seated;
}

int crew_exit_pod(Craft *c, int part) {
    int i;
    crew_sync(c);
    if (crew_in_pod(c, part) > 0) return part;
    for (i = 0; i < c->nparts; i++)
        if (crew_in_pod(c, i) > 0) return i;
    return -1;
}

void crew_seat_add(Craft *c, int part) {
    int i;
    crew_sync(c);
    if (part >= 0 && part < c->nparts && (int)c->parts[part].seated < seats_of(&c->parts[part])) {
        c->parts[part].seated++;
        return;
    }
    for (i = 0; i < c->nparts; i++)
        if ((int)c->parts[i].seated < seats_of(&c->parts[i])) {
            c->parts[i].seated++;
            return;
        }
}

int world_crew_transfer(World *w, int ci, int from) {
    Craft *c;
    int k, to;
    if (ci < 0 || ci >= WORLD_MAX_CRAFTS) return -1;
    c = &w->crafts[ci];
    if (!c->alive || c->remote || c->kind != CRAFT_ROCKET || c->nparts <= 0) return -1;
    from = crew_exit_pod(c, from);
    if (from < 0) return -1;
    for (k = 1; k < c->nparts; k++) {   // the next pod after `from` (wrapping) with a free seat
        to = (from + k) % c->nparts;
        if ((int)c->parts[to].seated < seats_of(&c->parts[to])) {
            c->parts[from].seated--;
            c->parts[to].seated++;
            return to;
        }
    }
    return -1;
}
