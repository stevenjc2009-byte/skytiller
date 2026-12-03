// world_stop.c - when must rails warp end for a craft (shared by rails_tick and multiplayer).
#include "world_int.h"
#include "bodies.h"
#include "heat.h"

_Static_assert(BODY_COUNT <= WARP_WHY_SOI_EXIT - WARP_WHY_ENCOUNTER, "warp reason codes overlap");

double world_next_stop(const Craft *a, double t, double span, int *why) {
    double tEv, dropTo = -1.0;
    int child;
    *why = WARP_WHY_ATMOSPHERE;
    tEv = orbit_time_to_radius(&a->orbit, t, world_safe_radius(a->soi), 0);
    if (tEv >= 0.0 && tEv < t + span) dropTo = tEv;
    if (a->soi == BODY_SUN && v2d_len(v2d_sub(a->pos, body_pos(BODY_SUN, t))) > heat_sun_warn_radius() * 1.001) {
        double te = orbit_time_to_radius(&a->orbit, t, heat_sun_warn_radius() * 1.001, 0);   // once, inbound
        if (te >= 0.0 && te < t + span && (dropTo < 0.0 || te < dropTo)) {
            dropTo = te + 1.0;
            *why = WARP_WHY_SUN;
        }
    }
    if (a->soi != BODY_SUN) {
        double te = orbit_time_to_radius(&a->orbit, t, g_bodies[a->soi].soi, 1);
        if (te >= 0.0 && te < t + span && (dropTo < 0.0 || te < dropTo)) {
            dropTo = te + 0.01;
            *why = WARP_WHY_SOI_EXIT + a->soi;
        }
    }
    if (orbit_find_encounter(&a->orbit, t, t + span, &child, &tEv) && tEv < t + span &&
        (dropTo < 0.0 || tEv < dropTo)) {
        dropTo = tEv + 0.01;
        *why = WARP_WHY_ENCOUNTER + child;
    }
    return dropTo;
}
