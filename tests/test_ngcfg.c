// test_ngcfg.c - the lobby's saved settings (net.cfg): round trip, bad files, typed-text cleaning, addresses.
#include <string.h>
#include "t.h"
#include "net/ngcfg.h"

static void fill(NgCfg *c) {
    ngcfg_defaults(c);
    strcpy(c->addr, "play.example.org:25580");
    strcpy(c->name, "PILOT B");
    strcpy(c->code, "ABC123");
    c->clientId = 0xDEADBEEFu;
}

TEST(ngcfg_defaults_are_usable) {
    NgCfg c;
    ngcfg_defaults(&c);
    CHECK(strcmp(c.name, "PLAYER") == 0);
    CHECK(c.addr[0] == 0 && c.code[0] == 0 && c.clientId == 0);
}

TEST(ngcfg_round_trip) {
    NgCfg a, b;
    char buf[512];
    size_t n;
    fill(&a);
    n = ngcfg_write(&a, buf, sizeof buf);
    CHECK(n > 0 && n < sizeof buf);
    CHECK(ngcfg_parse(&b, buf, n) == 0);
    CHECK(strcmp(a.addr, b.addr) == 0 && strcmp(a.name, b.name) == 0 && strcmp(a.code, b.code) == 0);
    CHECK(b.clientId == 0xDEADBEEFu);
}

// A built-in server is filled in once; what the player types later stays, also over a save and load.
TEST(ngcfg_bake_fills_in_once) {
    NgCfg a, b;
    char buf[512];
    size_t n;
    fill(&a);
    CHECK(ngcfg_bake(&a, "game.example:25580", "abc123") == 1);
    CHECK(strcmp(a.addr, "game.example:25580") == 0 && strcmp(a.code, "abc123") == 0);
    CHECK(ngcfg_bake(&a, "game.example:25580", "abc123") == 0);
    strcpy(a.addr, "other.example:1");
    n = ngcfg_write(&a, buf, sizeof buf);
    CHECK(n > 0 && ngcfg_parse(&b, buf, n) == 0);
    CHECK(ngcfg_bake(&b, "game.example:25580", "abc123") == 0);
    CHECK(strcmp(b.addr, "other.example:1") == 0);
    CHECK(ngcfg_bake(&b, "game.example:25580", "new456") == 1);     // a new built-in server wins once
    CHECK(strcmp(b.addr, "game.example:25580") == 0 && strcmp(b.code, "new456") == 0);
    CHECK(ngcfg_bake(&b, "", "x") == 0 && ngcfg_bake(&b, "a b", "x") == 0);
}

TEST(ngcfg_write_reports_no_fit) {
    NgCfg a;
    char buf[16];
    fill(&a);
    CHECK(ngcfg_write(&a, buf, sizeof buf) == 0);
}

TEST(ngcfg_bad_files_give_defaults) {
    NgCfg c;
    const char *bad[] = { "", "garbage\n", "skytiller-net 2\nname=X\n", "skytiller-net 1\nid=zz\n",
                          "skytiller-net 1\nname=BAD*NAME\n", "skytiller-net 1\ncode=a b\n" };
    size_t i;
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        fill(&c);
        CHECK_MSG(ngcfg_parse(&c, bad[i], strlen(bad[i])) == -1, "file %d taken", (int)i);
        CHECK_MSG(strcmp(c.name, "PLAYER") == 0 && c.clientId == 0 && c.addr[0] == 0, "file %d not defaults", (int)i);
    }
}

TEST(ngcfg_nul_and_huge_files_rejected) {
    NgCfg c;
    char big[2000];
    const char nul[] = "skytiller-net 1\nname=A\0B\n";
    CHECK(ngcfg_parse(&c, nul, sizeof nul - 1) == -1);
    memset(big, 'a', sizeof big);
    memcpy(big, "skytiller-net 1\n", 16);
    CHECK(ngcfg_parse(&c, big, sizeof big) == -1);
}

TEST(ngcfg_unknown_lines_and_crlf_ok) {
    NgCfg c;
    const char t[] = "skytiller-net 1\r\n# note\r\nfuture=1\r\nname=ANNA\r\n";
    CHECK(ngcfg_parse(&c, t, sizeof t - 1) == 0);
    CHECK(strcmp(c.name, "ANNA") == 0);
}

TEST(ngcfg_clean_name_code_addr) {
    char s[64];
    strcpy(s, "  Bob*the#Builder  ");
    CHECK(ngcfg_clean_name(s, sizeof s) == (int)strlen(s));
    CHECK(strchr(s, '*') == NULL && strchr(s, '#') == NULL && s[0] != ' ' && s[strlen(s) - 1] != ' ');
    strcpy(s, "ab-12 cd!");
    ngcfg_clean_code(s, sizeof s);
    CHECK(strcmp(s, "ab12cd") == 0);
    strcpy(s, "my host.com :25580");
    ngcfg_clean_addr(s, sizeof s);
    CHECK(strcmp(s, "myhost.com:25580") == 0);
}

TEST(ngcfg_addr_ok_and_split) {
    char host[48];
    int port = 0;
    CHECK(ngcfg_addr_ok("1.2.3.4:25580"));
    CHECK(ngcfg_addr_ok("example.org"));
    CHECK(!ngcfg_addr_ok(""));
    CHECK(!ngcfg_addr_ok(":25580"));
    CHECK(!ngcfg_addr_ok("host:0"));
    CHECK(!ngcfg_addr_ok("host:65536"));
    CHECK(!ngcfg_addr_ok("host:12ab"));
    CHECK(!ngcfg_addr_ok("a b:1"));
    CHECK(ngcfg_addr_split("1.2.3.4:25581", host, sizeof host, &port) == 0);
    CHECK(strcmp(host, "1.2.3.4") == 0 && port == 25581);
    CHECK(ngcfg_addr_split("example.org", host, sizeof host, &port) == 0);
    CHECK(strcmp(host, "example.org") == 0 && port > 0);
}
