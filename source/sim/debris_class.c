// debris_class.c - see debris_class.h (the table of rules lives there).
#include "debris_class.h"
#include "simint.h"

static const char *const k_text[DC_COUNT] = {
    "NOT A CRAFT", "ANOTHER PLAYER'S", "FLOWN NOW", "MARKED KEEP", "ASTRONAUT", "SPLITTING", "CREW ABOARD",
    "DOCKED", "LANDED ON PAD",
    "WRECK", "DEBRIS", "FRAGMENT", "NO POD", "EMPTY",
    "UNSURE", "INTACT SHIP",
};

const char *debris_why_text(DebrisWhy why) {
    return (unsigned)why < (unsigned)DC_COUNT ? k_text[why] : "?";
}

int debris_is_junk(DebrisWhy why) { return why >= DC_DEL_WRECK && why <= DC_DEL_EMPTY; }

static int docked(const Craft *c) {
    int i;
    if (c->ships[0].name[0]) return 1;
    for (i = 0; i < c->nparts && i < CRAFT_MAX_PARTS; i++)   // a bad count is judged UNSURE below; never read past parts[]
        if (part_alive(&c->parts[i]) && (c->parts[i].dockWith || c->parts[i].ship)) return 1;
    return 0;
}

static int has_command(const Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++)
        if (part_alive(&c->parts[i]) && part_is_cmd(&c->parts[i])) return 1;
    return 0;
}

static int has_gear(const Craft *c) {
    int i;
    for (i = 0; i < c->nparts && i < CRAFT_MAX_PARTS; i++) {
        PartKind k;
        if (!part_alive(&c->parts[i])) continue;
        k = g_parts[c->parts[i].def].kind;
        if (k == PK_LEGS || k == PK_WHEEL) return 1;
    }
    return 0;
}

// One tree: exactly one live root, every live part's parent a live part, every chain ends at the root.
static int one_tree(const Craft *c) {
    int i, roots = 0;
    for (i = 0; i < c->nparts; i++) {
        int k, steps = 0;
        if (!part_alive(&c->parts[i])) continue;
        k = c->parts[i].parent;
        if (k < 0) { roots++; continue; }
        for (; k >= 0; k = c->parts[k].parent) {
            if (k >= c->nparts || !part_alive(&c->parts[k]) || ++steps > c->nparts) return 0;
        }
    }
    return roots == 1;
}

DebrisWhy debris_classify(const Craft *c, const DebrisCtx *x) {
    if (!c || !c->alive) return DC_NOT_A_CRAFT;
    if (c->remote) return DC_KEEP_REMOTE;
    if (x && x->active) return DC_KEEP_ACTIVE;
    if (craft_kept(c)) return DC_KEEP_MARKED;
    if (c->kind == CRAFT_ASTRONAUT) return DC_KEEP_EVA;
    if (c->needSplit) return DC_KEEP_PENDING;
    if (c->crew > 0) return DC_KEEP_CREW;
    if (docked(c)) return DC_KEEP_DOCKED;
    if (x && x->onPad && (c->grounded || c->parked) && !c->destroyedFlag && has_gear(c)) return DC_KEEP_PAD;
    if (c->nparts <= 0 || c->nparts > CRAFT_MAX_PARTS) return c->nparts <= 0 ? DC_DEL_EMPTY : DC_KEEP_ODD;
    if (c->destroyedFlag) return DC_DEL_WRECK;
    if (c->kind == CRAFT_DEBRIS) return c->nparts < DEBRIS_FRAGMENT_PARTS ? DC_DEL_FRAGMENT : DC_DEL_FLAGGED;
    if (!has_command(c)) return DC_DEL_NO_POD;
    return one_tree(c) ? DC_KEEP_INTACT : DC_KEEP_ODD;
}

DebrisWhy debris_classify_slot(const World *w, int i, int onPad) {
    DebrisCtx x;
    if (i < 0 || i >= WORLD_MAX_CRAFTS) return DC_NOT_A_CRAFT;
    x.active = i == w->active;
    x.onPad = onPad;
    return debris_classify(&w->crafts[i], &x);
}
