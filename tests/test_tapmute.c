// test_tapmute.c - a tap on a greyed-out control is silent, any other tap sounds (ASK-A8).
#include "t.h"
#include "core/tapmute.h"

TEST(tapmute_greyed_is_silent_live_is_not) {
    tapmute_clear();
    CHECK(!tapmute_silent(50, 50));   // nothing listed: the tap sounds
    tapmute_add(10, 200, 72, 36, 1);
    tapmute_add(86, 200, 72, 36, 0);
    CHECK(tapmute_silent(10, 200) && tapmute_silent(81, 235));
    CHECK(!tapmute_silent(82, 200) && !tapmute_silent(10, 236) && !tapmute_silent(9, 210));   // just outside
    CHECK(!tapmute_silent(100, 210));
    tapmute_clear();
    CHECK(!tapmute_silent(20, 210));   // the next screen starts empty
}

TEST(tapmute_the_one_drawn_last_decides) {
    tapmute_clear();
    tapmute_add(0, 0, 100, 100, 1);
    tapmute_add(20, 20, 40, 40, 0);   // a panel or live button over the greyed one
    CHECK(!tapmute_silent(30, 30));
    CHECK(tapmute_silent(80, 80));
    tapmute_add(25, 25, 10, 10, 1);   // greyed again on top
    CHECK(tapmute_silent(30, 30));
    CHECK(!tapmute_silent(50, 50));
}

TEST(tapmute_full_list_never_mutes) {
    tapmute_clear();
    tapmute_add(0, 0, 10, 10, 1);
    for (int i = 1; i < TAPMUTE_MAX; i++) tapmute_add(100, 100, 5, 5, 0);
    CHECK(tapmute_silent(5, 5));
    tapmute_add(0, 0, 10, 10, 0);   // does not fit: it might cover the greyed one
    CHECK(!tapmute_silent(5, 5));
    tapmute_clear();
}
