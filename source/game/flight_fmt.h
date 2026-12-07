// flight_fmt.h - pure flight-scene logic (no libctru): number formatting for the
// HUD, warp messages, control mapping, event messages. Host-tested in
// tests/test_flight_hud.c.
#ifndef SKY_FLIGHT_FMT_H
#define SKY_FLIGHT_FMT_H

#include "../sim/world.h"

// Distance: "850 m", "12.4 km", "1840 km", "4.21 Gm", "1.50 Tm" (never over 9 characters). Negative values keep the sign.
void ffmt_dist(char *buf, int n, double m);
// Speed: "85 m/s", "1.72 km/s". sign != 0 => always print + or - ("+12 m/s").
void ffmt_speed(char *buf, int n, double v, int sign);
// Rounds to 0 m/s without a minus sign (never "-0 m/s").
// The HUD ALTITUDE number: height above the ground below HUD_ALT_LOW, above the sea (like the
// orbit numbers) from HUD_ALT_HIGH, a smooth change in between. ground / sea = both heights now.
#define HUD_ALT_LOW 4000.0
#define HUD_ALT_HIGH 10000.0
double ffmt_hud_alt(double ground, double sea);
double ffmt_hud_alt_at(int body, Vec2d r);   // for a craft at r (relative to its body), flying or on rails
// The HUD SPEED number: relative to the surface in the lower atmosphere (below half the air
// height; airless: below 5 km) or when landed, orbital speed above. *surface (may be NULL) is
// 1 for the first case. vBody = speed relative to the body, alt = height above the surface.
double ffmt_hud_speed(double vBody, double alt, double atmoHeight, int onGround, int *surface);
// "85 m/s" ... "99999 m/s", no km/s; larger values show as 99999 m/s.
void ffmt_speed_big(char *buf, int n, double v);
// "WARP 50x" for level > 0, "" for 1x.
void ffmt_warp(char *buf, int n, int level);

// Why the warp level `wanted` is refused right now, or NULL when it is allowed.
// ("CAN'T WARP: THRUSTING", "CAN'T WARP: IN ATMOSPHERE", "CAN'T WARP: LANDED", ...)
const char *flight_warp_refusal(const World *w, int wanted);

// Circle pad x (-1..1) -> craft rotInput (CCW positive): left turns the nose left.
float flight_rot_input(float cpadx, int invert);
// Throttle keys: up/down ramp at 1.0 per second, modY+up = full, modY+down = cut.
float flight_throttle_step(float thr, int up, int down, int modY, float dt);
// Circle pad x -> astronaut walk direction -1/0/+1 (deadzone 0.3).
int flight_walk_dir(float cpadx);
// Smooth zoom (px/m) toward target in log space, clamped to FLIGHT_ZOOM_MIN..MAX.
#define FLIGHT_ZOOM_MIN 0.5f
#define FLIGHT_ZOOM_MAX 64.0f
float flight_zoom_step(float cur, float target, float dt);

// Flight camera. The camera sits at craft pos + off (world frame). When the followed
// craft jumps (staging moves the centre of mass, EVA / board / target switch) the jump
// is moved into `off` so the view stays put, and `off` then eases to 0 (~0.4 s) in the
// craft's own moving frame: normal flight stays locked to the craft with no lag.
// jump = how far pos is from where it should be after dtw s (trapezoid of prev/new vel).
Vec2d flight_cam_jump(Vec2d prevPos, Vec2d prevVel, Vec2d pos, Vec2d vel, double dtw);
// Jumps smaller than this many metres are normal integration, not a view event.
double flight_cam_jump_min(double dtw);
// Exponential ease of the camera offset toward 0 (time constant 0.08 s).
Vec2d flight_cam_ease(Vec2d off, float dt);

// Same test as world_board (any live pod (hatch) rect within 4 m of the active astronaut, craft
// with a free seat): 1 when BOARD would work right now.
int flight_board_reach(const World *w);

// HUD message for a world event, or 0 if it does not need one. stagedNum is not read.
int flight_event_text(const World *w, const WorldEvent *e, int stagedNum, char *buf, int n);

// ---- SAS modes, RCS, resource gauges (bottom-screen HUD, resources.h contract) ----
// SAS mode name: full ("RADIAL OUT") for messages, short ("R-OUT", <= 5 chars) for buttons.
// Out-of-range modes read as HOLD.
const char *flight_sas_name(int mode, int shortName);
// Next (dir > 0) / previous (dir < 0) SAS mode, wrapping around.
int flight_sas_cycle(int mode, int dir);
// Circle pad axis -> RCS translate input: deadzone 0.15, rescaled so full tilt is still 1.
float flight_rcs_axis(float v);
// L / R keys -> rotInput while RCS uses the circle pad: L turns the nose left (CCW, +1).
float flight_lr_rot(int left, int right, int invert);
// Mass for a gauge: "850kg", "12.4t", "120t" (<= 5 chars up to 999 t). Negative -> 0.
void ffmt_mass(char *buf, int n, double kg);
// Power flow for the POWER gauge: "+1.6/s", "-10/s", "0/s" (|rate| < 0.05).
void ffmt_ec_rate(char *buf, int n, double rate);

#endif
