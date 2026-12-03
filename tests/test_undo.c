// test_undo.c - the builder's undo / redo ring (source/sim/undo.c).
#include <string.h>
#include "t.h"
#include "sim/undo.h"

static UndoRing s_u;   // big: keep it off the stack
static Craft s_c;

// A "design" of k parts, each with def = k so different k never compare equal.
static void set_design(int k) {
    memset(&s_c, 0, sizeof s_c);
    s_c.nparts = k;
    for (int i = 0; i < k; i++) s_c.parts[i].def = (uint8_t)k;
}

// edit: push the current design, then make it have k parts
static void edit_to(int k, int ex) {
    undo_push(&s_u, &s_c, ex, 0);
    set_design(k);
}

TEST(undo_basic_undo_redo) {
    undo_clear(&s_u);
    set_design(1);
    edit_to(2, 5);
    edit_to(3, 6);
    int e0, e1;
    CHECK(undo_can_undo(&s_u) && !undo_can_redo(&s_u));
    CHECK(undo_undo(&s_u, &s_c, 7, 0, &e0, &e1) == 1);
    CHECK(s_c.nparts == 2 && s_c.parts[1].def == 2 && e0 == 6);
    CHECK(undo_undo(&s_u, &s_c, 6, 0, &e0, &e1) == 1);
    CHECK(s_c.nparts == 1 && e0 == 5);
    CHECK(undo_undo(&s_u, &s_c, 5, 0, &e0, &e1) == 0);   // nothing older
    CHECK(s_c.nparts == 1);
    CHECK(undo_can_redo(&s_u));
    CHECK(undo_redo(&s_u, &s_c, &e0, &e1) == 1 && s_c.nparts == 2);
    CHECK(undo_redo(&s_u, &s_c, &e0, &e1) == 1 && s_c.nparts == 3 && e0 == 7);
    CHECK(undo_redo(&s_u, &s_c, &e0, &e1) == 0);
    CHECK(!undo_can_redo(&s_u));
}

TEST(undo_new_edit_drops_redo) {
    undo_clear(&s_u);
    set_design(1);
    edit_to(2, 0);
    edit_to(3, 0);
    int e0, e1;
    undo_undo(&s_u, &s_c, 0, 0, &e0, &e1);   // 2 parts, redo holds 3
    CHECK(undo_can_redo(&s_u));
    edit_to(5, 0);                            // a fresh edit from 2 parts
    CHECK(!undo_can_redo(&s_u));
    CHECK(s_c.nparts == 5);
    undo_undo(&s_u, &s_c, 0, 0, &e0, &e1);
    CHECK(s_c.nparts == 2);
    undo_undo(&s_u, &s_c, 0, 0, &e0, &e1);
    CHECK(s_c.nparts == 1);
    CHECK(!undo_can_undo(&s_u));
}

TEST(undo_overflow_keeps_newest) {
    undo_clear(&s_u);
    set_design(1);
    for (int k = 2; k <= 60; k++) edit_to(k, 0);   // 59 edits, ring holds far fewer
    int e0, e1, steps = 0;
    while (undo_undo(&s_u, &s_c, 0, 0, &e0, &e1)) steps++;
    CHECK(steps == UNDO_CAP - 1);
    CHECK(s_c.nparts == 60 - (UNDO_CAP - 1));   // the oldest were dropped, not the newest
    int back = 0;
    while (undo_redo(&s_u, &s_c, &e0, &e1)) back++;
    CHECK(back == UNDO_CAP - 1 && s_c.nparts == 60);
}

TEST(undo_noop_edit_not_stored) {
    undo_clear(&s_u);
    set_design(2);
    CHECK(undo_push(&s_u, &s_c, 0, 0) == 1);
    CHECK(undo_push(&s_u, &s_c, 0, 0) == 0);   // same design again: no second snapshot
    set_design(3);
    CHECK(undo_push(&s_u, &s_c, 0, 0) == 1);
    undo_discard_last(&s_u);
    int e0, e1;
    CHECK(undo_undo(&s_u, &s_c, 0, 0, &e0, &e1) == 1 && s_c.nparts == 2);
}

TEST(undo_clear_empties) {
    undo_clear(&s_u);
    set_design(1);
    edit_to(2, 0);
    int e0, e1;
    undo_undo(&s_u, &s_c, 0, 0, &e0, &e1);
    undo_clear(&s_u);
    CHECK(!undo_can_undo(&s_u) && !undo_can_redo(&s_u));
    CHECK(undo_undo(&s_u, &s_c, 0, 0, &e0, &e1) == 0);
    CHECK(undo_redo(&s_u, &s_c, &e0, &e1) == 0);
}

TEST(undo_memory_size) {
    CHECK(sizeof(UndoRing) < 128 * 1024);
}

TEST(undo_discard_brings_redo_back) {
    int e0, e1;
    undo_clear(&s_u);
    set_design(1);
    edit_to(2, 0);
    edit_to(3, 0);
    CHECK(undo_undo(&s_u, &s_c, 0, 0, &e0, &e1) == 1 && undo_undo(&s_u, &s_c, 0, 0, &e0, &e1) == 1);
    CHECK(s_c.nparts == 1);
    CHECK(undo_push(&s_u, &s_c, 0, 0) == 1);   // a part is picked up ...
    CHECK(!undo_can_redo(&s_u));
    undo_discard_last(&s_u);                   // ... and put back where it was
    CHECK(undo_redo(&s_u, &s_c, &e0, &e1) == 1 && s_c.nparts == 2);
    CHECK(undo_redo(&s_u, &s_c, &e0, &e1) == 1 && s_c.nparts == 3);
}
