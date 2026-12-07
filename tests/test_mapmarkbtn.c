// test_mapmarkbtn.c - the map's MARK button: lit while my mark is shown (or armed), a press with a
// mark shown takes it away (game/mapview_markbtn.h).
#include "t.h"
#include "../source/game/mapview_markbtn.h"

// Simulated net answer for my mark: shown from `from` ms for 6000 ms.
static int net_have(uint32_t now, uint32_t from, uint32_t *age) {
    *age = now - from;
    return now >= from && *age < 6000u;
}

TEST(markbtn_lit_follows_mark) {
    MvMarkBtn b;
    uint32_t now, age;
    mvmb_init(&b);
    CHECK(!mvmb_lit(&b, 0));
    CHECK(mvmb_press(&b, 0) == 0 && b.armed && mvmb_lit(&b, 0));     // armed: lit, waiting for the tap
    CHECK(mvmb_press(&b, 0) == 0 && !b.armed && !mvmb_lit(&b, 0));   // pressed again: not armed
    mvmb_press(&b, 0);
    mvmb_placed(&b);                                                  // the tap placed it
    CHECK(!b.armed);
    for (now = 1000; now < 7000; now += 100) {                        // mark shown 1000..7000
        int have = net_have(now, 1000, &age);
        mvmb_poll(&b, have, age);
        CHECK_MSG(mvmb_lit(&b, have), "not lit at %u ms while the mark is shown", (unsigned)now);
    }
    {   // the mark ran out: the light goes out with it
        int have = net_have(7100, 1000, &age);
        mvmb_poll(&b, have, age);
        CHECK(!have && !mvmb_lit(&b, have));
    }
}

TEST(markbtn_press_removes_mark) {
    MvMarkBtn b;
    uint32_t age;
    int have;
    mvmb_init(&b);
    mvmb_placed(&b);
    have = net_have(1500, 1000, &age);
    mvmb_poll(&b, have, age);
    CHECK(mvmb_lit(&b, have));
    CHECK(mvmb_press(&b, have) == 1);                 // untoggle: the mark goes
    CHECK(!mvmb_exists(&b, have) && !mvmb_lit(&b, have));
    have = net_have(2500, 1000, &age);                // the net still carries it for a while
    mvmb_poll(&b, have, age);
    CHECK(have && !mvmb_exists(&b, have) && !mvmb_lit(&b, have) && !b.armed);
    CHECK(mvmb_press(&b, have) == 0 && b.armed);      // next press arms again, it does not "remove" twice
    mvmb_placed(&b);                                  // a new mark
    have = net_have(3000, 3000, &age);
    mvmb_poll(&b, have, age);
    CHECK(mvmb_exists(&b, have) && mvmb_lit(&b, have));   // the new one shows although the old one was taken away
}

// A new mark from the net (not placed through the button's own path) is not hidden by the old take-away.
TEST(markbtn_new_mark_after_removed) {
    MvMarkBtn b;
    uint32_t age;
    int have;
    mvmb_init(&b);
    have = net_have(1200, 1000, &age);
    mvmb_poll(&b, have, age);
    mvmb_press(&b, have);
    have = net_have(5000, 1000, &age);
    mvmb_poll(&b, have, age);
    CHECK(!mvmb_exists(&b, have));
    have = net_have(5200, 5000, &age);                // newer mark, younger age
    mvmb_poll(&b, have, age);
    CHECK(mvmb_exists(&b, have) && mvmb_lit(&b, have));
    have = net_have(7000, 7000, &age);                // gone again: the state resets
    (void)have;
    mvmb_poll(&b, 0, 0);
    CHECK(!b.hidden && b.lastAge == 0xffffffffu);
}

// Lit comes only from "a mark exists" (or armed): no other flag can keep it on.
TEST(markbtn_lit_is_derived) {
    MvMarkBtn b;
    mvmb_init(&b);
    CHECK(!mvmb_lit(&b, 0));
    CHECK(mvmb_lit(&b, 1));                 // the net shows a mark: lit, whatever happened before
    b.hidden = 1;
    CHECK(!mvmb_lit(&b, 1));
    b.hidden = 0;
    CHECK(!mvmb_lit(&b, 0));                // the mark ran out: dark
}
