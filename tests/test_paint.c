// test_paint.c - rocket paint (NEW-9): the values, and that it is kept by the world save, design
// text, QR code, network craft bytes and builder edits - and that unpainted data is as before.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "paint_fixture.h"
#include "net/net_craft.h"
#include "net/net_proto.h"
#include "sim/blueprint.h"
#include "sim/blueprint_edit.h"
#include "sim/blueprint_qr.h"
#include "sim/paint.h"
#include "sim/undo.h"
#include "../source/game/demo.h"
#include "../source/game/worldsave_fmt.h"

static World s_w, s_got, s_want;
static Craft s_bp, s_gbp, s_wbp, s_a, s_b, s_held;
static uint8_t s_net[NET_MSG_MAX];
static char s_text[BPQR_TEXT_MAX];

// Every legal value in turn.
static uint8_t paint_n(int i) {
    int v = 1 + i % 15;
    return (uint8_t)(v == PAINT_STRIPE ? 0 : v);
}
static void paint_all(Craft *c) {
    for (int i = 0; i < c->nparts; i++) c->parts[i].paint = paint_n(i);
}
static int paint_same(const Craft *a, const Craft *b) {
    if (a->nparts != b->nparts) return 0;
    for (int i = 0; i < a->nparts; i++)
        if (a->parts[i].paint != b->parts[i].paint) return 0;
    return 1;
}
static int unpainted(const Craft *c) {
    for (int i = 0; i < c->nparts; i++)
        if (c->parts[i].paint) return 0;
    return 1;
}

TEST(paint_values_and_range) {
    // since pattern ids (paint.h): every old value as before, and the pattern values 16..47 (test_paint_pattern.c)
    for (unsigned v = 0; v < 16; v++) CHECK_MSG(paint_ok(v) == (v <= 7 || (v >= 9 && v <= 15)), "value %u", v);
    for (unsigned v = 48; v < 256; v++) CHECK_MSG(!paint_ok(v), "value %u", v);
    CHECK(paint_color(13) == 5 && paint_stripe(13) && !paint_stripe(5));
}

TEST(paint_burns_pale_with_heat) {
    int cold[3], warm[3], hot[3], mid[3], gone[3];
    paint_rgb(5, 0.0f, cold);   // blue
    paint_rgb(5, 0.4f, warm);
    paint_rgb(5, 0.55f, mid);
    paint_rgb(5, 0.7f, hot);
    paint_rgb(5, 1.0f, gone);
    CHECK(cold[0] < 150 && cold[2] > 200 && warm[0] == cold[0]);   // cool: really blue
    CHECK(mid[0] > cold[0] + 40 && mid[0] < 215);                  // half way: paler
    for (int i = 0; i < 3; i++) CHECK(hot[i] == 255 && gone[i] == 255);   // glowing: as a bare part
}

// ---- world save -----------------------------------------------------------

static size_t file_in(const char *path, unsigned char *buf, size_t cap) {
    FILE *f = fopen(path, "rb");
    size_t n = f ? fread(buf, 1, cap, f) : 0;
    if (f) fclose(f);
    return n;
}

static void check_old_craft(const Craft *got, const Craft *want) {
    CHECK(got->nparts == want->nparts && got->been == want->been);
    CHECK(strcmp(got->ships[0].name, want->ships[0].name) == 0);
    for (int i = 0; i < want->nparts && i < got->nparts; i++) {
        const Part *p = &got->parts[i], *q = &want->parts[i];
        CHECK(p->paint == 0);
        CHECK(p->def == q->def && p->parent == q->parent && p->x == q->x && p->y == q->y && p->fuel == q->fuel &&
              p->attOff == q->attOff && p->sizeW == q->sizeW && p->emptyFrac == q->emptyFrac &&
              p->seated == q->seated && p->ship == q->ship);
    }
}

TEST(paint_save_v7_file_loads_unpainted) {
    static unsigned char buf[40000];
    size_t n = file_in("tests/fixtures/paint_worldsave_v7.sav", buf, sizeof buf);
    char name[WSFMT_NAME_LEN];
    CHECK(n == 11191 && buf[4] == 7 && WSFMT_VERSION >= 8);
    paintfix_fill(&s_want, &s_wbp);
    memset(&s_got, 0xA5, sizeof s_got);
    memset(&s_gbp, 0xA5, sizeof s_gbp);
    CHECK(wsfmt_decode(buf, n, &s_got, &s_gbp, name) == WSF_OK);
    CHECK(strcmp(name, "FIX_DESIGN") == 0);
    check_old_craft(&s_gbp, &s_wbp);
    for (int k = 0; k < WORLD_MAX_CRAFTS; k++)
        if (s_want.crafts[k].nparts > 1) check_old_craft(&s_got.crafts[k], &s_want.crafts[k]);
}

TEST(paint_save_round_trip_and_range) {
    static unsigned char buf[40000];
    char name[WSFMT_NAME_LEN];
    paintfix_fill(&s_w, &s_bp);
    paint_all(&s_bp);
    int painted = 0;
    for (int k = 0; k < WORLD_MAX_CRAFTS; k++) {
        paint_all(&s_w.crafts[k]);
        painted += s_w.crafts[k].nparts;
    }
    CHECK(painted > 5 && s_bp.nparts > 5);
    size_t n = wsfmt_encode(&s_w, &s_bp, "G", buf, sizeof buf);
    CHECK(n > 0 && buf[4] == WSFMT_VERSION);
    CHECK(wsfmt_decode(buf, n, &s_got, &s_gbp, name) == WSF_OK);
    CHECK(paint_same(&s_bp, &s_gbp));
    for (int k = 0; k < WORLD_MAX_CRAFTS; k++)
        if (s_w.crafts[k].nparts > 0) CHECK(paint_same(&s_w.crafts[k], &s_got.crafts[k]));
    static const uint8_t bad[] = { PAINT_STRIPE, 16, 255 };
    for (int b = 0; b < 3; b++) {
        paintfix_fill(&s_w, &s_bp);
        s_bp.parts[1].paint = bad[b];
        n = wsfmt_encode(&s_w, &s_bp, "G", buf, sizeof buf);
        CHECK_MSG(n > 0 && wsfmt_decode(buf, n, &s_got, &s_gbp, name) == WSF_RANGE, "design paint %d", bad[b]);
        paintfix_fill(&s_w, &s_bp);
        s_w.crafts[s_w.active].parts[1].paint = bad[b];
        n = wsfmt_encode(&s_w, &s_bp, "G", buf, sizeof buf);
        CHECK_MSG(n > 0 && wsfmt_decode(buf, n, &s_got, &s_gbp, name) == WSF_RANGE, "craft paint %d", bad[b]);
    }
}

// ---- design text ----------------------------------------------------------

// What the 0.2.0 code wrote for these two designs.
#define OLD_V2 "SKYTILLER_CRAFT 2\nname OLD\nparts 2\npod1 -1 0 0 0.0000 -1 0.000 0.000 0.000\n" \
               "tank_1x2 0 2 0 0.0000 -1 0.000 0.000 0.000\n"
#define OLD_V3 "SKYTILLER_CRAFT 3\nname OLD\nparts 3\npod1 -1 0 0 0.0000 -1 0.000 0.000 0.000 0.0000 0.0000\n" \
               "tank_1x2 0 2 0 0.0000 -1 0.000 0.000 0.000 0.0000 -1.9000\n" \
               "pod1 -1 0 0 0.0000 -1 0.000 0.000 0.000 4.0000 0.0000\n"
#define OLD_QR2 "SKYT1:-24.*7448400:WKRH0"
#define OLD_QR3 "SKYT1:T46.*7448000000000QO0W00224000421U2"
#define TXT "build-host/test_paint.txt"

static void small(Craft *c, int loose) {
    blueprint_clear(c);
    blueprint_place_root(c, P_POD1);
    blueprint_attach(c, P_TANK_1x2, 0, ATT_BOTTOM, 0.0f, 0);
    strcpy(c->name, "OLD");
    if (loose) {
        c->parts[2] = c->parts[0];
        c->parts[2].x = 4.0f;
        c->parts[2].y = 0.0f;
        c->parts[2].parent = -1;
        c->nparts = 3;
        blueprint_layout(c);
    }
}

static const char *saved_text(const Craft *c) {
    static char buf[16000];
    size_t n = 0;
    CHECK(blueprint_save(c, TXT) == 0);
    FILE *f = fopen(TXT, "r");
    if (f) { n = fread(buf, 1, sizeof buf - 1, f); fclose(f); }
    buf[n] = 0;
    return buf;
}

static int load_text(const char *text, Craft *c) {
    FILE *f = fopen(TXT, "w");
    if (!f) return -2;
    fputs(text, f);
    fclose(f);
    memset(c, 0xA5, sizeof *c);
    return blueprint_load(c, TXT);
}

TEST(paint_design_text_old_unchanged) {
    small(&s_a, 0);
    CHECK(strcmp(saved_text(&s_a), OLD_V2) == 0);
    small(&s_a, 1);
    CHECK(strcmp(saved_text(&s_a), OLD_V3) == 0);
    CHECK(load_text(OLD_V2, &s_b) == 0 && s_b.nparts == 2 && unpainted(&s_b));
    CHECK(load_text(OLD_V3, &s_b) == 0 && s_b.nparts == 3 && unpainted(&s_b));
}

TEST(paint_design_text_round_trip) {
    for (int loose = 0; loose < 2; loose++) {
        small(&s_a, loose);
        s_a.parts[1].paint = 2 | PAINT_STRIPE;
        const char *t = saved_text(&s_a);
        CHECK(strncmp(t, "SKYTILLER_CRAFT 4\n", 18) == 0);
        CHECK(blueprint_load(&s_b, TXT) == 0);
        CHECK(paint_same(&s_a, &s_b));
        CHECK_NEAR(s_b.parts[1].y, s_a.parts[1].y, 0.001);
        if (loose) CHECK_NEAR(s_b.parts[2].x, 4.0, 0.001);
    }
    CHECK(demo_big_rocket(&s_a, CRAFT_MAX_PARTS) == CRAFT_MAX_PARTS);
    paint_all(&s_a);
    saved_text(&s_a);
    CHECK(blueprint_load(&s_b, TXT) == 0 && paint_same(&s_a, &s_b));
}

TEST(paint_design_text_bad_paint_refused) {
    static const char *const bad[] = { "8", "16", "-1", "300", "x", "" };
    for (int i = 0; i < 6; i++) {
        char t[256];
        snprintf(t, sizeof t, "SKYTILLER_CRAFT 4\nname X\nparts 1\npod1 -1 0 0 0 -1 0 0 0 0 0 %s\n", bad[i]);
        CHECK_MSG(load_text(t, &s_b) == -1 && s_b.nparts == 0, "paint '%s' loaded", bad[i]);
    }
    CHECK(load_text("SKYTILLER_CRAFT 4\nname X\nparts 1\npod1 -1 0 0 0 -1 0 0 0 0 0 15\n", &s_b) == 0);
    CHECK(s_b.parts[0].paint == 15);
}

// builder_io.c sizes its design buffer at 128 bytes a part.
TEST(paint_design_text_widest_line_fits) {
    for (int def = 0; def < P_COUNT; def++) {
        Part p = { .def = (uint8_t)def, .parent = 119, .attach = 4, .flip = 1, .attOff = -64.0f, .stage = 119,
                   .sizeW = 99.0f, .sizeH = 99.0f, .emptyFrac = 1.0f, .x = -200.0f, .y = -200.0f, .paint = 15 };
        char line[256];
        int n = blueprint_part_line(line, sizeof line, &p, 4);
        CHECK_MSG(n > 0 && n < 128, "part %d: line of %d bytes", def, n);
    }
}

// ---- QR -------------------------------------------------------------------

TEST(paint_qr_old_unchanged) {
    small(&s_a, 0);
    CHECK(bpqr_pack(&s_a, NULL, s_text, sizeof s_text) > 0 && strcmp(s_text, OLD_QR2) == 0);
    small(&s_a, 1);
    CHECK(bpqr_pack(&s_a, NULL, s_text, sizeof s_text) > 0 && strcmp(s_text, OLD_QR3) == 0);
    memset(&s_b, 0xA5, sizeof s_b);
    CHECK(bpqr_unpack(OLD_QR2, (int)strlen(OLD_QR2), &s_b) == 0 && s_b.nparts == 2 && unpainted(&s_b));
    memset(&s_b, 0xA5, sizeof s_b);
    CHECK(bpqr_unpack(OLD_QR3, (int)strlen(OLD_QR3), &s_b) == 0 && s_b.nparts == 3 && unpainted(&s_b));
}

TEST(paint_qr_round_trip) {
    for (int loose = 0; loose < 2; loose++) {
        small(&s_a, loose);
        s_a.parts[1].paint = 7 | PAINT_STRIPE;
        int n = bpqr_pack(&s_a, NULL, s_text, sizeof s_text);
        CHECK(n > 0 && bpqr_unpack(s_text, n, &s_b) == 0 && paint_same(&s_a, &s_b));
        CHECK_NEAR(s_b.parts[1].y, s_a.parts[1].y, 0.001);
        if (loose) CHECK_NEAR(s_b.parts[2].x, 4.0, 0.001);
    }
    CHECK(demo_big_rocket(&s_a, CRAFT_MAX_PARTS) == CRAFT_MAX_PARTS);
    paint_all(&s_a);
    int n = bpqr_pack(&s_a, NULL, s_text, sizeof s_text);
    CHECK_MSG(n > 0, "%d painted parts do not pack", CRAFT_MAX_PARTS);
    CHECK(n > 0 && bpqr_unpack(s_text, n, &s_b) == 0 && paint_same(&s_a, &s_b));
    small(&s_a, 0);
    s_a.parts[1].paint = PAINT_STRIPE;
    CHECK(bpqr_pack(&s_a, NULL, s_text, sizeof s_text) == -1);
}

// A code with a paint value no game writes, built by hand: change the 4 paint bits of a one-part
// design and redo the checksum.
static const char k_b45[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";

static int with_paint_bits(const char *in, char *out, int paint) {
    uint8_t raw[64];
    int n = 0, len = (int)strlen(in + 6), k = 6;
    for (int i = 0; i < len; i += 3) {
        int chars = len - i >= 3 ? 3 : 2;
        unsigned v = 0, m = 1;
        for (int c = 0; c < chars; c++, m *= 45) v += (unsigned)(strchr(k_b45, in[6 + i + c]) - k_b45) * m;
        if (chars == 3) raw[n++] = (uint8_t)(v >> 8);
        raw[n++] = (uint8_t)v;
    }
    // 4 format, 7 count, 4 name length, 3 x 7 name; part: 8 id, 40 place, 1 flip, 1 same, 7 stage,
    // 1 offset, 1 size, 1 fill, 1 painted
    int at = 4 + 7 + 4 + 21 + 8 + 40 + 1 + 1 + 7 + 1 + 1 + 1 + 1;
    for (int b = 0; b < 4; b++, at++) {
        uint8_t bit = (uint8_t)(0x80 >> (at & 7));
        raw[at >> 3] = (uint8_t)((raw[at >> 3] & ~bit) | ((paint >> (3 - b)) & 1 ? bit : 0));
    }
    unsigned crc = 0xFFFF;
    for (int i = 0; i < n - 2; i++) {
        crc ^= (unsigned)raw[i] << 8;
        for (int j = 0; j < 8; j++) crc = ((crc << 1) ^ ((crc & 0x8000) ? 0x1021u : 0u)) & 0xFFFFu;
    }
    raw[n - 2] = (uint8_t)(crc >> 8);
    raw[n - 1] = (uint8_t)crc;
    memcpy(out, "SKYT1:", 6);
    for (int i = 0; i < n; i += 2) {
        unsigned v = i + 1 < n ? (unsigned)raw[i] * 256u + raw[i + 1] : raw[i];
        int chars = i + 1 < n ? 3 : 2;
        for (int c = 0; c < chars; c++, v /= 45) out[k++] = k_b45[v % 45];
    }
    out[k] = 0;
    return k;
}

TEST(paint_qr_bad_paint_refused) {
    char made[128];
    blueprint_clear(&s_a);
    blueprint_place_root(&s_a, P_POD1);
    strcpy(s_a.name, "OLD");
    s_a.parts[0].paint = 3;
    CHECK(bpqr_pack(&s_a, NULL, s_text, sizeof s_text) > 0);
    int n = with_paint_bits(s_text, made, 5);   // the helper itself: a legal value loads
    CHECK(bpqr_unpack(made, n, &s_b) == 0 && s_b.parts[0].paint == 5);
    n = with_paint_bits(s_text, made, PAINT_STRIPE);
    CHECK(bpqr_unpack(made, n, &s_b) == -1 && s_b.nparts == 0);
    n = with_paint_bits(s_text, made, 0);       // flagged painted, but no paint
    CHECK(bpqr_unpack(made, n, &s_b) == -1);
}

// ---- network craft --------------------------------------------------------

static size_t net_bytes(const Craft *c) {
    NetW w;
    nw_init(&w, s_net, sizeof s_net);
    return net_craft_write(&w, c, 1000.0) == 0 && !w.err ? w.n : 0;
}
static int net_read(const uint8_t *buf, size_t n, Craft *out) {
    NetR r;
    double t;
    nr_init(&r, buf, n);
    return net_craft_read(&r, out, &t);
}
static void net_craft_of(Craft *out, int paint) {
    small(&s_a, 0);
    if (paint) s_a.parts[1].paint = (uint8_t)paint;
    blueprint_spawn(&s_a, out, 1000.0, 1001, 0);
}

TEST(paint_net_format_2_still_read) {
    static uint8_t old[4000];
    size_t n = file_in("tests/fixtures/paint_netcraft_v2.bin", old, sizeof old);
    CHECK(n == 220 && old[0] == 2);
    net_craft_of(&s_b, 0);
    size_t m = net_bytes(&s_b);   // format 3: the format 2 bytes, then a 0 for each of the two parts
    CHECK(m == n + 2 && s_net[0] == 3 && memcmp(s_net + 1, old + 1, n - 1) == 0 && !s_net[n] && !s_net[n + 1]);
    memset(&s_gbp, 0xA5, sizeof s_gbp);
    CHECK(net_read(old, n, &s_gbp) == 0 && s_gbp.nparts == 2 && unpainted(&s_gbp));
}

TEST(paint_net_round_trip_and_range) {
    net_craft_of(&s_b, 0);
    size_t plain = net_bytes(&s_b);
    net_craft_of(&s_b, 4 | PAINT_STRIPE);
    size_t n = net_bytes(&s_b);
    CHECK(s_net[0] == 3 && n == plain);
    CHECK(net_read(s_net, n, &s_gbp) == 0 && paint_same(&s_b, &s_gbp));
    CHECK(net_read(s_net, n - 1, &s_gbp) != 0);   // cut off
    s_net[n - 1] = PAINT_STRIPE;
    CHECK(net_read(s_net, n, &s_gbp) != 0);
    s_net[n - 1] = 16;
    CHECK(net_read(s_net, n, &s_gbp) != 0);
    CHECK(demo_big_rocket(&s_a, CRAFT_MAX_PARTS) == CRAFT_MAX_PARTS);
    paint_all(&s_a);
    blueprint_spawn(&s_a, &s_b, 1000.0, 1001, 0);
    n = net_bytes(&s_b);
    CHECK_MSG(n > 0 && n < NET_MSG_MAX - 2048, "biggest painted craft: %u bytes", (unsigned)n);
    CHECK(net_read(s_net, n, &s_gbp) == 0 && paint_same(&s_b, &s_gbp));
}

// ---- builder edits --------------------------------------------------------

static int find(const Craft *c, int def, int nth) {
    for (int i = 0; i < c->nparts; i++)
        if (c->parts[i].def == def && nth-- == 0) return i;
    return -1;
}

TEST(paint_goes_with_a_dragged_piece_and_its_twin) {
    blueprint_clear(&s_a);
    int pod = blueprint_place_root(&s_a, P_POD1);
    int tank = blueprint_attach(&s_a, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&s_a, P_FIN, tank, ATT_SIDE_R, -1.0f, 1);
    s_a.parts[tank].paint = 5;
    for (int i = 0; i < s_a.nparts; i++)
        if (s_a.parts[i].def == P_FIN) s_a.parts[i].paint = 1 | PAINT_STRIPE;
    // the tank with its fins, off and back on
    CHECK(bpe_detach(&s_a, tank, 0, &s_held, NULL) == 3);
    int idx = bpe_graft(&s_a, &s_held, find(&s_a, P_POD1, 0), ATT_BOTTOM, 0.0f, 0);
    CHECK(idx >= 0 && s_a.parts[idx].paint == 5);
    CHECK(find(&s_a, P_FIN, 1) >= 0);
    CHECK(s_a.parts[find(&s_a, P_FIN, 0)].paint == (1 | PAINT_STRIPE));
    CHECK(s_a.parts[find(&s_a, P_FIN, 1)].paint == (1 | PAINT_STRIPE));
    // one fin held: dropped with symmetry, both copies come out painted
    CHECK(bpe_detach(&s_a, find(&s_a, P_FIN, 0), 1, &s_held, NULL) == 2 && s_held.nparts == 1);
    CHECK(find(&s_a, P_FIN, 0) < 0);
    idx = bpe_graft(&s_a, &s_held, find(&s_a, P_TANK_2x4, 0), ATT_SIDE_R, -1.0f, 1);
    CHECK(idx >= 0 && find(&s_a, P_FIN, 1) >= 0);
    CHECK(s_a.parts[find(&s_a, P_FIN, 0)].paint == (1 | PAINT_STRIPE));
    CHECK(s_a.parts[find(&s_a, P_FIN, 1)].paint == (1 | PAINT_STRIPE));
}

TEST(paint_undo_redo_and_spawn) {
    static UndoRing u;
    int e0, e1;
    undo_clear(&u);
    small(&s_a, 0);
    CHECK(undo_push(&u, &s_a, 0, 0) == 1);   // paint is the only change
    s_a.parts[1].paint = 3;
    CHECK(undo_undo(&u, &s_a, 0, 0, &e0, &e1) == 1 && s_a.parts[1].paint == 0);
    CHECK(undo_redo(&u, &s_a, &e0, &e1) == 1 && s_a.parts[1].paint == 3);
    blueprint_spawn(&s_a, &s_b, 0.0, 7, 0);
    CHECK(s_b.parts[1].paint == 3);
}
