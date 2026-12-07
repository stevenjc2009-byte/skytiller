// test_audit_aurel.c - audit of the updater feed edge cases and the HUD distance width (tag -aurel).
// ffmt_dist itself is compiled in test_flight_hud.c (it includes game/flight_fmt.c); only the header is used here.
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "game/flight_fmt.h"
#include "net/updfeed.h"

#define SHA "00112233445566778899aabbccddeeff00112233445566778899AABBCCDDEEFF"

static int parse(UpdInfo *u, const char *s) { return upd_parse(u, s, strlen(s)); }

// ---- updater: version order across digit counts (0.3.1 vs 0.3.10 vs 0.4.0) ----
static int newer(const char *feed, const char *have) {
    char t[160];
    UpdInfo u;
    snprintf(t, sizeof t, "skytiller-update 1\nversion=%s\nsize=5\nsha256=" SHA "\n", feed);
    return parse(&u, t) == 0 ? upd_newer(&u, have) : -1;
}

TEST(aurel_version_order) {
    CHECK(newer("0.3.10", "0.3.1") == 1);       // 10 > 1 as numbers, not as text
    CHECK(newer("0.3.1", "0.3.10") == 0);
    CHECK(newer("0.4.0", "0.3.10") == 1);
    CHECK(newer("0.3.10", "0.4.0") == 0);
    CHECK(newer("0.3.1", "0.3.1") == 0);
    CHECK(newer("1.0.0", "0.99.99") == 1);
    CHECK(newer("0.3.2", "0.3.1") == 1);
    CHECK(newer("0.3.1", "") == 0);             // an unreadable own version never claims an update
    CHECK(newer("0.3", "0.3.1") == -1);         // a feed that is not x.y.z is refused whole
    CHECK(newer("0.3.1.1", "0.3.1") == -1);
    CHECK(newer("0.3.1 ", "0.3.1") == -1);
}

// release.sh refuses these; the reader must refuse them too (a published bad file = no player can update).
TEST(aurel_feed_limits) {
    char t[2600], note[200];
    UpdInfo u;
    int i;
    memset(note, 'A', sizeof note - 1);
    note[130] = 0;
    snprintf(t, sizeof t, "skytiller-update 1\nversion=0.3.1\nsize=5\nsha256=" SHA "\nnote=%s\n", note);
    CHECK(parse(&u, t) < 0);                    // one line over 127 bytes spoils the whole file
    note[100] = 0;
    snprintf(t, sizeof t, "skytiller-update 1\nversion=0.3.1\nsize=5\nsha256=" SHA "\nnote=%s\n", note);
    CHECK(parse(&u, t) == 0 && u.nnotes == 1 && strlen(u.note[0]) == UPD_NOTE_LEN - 1);   // long note: cut, not refused
    snprintf(t, sizeof t, "skytiller-update 1\nversion=0.3.1\nsize=5\nsha256=" SHA "\n");
    for (i = 0; i < 8; i++) strcat(t, "note=Line\n");
    CHECK(parse(&u, t) == 0 && u.nnotes == UPD_NOTES);   // a 7th and 8th note are dropped
    snprintf(t, sizeof t, "skytiller-update 1\nversion=0.3.1\nsize=67108864\nsha256=" SHA "\n");
    CHECK(parse(&u, t) == 0 && u.size == 67108864u);
    snprintf(t, sizeof t, "skytiller-update 1\nversion=0.3.1\nsize=67108865\nsha256=" SHA "\n");
    CHECK(parse(&u, t) < 0);
    snprintf(t, sizeof t, "skytiller-update 1\nversion=0.3.1\nsize=5\nsha256=" SHA "\n");
    CHECK(parse(&u, t) == 0);
    i = (int)strlen(t);
    memset(t + i, '\n', 2049 - (size_t)i);      // 2049 bytes: one over the limit
    t[2049] = 0;
    CHECK(parse(&u, t) < 0);
    t[2048] = 0;
    CHECK(parse(&u, t) == 0);
}

// ---- HUD ALTITUDE box is 110 px wide, a big glyph 12 px: at most 9 characters ----
TEST(aurel_dist_fits_hud_box) {
    static const double v[] = {0.0, 0.4, 0.6, 9999.4, 9999.5, 10000.0, 999949.0, 999950.0, 999999.0, 1.0e6,
                               999999499.0, 999999500.0, 999999999.0, 1.0e9, 4.21e9, 5.0e10, 999994999999.0,
                               999995000000.0, 1.0e12, 1.5e12, 2.0e13, 999994999999999.0, 1.0e15, 1.0e17,
                               1.0e19, 1.0e30};
    char b[32];
    unsigned i;
    for (i = 0; i < sizeof v / sizeof v[0]; i++) {
        ffmt_dist(b, sizeof b, v[i]);
        CHECK_MSG(strlen(b) <= 9, "ffmt_dist(%g) = \"%s\" is %d chars", v[i], b, (int)strlen(b));
    }
}

TEST(aurel_dist_big_values) {
    char b[32];
    ffmt_dist(b, sizeof b, 1.0e12);
    CHECK_MSG(strcmp(b, "1.00 Tm") == 0, "got \"%s\"", b);
    ffmt_dist(b, sizeof b, 999999999.0);        // rounds up: 1.00 Gm, not "1000000 km"
    CHECK_MSG(strcmp(b, "1.00 Gm") == 0, "got \"%s\"", b);
    ffmt_dist(b, sizeof b, 999994999999.0);
    CHECK_MSG(strcmp(b, "999.99 Gm") == 0, "got \"%s\"", b);
    ffmt_dist(b, sizeof b, 999995000000.0);     // rounds up: 1.00 Tm, not "1000.00 Gm"
    CHECK_MSG(strcmp(b, "1.00 Tm") == 0, "got \"%s\"", b);
    ffmt_dist(b, sizeof b, 2.5e13);
    CHECK_MSG(strcmp(b, "25.00 Tm") == 0, "got \"%s\"", b);
    ffmt_dist(b, sizeof b, 1.0e15);
    CHECK_MSG(strcmp(b, "1.00 Pm") == 0, "got \"%s\"", b);
    ffmt_dist(b, sizeof b, 4.21e9);             // unchanged
    CHECK(strcmp(b, "4.21 Gm") == 0);
    ffmt_dist(b, sizeof b, -2.5e13);
    CHECK_MSG(strcmp(b, "-25.00 Tm") == 0, "got \"%s\"", b);
}
