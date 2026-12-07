// test_flip.c - cat2 (2026-12-07): the builder FLIP button turns a stack part upside down (vertical
// mirror). Covers: which parts may flip (rule table), a flipped adapter has the geometry of the matching
// FLARE part (side-attach surface, size label), and the load-side compat (old left-right flips on stack
// parts are cleared when FLIP_VERT_LIVE is on: text save < 5, QR < 6, world save < 10; new data keeps them).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "worldsave_fixture.h"
#include "../source/game/worldsave_fmt.h"
#include "../source/game/worldsave_int.h"
#include "sim/blueprint.h"
#include "sim/blueprint_qr.h"
#include "sim/part_class.h"
#include "sim/part_flip.h"

static Part mk(int def, int flip) {
    Part p;
    memset(&p, 0, sizeof p);
    p.def = (uint8_t)def;
    p.flip = (uint8_t)flip;
    return p;
}

// ---- the rule table ----

TEST(flip_rule_allows_the_plain_stack_parts) {
    static const int ok[] = { P_TANK_1x1, P_TANK_2x2, P_TANK_3L, P_ADAPTER_10, P_ADAPTER_21, P_ADAPTER_32, P_ADAPTER_31,
                              P_BATT_1, P_BATT_2, P_MONO_1, P_ORE_1, P_GAS_TANK };
    unsigned k;
    for (k = 0; k < sizeof ok / sizeof ok[0]; k++) {
        CHECK_MSG(part_flip_ok(ok[k]), "%s must flip", g_parts[ok[k]].name);
        CHECK(part_flip_refusal(ok[k]) == NULL);
    }
}

TEST(flip_rule_refuses_one_node_side_and_fronted_parts) {
    static const int no[] = { P_POD1, P_PROBE, P_NOSE_1, P_NOSE_0, P_CHUTE, P_CHUTE_BIG, P_DROGUE, P_FIN, P_FIN_S, P_WING_S,
                              P_FAIRING_SHELL, P_FAIRING_2, P_DECOUPLER_2, P_HEATSHIELD_2, P_LEGS, P_WHEEL, P_ROVER_WHEEL,
                              P_DOCK_1, P_ION_ENGINE, P_SRB_S, P_LIGHT_S, P_FLAG_MAST, P_LADDER, P_RCS_SINGLE, P_SIDESEP };
    unsigned k;
    for (k = 0; k < sizeof no / sizeof no[0]; k++) {
        CHECK_MSG(!part_flip_ok(no[k]), "%s must refuse", g_parts[no[k]].name);
        CHECK_MSG(part_flip_refusal(no[k]) != NULL && strlen(part_flip_refusal(no[k])) <= 30, "%s toast", g_parts[no[k]].name);
    }
    CHECK(!part_flip_ok(-1) && !part_flip_ok(P_COUNT) && part_flip_refusal(-1) != NULL);
}

// Each refusal names its own reason (the builder toasts it), so no rule can hide behind another.
TEST(flip_refusal_names_the_reason) {
    CHECK(!strcmp(part_flip_refusal(-1), "NOTHING TO FLIP"));
    CHECK(!strcmp(part_flip_refusal(P_COUNT), "NOTHING TO FLIP"));
    CHECK(!strcmp(part_flip_refusal(P_FIN), "SIDE PARTS FLIP BY SIDE"));
    CHECK(!strcmp(part_flip_refusal(P_WHEEL), "SIDE PARTS FLIP BY SIDE"));
    CHECK(!strcmp(part_flip_refusal(P_FAIRING_SHELL), "FAIRING HALVES CANNOT FLIP"));
    CHECK(!strcmp(part_flip_refusal(P_NOSE_1), "ONLY ONE END: NO FLIP"));
    CHECK(!strcmp(part_flip_refusal(P_CHUTE), "ONLY ONE END: NO FLIP"));
    CHECK(!strcmp(part_flip_refusal(P_PROBE), "THIS PART HAS A FRONT: NO FLIP"));
    CHECK(!strcmp(part_flip_refusal(P_DECOUPLER_2), "THIS PART HAS A FRONT: NO FLIP"));
    CHECK(!strcmp(part_flip_refusal(P_HEATSHIELD_2), "THIS PART HAS A FRONT: NO FLIP"));
}

// Whatever else the table says, these three never flip: side parts, shell halves, and any part with only one end.
TEST(flip_rule_never_for_side_shell_or_one_end) {
    int i, both = NODE_TOP | NODE_BOTTOM;
    for (i = 0; i < P_COUNT; i++) {
        const PartDef *d = &g_parts[i];
        if (!part_buildable(i)) continue;
        if ((d->nodes & (NODE_RADIAL | NODE_SHELL)) || (d->nodes & both) != both)
            CHECK_MSG(!part_flip_ok(i), "%s has a side / one-end node set but flips", d->name);
    }
}

TEST(flip_vflip_needs_the_flag_and_a_flippable_part) {
    Part a = mk(P_ADAPTER_10, 1), b = mk(P_ADAPTER_10, 0), c = mk(P_NOSE_1, 1), f = mk(P_FIN, 1);
    CHECK(part_vflip(&a) == 1);
    CHECK(part_vflip(&b) == 0);
    CHECK(part_vflip(&c) == 0);   // an old left-right flip on a cone: no meaning any more
    CHECK(part_vflip(&f) == 0);   // a side part's flip is its side, never upside down
}

// ---- a flipped adapter is the flare ----

static const int k_adapter[4] = { P_ADAPTER_10, P_ADAPTER_21, P_ADAPTER_32, P_ADAPTER_31 };
static const int k_flare[4] = { P_FLARE_01, P_FLARE_12, P_FLARE_23, P_FLARE_13 };

TEST(flip_adapter_dimensions_are_the_flare_upside_down) {
    int k;
    for (k = 0; k < 4; k++) {
        const PartDef *a = &g_parts[k_adapter[k]], *f = &g_parts[k_flare[k]];
        CHECK_NEAR(a->w, f->w, 1e-6);
        CHECK_NEAR(a->h, f->h, 1e-6);
        CHECK_NEAR(a->topW, f->botW, 1e-6);   // the one fact the whole mapping rests on
        CHECK_NEAR(a->botW, f->topW, 1e-6);
        CHECK_NEAR(a->dryMass, f->dryMass, 1e-6);
    }
}

TEST(flip_flipped_adapter_side_surface_equals_the_flare) {
    int k, s;
    static const float offs[5] = { -0.3f, -0.1f, 0.0f, 0.12f, 0.3f };
    static const float hs[3] = { 0.02f, 0.15f, 0.4f };
    for (k = 0; k < 4; k++) {
        Part up = mk(k_adapter[k], 0), down = mk(k_adapter[k], 1), fl = mk(k_flare[k], 0);
        float limit = g_parts[k_adapter[k]].h * 0.5f, spread = 0.0f;
        for (s = 0; s < 5; s++) {
            int j;
            float off = offs[s] * g_parts[k_adapter[k]].h / 0.5f;
            if (fabsf(off) > limit - 0.05f) off = off < 0.0f ? -(limit - 0.05f) : limit - 0.05f;
            for (j = 0; j < 3; j++) {
                float want = blueprint_part_side_hw(&fl, off, hs[j]), got = blueprint_part_side_hw(&down, off, hs[j]);
                CHECK_MSG(fabsf(got - want) <= 0.05f, "%s off %.2f h %.2f: flipped %.3f flare %.3f", g_parts[k_adapter[k]].name,
                          (double)off, (double)hs[j], (double)got, (double)want);
                spread += fabsf(blueprint_part_side_hw(&up, off, hs[j]) - want);
            }
        }
        CHECK_MSG(spread > 0.5f, "%s unflipped must differ from the flare (%.2f)", g_parts[k_adapter[k]].name, (double)spread);
    }
}

// The same through the real placement: a fin on a flipped adapter sits where it sits on the flare.
static float fin_root_x(int rootDef, int flip, float off) {
    Craft bp;
    int r, f;
    blueprint_clear(&bp);
    r = blueprint_place_root(&bp, rootDef);
    f = blueprint_attach(&bp, P_FIN, r, ATT_SIDE_R, off, 0);
    if (f < 0) return -999.0f;
    bp.parts[r].flip = (uint8_t)flip;
    blueprint_layout(&bp);
    return bp.parts[f].x - bp.parts[r].x;
}

TEST(flip_fin_on_flipped_adapter_matches_the_flare) {
    int k;
    for (k = 0; k < 4; k++) {
        float h = g_parts[k_adapter[k]].h, off, a, b, c;
        for (off = -0.25f * h; off <= 0.26f * h; off += 0.25f * h) {
            a = fin_root_x(k_flare[k], 0, off);
            b = fin_root_x(k_adapter[k], 1, off);
            c = fin_root_x(k_adapter[k], 0, off);
            CHECK_MSG(a > -900.0f && b > -900.0f, "%s attach failed", g_parts[k_adapter[k]].name);
            CHECK_MSG(fabsf(a - b) <= 0.05f, "%s off %.2f: flipped %.3f flare %.3f", g_parts[k_adapter[k]].name, (double)off,
                      (double)b, (double)a);
            if (k == 3 && off > 0.0f) CHECK(fabsf(a - c) > 0.1f);   // and the unflipped one really is elsewhere
        }
    }
}

TEST(flip_stack_neighbours_stay_flush_when_flipped) {
    int k;
    for (k = 0; k < 4; k++) {
        Craft bp;
        int r, t;
        blueprint_clear(&bp);
        r = blueprint_place_root(&bp, k_adapter[k]);
        t = blueprint_attach(&bp, P_TANK_1x1, r, ATT_TOP, 0.0f, 0);
        CHECK(t >= 0);
        if (t < 0) continue;
        bp.parts[r].flip = 1;
        blueprint_layout(&bp);
        CHECK_NEAR(bp.parts[t].y - bp.parts[r].y, (part_h(&bp.parts[r]) + part_h(&bp.parts[t])) * 0.5f, 1e-4);
        CHECK_NEAR(bp.parts[t].x, bp.parts[r].x, 1e-4);
    }
}

TEST(flip_size_label_swaps_top_and_bottom) {
    char a[48], b[48], c[48];
    int k;
    for (k = 0; k < 4; k++) {
        Part up = mk(k_adapter[k], 0), down = mk(k_adapter[k], 1), fl = mk(k_flare[k], 0);
        part_size_label(up.def, &up, a, (int)sizeof a);
        part_size_label(down.def, &down, b, (int)sizeof b);
        part_size_label(fl.def, &fl, c, (int)sizeof c);
        CHECK_MSG(strcmp(b, c) == 0, "%s flipped '%s' flare '%s'", g_parts[k_adapter[k]].name, b, c);
        CHECK_MSG(strcmp(a, b) != 0, "%s unflipped and flipped read the same '%s'", g_parts[k_adapter[k]].name, a);
    }
    {
        Part t = mk(P_TANK_2x2, 1), n = mk(P_TANK_2x2, 0);   // a symmetric part reads the same either way
        part_size_label(t.def, &t, a, (int)sizeof a);
        part_size_label(n.def, &n, b, (int)sizeof b);
        CHECK(strcmp(a, b) == 0);
    }
}

// ---- compat: old left-right stack flips are cleared on load (FLIP_VERT_LIVE is on since the format bumps) ----
// Every test below puts the live switch back to its build default (FLIP_VERT_LIVE) when it is done.

TEST(flip_legacy_switch_off_changes_nothing) {
    flip_set_live(0);
    CHECK(!flip_legacy_clear(FLIPSRC_TEXT, 1) && !flip_legacy_clear(FLIPSRC_TEXT, 4));
    CHECK(!flip_legacy_clear(FLIPSRC_QR, 2) && !flip_legacy_clear(FLIPSRC_QR, 5));
    CHECK(!flip_legacy_clear(FLIPSRC_WORLD, 1) && !flip_legacy_clear(FLIPSRC_WORLD, WSFMT_VERSION - 1));
    CHECK(flip_data_is_old(FLIPSRC_TEXT, 4) && !flip_data_is_old(FLIPSRC_TEXT, 5));   // the cut itself
    CHECK(flip_data_is_old(FLIPSRC_QR, 5) && !flip_data_is_old(FLIPSRC_QR, 6));
    flip_set_live(FLIP_VERT_LIVE);
}

TEST(flip_legacy_switch_on_clears_only_old_versions) {
    flip_set_live(1);
    CHECK(flip_legacy_clear(FLIPSRC_TEXT, 1) && flip_legacy_clear(FLIPSRC_TEXT, 4) && !flip_legacy_clear(FLIPSRC_TEXT, 5));
    // QR: format 6 is the first with upside-down parts (5 = patterned paint, still left-right flips)
    CHECK(FLIP_VERT_FIRST_QR == 6);
    CHECK(flip_legacy_clear(FLIPSRC_QR, 1) && flip_legacy_clear(FLIPSRC_QR, 4) && flip_legacy_clear(FLIPSRC_QR, 5) &&
          !flip_legacy_clear(FLIPSRC_QR, FLIP_VERT_FIRST_QR));
    CHECK(flip_legacy_clear(FLIPSRC_WORLD, 2) && flip_legacy_clear(FLIPSRC_WORLD, 9) && !flip_legacy_clear(FLIPSRC_WORLD, 10));
    CHECK(WSFMT_VERSION >= FLIP_VERT_FIRST_WSFMT);   // the writer is at or past the first new version (11 = launch site)
    flip_set_live(FLIP_VERT_LIVE);
}

TEST(flip_clear_stack_keeps_side_and_shell_flips) {
    Craft c;
    int r, f, sh;
    blueprint_clear(&c);
    r = blueprint_place_root(&c, P_TANK_2x2);
    f = blueprint_attach(&c, P_FIN, r, ATT_SIDE_L, 0.0f, 0);
    sh = blueprint_attach(&c, P_ADAPTER_21, r, ATT_TOP, 0.0f, 0);
    CHECK(f > 0 && sh > 0);
    c.parts[r].flip = 1;
    c.parts[f].flip = 1;
    c.parts[sh].flip = 1;
    CHECK(flip_clear_stack(&c) == 2);
    CHECK(c.parts[r].flip == 0 && c.parts[sh].flip == 0 && c.parts[f].flip == 1);
    CHECK(flip_clear_stack(&c) == 0);   // idempotent
}

// A tank, a flipped adapter above it and a fin with its side flip.
static void flip_design(Craft *bp, int *tank, int *adapter, int *fin) {
    blueprint_clear(bp);
    *tank = blueprint_place_root(bp, P_TANK_2x2);
    *adapter = blueprint_attach(bp, P_ADAPTER_21, *tank, ATT_TOP, 0.0f, 0);
    *fin = blueprint_attach(bp, P_FIN, *tank, ATT_SIDE_L, 0.0f, 0);   // a left fin: its flip (the side) is 1 by itself
    bp->parts[*tank].flip = 1;
    bp->parts[*adapter].flip = 1;
    CHECK(*fin > 0 && bp->parts[*fin].flip == 1);
}

// Overwrites the digit at the end of the first line "SKYTILLER_CRAFT <n>" (the columns of v4 and v5 are the
// same, so this turns a freshly written v5 file into a genuine v4 one). Returns 0 when it did.
static int text_set_version(const char *path, char from, char to) {
    static char buf[1 << 15];
    const char tag[] = "SKYTILLER_CRAFT ";
    FILE *f = fopen(path, "rb");
    size_t n, k = sizeof tag - 1;
    if (!f) return -1;
    n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    if (n <= k || memcmp(buf, tag, k) != 0 || buf[k] != from) return -1;
    buf[k] = to;
    f = fopen(path, "wb");
    if (!f) return -1;
    k = fwrite(buf, 1, n, f);
    fclose(f);
    return k == n ? 0 : -1;
}

TEST(flip_text_load_clears_old_stack_flips_only_when_live) {
    static Craft a, b;
    const char *path = "build/cat2_flip_text.txt";
    int t, ad, fn;
    flip_design(&a, &t, &ad, &fn);
    strcpy(a.name, "FLIPT");
    CHECK(blueprint_save(&a, path) == 0);
    // the writer now uses text version 5 for a design with a flipped part: stack flips are kept
    flip_set_live(1);
    CHECK(blueprint_load(&b, path) == 0);
    CHECK_MSG(b.parts[t].flip == 1 && b.parts[ad].flip == 1 && b.parts[fn].flip == 1, "v5 flips %d %d %d", b.parts[t].flip,
              b.parts[ad].flip, b.parts[fn].flip);
    // the same file with its header turned into version 4 is what the old game wrote: a left-right mirror, cleared
    CHECK(text_set_version(path, '5', '4') == 0);
    flip_set_live(0);
    CHECK(blueprint_load(&b, path) == 0);
    CHECK(b.parts[t].flip == 1 && b.parts[ad].flip == 1 && b.parts[fn].flip == 1);   // switch off: unchanged
    flip_set_live(1);
    CHECK(blueprint_load(&b, path) == 0);
    CHECK_MSG(b.parts[t].flip == 0 && b.parts[ad].flip == 0, "stack flips %d %d", b.parts[t].flip, b.parts[ad].flip);
    CHECK(b.parts[fn].flip == 1);                                                     // the side survives
    flip_set_live(FLIP_VERT_LIVE);
    remove(path);
}

// ---- QR: a genuine old payload is a new one with the format nibble turned back and the CRC redone ----
// (an unpainted single-piece design has the same bit layout in formats 4, 5 and 6; format 3 has no painted bit).
static const char s_b45[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";

static int qr_b45_dec(const char *t, int len, uint8_t *o) {
    int n = 0, i, c;
    for (i = 0; i < len; i += 3) {
        unsigned v = 0, m = 1;
        for (c = 0; c < 3 && i + c < len; c++, m *= 45) v += (unsigned)(strchr(s_b45, t[i + c]) - s_b45) * m;
        if (len - i >= 3) o[n++] = (uint8_t)(v >> 8);
        o[n++] = (uint8_t)v;
    }
    return n;
}

static int qr_b45_enc(const uint8_t *d, int n, char *t) {
    int k = (int)strlen(BPQR_PREFIX), i, c;
    memcpy(t, BPQR_PREFIX, (size_t)k);
    for (i = 0; i < n; i += 2) {
        unsigned v = i + 1 < n ? d[i] * 256u + d[i + 1] : d[i];
        for (c = 0; c < (i + 1 < n ? 3 : 2); c++, v /= 45) t[k++] = s_b45[v % 45];
    }
    t[k] = 0;
    return k;
}

static void qr_set_crc(uint8_t *d, int n) {   // CRC-16/CCITT-FALSE over d[0..n-3]
    unsigned c = 0xFFFF;
    int i, k;
    for (i = 0; i < n - 2; i++) {
        c ^= (unsigned)d[i] << 8;
        for (k = 0; k < 8; k++) c = ((c << 1) ^ ((c & 0x8000) ? 0x1021u : 0u)) & 0xFFFFu;
    }
    d[n - 2] = (uint8_t)(c >> 8);
    d[n - 1] = (uint8_t)c;
}

// text -> the same design with the format nibble (the first 4 bits) set to `fmt`. Returns the new text length.
static int qr_with_format(const char *text, int n, int fmt, char *out) {
    static uint8_t raw[BPQR_TEXT_MAX];
    int k = (int)strlen(BPQR_PREFIX), nb = qr_b45_dec(text + k, n - k, raw);
    raw[0] = (uint8_t)((raw[0] & 0x0F) | (fmt << 4));
    qr_set_crc(raw, nb);
    return qr_b45_enc(raw, nb, out);
}

static int qr_format_of(const char *text, int n) {
    static uint8_t raw[BPQR_TEXT_MAX];
    int k = (int)strlen(BPQR_PREFIX);
    return qr_b45_dec(text + k, n - k, raw) > 0 ? raw[0] >> 4 : -1;
}

TEST(flip_qr_unpack_clears_old_stack_flips_only_when_live) {
    static Craft a, b;
    static char text[BPQR_TEXT_MAX], old[BPQR_TEXT_MAX];
    int t, ad, fn, n, m, fmt;
    flip_design(&a, &t, &ad, &fn);
    n = bpqr_pack(&a, "FLIPQ", text, (int)sizeof text);
    CHECK(n > 0);
    CHECK_MSG(qr_format_of(text, n) == FLIP_VERT_FIRST_QR, "a flipped design packs as format %d", qr_format_of(text, n));
    // new data: the flips survive with the switch on (and off)
    flip_set_live(1);
    CHECK(bpqr_unpack(text, n, &b) == 0);
    CHECK_MSG(b.parts[t].flip == 1 && b.parts[ad].flip == 1 && b.parts[fn].flip == 1, "flips %d %d %d (n %d parts %d)",
              b.parts[t].flip, b.parts[ad].flip, b.parts[fn].flip, n, b.nparts);
    flip_set_live(0);
    CHECK(bpqr_unpack(text, n, &b) == 0);
    CHECK(b.parts[t].flip == 1 && b.parts[ad].flip == 1 && b.parts[fn].flip == 1);
    // an old game's code (formats 4 and 5 carry the same bits as 6 for an unpainted design): left-right mirrors
    for (fmt = 4; fmt < FLIP_VERT_FIRST_QR; fmt++) {
        m = qr_with_format(text, n, fmt, old);
        CHECK(m > 0 && qr_format_of(old, m) == fmt);
        flip_set_live(0);
        CHECK(bpqr_unpack(old, m, &b) == 0);
        CHECK_MSG(b.parts[t].flip == 1 && b.parts[ad].flip == 1, "format %d, switch off: flips %d %d", fmt, b.parts[t].flip,
                  b.parts[ad].flip);
        flip_set_live(1);
        CHECK(bpqr_unpack(old, m, &b) == 0 && b.nparts == a.nparts);
        CHECK_MSG(b.parts[t].flip == 0 && b.parts[ad].flip == 0, "format %d: stack flips %d %d", fmt, b.parts[t].flip,
                  b.parts[ad].flip);
        CHECK_MSG(b.parts[fn].flip == 1, "format %d: the side flip must survive", fmt);   // the side survives
    }
    flip_set_live(FLIP_VERT_LIVE);
}

// ---- world save: a version 9 save is made with the payload writer at version 9, and the header version
// word (bytes 4..7) is what tells the loader "an old game wrote this" ----
static int world_stack_flips(const World *w, const Craft *bp) {
    int i, k, n = 0;
    for (k = 0; k < WORLD_MAX_CRAFTS; k++)
        for (i = 0; i < w->crafts[k].nparts; i++) n += w->crafts[k].parts[i].flip != 0;
    for (i = 0; i < bp->nparts; i++) n += bp->parts[i].flip != 0;
    return n;
}

static uint32_t flip_fnv32(const unsigned char *p, size_t n) {
    uint32_t h = 2166136261u;
    size_t i;
    for (i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

// A world save as an older game wrote it: the payload at that version (wsio_payload skips what came later), then the header.
static size_t old_world_save(unsigned char *buf, size_t cap, World *w, Craft *bp, int ver) {
    WsIo s;
    memset(&s, 0, sizeof s);
    s.cap = (size_t)-1;
    s.ver = ver;
    wsio_payload(&s, bp, w);
    if (s.err || WSH_SIZE + s.n > cap) return 0;
    memset(buf, 0, WSH_SIZE);
    memcpy(buf, "SKYW", 4);
    ws_put32(buf + 4, (uint32_t)ver);
    ws_put32(buf + 20, (uint32_t)s.n);
    memset(&s, 0, sizeof s);
    s.p = buf + WSH_SIZE;
    s.cap = cap - WSH_SIZE;
    s.ver = ver;
    wsio_payload(&s, bp, w);
    if (s.err) return 0;
    ws_put32(buf + 24, flip_fnv32(buf + WSH_SIZE, s.n));
    return WSH_SIZE + s.n;
}

TEST(flip_world_load_clears_old_stack_flips_only_when_live) {
    static World w, got;
    static Craft bp, gbp;
    static unsigned char buf[1 << 18];
    char name[WSFMT_NAME_LEN];
    size_t n;
    int i, k, radial = 0, written, keptNew, keptOffOld, keptOld;
    wsfix_fill(&w, &bp);
    for (k = 0; k < 4; k++)
        for (i = 0; i < w.crafts[k].nparts; i++) w.crafts[k].parts[i].flip = 1;
    for (i = 0; i < bp.nparts; i++) bp.parts[i].flip = 1;
    CHECK(wsfmt_encoded_size(&w, &bp) <= sizeof buf);
    n = wsfmt_encode(&w, &bp, "FLIPW", buf, sizeof buf);
    CHECK(n > 0 && buf[4] == WSFMT_VERSION && buf[4] >= FLIP_VERT_FIRST_WSFMT);   // the writer is at or past the new version
    // new data (version 10): every flip is kept with the switch on
    flip_set_live(1);
    CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
    keptNew = world_stack_flips(&got, &gbp);
    written = world_stack_flips(&w, &bp);
    CHECK_MSG(keptNew == written && written > 0, "%d of %d flips kept from a version-%d world save", keptNew, written,
              WSFMT_VERSION);
    // the same world written as version 9 (the payload without the later fields, header and checksum to match)
    n = old_world_save(buf, sizeof buf, &w, &bp, FLIP_VERT_FIRST_WSFMT - 1);
    CHECK(n > 0);
    flip_set_live(0);
    CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
    keptOffOld = world_stack_flips(&got, &gbp);
    CHECK_MSG(keptOffOld == written, "switch off: %d of %d flips kept", keptOffOld, written);
    flip_set_live(1);
    CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
    keptOld = world_stack_flips(&got, &gbp);
    for (k = 0; k < 4; k++)
        for (i = 0; i < got.crafts[k].nparts; i++) {
            const Part *p = &got.crafts[k].parts[i];
            if (g_parts[p->def].nodes & (NODE_RADIAL | NODE_SHELL)) radial += p->flip;
        }
    CHECK_MSG(keptOld == 0, "%d stack flips left in a version-%d world save", keptOld, FLIP_VERT_FIRST_WSFMT - 1);
    CHECK(radial == 0);   // the fixture holds no side parts: nothing to keep here
    flip_set_live(FLIP_VERT_LIVE);
}
