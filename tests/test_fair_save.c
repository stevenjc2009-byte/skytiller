// test_fair_save.c - world saves and fairings / resized tanks (2026-12-02, format v4): a version-3
// buffer holding the old one-part fairing (Part.aux = shell height, PS_HALF = a flying half)
// loads as base + two shell halves of that height, the design's fairing fitted to its payload;
// a version-4 save keeps tank sizes, fill and shell sizes. The format .c files are compiled in
// test_worldsave.c; this file only calls them.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/fairing.h"
#include "game/worldsave_int.h"

static uint32_t fair_fnv(const unsigned char *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

// Writes w + bp the way a version-`ver` file stored them (header + payload). Caller frees.
static unsigned char *encode_ver(World *w, Craft *bp, int ver, size_t *n) {
    WsIo s;
    unsigned char *o;
    memset(&s, 0, sizeof s);
    s.cap = SIZE_MAX;
    s.ver = ver;
    wsio_payload(&s, bp, w);
    *n = WSH_SIZE + s.n;
    o = (unsigned char *)calloc(1, *n);
    if (!o) return NULL;
    memcpy(o, "SKYW", 4);
    ws_put32(o + 4, (uint32_t)ver);
    ws_put32(o + 20, (uint32_t)(*n - WSH_SIZE));
    strcpy((char *)o + WSH_NAME, "OLD_FAIR");
    memset(&s, 0, sizeof s);
    s.p = o + WSH_SIZE;
    s.cap = *n - WSH_SIZE;
    s.ver = ver;
    wsio_payload(&s, bp, w);
    ws_put32(o + 24, fair_fnv(o + WSH_SIZE, s.n));
    return o;
}

static int count_def(const Craft *c, int def) {
    int i, n = 0;
    for (i = 0; i < c->nparts; i++) n += c->parts[i].def == def;
    return n;
}

// Probe / 2x2 tank / fairing base / 1x1 payload, no shell parts (the old fairing).
static void old_rocket(Craft *bp) {
    int probe, f;
    blueprint_clear(bp);
    probe = blueprint_place_root(bp, P_PROBE);
    blueprint_attach(bp, P_TANK_2x2, probe, ATT_BOTTOM, 0.0f, 0);
    f = blueprint_attach(bp, P_FAIRING_2, probe, ATT_TOP, 0.0f, 0);
    blueprint_attach(bp, P_TANK_1x1, f, ATT_TOP, 0.0f, 0);
    bp->parts[f].stage = 0;   // old designs staged the fairing part itself
}

TEST(fair_old_world_v3_upgrades_fairings) {
    static World w, got;
    static Craft bp, gbp;
    char name[WSFMT_NAME_LEN];
    size_t n;
    unsigned char *buf;
    int ci, f, l, r, pay, hc = -1, i;
    old_rocket(&bp);
    ci = tf_spawn(&w, &bp);
    f = tf_find(&w.crafts[ci], P_FAIRING_2);
    CHECK(f >= 0);
    if (f < 0) return;
    w.crafts[ci].parts[f].aux = 3.0f;            // its shell, 3 m tall
    w.crafts[ci].parts[f].stage = 1;
    for (i = 0; i < WORLD_MAX_CRAFTS && hc < 0; i++)
        if (!w.crafts[i].alive) hc = i;
    CHECK(hc >= 0);
    if (hc < 0) return;
    w.crafts[hc] = w.crafts[ci];                 // a flying half of an old fairing
    w.crafts[hc].kind = CRAFT_DEBRIS;
    w.crafts[hc].uid = 999;
    w.crafts[hc].nparts = 1;
    w.crafts[hc].parts[0] = w.crafts[ci].parts[f];
    w.crafts[hc].parts[0].parent = -1;
    w.crafts[hc].parts[0].state = PS_HALF;
    w.crafts[hc].parts[0].aux = 2.5f;
    w.crafts[hc].parts[0].flip = 1;
    buf = encode_ver(&w, &bp, 3, &n);
    CHECK(buf != NULL && buf[4] == 3);
    if (!buf) return;
    memset(&got, 0, sizeof got);
    memset(&gbp, 0, sizeof gbp);
    CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
    free(buf);
    // the flying craft: base + two 3 m halves taking over the base's stage
    const Craft *c = &got.crafts[ci];
    CHECK(c->alive && c->nparts == 6 && count_def(c, P_FAIRING_SHELL) == 2);
    f = tf_find(c, P_FAIRING_2);
    l = tf_find(c, P_FAIRING_SHELL);
    CHECK(f >= 0 && l >= 0);
    if (f < 0 || l < 0) return;
    r = fairing_twin(c, l);
    CHECK(r >= 0 && c->parts[l].parent == f && c->parts[r].parent == f);
    CHECK(c->parts[f].stage == -1 && c->parts[l].stage == 1 && c->parts[f].aux == 0.0f);
    CHECK_NEAR(part_h(&c->parts[l]), 3.0, 1e-4);
    CHECK_NEAR(part_w(&c->parts[l]) * 2.0f, part_w(&c->parts[f]), 1e-4);
    pay = tf_find(c, P_TANK_1x1);
    CHECK(pay >= 0 && (c->parts[pay].state & PS_SHIELDED));
    // the old flying half: now a shell part of its own, as tall as it was
    const Part *h = &got.crafts[hc].parts[0];
    CHECK(got.crafts[hc].nparts == 1 && h->def == P_FAIRING_SHELL && (h->state & PS_HALF));
    CHECK_NEAR(part_h(h), 2.5, 1e-4);
    CHECK(h->flip == 1 && h->stage == -1 && h->aux == 0.0f);
    // the design (no height stored): shell fitted over the payload
    CHECK(count_def(&gbp, P_FAIRING_SHELL) == 2);
    f = tf_find(&gbp, P_FAIRING_2);
    l = tf_find(&gbp, P_FAIRING_SHELL);
    CHECK(f >= 0 && l >= 0 && gbp.parts[f].stage == -1);
    if (f >= 0 && l >= 0) CHECK_NEAR(part_h(&gbp.parts[l]), fairing_fit_height(&gbp, f), 1e-4);
}

TEST(fair_world_v4_roundtrip_keeps_sizes) {
    static World w, got;
    static Craft bp, gbp;
    char name[WSFMT_NAME_LEN];
    size_t n;
    unsigned char *buf;
    int base, pay, l, t, ci, gt, gl;
    blueprint_clear(&bp);
    l = blueprint_place_root(&bp, P_PROBE);
    t = blueprint_attach(&bp, P_TANK_2x2, l, ATT_BOTTOM, 0.0f, 0);
    base = blueprint_attach(&bp, P_FAIRING_2, l, ATT_TOP, 0.0f, 0);
    pay = blueprint_attach(&bp, P_TANK_1x1, base, ATT_TOP, 0.0f, 0);
    l = blueprint_attach(&bp, P_FAIRING_SHELL, base, ATT_SIDE_L, 0.0f, 1);
    CHECK(t >= 0 && pay >= 0 && l >= 0);
    if (t < 0 || l < 0) return;
    part_set_size(&bp.parts[t], 1.2f, 6.5f);
    part_set_fill(&bp.parts[t], 0.4f);
    fairing_size_shell(&bp, l, 2.8f, 5.0f);
    blueprint_layout(&bp);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    n = wsfmt_encoded_size(&w, &bp);
    buf = (unsigned char *)malloc(n);
    CHECK(buf && wsfmt_encode(&w, &bp, "SIZED", buf, n) == n && buf[4] == WSFMT_VERSION);
    CHECK(WSFMT_VERSION >= WSFMT_V_SIZES);
    if (!buf) return;
    CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
    free(buf);
    CHECK(memcmp(&w.crafts[ci], &got.crafts[ci], sizeof got.crafts[ci]) == 0);
    CHECK(memcmp(&bp, &gbp, sizeof bp) == 0);
    gt = tf_find(&got.crafts[ci], P_TANK_2x2);
    gl = tf_find(&got.crafts[ci], P_FAIRING_SHELL);
    CHECK(gt >= 0 && gl >= 0 && count_def(&got.crafts[ci], P_FAIRING_SHELL) == 2);
    if (gt < 0 || gl < 0) return;
    CHECK_NEAR(part_w(&got.crafts[ci].parts[gt]), 1.2, 1e-5);
    CHECK_NEAR(part_h(&got.crafts[ci].parts[gt]), 6.5, 1e-5);
    CHECK_NEAR(part_fill_frac(&got.crafts[ci].parts[gt]), 0.4, 1e-5);
    CHECK_NEAR(part_h(&got.crafts[ci].parts[gl]), 5.0, 1e-5);
    CHECK_NEAR(part_w(&got.crafts[ci].parts[gl]), 1.4, 1e-5);
}
