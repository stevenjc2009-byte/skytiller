// test_audit_audoc.c - doc drift audit (2026-12-07, tag -audoc). Reads docs/ by relative path (cwd is the repo root:
// tools/test.sh cd's there). What it pins:
//   - docs/art/parts-reference.md has a table row (named like the part table's display name) for each part added
//     with the rover / radiator work (P_RADIATOR .. P_ROVER_LIGHTBAR), and files the Radiator under the Flame section
//     and the three rover parts under a Rover section.
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "sim/parts.h"

static int audoc_slurp(const char *path, char *buf, size_t cap) {
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f) return 0;
    n = fread(buf, 1, cap - 1, f);
    buf[n] = 0;
    fclose(f);
    return 1;
}

// Text of the "## <title>" section (up to the next "## " heading) copied into out; 0 when there is no such section.
static int audoc_section(const char *md, const char *title, char *out, size_t cap) {
    char head[64];
    const char *s, *e;
    size_t n;
    snprintf(head, sizeof head, "\n## %s\n", title);
    s = strstr(md, head);
    if (!s) return 0;
    e = strstr(s + 4, "\n## ");
    n = e ? (size_t)(e - s) : strlen(s);
    if (n >= cap) n = cap - 1;
    memcpy(out, s, n);
    out[n] = 0;
    return 1;
}

static int audoc_has_row(const char *sect, const char *name) {
    char row[96];
    snprintf(row, sizeof row, "| %s |", name);
    return strstr(sect, row) != NULL;
}

TEST(audoc_art_reference_lists_radiator_and_rover_parts) {
    static char md[40000];
    char sect[8000];
    CHECK(audoc_slurp("docs/art/parts-reference.md", md, sizeof md));
    CHECK(audoc_section(md, "Flame", sect, sizeof sect));
    CHECK_MSG(audoc_has_row(sect, g_parts[P_RADIATOR].name),
              "docs/art/parts-reference.md Flame section has no '| %s |' row", g_parts[P_RADIATOR].name);
    CHECK(audoc_section(md, "Rover", sect, sizeof sect));
    CHECK_MSG(audoc_has_row(sect, g_parts[P_ROVER_CHASSIS].name),
              "docs/art/parts-reference.md Rover section has no '| %s |' row", g_parts[P_ROVER_CHASSIS].name);
    CHECK_MSG(audoc_has_row(sect, g_parts[P_ROVER_CAB].name),
              "docs/art/parts-reference.md Rover section has no '| %s |' row", g_parts[P_ROVER_CAB].name);
    CHECK_MSG(audoc_has_row(sect, g_parts[P_ROVER_LIGHTBAR].name),
              "docs/art/parts-reference.md Rover section has no '| %s |' row", g_parts[P_ROVER_LIGHTBAR].name);
}
