// collide_int.h - shared by collide_craft.c and collide_remote.c. Not for UI code.
#ifndef SKY_COLLIDE_INT_H
#define SKY_COLLIDE_INT_H

#include "world.h"

#define NC_SLOP 0.01         // m of overlap left alone
#define NC_PUSH 0.8          // share of the overlap removed per contact
#define NC_SOFT_V 0.3        // m/s: separation a soft pair is pushed to
#define NC_REST_V 0.3        // m/s: a parked craft is not woken by less than this

// Deepest overlap of crafts A and B: normal A -> B and point in A's frame, parts ia of A, ib of B.
typedef struct { float depth, nx, ny, px, py; int ia, ib; } CcHit;

// Destroy part pi of craft ci if a hit at world point pc with normal speed vin and sliding speed vt
// is over its tolerance; away = unit direction the pieces leave in. Returns 1 if it broke.
int collide_craft_smash(World *w, int ci, int pi, Vec2d pc, double vin, double vt, Vec2d away);

// Contact between a craft of mine and another player's (A / B in slot order): only mine is damaged
// and moved (an impact also nudges the copy until its owner answers), impacts go to world.net.hits.
// port = two free docking ports meeting at docking speed. Returns 1 if something was done.
int collide_remote_contact(World *w, int ia, int ib, const CcHit *h, double dt, double f, int soft, int port);

#endif
