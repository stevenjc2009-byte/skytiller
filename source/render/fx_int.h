// fx_int.h - internals of the particle system (render agent only).
// fx_sim.c is pure (no citro2d) and host-tested by tests/test_render.c;
// fx_draw.c draws the pool and owns the additive-blend switch.
#ifndef SKY_FX_INT_H
#define SKY_FX_INT_H

#include <stdint.h>
#include "fx.h"

#define FX_MAX 600

// Colour in the citro2d u32 layout without pulling in draw.h (host tests).
#define FX_RGB(r, g, b) ((uint32_t)(0xFF000000u | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r)))

typedef enum {
    FXT_SMOKE = 0,   // exhaust smoke: soft grey-brown, widens + fades (back)
    FXT_PUFF,        // separation / chute / dust puff (back)
    FXT_BILLOW,      // explosion smoke billow, dark (back)
    FXT_DUST,        // ground dust blown sideways by an engine; gone at once when it stops (back)
    FXT_FLASH,       // white-yellow flash (front, additive)
    FXT_FIREBALL,    // 6-frame explosion sprite (front)
    FXT_SPARK,       // hot spark, stretched along velocity (front, additive)
    FXT_COUNT
} FxType;

typedef struct {
    double x, y;          // position relative to `body` centre (m)
    float vx, vy;         // m/s relative to the body
    float age, life;      // s
    float size0, size1;   // diameter (m) at birth / death
    float drag;           // 1/s velocity decay toward the air (body frame)
    float rot, spin;      // rad, rad/s
    uint32_t col;         // tint RGB (alpha from age)
    float alpha;          // peak alpha 0..1
    uint8_t type;         // FxType, 255 = free
    uint8_t body;
} Particle;

extern Particle g_fx[FX_MAX];
extern int g_fxLive;   // number of used slots

// New particle (recycles the oldest smoke first, then the oldest of anything
// when the pool is full). Never NULL.
Particle *fx_alloc(int type, int body, Vec2d rel, Vec2f vel, float life, float size0,
                   float size1, uint32_t col, float alpha);

// Seeded random helpers for the emitters (deterministic per step).
float fx_rand(void);                // [0,1)
float fx_rands(void);               // [-1,1)

// Spawning helpers (fx_sim.c), position/velocity in the world frame.
void fx_spawn_explosion(int body, Vec2d worldPos, Vec2d worldVel, float size, double t);
void fx_spawn_puff(int body, Vec2d worldPos, Vec2d worldVel, float size, uint32_t col, int n, double t);
void fx_spawn_sparks(int body, Vec2d worldPos, Vec2d worldVel, float speed, int n, double t);

// Additive blending on/off for glows (flushes citro2d; keep calls rare).
void fx_blend_add(int on);

#endif
