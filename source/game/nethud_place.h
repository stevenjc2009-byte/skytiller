// nethud_place.h - where the other player's name tag or edge arrow goes on the top screen.
// Pure maths (no libctru, no drawing): host-tested in tests/test_nethud.c. nethud.c draws what this decides.
#ifndef SKY_NETHUD_PLACE_H
#define SKY_NETHUD_PLACE_H

typedef struct { float x0, y0, x1, y1; } NhRect;      // a box the tag must keep out of
typedef struct { float x, y, r; } NhCircle;           // a craft (its disc) the tag must keep out of

enum { NH_NONE = 0, NH_TAG, NH_ARROW };

#define NH_LABEL_H 11.0f               // label box height (8 px text + backing)
#define NH_ARROW_RANGE 100000.0        // m: farther than this no arrow is shown
#define NH_FADE_NEAR 20.0              // m: closer than this the tag is gone
#define NH_FADE_FAR 80.0               // m: farther than this it is fully shown
#define NH_EDGE 8.0f                   // arrow tip inset from the screen edge

typedef struct {
    int mode;                          // NH_*
    float lx, ly, lw, lh;              // label box (tag: above / beside the craft; arrow: beside the arrow)
    float ax, ay;                      // arrow tip
    float dx, dy;                      // arrow direction (unit, towards the craft)
    float alpha;                       // 0..1 (tags fade out when the craft is very close)
} NhPlace;

// 0 at NH_FADE_NEAR and closer, 1 from NH_FADE_FAR, linear between.
float nh_fade(double distM);

// Decide for a craft whose centre is at screen (px, py) (may be far outside the screen), disc radius
// craftR px, label width labW px, distM away. avoid / circ: HUD boxes and craft discs to keep clear of.
// A visible craft (on screen and not behind a HUD box) gets a tag; otherwise an arrow on the screen edge
// when within NH_ARROW_RANGE. NH_NONE when there is no spot that overlaps nothing.
void nh_place(NhPlace *out, float px, float py, float craftR, float labW, double distM, const NhRect *avoid, int navoid,
              const NhCircle *circ, int ncirc, float sw, float sh);

#endif
