// input.h - per-frame input state. input_update() runs once per frame (before
// the fixed steps); edges (down/up, touch down/up) are visible to the FIRST
// fixed step of the frame only: main calls input_end_step() after each step.
// In AUTOTEST builds with a script loaded, scripted keys/touches REPLACE the
// hardware input completely.
#ifndef SKY_INPUT_H
#define SKY_INPUT_H

#include <3ds.h>
#include <stdbool.h>

void input_update(void);
void input_end_step(void);

u32 input_held(void);
bool input_pressed(u32 key);   // any of `key` down this frame
bool input_is_held(u32 key);   // all of `key` held
// true on the press and then every `rate` ticks after `delay` ticks held. A tick
// is 1/60 s: at 30 fps one frame counts as 2 ticks, so repeat feels the same.
bool input_repeat(u32 key, int delay, int rate);
int input_held_frames(u32 key);  // ticks (1/60 s) the (single) key has been held

// Touch (bottom screen pixels).
bool input_touch_down(void);   // touched this frame
bool input_touch_held(void);
bool input_touch_up(void);     // released this frame (pos = last position)
int input_touch_x(void);
int input_touch_y(void);
int input_touch_dx(void);      // drag delta since last frame while held
int input_touch_dy(void);

// Analog, -1..1 (y up = +1), radial deadzone applied.
float input_cpad_x(void);
float input_cpad_y(void);
float input_cstick_x(void);
float input_cstick_y(void);

// Key name <-> bit (A B X Y L R ZL ZR START SELECT UP DOWN LEFT RIGHT
// CPAD_UP.. CSTICK_UP.. ; DUP/DDOWN/DLEFT/DRIGHT also accepted). 0 if unknown.
u32 input_key_from_name(const char *name);

#endif
