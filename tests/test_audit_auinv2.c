// test_audit_auinv2.c - Part.inv audit, part 2: separations in the turned half of a docked craft
// (abort, spent escape booster, legacy fairing halves). See test_audit_auinv.h.
#include "test_audit_auinv.h"
#include "sim/terrain.h"

// ---------------------------------------------------------------- separation: abort, spent booster, legacy fairing
static double apart(const Craft *a, const Craft *b) {   // closing speed < 0, separating > 0
    Vec2d d = v2d_norm(v2d_sub(a->pos, b->pos));
    return v2d_dot(v2d_sub(a->vel, b->vel), d);
}

TEST(auinv_abort_kicks_the_pod_away_when_turned) {
    int turned;
    for (turned = 0; turned < 2; turned++) {
        static World w;
        Craft c;
        int ci, pc, k, other = -1;
        mk(&c, P_POD1);
        add(&c, P_DECOUPLER_1, 0.0f, -0.8f, 0);
        add(&c, P_TANK_1x2, 0.0f, -1.6f, 0);
        c.parts[1].parent = 0;
        c.parts[1].attach = ATT_BOTTOM;
        c.parts[2].parent = 1;
        c.parts[2].attach = ATT_BOTTOM;
        c.parts[1].stage = 0;
        craft_recompute(&c);
        if (turned) rot180(&c);
        ci = put(&w, &c);
        w.crafts[ci].pos = v2d_add(body_pos(BODY_EARTH, 0.0), v2d(0.0, g_bodies[BODY_EARTH].radius + 4e5));
        w.crafts[ci].vel = body_vel(BODY_EARTH, 0.0);
        CHECK(abort_why(&w.crafts[ci]) == NULL);
        pc = abort_fire(&w, ci);
        CHECK(pc >= 0);
        if (pc < 0) continue;
        for (k = 0; k < WORLD_MAX_CRAFTS; k++) if (w.crafts[k].alive && k != pc) other = k;
        CHECK(other >= 0);
        if (other >= 0)
            CHECK_MSG(apart(&w.crafts[pc], &w.crafts[other]) > 0.5, "turned %d: pod closing speed %.3f (positive = flying clear of the stack)",
                      turned, apart(&w.crafts[pc], &w.crafts[other]));
    }
}

TEST(auinv_spent_escape_booster_drops_away_when_turned) {
    int turned;
    for (turned = 0; turned < 2; turned++) {
        static World w;
        Craft c;
        int ci, k, srb = -1, pod = -1;
        mk(&c, P_POD1);
        add(&c, P_SRB_S, 0.0f, 1.2f, 0);
        c.parts[1].parent = 0;
        c.parts[1].attach = ATT_TOP;
        c.parts[1].state |= PS_ARMED | PS_FLAMEOUT;
        craft_recompute(&c);
        if (turned) rot180(&c);
        ci = put(&w, &c);
        w.crafts[ci].pos = v2d_add(body_pos(BODY_EARTH, 0.0), v2d(0.0, g_bodies[BODY_EARTH].radius + 4e5));
        w.crafts[ci].vel = body_vel(BODY_EARTH, 0.0);
        abort_drop_spent(&w, w.active);
        for (k = 0; k < WORLD_MAX_CRAFTS; k++) {
            if (!w.crafts[k].alive) continue;
            if (g_parts[w.crafts[k].parts[0].def].kind == PK_SRB) srb = k;
            if (g_parts[w.crafts[k].parts[0].def].kind == PK_POD) pod = k;
        }
        CHECK(srb >= 0 && pod >= 0 && srb != pod);
        if (srb >= 0 && pod >= 0 && srb != pod)
            CHECK_MSG(apart(&w.crafts[srb], &w.crafts[pod]) > 0.5, "turned %d: booster separating speed %.3f (axial part must point away from the pod)",
                      turned, apart(&w.crafts[srb], &w.crafts[pod]));
    }
}

TEST(auinv_legacy_fairing_halves_leave_on_the_payload_side_when_turned) {
    int turned;
    for (turned = 0; turned < 2; turned++) {
        static World w;
        Craft c;
        int ci, k, n = 0;
        double ly = 0.0;
        Vec2d fp;
        mk(&c, P_TANK_2x2);
        add(&c, P_FAIRING_2, 0.0f, 1.0f, 0);
        c.parts[1].parent = 0;
        c.parts[1].attach = ATT_TOP;
        c.parts[1].stage = 0;
        c.parts[1].aux = 1.5f;
        craft_recompute(&c);
        if (turned) rot180(&c);
        ci = put(&w, &c);
        w.crafts[ci].pos = v2d_add(body_pos(BODY_EARTH, 0.0), v2d(0.0, g_bodies[BODY_EARTH].radius + 4e5));
        w.crafts[ci].vel = body_vel(BODY_EARTH, 0.0);
        w.crafts[ci].nextStage = 0;
        fp = craft_local_to_world(&w.crafts[ci], v2f(w.crafts[ci].parts[1].x, w.crafts[ci].parts[1].y));
        staging_fire(&w, ci);
        for (k = 0; k < WORLD_MAX_CRAFTS; k++) {
            Vec2d d;
            if (!w.crafts[k].alive || k == ci) continue;
            d = v2d_sub(w.crafts[k].pos, fp);
            ly += d.y;   // craft is at rot 0: world y = craft y
            n++;
        }
        CHECK(n == 2);
        // the payload sits above the disc when upright (halves go up: ly > 0), below it when turned
        if (turned) CHECK_MSG(ly < 0.0, "turned fairing halves start %.2f m (sum) above the disc; the payload is below", ly);
        else CHECK(ly > 0.0);
    }
}
