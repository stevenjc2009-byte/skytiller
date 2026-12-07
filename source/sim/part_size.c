// part_size.c - per-part size and start fill (2026-12-02): resizable tanks, fairing shell halves
// and the builder's tank fill slider. Part.sizeW / sizeH / emptyFrac are 0 for a catalogue part.
#include <math.h>
#include "craft.h"
#include "simint.h"

float part_w(const Part *p) { return p->sizeW > 0.0f ? p->sizeW : g_parts[p->def].w; }
float part_h(const Part *p) { return p->sizeH > 0.0f ? p->sizeH : g_parts[p->def].h; }

int part_resizable(int def) {
    if (!part_buildable(def)) return 0;
    return g_parts[def].kind == PK_TANK || g_parts[def].kind == PK_SHELL;
}

// A tank's size read from a file, a QR code or another player: the same limits part_set_size keeps
// (2026-12-06: tank length / width / fill stay selectable; the 12-06 removal was reversed).
void part_size_normalise(Part *p) {
    if (p->def >= P_COUNT || g_parts[p->def].kind != PK_TANK) return;   // the loaders call this before they check def
    if (p->sizeW > 0.0f) p->sizeW = clampf(p->sizeW, 0.6f, 3.0f);
    if (p->sizeH > 0.0f) p->sizeH = clampf(p->sizeH, TANK_LEN_MIN, TANK_LEN_MAX);
}

int part_fillable(int def) {
    if (!part_buildable(def)) return 0;
    return g_parts[def].kind == PK_TANK || g_parts[def].kind == PK_MONOTANK;
}

// Volume ratio of a resized tank to its catalogue tank (1 for every other part).
static float vol_scale(const Part *p) {
    const PartDef *d = &g_parts[p->def];
    float w, h;
    if (d->kind != PK_TANK || d->w <= 0.0f || d->h <= 0.0f) return 1.0f;
    w = part_w(p) / d->w;
    h = part_h(p) / d->h;
    return w * w * h;
}

float part_cap(const Part *p) { return part_capacity(p->def) * vol_scale(p); }

float part_dry(const Part *p) {
    const PartDef *d = &g_parts[p->def];
    if (d->kind == PK_SHELL) return FAIRING_SHELL_KG * part_w(p) * part_h(p);
    return d->dryMass * vol_scale(p);
}

float part_fill_frac(const Part *p) {
    float f = 1.0f - p->emptyFrac;
    return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
}

float part_fill0(const Part *p) {
    if (part_content(p->def) == PC_ORE) return 0.0f;
    return part_cap(p) * part_fill_frac(p);
}

void part_set_size(Part *p, float w, float h) {
    const PartDef *d = &g_parts[p->def];
    if (d->kind == PK_TANK) {
        w = clampf(w, 0.6f, 3.0f);
        h = clampf(h, TANK_LEN_MIN, TANK_LEN_MAX);
        // the catalogue size is stored as 0, so an unresized tank saves exactly as before
        p->sizeW = fabsf(w - d->w) < 1e-3f ? 0.0f : w;
        p->sizeH = fabsf(h - d->h) < 1e-3f ? 0.0f : h;
    } else if (d->kind == PK_SHELL) {
        p->sizeW = clampf(w, 0.5f, 2.4f);
        p->sizeH = clampf(h, SHELL_H_MIN, FAIRING_MAX_H);
    }
}

void part_set_fill(Part *p, float fill) {
    if (!part_fillable(p->def)) return;
    p->emptyFrac = 1.0f - clampf(fill, 0.0f, 1.0f);
    if (p->emptyFrac < 1e-4f) p->emptyFrac = 0.0f;
}
