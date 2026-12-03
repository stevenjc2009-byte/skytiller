// net_craft.h - a whole craft, or just its pose, as bytes. Positions and speeds are relative to the
// craft's SOI body, so both players' clocks may differ a little without moving the craft.
// Readers refuse anything out of range (part id, count, body, parent index, NaN, huge numbers).
#ifndef SKY_NET_CRAFT_H
#define SKY_NET_CRAFT_H

#include "net/net_buf.h"
#include "sim/craft.h"

typedef struct {          // what a POSE message carries (about 60 bytes)
    uint8_t soi, flags;   // NP_*
    double rx, ry, vx, vy;    // relative to the SOI body
    float rot, angv;
    float ax, ay;         // acceleration that is not gravity (engines, air), for guessing ahead
    float throttle;
    uint32_t firing;      // bit per engine in part order (first 32): drawn lit
    double t;             // world time the pose was taken at
} NetPose;
enum { NP_LANDED = 1, NP_ONRAILS = 2, NP_SPLASHED = 4, NP_RCS = 8 };

// t = world time that pos / vel belong to (written into the bytes, so a stored copy says how old it is).
// The writer refuses (-1) a craft with PS_DESTROYED parts, needSplit set or no parts: send after world_split.
int net_craft_write(NetW *w, const Craft *c, double t);   // 0 ok, -1 does not fit / not sendable
// Reader: pos = body_pos(soi, *t) + stored relative position, derived fields rebuilt (craft_recompute,
// orbit). Uses one static scratch Craft: not thread safe.
int net_craft_read(NetR *r, Craft *out, double *t);       // 0 ok, -1 refused (out untouched)
void net_pose_get(const Craft *c, double t, float ax, float ay, NetPose *out);   // t = world time of c->pos
void net_pose_write(NetW *w, const NetPose *p);
int net_pose_read(NetR *r, NetPose *out);          // 0 ok, -1 refused

#endif
