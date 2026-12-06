// nb_script.c - the bot's script: one command per line, run in order; the "wait" commands hold the
// script (the world keeps stepping). See README.md for the list.
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "netbot.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/resources.h"

int nb_script_load(Bot *b, const char *path) {
    FILE *f = fopen(path, "r");
    char buf[300];
    if (!f) { fprintf(stderr, "netbot: cannot read script %s\n", path); return -1; }
    while (fgets(buf, sizeof buf, f) && b->nline < NB_MAX_LINES) {
        char *h = strchr(buf, '#');
        size_t n;
        if (h) *h = 0;
        n = strlen(buf);
        while (n && isspace((unsigned char)buf[n - 1])) buf[--n] = 0;
        if (!n) continue;
        b->line[b->nline++] = strdup(buf);
    }
    fclose(f);
    return 0;
}

static Craft *me(Bot *b) {
    Craft *c;
    if (b->w->active < 0 || b->w->active >= WORLD_MAX_CRAFTS) return NULL;
    c = &b->w->crafts[b->w->active];
    return c->alive && !c->remote ? c : NULL;
}

static void hold_wait(Bot *b, int kind, double timeoutS, const char *name) {
    b->wait = kind;
    b->waitStart = nb_wall(b);
    b->waitUntil = nb_wall(b) + timeoutS;
    strncpy(b->waitName, name ? name : "", sizeof b->waitName - 1);
    b->waitName[sizeof b->waitName - 1] = 0;
}

static int has_arg(int n, int i) { return i < n; }

// ram <name> <speed> <dist> [up|track]: put my craft dist metres from the other craft, flying at it
static void do_ram(Bot *b, char **a, int n) {
    Craft *c = me(b), *t;
    int ti, up_mode;
    double speed, dist, vl;
    Vec2d tr, trv, up, d;
    if (n < 4 || !c) { nb_say(b, "ram: needs a craft of mine and: ram <name> <speed> <dist> [up|track]"); return; }
    ti = nb_find_name(b->w, a[1], 1);
    if (ti < 0 || !b->w->crafts[ti].remote) { nb_say(b, "ram: no remote craft named %s", a[1]); return; }
    t = &b->w->crafts[ti];
    speed = atof(a[2]);
    dist = atof(a[3]);
    tr = v2d_sub(t->pos, body_pos(t->soi, b->w->time));
    trv = v2d_sub(t->vel, body_vel(t->soi, b->w->time));
    up = v2d_norm(tr);
    up_mode = has_arg(n, 4) ? !strcmp(a[4], "up") : t->grounded || t->parked;
    vl = v2d_len(trv);
    d = (up_mode || vl < 1.0) ? up : v2d_scale(trv, 1.0 / vl);
    c->soi = t->soi;
    c->pos = v2d_add(t->pos, v2d_scale(d, dist));
    c->vel = v2d_sub(t->vel, v2d_scale(d, speed));
    c->rot = atan2(d.x, -d.y);      // nose points opposite to d: toward the target
    c->angv = 0.0;
    c->grounded = c->parked = c->onRails = 0;
    c->restFrames = 0;
    c->sas = 0;
    nb_say(b, "ram %s speed=%.1f dist=%.1f along=%s", a[1], speed, dist, up_mode ? "up" : "track");
}

// orbit <alt> [angDeg]; suborb <alt> <speedFrac> [angDeg]
static void do_orbit(Bot *b, char **a, int n, int sub) {
    Craft *c = me(b);
    double alt, ang, vc;
    int ai = sub ? 3 : 2;
    if (!c || n < 2) { nb_say(b, "orbit: needs a craft of mine and a height"); return; }
    alt = atof(a[1]);
    ang = (has_arg(n, ai) ? atof(a[ai]) : 45.0 * b->w->net.player) * SKY_PI / 180.0;
    vc = sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + alt));
    if (sub && has_arg(n, 2)) vc *= atof(a[2]);
    nb_place(b->w, b->w->active, BODY_EARTH, ang, alt, 0, 0.0, vc);
    c->throttle = 0.0f;
    b->ascent = b->holdOn = b->pitchOn = 0;
    nb_say(b, "%s alt=%.0f ang=%.1f v=%.1f", sub ? "suborb" : "orbit", alt, ang * 180.0 / SKY_PI, vc);
}

static void do_undock(Bot *b) {
    Craft *c = me(b);
    int host = netsync_riding(b->ns);
    if (host >= 0) {
        const Craft *h = &b->w->crafts[host];
        int i, port = 0;
        for (i = 0; i < h->nparts; i++) if (h->parts[i].dockWith) { port = i; break; }
        nb_say(b, "undock request (riding uid %d port %d): %d", h->uid, port, netsync_request_undock(b->ns, (uint32_t)h->uid, (uint16_t)port));
    } else if (c) {
        nb_say(b, "undock: %d", world_undock(b->w, b->w->active, -1));
    } else nb_say(b, "undock: nothing to undock");
}

// point <name> [dx dy]: "look here" on that craft, or on a fixed spot dx, dy metres from it
static void do_point(Bot *b, char **a, int n) {
    int i = nb_find_name(b->w, a[1], 1);
    NetMark m;
    if (i < 0) { nb_say(b, "point: no craft %s", a[1]); return; }
    netsync_mark_at(b->w, n > 3 ? -1 : i, n > 3 ? v2d_add(b->w->crafts[i].pos, v2d(atof(a[2]), atof(a[3]))) : b->w->crafts[i].pos, &m);
    nb_say(b, "point %s: %d", a[1], netsync_mark(b->ns, &m));
}

static void do_leave(Bot *b);   // netbot.c owns the socket

static void run_line(Bot *b, char *text) {
    char *a[10], *s = text;
    int n = 0;
    Craft *c = me(b);
    while (n < 10) {
        while (*s && isspace((unsigned char)*s)) s++;
        if (!*s) break;
        a[n++] = s;
        while (*s && !isspace((unsigned char)*s)) s++;
        if (*s) *s++ = 0;
    }
    if (!n) return;
    if (!strcmp(a[0], "waitjoin")) hold_wait(b, NB_W_JOIN, has_arg(n, 1) ? atof(a[1]) : 30.0, NULL);
    else if (!strcmp(a[0], "wait") && n > 1) hold_wait(b, NB_W_TIME, atof(a[1]), NULL);
    else if (!strcmp(a[0], "waitworld") && n > 1) { hold_wait(b, NB_W_WORLD, 1e9, NULL); b->waitUntil = b->w->time + atof(a[1]); }
    else if (!strcmp(a[0], "waitcraft") && n > 1) hold_wait(b, NB_W_CRAFT, has_arg(n, 2) ? atof(a[2]) : 120.0, a[1]);
    else if (!strcmp(a[0], "waitgone") && n > 1) hold_wait(b, NB_W_NAMEGONE, has_arg(n, 2) ? atof(a[2]) : 120.0, a[1]);
    else if (!strcmp(a[0], "waitasc")) hold_wait(b, NB_W_ASCENT, has_arg(n, 1) ? atof(a[1]) : 600.0, NULL);
    else if (!strcmp(a[0], "waitdock")) hold_wait(b, NB_W_DOCK, has_arg(n, 1) ? atof(a[1]) : 1800.0, NULL);
    else if (!strcmp(a[0], "idle")) hold_wait(b, NB_W_FOREVER, 1e12, NULL);
    else if (!strcmp(a[0], "spawn") && n > 2) {
        int r = nb_spawn(b, a[1], a[2]);
        nb_say(b, "spawn %s %s: %s", a[1], a[2], r == 0 ? "ok" : r == -1 ? "unknown blueprint" : r == -2 ? "not joined yet" : "no slot");
        if (r) b->exitCode = 5;
    } else if (!strcmp(a[0], "fly") && n > 1) {
        int i = nb_find_name(b->w, a[1], 0);
        nb_say(b, "fly %s: %s", a[1], i >= 0 && netsync_fly(b->ns, i) ? "ok" : "no such craft of mine");
    } else if (!strcmp(a[0], "throttle") && n > 1 && c) { c->throttle = (float)atof(a[1]); b->ascent = 0; }
    else if (!strcmp(a[0], "stage") && c) { if (!netsync_engines_locked(b->ns)) world_stage(b->w); }
    else if (!strcmp(a[0], "sas") && n > 1 && c) {
        static const char *nm[] = { "hold", "prograde", "retro", "in", "out", "up" };
        int k;
        b->holdOn = b->pitchOn = b->ascent = 0;
        if (!strcmp(a[1], "off")) c->sas = 0;
        else for (k = 0; k < 6; k++) if (!strcmp(a[1], nm[k])) { c->sas = 1; c->sasMode = k; }
    } else if (!strcmp(a[0], "heading") && n > 1) { b->holdOn = 1; b->pitchOn = 0; b->ascent = 0; b->holdAng = atof(a[1]) * SKY_PI / 180.0; }
    else if (!strcmp(a[0], "pitch") && n > 1) { b->pitchOn = 1; b->holdOn = 0; b->ascent = 0; b->pitchDeg = atof(a[1]); }
    else if (!strcmp(a[0], "free")) b->holdOn = b->pitchOn = b->ascent = 0;
    else if (!strcmp(a[0], "ascend") && n > 1) nb_ascend_start(b, atof(a[1]));
    else if (!strcmp(a[0], "orbit")) do_orbit(b, a, n, 0);
    else if (!strcmp(a[0], "suborb")) do_orbit(b, a, n, 1);
    else if (!strcmp(a[0], "warp") && n > 1) netsync_want_warp(b->ns, (uint8_t)atoi(a[1]));
    else if (!strcmp(a[0], "ram")) do_ram(b, a, n);
    else if (!strcmp(a[0], "dock") && n > 1) {
        int i = nb_find_name(b->w, a[1], 1);
        if (i < 0 || !c) nb_say(b, "dock: no craft %s or nothing of mine flying", a[1]);
        else if (ap_start_dock(&b->ap, b->w, i)) { b->apOn = 1; b->ascent = b->holdOn = b->pitchOn = 0; nb_say(b, "dock %s: autopilot started", a[1]); }
        else nb_say(b, "dock %s refused: %s", a[1], b->ap.why);
    } else if (!strcmp(a[0], "undock")) do_undock(b);
    else if (!strcmp(a[0], "eva")) { int i = world_eva(b->w); nb_say(b, "eva: %d", i); if (i >= 0) netsync_fly(b->ns, i); }
    else if (!strcmp(a[0], "flag")) nb_say(b, "flag: %d", world_plant_flag(b->w));
    else if (!strcmp(a[0], "say") && n > 1) nb_say(b, "say: %d", netsync_say(b->ns, atoi(a[1])));
    else if (!strcmp(a[0], "race") && n > 2) nb_say(b, "race: %d", netsync_race_op(b->ns, atoi(a[1]), atoi(a[2])));
    else if (!strcmp(a[0], "hand")) nb_say(b, "hand: %d", netsync_hand_over(b->ns));
    else if (!strcmp(a[0], "point") && n > 1) do_point(b, a, n);
    else if (!strcmp(a[0], "leave")) do_leave(b);
    else if (!strcmp(a[0], "rejoin")) b->rejoin = 1;
    else if (!strcmp(a[0], "print")) { b->logNext = 0.0; nb_log_state(b); b->nsLogMs = b->now - 2000u; nb_log_status(b); }
    else if (!strcmp(a[0], "mark") && n > 1) nb_say(b, "MARK %s", a[1]);
    else if (!strcmp(a[0], "setlog") && n > 1) b->logHz = atoi(a[1]) > 0 ? atoi(a[1]) : 1;
    else if (!strcmp(a[0], "mut") && n > 2) { b->mutOut = atoi(a[1]); b->mutIn = atoi(a[2]); }
    else if (!strcmp(a[0], "junk") && n > 1) b->junkPerSec = atoi(a[1]);
    else if (!strcmp(a[0], "exit")) { b->quit = 1; if (n > 1) b->exitCode = atoi(a[1]); }
    else if (!strcmp(a[0], "crash")) abort();
    else nb_say(b, "unknown or unusable command: %s (%d args)", a[0], n - 1);
}

static void do_leave(Bot *b) { b->leave = 1; }

static int wait_done(Bot *b) {
    World *w = b->w;
    double now = nb_wall(b);
    int timedOut = now >= b->waitUntil;
    switch (b->wait) {
    case NB_W_TIME: return timedOut;
    case NB_W_WORLD: return w->time >= b->waitUntil;
    case NB_W_FOREVER: return 0;
    case NB_W_JOIN:
        if (netsync_ready(b->ns)) { nb_say(b, "joined after %.1f s", now - b->waitStart); return 1; }
        break;
    case NB_W_CRAFT:
        if (nb_find_name(w, b->waitName, 1) >= 0) { nb_say(b, "saw %s after %.1f s", b->waitName, now - b->waitStart); return 1; }
        break;
    case NB_W_NAMEGONE:
        if (nb_find_name(w, b->waitName, 1) < 0) return 1;
        break;
    case NB_W_ASCENT:
        if (nb_ascend_done(b)) { nb_say(b, "ascent ended (phase %d)", b->ascent); return 1; }
        break;
    case NB_W_DOCK:
        if (!b->apOn) return 1;
        break;
    }
    if (timedOut) { nb_say(b, "TIMEOUT waiting (kind %d %s)", b->wait, b->waitName); b->exitCode = 4; return 1; }
    return 0;
}

void nb_script_step(Bot *b) {
    int guard = 0;
    if (b->wait && !wait_done(b)) return;
    b->wait = 0;
    while (b->pc < b->nline && !b->wait && !b->quit && !b->leave && !b->rejoin && guard++ < 50) {
        char copy[300];
        strncpy(copy, b->line[b->pc++], sizeof copy - 1);
        copy[sizeof copy - 1] = 0;
        run_line(b, copy);
    }
}
