// craftdraw.h - draws crafts made of parts (flight AND builder share this).
// Sprites: SHEET_PARTS / SHEET_FX, see source/gfx/sprites.h and the art
// conventions there (PARTS_PX_PER_M = 32 px per metre, image top = local +y,
// fin/legs drawn for the right side -> flip for left, fshell* = LEFT halves).
#ifndef SKY_CRAFTDRAW_H
#define SKY_CRAFTDRAW_H

#include <stdint.h>
#include "camera.h"
#include "../sim/craft.h"
#include "../sim/world.h"

enum {
    CD_FLAMES   = 0x01,  // engine flames (length from throttle, vac plume above atmosphere)
    CD_PLASMA   = 0x02,  // re-entry bow shock / streaks from Part.heatFlux, hot tint from temp
    CD_LOCAL    = 0x04,  // draw part local coords directly in camera space (builder: the
                         // craft is NOT placed at c->pos; cam.pos is in local metres)
    CD_STAGEHUE = 0x08,  // builder: tint parts of stage `hiStage` (craftdraw_set_highlight)
};

// Draw one craft (any kind: rocket, debris, astronaut). Chutes (semi/full
// canopy + lines, anim blend), legs (strut+foot, anim), fairing shells (intact /
// PS_HALF), flags of PS_* state all handled here.
void craftdraw_craft(const Camera *cam, const Craft *c, double t, int flags);

// The loose pieces of broken solar arrays / antennas (sim/shard.h), after the crafts.
void craftdraw_shards(const Camera *cam, const World *w);

// Builder helpers.
void craftdraw_set_highlight(int partIndex, int stage);  // -1 = none
// One part sprite at a world/local point (builder drag ghost, picker). `ok`
// 0 tints it red. rot in world radians.
void craftdraw_part(const Camera *cam, int def, Vec2d at, double rot, int flip, int ok, uint32_t alpha);
// The paint (paint.h) of the parts craftdraw_part draws from now on; 0 = none.
void craftdraw_ghost_paint(uint8_t paint);
// Part icon fitted into a box (picker grid, bottom screen). Pixels.
void craftdraw_part_icon(int def, float x, float y, float boxW, float boxH);

#endif
