// audio.c - see audio.h. Sounds are 16-bit mono files in romfs:/snd, read once at the start
// into linear memory (the sound chip reads them there). Channels: 0 engine, 1 music, 2.. effects.
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "log.h"
#include "timing.h"

enum { CH_ENGINE = 0, CH_MUSIC = 1, CH_FX = 2, CH_COUNT = CH_FX + SND_VOICES };

typedef struct {
    s16 *pcm;        // linear memory, NULL = not loaded
    u32 n;
} Clip;

typedef struct {     // one of the two endless sounds
    int id, ch;
    bool on;
    float gain, sent, rate;
    ndspWaveBuf buf;
} Loop;

static bool s_ok, s_asleep, s_woke;
static const char *s_why = "SOUND IS NOT STARTED";
static Clip s_clip[SND_COUNT];
static ndspWaveBuf s_fxbuf[SND_VOICES];
static SndVoices s_voices;
static Loop s_engine = { .id = SND_ENGINE, .ch = CH_ENGINE, .rate = 1.0f };
static Loop s_music = { .id = SND_MUSIC, .ch = CH_MUSIC, .rate = 1.0f };
static float s_engWant, s_engRate = 1.0f;
static bool s_engFed;
static float s_volSound, s_volMusic;
static double s_last = -1.0;
static aptHookCookie s_hook;
#ifdef AUTOTEST
static u64 s_ticks, s_ticksMax;
static u32 s_frames, s_plays;
#endif

// The sound driver stops and restarts the chip itself round HOME and sleep; here only the
// game's own side: nothing is started meanwhile, and the engine fades in afresh afterwards.
static void apt_cb(APT_HookType t, void *arg)
{
    (void)arg;
    if (t == APTHOOK_ONSUSPEND || t == APTHOOK_ONSLEEP) s_asleep = true;
    if (t == APTHOOK_ONRESTORE || t == APTHOOK_ONWAKEUP) { s_asleep = false; s_woke = true; }
}

static bool load_clip(int id)
{
    char path[48];
    u8 head[44];
    u32 n = 0;
    Clip *c = &s_clip[id];
    snprintf(path, sizeof path, "romfs:/snd/%s.wav", g_snd_defs[id].file);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    bool ok = size > 44 && fread(head, 1, 44, f) == 44 && snd_wav_head(head, (size_t)size, &n) == 0;
    s16 *pcm = ok ? linearAlloc(n * 2) : NULL;
    if (pcm && fread(pcm, 2, n, f) == n) {
        DSP_FlushDataCache(pcm, n * 2);
        c->pcm = pcm;
        c->n = n;
    } else if (pcm) {
        linearFree(pcm);
    }
    fclose(f);
    return c->pcm != NULL;
}

static void channel(int ch, float rate)
{
    ndspChnReset(ch);
    ndspChnSetInterp(ch, NDSP_INTERP_LINEAR);
    ndspChnSetRate(ch, SND_RATE * rate);
    ndspChnSetFormat(ch, NDSP_FORMAT_MONO_PCM16);
}

static void set_gain(int ch, float g)
{
    float mix[12] = { g, g };
    ndspChnSetMix(ch, mix);
}

#ifdef AUTOTEST
// The emulator has no sound program on its card. A script with "snd dsp" in it gets a stand-in
// (the emulator does not run it), so both ways are tested.
static void fake_component(void)
{
    static u8 dummy[0x400];
    FILE *f = fopen("sdmc:/skytiller/autotest.txt", "rb");
    char line[128];
    bool want = false;
    while (f && fgets(line, sizeof line, f)) want = want || strstr(line, "snd dsp");
    if (f) fclose(f);
    if (want) ndspUseComponent(dummy, sizeof dummy, 0xFF, 0xFF);
}
#endif

void audio_init(void)
{
#ifdef AUTOTEST
    fake_component();
#endif
    u64 t0 = svcGetSystemTick();
    Result rc = ndspInit();
    if (R_FAILED(rc)) {
        s_why = R_SUMMARY(rc) == RS_NOTFOUND ? "NO SOUND: DSPFIRM.CDC IS NOT ON THE SD CARD"
                                             : "NO SOUND: THE SOUND CHIP DID NOT START";
        log_printf("snd: off, ndspInit 0x%08lX", (unsigned long)rc);
        return;
    }
    u32 before = linearSpaceFree();
    int n = 0;
    for (int i = 0; i < SND_COUNT; i++) {
        if (load_clip(i)) n++;
        else log_printf("snd: %s missing or no memory", g_snd_defs[i].file);
    }
    if (!n) {
        s_why = "NO SOUND: THE SOUND FILES DID NOT LOAD";
        ndspExit();
        return;
    }
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    snd_voices_init(&s_voices);
    aptHook(&s_hook, apt_cb, NULL);
    s_ok = true;
    s_why = NULL;
    log_printf("snd: on, %d of %d sounds, %lu KB, linear free %lu KB, %lu ms", n, SND_COUNT,
               (unsigned long)((before - linearSpaceFree()) / 1024), (unsigned long)(linearSpaceFree() / 1024),
               (unsigned long)((svcGetSystemTick() - t0) / (SYSCLOCK_ARM11 / 1000)));
}

void audio_shutdown(void)
{
    if (!s_ok) return;
    s_ok = false;
    aptUnhook(&s_hook);
    for (int i = 0; i < CH_COUNT; i++) ndspChnWaveBufClear(i);
    ndspExit();
    for (int i = 0; i < SND_COUNT; i++) {
        if (s_clip[i].pcm) linearFree(s_clip[i].pcm);
        s_clip[i].pcm = NULL;
    }
}

const char *audio_why_not(void) { return s_why; }

void audio_set_volume(int sound, int music)
{
    s_volSound = snd_vol_gain(sound);
    s_volMusic = snd_vol_gain(music);
}

static void queue(int ch, int id, ndspWaveBuf *b, bool loop)
{
    memset(b, 0, sizeof *b);
    b->data_pcm16 = s_clip[id].pcm;
    b->nsamples = s_clip[id].n;
    b->looping = loop;
    ndspChnWaveBufAdd(ch, b);
}

void audio_play(int id, float gain)
{
    if (!s_ok || s_asleep || id < 0 || id >= SND_FX_COUNT || !s_clip[id].pcm) return;
    float g = gain * g_snd_defs[id].gain * s_volSound;
    if (g < 0.004f) return;
    int v = snd_voice_take(&s_voices, id, (float)s_clip[id].n / SND_RATE);
    if (v < 0) return;
    channel(CH_FX + v, 1.0f);   // the reset stops whatever it played
    set_gain(CH_FX + v, g);
    queue(CH_FX + v, id, &s_fxbuf[v], false);
#ifdef AUTOTEST
    s_plays++;
    log_printf("snd: play %s voice %d gain %.2f", g_snd_defs[id].file, v, (double)g);
#endif
}

void audio_engine(float gain, float rate)
{
    s_engWant = gain;
    s_engRate = rate;
    s_engFed = true;
}

// One endless sound: starts it, stops it at zero, sends only what changed.
static void run_loop(Loop *l, float want, float rate, float dt, float perSec)
{
    if (!s_clip[l->id].pcm) return;
    l->gain = snd_fade(l->gain, want * g_snd_defs[l->id].gain, dt, perSec);
    bool lost = l->on && (l->buf.status == NDSP_WBUF_DONE || l->buf.status == NDSP_WBUF_FREE);
    if (l->on && (l->gain <= 0.0f || lost)) {
        ndspChnWaveBufClear(l->ch);
        l->on = false;
        log_printf("snd: %s %s", g_snd_defs[l->id].file, lost ? "lost, started again" : "stopped");
    }
    if (!l->on && l->gain > 0.0f) {
        channel(l->ch, rate);
        l->rate = rate;
        set_gain(l->ch, l->sent = l->gain);
        queue(l->ch, l->id, &l->buf, true);
        l->on = true;
        log_printf("snd: %s started", g_snd_defs[l->id].file);
    }
    if (!l->on) return;
    if (l->gain != l->sent) set_gain(l->ch, l->sent = l->gain);
    if (rate > l->rate + 0.01f || rate < l->rate - 0.01f) ndspChnSetRate(l->ch, SND_RATE * (l->rate = rate));
}

void audio_frame(void)
{
    if (!s_ok || s_asleep) return;
#ifdef AUTOTEST
    u64 t0 = svcGetSystemTick();
#endif
    double now = timing_seconds();
    float dt = s_last < 0.0 ? 0.0f : (float)(now - s_last);
    if (dt > 0.1f) dt = 0.1f;
    s_last = now;
    if (s_woke) {   // back from HOME or sleep: the engine starts from silence
        s_woke = false;
        s_engine.gain = 0.0f;
    }
    run_loop(&s_engine, s_engFed ? s_engWant * s_volSound : 0.0f, s_engRate, dt, 4.0f);
    run_loop(&s_music, s_volMusic, 1.0f, dt, 0.4f);
    s_engFed = false;
    snd_voices_step(&s_voices, dt);
#ifdef AUTOTEST
    u64 d = svcGetSystemTick() - t0;
    s_ticks += d;
    if (d > s_ticksMax) s_ticksMax = d;
    s_frames++;
#endif
}

#ifdef AUTOTEST
bool audio_cmd(const char *text)
{
    if (strncmp(text, "snd ", 4) != 0) return false;
    text += 4;
    if (strncmp(text, "dsp", 3) == 0) return true;   // only looked for by fake_component()
    if (strncmp(text, "play ", 5) == 0) audio_play(atoi(text + 5), 1.0f);
    else if (strcmp(text, "suspend") == 0) apt_cb(APTHOOK_ONSUSPEND, NULL);
    else if (strcmp(text, "resume") == 0) apt_cb(APTHOOK_ONRESTORE, NULL);
    else if (strcmp(text, "state") == 0) {
        double us = (double)SYSCLOCK_ARM11 / 1e6;
        if (!s_ok) { log_printf("snd: state off (%s)", s_why); return true; }
        log_printf("snd: state engine %d gain %.3f rate %.2f pos %lu  music %d gain %.3f pos %lu  plays %lu  dropped %lu",
                   s_engine.on, (double)s_engine.gain, (double)s_engine.rate, (unsigned long)ndspChnGetSamplePos(CH_ENGINE),
                   s_music.on, (double)s_music.gain, (unsigned long)ndspChnGetSamplePos(CH_MUSIC), (unsigned long)s_plays,
                   (unsigned long)ndspGetDroppedFrames());
        log_printf("snd: state cost per frame avg %.1f us, worst %.1f us, %lu frames, dsp frames %lu",
                   s_frames ? (double)s_ticks / s_frames / us : 0.0, (double)s_ticksMax / us, (unsigned long)s_frames,
                   (unsigned long)ndspGetFrameCount());
        for (int i = 0; i < SND_VOICES; i++)
            if (s_voices.left[i] > 0.0f)
                log_printf("snd: state voice %d %s playing %d pos %lu left %.2f s", i, g_snd_defs[s_voices.id[i]].file,
                           ndspChnIsPlaying(CH_FX + i), (unsigned long)ndspChnGetSamplePos(CH_FX + i),
                           (double)s_voices.left[i]);
    } else return false;
    return true;
}
#else
bool audio_cmd(const char *text) { (void)text; return false; }
#endif
