// worldsave_fmt.h - pure (host-compilable) save file format for a flight:
// header (magic "SKYW", version, payload length, checksum, name, description)
// + payload. Version 2+ payload: blueprint Craft + World written field by field
// (worldsave_io.c), so a new field needs only a version bump + default and every
// older file still loads. Version 1 (raw structs, up to commit bfd7412) is read
// through a frozen copy of that layout (worldsave_v1.c). Damaged files, newer
// versions and non-finite numbers are refused, never loaded.
#ifndef SKY_WORLDSAVE_FMT_H
#define SKY_WORLDSAVE_FMT_H

#include <stddef.h>
#include "../sim/world.h"

#define WSFMT_VERSION 11   // bump when a field is added (see worldsave_io.c); 4 = goals, 5 = part size / fill, 6 = docking, 7 = goals 2 / records, 8 = teleported mark, save name, drive, paint, launch pad, 9 = KEEP mark, 10 = part flips (flip.h), 11 = launch site
#define WSFMT_V_SIZES 5   // first version with Part.sizeW / sizeH / emptyFrac (fairing shells)
#define WSFMT_V_DOCK 6    // first version with Part.inv / dockWith / seated (docking, GAME-3)
#define WSFMT_V_GOALS2 7  // first version with Part.ship, Craft.been / rec / ships and the five newer goal kinds
#define WSFMT_V_TELEPORT 8   // first version with Craft.teleported (debug teleports count for nothing)
#define WSFMT_V_DRIVE 8   // first version with Craft.driveM / driveBody and the DRIVE goal (rover wheels, NEW-8)
#define WSFMT_V_PAINT 8   // first version with Part.paint
#define WSFMT_V_PAD 8     // first version with World.pad (single player picks its launch pad)
#define WSFMT_V_KEEP 9    // first version with the KEEP mark (Craft.keepUid, debris_class.h)
#define WSFMT_V_SITE 11   // first version with World.site / slot (launchsite.h: the launch site and the ground of sites)
#define WSFMT_DESC_LEN 64
#define WSFMT_NAME_LEN 24

enum {
    WSF_OK = 0,
    WSF_SHORT = -1,     // file shorter than header / payload
    WSF_MAGIC = -2,     // not a Skytiller world save
    WSF_VERSION = -3,   // newer format version than this build reads
    WSF_SIZES = -4,     // version-1 file from a build with another struct layout
    WSF_CRC = -5,       // corrupted payload
    WSF_RANGE = -6,     // fields out of range or not finite, or bad counts
    WSF_ARGS = -7
};

// File size wsfmt_encode will produce for this world (depends on part / flag counts).
size_t wsfmt_encoded_size(const World *w, const Craft *bp);

// Writes the file image (current version) into out (cap bytes). Returns bytes
// written, 0 on error.
size_t wsfmt_encode(const World *w, const Craft *bp, const char *bpName,
                    void *out, size_t cap);

// Validates and unpacks. On failure world/bp/bpName are left untouched.
int wsfmt_decode(const void *data, size_t size, World *w, Craft *bp, char bpName[WSFMT_NAME_LEN]);
// The decoder's own range / finite checks on a world and its design, for a caller that reworks them after decoding
// (craft_relayout recomputes mass and inertia: a part stamped 1e20 m out turns inertia into inf). 1 = fine.
int wsfmt_valid(const World *w, const Craft *bp);

// Description of the save. Same checks as decode except the range checks of
// the payload (header + FNV checksum only, no big copies). Returns WSF_*.
int wsfmt_peek(const void *data, size_t size, char *desc, int descLen);

// Display copy of a design/craft name: '_' (used in file names) -> space; an
// empty name becomes `fallback`. Used by the HUD, menu and save list alike.
void wsfmt_display_name(char *dst, int n, const char *src, const char *fallback);

// "FALCON - EARTH ORBIT - T+01:23:45" for the active craft of w.
void wsfmt_describe(const World *w, char *desc, int descLen);

#endif
