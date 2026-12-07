// netteam_geom.h - where the TEAM panel's buttons sit on the bottom screen (netteam_draw.c), as plain numbers
// so tests/test_ui4.c can check them: on screen, no two overlap, none smaller than the quick-message buttons.
// Header-only, no drawing. Left-handed play mirrors a button with uiopt_mx (core/uiopt.h), except the 12 quick
// messages, which keep their places.
#ifndef SKY_NETTEAM_GEOM_H
#define SKY_NETTEAM_GEOM_H

#include "../net/net_proto.h"
#include "netteam.h"

typedef struct { float x, y, w, h; } NtgRect;

#define NTG_SAY_W 98.0f           // a quick-message button: the smallest touch target on the page
#define NTG_SAY_H 38.0f

// The newest message (netteam_draw.c) is right-aligned at x 306 beside the big page title (MESSAGES ends at x 112):
// at most this many characters (6 px each) in a row, the rest goes on a second row under it.
#define NTG_LINE_MAXCH 32

// Quick message i (NET_SAY_*): 3 to a row, 4 rows, y 28..192.
static inline NtgRect ntg_say(int i) {
    NtgRect r = { 10.0f + (float)(i % 3) * 101.0f, 28.0f + (float)(i / 3) * 42.0f, NTG_SAY_W, NTG_SAY_H };
    return r;
}

// BACK, full width on the other pages; on the MESSAGES page it shares the row with TYPE...
static inline NtgRect ntg_back(int sayPage) {
    NtgRect r = { 10.0f, 198.0f, sayPage ? 147.0f : 300.0f, 38.0f };
    return r;
}
// Where BACK goes from a TEAM page. MAIN closes the panel; the sub-pages return to MAIN, but netteam_show refuses any
// page while the session is not joined (a lost link, a resync), so then they close the panel instead of sticking.
static inline int ntg_back_target(int page, int joined) {
    return page == NTM_MAIN || !joined ? NTM_CLOSED : NTM_MAIN;
}
// TYPE...: the keyboard for a typed team message (MESSAGES page only).
static inline NtgRect ntg_type(void) {
    NtgRect r = { 163.0f, 198.0f, 147.0f, 38.0f };
    return r;
}

// The WARP TOGETHER ask bar on the flight HUD (netteam.c netteam_ask_draw): its label is drawn in the big font (12 px a
// letter) only when it leaves 4 px each side inside the YES button boxW wide; WARP TOGETHER 1000x and up do not.
static inline int ntg_ask_big(int chars, float boxW) { return (float)chars * 12.0f <= boxW - 8.0f; }

#endif
