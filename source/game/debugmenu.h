// debugmenu.h - DEBUG MENU (Settings: DEBUG MENU ON -> pause menu shows DEBUG): teleport the
// active craft to any body (orbit / land) and take whole-planet pictures (view).
// Off by default; the flight scene dispatches to it while paused (flight.c).
#ifndef SKY_DEBUGMENU_H
#define SKY_DEBUGMENU_H

enum { DBG_ORBIT = 0, DBG_LAND, DBG_VIEW, DBG_MODES };

// Teleport the active craft. Returns 0 on success, -1 refused (msg = short reason, upper case).
//  ORBIT: circular prograde orbit just above atmosphere / highest terrain, on the sunlit side.
//  LAND : upright at rest on the flattest sunlit ground near the sub-solar point (needs a surface).
//  VIEW : ORBIT, plus a frozen whole-planet picture (photo mode; B / START leaves it).
// Leaves the world consistent: SOI, warp 1x, rest flags, heat, camera, flight counted as unsaved.
int debug_teleport(int body, int mode, char *msg, int msgLen);

void debugmenu_open(void);        // from the pause menu
void debugmenu_close(void);       // forget menu + photo state (scene leave)
int debugmenu_active(void);       // paused and the menu or the picture is up
int debugmenu_photo(void);        // paused and the whole-planet picture is up
void debugmenu_update(void);      // paused step while active
void debugmenu_draw_top(void);    // menu: info overlay on top of the flight view
void debugmenu_draw_photo(void);  // photo: replaces the whole top screen
void debugmenu_draw_bottom(void);

// AUTOPILOT toggle (bottom screen, off at boot): when on, the map's NAVIGATE TO panel offers
// FLY HERE AUTOMATICALLY. The EARTH TEX toggle beside it swaps planettex A / B (not saved).
int debugmenu_autopilot(void);
void debugmenu_set_autopilot(int on);

#endif
