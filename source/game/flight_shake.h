// flight_shake.h - the short camera shake at liftoff and in a crash (LOOK-2). Pure logic, no
// 3DS headers: host-tested in tests/test_shake.c.
#ifndef SKY_FLIGHT_SHAKE_H
#define SKY_FLIGHT_SHAKE_H

#define SHAKE_MAX 6.0f     // px, the hardest shake
#define SHAKE_TIME 0.6f    // s, every shake is over after this

void flight_shake_reset(void);
void flight_shake_liftoff(double thrust);          // N
// A part of `size` m broke up at `speed` m/s, `dist` m from the middle of the view.
void flight_shake_crash(double size, double speed, double dist);
void flight_shake_update(float dt);
void flight_shake_offset(float *x, float *y);      // px to move the view by now (0, 0 when still)

#endif
