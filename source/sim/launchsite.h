// launchsite.h - the launch sites of Earth: where a rocket may start, and who may share a pad.
// Pure model (host-compilable, no state). Four sites side by side along +angle from the first pad:
//   site 1, 2, 3  one craft each (capacity 1)
//   site 4        the JOINT pad: two craft side by side (capacity 2, slots 0 and 1)
// Five "berths" in all, numbered 0..4 along the strip; berth b stands LAUNCHSITE_PITCH * b metres of arc from
// the centre of site 1. Berth 0 is exactly today's pad, so a flight saved before sites existed is unchanged.
// In "sites ground" (terrain_set_sites) terrain_pad_angle(b) is the angle of berth b and terrain_pads() is 5, so
// blueprint_spawn(bp, out, t, uid, berth) puts a craft on its berth. Multiplayer relay: net_proto.h NET_SITES.
#ifndef SKY_LAUNCHSITE_H
#define SKY_LAUNCHSITE_H

#include "sim/world.h"

#define LAUNCHSITE_COUNT 4          // sites 1..4
#define LAUNCHSITE_BERTHS 5         // 3 single pads + the 2 spaces of the joint pad
#define LAUNCHSITE_MAX_SLOTS 2
#define LAUNCHSITE_DEFAULT 1
// Metres of arc between two berths. The widest craft planned for is LAUNCHSITE_CRAFT_WIDTH across (legs and
// side boosters included); the gap of the pad-taken test (PAD_CLEAR, 40 m) stays free between two of them.
#define LAUNCHSITE_PITCH 100.0
#define LAUNCHSITE_CRAFT_WIDTH 60.0
#define LAUNCHSITE_GAP 40.0
// The ground stays flat this far past the last berth (the flat half-width of one pad, as before).
#define LAUNCHSITE_FLAT_PAST 40.0

int launchsite_valid(int site);                       // 1 = site is 1..4
int launchsite_capacity(int site);                    // 1, 1, 1, 2; 0 = no such site
const char *launchsite_name(int site);                // "PAD 1".."PAD 3", "JOINT PAD"; "" = no such site
int launchsite_slot_valid(int site, int slot);        // 1 = slot is 0..capacity-1 of a real site
int launchsite_berth(int site, int slot);             // 0..4, -1 = no such site / slot
int launchsite_berth_site(int berth, int *slot);      // the site (1..4) a berth belongs to, 0 = no such berth
double launchsite_pad_x(int site, int slot);          // metres of arc from the centre of site 1, along +angle; 0 for none
double launchsite_angle(int site, int slot);          // angle on Earth (rad) of that pad centre
double launchsite_flat_end(void);                     // metres from site 1 where the flat ground ends (before its blend)
int launchsite_clamp(int site);                       // an id from a file / the wire: 0 or invalid -> default site

// The ground the world stands on: sites ground when the world has a site (or `online`), else the old pads
// (w->pad). Only rebuilds the terrain cache when something changes, so it is cheap to call every frame.
void launchsite_set_ground(const World *w, int online);

#endif
