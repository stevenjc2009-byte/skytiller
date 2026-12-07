// craftdraw_heatbar.h - the small heat bar drawn on a part of a craft in flight while it is getting
// hot (re-entry, the Sun, working equipment). Its fraction rule is heat_bar_frac (sim/heat.h).
#ifndef SKY_CRAFTDRAW_HEATBAR_H
#define SKY_CRAFTDRAW_HEATBAR_H

#include "craftdraw_int.h"

// Once per drawn craft, after everything else: a 3 px bar on each part heat_bar_frac() shows.
void cd_draw_heatbars(const CdCtx *x);

#endif
