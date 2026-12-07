// astro_geom.h - the astronaut's walk cycle / floating pose as a list of simple shapes (no drawing, no
// citro2d, so the host tests can run it). Owner lane-e, 2026-12-07.
//
// Frame: the astronaut sprite's own pixels (19 x 45, facing right): u from the left, v from the top.
// The sprite's top ASTRO_CUT rows (helmet, pack, torso and the arm painted on it) are kept; the legs and
// the far arm are drawn from the shapes here, behind that slice (astro_draw.c).
#ifndef SKY_ASTRO_GEOM_H
#define SKY_ASTRO_GEOM_H

#include <stdint.h>

#define ASTRO_SPR_W 19.0f
#define ASTRO_SPR_H 45.0f
#define ASTRO_CUT 28.0f      // sprite rows kept (v 0..28): the waist; the rest is redrawn
#define ASTRO_MAX 10         // shapes in a pose (<= 9 used)
#define ASTRO_STRIDE 1.7f    // metres walked per full leg cycle (two steps)
#define ASTRO_MIN_PX 20.0f   // below this many screen pixels tall (zoom 14 px/m): the plain sprite
#define ASTRO_MIN_LINE_PX 1.0f   // thinnest limb on screen

enum { AS_STAND, AS_WALK, AS_AIR };
enum { ASC_SUIT, ASC_SUIT_FAR, ASC_BOOT, ASC_BOOT_FAR, ASC_GLOVE, ASC_COUNT };

typedef struct {
    uint8_t circle;        // 0 = line (a,b)-(c,d) of thickness t, 1 = disc at (a,b) of radius t
    uint8_t col;           // ASC_*
    float a, b, c, d, t;   // sprite pixels
} AstroShape;

typedef struct {
    int n;
    float bob;             // the whole figure (shapes and the sprite slice) sits this many px lower
    AstroShape s[ASTRO_MAX];
} AstroPose;

// On the ground for the pose: touching it, or within a hand's width of it (a downhill step), and not
// swimming (the sea sets grounded too). altitude = Craft.altitude, halfH = half his height.
int astro_on_ground(int grounded, int floating, float altitude, float halfH);
// Falling pose amount 0..1 from the speed towards the ground (m/s, down = negative): 0 up to 3 m/s,
// full from 10 m/s.
float astro_fall(double radialSpeed);
// AS_STAND (draw the plain sprite), AS_WALK (feet on the ground, moving) or AS_AIR.
int astro_mode(int grounded, float groundSpeed);
// Leg phase (radians, 0..2pi) from where he is on the ground: angle (rad) and radius (m) of his
// position about the body, so it is stateless and never slips (like the wheels' turn).
float astro_phase(double angle, double radius);
// fall: 0 floating .. 1 falling fast (only for AS_AIR). phase only for AS_WALK.
void astro_pose(AstroPose *o, int mode, float phase, float fall);
// Colour of ASC_* as r, g, b.
void astro_rgb(int col, uint8_t out[3]);

#endif
