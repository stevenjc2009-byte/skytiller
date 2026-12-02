// lod.h - level-of-detail rules for the flight view (pure, host-tested).
#ifndef SKY_LOD_H
#define SKY_LOD_H

#define LOD_DOT_PX 3.0f          // debris smaller than this many pixels across is one dot
#define LOD_DOT_PX_BUSY 14.0f    // ... or this many once the draw budget is mostly used

// 1 = draw a debris craft of half-extent `halfExtent` (m) at `scale` px/m as a single dot.
// used / budget = draw objects submitted so far this frame and the frame's budget.
static inline int lod_debris_dot(int isDebris, float halfExtent, float scale, int used, int budget) {
    float px = halfExtent * 2.0f * scale;
    if (!isDebris) return 0;
    if (px < LOD_DOT_PX) return 1;
    return used * 5 > budget * 4 && px < LOD_DOT_PX_BUSY;
}

#endif
