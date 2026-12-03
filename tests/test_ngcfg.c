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

// ---- the list of saved servers ----
static void load(NgCfg *c, const char *text) { CHECK(ngcfg_parse(c, text, strlen(text)) == 0); }

static void again(NgCfg *c) {                   // save it and load it
    char buf[NGCFG_TEXT_MAX];
    size_t n = ngcfg_write(c, buf, sizeof buf);
    CHECK(n > 0 && ngcfg_parse(c, buf, n) == 0);
}

// A file from before the list: the one server it knows becomes the first entry and stays picked.
TEST(ngcfg_list_old_files) {
    NgCfg c;
    load(&c, "skytiller-net 1\naddr=old.example:7\nname=ANN\ncode=abc\nid=00000005\nbake=00000000\n");
    CHECK(c.nsrv == 1 && c.pick == 0 && !c.baked);
    CHECK(strcmp(c.srv[0].addr, "old.example:7") == 0 && strcmp(c.srv[0].code, "abc") == 0);
    CHECK(strcmp(c.addr, "old.example:7") == 0 && strcmp(c.code, "abc") == 0 && c.clientId == 5);
    load(&c, "skytiller-net 1\nname=ANN\n");    // no server at all
    CHECK(c.nsrv == 0 && c.pick == -1 && c.addr[0] == 0);
    load(&c, "skytiller-net 1\naddr=game.example:9\ncode=zz\nid=00000005\n");
    CHECK(ngcfg_bake(&c, "game.example:9", "zz") == 1);   // typed before, built in now: one entry, not two
    CHECK(c.nsrv == 1 && c.baked && c.pick == 0);
}

TEST(ngcfg_list_add_edit_pick_delete) {
    NgCfg c;
    ngcfg_defaults(&c);
    CHECK(ngcfg_bake(&c, "game.example:9", "zz") == 1);
    CHECK(c.nsrv == 1 && ngcfg_srv_fixed(&c, 0));
    CHECK(ngcfg_srv_del(&c, 0) == -1 && c.nsrv == 1);     // the built-in one stays
    CHECK(ngcfg_srv_add(&c) == 1 && c.pick == 1 && c.addr[0] == 0);
    CHECK(ngcfg_srv_edit(&c, "two.example", "b2") == 0);
    CHECK(c.nsrv == 2 && strcmp(c.addr, "two.example") == 0 && strcmp(c.code, "b2") == 0);
    CHECK(ngcfg_srv_edit(&c, "two.example:5", "b2") == 0 && c.nsrv == 2);      // edited in place
    CHECK(ngcfg_srv_pick(&c, 0) == 0 && strcmp(c.addr, "game.example:9") == 0 && strcmp(c.code, "zz") == 0);
    CHECK(ngcfg_srv_edit(&c, "three.example", "zz") == 0);                     // typed over the built-in one: a new entry
    CHECK(c.nsrv == 3 && c.pick == 2 && strcmp(c.srv[0].addr, "game.example:9") == 0);
    CHECK(strcmp(c.srv[2].addr, "three.example") == 0);
    CHECK(ngcfg_srv_edit(&c, c.addr, "q") == 0 && strcmp(c.srv[2].code, "q") == 0);   // its own buffer is fine
    again(&c);
    CHECK(ngcfg_bake(&c, "game.example:9", "zz") == 0);   // the same list, the same one picked
    CHECK(c.nsrv == 3 && c.baked && c.pick == 2 && strcmp(c.addr, "three.example") == 0);
    CHECK(strcmp(c.srv[0].addr, "game.example:9") == 0 && strcmp(c.srv[1].addr, "two.example:5") == 0);
    CHECK(ngcfg_srv_pick(&c, 3) == -1 && ngcfg_srv_pick(&c, -1) == -1 && c.pick == 2);
    CHECK(ngcfg_srv_del(&c, 1) == 0 && c.nsrv == 2 && c.pick == 1);            // the picked one moved up
    CHECK(strcmp(c.addr, "three.example") == 0 && strcmp(c.srv[1].addr, "three.example") == 0);
    CHECK(ngcfg_srv_del(&c, 1) == 0 && c.nsrv == 1 && c.pick == 0);            // the picked one is gone: another is picked
    CHECK(strcmp(c.addr, "game.example:9") == 0);
    CHECK(ngcfg_srv_del(&c, 5) == -1 && ngcfg_srv_del(&c, -1) == -1);
}

TEST(ngcfg_list_full_and_tidy) {
    NgCfg c;
    char a[16] = "s0.example";
    int i;
    ngcfg_defaults(&c);
    for (i = 0; i < NGCFG_OWN_MAX; i++) {
        CHECK(ngcfg_srv_add(&c) == i);
        a[1] = (char)('0' + i);
        CHECK(ngcfg_srv_edit(&c, a, "") == 0);
    }
    CHECK(ngcfg_srv_add(&c) == -1 && c.nsrv == NGCFG_OWN_MAX);
    CHECK(ngcfg_bake(&c, "game.example:9", "zz") == 1);   // the built-in one has a place of its own
    CHECK(c.nsrv == NGCFG_SRV_MAX && c.pick == 0);
    CHECK(ngcfg_srv_edit(&c, "more.example", "") == -1);  // and there is no more
    CHECK(strcmp(c.srv[0].addr, "game.example:9") == 0 && c.nsrv == NGCFG_SRV_MAX);
    again(&c);
    ngcfg_bake(&c, "game.example:9", "zz");
    CHECK(c.nsrv == NGCFG_SRV_MAX && strcmp(c.srv[5].addr, "s4.example") == 0);
    CHECK(ngcfg_srv_del(&c, 3) == 0 && ngcfg_srv_add(&c) == 5);
    ngcfg_srv_tidy(&c);                                   // ADD without typing anything leaves nothing
    CHECK(c.nsrv == 5 && c.pick >= 0 && c.addr[0]);
}

// A full file that also picks a sixth server (made by hand): nothing is written past the list.
TEST(ngcfg_list_one_too_many) {
    NgCfg c;
    load(&c, "skytiller-net 1\naddr=six.example\nname=ANN\ncode=\nid=00000005\nbake=00000000\nsrv=a.b|\nsrv=c.d|\nsrv=e.f|\n"
             "srv=g.h|\nsrv=i.j|\nsrv=k.l|\n");
    CHECK(c.nsrv == NGCFG_SRV_MAX && c.pick == 5 && strcmp(c.srv[4].addr, "i.j") == 0 && strcmp(c.addr, "six.example") == 0);
    CHECK(ngcfg_srv_add(&c) == -1);
    ngcfg_bake(&c, "game.example:9", "zz");
    CHECK(c.nsrv == NGCFG_SRV_MAX && c.pick == 0 && strcmp(c.addr, "game.example:9") == 0 && strcmp(c.srv[5].addr, "i.j") == 0);
}

// The built-in server changes with an update of the game.
TEST(ngcfg_list_new_built_in_server) {
    NgCfg c;
    ngcfg_defaults(&c);
    ngcfg_bake(&c, "game.example:9", "zz");
    ngcfg_srv_edit(&c, "mine.example", "m");
    ngcfg_srv_pick(&c, 0);
    again(&c);
    CHECK(ngcfg_bake(&c, "new.example:9", "yy") == 1);
    CHECK(c.nsrv == 2 && c.pick == 0 && strcmp(c.addr, "new.example:9") == 0);      // the old one does not stay behind
    CHECK(strcmp(c.srv[1].addr, "mine.example") == 0);
}

TEST(ngcfg_list_longest_fits_the_file) {
    NgCfg c;
    char a[NGCFG_ADDR_LEN], buf[NGCFG_TEXT_MAX];
    int i;
    ngcfg_defaults(&c);
    memset(a, 'a', sizeof a - 1);
    a[sizeof a - 1] = 0;
    strcpy(c.name, "ABCDEFGHIJK");
    for (i = 0; i < NGCFG_OWN_MAX; i++) {
        a[0] = (char)('a' + i);
        ngcfg_srv_add(&c);
        CHECK(ngcfg_srv_edit(&c, a, "ABCDEFGHIJK") == 0);
    }
    CHECK(ngcfg_write(&c, buf, sizeof buf) > 0);
    again(&c);
    CHECK(c.nsrv == NGCFG_OWN_MAX && c.srv[4].addr[0] == 'e' && strlen(c.srv[4].addr) == NGCFG_ADDR_LEN - 1);
}

// A broken list line is left out, the rest of the file stays.
TEST(ngcfg_list_bad_lines) {
    NgCfg c;
    load(&c, "skytiller-net 1\nname=ANN\nsrv=nobar\nsrv=|x\nsrv=a b|x\nsrv=ok.example|bad code\nsrv=host:0|x\n"
             "srv=a|b|c\nsrv=good.example:4|c1\nsrv=good.example:4|c1\nsrv=\n");
    CHECK(c.nsrv == 1 && strcmp(c.srv[0].addr, "good.example:4") == 0 && strcmp(c.name, "ANN") == 0);
    load(&c, "skytiller-net 1\nsrv=a|1\nsrv=b|1\nsrv=c|1\nsrv=d|1\nsrv=e|1\nsrv=f|1\nsrv=g|1\naddr=z\n");   // too many
    CHECK(c.nsrv == NGCFG_SRV_MAX && c.pick >= 0 && strcmp(c.addr, "z") == 0);      // the picked one is never lost
}

// Any bytes at all: never outside the list, and what is picked is always in it.
TEST(ngcfg_list_fuzz) {
    static const char *const base = "skytiller-net 1\naddr=a.b:1\nname=ANN\ncode=x\nid=1\nbake=2\nsrv=a.b:1|x\nsrv=c.d|y\nsrv=e:9|\n";
    unsigned rng = 77;
    int t, i, bad = 0, taken = 0;
    for (t = 0; t < 20000; t++) {
        char s[200];
        NgCfg c;
        size_t n = strlen(base);
        memcpy(s, base, n);
        for (i = 0; i < 1 + t % 6; i++) {
            rng = rng * 1664525u + 1013904223u;
            s[16 + (rng >> 8) % (n - 16)] = t & 1 ? "|=\n.:aZ 0"[(rng >> 24) % 9] : (char)(rng >> 24);
        }
        taken += ngcfg_parse(&c, s, n) == 0;
        for (i = 0; i < 4; i++) {
            rng = rng * 1664525u + 1013904223u;
            if ((rng >> 10) % 5 == 0) ngcfg_srv_add(&c);
            if ((rng >> 10) % 5 == 1) ngcfg_srv_del(&c, (int)((rng >> 14) % 9u) - 1);
            if ((rng >> 10) % 5 == 2) ngcfg_srv_pick(&c, (int)((rng >> 14) % 9u) - 1);
            if ((rng >> 10) % 5 == 3) ngcfg_srv_edit(&c, "new.ex:3", "k");
            if ((rng >> 10) % 5 == 4) ngcfg_bake(&c, "game.ex:9", "zz");
            bad += c.nsrv < 0 || c.nsrv > NGCFG_SRV_MAX || c.nsrv - c.baked > NGCFG_OWN_MAX || c.pick < -1 || c.pick >= c.nsrv;
            if (c.pick >= 0 && c.pick < c.nsrv) bad += strcmp(c.addr, c.srv[c.pick].addr) != 0 || strcmp(c.code, c.srv[c.pick].code) != 0;
            bad += c.baked && strcmp(c.srv[0].addr, "game.ex:9") != 0;
        }
    }
    CHECK(bad == 0 && taken > 1000);
}
