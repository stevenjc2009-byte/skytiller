// nethud_logic.h - the other player's HUD line and the race notices, as plain logic (no libctru, no
// drawing): host-tested in tests/test_nethud.c. nethud.c draws and posts what this works out.
#ifndef SKY_NETHUD_LOGIC_H
#define SKY_NETHUD_LOGIC_H

#include <stdint.h>
#include "../sim/world.h"

// ---- the HUD line ----
enum { NHC_NAME = 0, NHC_TEXT, NHC_DIM, NHC_WARN, NHC_BAD };     // colour roles
#define NH_ROWS 6
#define NH_CHARS 22
#define NH_CELLS 20      // letters across a panel row (135 px - padding, 6 px glyphs)

typedef struct { char l[NH_CHARS], r[NH_CHARS]; uint8_t lc, rc; } NhRow;
typedef struct { NhRow row[NH_ROWS]; int n; } NhLine;

// What the line shows. otherName "" = nobody there; have = the other has a craft in the world;
// dist (m) / rel (m/s) to the nearest of its craft; warpBy = name of the player holding the warp down
// ("" = none or me); lost = the connection is down and being re-made; connected = the other is in.
typedef struct {
    const char *otherName;
    int have, lost, connected;
    double dist, rel;
    const char *warpBy;
} NhInfo;

// Fill the rows. full != 0: the flight HUD panel (up to NH_ROWS rows); 0: the map's two-row panel.
// Returns the row count (0 = nothing to show).
int nh_line_build(NhLine *out, const NhInfo *in, int full);

// ---- race notices ----
#define NH_SEEN_MAX 32
#define NH_NOTICE_MAX 4
typedef struct { int uid; uint32_t orb, land; } NhSeen;           // bit b = notice for body b already given
typedef struct { NhSeen s[NH_SEEN_MAX]; int n, next; } NhNotices;
typedef struct { char text[48]; int owner; } NhNotice;

void nh_notices_reset(NhNotices *n);
// Look at every other player's craft in w (names[id] = the player's name). A craft first met already in
// orbit / landed is taken as old news; one seen changing state makes one notice per craft and body.
// Returns how many were written to out (at most NH_NOTICE_MAX).
int nh_notices_scan(NhNotices *n, const World *w, const char *const *names, NhNotice *out);

// The craft of another player nearest to world position pos (rockets and astronauts, not debris);
// -1 = none. *dist in m.
int nh_nearest_remote(const World *w, Vec2d pos, int owner, double *dist);

#endif
