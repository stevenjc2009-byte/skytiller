// nethud_logic.c - the other player's HUD line and the race notices, see nethud_logic.h.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "nethud_logic.h"
#include "flight_fmt.h"
#include "../sim/bodies.h"
#include "../sim/orbit.h"

// ---------- HUD line ----------

static NhRow *add(NhLine *o, uint8_t lc, const char *l, uint8_t rc, const char *r) {
    NhRow *w;
    if (o->n >= NH_ROWS) return NULL;
    w = &o->row[o->n++];
    snprintf(w->l, sizeof w->l, "%s", l);
    snprintf(w->r, sizeof w->r, "%s", r);
    w->lc = lc;
    w->rc = rc;
    return w;
}

int nh_line_build(NhLine *o, const NhInfo *in, int full) {
    char b[NH_CHARS], c[NH_CHARS];
    int named = in->otherName && in->otherName[0], warp = in->warpBy && in->warpBy[0];
    o->n = 0;
    if (!named && !in->lost) return 0;
    if (named) {
        if (in->have) {   // a long name gives way to the distance: the row is NH_CELLS letters wide
            char nm[NH_CHARS];
            ffmt_dist(b, (int)sizeof b, in->dist);
            snprintf(nm, sizeof nm, "%.*s", NH_CELLS - 1 - (int)strlen(b), in->otherName);
            add(o, NHC_NAME, nm, NHC_TEXT, b);
        }
        else add(o, NHC_NAME, in->otherName, NHC_DIM, in->connected ? "NO CRAFT" : "OFFLINE");
        if (in->have && !in->connected) o->row[0].rc = NHC_DIM;
        if (in->have && full) {
            ffmt_speed(c, (int)sizeof c, in->rel, 0);
            add(o, NHC_DIM, "REL SPEED", NHC_TEXT, c);
        }
    }
    if (full) {
        if (in->lost) add(o, NHC_BAD, "RECONNECTING...", NHC_BAD, "");
        if (warp) {
            if (6 * (13 + (int)strlen(in->warpBy)) <= 120) {   // one row if it fits the panel (20 letters)
                snprintf(b, sizeof b, "WARP HELD BY %s", in->warpBy);
                add(o, NHC_WARN, b, NHC_WARN, "");
            } else {
                add(o, NHC_WARN, "WARP HELD BY", NHC_WARN, "");
                add(o, NHC_WARN, in->warpBy, NHC_WARN, "");
            }
        }
    } else {   // two rows: the most important thing besides the distance
        if (in->lost) add(o, NHC_BAD, "RECONNECTING...", NHC_BAD, "");
        else if (warp) {
            snprintf(b, sizeof b, "WARP BY %s", in->warpBy);
            add(o, NHC_WARN, b, NHC_WARN, "");
        } else if (in->have && named) {
            ffmt_speed(c, (int)sizeof c, in->rel, 0);
            add(o, NHC_DIM, "REL", NHC_TEXT, c);
        }
        if (o->n > 2) o->n = 2;
    }
    return o->n;
}

// ---------- nearest craft ----------

int nh_nearest_remote(const World *w, Vec2d pos, int owner, double *dist) {
    int i, best = -1;
    double bd = 1e300;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        double d;
        if (!c->alive || !c->remote || (owner && c->remote != owner) || c->kind == CRAFT_DEBRIS) continue;
        d = v2d_len(v2d_sub(c->pos, pos));
        if (d < bd) { bd = d; best = i; }
    }
    if (best >= 0 && dist) *dist = bd;
    return best;
}

// ---------- notices ----------

void nh_notices_reset(NhNotices *n) { memset(n, 0, sizeof *n); }

static NhSeen *find_seen(NhNotices *n, int uid) {
    int i;
    for (i = 0; i < n->n; i++) if (n->s[i].uid == uid) return &n->s[i];
    return NULL;
}

static NhSeen *new_seen(NhNotices *n, int uid) {
    NhSeen *s;
    if (n->n < NH_SEEN_MAX) s = &n->s[n->n++];
    else { s = &n->s[n->next]; n->next = (n->next + 1) % NH_SEEN_MAX; }
    s->uid = uid; s->orb = s->land = 0;
    return s;
}

// Clear of the air (or, airless, 8 km up) with the lowest point of a bound orbit.
static int in_orbit(const World *w, const Craft *c) {
    const Body *b = &g_bodies[c->soi];
    Orbit tmp;
    const Orbit *o = &c->orbit;
    double clear = b->atmoHeight > 0.0 ? b->atmoHeight : 8000.0;
    if (c->grounded || c->parked || c->floating) return 0;
    if (!c->onRails) {
        Vec2d r = v2d_sub(c->pos, body_pos(c->soi, w->time)), v = v2d_sub(c->vel, body_vel(c->soi, w->time));
        if (orbit_from_state(&tmp, c->soi, b->gm, r, v, w->time) != 0) return 0;
        o = &tmp;
    }
    return isfinite(o->ra) && isfinite(o->rp) && o->rp > b->radius + clear;
}

static void upper(char *d, int n, const char *s) {
    int i;
    for (i = 0; i < n - 1 && s[i]; i++) d[i] = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 32) : s[i];
    d[i] = 0;
}

int nh_notices_scan(NhNotices *n, const World *w, const char *const *names, NhNotice *out) {
    int i, k = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        NhSeen *s;
        int first, b = c->soi, orb, land;
        if (!c->alive || !c->remote || c->kind == CRAFT_DEBRIS || b <= BODY_SUN || b >= BODY_COUNT) continue;
        orb = in_orbit(w, c);
        land = (c->grounded || c->parked) && !c->floating && b != BODY_EARTH && g_bodies[b].hasSurface;
        s = find_seen(n, c->uid);
        first = s == NULL;
        if (first) s = new_seen(n, c->uid);
        if (orb && !(s->orb >> b & 1u)) {
            s->orb |= 1u << b;
            if (!first && k < NH_NOTICE_MAX) {
                char nm[16], bn[16];
                upper(nm, (int)sizeof nm, names && names[c->remote] ? names[c->remote] : "");
                upper(bn, (int)sizeof bn, g_bodies[b].name);
                if (b == BODY_EARTH) snprintf(out[k].text, sizeof out[k].text, "%s REACHED ORBIT", nm);
                else snprintf(out[k].text, sizeof out[k].text, "%s REACHED %s ORBIT", nm, bn);
                out[k++].owner = c->remote;
            }
        }
        if (land && !(s->land >> b & 1u)) {
            s->land |= 1u << b;
            if (!first && k < NH_NOTICE_MAX) {
                char nm[16], bn[16];
                upper(nm, (int)sizeof nm, names && names[c->remote] ? names[c->remote] : "");
                upper(bn, (int)sizeof bn, g_bodies[b].name);
                snprintf(out[k].text, sizeof out[k].text, "%s LANDED ON %s%s", nm, b == BODY_MOON ? "THE " : "", bn);
                out[k++].owner = c->remote;
            }
        }
    }
    return k;
}
