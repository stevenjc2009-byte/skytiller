// debugmenu_int.h - shared by debugmenu.c and debugmenu_move.c only.
#ifndef SKY_DEBUGMENU_INT_H
#define SKY_DEBUGMENU_INT_H
#include "debugmenu.h"
#include "../sim/craft.h"

Craft *debug_active_craft(void);                                 // NULL = no craft
void debug_put_orbit(Craft *c, int body);
int debug_put_land(Craft *c, int body, char *msg, int msgLen);
double debug_sun_angle(int body);                              // rad, sub-solar point
double debug_orbit_alt(int body);                              // m
#endif
