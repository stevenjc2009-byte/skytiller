// craftdraw_day.h - how much daylight a craft sits in, for its tint and lamp (pure: no drawing, host-tested by
// tests/test_craftday.c).
#ifndef SKY_CRAFTDRAW_DAY_H
#define SKY_CRAFTDRAW_DAY_H

#include "../core/vec.h"

// 0 = the Sun is hidden behind the SOI body (or its planet) .. 1 = clear. Smooth across the shadow edge.
float cd_sun_soft(int soi, Vec2d pos, double t);
// 0 = night .. 1 = day at a craft of body `soi` at world position pos (1 when soi is no body or the Sun).
float cd_day_calc(int soi, Vec2d pos, double t);

#endif
