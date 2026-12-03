// flight_view.c - flight camera (follows a craft, horizon level, smooth zoom) and the
// top-screen world: background, smoke, crafts, flags, sparks/explosions.
#include <math.h>
#include <stdio.h>
#include "flight.h"
#include "netplay.h"
#include "flight_fmt.h"
#include "flight_shake.h"
#include "worldsave_fmt.h"
#include "../gfx/draw.h"
#include "../render/craftdraw.h"
#include "../render/fx.h"
#include "../render/planetdraw.h"
#include "../sim/bodies.h"
#include "../sim/terrain.h"
#include "../ui/ui.h"

#define TARGET_RANGE 3000.0   // m: crafts the camera can cycle to

int flight_cam_index(void) {
    const World *w = &g_game.world;
    int i;
    if (g_fl.camUid)
        for (i = 0; i < WORLD_MAX_CRAFTS; i++)
            if (w->crafts[i].alive && w->crafts[i].uid == g_fl.camUid) return i;
    g_fl.camUid = 0;
    if (w->active >= 0 && w->active < WORLD_MAX_CRAFTS && w->crafts[w->active].alive)
        return w->active;
    if ((i = netplay_riding()) >= 0) return i;   // my craft is docked to the other player's, who flies
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)  // active gone (crash): watch any piece left
        if (w->crafts[i].alive && !w->crafts[i].remote) return i;
    return -1;
}

void flight_view_fit_zoom(void) {
    int ci = flight_cam_index();
    float h = ci >= 0 ? g_game.world.crafts[ci].halfExtent : 4.0f, z;
    if (h < 0.5f) h = 0.5f;
    z = 56.0f / h;   // craft spans +-56 px: tail ends above the bottom-centre compass panel (y 184)
    if (z > 32.0f) z = 32.0f;
    g_fl.zoomTarget = clampf(z, FLIGHT_ZOOM_MIN, FLIGHT_ZOOM_MAX);
}

void flight_cycle_target(void) {
    const World *w = &g_game.world;
    int cur = flight_cam_index(), i, k, own = w->active;
    char buf[40], nm[16];
    if (g_game.online && !flight_active_ok()) own = netplay_riding();   // docked to the other player's craft
    if (cur < 0 || own < 0) return;
    for (k = 1; k <= WORLD_MAX_CRAFTS; k++) {
        const Craft *c;
        i = (cur + k) % WORLD_MAX_CRAFTS;
        c = &w->crafts[i];
        if (!c->alive) continue;
        if (i != own && v2d_len(v2d_sub(c->pos, w->crafts[own].pos)) > TARGET_RANGE) continue;
        g_fl.camUid = i == own ? 0 : c->uid;
        // Short accent-coloured notice named like the VIEW button that triggers it.
        wsfmt_display_name(nm, (int)sizeof nm, c->name, "CRAFT");
        snprintf(buf, sizeof buf, "VIEW: %s", nm);
        flight_msg(buf, UI_ACCENT);
        return;
    }
}

// A part broke up: shake the view, more for a faster, bigger or nearer crash.
void flight_view_crash(const WorldEvent *e) {
    int b = g_fl.camSoi1 - 1;
    Vec2d r;
    double v = 20.0;   // up in space: the speed past the body says nothing about the hit
    if (b < 0) return;
    r = v2d_sub(e->pos, body_pos(b, e->t));
    if (ffmt_hud_alt_at(b, r) < 60.0) {
        v = v2d_len(v2d_sub(e->vel, body_vel(b, e->t)));
        if (e->craft == g_game.world.active && g_fl.prevValid && v2d_len(g_fl.prevV) > v) v = v2d_len(g_fl.prevV);
    }
    flight_shake_crash((double)e->size, v, v2d_len(v2d_sub(r, g_fl.camRel)));
}

// Once per step: keep the camera where it was when the followed craft jumps (staging
// moves the centre of mass, EVA / board / camera switch), then ease the offset to 0.
void flight_view_update(float dt) {
    const World *w = &g_game.world;
    int ci = flight_cam_index();
    flight_shake_update(dt);
    g_fl.zoom = flight_zoom_step(g_fl.zoom, g_fl.zoomTarget, dt);
    if (ci < 0) {
        g_fl.camLastUid = 0;
        if (g_fl.camSoi1 > 0) {   // total loss near the ground: settle the held view onto the impact site
            int b = g_fl.camSoi1 - 1;
            Vec2d d = g_fl.camRel;
            double r = v2d_len(d), ang = atan2(d.y, d.x);
            double surf = g_bodies[b].radius + terrain_surface(b, ang), alt = r - surf;   // sea on Earth
            if (r > 1.0 && fabs(alt - 1.0) > 0.05 && alt > -80.0 && alt < 80.0) {
                double k = 1.0 - exp(-(double)dt / 0.25);
                g_fl.camRel = v2d_scale(d, (surf + 1.0 + (alt - 1.0) * (1.0 - k)) / r);
            }
            g_fl.cam.pos = v2d_add(body_pos(b, w->time), g_fl.camRel);
        }
        return;
    }
    const Craft *c = &w->crafts[ci];
    if (g_fl.camLastUid) {
        double dtw = w->time - g_fl.camLastT;
        if (dtw < 0.0 || dtw > 0.5) dtw = 0.0;
        if (c->uid != g_fl.camLastUid) {   // new craft in focus: the view stays where it was
            Vec2d focus = v2d_add(v2d_add(g_fl.camLastPos, v2d_scale(g_fl.camLastVel, dtw)),
                                  g_fl.camOff);
            g_fl.camOff = v2d_sub(focus, c->pos);
        } else if (dtw > 1e-6 && w->warpIndex <= WORLD_PHYS_WARP_MAX && !c->onRails) {
            Vec2d j = flight_cam_jump(g_fl.camLastPos, g_fl.camLastVel, c->pos, c->vel, dtw);
            if (v2d_len(j) > flight_cam_jump_min(dtw)) g_fl.camOff = v2d_sub(g_fl.camOff, j);
        }
    }
    g_fl.camOff = flight_cam_ease(g_fl.camOff, dt);
    g_fl.camLastUid = c->uid;
    g_fl.camLastPos = c->pos;
    g_fl.camLastVel = c->vel;
    g_fl.camLastT = w->time;
}

// The middle of the screen, moved by the camera shake.
static void cam_centre(void) {
    float x = 0.0f, y = 0.0f;
    if (!g_game.settings.noShake && !g_fl.paused) flight_shake_offset(&x, &y);
    g_fl.cam.cx = TOP_W * 0.5f + x;
    g_fl.cam.cy = TOP_H * 0.5f + y;
}

// Camera on craft ci with the local "up" of its SOI body pointing up the screen.
static void place_camera(int ci) {
    const World *w = &g_game.world;
    const Craft *c = &w->crafts[ci];
    cam_centre();
    g_fl.cam.pos = v2d_add(c->pos, g_fl.camOff);
    g_fl.cam.scale = g_fl.zoom;
    g_fl.cam.rot = camera_up_rot(body_pos(c->soi, w->time), c->pos);
    g_fl.camSoi1 = c->soi + 1;
    g_fl.camRel = v2d_sub(g_fl.cam.pos, body_pos(c->soi, w->time));
}

// Planted flags of the focus body: thin pole + small cloth, drawn with primitives.
static void draw_flags(int focus) {
    const World *w = &g_game.world;
    const Camera *cam = &g_fl.cam;
    Vec2d bp = body_pos(focus, w->time);
    int i;
    float s = cam->scale;
    for (i = 0; i < w->nflags; i++) {
        const Flag *f = &w->flags[i];
        Vec2d up, tg, base, top, cl;
        Vec2f a, b, c, d;
        double R;
        if (f->body != focus) continue;
        up = v2d(cos(f->ang), sin(f->ang));
        tg = v2d(-up.y, up.x);
        R = g_bodies[focus].radius + terrain_height(focus, f->ang);
        base = v2d_add(bp, v2d_scale(up, R));  // on the surface (drawn ground = terrain_height)
        if (!camera_visible(cam, base, 4.0, (float)TOP_W, (float)TOP_H)) continue;
        top = v2d_add(base, v2d_scale(up, 2.4));
        a = camera_to_screen(cam, base);
        b = camera_to_screen(cam, top);
        draw_line(a.x, a.y, b.x, b.y, s > 8.0f ? 2.0f : 1.0f, RGB(196, 200, 206));
        cl = v2d_add(top, v2d_scale(tg, -1.3));  // cloth flies on the clockwise side
        c = camera_to_screen(cam, cl);
        d = camera_to_screen(cam, v2d_add(cl, v2d_scale(up, -0.8)));
        a = camera_to_screen(cam, v2d_add(top, v2d_scale(up, -0.8)));
        draw_tri(b.x, b.y, c.x, c.y, d.x, d.y, RGB(236, 238, 240));
        draw_tri(b.x, b.y, d.x, d.y, a.x, a.y, RGB(236, 238, 240));
        // one thin accent band along the top edge
        a = camera_to_screen(cam, v2d_add(top, v2d_scale(up, -0.18)));
        d = camera_to_screen(cam, v2d_add(cl, v2d_scale(up, -0.18)));
        draw_tri(b.x, b.y, c.x, c.y, d.x, d.y, RGB(232, 120, 40));
        draw_tri(b.x, b.y, d.x, d.y, a.x, a.y, RGB(232, 120, 40));
    }
}

void flight_view_draw(void) {
    const World *w = &g_game.world;
    int ci = flight_cam_index(), i, pass;
    if (ci < 0) {   // nothing left to follow (total loss): hold on the crash site, fireball and smoke
        if (g_fl.camSoi1 <= 0) {
            draw_rect(0.0f, 0.0f, (float)TOP_W, (float)TOP_H, COL_BLACK);
            return;
        }
        cam_centre();
        planetdraw_world(&g_fl.cam, w->time, g_fl.camSoi1 - 1, (float)TOP_W, (float)TOP_H);
        fx_draw_back(&g_fl.cam, w->time);
        draw_flags(g_fl.camSoi1 - 1);
        planetdraw_sea_front();
        fx_draw_front(&g_fl.cam, w->time);
        return;
    }
    place_camera(ci);
    planetdraw_world(&g_fl.cam, w->time, w->crafts[ci].soi, (float)TOP_W, (float)TOP_H);
    fx_draw_back(&g_fl.cam, w->time);
    draw_flags(w->crafts[ci].soi);
    for (pass = 0; pass < 2; pass++) {  // everything else first, the active craft on top
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
            const Craft *c = &w->crafts[i];
            if (!c->alive || (pass == 0) == (i == w->active)) continue;
            if (!camera_visible(&g_fl.cam, c->pos, (double)c->halfExtent + 40.0, (float)TOP_W,
                                (float)TOP_H))
                continue;
            craftdraw_craft(&g_fl.cam, c, w->time, CD_FLAMES | CD_PLASMA);
        }
    }
    craftdraw_shards(&g_fl.cam, w);
    planetdraw_sea_front();   // water over what floats or sank
    fx_draw_front(&g_fl.cam, w->time);
}
