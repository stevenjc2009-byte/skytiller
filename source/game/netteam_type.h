// netteam_type.h - what happens with the text the 3DS keyboard returns for a typed team message
// (netteam_type.c opens the keyboard). Header-only so tests/test_ui4.c can run it on the host.
#ifndef SKY_NETTEAM_TYPE_H
#define SKY_NETTEAM_TYPE_H

#include <stdio.h>
#include <string.h>
#include "../net/net_proto.h"
#include "../net/net_sync.h"
#include "../net/ngteam.h"

enum { NTT_FAILED = -1, NTT_NOTHING = 0, NTT_SENT = 1 };

// ok = the keyboard was closed with OK. A cancelled keyboard, or text with nothing left after cleaning
// (ng_say_clean), sends nothing (NTT_NOTHING). NTT_FAILED = there was text but it is not sent now (the 2 s
// rest, not joined, no line). `shown` gets the cleaned text that was sent (NET_SAYTEXT_LEN + 1 bytes).
static inline int ntt_submit(NetSync *s, int ok, const char *text, char shown[NET_SAYTEXT_LEN + 1]) {
    char c[NET_SAYTEXT_LEN + 1];
    shown[0] = 0;
    if (!s || !ok || !text) return NTT_NOTHING;
    if (ng_say_clean(c, sizeof c, text, NET_SAYTEXT_LEN) <= 0) return NTT_NOTHING;
    if (!netsync_say_text(s, c)) return NTT_FAILED;
    memcpy(shown, c, sizeof c);
    return NTT_SENT;
}

// The next typed message from another player as one line "NAME: TEXT" (names[1..NET_PLAYERS], as nt_names), the
// text already cleaned by the net layer. 1 = got one (*from = its player), 0 = none waiting.
static inline int ntt_news(NetSync *s, const char *const *names, char *out, size_t cap, int *from) {
    char said[NET_SAYTEXT_LEN + 1];
    int f;
    if (!s || !netsync_said_text(s, &f, said)) return 0;
    snprintf(out, cap, "%s: %s", f >= 1 && f <= NET_PLAYERS ? names[f] : "?", said);
    *from = f;
    return 1;
}

#endif
