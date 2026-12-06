// savethumb.h - what the saves list draws beside a row: the rocket of that flight, the body
// it is at and the player's name for it. No 3DS headers.
#ifndef SKY_SAVETHUMB_H
#define SKY_SAVETHUMB_H

#include <stddef.h>
#include "../sim/world.h"

typedef struct {
    int ok;                          // 0 = nothing to draw (empty / unreadable)
    int body;                        // BODY_* the flight is at
    char name[WORLD_SAVENAME_LEN];   // "" = no name given
    Craft craft;                     // the rocket, folded up (no canopies / wings spread)
    float cx, cy, w, h;              // its box in local metres (centre and size)
} SaveThumb;

// Which craft of w the picture shows: the one being flown if it is a rocket; else (astronaut,
// wreckage) the nearest rocket at the same body, else any rocket, else the active craft. -1 = none.
int savethumb_pick(const World *w);

// Fills t from a save file image (decodes it; call once per read, not per frame). 1 = ok.
int savethumb_make(const void *data, size_t size, SaveThumb *t);

// Pixels per metre that fits the rocket into a boxW x boxH pixel box.
float savethumb_scale(const SaveThumb *t, float boxW, float boxH);

// A tall thin rocket would be a hair line or nothing at all: how much to widen it sideways so
// it is at least SAVETHUMB_MIN_W pixels wide. 1 = already wide enough.
#define SAVETHUMB_MIN_W 6.0f
float savethumb_stretch(const SaveThumb *t, float scale);

#endif
