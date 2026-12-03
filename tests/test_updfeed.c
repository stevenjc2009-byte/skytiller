// test_updfeed.c - the updater's release note file: good files, every kind of bad file, version order.
#include <string.h>
#include "t.h"
#include "net/updfeed.h"

#define SHA "00112233445566778899aabbccddeeff00112233445566778899AABBCCDDEEFF"
#define GOOD "skytiller-update 1\nversion=0.2.10\nsize=4731840\nsha256=" SHA "\nnote=New rocket parts\nnote=Fixes\n"

static int parse(UpdInfo *u, const char *s) { return upd_parse(u, s, strlen(s)); }

TEST(updfeed_good_file) {
    UpdInfo u;
    char url[160];
    CHECK(parse(&u, GOOD) == 0);
    CHECK(u.ver[0] == 0 && u.ver[1] == 2 && u.ver[2] == 10);
    CHECK(u.size == 4731840u);
    CHECK(u.sha[0] == 0x00 && u.sha[1] == 0x11 && u.sha[31] == 0xFF);
    CHECK(u.nnotes == 2 && strcmp(u.note[0], "NEW ROCKET PARTS") == 0);
    CHECK(upd_url(url, sizeof url, "https://h/o/r", &u) == 0);
    CHECK(strcmp(url, "https://h/o/r/releases/download/v0.2.10/skytiller.cia") == 0);
    CHECK(upd_url(url, 20, "https://h/o/r", &u) < 0);
    CHECK(parse(&u, "skytiller-update 1\r\nversion=1.0.0\r\nsize=5\r\nsha256=" SHA "\r\nlater=x\r\n") == 0);
    CHECK(strcmp(u.verText, "1.0.0") == 0 && u.nnotes == 0);
}

TEST(updfeed_bad_files) {
    static const char *const bad[] = {
        "", "hello", "<html>Not Found</html>\n", "skytiller-update 2\nversion=0.2.0\nsize=5\nsha256=" SHA "\n",
        "skytiller-update 1\nsize=5\nsha256=" SHA "\n", "skytiller-update 1\nversion=0.2.0\nsha256=" SHA "\n",
        "skytiller-update 1\nversion=0.2.0\nsize=5\n", "skytiller-update 1\nversion=0.2\nsize=5\nsha256=" SHA "\n",
        "skytiller-update 1\nversion=0.2.0/../x\nsize=5\nsha256=" SHA "\n",
        "skytiller-update 1\nversion=0.2.0\nsize=0\nsha256=" SHA "\n",
        "skytiller-update 1\nversion=0.2.0\nsize=-5\nsha256=" SHA "\n",
        "skytiller-update 1\nversion=0.2.0\nsize=99999999\nsha256=" SHA "\n",
        "skytiller-update 1\nversion=0.2.0\nsize=5\nsha256=" SHA "0\n",
        "skytiller-update 1\nversion=0.2.0\nsize=5\nsha256=z" SHA "\n",
        "skytiller-update 1\nversion=0.2.0\nversion=0.3.0\nsize=5\nsha256=" SHA "\n",
    };
    unsigned i;
    UpdInfo u;
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        CHECK(parse(&u, bad[i]) < 0);
        CHECK(u.size == 0 && u.verText[0] == 0);
    }
    CHECK(upd_parse(&u, GOOD, sizeof GOOD) < 0);    // a zero byte inside
    CHECK(upd_parse(&u, NULL, 5) < 0);
}

TEST(updfeed_versions_compare_as_numbers) {
    UpdInfo u;
    int v[3];
    CHECK(parse(&u, GOOD) == 0);                    // 0.2.10
    CHECK(upd_newer(&u, "0.2.9") == 1);
    CHECK(upd_newer(&u, "0.1.99") == 1);
    CHECK(upd_newer(&u, "0.2.10") == 0);
    CHECK(upd_newer(&u, "0.2.11") == 0);
    CHECK(upd_newer(&u, "1.0.0") == 0);
    CHECK(upd_newer(&u, "bad") == 0);
    CHECK(upd_ver_parse("1.2.3", v) == 0 && v[2] == 3);
    CHECK(upd_ver_parse("1.2.3.4", v) < 0 && upd_ver_parse("v1.2.3", v) < 0 && upd_ver_parse("1..3", v) < 0);
    CHECK(upd_ver_parse("1.2.1000", v) < 0 && upd_ver_parse("", v) < 0 && upd_ver_parse(NULL, v) < 0);
}
