// nb_craft.c - blueprints, placing a craft for a test, finding a craft by name, launching on my pad.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "netbot.h"
#include "sim/blueprint.h"
#include "sim/remote.h"
#include "sim/terrain.h"

// Same as the game's flight tests: Canopy / pod / shield / 2 stages, autostaged.
static void bp_rocket(Craft *bp) {
    int pod, sh, d1, t1, e1, d2, t2;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    sh = blueprint_attach(bp, P_HEATSHIELD_2, pod, ATT_BOTTOM, 0.0f, 0);
    d1 = blueprint_attach(bp, P_DECOUPLER_2, sh, ATT_BOTTOM, 0.0f, 0);
    t1 = blueprint_attach(bp, P_TANK_2x4, d1, ATT_BOTTOM, 0.0f, 0);
    e1 = blueprint_attach(bp, P_ENG_LUMEN, t1, ATT_BOTTOM, 0.0f, 0);
    d2 = blueprint_attach(bp, P_DECOUPLER_2, e1, ATT_BOTTOM, 0.0f, 0);
    t2 = blueprint_attach(bp, P_TANK_2x8, d2, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_HERON, t2, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_FIN, t2, ATT_SIDE_R, -3.0f, 1);
    blueprint_autostage(bp);
}

// Docking tug: pod, port on the nose, tank, mono tank, engine, RCS, RTG (the docking autopilot flies it).
static void bp_tug(Craft *bp, int big) {
    int pod, t, m, e;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, big ? P_POD3 : P_POD1);
    blueprint_attach(bp, P_DOCK_1, pod, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, P_TANK_1x2, pod, ATT_BOTTOM, 0.0f, 0);
    m = blueprint_attach(bp, P_MONO_1, t, ATT_BOTTOM, 0.0f, 0);
    e = blueprint_attach(bp, P_ENG_WREN, m, ATT_BOTTOM, 0.0f, 0);
    (void)e;
    blueprint_attach(bp, P_RCS_QUAD, t, ATT_SIDE_R, 0.0f, 1);
    blueprint_attach(bp, P_RTG, m, ATT_SIDE_L, 0.0f, 0);
    blueprint_autostage(bp);
}

static void bp_probe(Craft *bp) {   // small: pod, tank, engine
    int pod, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    t = blueprint_attach(bp, P_TANK_1x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

int nb_blueprint(const char *name, Craft *bp) {
    if (!strcmp(name, "rocket")) bp_rocket(bp);
    else if (!strcmp(name, "tugA") || !strcmp(name, "dockA")) bp_tug(bp, 0);
    else if (!strcmp(name, "tugB") || !strcmp(name, "dockB")) bp_tug(bp, 1);
    else if (!strcmp(name, "probe")) bp_probe(bp);
    else return -1;
    return 0;
}

void nb_place(World *w, int ci, int body, double ang, double alt, int aboveTerrain, double vr, double vt) {
    Craft *c = &w->crafts[ci];
    Vec2d e = v2d(cos(ang), sin(ang)), t = v2d(-sin(ang), cos(ang));
    double R = g_bodies[body].radius + alt;
    if (aboveTerrain) R += terrain_height(body, ang);
    c->soi = body;
    c->pos = v2d_add(body_pos(body, w->time), v2d_scale(e, R));
    c->vel = v2d_add(body_vel(body, w->time), v2d_add(v2d_scale(e, vr), v2d_scale(t, vt)));
    c->rot = ang - SKY_PI * 0.5;
    c->angv = 0.0;
    c->grounded = 0;
    c->parked = 0;
    c->onRails = 0;
    c->restFrames = 0;
}

void nb_steer(Craft *c, double target) {
    double err = wrap_angle(target - c->rot);
    double u = 4.0 * err - 2.5 * c->angv;
    c->rotInput = (float)(u > 1.0 ? 1.0 : (u < -1.0 ? -1.0 : u));
}

// (an underscore in the script stands for a space in the name)
int nb_find_name(const World *w, const char *name, int remoteOk) {
    char nm[40], *u;
    int i;
    snprintf(nm, sizeof nm, "%s", name);
    while ((u = strchr(nm, '_')) != NULL) *u = ' ';
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (c->alive && !strncmp(c->name, nm, sizeof c->name - 1) && (remoteOk || !c->remote)) return i;
    }
    return -1;
}

int nb_spawn(Bot *b, const char *bpName, const char *name) {
    static Craft bp, c;
    int i;
    if (nb_blueprint(bpName, &bp) != 0) return -1;
    if (!netsync_ready(b->ns)) return -2;
#ifdef NB_PAD_API
    {   NetStatus st;
        netsync_status(b->ns, &st);
        blueprint_spawn(&bp, &c, b->w->time, 0, st.pad);
    }
#else
    blueprint_spawn(&bp, &c, b->w->time, 0);
#endif
    strncpy(c.name, name, sizeof c.name - 1);
    c.name[sizeof c.name - 1] = 0;
    i = netsync_launch(b->ns, &c);
    return i >= 0 ? 0 : -3;
}
