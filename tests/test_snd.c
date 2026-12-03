// test_snd.c - sound: volumes, voice limits, fades, low fuel beep, the sound files themselves
// (source/core/snd_logic.c, romfs/snd) and which sounds a flight step makes
// (source/game/flight_snd_logic.c).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "core/snd_logic.h"
#include "sim/bodies.h"
#include "game/flight_snd_logic.c"

TEST(snd_volume_steps) {
    CHECK(snd_vol_gain(0) == 0.0f);
    CHECK(snd_vol_gain(SND_VOL_MAX) == 1.0f);
    for (int i = 1; i <= SND_VOL_MAX; i++) CHECK(snd_vol_gain(i) > snd_vol_gain(i - 1));
    CHECK(snd_vol_clamp(-3) == 0 && snd_vol_clamp(99) == SND_VOL_MAX && snd_vol_clamp(4) == 4);
    CHECK(snd_vol_gain(99) == 1.0f && snd_vol_gain(-5) == 0.0f);   // a broken settings file
    CHECK(snd_vol_gain(SND_VOL_SOUND) > 0.2f && snd_vol_gain(SND_VOL_SOUND) < 0.5f);   // moderate
    CHECK(snd_vol_gain(SND_VOL_MUSIC) * g_snd_defs[SND_MUSIC].gain < snd_vol_gain(SND_VOL_SOUND) * g_snd_defs[SND_ENGINE].gain);
}

TEST(snd_voice_gap_and_same_limit) {
    SndVoices v;
    snd_voices_init(&v);
    CHECK(snd_voice_take(&v, SND_TAP, 1.0f) >= 0);
    CHECK(snd_voice_take(&v, SND_TAP, 1.0f) < 0);     // same moment: one tap, not two
    snd_voices_step(&v, 0.05f);
    CHECK(snd_voice_take(&v, SND_TAP, 1.0f) >= 0);    // gap is over
    snd_voices_step(&v, 0.05f);
    CHECK(snd_voice_take(&v, SND_TAP, 1.0f) < 0);     // two already playing
    snd_voices_step(&v, 0.95f);
    CHECK(snd_voice_take(&v, SND_TAP, 1.0f) >= 0);    // they ended
    CHECK(snd_voice_take(&v, -1, 1.0f) < 0 && snd_voice_take(&v, SND_ENGINE, 1.0f) < 0);
    CHECK(snd_voice_take(&v, SND_THUD, 0.0f) < 0);
}

// All six busy with sounds of priority 2, voice 3 nearest to its end.
static void fill(SndVoices *v) {
    snd_voices_init(v);
    const int ids[SND_VOICES] = { SND_STAGE, SND_DECOUPLE, SND_CHUTE, SND_THUD, SND_SPLASH, SND_DOCK };
    for (int i = 0; i < SND_VOICES; i++) CHECK(snd_voice_take(v, ids[i], i == 3 ? 0.5f : 2.0f) == i);
}

TEST(snd_voice_steals_lowest) {
    SndVoices v;
    fill(&v);
    CHECK(snd_voice_take(&v, SND_TAP, 1.0f) < 0);              // less important: not played
    CHECK(v.since[SND_TAP] > 1.0f);                            // and does not count as started
    snd_voices_step(&v, 0.15f);
    CHECK(snd_voice_take(&v, SND_DECOUPLE, 1.0f) < 0);         // same importance: not played either
    CHECK(snd_voice_take(&v, SND_BOOM_BIG, 3.0f) == 3);        // more important: takes the one that ends first
    CHECK(v.id[3] == SND_BOOM_BIG && v.left[3] == 3.0f);
    fill(&v);
    v.id[5] = SND_TAP;
    CHECK(snd_voice_take(&v, SND_BEEP, 1.0f) == 5);            // the least important goes first
    v.left[0] = 0.0f;
    CHECK(snd_voice_take(&v, SND_BOOM_SMALL, 1.0f) == 0);      // a free voice before any stealing
}

TEST(snd_distance) {
    CHECK(snd_dist_gain(0.0) == 1.0f);
    CHECK(snd_dist_gain(100.0) > 0.8f);
    CHECK_NEAR(snd_dist_gain(250.0), 0.5, 0.001);
    CHECK(snd_dist_gain(1000.0) < 0.1f && snd_dist_gain(1000.0) > 0.0f);
    CHECK(snd_dist_gain(1.0e4) == 0.0f && snd_dist_gain(1.0e12) == 0.0f);
    CHECK(snd_dist_gain((double)NAN) == 0.0f);
}

TEST(snd_engine_follows_thrust_and_air) {
    CHECK(snd_engine_gain(0.0f, 1.0f) == 0.0f);
    CHECK(snd_engine_gain(25.0e3f, 1.0f) < snd_engine_gain(200.0e3f, 1.0f));
    CHECK(snd_engine_gain(200.0e3f, 1.0f) < snd_engine_gain(900.0e3f, 1.0f));
    CHECK(snd_engine_gain(200.0e3f, 0.0f) < snd_engine_gain(200.0e3f, 0.2f));
    CHECK(snd_engine_gain(200.0e3f, 0.2f) < snd_engine_gain(200.0e3f, 1.0f));
    CHECK(snd_engine_gain(200.0e3f, 0.0f) > 0.15f);         // still heard inside the hull
    CHECK(snd_engine_gain(1.0e9f, 5.0f) <= 1.0f);
    CHECK(snd_engine_rate(25.0e3f) > snd_engine_rate(900.0e3f));   // a big engine sounds deeper
    CHECK(snd_engine_rate(0.0f) <= 1.25f && snd_engine_rate(1.0e9f) >= 0.85f);
}

TEST(snd_fade_steps) {
    CHECK_NEAR(snd_fade(0.0f, 1.0f, 0.1f, 4.0f), 0.4, 1e-6);
    CHECK_NEAR(snd_fade(1.0f, 0.0f, 0.1f, 4.0f), 0.6, 1e-6);
    CHECK(snd_fade(0.1f, 0.0f, 0.1f, 4.0f) == 0.0f);        // reaches silence exactly
    CHECK(snd_fade(0.9f, 1.0f, 0.1f, 4.0f) == 1.0f);
}

TEST(snd_hit_loudness) {
    CHECK(snd_hit_gain(0.3f) == 0.0f && snd_hit_gain(-5.0f) == 0.0f && snd_hit_gain(NAN) == 0.0f);
    CHECK(snd_hit_gain(1.0f) > 0.2f && snd_hit_gain(1.0f) < snd_hit_gain(5.0f));
    CHECK(snd_hit_gain(50.0f) == 1.0f);
}

TEST(snd_fuel_beeps_once) {
    SndFuel f = { 0, 0 };
    CHECK(!snd_fuel_step(&f, 7, 0.10f));    // already low when first seen: no beep
    CHECK(!snd_fuel_step(&f, 7, 0.9f));
    CHECK(!snd_fuel_step(&f, 7, 0.16f));
    CHECK(snd_fuel_step(&f, 7, 0.149f));
    CHECK(!snd_fuel_step(&f, 7, 0.10f));    // once
    CHECK(!snd_fuel_step(&f, 7, 0.17f));    // a little more: not armed again
    CHECK(!snd_fuel_step(&f, 7, 0.10f));
    CHECK(!snd_fuel_step(&f, 7, 0.5f));     // refuelled
    CHECK(!snd_fuel_step(&f, 7, -1.0f));    // no engine
    CHECK(!snd_fuel_step(&f, 8, 0.10f));    // another craft
    CHECK(!snd_fuel_step(&f, 8, 0.5f) && snd_fuel_step(&f, 8, 0.0f));
}

// --- the files ---

static int16_t *wav(int id, uint32_t *n) {
    char path[64];
    uint8_t h[44];
    snprintf(path, sizeof path, "romfs/snd/%s.wav", g_snd_defs[id].file);
    FILE *f = fopen(path, "rb");
    CHECK_MSG(f != NULL, "%s missing", path);
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    size_t size = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    int ok = fread(h, 1, 44, f) == 44 && snd_wav_head(h, size, n) == 0;
    CHECK_MSG(ok, "%s: not a 16-bit mono 16000 Hz file", path);
    int16_t *p = ok ? malloc(*n * 2) : NULL;
    if (p && fread(p, 2, *n, f) != *n) { free(p); p = NULL; }
    fclose(f);
    return p;
}

TEST(snd_files_clean) {
    long total = 0;
    for (int id = 0; id < SND_COUNT; id++) {
        uint32_t n = 0;
        int16_t *p = wav(id, &n);
        if (!p) continue;
        int loop = id >= SND_FX_COUNT, peak = 0, step = 0;
        double best = 0.0, sum = 0.0;
        for (uint32_t i = 0; i < n; i++) {
            if (abs(p[i]) > peak) peak = abs(p[i]);
            if (i && abs(p[i] - p[i - 1]) > step) step = abs(p[i] - p[i - 1]);
            sum += (double)p[i] * p[i];
            if (i >= 1600) sum -= (double)p[i - 1600] * p[i - 1600];
            if (sum > best) best = sum;
        }
        double db = 10.0 * log10(best / (n < 1600 ? n : 1600) / (32768.0 * 32768.0));
        CHECK_MSG(peak < 32000, "%s clips: peak %d", g_snd_defs[id].file, peak);
        if (loop) {
            int seam = abs(p[0] - p[n - 1]);
            CHECK_MSG(seam <= step, "%s: jump %d where it starts again, largest inside %d", g_snd_defs[id].file, seam, step);
            CHECK_MSG(seam < 1311, "%s: seam %d", g_snd_defs[id].file, seam);   // 4 % of full scale
            CHECK_MSG(db > -19.0 && db < -12.0, "%s: %.1f dB", g_snd_defs[id].file, db);
        } else {
            CHECK_MSG(abs(p[0]) < 3300 && abs(p[n - 1]) < 100, "%s: starts %d ends %d", g_snd_defs[id].file, p[0], p[n - 1]);
            CHECK_MSG(n < 16000 * 4, "%s is long", g_snd_defs[id].file);
            if (id != SND_TAP) CHECK_MSG(db > -15.0 && db < -11.5, "%s: %.1f dB", g_snd_defs[id].file, db);
        }
        total += 44 + (long)n * 2;
        free(p);
    }
    CHECK_MSG(total > 500000 && total < 3000000, "all sounds %ld bytes", total);
}

TEST(snd_wav_head_refuses) {
    uint8_t h[44];
    uint32_t n = 0;
    FILE *f = fopen("romfs/snd/tap.wav", "rb");
    CHECK(f != NULL);
    if (!f) return;
    CHECK(fread(h, 1, 44, f) == 44);
    fseek(f, 0, SEEK_END);
    size_t size = (size_t)ftell(f);
    fclose(f);
    CHECK(snd_wav_head(h, size, &n) == 0 && n * 2 + 44 == size);
    CHECK(snd_wav_head(h, size - 2, &n) != 0);    // cut short
    CHECK(snd_wav_head(h, 20, &n) != 0);
    h[22] = 2;                                    // stereo
    CHECK(snd_wav_head(h, size, &n) != 0);
    h[22] = 1; h[25] = 0;                         // another speed
    CHECK(snd_wav_head(h, size, &n) != 0);
    h[25] = 0x3E; h[0] = 'X';
    CHECK(snd_wav_head(h, size, &n) != 0);
}

// --- a flight step ---

static World s_w;
static FlightEar s_ear;

static Craft *flying(void) {
    bodies_init();
    memset(&s_w, 0, sizeof s_w);
    s_w.time = 1000.0;
    Craft *c = &s_w.crafts[0];
    c->alive = 1;
    c->uid = 5;
    c->soi = BODY_EARTH;
    s_ear = (FlightEar){ BODY_EARTH, { 0.0, g_bodies[BODY_EARTH].radius + 1000.0 }, 1.0f };
    c->pos = v2d_add(body_pos(BODY_EARTH, s_w.time), s_ear.rel);
    c->vel = body_vel(BODY_EARTH, s_w.time);
    return c;
}

static void event(EventType t, double dx, float size) {
    WorldEvent *e = &s_w.events[s_w.nevents++];
    memset(e, 0, sizeof *e);
    e->type = t;
    e->t = s_w.time - 1.0;   // the Earth has moved since: the sound must not
    e->pos = v2d_add(v2d_add(body_pos(BODY_EARTH, e->t), s_ear.rel), v2d(dx, 0.0));
    e->size = size;
}

static FlightSnd run(FlightSndMem *m, int staged) {
    FlightSnd o;
    flight_snd_collect(&s_w, &s_ear, 0, staged, m, &o);
    s_w.nevents = 0;
    return o;
}

TEST(flightsnd_events) {
    static const struct { EventType t; int id; } k[] = {
        { EV_SEPARATE, SND_DECOUPLE }, { EV_CHUTE_OPEN, SND_CHUTE }, { EV_CHUTE_RIP, SND_CHUTE },
        { EV_CHUTE_CUT, SND_DECOUPLE }, { EV_DOCKED, SND_DOCK }, { EV_BURNUP, SND_BOOM_SMALL },
        { EV_SHATTER, SND_BOOM_SMALL }, { EV_EXPLODE, SND_BOOM_SMALL },
    };
    FlightSndMem m = { 0 };
    flying();
    for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++) {
        event(k[i].t, 0.0, 1.0f);
        FlightSnd o = run(&m, 0);
        for (int id = 0; id < SND_FX_COUNT; id++)
            CHECK_MSG((o.gain[id] > 0.4f) == (id == k[i].id) && (id == k[i].id || o.gain[id] == 0.0f),
                      "event %d sound %d gain %.2f", (int)k[i].t, id, (double)o.gain[id]);
    }
    event(EV_LANDED, 0.0, 1.0f);
    event(EV_GOAL, 0.0, 1.0f);
    FlightSnd o = run(&m, 0);
    for (int id = 0; id < SND_FX_COUNT; id++) CHECK(o.gain[id] == 0.0f);
    o = run(&m, 1);
    CHECK(o.gain[SND_STAGE] == 1.0f);
}

TEST(flightsnd_big_and_far_explosions) {
    FlightSndMem m = { 0 };
    flying();
    event(EV_EXPLODE, 0.0, 8.0f);
    FlightSnd o = run(&m, 0);
    CHECK(o.gain[SND_BOOM_BIG] == 1.0f && o.gain[SND_BOOM_SMALL] == 0.0f);
    for (int i = 0; i < FSND_BIG_N; i++) event(EV_EXPLODE, 0.0, 1.0f);   // a whole ship in small pieces
    o = run(&m, 0);
    CHECK(o.gain[SND_BOOM_BIG] == 1.0f && o.gain[SND_BOOM_SMALL] == 0.0f);
    event(EV_EXPLODE, 500.0, 1.0f);
    o = run(&m, 0);
    CHECK_NEAR(o.gain[SND_BOOM_SMALL], 0.2, 0.02);   // weaker from 500 m
    event(EV_EXPLODE, 5.0e5, 8.0f);
    o = run(&m, 0);
    CHECK(o.gain[SND_BOOM_BIG] == 0.0f);             // too far away to hear
}

TEST(flightsnd_engine) {
    FlightSndMem m = { 0 };
    Craft *c = flying();
    CHECK(run(&m, 0).engGain == 0.0f);
    c->thrustNow = 200.0e3f;
    float one = run(&m, 0).engGain;
    CHECK(one > 0.5f);
    s_w.crafts[1] = *c;                             // a second ship beside it is louder
    CHECK(run(&m, 0).engGain > one);
    s_w.crafts[1].pos.x += 5.0e4;                   // far off: not heard
    CHECK_NEAR(run(&m, 0).engGain, one, 1e-5);
    s_w.crafts[1].pos.x -= 5.0e4;
    s_w.crafts[1].alive = 0;
    CHECK_NEAR(run(&m, 0).engGain, one, 1e-5);
    s_ear.air = 0.0f;
    CHECK(run(&m, 0).engGain < one);
    s_w.warpIndex = WORLD_PHYS_WARP_MAX;
    CHECK(run(&m, 0).engGain > 0.0f);
    s_w.warpIndex = WORLD_PHYS_WARP_MAX + 1;        // faster than physics: silent
    CHECK(run(&m, 0).engGain == 0.0f);
}

TEST(flightsnd_touchdown) {
    FlightSndMem m = { 0 };
    Craft *c = flying();
    c->vel.y -= 5.0;
    FlightSnd o = run(&m, 0);
    CHECK(o.gain[SND_THUD] == 0.0f);
    c->grounded = 1;
    c->vel = body_vel(BODY_EARTH, s_w.time);        // stopped by the ground: last step's speed counts
    o = run(&m, 0);
    CHECK_NEAR(o.gain[SND_THUD], snd_hit_gain(5.0f), 0.01);
    CHECK(o.gain[SND_SPLASH] == 0.0f);
    CHECK(run(&m, 0).gain[SND_THUD] == 0.0f);       // only on first touch
    c->vel.y -= 5.0;                                // bouncing on its legs, never off the ground
    run(&m, 0);
    CHECK(run(&m, 0).gain[SND_THUD] == 0.0f);
    c->vel.y += 5.0;
    c->grounded = 0;
    c->vel.y += 5.0;                                // taking off
    run(&m, 0);
    c->grounded = 1;                                // a foot scrapes while going up
    CHECK(run(&m, 0).gain[SND_THUD] == 0.0f);
    c->grounded = 0;
    c->vel.y -= 10.0;
    run(&m, 0);
    c->grounded = c->floating = 1;
    o = run(&m, 0);
    CHECK(o.gain[SND_SPLASH] > 0.4f && o.gain[SND_THUD] == 0.0f);
    c->grounded = c->floating = 0;
    run(&m, 0);
    c->grounded = 1;
    c->uid = 6;                                     // the view changed to a craft that stands
    CHECK(run(&m, 0).gain[SND_THUD] == 0.0f);
}
