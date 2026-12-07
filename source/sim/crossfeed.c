// crossfeed.c - fuel line links and the donor-first draw order (rules in crossfeed.h).
#include <math.h>
#include <string.h>
#include "crossfeed.h"
#include "simint.h"

int sim_feed_edges(const Craft *c, const int *lab, FeedEdge *e, int max) {
    int i, j, ne = 0;
    for (i = 0; i < c->nparts && ne < max; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        float dir = (p->flip ? -1.0f : 1.0f) * (p->inv ? -1.0f : 1.0f);   // turned half of a docked craft: x is mirrored
        float tip = p->x + dir * d->w * 0.5f, best = FEED_REACH;
        int hit = -1;
        if (d->kind != PK_FUELLINE || !part_alive(p) || lab[i] < 0) continue;
        for (j = 0; j < c->nparts; j++) {
            const Part *q = &c->parts[j];
            const PartDef *qd = &g_parts[q->def];
            float gap;
            if (qd->kind != PK_TANK || !part_alive(q) || lab[j] < 0 || lab[j] == lab[i]) continue;
            if (fabsf(p->y - q->y) > part_h(q) * 0.5f) continue;      // not level with the tank
            gap = (q->x - dir * part_w(q) * 0.5f - tip) * dir;        // tip to the tank's near face
            if (gap >= -0.1f && gap <= best) { best = gap; hit = j; }
        }
        if (hit >= 0) { e[ne].from = lab[i]; e[ne].to = lab[hit]; ne++; }
    }
    return ne;
}

static void feed_visit(const FeedEdge *e, int ne, int g, char *seen, int *out, int *n, int max) {
    int k;
    if (seen[g]) return;
    seen[g] = 1;
    for (k = 0; k < ne; k++)
        if (e[k].to == g) feed_visit(e, ne, e[k].from, seen, out, n, max);
    if (*n < max) out[(*n)++] = g;
}

int sim_feed_sources(const FeedEdge *e, int ne, int group, int *out, int max) {
    char seen[CRAFT_MAX_PARTS];
    int n = 0;
    memset(seen, 0, sizeof seen);
    feed_visit(e, ne, group, seen, out, &n, max);
    return n;
}

// dep[g] for each source g of `group`: how many lines away it is (group itself 0; a donor feeding a
// group at depth d is at d + 1; the longest route counts). Sources at the same depth (two boosters
// feeding one core) are drained together so neither side empties first and the rocket stays balanced.
static void feed_depths(const FeedEdge *e, int ne, int group, const int *src, int m, int *dep) {
    int k, q, pass;
    for (q = 0; q < ne; q++) dep[e[q].from] = dep[e[q].to] = -1;   // a line's far end need not be a source: never read an unset depth
    for (k = 0; k < m; k++) dep[src[k]] = -1;
    dep[group] = 0;
    for (pass = 0; pass < m; pass++) {   // m passes settle any chain; bounded even with a loop
        int ch = 0;
        for (q = 0; q < ne; q++) {
            int f = e[q].from, t = e[q].to;
            if (f == group || dep[t] < 0 || dep[f] >= dep[t] + 1) continue;
            for (k = 0; k < m && src[k] != f; k++) {}
            if (k == m || dep[t] + 1 >= m) continue;
            dep[f] = dep[t] + 1;
            ch = 1;
        }
        if (!ch) break;
    }
    for (k = 0; k < m; k++)   // a loop of lines can leave a source out of every tier: it would count as reachable but never be drawn
        if (dep[src[k]] < 0) dep[src[k]] = m > 1 ? 1 : 0;
}

void sim_feed_allocate(const FeedEdge *e, int ne, int ng, const double *demand, const double *avail,
                       double *take, double *reach) {
    double rem[CRAFT_MAX_PARTS];
    int grp[CRAFT_MAX_PARTS], ns[CRAFT_MAX_PARTS], src[CRAFT_MAX_PARTS], dep[CRAFT_MAX_PARTS];
    int g, i, j, n = 0, k, m, d;
    for (g = 0; g < ng; g++) { rem[g] = avail[g]; take[g] = 0.0; reach[g] = avail[g]; }
    for (g = 0; g < ng; g++) {
        if (demand[g] <= 0.0) continue;
        grp[n] = g;
        ns[n++] = ne ? sim_feed_sources(e, ne, g, src, CRAFT_MAX_PARTS) : 1;
    }
    for (i = 1; i < n; i++) {      // fewest sources first: donors draw before their receivers
        int a = grp[i], b = ns[i];
        for (j = i - 1; j >= 0 && ns[j] > b; j--) { grp[j + 1] = grp[j]; ns[j + 1] = ns[j]; }
        grp[j + 1] = a;
        ns[j + 1] = b;
    }
    for (i = 0; i < n; i++) {
        double need = demand[grp[i]], r = 0.0;
        m = ne ? sim_feed_sources(e, ne, grp[i], src, CRAFT_MAX_PARTS) : 0;
        if (!m) { src[0] = grp[i]; m = 1; }
        for (k = 0; k < m; k++) r += rem[src[k]];
        reach[grp[i]] = r;
        feed_depths(e, ne, grp[i], src, m, dep);
        for (d = m - 1; d >= 0 && need > 0.0; d--) {   // farthest tier first
            double tier = 0.0, use;
            for (k = 0; k < m; k++) if (dep[src[k]] == d) tier += rem[src[k]];
            if (tier <= 0.0) continue;
            use = need < tier ? need : tier;
            for (k = 0; k < m; k++) {   // a tier shares the draw by what each still holds
                double t;
                if (dep[src[k]] != d || rem[src[k]] <= 0.0) continue;
                t = use * rem[src[k]] / tier;
                rem[src[k]] -= t;
                take[src[k]] += t;
            }
            need -= use;
        }
    }
}

void sim_feed_mark(const Craft *c, const int *lab, int *lit) {
    FeedEdge e[FEED_MAX_EDGES];
    int ne = sim_feed_edges(c, lab, e, FEED_MAX_EDGES), g, k, m, src[CRAFT_MAX_PARTS];
    if (!ne) return;
    for (g = 0; g < c->nparts; g++) {
        if (!lit[g]) continue;
        m = sim_feed_sources(e, ne, g, src, CRAFT_MAX_PARTS);
        for (k = 0; k < m; k++)
            if (!lit[src[k]]) lit[src[k]] = 2;      // 2 = lit only through a line
    }
}
