// snd_logic.c - see snd_logic.h.
#include "snd_logic.h"

#include <math.h>
#include <string.h>

const SndDef g_snd_defs[SND_COUNT] = {
    [SND_TAP] = { "tap", 0.45f, 0, 2, 0.04f },
    [SND_STAGE] = { "stage", 0.70f, 2, 1, 0.10f },
    [SND_DECOUPLE] = { "decouple", 0.60f, 2, 2, 0.06f },
    [SND_BOOM_SMALL] = { "boom_small", 0.60f, 3, 2, 0.08f },
    [SND_BOOM_BIG] = { "boom_big", 0.90f, 4, 2, 0.30f },
    [SND_CHUTE] = { "chute", 0.65f, 2, 2, 0.10f },
    [SND_SPLASH] = { "splash", 0.70f, 2, 1, 0.40f },
    [SND_THUD] = { "thud", 0.80f, 2, 1, 0.30f },
    [SND_DOCK] = { "dock", 0.75f, 2, 1, 0.50f },
    [SND_BEEP] = { "beep", 0.45f, 3, 1, 1.00f },
    [SND_ENGINE] = { "engine", 0.60f, 0, 1, 0.0f },
    [SND_MUSIC] = { "music", 0.60f, 0, 1, 0.0f },
};

int snd_vol_clamp(int level) { return level < 0 ? 0 : level > SND_VOL_MAX ? SND_VOL_MAX : level; }

float snd_vol_gain(int level) {
    float v = (float)snd_vol_clamp(level) / (float)SND_VOL_MAX;
    return v * v;   // the ear hears equal steps
}

void snd_voices_init(SndVoices *v) {
    memset(v, 0, sizeof *v);
    for (int i = 0; i < SND_FX_COUNT; i++) v->since[i] = 100.0f;
}

void snd_voices_step(SndVoices *v, float dt) {
    for (int i = 0; i < SND_VOICES; i++) v->left[i] = v->left[i] > dt ? v->left[i] - dt : 0.0f;
    for (int i = 0; i < SND_FX_COUNT; i++)
        if (v->since[i] < 100.0f) v->since[i] += dt;
}

int snd_voice_take(SndVoices *v, int id, float len) {
    if (id < 0 || id >= SND_FX_COUNT || len <= 0.0f) return -1;
    const SndDef *d = &g_snd_defs[id];
    if (v->since[id] < d->gap) return -1;
    int same = 0, pick = -1;
    for (int i = 0; i < SND_VOICES; i++) {
        if (v->left[i] <= 0.0f) { if (pick < 0) pick = i; }
        else if (v->id[i] == id) same++;
    }
    if (same >= d->maxSame) return -1;
    if (pick < 0) {   // all busy: cut off the least important one, the nearest to its end
        for (int i = 0; i < SND_VOICES; i++) {
            int p = g_snd_defs[v->id[i]].prio, q = pick < 0 ? d->prio : g_snd_defs[v->id[pick]].prio;
            if (p < q || (pick >= 0 && p == q && v->left[i] < v->left[pick])) pick = i;
        }
        if (pick < 0) return -1;
    }
    v->id[pick] = id;
    v->left[pick] = len;
    v->since[id] = 0.0f;
    return pick;
}

float snd_dist_gain(double dist) {
    double d = dist / 250.0;
    float g = (float)(1.0 / (1.0 + d * d));
    return g < 0.01f || !(g <= 1.0f) ? 0.0f : g;
}

static float loudness(float thrust) { return thrust > 0.0f ? thrust / (thrust + 150000.0f) : 0.0f; }

float snd_engine_gain(float thrust, float air) {
    if (air < 0.0f) air = 0.0f;
    if (air > 1.0f) air = 1.0f;
    float g = sqrtf(loudness(thrust)) * (0.35f + 0.65f * sqrtf(air));   // no air: only what comes through the hull
    return g < 0.01f ? 0.0f : g;
}

float snd_engine_rate(float thrust) { return 1.25f - 0.40f * loudness(thrust); }

float snd_fade(float cur, float want, float dt, float perSec) {
    float m = perSec * dt;
    if (want > cur + m) return cur + m;
    if (want < cur - m) return cur - m;
    return want;
}

float snd_hit_gain(float speed) {
    if (!(speed >= 0.6f)) return 0.0f;
    float g = 0.25f + speed / 12.0f;
    return g > 1.0f ? 1.0f : g;
}

int snd_fuel_step(SndFuel *f, int uid, float frac) {
    if (uid != f->uid) {
        f->uid = uid;
        f->armed = 0;
    }
    if (frac > SND_FUEL_OK) f->armed = 1;
    if (!f->armed || frac < 0.0f || frac >= SND_FUEL_LOW) return 0;
    f->armed = 0;
    return 1;
}

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int snd_wav_head(const uint8_t h[44], size_t fileSize, uint32_t *samples) {
    static const uint8_t k_fmt[8] = { 1, 0, 1, 0, 0x80, 0x3E, 0, 0 };   // PCM, mono, 16000 Hz
    if (memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVEfmt ", 8) || memcmp(h + 20, k_fmt, 8) || h[34] != 16 ||
        memcmp(h + 36, "data", 4)) return -1;
    uint32_t bytes = le32(h + 40);
    if (bytes < 2 || (bytes & 1) || fileSize < 44 || bytes != fileSize - 44) return -1;
    *samples = bytes / 2;
    return 0;
}
