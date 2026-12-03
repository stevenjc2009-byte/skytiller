// world_split.c - turning disconnected pieces of a craft into their own crafts, and
// culling far-away debris.
#include <string.h>
#include "staging.h"
#include "dock.h"
#include "dock_ships.h"
#include "debris.h"
#include "collide_craft.h"
#include "simint.h"

#define CULL_DIST 30000.0

// A piece is a flyable rocket while it holds any command part (pod / probe) or a seat for crew;
// debris only when it has neither.
static CraftKind piece_kind(const Craft *c) {
    int i, astro = 0;
    for (i = 0; i < c->nparts; i++) {
        if (!part_alive(&c->parts[i])) continue;
        if (part_is_cmd(&c->parts[i]) || g_parts[c->parts[i].def].crew > 0) return CRAFT_ROCKET;
        if (g_parts[c->parts[i].def].kind == PK_ASTRONAUT) astro = 1;
    }
    return astro ? CRAFT_ASTRONAUT : CRAFT_DEBRIS;
}

int world_split(World *w, int ci, int *partCraft) {
    static Craft src, piece; // static: Craft is large (keeps the 3DS stack small)
    int lab[CRAFT_MAX_PARTS], roots[CRAFT_MAX_PARTS], made[CRAFT_MAX_PARTS];
    double cm[CRAFT_MAX_PARTS];
    int i, j, n, nroots = 0, mainRoot = -1, podRoot = -1, count = 1, crewLeft, hadCmd, nmade = 0;
    Craft *c = &w->crafts[ci];
    n = c->nparts;
    if (partCraft)
        for (i = 0; i < n; i++) partCraft[i] = -1;
    if (c->remote) { c->needSplit = 0; return 0; }   // its owner splits it
    debris_shatter(w, ci);   // open solar wings / antennas that broke fly off as pieces
    c->needSplit = 1;   // held until the end: world_add_craft never evicts the craft being split
    crew_sync(c);       // crew leave with the piece their pod is on (Part.seated)
    sim_label(c, lab, 0);
    for (i = 0; i < n; i++) {
        if (lab[i] < 0) continue;
        for (j = 0; j < nroots && roots[j] != lab[i]; j++) {}
        if (j == nroots) { roots[nroots] = lab[i]; cm[nroots] = 0.0; nroots++; }
        cm[j] += (double)part_mass(&c->parts[i]);
        if (mainRoot < 0 && part_is_cmd(&c->parts[i])) mainRoot = lab[i];
        if (podRoot < 0 && g_parts[c->parts[i].def].crew > 0 && (c->parts[i].seated || c->crew <= 0))
            podRoot = lab[i];
    }
    if (c->crew > 0 && podRoot >= 0) mainRoot = podRoot;   // control stays with the crew
    if (nroots == 0) {
        c->needSplit = 0;
        c->nparts = 0;
        c->alive = 0;
        return 0;
    }
    if (mainRoot < 0) {
        int best = 0;
        for (j = 1; j < nroots; j++) if (cm[j] > cm[best]) best = j;
        mainRoot = roots[best];
    }
    hadCmd = craft_has_command(c) || c->kind == CRAFT_ROCKET;
    if (nroots > 1) collide_craft_mark(c);   // the pieces pass through each other for a moment
    src = *c;
    crewLeft = src.crew;
    for (j = 0; j < nroots; j++) {
        int map[CRAFT_MAX_PARTS], k = 0, idx;
        if (roots[j] == mainRoot) continue;
        piece = src;
        for (i = 0; i < n; i++) {
            map[i] = -1;
            if (lab[i] != roots[j]) continue;
            map[i] = k;
            piece.parts[k++] = src.parts[i];
        }
        piece.nparts = k;
        for (i = 0; i < k; i++) {
            int p = piece.parts[i].parent;
            int np = (p >= 0 && p < n) ? map[p] : -1;
            if (np < 0) {
                piece.parts[i].parent = -1;
                piece.parts[i].attach = ATT_ROOT;
            } else {
                piece.parts[i].parent = (int8_t)np;
            }
            np = piece.parts[i].dockWith - 1;   // a docked pair inside the piece keeps its link
            piece.parts[i].dockWith = (uint8_t)(np >= 0 && np < n && map[np] >= 0 ? map[np] + 1 : 0);
        }
        piece.kind = piece_kind(&piece);
        piece.needSplit = 0;
        piece.onRails = 0;
        piece.parked = 0;
        piece.restFrames = 0;
        piece.rotInput = 0.0f;
        piece.crew = 0;
        for (i = 0; i < k; i++) piece.crew += piece.parts[i].seated;
        if (piece.kind != CRAFT_ROCKET) {
            piece.throttle = 0.0f;
            piece.sas = 0;
        }
        dock_ships_adopt(&piece);   // the other ship's half takes its own name and records back
        if (piece.kind == CRAFT_DEBRIS) strcpy(piece.name, "DEBRIS");
        craft_recompute(&piece);
        piece.vel = craft_point_vel(&src, piece.com);
        idx = world_add_craft(w, &piece);
        if (idx < 0) {   // nothing could be freed: the piece is lost, but never silently
            world_push_event(w, EV_WORLD_FULL, src.pos, src.vel, 0.0f, w->active, 0);
            continue;
        }
        count++;
        crewLeft -= w->crafts[idx].crew;
        made[nmade++] = idx;
        if (partCraft)
            for (i = 0; i < n; i++) if (map[i] >= 0) partCraft[i] = idx;
    }
    c = &w->crafts[ci];
    c->needSplit = 0;
    for (i = 0; i < n; i++) {
        if (lab[i] != mainRoot) c->parts[i].state |= PS_DESTROYED;
        else if (partCraft) partCraft[i] = ci;
    }
    craft_recompute(c);
    dock_ships_adopt(c);
    {
        Vec2f com = c->com;
        c->vel = craft_point_vel(&src, com);
    }
    c->crew = crewLeft;
    if (crewLeft > craft_seats(c)) {
        int extra = crewLeft - craft_seats(c);
        c->crew = craft_seats(c);
        for (i = 0; i < nmade && extra > 0; i++) { // move the rest to the new pods
            Craft *o = &w->crafts[made[i]];
            int free;
            if (o->kind != CRAFT_ROCKET) continue;
            free = craft_seats(o) - o->crew;
            if (free <= 0) continue;
            if (free > extra) free = extra;
            o->crew += free;
            extra -= free;
        }
        if (extra > 0)   // no seat anywhere: tell the player instead of dropping them silently
            world_push_event(w, EV_CREW_LOST, c->pos, c->vel, 0.0f, ci, extra);
    }
    if (!craft_has_command(c)) {
        if (hadCmd && c->kind == CRAFT_ROCKET) c->destroyedFlag = 1;
        if (c->kind == CRAFT_ROCKET) {
            c->kind = piece_kind(c);
            if (c->kind == CRAFT_DEBRIS) {
                c->throttle = 0.0f;
                if (hadCmd) world_push_event(w, EV_NO_COMMAND, c->pos, c->vel, 0.0f, ci, 0);
            }
        }
    }
    if (c->nparts == 0) c->alive = 0;
    return count;
}

void world_cull(World *w) {
    const Craft *act = (w->active >= 0 && w->active < WORLD_MAX_CRAFTS) ? &w->crafts[w->active]
                                                                         : NULL;
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *c = &w->crafts[i];
        if (!c->alive) continue;
        if (c->nparts <= 0) { c->alive = 0; continue; }
        if (i == w->active || c->remote || c->kind != CRAFT_DEBRIS || c->onRails || !act || !act->alive)
            continue;
        if (v2d_len(v2d_sub(c->pos, act->pos)) > CULL_DIST) c->alive = 0;
    }
}

int world_clear_debris(World *w) {
    int i, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *c = &w->crafts[i];
        if (!c->alive || i == w->active || c->remote || c->kind != CRAFT_DEBRIS || c->needSplit) continue;
        c->alive = 0;
        n++;
    }
    return n;
}
