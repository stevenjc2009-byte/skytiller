// mapview_markbtn.h - the MARK button's state on the map. The button is lit while a mark of mine is
// shown (the net's answer is the only record that one exists), or while MARK is armed waiting for
// the tap. Pressing it with a mark shown takes the mark away; otherwise it arms / disarms.
// Pure logic, header-only: tests/test_mapmarkbtn.c.
#ifndef SKY_MAPVIEW_MARKBTN_H
#define SKY_MAPVIEW_MARKBTN_H

#include <stdint.h>

typedef struct {
    int armed;           // the next tap on the map places a mark
    int hidden;          // the mark the net still shows was taken away by the button
    uint32_t lastAge;    // age of my mark at the last poll (a younger one = a new mark)
} MvMarkBtn;

static inline void mvmb_init(MvMarkBtn *b) {
    b->armed = 0;
    b->hidden = 0;
    b->lastAge = 0xffffffffu;
}

// Every frame, with the net's answer for my mark (have = shown now, age = ms since it came).
static inline void mvmb_poll(MvMarkBtn *b, int have, uint32_t age) {
    if (!have) {
        b->hidden = 0;
        b->lastAge = 0xffffffffu;
        return;
    }
    if (age < b->lastAge) b->hidden = 0;   // newer than the one taken away
    b->lastAge = age;
}

// 1 = my mark is on the map.
static inline int mvmb_exists(const MvMarkBtn *b, int have) { return have && !b->hidden; }

// 1 = the button is lit.
static inline int mvmb_lit(const MvMarkBtn *b, int have) { return b->armed || mvmb_exists(b, have); }

// The button was pressed. 1 = it took my mark away, 0 = it armed / disarmed.
static inline int mvmb_press(MvMarkBtn *b, int have) {
    if (mvmb_exists(b, have)) {
        b->hidden = 1;
        b->armed = 0;
        return 1;
    }
    b->armed = !b->armed;
    return 0;
}

// A mark was just placed.
static inline void mvmb_placed(MvMarkBtn *b) {
    b->armed = 0;
    b->hidden = 0;
    b->lastAge = 0xffffffffu;
}

#endif
