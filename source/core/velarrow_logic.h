// velarrow_logic.h - the VELOCITY ARROW of the flight screen (render/velarrow.c): a white arrow
// on a track round the craft, pointing the way the craft is moving. Rising it sits at the top,
// tilting as the flight path tilts; falling it has slid round to the bottom. Pure, host-tested
// (tests/test_navball.c).
#ifndef SKY_VELARROW_LOGIC_H
#define SKY_VELARROW_LOGIC_H

// The track: a rectangle inside the free band between the HUD's two side columns (x 123..262),
// below the event messages (they end near y 34 for one or two lines) and above the LOW POWER
// line and the attitude ball (y 178 and down).
#define VELARROW_L 132.0f
#define VELARROW_R 254.0f
#define VELARROW_T 34.0f
#define VELARROW_B 166.0f

#define VELARROW_SHOW_MPS 1.0f     // shown at or above this speed ...
#define VELARROW_HIDE_MPS 0.7f     // ... and hidden again only below this
#define VELARROW_TAU 0.12f         // s, time constant of the angle smoothing

typedef struct {
    float ang;      // smoothed travel direction on the screen: 0 = up, positive = left, (-pi, pi]
    int shown;      // 1 while the arrow is on
    int key;        // whose velocity it is (craft uid): a different one snaps the arrow
} VelArrow;

// Where on the track the arrow sits for travel direction `ang` (screen angle, 0 = up, + = left):
// the ray from the craft (cx, cy) in that direction meets the rectangle l, t, r, b. It leaves the
// top at the top centre for 0, the left side for +pi/2, the bottom for pi, so it slides round the
// edge without a jump. The arrow itself is drawn pointing along `ang`.
void velarrow_place(float ang, float cx, float cy, float l, float t, float r, float b, float *x, float *y);

// Screen angle of a world velocity (vx, vy) for a camera turned by camRot.
float velarrow_screen_angle(double vx, double vy, float camRot);

// One frame of dt seconds. Returns 1 when the arrow is to be drawn (s->ang is where it points).
// Hidden when landed, or slower than VELARROW_SHOW_MPS (with a margin before it goes again);
// the first frame after being hidden, or a change of `key`, snaps instead of sweeping round.
int velarrow_step(VelArrow *s, double vx, double vy, float camRot, int landed, int key, float dt);

#endif
