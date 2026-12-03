// snd_logic.h - the sums behind the sound: which sounds exist, how loud, how many at once,
// fades, the low fuel warning. No 3DS headers (host-tested); platform/audio.c plays them.
#ifndef SKY_SND_LOGIC_H
#define SKY_SND_LOGIC_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    SND_TAP = 0,      // a button on the touch screen, a menu choice
    SND_STAGE,        // stage fired
    SND_DECOUPLE,     // a decoupler pushed two pieces apart
    SND_BOOM_SMALL,   // one part broke
    SND_BOOM_BIG,     // a big part, or a whole ship
    SND_CHUTE,
    SND_SPLASH,
    SND_THUD,         // touched the ground
    SND_DOCK,
    SND_BEEP,         // low on fuel
    SND_FX_COUNT,
    SND_ENGINE = SND_FX_COUNT,   // loop
    SND_MUSIC,                   // loop
    SND_COUNT
} SndId;

typedef struct {
    const char *file;   // romfs:/snd/<file>.wav
    float gain;         // 0..1 at full volume (the files are all about equally loud)
    uint8_t prio;       // a higher one may cut off a lower one when every voice is busy
    uint8_t maxSame;    // how many copies may play at once
    float gap;          // s before the same sound may start again
} SndDef;

extern const SndDef g_snd_defs[SND_COUNT];

#define SND_VOICES 6         // effects playing at the same time
#define SND_VOL_MAX 10       // settings: 0 (off) .. 10
#define SND_VOL_SOUND 6      // defaults
#define SND_VOL_MUSIC 5
#define SND_RATE 16000.0f    // samples per second of every file

int snd_vol_clamp(int level);
float snd_vol_gain(int level);              // 0 = off, 10 = 1

// Effect voices.
typedef struct {
    int id[SND_VOICES];
    float left[SND_VOICES];                 // s still to play, 0 = free
    float since[SND_FX_COUNT];              // s since this sound last started
} SndVoices;

void snd_voices_init(SndVoices *v);
void snd_voices_step(SndVoices *v, float dt);
// A voice for this sound (marked busy for `len` s), or -1 = do not play it.
int snd_voice_take(SndVoices *v, int id, float len);

float snd_dist_gain(double dist);           // 1 near, fades with distance (m), 0 when far
// Engine rumble: `thrust` = all engines' N, each already cut by its distance; air 0..1.
float snd_engine_gain(float thrust, float air);
float snd_engine_rate(float thrust);        // playback speed: small engines sound higher
// Moves cur to want at up to `perSec` a second.
float snd_fade(float cur, float want, float dt, float perSec);
float snd_hit_gain(float speed);            // thud / splash at this speed (m/s), 0 = too soft to hear

// Low fuel: beeps once when the burning stage falls under 15 %, not again until it was over 20 %.
// uid = the craft (another craft starts afresh); frac < 0 = no engine.
#define SND_FUEL_LOW 0.15f
#define SND_FUEL_OK 0.20f
typedef struct { int uid, armed; } SndFuel;
int snd_fuel_step(SndFuel *f, int uid, float frac);   // 1 = beep now

// Start of a WAV file (mono, 16 bit, 44-byte header). 0 = fine.
int snd_wav_head(const uint8_t head[44], size_t fileSize, uint32_t *samples);

#endif
