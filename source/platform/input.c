// input.c - see input.h
#include "input.h"

#include <math.h>
#include <string.h>
#include <strings.h>

#include "autotest.h"
#include "timing.h"

#define STICK_RANGE 156.0f
#define DEADZONE 0.12f

static u32 s_held, s_prev_held, s_down, s_up;
// Held time in 60 Hz ticks (a 30 fps frame counts 2), so key repeat is the same speed in both modes.
static u16 s_held_frames[32], s_prev_frames[32];
static bool s_touch, s_prev_touch, s_tdown, s_tup;
static int s_tx, s_ty, s_tdx, s_tdy;
static float s_cx, s_cy, s_sx, s_sy;
static bool s_first_step;

static void deadzone(float *x, float *y)
{
    float m = sqrtf(*x * *x + *y * *y);
    if (m < DEADZONE) {
        *x = *y = 0.0f;
        return;
    }
    float k = (m > 1.0f ? 1.0f : m);
    k = (k - DEADZONE) / (1.0f - DEADZONE) / m;
    *x *= k;
    *y *= k;
}

#ifdef AUTOTEST
static void keys_to_stick(u32 keys, u32 up, u32 down, u32 left, u32 right, float *x, float *y)
{
    *x = (keys & right ? 1.0f : 0.0f) - (keys & left ? 1.0f : 0.0f);
    *y = (keys & up ? 1.0f : 0.0f) - (keys & down ? 1.0f : 0.0f);
}
#endif

void input_update(void)
{
    hidScanInput();
    u32 held;
    bool touch;
    int tx = s_tx, ty = s_ty;
    bool scripted = false;
#ifdef AUTOTEST
    AutotestInput ai;
    if (autotest_get_input(&ai)) {
        scripted = true;
        held = ai.keys;
        touch = ai.touching;
        if (touch) { tx = ai.tx; ty = ai.ty; }
        keys_to_stick(held, KEY_CPAD_UP, KEY_CPAD_DOWN, KEY_CPAD_LEFT, KEY_CPAD_RIGHT, &s_cx, &s_cy);
        keys_to_stick(held, KEY_CSTICK_UP, KEY_CSTICK_DOWN, KEY_CSTICK_LEFT, KEY_CSTICK_RIGHT, &s_sx, &s_sy);
    }
#endif
    if (!scripted) {
        held = hidKeysHeld();
        touch = (held & KEY_TOUCH) != 0;
        if (touch) {
            touchPosition tp;
            hidTouchRead(&tp);
            tx = tp.px;
            ty = tp.py;
        }
        circlePosition cp;
        hidCircleRead(&cp);
        s_cx = (float)cp.dx / STICK_RANGE;
        s_cy = (float)cp.dy / STICK_RANGE;
        hidCstickRead(&cp);
        s_sx = (float)cp.dx / STICK_RANGE;
        s_sy = (float)cp.dy / STICK_RANGE;
    }
    deadzone(&s_cx, &s_cy);
    deadzone(&s_sx, &s_sy);

    s_prev_held = s_held;
    s_held = held;
    s_down = s_held & ~s_prev_held;
    s_up = s_prev_held & ~s_held;
    int tick = timing_mode() == 30 ? 2 : 1;
    for (int i = 0; i < 32; i++) {
        s_prev_frames[i] = s_held_frames[i];
        if (s_held & BIT(i)) {
            s_held_frames[i] = s_held_frames[i] > 0xFFFF - tick ? 0xFFFF : (u16)(s_held_frames[i] + tick);
        } else {
            s_held_frames[i] = 0;
        }
    }

    s_prev_touch = s_touch;
    s_touch = touch;
    s_tdown = s_touch && !s_prev_touch;
    s_tup = !s_touch && s_prev_touch;
    s_tdx = (s_touch && s_prev_touch) ? tx - s_tx : 0;
    s_tdy = (s_touch && s_prev_touch) ? ty - s_ty : 0;
    s_tx = tx;
    s_ty = ty;
    s_first_step = true;
}

void input_end_step(void)
{
    s_down = s_up = 0;
    s_first_step = false;
    s_tdown = s_tup = false;
    s_tdx = s_tdy = 0;
}

u32 input_held(void) { return s_held; }
bool input_pressed(u32 key) { return (s_down & key) != 0; }
bool input_is_held(u32 key) { return (s_held & key) == key; }

int input_held_frames(u32 key)
{
    for (int i = 0; i < 32; i++)
        if (key & BIT(i)) return s_held_frames[i];
    return 0;
}

bool input_repeat(u32 key, int delay, int rate)
{
    if (!s_first_step) return false;   // at most once per frame
    if (s_down & key) return true;
    if (!(s_held & key)) return false;
    int f = 0, p = 0;
    for (int i = 0; i < 32; i++)
        if (key & BIT(i)) { f = s_held_frames[i]; p = s_prev_frames[i]; break; }
    if (rate < 1) rate = 1;
    if (f <= delay) return false;
    // Fire when this frame crossed a repeat boundary (a 30 fps frame spans 2 ticks).
    int n = (f - delay) / rate, pn = p > delay ? (p - delay) / rate : 0;
    return n > pn;
}

bool input_touch_down(void) { return s_tdown; }
bool input_touch_held(void) { return s_touch; }
bool input_touch_up(void) { return s_tup; }
int input_touch_x(void) { return s_tx; }
int input_touch_y(void) { return s_ty; }
int input_touch_dx(void) { return s_tdx; }
int input_touch_dy(void) { return s_tdy; }
float input_cpad_x(void) { return s_cx; }
float input_cpad_y(void) { return s_cy; }
float input_cstick_x(void) { return s_sx; }
float input_cstick_y(void) { return s_sy; }

static const struct { const char *name; u32 bit; } s_names[] = {
    { "A", KEY_A }, { "B", KEY_B }, { "X", KEY_X }, { "Y", KEY_Y },
    { "L", KEY_L }, { "R", KEY_R }, { "ZL", KEY_ZL }, { "ZR", KEY_ZR },
    { "START", KEY_START }, { "SELECT", KEY_SELECT },
    { "UP", KEY_DUP }, { "DOWN", KEY_DDOWN }, { "LEFT", KEY_DLEFT }, { "RIGHT", KEY_DRIGHT },
    { "DUP", KEY_DUP }, { "DDOWN", KEY_DDOWN }, { "DLEFT", KEY_DLEFT }, { "DRIGHT", KEY_DRIGHT },
    { "CPAD_UP", KEY_CPAD_UP }, { "CPAD_DOWN", KEY_CPAD_DOWN },
    { "CPAD_LEFT", KEY_CPAD_LEFT }, { "CPAD_RIGHT", KEY_CPAD_RIGHT },
    { "CSTICK_UP", KEY_CSTICK_UP }, { "CSTICK_DOWN", KEY_CSTICK_DOWN },
    { "CSTICK_LEFT", KEY_CSTICK_LEFT }, { "CSTICK_RIGHT", KEY_CSTICK_RIGHT },
};

u32 input_key_from_name(const char *name)
{
    for (size_t i = 0; i < sizeof s_names / sizeof s_names[0]; i++)
        if (strcasecmp(name, s_names[i].name) == 0) return s_names[i].bit;
    return 0;
}
