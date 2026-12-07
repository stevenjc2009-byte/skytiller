// flight_pause_act.h - does the pause menu's LEAVE SESSION? question stay up (flight_pause.c), as a plain decision
// so tests/test_audit_aust.c can check it. Header-only.
#ifndef SKY_FLIGHT_PAUSE_ACT_H
#define SKY_FLIGHT_PAUSE_ACT_H

// The question belongs to a paused online session. It is dropped when the menu closes, and also when there is no
// session: s_asking is a static that outlives flight_leave, so one left up when the link dropped came back as a
// "LEAVE SESSION?" panel on the next single player pause.
static inline int fpa_asking(int asking, int paused, int online) {
    if (!online || !paused) return 0;
    return asking;
}

#endif
