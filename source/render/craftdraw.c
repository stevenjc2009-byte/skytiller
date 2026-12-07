// craftdraw.c - crafts made of parts: part sprites placed and rotated with the
// craft (looked up by name; a shaded grey box when the atlas lacks one),
// mirrored radial parts, builder tints, and the draw order of the effects.
#include <math.h>
#include <string.h>
#include "craftdraw_int.h"
#include "craftdraw_day.h"
#include "craftdraw_heatbar.h"
#include "astro_draw.h"
#include "fx_int.h"
#include "lod.h"
#include "../gfx/sprites.h"
#include "../sim/bodies.h"
#include "../sim/blueprint.h"
#include "../sim/dock.h"
#include "../sim/part_flip.h"
#include "../sim/wheel.h"

static int s_hiPart = -1, s_hiStage = -1;

void craftdraw_set_highlight(int partIndex, int stage) { s_hiPart = partIndex; s_hiStage = stage; }

// ---- transforms ------------------------------------------------------------
void cd_ctx_init(CdCtx *x, const Camera *cam, const Craft *c, double t, int flags) {
    double ang, crs, srn;
    Vec2d base;
    memset(x, 0, sizeof *x);
    x->cam = cam;
    x->c = c;
    x->t = t;
    x->flags = flags;
    x->scale = cam->scale;
    x->alpha = 1.0f;
    x->day = 1.0f;
    if (flags & CD_LOCAL) {
        base = v2d_scale(cam->pos, -1.0);
        x->ox = 0.0f; x->oy = 0.0f;
        ang = -(double)cam->rot;
    } else {
        base = v2d_sub(c->pos, cam->pos);
        x->ox = c->com.x; x->oy = c->com.y;
        ang = c->rot - (double)cam->rot;
        if (c->soi >= 0 && c->soi < BODY_COUNT) {
            x->airVel = v2d_sub(c->vel, body_vel(c->soi, t));
            x->speed = (float)v2d_len(x->airVel);
            if (x->speed > 1.0f) {
                Vec2d l = v2d_rot(x->airVel, -c->rot);
                x->airDir = v2f((float)(l.x / (double)x->speed), (float)(l.y / (double)x->speed));
            }
        }
    }
    crs = cos(-(double)cam->rot); srn = sin(-(double)cam->rot);
    x->bx = (float)(base.x * crs - base.y * srn);
    x->by = (float)(base.x * srn + base.y * crs);
    x->ca = (float)cos(ang);
    x->sa = (float)sin(ang);
    x->srot = -(float)ang;
}

void cd_ctx_day(CdCtx *x) {
    x->day = (x->flags & CD_LOCAL) ? 1.0f : cd_day_calc(x->c->soi, x->c->pos, x->t);
}

void cd_box(const CdCtx *x, int spr, float lx, float ly, float w, float h, float px, float py,
            int flip, uint32_t tint, float extraRot) {
    Vec2f s = cd_pt(x, lx, ly);
    if (spr >= 0) {
        float sw, sh;
        draw_sprite_size(SHEET_PARTS, spr, &sw, &sh);
        if (sw > 0.0f && sh > 0.0f) {
            // flip mirrors about the anchor (draw_sprite only swaps UVs), like the box below.
            draw_sprite(SHEET_PARTS, spr, s.x, s.y, flip ? 1.0f - px : px, py, x->srot + extraRot,
                        w * x->scale / sw, h * x->scale / sh, tint, flip != 0);
            cd_paint_over_box(x, spr, lx, ly, w, h, px, py, flip, tint, extraRot);
            return;
        }
    }
    // Missing sprite: brushed-grey cylinder box (dark rim, highlight, dark rim).
    {
        float ce = cosf(x->srot + extraRot), se = sinf(x->srot + extraRot);
        Vec2f R = v2f(ce, se), D = v2f(-se, ce);   // screen right / down of the box
        float sgn = flip ? -1.0f : 1.0f, W = w * x->scale, H = h * x->scale;
        float us[3] = { 0.0f, 0.35f, 1.0f };
        uint32_t cs[3] = { cd_mul(RGB(140, 144, 150), tint), cd_mul(RGB(236, 238, 240), tint),
                           cd_mul(RGB(104, 109, 116), tint) };
        Vec2f top[3], bot[3];
        for (int i = 0; i < 3; i++) {
            float ax = (us[i] - px) * W * sgn, ay0 = -py * H, ay1 = (1.0f - py) * H;
            top[i] = v2f(s.x + R.x * ax + D.x * ay0, s.y + R.y * ax + D.y * ay0);
            bot[i] = v2f(s.x + R.x * ax + D.x * ay1, s.y + R.y * ax + D.y * ay1);
        }
        for (int i = 0; i < 2; i++) {
            if (!draw_reserve(2)) return;
            C2D_DrawTriangle(top[i].x, top[i].y, cs[i], top[i + 1].x, top[i + 1].y, cs[i + 1],
                             bot[i + 1].x, bot[i + 1].y, cs[i + 1], 0.5f);
            C2D_DrawTriangle(top[i].x, top[i].y, cs[i], bot[i + 1].x, bot[i + 1].y, cs[i + 1],
                             bot[i].x, bot[i].y, cs[i], 0.5f);
        }
    }
}

void cd_box_rows(const CdCtx *x, int spr, float v0, float v1, float lx, float ly, float w, float h,
                 float px, float py, int flip, uint32_t tint, float extraRot) {
    Vec2f s = cd_pt(x, lx, ly);
    float sw, sh;
    draw_sprite_size(SHEET_PARTS, spr, &sw, &sh);
    if (sw <= 0.0f || sh <= 0.0f || v1 - v0 < 0.001f) return;
    draw_sprite_rows(SHEET_PARTS, spr, v0, v1, s.x, s.y, flip ? 1.0f - px : px, py, x->srot + extraRot,
                     w * x->scale / sw, h * x->scale / (sh * (v1 - v0)), tint, flip != 0);
    cd_paint_over_rows(x, spr, v0, v1, lx, ly, w, h, px, py, flip, tint, extraRot);
}

void cd_native(const CdCtx *x, int spr, float lx, float ly, float w, float h, float px, float py,
               int flip, uint32_t tint) {
    if (spr >= 0) {
        Vec2f s = cd_pt(x, lx, ly);
        float k = x->scale / PARTS_PX_PER_M, sw, sh;
        draw_sprite_size(SHEET_PARTS, spr, &sw, &sh);
        draw_sprite(SHEET_PARTS, spr, s.x, s.y, flip ? 1.0f - px : px, py, x->srot, k,
                    sh > 0.0f ? k + CD_SEAM_PX / sh : k, tint, flip != 0);
        if (sw > 0.0f && sh > 0.0f)   // the paint mask, laid out as the box of the same size
            cd_paint_over_box(x, spr, lx, ly, sw / PARTS_PX_PER_M, sh / PARTS_PX_PER_M + CD_SEAM_PX / x->scale, px, py,
                              flip, tint, 0.0f);
        return;
    }
    cd_box(x, -1, lx, ly, w, h, px, py, flip, tint, 0.0f);
}

// A resized tank (2026-12-02) draws the catalogue tank art closest to its size, stretched.
static int tank_sprite(const Part *p) {
    float w = part_w(p), h = part_h(p), best = 1e9f;
    int i, spr = cd_part_sprite(p->def);
    for (i = 0; i < P_COUNT; i++) {
        const PartDef *d = &g_parts[i];
        float e;
        if (d->kind != PK_TANK || !part_buildable(i) || cd_part_sprite(i) < 0) continue;
        e = fabsf(d->w - w) * 10.0f + fabsf(d->h / d->w - h / w);   // width first, then shape
        if (e < best) { best = e; spr = cd_part_sprite(i); }
    }
    return spr;
}

// Control surface (FEAT-1) on screen: its deflection turns the chord clockwise when it adds angle
// of attack (aero_wing.c); which way that is depends on which side of the com the air pushes it.
static float cd_surface_tilt(const CdCtx *x, const Part *p) {
    const PartDef *d = &g_parts[p->def];
    float ux = -x->airDir.x, uy = -x->airDir.y, arm, a = p->anim;
    if (ux == 0.0f && uy == 0.0f) uy = -1.0f;   // standing still: as if flying nose first
    arm = (p->x - x->c->com.x) * ux + (p->y - x->c->com.y) * uy;
    if (a > 1.0f) a = 1.0f;
    if (a < -1.0f) a = -1.0f;
    return a * d->gimbal * (arm >= 0.0f ? 1.0f : -1.0f);
}

// The tyre turns with the way gone along the ground (near it), so it never slips or jumps.
static void draw_tyre(const CdCtx *x, const Part *p, uint32_t tint) {
    const Craft *c = x->c;
    Vec2f h = wheel_hub(p);
    double turn = 0.0;
    if (!(x->flags & CD_LOCAL) && c->altitude < c->halfExtent + 3.0f) {
        Vec2d r = v2d_sub(c->pos, body_pos(c->soi, x->t));
        turn = fmod(-atan2(r.y, r.x) * v2d_len(r) / (double)wheel_radius(p), 2.0 * SKY_PI);
    }
    cd_box(x, cd_sprite(g_parts[p->def].driveF > 0.0f ? "rover_tyre" : "wheel_tyre"), h.x, h.y, g_parts[p->def].h, g_parts[p->def].h, 0.5f, 0.5f, 0, tint, (float)turn);
}

// One part's body (not the canopy / shell / flames). Placement comes from the
// part's g_parts w x h in metres; the sprite draws at its native resolution.
// A side drogue on a tapered body (a pod): lies along the slanted surface, its inner edge on the
// surface at the middle of its span, instead of hanging upright at the body's widest point.
static int drogue_on_slope(const CdCtx *x, const Part *p, int spr, uint32_t tint) {
    const Craft *c = x->c;
    const PartDef *d = &g_parts[p->def];
    float dir, hwT, hwB, hwM, slope;
    if (p->def != P_DROGUE_RADIAL || p->parent < 0 || p->parent >= c->nparts) return 0;
    if (p->attach != ATT_SIDE_L && p->attach != ATT_SIDE_R) return 0;
    const Part *P = &c->parts[p->parent];
    if (P->sizeW > 0.0f || P->sizeH > 0.0f) return 0;   // a plain cylinder: upright is flush
    dir = p->attach == ATT_SIDE_R ? 1.0f : -1.0f;
    hwT = blueprint_side_hw(P->def, p->attOff + d->h * 0.5f, 0.02f);
    hwB = blueprint_side_hw(P->def, p->attOff - d->h * 0.5f, 0.02f);
    if (hwT <= 0.0f || hwB <= 0.0f || fabsf(hwT - hwB) < 0.01f) return 0;
    hwM = (hwT + hwB) * 0.5f;
    slope = (hwT - hwB) / d->h;   // body half-width gained per metre going up
    // art is drawn for the right side, root edge at x = 0: turn it about that edge so it lies on the slant
    cd_paint_box(x, p, spr, P->x + dir * hwM, p->y, d->w, d->h, 0.0f, 0.5f, p->flip, tint, dir * atanf(slope));
    return 1;
}

static void draw_part_body_(const CdCtx *x, const Part *p, uint32_t tint) {
    const PartDef *d = &g_parts[p->def];
    int spr = cd_part_sprite(p->def);
    float pw = part_w(p), ph = part_h(p);
    // Chute out: its lid has flown off (craftdraw_dev.c ch_lid), so draw the open canister.
    if (d->kind == PK_CHUTE && ((p->state & (PS_ACTIVE | PS_DEPLOYED)) || p->anim > 0.0f)) {
        int open = cd_sprite(p->def == P_CHUTE_BIG ? "chute_big_open"
                             : p->def == P_DROGUE ? "drogue_open"
                             : p->def == P_DROGUE_RADIAL ? "drogue_radial_open"
                             : d->w > d->h ? "chute_open" : "chute_radial_open");
        if (open >= 0) spr = open;
    }
    if (d->kind != PK_LEGS && d->kind != PK_FAIRING) {   // legs / shells reach beyond w x h
        Vec2f c = cd_pt(x, p->x, p->y);
        // Whole box diagonal + margin + what a deployable reaches (wing, drill, light cone, flag).
        float r = (sqrtf(pw * pw + ph * ph) + 0.5f + d->deployLen + d->lightRange +
                   (d->kind == PK_FLAG ? 1.5f : 0.0f)) * x->scale;
        if (c.x + r < -40.0f || c.x - r > 440.0f || c.y + r < -40.0f || c.y - r > 280.0f) return;
    }
    switch (d->kind) {
    case PK_WING:
        if (d->gimbal > 0.0f) {   // control surface: swings about its middle by its deflection
            cd_paint_box(x, p, spr, p->x, p->y, d->w, d->h, 0.5f, 0.5f, p->flip, tint, cd_surface_tilt(x, p));
            return;
        }
        // fall through - a fixed wing sits like a fin
    case PK_FIN: {
        // Root edge on the parent's surface (art: drawn for the right side, root at x = 0).
        float dir = p->flip ? -1.0f : 1.0f;
        cd_paint_native(x, p, spr, p->x - dir * d->w * 0.5f, p->y, d->w, d->h, 0.0f, 0.5f, p->flip, tint);
        return;
    }
    case PK_LEGS:
        cd_draw_legs(x, p, tint);   // one piece, swung about its hinge (stowed = upright)
        return;
    case PK_FAIRING:
        if (p->state & PS_HALF) { cd_draw_shell(x, p, tint); return; }
        break;
    case PK_SHELL:
        cd_draw_shell(x, p, tint);
        return;
    case PK_TANK:
        if (p->sizeW > 0.0f || p->sizeH > 0.0f) {
            cd_paint_box(x, p, tank_sprite(p), p->x, p->y, pw, ph + CD_SEAM_PX / x->scale, 0.5f, 0.5f, part_vflip(p), tint,
                         part_vflip(p) ? (float)SKY_PI : 0.0f);   // FLIP = up-down: turned over + mirrored
            return;
        }
        break;
    case PK_SOLAR:
        if (d->deployLen > 0.0f) cd_draw_solar(x, p, tint);   // panels behind the stowed housing
        break;
    case PK_ANTENNA:
        if (cd_draw_antenna(x, p, tint)) return;              // open: mast / dish instead of the folded body
        break;
    case PK_DRILL:
        cd_draw_drill(x, p, tint);                            // shaft behind the rail housing
        break;
    case PK_DOCK:   // the art has the face at the top: a port hanging under a stack turns over
        if (dock_face_down(x->c, (int)(p - x->c->parts))) {
            cd_paint_box(x, p, spr, p->x, p->y, d->w, d->h, 0.5f, 0.5f, 0, tint, (float)SKY_PI);
            return;
        }
        break;
    default:
        break;
    }
    if (d->kind == PK_CHUTE && drogue_on_slope(x, p, spr, tint)) return;
    if (d->kind == PK_ASTRONAUT && cd_draw_astronaut(x, p, tint)) return;   // walking / floating (astro_draw.c)
    if (part_vflip(p))   // FLIP = up-down: the art turned over (180 deg) and mirrored = a vertical mirror
        cd_paint_box(x, p, spr, p->x, p->y, d->w, d->h + CD_SEAM_PX / x->scale, 0.5f, 0.5f, 1, tint, (float)SKY_PI);
    else
        cd_paint_native(x, p, spr, p->x, p->y, d->w, d->h, 0.5f, 0.5f, p->flip, tint);
    if (d->kind == PK_WHEEL) draw_tyre(x, p, tint);
    else if (d->kind == PK_LIGHT) cd_draw_lamp(x, p);
    else if (d->kind == PK_FLAG) cd_draw_flag(x, p, tint);
}

// The body of one part; its paint (if any) goes over every sprite of it that has a paint mask.
static void draw_part_body(const CdCtx *x, const Part *p, uint32_t tint) {
    cd_paint_begin(p);
    draw_part_body_(x, p, tint);
    cd_paint_end();
}

static uint32_t part_tint(const CdCtx *x, const Part *p, int i) {
    uint32_t t = COL_WHITE;
    if (x->flags & CD_STAGEHUE) {
        if (i == s_hiPart) t = RGB(150, 214, 255);
        else if (s_hiStage >= 0 && p->stage == s_hiStage) t = RGB(255, 204, 130);
    }
    if (p->paint) t = cd_paint_tint(x, p, t);
    if (x->flags & CD_PLASMA) t = cd_mul(t, cd_heat_tint(p));
    if (!(x->flags & CD_LOCAL)) {   // night side / shadow: the craft is darker too (never black)
        uint32_t g = (uint32_t)((0.45f + 0.55f * cd_day(x)) * 255.0f);
        t = cd_mul(t, RGB(g, g, g));
    }
    return t;
}

static void draw_canopies(const CdCtx *x) {
    const Craft *c = x->c;
    int i;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (!(p->state & PS_DESTROYED) && g_parts[p->def].kind == PK_CHUTE && (p->state & PS_ACTIVE))
            cd_draw_canopy(x, p);
    }
}

static void draw_rest(const CdCtx *x, int flags) {
    const Craft *c = x->c;
    int i, pass;
    if (flags & CD_FLAMES) cd_draw_flames(x);
    // Radial / side parts first so they sit behind the main stack.
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < c->nparts; i++) {
            const Part *p = &c->parts[i];
            int side = p->attach == ATT_SIDE_L || p->attach == ATT_SIDE_R;
            if ((p->state & PS_DESTROYED) || side != (pass == 0) || g_parts[p->def].kind == PK_SHELL)
                continue;
            draw_part_body(x, p, part_tint(x, p, i));
        }
    }
    // Engine shrouds: a decoupler's skirt drawn over the engine it covers (or left empty once fired).
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        float H;
        if ((p->state & PS_DESTROYED) || d->kind != PK_DECOUPLER) continue;
        H = part_shroud_h(c, i);
        if (H <= 0.0f) continue;
        cd_paint_begin(p);   // the skirt wears the decoupler's paint
        cd_box(x, cd_sprite(d->w < 0.9f ? "shroud_0" : d->w < 1.6f ? "shroud_1" : d->w < 2.5f ? "shroud_2" : "shroud_3"), p->x,
               p->y + d->h * 0.5f, d->w, H + CD_SEAM_PX / x->scale, 0.5f, 1.0f, 0, part_tint(x, p, i), 0.0f);
        cd_paint_end();
    }
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        int k = g_parts[p->def].kind;
        if (p->state & PS_DESTROYED) continue;
        // Shell halves go last, over the payload (and its engine shrouds) they cover (the old built-in shell: Part.aux).
        if (k == PK_SHELL || (k == PK_FAIRING && !(p->state & (PS_ACTIVE | PS_HALF)) && p->aux > 0.0f))
        {
            cd_paint_begin(p);
            cd_draw_shell(x, p, part_tint(x, p, i));
            cd_paint_end();
        }
    }
    cd_draw_rcs(x);
    if (c->kind == CRAFT_ASTRONAUT && !(flags & CD_LOCAL)) cd_draw_jetpack(x);
    if ((flags & CD_PLASMA) && !(flags & CD_LOCAL)) cd_draw_plasma(x);
    if ((flags & CD_PLASMA) && !(flags & CD_LOCAL)) cd_draw_heatbars(x);   // last: over the parts
}

// Docked crafts (GAME-3) carry parts turned 180 deg (Part.inv). They are drawn as two copies of
// the craft: the upright parts as they are, then the turned parts from a copy that is itself
// turned 180 deg (same world pose), so every part sprite and effect draws upright in its copy.
static Craft s_up, s_turned;

static int split_turned(const Craft *c) {
    int i, any = 0;
    for (i = 0; i < c->nparts; i++) any |= c->parts[i].inv;
    if (!any) return 0;
    s_up = *c;
    s_turned = *c;
    for (i = 0; i < c->nparts; i++) {
        Part *u = &s_up.parts[i], *v = &s_turned.parts[i];
        if (u->inv) u->state |= PS_DESTROYED;
        else v->state |= PS_DESTROYED;
        v->x = -v->x;
        v->y = -v->y;
        v->inv = 0;
    }
    s_turned.com = v2f(-c->com.x, -c->com.y);
    s_turned.rot = c->rot + SKY_PI;
    return 1;
}

void craftdraw_craft(const Camera *cam, const Craft *c, double t, int flags) {
    CdCtx x, y;
    if (!c || c->nparts <= 0) return;
    cd_ctx_init(&x, cam, c, t, flags);
    // Quick cull (flight): whole craft off screen?
    if (!(flags & CD_LOCAL)) {
        float r = (c->halfExtent + 30.0f) * x.scale;
        float sx = cam->cx + x.bx * x.scale, sy = cam->cy - x.by * x.scale;
        if (sx + r < -40.0f || sx - r > 440.0f || sy + r < -40.0f || sy - r > 280.0f) return;
        if (lod_debris_dot(c->kind == CRAFT_DEBRIS, c->halfExtent, x.scale, draw_count(), DRAW_BUDGET)) {
            draw_rect(sx - 1.0f, sy - 1.0f, 2.0f, 2.0f, RGB(196, 198, 204));   // far debris: one dot
            return;
        }
        cd_ctx_day(&x);
        if (split_turned(c)) {
            float day = x.day;   // the two copies sit at the same place: one value
            cd_ctx_init(&x, cam, &s_up, t, flags);
            cd_ctx_init(&y, cam, &s_turned, t, flags);
            x.day = y.day = day;
            draw_canopies(&x);
            draw_canopies(&y);
            cd_chute_frame(&x);   // once, after both copies marked their chutes as seen
            draw_rest(&x, flags);
            draw_rest(&y, flags);
            return;
        }
    }
    draw_canopies(&x);
    cd_chute_frame(&x);
    draw_rest(&x, flags);
}

void craftdraw_part(const Camera *cam, int def, Vec2d at, double rot, int flip, int ok, uint32_t alpha) {
    CdCtx x;
    Craft c;
    Part p;
    if (def < 0 || def >= P_COUNT) return;
    memset(&c, 0, sizeof c);
    c.pos = at;
    c.rot = rot;
    c.soi = -1;
    cd_ctx_init(&x, cam, &c, 0.0, 0);
    memset(&p, 0, sizeof p);
    p.def = (uint8_t)def;
    p.flip = (uint8_t)(flip != 0);
    p.paint = ok ? cd_ghost_paint() : 0;   // a red ghost stays red
    // `at` is the fin's centre (like a placed fin's p.x): draw_part_body puts the root half a width inward.
    uint32_t tint = ok ? RGBA(255, 255, 255, alpha) : RGBA(255, 110, 100, alpha);
    draw_part_body(&x, &p, cd_paint_tint(&x, &p, tint));
}

void craftdraw_part_icon(int def, float x, float y, float boxW, float boxH) {
    const PartDef *d;
    int spr;
    float w, h, sw = 0.0f, sh = 0.0f, k;
    if (def < 0 || def >= P_COUNT || boxW <= 0.0f || boxH <= 0.0f) return;
    d = &g_parts[def];
    spr = cd_part_sprite(def);
    w = d->w; h = d->h;
    if (spr >= 0) draw_sprite_size(SHEET_PARTS, spr, &sw, &sh);
    if (d->kind == PK_FLAG) { w = 1.4f; h = d->h; }     // show it with its flag out
    else if (sw > 0.0f && sh > 0.0f) { w = sw / PARTS_PX_PER_M; h = sh / PARTS_PX_PER_M; }
    k = boxW / w < boxH / h ? boxW / w : boxH / h;
    if (d->kind == PK_FLAG) {
        Camera cam;
        Craft c;
        CdCtx cx;
        Part p;
        camera_init(&cam, x + boxW * 0.5f, y + boxH * 0.5f);
        cam.scale = k;
        cam.pos = v2d(0.6, 0.0);   // pole at the left, cloth to the right
        memset(&c, 0, sizeof c);
        c.soi = -1;
        cd_ctx_init(&cx, &cam, &c, 0.0, CD_LOCAL);
        memset(&p, 0, sizeof p);
        p.def = (uint8_t)def;
        cd_box(&cx, spr, 0.0f, 0.0f, d->w, d->h, 0.5f, 0.5f, 0, COL_WHITE, 0.0f);
        cd_draw_flag(&cx, &p, COL_WHITE);
        return;
    }
    if (spr >= 0 && sw > 0.0f) {
        float s = k / PARTS_PX_PER_M;
        draw_sprite(SHEET_PARTS, spr, x + boxW * 0.5f, y + boxH * 0.5f, 0.5f, 0.5f, 0.0f, s, s, COL_WHITE, false);
    } else {
        float bw = w * k, bh = h * k;
        draw_gradient_v(x + (boxW - bw) * 0.5f, y + (boxH - bh) * 0.5f, bw, bh, RGB(200, 203, 208), RGB(130, 134, 140));
    }
}
