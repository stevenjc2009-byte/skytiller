// debris.h - broken solar arrays and antennas turn into free pieces (Shard, shard.h): every
// panel segment as drawn flies off on its own, an antenna snaps off at its joint with its mast /
// dish. World keeps a small pool (SHARD_MAX) apart from the craft slots; pieces drift under
// gravity (+ a little air drag), bounce on the ground, lie still, fade and are removed.
// Host-compilable. Nothing here is saved.
#ifndef SKY_DEBRIS_H
#define SKY_DEBRIS_H

#include "world.h"

// Called by world_split before it removes the destroyed parts of craft ci: every destroyed open
// solar wing / array and every destroyed antenna becomes pieces that leave with the craft's
// velocity + spin + scatter (+ Craft.shatterKick). The EV_EXPLODE / EV_BURNUP that the break
// pushed this step becomes EV_SHATTER (spark puff, no fireball). Returns pieces made.
int debris_shatter(World *w, int ci);

// One drawn piece of a deployed part in the craft frame: centre, size, tilt (rot) about it.
// rows: SH_BODY only, 0 = whole body, 1 = lower half, 2 = lower quarter (the stump left on the craft art).
typedef struct { int type, rows; float x, y, w, h, rot; } PieceGeom;
// The pieces of antenna part p as drawn (also its collision boxes). Returns 1..3.
int debris_antenna_geom(const Part *p, PieceGeom out[3]);

// 1 if destroying part p would be a shatter (open deployable solar part, or any antenna).
int debris_part_shatters(const Part *p);

// Advance every piece by dt (called by phys_tick). Pieces far from the active craft are dropped.
void debris_step(World *w, double dt);
// Pieces against crafts (debris_hit.c), called by collide_craft_step: pieces bounce, free crafts are pushed.
void debris_hit_step(World *w, double dt);
void debris_clear(World *w);
int debris_count(const World *w);
// World position of a piece at world time t.
Vec2d debris_world_pos(const Shard *s, double t);

// Make one piece (tests use it too). Returns its slot; replaces the oldest when the pool is full.
int debris_spawn(World *w, int body, Vec2d rel, Vec2d vel, int type, int def, int flip, int rows,
                 float wd, float ht, float rot, float angv);

#endif
