// ngteam.h - multiplayer TEAM words: quick messages, races, the WARP TOGETHER question. No drawing,
// no libctru: host-tested in tests/test_ngteam.c. All text is capitals (the font).
#ifndef SKY_NGTEAM_H
#define SKY_NGTEAM_H

#include <stddef.h>
#include "net/net_proto.h"

const char *ng_say_words(int what);          // NET_SAY_*: "WAIT" ... ("?" = unknown)
const char *ng_race_goal(int kind);          // NET_RACE_*: "LAND ON MARS" ...
void ng_race_clock(char *out, size_t cap, double secs);   // 754 -> "12:34", from an hour on "1:02:03"

// The two rows of the race panel on the flight screen. 0 = nothing to show.
#define NG_RACE_ROW 21       // 20 letters fit a row
int ng_race_rows(const NetRace *q, int me, double now, const char *const *names, char a[NG_RACE_ROW], char b[NG_RACE_ROW]);

// What changed from `was` to `is`, as one message (the most important change). 0 = nothing to say.
// names[1..NET_PLAYERS] in capitals. *who: the player it is about, 0 = all.
int ng_race_news(const NetRace *was, const NetRace *is, int me, const char *const *names, char *out, size_t cap, int *who);

// The WARP TOGETHER question: NO hides it until what is asked changes.
typedef struct { int level, player, hidden; } NgAsk;
int ng_ask_step(NgAsk *a, int level, int player);   // once per step with netsync_warp_asked: 1 = show it
void ng_ask_hide(NgAsk *a);

#endif
