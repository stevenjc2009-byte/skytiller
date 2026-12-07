// part_flip.c - see part_flip.h.
#include "part_flip.h"

static int s_live = FLIP_VERT_LIVE;

// Kinds drawn through the plain part path whose flip is a look only (no front, no thrust / drag / heat face).
static int kind_flips(PartKind k) {
    switch (k) {
    case PK_TANK: case PK_ADAPTER: case PK_MONOTANK: case PK_GASTANK: case PK_ORETANK:
    case PK_BATTERY: case PK_FUELCELL: case PK_CONVERTER:
        return 1;
    default:
        return 0;
    }
}

const char *part_flip_refusal(int def) {
    const PartDef *d;
    if (def < 0 || def >= (int)P_COUNT) return "NOTHING TO FLIP";
    d = &g_parts[def];
    if (d->nodes & NODE_RADIAL) return "SIDE PARTS FLIP BY SIDE";
    if (d->nodes & NODE_SHELL) return "FAIRING HALVES CANNOT FLIP";
    if ((d->nodes & (NODE_TOP | NODE_BOTTOM)) != (NODE_TOP | NODE_BOTTOM)) return "ONLY ONE END: NO FLIP";
    if (!kind_flips(d->kind)) return "THIS PART HAS A FRONT: NO FLIP";
    return NULL;
}

int part_flip_ok(int def) { return part_flip_refusal(def) == NULL; }

int part_vflip(const Part *p) { return p->flip && part_flip_ok(p->def); }

int flip_data_is_old(FlipSrc src, int version) {
    switch (src) {
    case FLIPSRC_TEXT: return version < FLIP_VERT_FIRST_TEXT;
    case FLIPSRC_QR: return version < FLIP_VERT_FIRST_QR;
    case FLIPSRC_WORLD: return version < FLIP_VERT_FIRST_WSFMT;
    }
    return 0;
}

int flip_legacy_clear(FlipSrc src, int version) { return s_live && flip_data_is_old(src, version); }

int flip_clear_part(Part *p) {
    if (!p->flip || p->def >= P_COUNT || (g_parts[p->def].nodes & (NODE_RADIAL | NODE_SHELL))) return 0;
    p->flip = 0;
    return 1;
}

int flip_clear_stack(Craft *c) {
    int i, n = 0;
    for (i = 0; i < c->nparts; i++) n += flip_clear_part(&c->parts[i]);
    return n;
}

int craft_has_vflip(const Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++)
        if (part_vflip(&c->parts[i])) return 1;
    return 0;
}

void flip_set_live(int on) { s_live = on != 0; }
