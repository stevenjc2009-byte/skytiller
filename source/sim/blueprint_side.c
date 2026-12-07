// blueprint_side.c - where side parts touch: drawn silhouette, half-widths, leg height (split from blueprint.c).
#include <math.h>
#include <string.h>
#include "blueprint.h"
#include "simint.h"
#include "part_profile.h"
#include "part_flip.h"

// The part's drawn silhouette (generated from its sprite by tools/gen_art.py), cached per part.
static const PartProfile *bp_profile(int pdef) {
    static const PartProfile *cache[P_COUNT];
    static uint8_t looked[P_COUNT];
    if (pdef < 0 || pdef >= P_COUNT) return NULL;
    if (!looked[pdef]) {
        cache[pdef] = g_parts[pdef].sprite ? part_profile_find(g_parts[pdef].sprite) : NULL;
        looked[pdef] = 1;
    }
    return cache[pdef];
}

static float taper_hw(const PartDef *d, float off) {
    float top = d->topW > 0.0f ? d->topW : d->w, bot = d->botW > 0.0f ? d->botW : d->w;
    float t = d->h > 0.0f ? (off + d->h * 0.5f) / d->h : 0.5f;
    return 0.5f * (bot + (top - bot) * clampf(t, 0.0f, 1.0f));
}

// Sprite row (from the image top) at part-local height `off`, clamped into the image.
static int prof_row(const PartProfile *pr, const PartDef *d, float off) {
    int r = (int)floorf((d->h * 0.5f - off) * (float)PART_PROFILE_PPM);
    return r < 0 ? 0 : r >= (int)pr->rows ? (int)pr->rows - 1 : r;
}

float blueprint_surface_hw(int pdef, float off) {
    const PartDef *d = &g_parts[pdef];
    const PartProfile *pr = bp_profile(pdef);
    if (!pr) return taper_hw(d, off);
    return (float)pr->hw2[prof_row(pr, d, off)] / (2.0f * (float)PART_PROFILE_PPM);
}

// Widest drawn row a side part of height h centred at `off` lies against: it touches there, clears the rest.
float blueprint_side_hw(int pdef, float off, float h) {
    const PartDef *d = &g_parts[pdef];
    const PartProfile *pr = bp_profile(pdef);
    int r, r0, r1, best = 0;
    if (!pr) {
        float a = taper_hw(d, off - h * 0.5f), b = taper_hw(d, off + h * 0.5f);
        return a > b ? a : b;
    }
    r0 = prof_row(pr, d, off + h * 0.5f - 1e-3f);
    r1 = prof_row(pr, d, off - h * 0.5f + 1e-3f);
    for (r = r0; r <= r1; r++)
        if (pr->hw2[r] > best) best = pr->hw2[r];
    return (float)best / (2.0f * (float)PART_PROFILE_PPM);
}

// Side half-width of the parent part P: a resized tank is a plain cylinder of its own width; a part turned
// upside down (part_flip.h) has its silhouette mirrored about the middle (a flipped adapter = its flare).
float blueprint_part_side_hw(const Part *P, float off, float h) {
    if (P->sizeW > 0.0f || P->sizeH > 0.0f) return part_w(P) * 0.5f;
    return blueprint_side_hw(P->def, part_vflip(P) ? -off : off, h);
}

// A landing leg is one big piece hung from its hinge: slide it up or down until the whole hub is on the
// parent's side, so the leg never hangs off a bar or in mid-air. Other parts: `off` unchanged.
float blueprint_leg_off(int def, const Part *P, float off) {
    const PartDef *d = &g_parts[def];
    float hinge, lim;
    if (d->kind != PK_LEGS) return off;
    hinge = d->h * (0.5f - LEG_HINGE);                      // hinge below the leg's centre
    lim = part_h(P) * 0.5f - LEG_HUB * d->w;
    if (lim < 0.0f) lim = 0.0f;
    return clampf(off - hinge, -lim, lim) + hinge;
}

// Half-width of the parent where a side part touches it (legs: at the hinge hub).
float blueprint_side_hw_for(const Part *P, int def, float off) {
    const PartDef *d = &g_parts[def];
    if (d->kind == PK_LEGS) return blueprint_part_side_hw(P, off - d->h * (0.5f - LEG_HINGE), 2.0f * LEG_HUB * d->w);
    return blueprint_part_side_hw(P, off, d->h);
}

