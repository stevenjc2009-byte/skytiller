// debugmenu_sel.h - which teleport mode the DEBUG MENU may sit on, header-only (tests/test_audit_auui3.c).
// LAND is greyed out on a body with no surface (Sun, gas giants): the picked mode must never rest there
// (it was drawn lit AND greyed, and A / D-pad could run it into a refusal).
#ifndef SKY_DEBUGMENU_SEL_H
#define SKY_DEBUGMENU_SEL_H

enum { DBGS_ORBIT = 0, DBGS_LAND = 1, DBGS_VIEW = 2, DBGS_MODES = 3 };   // = DBG_ORBIT, DBG_LAND, DBG_VIEW (debugmenu.h)

static inline int dbgs_mode_ok(int mode, int hasSurface) { return mode >= 0 && mode < DBGS_MODES && (mode != DBGS_LAND || hasSurface); }

// The mode to rest on for this body: the same one, or ORBIT when it is not available.
static inline int dbgs_fix_mode(int mode, int hasSurface) { return dbgs_mode_ok(mode, hasSurface) ? mode : DBGS_ORBIT; }

// D-pad left / right (dir -1 / +1): the next mode that is available, wrapping.
static inline int dbgs_step_mode(int mode, int dir, int hasSurface) {
    int i, m = mode;
    for (i = 0; i < DBGS_MODES; i++) {
        m = (m + dir + DBGS_MODES) % DBGS_MODES;
        if (dbgs_mode_ok(m, hasSurface)) return m;
    }
    return DBGS_ORBIT;
}

// Look of a body row: picked > finger down on it > plain. 0 = plain, 1 = pressed, 2 = picked.
static inline int dbgs_row_look(int picked, int touching) { return picked ? 2 : touching ? 1 : 0; }

#endif
