// test_net_craft_bad.c - net_craft.h refusals: field by field, part-count limits with real bytes, writer
// refusals, byte-flip fuzz, and the pose message.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "test_net_craft_util.h"
#include "sim/bodies.h"
#include "sim/resources.h"

typedef struct { const char *what; void (*mut)(Craft *c, uint8_t *b); } Bad;
static void m_def(Craft *c, uint8_t *b) { (void)b; c->parts[2].def = P_COUNT; }
static void m_def255(Craft *c, uint8_t *b) { (void)b; c->parts[0].def = 255; }
static void m_parent(Craft *c, uint8_t *b) { (void)b; c->parts[3].parent = 99; }
static void m_parent_neg(Craft *c, uint8_t *b) { (void)b; c->parts[3].parent = -2; }
static void m_cycle(Craft *c, uint8_t *b) { (void)b; c->parts[0].parent = 2; c->parts[2].parent = 0; }
static void m_self(Craft *c, uint8_t *b) { (void)b; c->parts[4].parent = 4; }
static void m_attach(Craft *c, uint8_t *b) { (void)b; c->parts[1].attach = 7; }
static void m_stage(Craft *c, uint8_t *b) { (void)b; c->parts[1].stage = 127; }
static void m_dock(Craft *c, uint8_t *b) { (void)b; c->parts[1].dockWith = 99; }
static void m_dockkind(Craft *c, uint8_t *b) { (void)b; c->parts[1].dockWith = 3; c->parts[2].dockWith = 2; }
static void m_seated(Craft *c, uint8_t *b) { (void)b; c->parts[1].seated = 200; }
static void m_nan_x(Craft *c, uint8_t *b) { (void)b; c->parts[1].x = NAN; }
static void m_inf_fuel(Craft *c, uint8_t *b) { (void)b; c->parts[1].fuel = INFINITY; }
static void m_big_fuel(Craft *c, uint8_t *b) { (void)b; c->parts[1].fuel = 1e12f; }
static void m_neg_fuel(Craft *c, uint8_t *b) { (void)b; c->parts[1].fuel = -5.0f; }
static void m_big_temp(Craft *c, uint8_t *b) { (void)b; c->parts[1].temp = 1e9f; }
static void m_size(Craft *c, uint8_t *b) { (void)b; c->parts[1].sizeW = 99.0f; }
static void m_far(Craft *c, uint8_t *b) { (void)b; c->pos.x = 1e20; }
static void m_fast(Craft *c, uint8_t *b) { (void)b; c->vel.y = 1e9; }
static void m_fast_x(Craft *c, uint8_t *b) { (void)b; c->vel.x = -1e9; }
static void m_far_y(Craft *c, uint8_t *b) { (void)b; c->pos.y = -1e20; }
static void m_big_x(Craft *c, uint8_t *b) { (void)b; c->parts[1].x = 1e9f; }
static void m_nan_pos(Craft *c, uint8_t *b) { (void)b; c->pos.y = NAN; }
static void m_rot(Craft *c, uint8_t *b) { (void)b; c->rot = 1e12; }
static void m_angv(Craft *c, uint8_t *b) { (void)b; c->angv = 1e6; }
static void m_thr(Craft *c, uint8_t *b) { (void)b; c->throttle = 2.0f; }
static void m_sas(Craft *c, uint8_t *b) { (void)b; c->sasMode = 99; }
static void m_stage_n(Craft *c, uint8_t *b) { (void)b; c->nextStage = 200; }
static void b_uid(Craft *c, uint8_t *b) { (void)c; b[9] = b[10] = b[11] = b[12] = 0; }   // uid 0
static void m_kind(Craft *c, uint8_t *b) { (void)b; c->kind = (CraftKind)9; }
static void m_rest(Craft *c, uint8_t *b) { (void)b; c->restFrames = 2000000; }
static void m_centre(Craft *c, uint8_t *b) { (void)b; c->pos = body_pos(c->soi, 0.0); }
static void m_rails_park(Craft *c, uint8_t *b) { (void)b; c->onRails = 1; c->parked = 1; }
static void b_np0(Craft *c, uint8_t *b) { (void)c; b[OFF_NP] = 0; }
static void b_np121(Craft *c, uint8_t *b) { (void)c; b[OFF_NP] = CRAFT_MAX_PARTS + 1; }
static void b_np255(Craft *c, uint8_t *b) { (void)c; b[OFF_NP] = 255; }
static void b_nplong(Craft *c, uint8_t *b) { b[OFF_NP] = (uint8_t)(c->nparts + 1); }   // reads past the end
static void b_npshort(Craft *c, uint8_t *b) { b[OFF_NP] = (uint8_t)(c->nparts - 1); }  // bytes left over
static void b_soi(Craft *c, uint8_t *b) { (void)c; b[OFF_SOI] = BODY_COUNT; }
static void b_flags(Craft *c, uint8_t *b) { (void)c; b[OFF_FLAGS] = 0x80; }
static void b_fmt(Craft *c, uint8_t *b) { (void)c; b[0] = 9; }

TEST(net_craft_refuses_each_bad_field) {
    static const Bad bad[] = {
        { "part id = P_COUNT", m_def }, { "part id 255", m_def255 }, { "parent index past end", m_parent },
        { "parent index -2", m_parent_neg }, { "parent cycle", m_cycle }, { "part is its own parent", m_self },
        { "attach 7", m_attach }, { "stage 127", m_stage }, { "dock port index past end", m_dock },
        { "dock link on a non-port / unpaired", m_dockkind }, { "seated past pod seats", m_seated },
        { "NaN part x", m_nan_x }, { "inf fuel", m_inf_fuel }, { "absurd fuel", m_big_fuel },
        { "negative fuel", m_neg_fuel }, { "absurd temp", m_big_temp }, { "part size 99 m", m_size },
        { "position 1e20 m", m_far }, { "speed 1e9 m/s", m_fast }, { "NaN position", m_nan_pos }, { "speed -1e9 m/s in x", m_fast_x },
        { "position -1e20 m in y", m_far_y }, { "part x 1e9", m_big_x },
        { "rot 1e12", m_rot }, { "angv 1e6", m_angv }, { "throttle 2", m_thr }, { "sas mode 99", m_sas },
        { "next stage 200", m_stage_n }, { "uid 0", b_uid }, { "kind 9", m_kind },
        { "restFrames 2e6", m_rest }, { "at the body centre", m_centre }, { "rails and parked", m_rails_park },
        { "part count 0", b_np0 }, { "part count 121", b_np121 }, { "part count 255", b_np255 },
        { "part count one too many (truncated)", b_nplong }, { "part count one short (leftover)", b_npshort },
        { "soi = BODY_COUNT", b_soi }, { "unknown flag bits", b_flags }, { "format byte 9", b_fmt },
    };
    static Craft bp, c, m, sentinel, got;
    static World w;
    static uint8_t buf[MSG_CAP];
    int ci, nbad = (int)(sizeof bad / sizeof bad[0]);
    size_t n = 0;
    big(&bp, 12);
    bp.parts[1].dockWith = 0;
    ci = tf_spawn(&w, &bp);
    c = w.crafts[ci];
    strcpy(c.name, "AB");
    c.parts[1].fuel = 100.0f;                 // so the fuel mutations change a stored value
    c.parts[3].parent = 2;
    memset(&sentinel, 0x5C, sizeof sentinel);
    CHECK(bytes_of(&c, 0.0, buf, &n) == 0 && read_back(buf, n, &got, NULL) == 0);   // the base is good
    for (int i = 0; i < nbad; i++) {
        uint8_t b2[MSG_CAP];
        size_t n2 = 0;
        m = c;
        bad[i].mut(&m, b2);                   // the struct mutation (byte patches ignore m)
        if (bytes_of(&m, 0.0, b2, &n2) != 0) { CHECK_MSG(0, "writer refused for: %s", bad[i].what); continue; }
        if (bad[i].mut == b_np0 || bad[i].mut == b_np121 || bad[i].mut == b_np255 || bad[i].mut == b_nplong ||
            bad[i].mut == b_npshort || bad[i].mut == b_soi || bad[i].mut == b_flags || bad[i].mut == b_fmt || bad[i].mut == b_uid) {
            memcpy(b2, buf, n);
            n2 = n;
            bad[i].mut(&c, b2);
        }
        got = sentinel;
        CHECK_MSG(read_back(b2, n2, &got, NULL) == -1, "accepted: %s", bad[i].what);
        CHECK_MSG(memcmp(&got, &sentinel, sizeof got) == 0, "out touched: %s", bad[i].what);
    }
    printf("    %d bad-field cases refused\n", nbad);
}

static int craft_valid(const Craft *c) {
    if (c->nparts < 1 || c->nparts > CRAFT_MAX_PARTS || !c->alive || c->soi < 0 || c->soi >= BODY_COUNT) return 0;
    if (!(c->mass > 0.0f) || !isfinite(c->mass) || !isfinite(c->pos.x) || !isfinite(c->vel.y)) return 0;
    for (int i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (p->def >= P_COUNT || p->parent < -1 || p->parent >= c->nparts || p->parent == i) return 0;
        if (p->dockWith > c->nparts || !isfinite(p->x) || !isfinite(p->fuel) || (p->state & PS_DESTROYED)) return 0;
    }
    return 1;
}

TEST(net_craft_fuzz_20000_byte_flips) {
    static Craft bp, c, sentinel, got;
    static World w, scratch;
    static uint8_t buf[MSG_CAP], b2[MSG_CAP];
    unsigned seed = 12345u;
    size_t n = 0;
    int ci, accepted = 0, refused = 0, bad = 0, touched = 0;
    big(&bp, 30);
    ci = tf_spawn(&w, &bp);
    c = w.crafts[ci];
    CHECK(bytes_of(&c, 0.0, buf, &n) == 0);
    memset(&sentinel, 0x5C, sizeof sentinel);
    for (int run = 0; run < 20000; run++) {
        int flips = 1 + (int)(seed % 4u);
        size_t len = n;
        memcpy(b2, buf, n);
        for (int k = 0; k < flips; k++) {
            seed = seed * 1664525u + 1013904223u;
            b2[(seed >> 8) % n] ^= (uint8_t)(1u << ((seed >> 4) & 7u));
        }
        seed = seed * 1664525u + 1013904223u;
        if (run % 7 == 0) len = (seed >> 8) % (n + 1);
        got = sentinel;
        if (read_back(b2, len, &got, NULL) != 0) {
            refused++;
            touched += memcmp(&got, &sentinel, sizeof got) != 0;
            continue;
        }
        accepted++;
        if (!craft_valid(&got)) { bad++; continue; }
        if (run % 40 == 0) {                         // a few accepted ones also fly 5 steps
            world_init(&scratch);
            scratch.active = world_add_craft(&scratch, &got);
            for (int s = 0; s < 5; s++) { world_step(&scratch, TF_DT); scratch.nevents = 0; }
        }
    }
    printf("    fuzz: %d accepted, %d refused, %d invalid accepted, %d out touched\n", accepted, refused, bad, touched);
    CHECK(bad == 0 && touched == 0 && refused > 1000);
}

TEST(net_pose_roundtrip_and_refusals) {
    static World w;
    static Craft bp;
    NetPose p, q;
    uint8_t b[128];
    NetW wr;
    NetR rd;
    int ci;
    tf_ref2(&bp);
    ci = tf_spawn(&w, &bp);
    world_stage(&w);
    w.crafts[ci].throttle = 0.7f;
    w.crafts[ci].rot = 9.5;
    tf_run(&w, 2.0);
    memset(&p, 0, sizeof p);
    net_pose_get(&w.crafts[ci], w.time, 1.5f, -2.5f, &p);
    CHECK(p.soi == BODY_EARTH && p.firing != 0 && fabsf(p.rot) <= 3.1416f && p.t == w.time);
    CHECK_NEAR(p.rx, tf_rel_pos(&w, ci).x, 1e-9);
    nw_init(&wr, b, sizeof b);
    net_pose_write(&wr, &p);
    printf("    pose = %zu bytes\n", wr.n);
    CHECK(!wr.err && wr.n < 80);
    nr_init(&rd, b, wr.n);
    memset(&q, 0, sizeof q);
    CHECK(net_pose_read(&rd, &q) == 0 && !memcmp(&p, &q, sizeof p) && nr_left(&rd) == 0);
    for (size_t k = 0; k < wr.n; k++) {              // truncated
        nr_init(&rd, b, k);
        memset(&q, 0x5C, sizeof q);
        CHECK(net_pose_read(&rd, &q) == -1);
    }
    for (int i = 0; i < 6; i++) {
        NetPose x = p;
        if (i == 0) x.soi = BODY_COUNT;
        if (i == 1) x.rx = 1e30;
        if (i == 2) x.vx = NAN;
        if (i == 3) x.throttle = 3.0f;
        if (i == 4) x.angv = 1e9f;
        if (i == 5) x.flags = 99;
        nw_init(&wr, b, sizeof b);
        net_pose_write(&wr, &x);
        nr_init(&rd, b, wr.n);
        memset(&q, 0x5C, sizeof q);
        CHECK_MSG(net_pose_read(&rd, &q) == -1, "pose case %d accepted", i);
        CHECK(q.soi == 0x5C);                        // out untouched
    }
}

// Part counts and a destroyed part, with real bytes behind them (a count patched into a short message
// only proves the truncation rule).
TEST(net_craft_count_limits_and_destroyed_part) {
    static Craft bp, c, m, got, sentinel;
    static World w;
    static uint8_t buf[MSG_CAP], b2[MSG_CAP];
    size_t n = 0, n1 = 0, k = 0;
    uint8_t pat[5];
    NetW x;
    int ci;
    big(&bp, 12);
    ci = tf_spawn(&w, &bp);
    c = w.crafts[ci];
    strcpy(c.name, "AB");
    memset(&sentinel, 0x5C, sizeof sentinel);
    // writer refuses what the reader could not rebuild
    CHECK(bytes_of(&c, 0.0, buf, &n) == 0);
    m = c; m.parts[2].state |= PS_DESTROYED;
    CHECK(bytes_of(&m, 0.0, b2, &k) == -1);
    m = c; m.needSplit = 1;
    CHECK(bytes_of(&m, 0.0, b2, &k) == -1);
    m = c; m.nparts = 0;
    CHECK(bytes_of(&m, 0.0, b2, &k) == -1);
    m = c; m.nparts = CRAFT_MAX_PARTS + 1;
    CHECK(bytes_of(&m, 0.0, b2, &k) == -1);
    // reader: a destroyed bit patched into part 2's state byte
    pat[0] = c.parts[2].def; pat[1] = (uint8_t)c.parts[2].parent;
    pat[2] = (uint8_t)(c.parts[2].attach | (c.parts[2].flip << 3) | (c.parts[2].inv << 4));
    pat[3] = (uint8_t)c.parts[2].stage; pat[4] = (uint8_t)(c.parts[2].state & ~PS_SHIELDED);
    for (k = 20; k + 5 <= n; k++) if (!memcmp(buf + k, pat, 5)) break;
    CHECK(k + 5 <= n);
    memcpy(b2, buf, n);
    b2[k + 4] |= PS_DESTROYED;
    got = sentinel;
    CHECK(read_back(b2, n, &got, NULL) == -1 && !memcmp(&got, &sentinel, sizeof got));
    // 121 real parts: the 120 part message plus one more well-formed part, count patched to 121
    big(&bp, 120);
    ci = tf_spawn(&w, &bp);
    c = w.crafts[ci];
    strcpy(c.name, "AB");
    CHECK(bytes_of(&c, 0.0, buf, &n) == 0 && read_back(buf, n, &got, NULL) == 0);
    memcpy(b2, buf, n);
    nw_init(&x, b2 + n, 64);
    nw_u8(&x, c.parts[1].def); nw_u8(&x, 0xFF); nw_u8(&x, 0); nw_u8(&x, 0xFF); nw_u8(&x, 0); nw_u8(&x, 0);
    nw_u8(&x, 0); nw_u8(&x, 0); nw_f32(&x, 0.0f); nw_f32(&x, 0.0f); nw_f32(&x, 300.0f);
    b2[OFF_NP] = CRAFT_MAX_PARTS + 1;
    got = sentinel;
    CHECK(!x.err && read_back(b2, n + x.n, &got, NULL) == -1 && !memcmp(&got, &sentinel, sizeof got));
    // 0 parts: a patched one-part message cut at every length from the end of the header on
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    ci = tf_spawn(&w, &bp);
    c = w.crafts[ci];
    strcpy(c.name, "AB");
    CHECK(bytes_of(&c, 0.0, buf, &n1) == 0);
    memcpy(b2, buf, n1);
    b2[OFF_NP] = 0;
    for (k = OFF_FLAGS + 1; k <= n1; k++) {
        got = sentinel;
        CHECK_MSG(read_back(b2, k, &got, NULL) == -1 && !memcmp(&got, &sentinel, sizeof got), "0 parts, cut at %u", (unsigned)k);
    }
}
