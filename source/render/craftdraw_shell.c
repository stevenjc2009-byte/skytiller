// craftdraw_shell.c - fairing shell halves (moved out of craftdraw_dev.c 2026-12-02): the
// SFS-style shell part (PK_SHELL, own size) and the old fairing's built-in shell (Part.aux).
#include "craftdraw_int.h"

// One fairing half of width hw, total height H, bottom-centre at (cx, by).
static void shell_half(const CdCtx *x, const Part *p, int big, float cx, float by, float hw, float H, int left,
                       uint32_t tint) {
    int body = cd_sprite(big ? "fshell3_body" : "fshell2_body");
    int cap = cd_sprite(big ? "fshell3_cap" : "fshell2_cap");
    float ch = hw * 2.0f, cw = hw, bh;
    if (ch > H * 0.6f) { ch = H * 0.6f; cw = ch * 0.5f; }   // short shell: keep the cap's 1:2 art aspect
    bh = H - ch;
    // Art is the LEFT half; mirror it for the right one.
    if (bh > 0.01f) cd_paint_box(x, p, body, cx, by, hw, bh + CD_SEAM_PX / x->scale, 0.5f, 1.0f, !left, tint, 0.0f);
    // A narrowed cap stays against the split line (centre of the fairing): the outer edge steps in.
    cd_box(x, cap, cx + (left ? 1.0f : -1.0f) * (hw - cw) * 0.5f, by + bh, cw, ch, 0.5f, 1.0f, !left, tint, 0.0f);
}

void cd_draw_shell(const CdCtx *x, const Part *p, uint32_t tint) {
    const PartDef *d = &g_parts[p->def];
    int big = d->w > 2.5f;
    if (d->kind == PK_SHELL) {   // SFS-style half (2026-12-02): its own size, centred on the part
        float hw = part_w(p), H = part_h(p);
        shell_half(x, p, hw * 2.0f > 2.5f, p->x, p->y - H * 0.5f, hw, H, p->flip != 0, tint);
        return;
    }
    if (p->state & PS_HALF) {
        // Jettisoned half: rect w/2 x aux centred on the part; flip 1 = left half.
        float hw = d->w * 0.5f, H = p->aux > 0.1f ? p->aux : d->w;
        shell_half(x, p, big, p->x, p->y - H * 0.5f, hw, H, p->flip != 0, tint);
        return;
    }
    {
        float by = p->y + d->h * 0.5f, hw = d->w * 0.5f;
        shell_half(x, p, big, p->x - hw * 0.5f, by, hw, p->aux, 1, tint);
        shell_half(x, p, big, p->x + hw * 0.5f, by, hw, p->aux, 0, tint);
    }
}
