// demo.h - ready-made demo crafts built through blueprint_* (autotest + first launch).
// Names: "basic", "twostage", "lander", "lander_top", "boosters", "fairing", "maxparts"
// (CRAFT_MAX_PARTS parts: demo_big_rocket).
#ifndef SKY_DEMO_H
#define SKY_DEMO_H

#include "../sim/craft.h"

// Build design `name` into bp (cleared first, autostaged). 0 on success, -1 if the
// name is unknown or an attach failed.
int demo_build(const char *name, Craft *bp);

// Name of demo i (0..demo_count()-1).
int demo_count(void);
const char *demo_name(int i);

// Many-stage stress rocket of `want` parts (fewer if a part would not fit); not autostaged.
// Returns nparts.
int demo_big_rocket(Craft *bp, int want);

// Display crafts "show1".. that between them use every part (demo_show.c); demo_build builds
// them too. demo_show_build: 0 = done, -1 = row *bad would not fit, 1 = no such craft.
int demo_show_count(void);
const char *demo_show_name(int i);
int demo_show_build(const char *name, Craft *bp, int *bad);

#endif
