// fairing.c - SFS-style fairings (2026-12-02): base ring + two sized shell halves. See fairing.h.
#include <math.h>
#include <string.h>
#include "fairing.h"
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
    fullW = clampf(fullW, bw, bw * 1.6f);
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
        y0 = B->y + part_h(B) * 0.5f - 0.01f;
        y1 = y0 + fminf(part_h(&c->parts[l]), part_h(&c->parts[r])) + 0.02f;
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

int fairing_add_shells(Craft *c, int base, float h, int stage) {
    int side;
    if (!is_base(c, base) || c->nparts + 2 > CRAFT_MAX_PARTS || h < 0.01f) return 0;
    for (side = 0; side < 2; side++) {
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
    return 1;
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
