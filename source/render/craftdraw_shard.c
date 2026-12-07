// craftdraw_shard.c - draws the free pieces of broken solar arrays and antennas (sim/shard.h)
// with the same part art the craft used (solar_panel, ant_*, the part's own sprite).
#include "craftdraw_int.h"
#include "../gfx/gfx.h"
#include "../sim/debris.h"
#include "../sim/world.h"

static const char *const kArt[] = { "solar_panel", NULL, "ant_whip_mast", "ant_dish_open",
                                    "ant_dish_arm", "ant_tower_mast", "ant_tower_open" };

void craftdraw_shards(const Camera *cam, const World *w) {
    // Scratch: Craft is big, keep it off the 3DS stack. Zero once (static); the drawing code only reads it
    // (const Craft *), so the five fields set per shard below are all that ever differ between shards.
    static Craft c;
    int i;
    for (i = 0; i < SHARD_MAX; i++) {
        const Shard *s = &w->shards[i];
        CdCtx x;
        int spr;
        float fade = 1.0f;
        uint32_t tint;
        if (!s->alive) continue;
        if (!camera_visible(cam, debris_world_pos(s, w->time), (double)(s->w + s->h) + 2.0,
                            (float)TOP_W, (float)TOP_H))
            continue;
        c.alive = 1;
        c.soi = s->body;
        c.pos = debris_world_pos(s, w->time);
        c.rot = (double)s->rot;
        c.vel = s->vel;
        spr = s->type == SH_BODY ? cd_part_sprite(s->def) : cd_sprite(kArt[s->type]);
        if (s->life < SHARD_FADE) fade = s->life / SHARD_FADE;
        tint = cd_rgba(255, 255, 255, fade);
        cd_ctx_init(&x, cam, &c, w->time, 0);
        if (s->type == SH_BODY && s->rows) {
            float v0 = s->rows == 1 ? 0.5f : 0.75f;
            cd_box_rows(&x, spr, v0, 1.0f, 0.0f, 0.0f, s->w, s->h, 0.5f, 0.5f, s->flip, tint, 0.0f);
        } else {
            cd_box(&x, spr, 0.0f, 0.0f, s->w, s->h, 0.5f, 0.5f, s->flip, tint, 0.0f);
        }
    }
}
