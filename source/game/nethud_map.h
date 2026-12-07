// nethud_map.h - the other player's craft on the map: orbit and icon in its owner's colour, the owner's
// name next to the icon, and the craft-list row marked with the owner's name. All no-ops unless
// netgame_on() and the craft is another player's. A remote player's empty ship while his astronaut is out
// is shown as grey DEBRIS instead (nethud_role.h); his astronaut keeps the name.
#ifndef SKY_NETHUD_MAP_H
#define SKY_NETHUD_MAP_H

#include <stdint.h>
#include "mapview_int.h"

// Colour for craft c's orbit line / icon: the owner's colour if it is another player's, else col.
uint32_t nethud_map_orbit_col(const Craft *c, uint32_t col);
uint32_t nethud_map_icon_col(const Craft *c, uint32_t col);
// The owner's name beside every other-player craft icon on the map (after draw_names).
void nethud_map_names(const MvFrame *f);
// Craft-list row text for a craft of another player ("ANNA:NAME", 13 letters at most) in the owner's
// colour: returns 1 and fills out / col; 0 = not another player's, the caller keeps its own.
int nethud_list_label(const Craft *c, char *out, int n, uint32_t *col);

#endif
