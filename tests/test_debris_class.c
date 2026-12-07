// test_debris_class.c - what counts as debris (sim/debris_class.h), the KEEP mark and its save (v9).
// One test per row of the table in debris_class.h, then the order of the rows, the world wrapper, the
// reason texts and the save. The debug menu side (CLEAR ALL DEBRIS) is in test_debugmenu.c.
// wsfmt_* and wsio_payload come from test_worldsave.c (it includes the game's save files).
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/debris_class.h"
#include "sim/simint.h"
#include "../source/game/worldsave_int.h"

static const int SHIP[] = { P_POD1, P_TANK_1x2, P_ENG_WREN };              // pod, tank, engine
static const int STAGE[] = { P_TANK_1x2, P_TANK_1x2, P_TANK_1x2, P_ENG_WREN };   // 4 parts, no command part
static const int FRAG[] = { P_TANK_1x2, P_TANK_1x2, P_ENG_WREN };           // 3 parts: a fragment
static const int SAT[] = { P_PROBE, P_TANK_1x1 };                          // a probe: also a command part
static const int LANDER[] = { P_TANK_1x2, P_TANK_1x2, P_ENG_WREN, P_LEGS };   // pod-less, landing legs
static const int BIG[] = { P_TANK_1x2, P_TANK_1x2, P_TANK_1x2, P_TANK_1x2, P_ENG_WREN };   // 5 parts, no pod
static const int ONE[] = { P_TANK_1x1 };
static const int ROVER[] = { P_TANK_1x2, P_TANK_1x2, P_ROVER_WHEEL, P_ROVER_WHEEL };   // pod-less rover on wheels

// A chain: part i hangs under part i-1.
static Craft *mk(Craft *c, CraftKind kind, const int *defs, int n) {
    static int uid = 100;
    int i;
    memset(c, 0, sizeof *c);
    c->alive = 1;
    c->kind = kind;
    c->uid = ++uid;
    c->nparts = n;
    for (i = 0; i < n; i++) {
        c->parts[i].def = (uint8_t)defs[i];
        c->parts[i].parent = (int8_t)(i - 1);
        c->parts[i].attach = i ? ATT_BOTTOM : ATT_ROOT;
        c->parts[i].stage = -1;
    }
    return c;
}
#define MK(c, kind, arr) mk(&(c), kind, arr, (int)(sizeof(arr) / sizeof((arr)[0])))

static const DebrisCtx FREE_ = { 0, 0 };
static const DebrisCtx ON_PAD = { 0, 1 };
static const DebrisCtx FLOWN = { 1, 0 };

TEST(debris_class_not_a_craft) {
    static Craft c;
    CHECK(debris_classify(NULL, &FREE_) == DC_NOT_A_CRAFT);
    MK(c, CRAFT_DEBRIS, STAGE);
    c.alive = 0;
    CHECK(debris_classify(&c, &FREE_) == DC_NOT_A_CRAFT);
    CHECK(!debris_is_junk(DC_NOT_A_CRAFT));
}

TEST(debris_class_remote_and_active_never) {
    static Craft c;
    MK(c, CRAFT_DEBRIS, STAGE);
    CHECK(debris_classify(&c, &FREE_) == DC_DEL_FLAGGED);   // the same craft, mine and not flown: junk
    c.remote = 2;
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_REMOTE);
    c.remote = 0;
    CHECK(debris_classify(&c, &FLOWN) == DC_KEEP_ACTIVE);
    c.remote = 2;
    CHECK(debris_classify(&c, &FLOWN) == DC_KEEP_REMOTE);   // another player's first
    MK(c, CRAFT_DEBRIS, STAGE);
    c.destroyedFlag = 1;
    CHECK(debris_classify(&c, &FLOWN) == DC_KEEP_ACTIVE);   // a wreck being flown (crash screen) stays
}

TEST(debris_class_kept_mark) {
    static Craft c, copy;
    MK(c, CRAFT_DEBRIS, STAGE);
    craft_set_kept(&c, 1);
    CHECK(craft_kept(&c) && debris_classify(&c, &FREE_) == DC_KEEP_MARKED);
    c.destroyedFlag = 1;   // even a wreck, even pod-less debris
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_MARKED);
    craft_set_kept(&c, 0);
    CHECK(!craft_kept(&c) && debris_classify(&c, &FREE_) == DC_DEL_WRECK);
    // a piece copied off a kept craft (world_split: piece = src) gets another uid: not kept
    craft_set_kept(&c, 1);
    copy = c;
    CHECK(craft_kept(&copy));
    copy.uid = c.uid + 1000;
    CHECK(!craft_kept(&copy) && craft_kept(&c));
    CHECK(debris_classify(&copy, &FREE_) == DC_DEL_WRECK);
    // a craft that was never marked is not kept whatever its uid (keepUid 0)
    MK(copy, CRAFT_DEBRIS, STAGE);
    copy.uid = 0;
    CHECK(!craft_kept(&copy));
}

TEST(debris_class_astronaut_never) {
    static Craft c;
    MK(c, CRAFT_ASTRONAUT, ONE);
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_EVA);
    c.destroyedFlag = 1;
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_EVA);
}

TEST(debris_class_pending_split_never) {
    static Craft c;
    MK(c, CRAFT_DEBRIS, STAGE);
    c.needSplit = 1;
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_PENDING);
    MK(c, CRAFT_ROCKET, STAGE);
    c.needSplit = 1;
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_PENDING);
}

TEST(debris_class_crew_never) {
    static Craft c;
    MK(c, CRAFT_DEBRIS, STAGE);
    c.crew = 1;   // inconsistent on purpose: crew wins over the debris flag
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_CREW);
    MK(c, CRAFT_ROCKET, SHIP);
    c.crew = 2;
    c.destroyedFlag = 1;   // a wreck with people in it is never swept
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_CREW);
}

TEST(debris_class_docked_never) {
    static Craft c;
    MK(c, CRAFT_DEBRIS, STAGE);
    c.parts[1].dockWith = 1;   // a docked port
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_DOCKED);
    MK(c, CRAFT_DEBRIS, STAGE);
    c.parts[2].ship = 1;       // a part of a docked ship
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_DOCKED);
    MK(c, CRAFT_DEBRIS, STAGE);
    strcpy(c.ships[0].name, "BEACON");   // the docked ship's own name and records
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_DOCKED);
    MK(c, CRAFT_DEBRIS, STAGE);
    c.parts[1].dockWith = 1;
    c.parts[1].state = PS_DESTROYED;   // a destroyed part's old link says nothing
    CHECK(debris_classify(&c, &FREE_) == DC_DEL_FLAGGED);
}

TEST(debris_class_landed_on_pad_never) {
    static Craft c;
    MK(c, CRAFT_DEBRIS, LANDER);
    c.grounded = 1;
    CHECK(debris_classify(&c, &ON_PAD) == DC_KEEP_PAD);
    CHECK(debris_classify(&c, &FREE_) == DC_DEL_FLAGGED);    // not on the pad: debris
    c.grounded = 0;
    c.parked = 1;
    CHECK(debris_classify(&c, &ON_PAD) == DC_KEEP_PAD);      // parked counts as at rest
    c.parked = 0;
    CHECK(debris_classify(&c, &ON_PAD) == DC_DEL_FLAGGED);   // flying over the pad
    c.grounded = 1;
    c.destroyedFlag = 1;
    CHECK(debris_classify(&c, &ON_PAD) == DC_DEL_WRECK);     // a wreck on the pad is litter
    MK(c, CRAFT_DEBRIS, ROVER);   // wheels count as gear too
    c.grounded = 1;
    CHECK(debris_classify(&c, &ON_PAD) == DC_KEEP_PAD);
    MK(c, CRAFT_DEBRIS, STAGE);   // no landing gear: a spent stage lying there
    c.grounded = 1;
    CHECK(debris_classify(&c, &ON_PAD) == DC_DEL_FLAGGED);
    MK(c, CRAFT_DEBRIS, LANDER);
    c.grounded = 1;
    c.parts[3].state = PS_DESTROYED;   // its leg is gone
    CHECK(debris_classify(&c, &ON_PAD) == DC_DEL_FLAGGED);
}

TEST(debris_class_delete_wreck) {
    static Craft c;
    MK(c, CRAFT_ROCKET, SHIP);   // still has a pod part but the sim flagged it lost
    c.destroyedFlag = 1;
    CHECK(debris_classify(&c, &FREE_) == DC_DEL_WRECK && debris_is_junk(DC_DEL_WRECK));
}

TEST(debris_class_delete_flagged_and_fragment) {
    static Craft c;
    MK(c, CRAFT_DEBRIS, BIG);
    CHECK(debris_classify(&c, &FREE_) == DC_DEL_FLAGGED);
    MK(c, CRAFT_DEBRIS, FRAG);    // 3 parts: below DEBRIS_FRAGMENT_PARTS
    CHECK(DEBRIS_FRAGMENT_PARTS == 4 && debris_classify(&c, &FREE_) == DC_DEL_FRAGMENT);
    MK(c, CRAFT_DEBRIS, ONE);
    CHECK(debris_classify(&c, &FREE_) == DC_DEL_FRAGMENT);
    CHECK(debris_is_junk(DC_DEL_FLAGGED) && debris_is_junk(DC_DEL_FRAGMENT));
}

TEST(debris_class_delete_no_pod) {
    static Craft c;
    MK(c, CRAFT_ROCKET, STAGE);   // a ship with no command part at all
    CHECK(debris_classify(&c, &FREE_) == DC_DEL_NO_POD);
    MK(c, CRAFT_ROCKET, SHIP);    // its pod destroyed (still listed until the craft is rebuilt)
    c.parts[0].state = PS_DESTROYED;
    CHECK(debris_classify(&c, &FREE_) == DC_DEL_NO_POD);
}

TEST(debris_class_delete_empty) {
    static Craft c;
    MK(c, CRAFT_ROCKET, SHIP);
    c.nparts = 0;
    CHECK(debris_classify(&c, &FREE_) == DC_DEL_EMPTY);
}

TEST(debris_class_intact_ship_kept) {
    static Craft c;
    MK(c, CRAFT_ROCKET, SHIP);   // nobody aboard, nobody flying it: still a ship
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_INTACT && !debris_is_junk(DC_KEEP_INTACT));
    MK(c, CRAFT_ROCKET, SAT);    // a probe is a command part too: a satellite
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_INTACT);
    MK(c, CRAFT_ROCKET, SHIP);   // a second pod keeps it when the first one breaks
    c.nparts = 4;
    c.parts[3].def = P_POD1;
    c.parts[3].parent = 2;
    c.parts[0].state = PS_DESTROYED;
    c.parts[1].parent = 3;       // (re-hung under the live pod so the tree is whole)
    c.parts[3].parent = -1;
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_INTACT);
}

TEST(debris_class_broken_structure_kept) {
    static Craft c;
    MK(c, CRAFT_ROCKET, SHIP);
    c.parts[2].parent = -1;   // a second root: two pieces not split yet
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_ODD && !debris_is_junk(DC_KEEP_ODD));
    MK(c, CRAFT_ROCKET, SHIP);
    c.parts[1].state = PS_DESTROYED;   // the tank between pod and engine is gone: engine hangs on nothing
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_ODD);
    MK(c, CRAFT_ROCKET, BIG);
    c.parts[0].def = P_POD1;
    c.parts[3].parent = 4;    // a loop 3 -> 4 -> 3 away from the root
    c.parts[4].parent = 3;
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_ODD);
    MK(c, CRAFT_ROCKET, SHIP);
    c.parts[1].parent = 9;    // a parent that does not exist
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_ODD);
}

// Row order: the first match wins.
TEST(debris_class_order_of_rows) {
    static Craft c;
    MK(c, CRAFT_ROCKET, SHIP);
    c.destroyedFlag = 1;
    craft_set_kept(&c, 1);
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_MARKED);        // KEEP beats WRECK
    craft_set_kept(&c, 0);
    c.crew = 1;
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_CREW);          // crew beats WRECK
    c.crew = 0;
    c.needSplit = 1;
    CHECK(debris_classify(&c, &FREE_) == DC_KEEP_PENDING);       // pending beats WRECK
    c.needSplit = 0;
    CHECK(debris_classify(&c, &FREE_) == DC_DEL_WRECK);
    MK(c, CRAFT_DEBRIS, LANDER);
    c.grounded = 1;
    c.parts[0].dockWith = 1;
    CHECK(debris_classify(&c, &ON_PAD) == DC_KEEP_DOCKED);       // docked beats pad (both keep)
}

TEST(debris_class_slot_wrapper) {
    static World w;
    static Craft c;
    memset(&w, 0, sizeof w);
    MK(c, CRAFT_DEBRIS, STAGE);
    w.crafts[0] = c;
    w.crafts[1] = c;
    w.crafts[1].uid = c.uid + 1;
    w.crafts[2] = *MK(c, CRAFT_ROCKET, SHIP);
    w.active = 1;
    CHECK(debris_classify_slot(&w, 0, 0) == DC_DEL_FLAGGED);
    CHECK(debris_classify_slot(&w, 1, 0) == DC_KEEP_ACTIVE);     // the flown slot
    CHECK(debris_classify_slot(&w, 2, 0) == DC_KEEP_INTACT);
    CHECK(debris_classify_slot(&w, 3, 0) == DC_NOT_A_CRAFT);     // empty slot
    CHECK(debris_classify_slot(&w, -1, 0) == DC_NOT_A_CRAFT);
    CHECK(debris_classify_slot(&w, WORLD_MAX_CRAFTS, 0) == DC_NOT_A_CRAFT);
}

TEST(debris_class_texts_and_junk_set) {
    int why, junk = 0;
    for (why = 0; why < DC_COUNT; why++) {
        const char *t = debris_why_text((DebrisWhy)why);
        CHECK_MSG(t && t[0] && strlen(t) <= 20, "reason %d text '%s'", why, t ? t : "(null)");
        junk += debris_is_junk((DebrisWhy)why);
    }
    CHECK(junk == 5);   // WRECK, FLAGGED, FRAGMENT, NO_POD, EMPTY: nothing else may be swept
    CHECK(debris_why_text((DebrisWhy)-1)[0] == '?' && debris_why_text(DC_COUNT)[0] == '?');
}

// ---- the save (v9) ----

static uint32_t fnv32(const unsigned char *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

TEST(debris_class_keep_survives_save) {
    static World w, back;
    static Craft bp, bp2;
    static unsigned char buf[80000];
    char name[WSFMT_NAME_LEN];
    int a, b;
    size_t n;
    memset(&w, 0, sizeof w);
    tf_ref2(&bp);
    a = tf_spawn(&w, &bp);
    b = world_add_craft(&w, &w.crafts[a]);
    CHECK(a >= 0 && b >= 0 && b != a);
    craft_set_kept(&w.crafts[b], 1);
    CHECK(!craft_kept(&w.crafts[a]) && craft_kept(&w.crafts[b]));
    n = wsfmt_encode(&w, &bp, "KEEP", buf, sizeof buf);
    CHECK(n > 0 && buf[4] == WSFMT_VERSION && WSFMT_VERSION >= WSFMT_V_KEEP);
    memset(&back, 0x5A, sizeof back);
    CHECK(wsfmt_decode(buf, n, &back, &bp2, name) == WSF_OK);
    CHECK(craft_kept(&back.crafts[b]) && !craft_kept(&back.crafts[a]));
    CHECK(back.crafts[b].keepUid == back.crafts[b].uid && back.crafts[a].keepUid == 0);
    CHECK(!craft_kept(&bp2));
}

// A file written before v9 loads with nothing marked; made here by writing the payload as version 8.
TEST(debris_class_old_save_has_no_keep) {
    static World w, back;
    static Craft bp, bp2;
    static unsigned char buf[80000];
    char name[WSFMT_NAME_LEN];
    WsIo s;
    int a;
    size_t n8, n9;
    memset(&w, 0, sizeof w);
    tf_ref2(&bp);
    a = tf_spawn(&w, &bp);
    craft_set_kept(&w.crafts[a], 1);
    n9 = wsfmt_encoded_size(&w, &bp);
    memset(&s, 0, sizeof s);
    s.cap = (size_t)-1;
    s.ver = 8;
    wsio_payload(&s, &bp, &w);   // counting pass as v8
    n8 = WSH_SIZE + s.n;
    CHECK(s.err == 0 && n8 + 4 * (size_t)(WORLD_MAX_CRAFTS + 1) + 2 == n9);   // one int less per craft (all slots + blueprint), and no site, slot (v11)
    memset(buf, 0, WSH_SIZE);
    memcpy(buf, "SKYW", 4);
    ws_put32(buf + 4, 8);
    ws_put32(buf + 20, (uint32_t)(n8 - WSH_SIZE));
    memset(&s, 0, sizeof s);
    s.p = buf + WSH_SIZE;
    s.cap = n8 - WSH_SIZE;
    s.ver = 8;
    wsio_payload(&s, &bp, &w);
    CHECK(s.err == 0 && s.n == s.cap);
    ws_put32(buf + 24, fnv32(buf + WSH_SIZE, s.n));
    memset(&back, 0x5A, sizeof back);
    CHECK(wsfmt_decode(buf, n8, &back, &bp2, name) == WSF_OK);
    CHECK(back.crafts[a].alive && back.crafts[a].uid == w.crafts[a].uid);
    CHECK(back.crafts[a].keepUid == 0 && !craft_kept(&back.crafts[a]));
}
