// flightlog.c - records per craft and the list of them (see flightlog.h).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "flightlog.h"

// Biggest believable value of each kind: junk in a file never becomes a record.
#define FLOG_CAP 1e15

static double ground_dist(const World *w, const Craft *c) {
    const FlightRec *r = &c->rec;
    const Body *b;
    Vec2d from, rel;
    if (r->body < 0 || r->body >= BODY_COUNT) return 0.0;
    b = &g_bodies[r->body];
    rel = v2d_sub(c->pos, body_pos(r->body, w->time));
    if (c->soi == r->body) {   // same body: along its ground
        double d = fabs(wrap_angle(atan2(rel.y, rel.x) - r->ang));
        return d * b->radius;
    }
    from = v2d(cos(r->ang) * b->radius, sin(r->ang) * b->radius);   // another body: straight line
    return v2d_len(v2d_sub(rel, from));
}

static void grow(double *v, double x) {
    if (isfinite(x) && x > *v) *v = x;
}

void flightrec_step(World *w) {
    Vec2d ep = body_pos(BODY_EARTH, w->time);
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *c = &w->crafts[i];
        FlightRec *r = &c->rec;
        int rest, up;
        if (!c->alive || c->remote || c->kind != CRAFT_ROCKET || c->soi < 0 || c->soi >= BODY_COUNT) continue;
        if (c->teleported) continue;   // moved by the debug menu: its records stay as they were
        if (!r->by) r->by = w->net.player;
        rest = c->parked || (c->grounded && c->restFrames >= FLIGHTREC_REST);
        // really up: a bounce of a ship standing on the ground is no flight
        up = c->onRails || (!rest && !c->grounded && (double)c->altitude > (double)c->halfExtent + 2.0);
        if (!r->flying && !up) {   // down: the launch place is where it stands
            if (!r->flown && (rest || c->grounded)) {
                Vec2d rel = v2d_sub(c->pos, body_pos(c->soi, w->time));
                r->body = c->soi;
                r->ang = atan2(rel.y, rel.x);
            }
            continue;
        }
        if (!r->flying) {   // lift off, or a craft from an old save found already flying
            if (!r->flown && r->body == 0 && r->ang == 0.0) {   // never seen on the ground
                r->body = -1;                            // nobody knows where it was launched
            }
            r->flown = 1;
            r->flying = 1;
            r->t0 = w->time;
        }
        grow(&r->topAlt, v2d_len(v2d_sub(c->pos, ep)) - g_bodies[BODY_EARTH].radius);
        grow(&r->topSpeed, v2d_len(v2d_sub(c->vel, body_vel(c->soi, w->time))));
        grow(&r->longest, w->time - r->t0);
        if (rest) {
            r->flying = 0;
            grow(&r->farLand, ground_dist(w, c));
        }
    }
}

double flightrec_air_time(const World *w, const Craft *c) {
    return c->rec.flying ? w->time - c->rec.t0 : 0.0;
}

static void set_name(char *dst, const char *src) {
    int i;
    for (i = 0; i < 15 && src[i]; i++) dst[i] = src[i] < ' ' || src[i] > '~' ? '_' : src[i];
    dst[i] = 0;
    if (!i) strcpy(dst, "CRAFT");
}

int flog_add(FlightLog *L, const char *name, const double v[FLOG_KINDS]) {
    FlogRow row;
    char nm[16];
    int i, k, at = -1, grew = 0;
    set_name(nm, name);
    for (i = 0; i < L->n && at < 0; i++)
        if (strcmp(L->row[i].name, nm) == 0) at = i;
    if (at >= 0) row = L->row[at];
    else { memset(&row, 0, sizeof row); strcpy(row.name, nm); grew = 1; }
    for (k = 0; k < FLOG_KINDS; k++) {
        double x = v[k];
        if (!isfinite(x) || x <= 0.0 || x > FLOG_CAP) continue;
        if (x > row.v[k]) { row.v[k] = x; grew = 1; }
        if (x > L->best[k].v[k]) {
            strcpy(L->best[k].name, nm);
            L->best[k].v[k] = x;
            grew = 1;
        }
    }
    if (!grew) return 0;
    if (at < 0) {
        if (L->n < FLOG_MAX) L->n++;
        at = L->n - 1;   // a full list drops its last row: the one flown longest ago
    }
    memmove(&L->row[1], &L->row[0], (size_t)at * sizeof L->row[0]);
    L->row[0] = row;
    return 1;
}

int flog_from_world(FlightLog *L, const World *w) {
    int i, any = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        double v[FLOG_KINDS];
        if (!c->alive || c->remote || c->kind != CRAFT_ROCKET || !c->rec.flown) continue;
        if (c->rec.by && c->rec.by != w->net.player) continue;   // looked after for somebody who is away
        v[FLOG_ALT] = c->rec.topAlt;
        v[FLOG_SPEED] = c->rec.topSpeed;
        v[FLOG_TIME] = c->rec.longest;
        v[FLOG_LAND] = c->rec.farLand;
        any |= flog_add(L, c->name, v);
    }
    return any;
}

// One line: "R|B<kind> v0 v1 v2 v3 name". Rows are written oldest first, so reading them back
// with flog_add gives the same order.
static int put(char *out, size_t cap, size_t *n, const char *tag, const FlogRow *r) {
    int k = snprintf(out + *n, cap - *n, "%s %.3f %.3f %.3f %.3f %s\n", tag, r->v[0], r->v[1], r->v[2], r->v[3], r->name);
    if (k < 0 || (size_t)k >= cap - *n) return 0;
    *n += (size_t)k;
    return 1;
}

size_t flog_write(const FlightLog *L, char *out, size_t cap) {
    size_t n = 0;
    int i;
    if (cap < 16) return 0;
    n = (size_t)snprintf(out, cap, "SKYLOG 1\n");
    for (i = L->n - 1; i >= 0; i--)
        if (!put(out, cap, &n, "R", &L->row[i])) return 0;
    for (i = 0; i < FLOG_KINDS; i++)
        if (L->best[i].v[i] > 0.0 && !put(out, cap, &n, "B", &L->best[i])) return 0;
    return n;
}

int flog_read(FlightLog *L, const char *text, size_t len) {
    size_t i = 0;
    int rows = 0, head = 0;
    memset(L, 0, sizeof *L);
    while (i < len) {
        char line[128], tag, *p;
        double v[FLOG_KINDS];
        size_t k = 0;
        int f, ok = 1;
        while (i < len && text[i] != '\n') {
            if (k < sizeof line - 1 && text[i] != '\r') line[k++] = text[i];
            i++;
        }
        i++;
        line[k] = 0;
        if (!head) {   // not this game's list: read nothing
            if (strcmp(line, "SKYLOG 1") != 0) return 0;
            head = 1;
            continue;
        }
        tag = line[0];
        if ((tag != 'R' && tag != 'B') || line[1] != ' ') continue;
        p = line + 2;
        for (f = 0; f < FLOG_KINDS && ok; f++) {
            char *end;
            v[f] = strtod(p, &end);
            ok = end != p && *end == ' ';
            p = end + (ok ? 1 : 0);
        }
        if (!ok || !*p) continue;
        if (tag == 'R') { flog_add(L, p, v); rows++; }
        else for (f = 0; f < FLOG_KINDS; f++)   // best of all: its row may be gone from the list
            if (isfinite(v[f]) && v[f] > L->best[f].v[f] && v[f] <= FLOG_CAP) {
                set_name(L->best[f].name, p);
                L->best[f].v[f] = v[f];
            }
    }
    return rows;
}

void flog_text(char *buf, int n, int k, double v) {
    if (n <= 0) return;
    if (!(v > 0.0)) { snprintf(buf, (size_t)n, "-"); return; }
    if (k == FLOG_SPEED) {
        if (v < 10000.0) snprintf(buf, (size_t)n, "%.0f M/S", v);
        else snprintf(buf, (size_t)n, "%.1f KM/S", v / 1000.0);
    } else if (k == FLOG_TIME) {
        double s = floor(v);
        if (s >= 86400.0 * 1000.0) snprintf(buf, (size_t)n, "%.0fD", s / 86400.0);
        else if (s >= 86400.0) snprintf(buf, (size_t)n, "%dD %02dH", (int)(s / 86400.0), (int)(fmod(s, 86400.0) / 3600.0));
        else if (s >= 3600.0) snprintf(buf, (size_t)n, "%dH %02dM", (int)(s / 3600.0), (int)(fmod(s, 3600.0) / 60.0));
        else snprintf(buf, (size_t)n, "%dM %02dS", (int)(s / 60.0), (int)fmod(s, 60.0));
    } else {
        if (v < 1000.0) snprintf(buf, (size_t)n, "%.0f M", v);
        else if (v < 1e6) snprintf(buf, (size_t)n, "%.1f KM", v / 1000.0);
        else if (v < 1e9) snprintf(buf, (size_t)n, "%.0f KM", v / 1000.0);
        else snprintf(buf, (size_t)n, "%.2f M KM", v / 1e9);
    }
}
