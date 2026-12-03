// flight_dockrigcmds.c - emulator test commands for the DOCK autopilot (AUTOTEST builds only):
//   dockrigcraft            launch the TUG: pod1 / 1 m port / tank / mono tank / Wren / RCS quad / RTG
//                           (then `cmd orbit Earth 250000` puts it in orbit); dockrigcraft norcs: no RCS quads
//   dockrigb PHASE ALT [K]  a second craft in a circular Earth orbit ALT km up, PHASE degrees
//                           ahead of the active craft; K 0 = STATION (with a port), 1 = PROBE
//                           (no port), 2 = a craft with a port but no RCS
#ifdef AUTOTEST

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "flight.h"
#include "game.h"
#include "scene.h"
#include "../platform/autotest.h"
#include "../platform/log.h"
#include "../sim/blueprint.h"
#include "../sim/bodies.h"
#include "../sim/res_int.h"
#include "../sim/simint.h"

static void rig_ship(Craft *bp, int port, int rcs, const char *name) {
    int p, t, m, e;
    blueprint_clear(bp);
    p = blueprint_place_root(bp, P_POD1);
    if (port) blueprint_attach(bp, P_DOCK_1, p, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, P_TANK_1x2, p, ATT_BOTTOM, 0.0f, 0);
    m = blueprint_attach(bp, P_MONO_1, t, ATT_BOTTOM, 0.0f, 0);
    e = blueprint_attach(bp, P_ENG_WREN, m, ATT_BOTTOM, 0.0f, 0);
    (void)e;
    if (rcs) blueprint_attach(bp, P_RCS_QUAD, t, ATT_SIDE_R, 0.0f, 1);
    blueprint_attach(bp, P_RTG, t, ATT_SIDE_L, 0.0f, 0);
    blueprint_attach(bp, P_BATT_PACK, m, ATT_SIDE_L, 0.0f, 0);
    blueprint_autostage(bp);
    snprintf(bp->name, sizeof bp->name, "%s", name);
}

static void rig_craft(int rcs) {
    char msg[48];
    rig_ship(&g_game.blueprint, 1, rcs, "TUG");
    snprintf(g_game.bpName, sizeof g_game.bpName, "%s", g_game.blueprint.name);
    if (!blueprint_validate(&g_game.blueprint, msg, (int)sizeof msg) || game_launch(msg, (int)sizeof msg) != 0) {
        log_printf("drcmd: dockrigcraft failed: %s", msg);
        return;
    }
    flight_reset_state();
    if (scene_current() != scene_find("flight")) scene_set_by_name("flight", NULL);
    log_printf("drcmd: dockrigcraft launched parts=%d", g_game.world.crafts[g_game.world.active].nparts);
}

static void rig_b(double phaseDeg, double altKm, int kind) {
    static Craft bp, cb;
    World *w = &g_game.world;
    const Craft *a;
    Craft *b;
    Vec2d ra, e, t;
    double R, ang;
    int ib;
    if (!flight_active_ok()) return;
    a = &w->crafts[w->active];
    rig_ship(&bp, kind != 1, kind != 2, kind == 1 ? "PROBE" : kind == 2 ? "NO RCS" : "STATION");
    blueprint_spawn(&bp, &cb, w->time, 0, 0);
    ib = world_add_craft(w, &cb);
    if (ib < 0) { log_printf("drcmd: dockrigb: no slot"); return; }
    b = &w->crafts[ib];
    ra = v2d_sub(a->pos, body_pos(a->soi, w->time));
    ang = atan2(ra.y, ra.x) + phaseDeg * SKY_PI / 180.0;
    R = g_bodies[a->soi].radius + altKm * 1000.0;
    e = v2d(cos(ang), sin(ang));
    t = v2d(-sin(ang), cos(ang));
    b->soi = a->soi;
    b->pos = v2d_add(body_pos(b->soi, w->time), v2d_scale(e, R));
    b->vel = v2d_add(body_vel(b->soi, w->time), v2d_scale(t, sqrt(g_bodies[b->soi].gm / R)));
    b->rot = ang - SKY_PI * 0.5;
    b->angv = 0.0;
    b->grounded = b->parked = b->onRails = 0;
    b->restFrames = 0;
    log_printf("drcmd: dockrigb craft %d uid %d '%s' phase %.1f alt %.0f km", ib, b->uid, b->name, phaseDeg, altKm);
}

static void rig_dbg(void) {
    World *w = &g_game.world;
    const Craft *a = &w->crafts[w->active];
    double ec = 0.0, cap = 0.0;
    int i;
    res_pool_get(a, PC_EC, &ec, &cap);
    log_printf("drcmd: A ec %.1f/%.1f rot %.3f angv %.4f rcs %d x %.2f y %.2f thr %.2f", ec, cap, a->rot, a->angv,
               a->rcsOn, (double)a->rcsX, (double)a->rcsY, (double)a->throttle);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w->crafts[i].alive && i != w->active && w->crafts[i].kind == CRAFT_ROCKET) {
            const Craft *b = &w->crafts[i];
            log_printf("drcmd: B%d rot %.3f angv %.4f d %.1f %.1f dv %.2f %.2f", i, b->rot, b->angv, b->pos.x - a->pos.x,
                       b->pos.y - a->pos.y, b->vel.x - a->vel.x, b->vel.y - a->vel.y);
        }
}

static bool rig_cmd(const char *t) {
    double ph = 0.0, alt = 250.0;
    int kind = 0;
    if (strcmp(t, "dockrigcraft") == 0) { rig_craft(1); return true; }
    if (strcmp(t, "dockrigcraft norcs") == 0) { rig_craft(0); return true; }
    if (strcmp(t, "dockrigdbg") == 0) { rig_dbg(); return true; }
    if (sscanf(t, "dockrigb %lf %lf %d", &ph, &alt, &kind) >= 2) { rig_b(ph, alt, kind); return true; }
    return false;
}

__attribute__((constructor)) static void rig_cmd_hook(void) { autotest_set_cmd_handler(rig_cmd); }

#endif
