// shard.h - free-floating broken pieces (solar panel segments, snapped antennas): the data only,
// World holds the pool (debris.h has the functions). Shards live RELATIVE TO A BODY, like fx
// particles, so a planet orbiting the Sun at km/s does not leave them behind. Never saved.
#ifndef SKY_SHARD_H
#define SKY_SHARD_H

#include <stdint.h>
#include "../core/vec.h"

#define SHARD_MAX 48

typedef enum {
    SH_PANEL = 0,     // one 1 m solar panel segment (art solar_panel)
    SH_BODY,          // the part's own art (a folded antenna / the stub of an open one), rows = slice
    SH_WHIP_MAST,     // art ant_whip_mast
    SH_DISH,          // art ant_dish_open
    SH_DISH_ARM,      // art ant_dish_arm
    SH_TOWER_MAST,    // art ant_tower_mast
    SH_TOWER_DISH     // art ant_tower_open
} ShardType;

typedef struct {
    uint8_t alive;
    uint8_t type;     // ShardType
    uint8_t def;      // PartId it came from (SH_BODY art, tint, and the EC / mass story)
    uint8_t flip;     // mirrored like the part was
    uint8_t rows;     // SH_BODY: 0 whole sprite, 1 lower half, 2 lower quarter
    uint8_t rest;     // 1 = lying on the ground (no motion)
    int8_t body;      // body it is relative to
    float w, h;       // m, as drawn
    float rot;        // rad, CCW, 0 = as drawn on an upright craft
    float angv;       // rad/s
    float life;       // s left; the last SHARD_FADE s fade out
    Vec2d rel;        // position relative to the body (m)
    Vec2d vel;        // velocity relative to the body (m/s)
} Shard;

#define SHARD_LIFE 90.0f   // s a piece drifts before it is cleaned up
#define SHARD_FADE 4.0f    // s of fading at the end of that

#endif
