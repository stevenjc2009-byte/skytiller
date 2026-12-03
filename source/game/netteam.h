// netteam.h - multiplayer TEAM: the bottom screen panel (who is here, WARP TOGETHER, HAND OVER, quick
// messages, races), the WARP TOGETHER question of the flight screens, and where messages are shown.
// netteam.c: state, messages, actions. netteam_draw.c: the panel's touch and pictures.
#ifndef SKY_NETTEAM_H
#define SKY_NETTEAM_H

#include <stdint.h>

enum { NTM_CLOSED, NTM_MAIN, NTM_SAY, NTM_RACE };

void netteam_frame(void);               // once per frame (netplay_frame): messages, race news, closes itself
int netteam_page(void);                 // NTM_*; not NTM_CLOSED = it has the whole bottom screen
void netteam_show(int page);
const char *netteam_line(uint32_t *col);   // the newest message while it is fresh, "" = none
void netteam_tell(const char *text, uint32_t col);   // a message on the screen the player is at

// ---- the panel (call instead of the screen's own while netteam_page()) ----
void netteam_update(void);
void netteam_draw(void);

// ---- WARP TOGETHER ----
int netteam_asked(int *player);         // flying and another player asks for more warp: the level. 0 = no (or NO was tapped)
void netteam_warp(void);                // yes to it
int netteam_ask_update(float x, float y, float w, float h);   // the question as a bar. 1 = the bar is shown
int netteam_ask_draw(float x, float y, float w, float h);     // the same bar drawn. 0 = not shown
void netteam_ask_label(char *out, int n);   // "WARP TOGETHER 50x"

// ---- race panel of the flight top screen ----
void netteam_draw_race(void);
int netteam_race_h(void);               // its height, 0 = not shown

#endif
