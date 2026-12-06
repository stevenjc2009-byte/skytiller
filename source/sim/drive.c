// drive.c - see drive.h.
#include <math.h>
#include "drive.h"
#include "goals.h"
#include "resources.h"
#include "res_int.h"
#include "simint.h"

int drive_motor(const Part *p) {
    return part_alive(p) && g_parts[p->def].kind == PK_WHEEL && g_parts[p->def].driveF > 0.0f;
}

int drive_has_motor(const Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++)
        if (drive_motor(&c->parts[i])) return 1;
    return 0;
}

float drive_amount(const Craft *c) {
    float d = c->driveInput;
    if (!(d == d) || d == 0.0f || c->kind == CRAFT_ASTRONAUT || c->remote) return 0.0f;
    if (!drive_has_motor(c) || !res_powered(c)) return 0.0f;   // no charge: no drive
    return d > 1.0f ? 1.0f : d < -1.0f ? -1.0f : d;
}

int drive_on_ground(const Craft *c) {
    return c->driveTouch > 0 && drive_has_motor(c);
}

double drive_push(const Craft *c, const Part *p, double vRight) {
    double d = (double)c->driveNow, along, k;
    if (d == 0.0 || !drive_motor(p) || (p->state & PS_DEPLOYED)) return 0.0;   // brakes beat the motor
    along = d > 0.0 ? vRight : -vRight;   // speed the way it drives
    k = (DRIVE_VTOP - along) / DRIVE_FADE;   // full push until DRIVE_FADE short of top speed
    if (k > 1.0) k = 1.0;
    if (k < -1.0) k = -1.0;   // past top speed (downhill): the motor holds it back
    return d * (double)g_parts[p->def].driveF * k;
}

void drive_after_step(World *w, int ci, int touch, Vec2d v, double dt) {
    Craft *c = &w->crafts[ci];
    double use = 0.0, e;
    int i;
    if (c->driveNow == 0.0f || dt <= 0.0) return;
    for (i = 0; i < c->nparts; i++) {   // each motor without its brakes on uses its charge
        const Part *p = &c->parts[i];
        if (drive_motor(p) && !(p->state & PS_DEPLOYED)) use -= (double)g_parts[p->def].ecRate;
    }
    if (use > 0.0) {
        e = -res_pool_add(c, PC_EC, -use * fabs((double)c->driveNow) * dt);
        c->ecOut += (float)(e / dt);
    }
    if (!touch || c->remote) return;   // only my own craft, driving on the ground, counts
    if (c->driveBody != c->soi) {      // a new body: start counting again
        c->driveBody = c->soi;
        c->driveM = 0.0f;
    }
    c->driveM += (float)(v2d_len(v) * dt);
    if ((double)c->driveM >= DRIVE_GOAL_M) goals_mark(w, c->soi, GOAL_DRIVE, ci);
}
