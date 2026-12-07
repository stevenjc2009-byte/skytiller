// navball_draw.h - the flight screen's attitude ball (NAVBALL setting). Nose-up: the ball turns
// with the craft, so the horizon tilts as it pitches and each marker shows where its direction
// lies from the nose; steer until a marker sits at the top, under the gold pointer.
#ifndef SKY_NAVBALL_DRAW_H
#define SKY_NAVBALL_DRAW_H

typedef struct {
    float cx, cy, r;        // ball centre and radius on the screen
    int body;               // body flown over (sky and ground colours)
    float altFrac;          // height / atmosphere height: 0 on the ground, >= 1 in space
    float noseRot;          // craft nose angle (world angle, 0 = +y)
    float upAng;            // world angle of local up (away from the body)
    int hasVel;             // 1 = velocity marker pair (prograde, retrograde) at velAng
    float velAng;
    int hasNode;            // 1 = planned burn direction at nodeAng
    float nodeAng;
    int hasSas;             // 1 = SAS hold direction at sasAng
    float sasAng;
} NavballIn;

// Draws the ball (about 25 draw objects); the panel behind it is drawn by the caller.
void navball_draw(const NavballIn *in);

#endif
