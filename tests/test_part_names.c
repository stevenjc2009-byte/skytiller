// test_part_names.c - the catalogue's display names (PartDef.name): one limit, pinned.
// source/sim/parts.h says "<= 16 chars" (it said 14 while "Mono Tank Size 1" was already 16; the names
// stayed, the comment was fixed, 2026-12-07 -auart). Part names are not drawn on screen today (the
// builder card shows part_type_name(), size and the description; the flight systems row has its own
// labels), but the longest one must still fit the widest place a name would go: the first line of the
// builder card (source/game/builder_stats.c: CHARS 26 letters of the 6 px small font), which also holds
// the right-aligned "ON ROCKET" tag. 16 + 9 = 25 <= 26, so a name and the tag never touch.
#include <string.h>
#include "t.h"
#include "gfx/font.h"
#include "sim/parts.h"

#define PART_NAME_MAX 16        // parts.h: PartDef.name
#define CARD_CHARS 26           // builder_stats.c CHARS (one panel line, 156 px)
#define CARD_TAG "ON ROCKET"    // the longest right-hand tag of that line

TEST(partname_every_name_is_within_the_limit) {
    int i, longest = 0;
    for (i = 0; i < P_COUNT; i++) {
        const char *n = g_parts[i].name;
        size_t len, k;
        CHECK_MSG(n && n[0], "part %d: no name", i);
        if (!n) continue;
        len = strlen(n);
        CHECK_MSG(len <= PART_NAME_MAX, "part %d \"%s\": %u chars, limit %d", i, n, (unsigned)len, PART_NAME_MAX);
        CHECK_MSG(n[0] != ' ' && n[len - 1] != ' ', "part %d \"%s\": space at an end", i, n);
        for (k = 0; k < len; k++) CHECK_MSG(n[k] >= 32 && n[k] < 127, "part %d \"%s\": char %u not printable ASCII", i, n, (unsigned)k);
        if ((int)len > longest) longest = (int)len;
    }
    CHECK_MSG(longest == PART_NAME_MAX, "longest name is %d chars: parts.h and this limit say %d", longest, PART_NAME_MAX);
}

TEST(partname_longest_name_fits_the_card_line_beside_its_tag) {
    float name = (float)PART_NAME_MAX * (float)FONT_SMALL_W, tag = (float)strlen(CARD_TAG) * (float)FONT_SMALL_W;
    CHECK_MSG(name + tag <= (float)(CARD_CHARS * FONT_SMALL_W), "name %.0f px + tag %.0f px > card line %d px", (double)name,
              (double)tag, CARD_CHARS * FONT_SMALL_W);
}

TEST(partname_names_are_unique) {
    int i, j;
    for (i = 0; i < P_COUNT; i++)
        for (j = 0; j < i; j++)
            CHECK_MSG(strcmp(g_parts[i].name, g_parts[j].name) != 0, "parts %d and %d are both \"%s\"", j, i, g_parts[i].name);
}
