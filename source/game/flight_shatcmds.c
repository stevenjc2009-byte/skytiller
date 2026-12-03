// flight_shatcmds.c - emulator test commands for broken solar arrays / antennas (AUTOTEST builds
// only), used from scripts as `cmd TEXT`:
//   shatcraft            launch ship A: pod1 with a solar array right, a solar wing left, a dish
//                        on the nose, tank, Wren (then `cmd tp Earth orbit`)
//   shatopen             open every deployable solar part of the active craft (anim = 1)
//   shatram V [LAT]      ship B (pod3 / tank / Wren) 3 m off the right array tip, LAT m up, moving
//                        into it at V m/s relative to A
//   shatstate            log crafts, pieces and the open panels
#ifdef AUTOTEST

#include <stdio.h>
#include <string.h>
#include "flight.h"
#include "game.h"
#include "scene.h"
#include "../platform/autotest.h"
#include "../platform/log.h"
#include "../sim/blueprint.h"
#include "../sim/collide_craft.h"
#include "../sim/debris.h"
#include "../sim/simint.h"

static void ship_a(Craft *bp) {
    int p, t;
    blueprint_clear(bp);
    p = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_SOLAR_ARRAY, p, ATT_SIDE_R, 0.0f, 0);
    blueprint_attach(bp, P_SOLAR_WING, p, ATT_SIDE_L, 0.0f, 0);
    blueprint_attach(bp, P_ANT_DISH, p, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, P_TANK_1x2, p, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
    snprintf(bp->name, sizeof bp->name, "SHAT A");
}

static void shat_craft(void) {
    char msg[48];
    ship_a(&g_game.blueprint);
    snprintf(g_game.bpName, sizeof g_game.bpName, "%s", g_game.blueprint.name);
    if (!blueprint_validate(&g_game.blueprint, msg, (int)sizeof msg) || game_launch(msg, (int)sizeof msg) != 0) {
        log_printf("scmd: shatcraft failed: %s", msg);
        return;
    }
    flight_reset_state();
    if (scene_current() != scene_find("flight")) scene_set_by_name("flight", NULL);
    log_printf("scmd: shatcraft launched parts=%d", g_game.world.crafts[g_game.world.active].nparts);
}

static void shat_open(void) {
    Craft *c;
    int i, n = 0;
    if (!flight_active_ok()) return;
    c = &g_game.world.crafts[g_game.world.active];
    for (i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == PK_SOLAR && g_parts[c->parts[i].def].deployLen > 0.0f) {
            c->parts[i].state |= PS_DEPLOYED;
            c->parts[i].anim = 1.0f;
            n++;
        }
    craft_recompute(c);
    log_printf("scmd: shatopen %d deployables", n);
}

static void shat_ram(double v, double lat) {
    static Craft bp, cb;
    World *w = &g_game.world;
    Craft *a, *b;
    int i, ib, pi = -1, p, t;
    Vec2d tip, ax;
    if (!flight_active_ok()) return;
    a = &w->crafts[w->active];
    for (i = 0; i < a->nparts; i++)
        if (g_parts[a->parts[i].def].deployLen > 0.0f && !a->parts[i].flip && g_parts[a->parts[i].def].kind == PK_SOLAR)
            pi = i;
    if (pi < 0) { log_printf("scmd: shatram: no right panel"); return; }
    blueprint_clear(&bp);
    p = blueprint_place_root(&bp, P_POD3);
    t = blueprint_attach(&bp, P_TANK_1x1, p, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    snprintf(bp.name, sizeof bp.name, "SHAT B");
    blueprint_spawn(&bp, &cb, w->time, 0, 0);
    ib = world_add_craft(w, &cb);
    if (ib < 0) { log_printf("scmd: shatram: no slot"); return; }
    a = &w->crafts[w->active];
    b = &w->crafts[ib];
    b->soi = a->soi;
    b->grounded = 0; b->parked = 0; b->onRails = 0; b->restFrames = 0;
    b->sas = 0;
    ax = v2d_rot(v2d(1.0, 0.0), a->rot);
    tip = craft_local_to_world(a, v2f(a->parts[pi].x + g_parts[a->parts[pi].def].w * 0.5f +
                                      g_parts[a->parts[pi].def].deployLen, a->parts[pi].y + (float)lat));
    b->rot = a->rot;
    b->pos = v2d_add(tip, v2d_scale(ax, 3.0 + 0.6));
    b->vel = v2d_sub(a->vel, v2d_scale(ax, v));
    b->angv = a->angv;
    a->sas = 0;
    log_printf("scmd: shatram craft %d uid %d v %.2f lat %.2f", ib, b->uid, v, lat);
}

static void shat_state(void) {
    World *w = &g_game.world;
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (!c->alive) continue;
        log_printf("scmd: craft %d%s '%s' parts %d mass %.0f vel %.2f,%.2f", i, i == w->active ? "*" : "",
                   c->name, c->nparts, (double)c->mass, c->vel.x - body_vel(c->soi, w->time).x,
                   c->vel.y - body_vel(c->soi, w->time).y);
    }
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        CcBox bx[CC_MAX_BOX];
        float r = 0.0f;
        int n;
        if (!c->alive) continue;
        n = collide_craft_boxes(c, bx, &r);
        log_printf("scmd: craft %d rails %d park %d grd %d split %d kind %d soi %d grp %d/%.1f half %.1f boxes %d r %.1f", i,
                   c->onRails, c->parked, c->grounded, c->needSplit, (int)c->kind, c->soi, c->ncGroup, (double)c->ncTime,
                   (double)c->halfExtent, n, (double)r);
    }
    log_printf("scmd: pieces %d", debris_count(w));
    for (i = 0; i < SHARD_MAX && w->active >= 0; i++) {
        const Shard *d = &w->shards[i];
        Vec2d r;
        if (!d->alive) continue;
        r = v2d_sub(debris_world_pos(d, w->time), w->crafts[w->active].pos);
        log_printf("scmd: piece %d type %d at %.1f,%.1f size %.2fx%.2f vel %.1f,%.1f", i, d->type, r.x, r.y,
                   (double)d->w, (double)d->h, d->vel.x, d->vel.y);
    }
}

static bool shat_cmd(const char *t) {
    double v = 0.0, lat = 0.0;
    if (strcmp(t, "shatcraft") == 0) { shat_craft(); return true; }
    if (strcmp(t, "shatopen") == 0) { shat_open(); return true; }
    if (strcmp(t, "shatstate") == 0) { shat_state(); return true; }
    if (sscanf(t, "shatram %lf %lf", &v, &lat) >= 1) { shat_ram(v, lat); return true; }
    return false;
}

__attribute__((constructor)) static void shat_cmd_hook(void) { autotest_set_cmd_handler(shat_cmd); }

#endif
