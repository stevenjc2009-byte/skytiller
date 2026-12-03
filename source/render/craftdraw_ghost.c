// craftdraw_ghost.c - torn-off parachute ghosts and the per-craft chute bookkeeping (split from craftdraw_dev.c).
#include <string.h>
#include "craftdraw_chute_int.h"
#include "../core/mathx.h"
#include "../platform/log.h"
#include "../platform/timing.h"
#include "../sim/bodies.h"
#include "../sim/world.h"

#define CH_GHOSTS 8
#define CH_GHOST_S 2.6f      // s a torn-off canopy stays visible

typedef struct {
    int used, uid, soi, full, drogue;
    uint32_t frame0;
    double t0;
    Vec2d top, rel, up, body0;
    float th, w, h, spin;
} ChuteGhost;

static ChuteGhost s_gh[CH_GHOSTS];
static uint32_t s_ghFrame = 0xffffffffu;

// Torn-off canopy: drifts back with the air, crumples, tumbles and fades.
static void ch_draw_ghost(const CdCtx *x, const ChuteGhost *g) {
    const Camera *cam = x->cam;
    float tau = (float)(x->t - g->t0), k = 1.2f, s = x->scale;
    float a = (1.0f - ch_smooth(1.4f, CH_GHOST_S, tau)) * x->alpha, cr = ch_smooth(0.0f, 1.2f, tau);
    float th = g->th + g->spin * tau + 0.25f * sinf(9.0f * tau), w = g->w * (1.0f - 0.55f * cr);
    Vec2d pos = v2d_add(g->top, v2d_scale(g->rel, (double)((1.0f - expf(-k * tau)) / k)));
    Vec2f sc, dir, rv;
    pos = v2d_add(pos, v2d_scale(g->up, (double)(-5.0f * tau)));
    pos = v2d_add(pos, v2d_sub(body_pos(g->soi, x->t), g->body0));
    sc = camera_to_screen(cam, pos);
    if (sc.x < -120.0f || sc.x > 520.0f || sc.y < -120.0f || sc.y > 360.0f || a <= 0.02f) return;
    dir = ch_sdir(cam, th);
    rv = v2f(-dir.y, dir.x);
    if (g->full) {
        float hw = 0.494f * w * s, ll = 0.35f * g->w * s;
        uint32_t col = cd_rgba(215, 220, 226, 0.7f * a);
        int i;
        for (i = 0; i < 4; i++) {   // cut lines trailing loose behind the mouth
            float f = -1.0f + 0.667f * (float)i, wv = 0.12f * ll * sinf(6.0f * tau + 1.3f * (float)i);
            Vec2f r0 = v2f(sc.x + rv.x * hw * f, sc.y + rv.y * hw * f);
            Vec2f e = v2f(sc.x - dir.x * ll + rv.x * (hw * f * 0.3f + wv), sc.y - dir.y * ll + rv.y * (hw * f * 0.3f + wv));
            draw_line(r0.x, r0.y, e.x, e.y, 1.0f, col);
        }
        ch_dome(x, sc, dir, w, g->h * (1.0f - 0.6f * cr) + 0.1f * w * sinf(7.0f * tau), a, g->drogue);
    } else {
        ch_streamer(x, v2f(sc.x - dir.x * g->h * 0.6f * s, sc.y - dir.y * g->h * 0.6f * s), dir,
                    w, g->h, a, g->drogue);
    }
}

// A ghost near a chute another craft drew in the last 2 frames: dropped (returns 1).
static int ch_ghost_split(ChuteGhost *g, uint32_t f) {
    int i;
    for (i = 0; i < CH_SLOTS; i++) {
        const ChuteSt *s = &s_ch[i];
        if (s->used && s->uid != g->uid && f - s->frame <= 2u && v2d_len(v2d_sub(s->top, g->top)) < 4.0) {
            g->used = 0;
#ifdef AUTOTEST
            log_printf("chute: ghost dropped (chute moved to another craft)");
#endif
            return 1;
        }
    }
    return 0;
}

void cd_chute_frame(const CdCtx *x) {
    const Craft *c = x->c;
    uint32_t f = timing_frame();
    int i, j;
    if ((x->flags & CD_LOCAL) || c->soi < 0 || c->soi >= BODY_COUNT) return;
    // Ghosts: drawn once per frame (with whichever craft comes first). For their first
    // 2 frames a chute of another craft at the same spot means it only moved there
    // (split), not a rip: the ghost is dropped.
    if (s_ghFrame != f) {
        s_ghFrame = f;
        for (j = 0; j < CH_GHOSTS; j++) {
            ChuteGhost *g = &s_gh[j];
            if (!g->used) continue;
            if (x->t < g->t0 || x->t - g->t0 > (double)CH_GHOST_S || f - g->frame0 > 600u) { g->used = 0; continue; }
            if (f - g->frame0 <= 2u && ch_ghost_split(g, f)) continue;
            ch_draw_ghost(x, g);
        }
    }
    // This craft's chutes not drawn this frame but drawn last frame: torn off / gone.
    for (i = 0; i < CH_SLOTS; i++) {
        ChuteSt *s = &s_ch[i];
        if (!s->used || s->uid != c->uid || s->frame == f) continue;
        if (s->frame + 1u == f && s->fold < 0.5f) {
            ChuteGhost *g = &s_gh[0];
            for (j = 0; j < CH_GHOSTS; j++)
                if (!s_gh[j].used || s_gh[j].t0 < g->t0) g = &s_gh[j];
            g->used = 1;
            g->uid = c->uid;
            g->soi = s->soi;
            g->full = s->full;
            g->drogue = s->drogue;
            g->frame0 = f;
            g->t0 = s->t;
            g->top = s->top;
            g->rel = x->airVel;   // moved with the craft until this step's rip
            g->up = s->up;
            g->body0 = body_pos(s->soi, s->t);
            g->th = s->th;
            g->w = s->w;
            g->h = s->h;
            g->spin = (s->uid & 1) ? 1.3f : -1.3f;
            if (!ch_ghost_split(g, f)) ch_draw_ghost(x, g);   // no blank frame at the rip
        }
#ifdef AUTOTEST
        log_printf("chute: gone uid=%d seen=%u now=%u fold=%.2f full=%d", s->uid, (unsigned)s->frame, (unsigned)f,
                   (double)s->fold, s->full);
#endif
        s->used = 0;
    }
}
