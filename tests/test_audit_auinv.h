// test_audit_auinv.h - shared by test_audit_auinv.c / test_audit_auinv2.c (Part.inv audit).
#pragma once
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_resources_util.h"
#include "sim/abort.h"
#include "sim/simint.h"
#include "sim/staging.h"

// R from U: turned 180 degrees about the com.
static inline void rot180(Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++) {
        c->parts[i].x = -c->parts[i].x;
        c->parts[i].y = -c->parts[i].y;
        c->parts[i].inv ^= 1;
    }
    c->com.x = -c->com.x;
    c->com.y = -c->com.y;
}

static inline int near_f(double a, double b, double tol) { return fabs(a - b) <= tol + 1e-4 * fabs(b); }

