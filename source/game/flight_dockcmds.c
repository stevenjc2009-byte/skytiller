// flight_dockcmds.c - emulator test commands for docking (GAME-3, AUTOTEST builds only),
// used from scripts as `cmd TEXT`:
//   dockcraft              launch ship A: pod1 / 1 m docking port on the nose / tank 1x2 / Wren
//                          (then `cmd orbit Earth 300000` puts it in orbit)
//   dockhub                the same ship with a second port under the tank in place of the engine
//   dockwait N SECONDS     hold the script until a craft holds N docked pairs (or SECONDS passed)
//   dockspawn GAP V [LAT TURN] [CREW]   ship B (pod3 / port / tank 1x1 / Wren) nose to nose
//                          with the active craft: faces GAP m apart, LAT m to the side, TURN
//                          deg off facing, closing at V m/s, CREW aboard (default 1)
//   undock                 the SYSTEMS tab UNDOCK
//   transfer [N]           the SYSTEMS tab CREW, from crewed pod N (0-based; default the EVA pod)
//   dockstate              log crafts, docked pairs, crew per pod and relative speeds
#ifdef AUTOTEST

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "flight.h"
#include "game.h"
#include "scene.h"
#include "../platform/autotest.h"
#include "../platform/log.h"
#include "../sim/blueprint.h"
#include "../sim/dock.h"
#include "../sim/simint.h"

static void ship(Craft *bp, int pod, int tank, int tail, const char *name) {
    int p, t;
    blueprint_clear(bp);
    p = blueprint_place_root(bp, pod);
    blueprint_attach(bp, P_DOCK_1, p, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, tank, p, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, tail, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
    snprintf(bp->name, sizeof bp->name, "%s", name);
}

static void dock_craft(int tail) {
    char msg[48];
    ship(&g_game.blueprint, P_POD1, P_TANK_1x2, tail, "DOCK A");
    snprintf(g_game.bpName, sizeof g_game.bpName, "%s", g_game.blueprint.name);
    if (!blueprint_validate(&g_game.blueprint, msg, (int)sizeof msg) || game_launch(msg, (int)sizeof msg) != 0) {
        log_printf("dcmd: dockcraft failed: %s", msg);
        return;
    }
    flight_reset_state();
    if (scene_current() != scene_find("flight")) scene_set_by_name("flight", NULL);
    log_printf("dcmd: dockcraft launched parts=%d", g_game.world.crafts[g_game.world.active].nparts);
}

static int find_port(const Craft *c) {
    Vec2f t, n;
    int i;
    for (i = 0; i < c->nparts; i++)
        if (!dock_is_docked(c, i) && dock_face(c, i, &t, &n)) return i;   // the first free port
    return -1;
}

static void dock_spawn(double gap, double v, double lat, double turnDeg, int crew) {
    static Craft bp, cb;
    World *w = &g_game.world;
    Craft *a, *b;
    Vec2f ta, tb, na, nb;
    Vec2d fa, axis, side, fb;
    int ib, pa, pb;
    if (!flight_active_ok()) return;
    ship(&bp, P_POD3, P_TANK_1x1, P_ENG_WREN, "DOCK B");
    blueprint_spawn(&bp, &cb, w->time, 0, 0);
    ib = world_add_craft(w, &cb);
    if (ib < 0) { log_printf("dcmd: dockspawn: no slot"); return; }
    a = &w->crafts[w->active];
    b = &w->crafts[ib];
    pa = find_port(a);
    pb = find_port(b);
    if (pa < 0 || pb < 0 || !dock_face(a, pa, &ta, &na) || !dock_face(b, pb, &tb, &nb)) {
        b->alive = 0;
        log_printf("dcmd: dockspawn: no free port");
        return;
    }
    b->crew = crew < 0 ? 0 : crew > 3 ? 3 : crew;
    crew_sync(b);
    b->soi = a->soi;
    b->grounded = 0; b->parked = 0; b->onRails = 0; b->restFrames = 0;
    b->sas = 1;
    axis = v2d_rot(v2d(0.0, (double)na.y), a->rot);
    side = v2d_perp(axis);
    fa = craft_local_to_world(a, ta);
    fb = v2d_add(fa, v2d_add(v2d_scale(axis, gap), v2d_scale(side, lat)));
    b->rot = a->rot + (na.y * nb.y > 0.0f ? SKY_PI : 0.0) + turnDeg * SKY_PI / 180.0;
    b->pos = v2d_sub(fb, v2d_rot(v2d((double)(tb.x - b->com.x), (double)(tb.y - b->com.y)), b->rot));
    b->vel = v2d_sub(a->vel, v2d_scale(axis, v));
    b->angv = a->angv;
    log_printf("dcmd: dockspawn craft %d uid %d gap %.2f v %.2f lat %.2f turn %.1f crew %d", ib, b->uid, gap, v,
               lat, turnDeg, b->crew);
}

// Log lines are cut at 96 characters: one line for the craft, one for its pods.
static void dock_state(void) {
    World *w = &g_game.world;
    const Craft *a;
    int i, k;
    if (!flight_active_ok()) { log_printf("dcmd: state: no active craft"); return; }
    a = &w->crafts[w->active];
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *c = &w->crafts[i];
        char pods[64] = "";
        int n = 0;
        if (!c->alive || c->kind != CRAFT_ROCKET) continue;
        crew_sync(c);
        for (k = 0; k < c->nparts && n < 50; k++)
            if (part_alive(&c->parts[k]) && g_parts[c->parts[k].def].crew > 0)
                n += snprintf(pods + n, sizeof pods - (size_t)n, " p%d=%d/%d", k, c->parts[k].seated,
                              g_parts[c->parts[k].def].crew);
        log_printf("dcmd: craft %d%s '%s' parts %d mass %.0f pairs %d dist %.2f relv %.3f", i,
                   i == w->active ? "*" : "", c->name, c->nparts, (double)c->mass, dock_pairs(c),
                   v2d_len(v2d_sub(c->pos, a->pos)), v2d_len(v2d_sub(c->vel, a->vel)));
        log_printf("dcmd: craft %d crew %d pods%s", i, c->crew, pods);
        if (i != w->active) {   // the docking limits, measured as dock.c does
            Vec2f ta, na, tb, nb;
            int pa = find_port(a), pb = find_port(c);
            log_printf("dcmd: craft %d rails %d park %d lock %.1f split %d grd %d", i, c->onRails, c->parked,
                       (double)c->dockLock, c->needSplit, c->grounded);
            if (pa >= 0 && pb >= 0 && dock_face(a, pa, &ta, &na) && dock_face(c, pb, &tb, &nb)) {
                Vec2d wa = v2d_rot(v2d(0.0, (double)na.y), a->rot), wb = v2d_rot(v2d(0.0, (double)nb.y), c->rot);
                Vec2d d = v2d_sub(craft_local_to_world(c, tb), craft_local_to_world(a, ta));
                log_printf("dcmd: faces dot %.3f axial %.3f lateral %.3f", v2d_dot(wa, wb), v2d_dot(d, wa),
                           v2d_cross(wa, d));
            }
        }
    }
}

static int s_waitPairs, s_waitFrames;

static bool dock_wait(void) {
    int i, best = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (g_game.world.crafts[i].alive && dock_pairs(&g_game.world.crafts[i]) > best)
            best = dock_pairs(&g_game.world.crafts[i]);
    if (best != s_waitPairs && --s_waitFrames > 0) return true;
    log_printf("dcmd: dockwait done pairs=%d frames left %d", best, s_waitFrames);
    autotest_set_hold(NULL);
    return false;
}

static bool dock_cmd(const char *t) {
    double gap = 0.0, v = 0.0, lat = 0.0, turn = 0.0;
    int crew = 1;
    if (strcmp(t, "dockcraft") == 0) { dock_craft(P_ENG_WREN); return true; }
    if (strcmp(t, "dockhub") == 0) { dock_craft(P_DOCK_1); return true; }
    if (sscanf(t, "dockwait %d %d", &s_waitPairs, &s_waitFrames) == 2) {
        s_waitFrames *= 60;
        autotest_set_hold(dock_wait);
        return true;
    }
    if (strcmp(t, "dockstate") == 0) { dock_state(); return true; }
    if (strcmp(t, "undock") == 0) { flight_act_undock(); dock_state(); return true; }
    if (strncmp(t, "transfer", 8) == 0 && (t[8] == 0 || t[8] == ' ')) {
        if (t[8] == ' ') g_fl.evaPodSel = atoi(t + 9);
        flight_act_transfer();
        dock_state();
        return true;
    }
    if (sscanf(t, "dockspawn %lf %lf %lf %lf %d", &gap, &v, &lat, &turn, &crew) >= 2) {
        dock_spawn(gap, v, lat, turn, crew);
        return true;
    }
    return false;
}

__attribute__((constructor)) static void dock_cmd_hook(void) { autotest_set_cmd_handler(dock_cmd); }

#endif
