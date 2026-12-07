// fairing.c - fairings: a flat disc (PK_FAIRING) + two sized shell halves. Since 2026-12-07 the halves
// are derived from the stack above the disc (fairing_autofit); the old hand-placed halves are legacy.
// See fairing.h.
#include <math.h>
#include <string.h>
#include "fairing.h"
#include "blueprint.h"
#include "simint.h"

static int is_base(const Craft *c, int i) {
    return i >= 0 && i < c->nparts && g_parts[c->parts[i].def].kind == PK_FAIRING &&
           !(c->parts[i].state & PS_HALF);
}

// Half of base `base` on side `attach` that is still on it, -1 if none (skip: ignore that part).
static int half_on(const Craft *c, int base, int attach, int skip) {
    int j;
    for (j = 0; j < c->nparts; j++) {
        const Part *p = &c->parts[j];
        if (j != skip && p->parent == base && p->attach == attach && part_alive(p) &&
            g_parts[p->def].kind == PK_SHELL && !(p->state & PS_HALF))
            return j;
    }
    return -1;
}

float fairing_fit_height(const Craft *c, int base) {
    const Part *F = &c->parts[base];
    float topF = F->y + part_h(F) * 0.5f, top = topF, nose = part_w(F) * 0.5f;
    int cur = sim_top_neighbour(c, base), guard = 0;
    while (cur >= 0 && guard++ < CRAFT_MAX_PARTS) {
        const Part *p = &c->parts[cur];
        float ctop = p->y + part_h(p) * 0.5f;
        if (part_w(p) > part_w(F) + 0.01f || ctop - topF + nose > FAIRING_MAX_H) break;
        top = ctop;
        cur = sim_top_neighbour(c, cur);
    }
    return top > topF + 0.01f ? (top - topF) + nose : 0.0f;
}

int fairing_shell_slot(const Craft *c, int base, int attach, float *x, float *y, int *flip) {
    const Part *B;
    float h;
    if (!is_base(c, base) || (attach != ATT_SIDE_L && attach != ATT_SIDE_R)) return 0;
    B = &c->parts[base];
    if ((B->state & PS_ACTIVE) || half_on(c, base, attach, -1) >= 0) return 0;
    h = fairing_fit_height(c, base);
    if (h <= 0.0f) h = 2.0f;                  // nothing on the base yet: as fairing_shell_new
    else if (h < SHELL_H_MIN) h = SHELL_H_MIN;
    *flip = attach == ATT_SIDE_L;
    *x = B->x + (attach == ATT_SIDE_R ? 0.25f : -0.25f) * part_w(B);
    *y = B->y + part_h(B) * 0.5f + h * 0.5f;
    return 1;
}

void fairing_shell_pos(const Craft *c, Part *s) {
    const Part *B;
    if (s->parent < 0 || s->parent >= c->nparts) return;
    B = &c->parts[s->parent];
    s->flip = s->attach == ATT_SIDE_L;
    s->x = B->x + (s->attach == ATT_SIDE_R ? 0.5f : -0.5f) * part_w(s);
    s->y = B->y + part_h(B) * 0.5f + part_h(s) * 0.5f;
}

int fairing_twin(const Craft *c, int shell) {
    const Part *s = &c->parts[shell];
    if (g_parts[s->def].kind != PK_SHELL || s->parent < 0) return -1;
    return half_on(c, s->parent, s->attach == ATT_SIDE_L ? ATT_SIDE_R : ATT_SIDE_L, shell);
}

void fairing_shell_new(Craft *c, int shell) {
    Part *s = &c->parts[shell];
    int t = fairing_twin(c, shell);
    if (t >= 0) {
        part_set_size(s, part_w(&c->parts[t]), part_h(&c->parts[t]));
    } else if (is_base(c, s->parent)) {
        float h = fairing_fit_height(c, s->parent);
        part_set_size(s, part_w(&c->parts[s->parent]) * 0.5f, h > 0.0f ? h : 2.0f);
    }
    fairing_shell_pos(c, s);
}

void fairing_size_shell(Craft *c, int shell, float fullW, float h) {
    Part *s = &c->parts[shell];
    float bw;
    int t;
    if (g_parts[s->def].kind != PK_SHELL || !is_base(c, s->parent)) return;
    bw = part_w(&c->parts[s->parent]);
    fullW = clampf(fullW, bw, bw * FAIRING_WIDE);
    part_set_size(s, fullW * 0.5f, h);
    fairing_shell_pos(c, s);
    t = fairing_twin(c, shell);
    if (t >= 0) {
        part_set_size(&c->parts[t], part_w(s), part_h(s));
        fairing_shell_pos(c, &c->parts[t]);
    }
}

// A part counts as inside when its whole rectangle lies in the box the two halves enclose
// (the narrower / shorter half sets the box).
void fairing_shield(Craft *c) {
    int i, j;
    for (i = 0; i < c->nparts; i++) {
        const Part *B = &c->parts[i];
        int l, r;
        float hw, x0, x1, y0, y1;
        if (!is_base(c, i) || !part_alive(B) || (B->state & PS_ACTIVE)) continue;
        l = half_on(c, i, ATT_SIDE_L, -1);
        r = half_on(c, i, ATT_SIDE_R, -1);
        if (l < 0 || r < 0) continue;
        hw = fminf(part_w(&c->parts[l]), part_w(&c->parts[r]));
        x0 = B->x - hw - 0.01f;
        x1 = B->x + hw + 0.01f;
        if (B->inv) {   // turned half of a docked craft: the payload lies below the base
            y1 = B->y - part_h(B) * 0.5f + 0.01f;
            y0 = y1 - fminf(part_h(&c->parts[l]), part_h(&c->parts[r])) - 0.02f;
        } else {
            y0 = B->y + part_h(B) * 0.5f - 0.01f;
            y1 = y0 + fminf(part_h(&c->parts[l]), part_h(&c->parts[r])) + 0.02f;
        }
        for (j = 0; j < c->nparts; j++) {
            Part *p = &c->parts[j];
            float cx, cy, w, h;
            if (j == i || j == l || j == r || !part_alive(p)) continue;
            part_rect(p, &cx, &cy, &w, &h);
            if (cx - w * 0.5f >= x0 && cx + w * 0.5f <= x1 && cy - h * 0.5f >= y0 && cy + h * 0.5f <= y1)
                p->state |= PS_SHIELDED;
        }
    }
}

// One half on side `side` (0 = left, 1 = right) of base `base`, at the end of the part list.
static void add_half(Craft *c, int base, int side, float h, int stage) {
    Part *s = &c->parts[c->nparts];
    memset(s, 0, sizeof *s);
    s->def = P_FAIRING_SHELL;
    s->parent = (int8_t)base;
    s->attach = side ? ATT_SIDE_R : ATT_SIDE_L;
    s->stage = (int8_t)stage;
    s->temp = c->parts[base].temp > 0.0f ? c->parts[base].temp : SIM_T_SPAWN;
    s->exposed = 1.0f;
    part_set_size(s, part_w(&c->parts[base]) * 0.5f, h);
    c->nparts++;
    fairing_shell_pos(c, s);
}

int fairing_add_shells(Craft *c, int base, float h, int stage) {
    if (!is_base(c, base) || c->nparts + 2 > CRAFT_MAX_PARTS || h < 0.01f) return 0;
    add_half(c, base, 0, h, stage);
    add_half(c, base, 1, h, stage);
    return 1;
}

// What the shell on disc `base` has to cover: the stack above it, up to FAIRING_MAX_H and while the
// parts are at most FAIRING_WIDE x the disc wide (a much wider part is the next stage, not payload).
// Returns the shell height (stack + the nose, which stands half a shell width above the top), 0 when
// nothing is on the disc; *fullW = the widest part met, never less than the disc.
float fairing_fit(const Craft *c, int base, float *fullW) {
    const Part *F = &c->parts[base];
    float bw = part_w(F), widest = bw, wmax = bw * FAIRING_WIDE;
    float topF = F->y + part_h(F) * 0.5f, top = topF;
    int cur = sim_top_neighbour(c, base), guard = 0, j;
    char walked[CRAFT_MAX_PARTS];
    memset(walked, 0, sizeof walked);
    while (cur >= 0 && guard++ < CRAFT_MAX_PARTS) {
        const Part *p = &c->parts[cur];
        float ctop = p->y + part_h(p) * 0.5f;
        if (g_parts[p->def].kind == PK_FAIRING || part_w(p) > wmax + 0.01f ||
            ctop - topF + bw * 0.5f > FAIRING_MAX_H)
            break;
        if (part_w(p) > widest) widest = part_w(p);
        walked[cur] = 1;
        top = ctop;
        cur = sim_top_neighbour(c, cur);
    }
    for (j = 0; j < c->nparts; j++) {   // side parts on the wrapped stack (panels, lamps, antennas) widen it too
        const Part *p = &c->parts[j];
        float ext;
        if (walked[j] || !part_alive(p) || p->parent < 0 || !walked[p->parent] || g_parts[p->def].kind == PK_SHELL ||
            p->y < topF)
            continue;
        ext = 2.0f * (fabsf(p->x - F->x) + part_w(p) * 0.5f);
        if (ext > widest) widest = ext;
    }
    if (widest > wmax) widest = wmax;   // the shell never grows past 1.6 x the disc; parts beyond it poke out
    if (fullW) *fullW = widest;
    return top > topF + 0.01f ? (top - topF) + widest * 0.5f : 0.0f;
}

int fairing_autofit(Craft *c) {
    int i, changed = 0, n = c->nparts;
    for (i = 0; i < n; i++) {
        float fw, h, wl, hl, wr, hr;
        int l, r, s;
        if (!is_base(c, i) || !part_alive(&c->parts[i]) || (c->parts[i].state & PS_ACTIVE)) continue;
        h = fairing_fit(c, i, &fw);
        if (h <= 0.0f) {   // nothing above the disc: no shell (a disc on TOP of the payload is a plain ring)
            l = half_on(c, i, ATT_SIDE_L, -1);   // payload removed: the halves around nothing go too
            r = half_on(c, i, ATT_SIDE_R, -1);
            if (l < r) { s = l; l = r; r = s; }   // higher index first: removing shifts what follows
            if (l >= 0) { blueprint_remove(c, l, 0); changed++; }
            if (r >= 0) { blueprint_remove(c, r, 0); changed++; }
            n = c->nparts;
            continue;
        }
        if (h < SHELL_H_MIN) h = SHELL_H_MIN;
        l = half_on(c, i, ATT_SIDE_L, -1);
        r = half_on(c, i, ATT_SIDE_R, -1);
        if ((l < 0 || r < 0) && c->nparts + (l < 0) + (r < 0) > CRAFT_MAX_PARTS) continue;   // no room
        s = l >= 0 ? c->parts[l].stage : r >= 0 ? c->parts[r].stage : -1;
        if (l < 0) { add_half(c, i, 0, h, s); l = c->nparts - 1; changed++; }
        if (r < 0) { add_half(c, i, 1, h, s); r = c->nparts - 1; changed++; }
        wl = part_w(&c->parts[l]);
        hl = part_h(&c->parts[l]);
        wr = part_w(&c->parts[r]);
        hr = part_h(&c->parts[r]);
        fairing_size_shell(c, l, fw, h);   // sets the twin too, after the clamps: no endless refits
        if (fabsf(part_w(&c->parts[l]) - wl) > 1e-3f || fabsf(part_h(&c->parts[l]) - hl) > 1e-3f ||
            fabsf(part_w(&c->parts[r]) - wr) > 1e-3f || fabsf(part_h(&c->parts[r]) - hr) > 1e-3f)
            changed++;
    }
    return changed;
}

int fairing_upgrade(Craft *c, int fit) {
    int i, n = c->nparts, changed = 0;
    for (i = 0; i < n && i < CRAFT_MAX_PARTS; i++) {
        Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        float h;
        if (d->kind != PK_FAIRING || !part_alive(p)) continue;
        if (p->state & PS_HALF) {   // a flying half from an old save: now a shell part of its own
            h = p->aux > 0.1f ? p->aux : d->w;
            p->def = P_FAIRING_SHELL;
            p->sizeW = p->sizeH = 0.0f;
            part_set_size(p, d->w * 0.5f, h);
            p->aux = 0.0f;
            p->stage = -1;
            changed++;
            continue;
        }
        if (p->state & PS_ACTIVE) continue;   // shell already gone: a plain base
        h = p->aux;
        if (fit && h <= 0.0f) h = fairing_fit_height(c, i);
        if (h > 0.01f && fairing_add_shells(c, i, h, p->stage)) {
            c->parts[i].aux = 0.0f;
            c->parts[i].stage = -1;   // the base no longer fires: its halves do
            changed++;
        } else if (h <= 0.01f && p->stage >= 0) {
            p->stage = -1;
            changed++;
        }
    }
    return changed;
}
