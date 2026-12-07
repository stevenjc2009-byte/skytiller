// blueprint_io.c - blueprint text save/load and spawning on the Earth launch pad.
// File format (text):
//   SKYTILLER_CRAFT 2
//   name <name without spaces>
//   parts <n>
//   <sprite> <parent> <attach> <flip> <attOff> <stage> <sizeW> <sizeH> <emptyFrac>   (one line per part)
// Version 3 is written only for a design in several pieces (a gap was left in the builder): two more
// columns, <x> <y>, say where each piece's root is. A whole design is still written as version 2.
// Version 4 is written only for a painted design: version 3's columns and one more, <paint> (paint.h).
// Version 5 is written only when a part is flipped upside down (part_flip.h): the same columns as 4; an
// older file's stack flips were left-right mirrors and are cleared on load.
// Not versioned (decided 2026-12-07, auqr): a tank hung on the side of a tank is still written as version 2 (and QR
// format 2). Release 0.3.1 loads and flies it (nothing in it is a new field, only a combination its builder could not
// make), so a bump would only make files that load fine refuse there. A newer feature that adds a field gets its own
// version above, as paint and flip did.
// Version 1 (before 2026-12-02) has no size / fill columns, and its fairing parts carried their own
// shell: loading one adds two shell halves fitted to the payload on each fairing (fairing_upgrade).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "blueprint.h"
#include "bodies.h"
#include "terrain.h"
#include "collide.h"
#include "simint.h"
#include "fairing.h"
#include "blueprint_join.h"
#include "wheel.h"
#include "paint.h"
#include "part_flip.h"

#define PLANE_SINK 0.0033   // m: how far a parked plane rests into the ground; it starts there (ASK-A13)

int blueprint_text_ver(const Craft *bp) {
    return craft_has_vflip(bp) ? 5 : craft_painted(bp) ? 4 : bpj_pieces(bp, NULL) > 1 ? 3 : 2;
}

int blueprint_part_line(char *buf, size_t cap, const Part *p, int ver) {
    int n = snprintf(buf, cap, "%s %d %d %d %.4f %d %.3f %.3f %.3f", g_parts[p->def].sprite, p->parent,
                     p->attach, p->flip, (double)p->attOff, p->stage, (double)p->sizeW,
                     (double)p->sizeH, (double)p->emptyFrac);
    if (ver >= 3 && n >= 0 && (size_t)n < cap)
        n += snprintf(buf + n, cap - (size_t)n, " %.4f %.4f", (double)p->x, (double)p->y);
    if (ver >= 4 && n >= 0 && (size_t)n < cap)
        n += snprintf(buf + n, cap - (size_t)n, " %d", p->paint);
    if (n >= 0 && (size_t)n < cap) n += snprintf(buf + n, cap - (size_t)n, "\n");
    return n;
}

// Written to <path>.tmp first and renamed over the old file, so a crash or a full card
// mid-write never leaves a cut-off design (the 3DS cannot rename over a file: remove first).
int blueprint_save(const Craft *bp, const char *path) {
    char tmp[128];
    FILE *f;
    int i, bad, ver = blueprint_text_ver(bp);
    char name[sizeof bp->name], line[160];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    f = fopen(tmp, "w");
    if (!f) return -1;
    memcpy(name, bp->name, sizeof name);
    name[sizeof name - 1] = 0;
    for (i = 0; name[i]; i++)
        if (name[i] == ' ' || name[i] == '\n' || name[i] == '\t') name[i] = '_';
    fprintf(f, "SKYTILLER_CRAFT %d\nname %s\nparts %d\n", ver, name[0] ? name : "ROCKET", bp->nparts);
    for (i = 0; i < bp->nparts; i++) {
        blueprint_part_line(line, sizeof line, &bp->parts[i], ver);
        fputs(line, f);
    }
    bad = ferror(f);
    if (fclose(f) != 0 || bad) { remove(tmp); return -1; }
    remove(path);
    return rename(tmp, path) == 0 ? 0 : -1;
}

// A saved size: 0 (catalogue) or a sane number of metres.
static int size_ok(float v) { return isfinite(v) && v >= 0.0f && v <= 20.0f; }

static int def_by_sprite(const char *s) {
    int i;
    for (i = 0; i < P_COUNT; i++)
        if (part_buildable(i) && strcmp(g_parts[i].sprite, s) == 0) return i;
    return -1;
}

// Parses one open file (and closes it): 0, or -1 with bp cleared.
static int load_stream(Craft *bp, FILE *f) {
    char tag[32], sprite[32], name[64];
    int ver = 0, n = 0, i;
    blueprint_clear(bp);
    if (fscanf(f, "%31s %d", tag, &ver) != 2 || strcmp(tag, "SKYTILLER_CRAFT") != 0 ||
        ver < 1 || ver > 5 || fscanf(f, " name %63s", name) != 1 || fscanf(f, " parts %d", &n) != 1 ||
        n < 0 || n > CRAFT_MAX_PARTS) {
        fclose(f);
        blueprint_clear(bp);
        return -1;
    }
    strncpy(bp->name, name, sizeof bp->name - 1);
    bp->name[sizeof bp->name - 1] = 0;
    for (i = 0; i < n; i++) {
        int parent, attach, flip, stage, def, paint = 0;
        float off, sw = 0.0f, sh = 0.0f, ef = 0.0f, rx = 0.0f, ry = 0.0f;
        Part *p = &bp->parts[i];
        if (fscanf(f, "%31s %d %d %d %f %d", sprite, &parent, &attach, &flip, &off, &stage) != 6 ||
            (ver >= 2 && (fscanf(f, "%f %f %f", &sw, &sh, &ef) != 3 || !size_ok(sw) || !size_ok(sh) ||
                          !isfinite(ef) || ef < 0.0f || ef > 1.0f)) ||
            (ver >= 3 && (fscanf(f, "%f %f", &rx, &ry) != 2 || !isfinite(rx) || !isfinite(ry) ||
                          fabsf(rx) > 200.0f || fabsf(ry) > 200.0f)) ||
            (ver >= 4 && (fscanf(f, "%d", &paint) != 1 || paint < 0 || !paint_ok((unsigned)paint))) ||
            (def = def_by_sprite(sprite)) < 0 || parent >= i || (i > 0 && parent < 0 && ver < 3) ||
            attach < ATT_ROOT || attach > ATT_SIDE_R || stage < -1 || stage >= CRAFT_MAX_PARTS ||
            !isfinite(off) || fabsf(off) > 64.0f) {   // side offset: a few metres at most
            fclose(f);
            blueprint_clear(bp);
            return -1;
        }
        memset(p, 0, sizeof *p);
        p->def = (uint8_t)def;
        p->parent = (int8_t)(i == 0 || parent < 0 ? -1 : parent);   // a root has no parent
        p->attach = (uint8_t)(p->parent < 0 ? ATT_ROOT : attach);
        p->x = rx;   // only a root keeps these: the layout places the rest
        p->y = ry;
        p->flip = (uint8_t)(flip != 0);
        if (flip_legacy_clear(FLIPSRC_TEXT, ver)) flip_clear_part(p);   // before text v5 a stack flip was a left-right mirror
        p->attOff = off;
        p->stage = (int8_t)stage;
        p->paint = (uint8_t)paint;
        if (sw > 0.0f || sh > 0.0f)
            part_set_size(p, sw > 0.0f ? sw : g_parts[def].w, sh > 0.0f ? sh : g_parts[def].h);
        part_set_fill(p, 1.0f - ef);
        p->fuel = part_fill0(p);
        p->temp = SIM_T_SPAWN;
        p->exposed = 1.0f;
    }
    fclose(f);
    bp->nparts = n;
    blueprint_layout(bp);
    if (ver < 2 && fairing_upgrade(bp, 1)) blueprint_layout(bp);
    return 0;
}

// path; if that cannot be opened (a save cut off between remove and rename) path.tmp; and if neither gives a
// design that loads, path.bak, the copy the atomic save (save_io.c write_atomic) keeps of the file before the
// last save. So a main file that is cut off or damaged costs one save, not the design.
int blueprint_load(Craft *bp, const char *path) {
    char alt[128];
    FILE *f = fopen(path, "r");
    if (f && load_stream(bp, f) == 0) return 0;
    if (!f) {
        snprintf(alt, sizeof alt, "%s.tmp", path);
        f = fopen(alt, "r");
        if (f && load_stream(bp, f) == 0) return 0;
    }
    if (snprintf(alt, sizeof alt, "%s.bak", path) < (int)sizeof alt && (f = fopen(alt, "r")) != NULL)
        return load_stream(bp, f);
    blueprint_clear(bp);
    return -1;
}

void blueprint_spawn(const Craft *bp, Craft *out, double t, int uid, int pad) {
    int i, nlow = 0;
    float minx, miny, maxx, maxy;
    double ang = terrain_pad_angle(pad), ground, lift, turn;
    Vec2d up;
    *out = *bp;
    blueprint_layout(out);
    out->alive = 1;
    out->kind = CRAFT_ROCKET;
    out->uid = uid;
    out->crew = 0;
    for (i = 0; i < out->nparts; i++) {
        Part *p = &out->parts[i];
        p->fuel = part_fill0(p);   // the builder's size and fill slider
        p->temp = SIM_T_SPAWN;
        p->state = 0;
        p->anim = 0.0f;
        p->exposed = 1.0f;
        p->heatFlux = 0.0f;
        if (g_parts[p->def].kind != PK_FAIRING) p->aux = 0.0f;
        p->inv = 0;        // docking state (GAME-3) never comes from a design
        p->dockWith = 0;
        p->seated = 0;
        out->crew += g_parts[p->def].crew;
    }
    out->throttle = 0.0f;
    out->sas = 1;
    out->rotInput = 0.0f;
    out->nextStage = 0;
    out->evaFuel = 0.0f;
    out->evaWalkDir = 0;
    out->maxG = 0.0f;
    out->destroyedFlag = 0;
    out->onRails = 0;
    out->parked = 0;
    out->needSplit = 0;
    out->restFrames = 100000; // already at rest: no EV_LANDED on the pad
    out->thrustNow = 0.0f;
    out->soi = BODY_EARTH;
    out->rot = 0.0;
    out->angv = 0.0;
    out->com = v2f(0.0f, 0.0f);
    out->pos = v2d(0.0, 0.0);
    craft_recompute(out);
    craft_bounds(out, &minx, &miny, &maxx, &maxy);
    for (i = 0; i < out->nparts; i++) {
        float cx, cy, w, h;
        part_rect(&out->parts[i], &cx, &cy, &w, &h);
        if (cy - h * 0.5f < miny + 0.001f) nlow += 2;
    }
    if (nlow < 1) nlow = 1;
    turn = wheel_spawn_turn(out);
    if (turn != 0.0) miny = out->com.y - (float)wheel_spawn_depth(out);   // a plane on its wheels
    ground = g_bodies[BODY_EARTH].radius + terrain_height(BODY_EARTH, ang);
    lift = (double)(out->com.y - miny) - (turn != 0.0 ? PLANE_SINK : collide_rest_sink(nlow));
    up = v2d(cos(ang), sin(ang));
    out->pos = v2d_add(body_pos(BODY_EARTH, t), v2d_scale(up, ground + lift));
    out->vel = body_vel(BODY_EARTH, t);
    out->rot = ang - SKY_PI * 0.5 + turn;
    out->grounded = 1;
    out->altitude = 0.0f;
}
