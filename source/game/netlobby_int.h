// netlobby_int.h - the multiplayer lobby scene ("netlobby"): state shared by netlobby.c (logic) and
// netlobby_draw.c (both screens). Layout numbers are the same as settings_scene.c / saves.c.
#ifndef SKY_NETLOBBY_INT_H
#define SKY_NETLOBBY_INT_H

#include <stddef.h>
#include "net/net_proto.h"

// pages
enum { LB_HOME, LB_SERVER, LB_LOCAL, LB_FIND, LB_LOBBY, LB_LIST };   // LIST: the saved servers (netlobby_servers.c)

typedef struct {
    int page, sel;
    float t;
    int confirm;                // 1 = "LEAVE THE GAME?" (LIST page: "DELETE THIS SERVER?") is up
    int scanning;               // a scan is running
    int scanFailed;             // the last scan could not start: scanErr says why
    int off;                    // first game shown in the list
    char scanErr[64];
    char msg[64];               // a refusal to start (shown red on the page)
} Lb;

extern Lb g_lb;

#define LB_X 14.0f              // rows: as settings_scene.c
#define LB_W 292.0f
#define LB_BACK_Y 192.0f
#define LB_BACK_H 34.0f
#define LB_BACK_W 120.0f        // SERVER page: BACK, and SAVED SERVERS beside it
#define LB_LIST_DX 132.0f
#define LB_LIST_W 160.0f
#define LB_ROWS 5               // games shown in the find list
#define LB_ROW_Y0 36.0f
#define LB_ROW_H 26.0f
#define LB_ROW_GAP 3.0f

// page geometry used by both files
float lb_home_y(int i);         // HOME buttons
float lb_form_y(int i);         // JOIN SERVER rows 0..4 (address, name, code, connect, back)
float lb_local_y(int i);        // LOCAL PLAY rows 0..3 (name, host, find, back)
float lb_game_y(int i);         // list row i (0..LB_ROWS-1)
// Text that fits maxChars small-font cells (ends with ".." when cut).
void lb_fit(char *out, size_t cap, const char *s, int maxChars);

// The 3DS keyboard. 1 = buf changed (the caller saves).
int lb_edit(char *buf, size_t cap, const char *hint, int maxLen, int allowEmpty, int (*clean)(char *, size_t));
void lb_go(int page);
void lb_edit_addr(void);        // the picked server's address / code, then saved
void lb_edit_code(void);
void lb_servers_update(void);
void lb_servers_draw_top(void);
void lb_servers_draw(void);

void netlobby_draw_top(void);
void netlobby_draw_bottom(void);

#endif
