// test_ngwords.c - the plain words about multiplayer problems, and the wrap-safe time difference.
#include <string.h>
#include "t.h"
#include "net/net_proto.h"
#include "net/net_sync.h"
#include "net/ngwords.h"
#include "platform/net_soc.h"
#include "platform/net_uds.h"

static NgFacts facts(int mode) {
    NgFacts f;
    memset(&f, 0, sizeof f);
    f.mode = mode;
    f.sync = NS_JOINING;
    f.sock = NETSOC_OPEN;
    f.uds = NETUDS_HOST;
    return f;
}

TEST(ngwords_ng_since_across_wrap) {
    CHECK(ng_since(100, 40) == 60);
    CHECK(ng_since(10, 0xFFFFFFF0u) == 26);      // the 32 bit clock wrapped between the two
    CHECK(ng_since(0xFFFFFFF0u, 10) == -26);
    CHECK(ng_since(5, 5) == 0);
}

TEST(ngwords_off_has_no_problem) {
    NgFacts f = facts(NGW_OFF);
    CHECK(ng_problem_words(&f)[0] == 0);
}

TEST(ngwords_server_cases) {
    NgFacts f = facts(NGW_SERVER);
    CHECK(ng_problem_words(&f)[0] == 0);                         // just started: say nothing yet
    f.waitMs = NG_JOIN_WAIT_MS + 1;
    CHECK(strcmp(ng_problem_words(&f), "SERVER NOT ANSWERING") == 0);
    f.sync = NS_LOST;
    CHECK(strcmp(ng_problem_words(&f), "CONNECTION LOST - TRYING AGAIN") == 0);
    f = facts(NGW_SERVER);
    f.socRefused = 1;
    CHECK(strcmp(ng_problem_words(&f), "SERVER NOT ANSWERING") == 0);
    f = facts(NGW_SERVER);
    f.sock = NETSOC_FAILED;
    f.sockErr = "WI-FI IS OFF";
    CHECK(strcmp(ng_problem_words(&f), "NO WI-FI") == 0);
    f.sockErr = "NAME LOOKUP FAILED";
    CHECK(strcmp(ng_problem_words(&f), "CANNOT FIND THE SERVER ADDRESS") == 0);
    f = facts(NGW_SERVER);
    f.sync = NS_ON;
    f.waitMs = 99999;
    CHECK(ng_problem_words(&f)[0] == 0);                         // joined: no problem however long it took
}

TEST(ngwords_refusals) {
    NgFacts f = facts(NGW_SERVER);
    f.sync = NS_REFUSED;
    f.refuse = NET_REFUSE_CODE;
    CHECK(strcmp(ng_problem_words(&f), "WRONG JOIN CODE") == 0);
    f.refuse = NET_REFUSE_FULL;
    CHECK(strcmp(ng_problem_words(&f), "THE GAME IS FULL") == 0);
    f.refuse = NET_REFUSE_VERSION;
    f.refuseVer = NET_PROTO_VER + 1;             // the other side is newer: it is this game that needs the update
    CHECK(strcmp(ng_problem_words(&f), "YOUR GAME IS OLD - UPDATE IT") == 0);
    f.refuseVer = 1;
    CHECK(strcmp(ng_problem_words(&f), "THE SERVER IS OLD - IT NEEDS AN UPDATE") == 0);
    f.mode = NGW_GUEST;
    CHECK(strcmp(ng_problem_words(&f), "THE OTHER GAME IS OLD - UPDATE IT") == 0);
    f.refuseVer = NET_PROTO_VER + 1;
    CHECK(strcmp(ng_problem_words(&f), "YOUR GAME IS OLD - UPDATE IT") == 0);
}

TEST(ngwords_local_cases) {
    NgFacts f = facts(NGW_GUEST);
    f.uds = NETUDS_ENDED;
    CHECK(strcmp(ng_problem_words(&f), "HOST LEFT") == 0);
    f.mode = NGW_HOST;
    CHECK(strcmp(ng_problem_words(&f), "LOCAL WIRELESS ENDED") == 0);
    f = facts(NGW_GUEST);
    f.uds = NETUDS_CLIENT;
    f.waitMs = NG_JOIN_WAIT_MS;
    CHECK(strcmp(ng_problem_words(&f), "HOST NOT ANSWERING") == 0);
    f.sync = NS_ON;
    CHECK(ng_problem_words(&f)[0] == 0);
    f = facts(NGW_HOST);
    f.uds = NETUDS_IDLE;
    CHECK(strcmp(ng_problem_words(&f), "NO LOCAL WIRELESS") == 0);
}

TEST(ngwords_every_line_fits_the_screen) {
    NgFacts f;
    int m, s, k;
    for (m = NGW_SERVER; m <= NGW_GUEST; m++)
        for (s = NS_OFF; s <= NS_LOST; s++)
            for (k = 0; k < 8; k++) {
                const char *w;
                f = facts(m);
                f.sync = s;
                f.refuse = k % 4;
                f.sock = k < 4 ? NETSOC_FAILED : NETSOC_OPEN;
                f.sockErr = k & 1 ? "NAME LOOKUP FAILED" : "WI-FI IS OFF";
                f.uds = k;
                f.waitMs = k & 2 ? 20000 : 0;
                f.refuseVer = k / 2;
                w = ng_problem_words(&f);
                CHECK_MSG(strlen(w) * 6 <= 300, "too wide: %s", w);
            }
}
