// aero_wing.h - wings and control surfaces (PK_WING, FEAT-1). Host-compilable.
// A wing is a side-view airfoil: chord along the craft's local y, so its angle of attack is
// the angle between the airflow and the craft axis. Lift is perpendicular to the relative wind
// and rises with the angle until it stalls past ~15 deg; induced drag grows with lift squared.
#ifndef SKY_AERO_WING_H
#define SKY_AERO_WING_H

#include "craft.h"

#define WING_CLA 5.0f            // lift slope per rad (attached flow)
#define WING_STALL 0.2617994f    // rad (15 deg): peak lift, the flow lets go past it

// Lift coefficient at angle of attack a (rad, any value: a wing flying backwards works like a
// plate the other way round). cd (may be NULL): the extra drag coefficient that goes with it
// (induced drag, plus the flat-plate drag of a stalled wing). Same lift-area for both.
float aero_wing_cl(float a, float *cd);

// One wing's lift + drag, added in the craft frame. (dx, dy): wing centre from the com (m);
// (ux, uy): unit direction the air moves past the craft (craft frame); q: dynamic pressure.
// Also adds its pitch damping (N*m*s) to *damp.
void aero_wing_force(const Part *p, double dx, double dy, double ux, double uy, double q,
                     double rho, double speed, double *fx, double *fy, double *tq, double *damp);

#define WING_TRIM_RATE 0.2f      // trim travel per second of held pitch input

// Sets every control surface's deflection (Part.anim, -1..1; PartDef.gimbal = full travel) for
// this step: its trim (Part.aux, -1..1) plus the pilot's pitch input rin when non-zero, else plus
// the SAS torque wish tWant (N*m, CCW +) shared out over what full travel gives at this airspeed.
// Holding rin also walks the trim toward it (WING_TRIM_RATE), so a plane keeps the attitude it
// was steered to when the stick is let go. vAir: world frame.
void aero_surfaces(Craft *c, Vec2d vAir, double rho, double rin, double tWant, double dt);

#endif
