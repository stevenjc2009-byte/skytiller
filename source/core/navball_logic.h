// navball_logic.h - the maths behind the flight attitude ball (render/navball_draw.c) and the
// velocity arrow (render/velarrow.c). Pure and host-tested (tests/test_navball.c).
//
// Angles are the game's world angles: 0 = world +y, positive = counter-clockwise, so the
// direction of angle a is (-sin a, cos a) and a craft's `rot` is its nose angle. On the
// screen the camera keeps local "up" (away from the body) at the top, so a world angle a
// shows at a - cam.rot, and a positive screen angle points to the LEFT.
#ifndef SKY_NAVBALL_LOGIC_H
#define SKY_NAVBALL_LOGIC_H

// a wrapped to (-pi, pi].
float nb_wrap(float a);
// World angle of a vector (x, y) in the world frame: 0 = +y, CCW positive.
float nb_vec_angle(double x, double y);
// The angle on the ball of a world direction: 0 = right on the nose, positive = left of the nose,
// +-pi = straight behind. The ball is nose-up: steer until a marker sits at the top.
float nb_ball_angle(float worldAng, float noseRot);
// Nose elevation above the local horizon in degrees: +90 straight up, 0 level, -90 straight down.
float nb_pitch_deg(float noseRot, float upAng);
// Point on a circle (cx, cy, r) at ball/screen angle a (0 = top, positive = left, y down).
void nb_point(float cx, float cy, float a, float r, float *x, float *y);
// Where the horizon splits the ball: the ground half runs from this ball angle round by pi.
// (The sky is centred on the angle of local up, so its edges are up +- 90 degrees.)
float nb_ground_start(float upBall);

#endif
