// astro_geom.c - see astro_geom.h. The legs and the far arm of the astronaut sprite as flat-capped
// lines (like draw_line) and a disc for the glove, in the sprite's own pixel frame. Owner lane-e.
#include <math.h>
#include <string.h>
#include "astro_geom.h"

#define HIP_V 27.0f             // hips: just under the waist, inside the sprite slice
#define HIP_NEAR_U 12.0f        // the sprite's own legs stand at u 6..10 (far) and 10..14 (near)
#define HIP_FAR_U 8.0f
#define THIGH 8.0f
#define SHIN 6.5f
#define BOOT_L 3.2f
#define LEG_T 3.8f
#define BOOT_T 4.6f
#define SHOULDER_U 11.0f        // the far arm hangs from the same shoulder as the painted one
#define SHOULDER_V 14.0f
#define UPPER 6.0f
#define FORE 5.5f
#define ARM_T 3.0f
#define GLOVE_R 1.7f

#define TAU_F 6.28318530717958647692f
#define WALK_SWING 0.5f         // thigh swing either side of straight down (rad): sets the stride
#define WALK_KNEE 0.9f          // knee bend of the swinging leg (rad)
#define ARM_SWING 0.55f

int astro_mode(int grounded, float groundSpeed) {
    if (!grounded) return AS_AIR;
    return groundSpeed > 0.15f ? AS_WALK : AS_STAND;
}

int astro_on_ground(int grounded, int floating, float altitude, float halfH) {
    if (floating) return 0;
    return grounded || altitude < halfH + 0.3f;
}

float astro_fall(double radialSpeed) {
    double f = (-radialSpeed - 3.0) / 7.0;
    return f < 0.0 ? 0.0f : f > 1.0 ? 1.0f : (float)f;
}

float astro_phase(double angle, double radius) {
    double cyc = fmod(-angle * radius / (double)ASTRO_STRIDE, 1.0);
    if (cyc < 0.0) cyc += 1.0;
    return (float)(cyc * (double)TAU_F);
}

static void line(AstroPose *o, int col, float a, float b, float c, float d, float t) {
    AstroShape *s;
    if (o->n >= ASTRO_MAX) return;
    s = &o->s[o->n++];
    s->circle = 0; s->col = (uint8_t)col; s->a = a; s->b = b; s->c = c; s->d = d; s->t = t;
}

static void disc(AstroPose *o, int col, float a, float b, float r) {
    AstroShape *s;
    if (o->n >= ASTRO_MAX) return;
    s = &o->s[o->n++];
    s->circle = 1; s->col = (uint8_t)col; s->a = a; s->b = b; s->c = a; s->d = b; s->t = r;
}

// One leg: thigh angle th (rad, + = forward, 0 = straight down), knee bent so the shin trails by
// `flex`. Returns the lowest point of the boot (px).
static float leg(AstroPose *o, float hipU, float th, float flex, int far) {
    float sh = th - flex;
    float kx = hipU + THIGH * sinf(th), ky = HIP_V + THIGH * cosf(th);
    float ax = kx + SHIN * sinf(sh), ay = ky + SHIN * cosf(sh);
    float tx = ax + BOOT_L * sinf(sh), ty = ay + BOOT_L * cosf(sh);
    int suit = far ? ASC_SUIT_FAR : ASC_SUIT, boot = far ? ASC_BOOT_FAR : ASC_BOOT;
    line(o, suit, hipU, HIP_V, kx, ky, LEG_T);
    line(o, suit, kx, ky, ax, ay, LEG_T);
    line(o, boot, ax, ay, tx, ty, BOOT_T);
    // lowest corner of the boot's flat-capped rectangle: the end point plus half the thickness across
    return (ty > ay ? ty : ay) + fabsf(sinf(sh)) * BOOT_T * 0.5f;
}

// The far arm (the near one is painted on the sprite): shoulder angle a (+ = forward), elbow bent
// forward by `bend`.
static void arm(AstroPose *o, float a, float bend) {
    float ex = SHOULDER_U + UPPER * sinf(a), ey = SHOULDER_V + UPPER * cosf(a);
    float wx = ex + FORE * sinf(a + bend), wy = ey + FORE * cosf(a + bend);
    line(o, ASC_SUIT_FAR, SHOULDER_U, SHOULDER_V, ex, ey, ARM_T);
    line(o, ASC_SUIT_FAR, ex, ey, wx, wy, ARM_T);
    disc(o, ASC_GLOVE, wx, wy, GLOVE_R);
}

void astro_pose(AstroPose *o, int mode, float phase, float fall) {
    float lo = 0.0f, l2, k;
    int i;
    memset(o, 0, sizeof *o);
    if (mode == AS_WALK) {
        // near leg at phase, far leg half a cycle behind. Stance (phase pi/2 .. 3pi/2): the foot goes
        // backwards under him; swing: forward, knee bent most at phase 0.
        float thN = WALK_SWING * sinf(phase), thF = WALK_SWING * sinf(phase + 0.5f * TAU_F);
        float fxN = WALK_KNEE * fmaxf(0.0f, cosf(phase)), fxF = WALK_KNEE * fmaxf(0.0f, -cosf(phase));
        lo = leg(o, HIP_FAR_U, thF, fxF, 1);
        arm(o, ARM_SWING * sinf(phase), 0.3f + 0.25f * fmaxf(0.0f, sinf(phase)));
        l2 = leg(o, HIP_NEAR_U, thN, fxN, 0);
        if (l2 > lo) lo = l2;
        o->bob = ASTRO_SPR_H - lo;   // lowest sole on the ground line: he dips when his feet are apart
    } else {
        k = fall < 0.0f ? 0.0f : fall > 1.0f ? 1.0f : fall;
        leg(o, HIP_FAR_U, -0.15f - 0.35f * k, 0.55f + 0.2f * k, 1);
        arm(o, 0.7f + 1.6f * k, 0.35f);
        leg(o, HIP_NEAR_U, 0.3f + 0.25f * k, 0.35f + 0.3f * k, 0);
    }
    for (i = 0; i < o->n; i++) {
        AstroShape *s = &o->s[i];
        s->b += o->bob;
        s->d += o->bob;
    }
}

void astro_rgb(int col, uint8_t out[3]) {
    // Flat versions of the sprite's own shaded colours (tools/art/p_util.py astronaut(): suit 234,236,240
    // with joint / shadow shading; the painted legs average about 175 and 157, the boots 113).
    static const uint8_t t[ASC_COUNT][3] = {
        { 204, 207, 212 },   // suit, near side
        { 180, 183, 188 },   // suit, far side (darker, like the sprite's far leg)
        { 132, 136, 142 },   // boots
        { 116, 120, 126 },
        { 150, 154, 160 },   // gloves
    };
    if (col < 0 || col >= ASC_COUNT) col = 0;
    out[0] = t[col][0]; out[1] = t[col][1]; out[2] = t[col][2];
}
