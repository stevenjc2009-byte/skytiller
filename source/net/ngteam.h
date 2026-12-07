// ngteam.h - multiplayer TEAM words: quick messages, races, the WARP TOGETHER question. No drawing,
// no libctru: host-tested in tests/test_ngteam.c. All text is capitals (the font).
#ifndef SKY_NGTEAM_H
#define SKY_NGTEAM_H

#include <stddef.h>
#include "net/net_proto.h"

const char *ng_say_words(int what);          // NET_SAY_*: "WAIT" ... ("?" = unknown)
const char *ng_race_goal(int kind);          // NET_RACE_*: "LAND ON MARS" ...
// A typed team message made safe to send and show: capitals (the font), only printable ASCII 32..126
// (the rest is dropped), runs of spaces become one, trimmed both ends, at most maxLen letters (and cap-1).
// Returns the length; out is "" when nothing is left (do not send).
int ng_say_clean(char *out, size_t cap, const char *in, int maxLen);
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
// The same, once per frame, for any state of the link: only a joined session may show a question (joined = 0
// clears it, so a link that dropped or a session that ended leaves no stale WARP TOGETHER bar).
int ng_ask_frame(NgAsk *a, int joined, int level, int player);

// I am in a race that is running and not over for me (the debug menu's FUEL / HEAT refuse to go on then).
int ng_race_mine(const NetRace *q, int me);
// The debug cheat bits to keep: none while my race runs (one switched on before the start ends with it).
int ng_race_cheats(int cheats, const NetRace *q, int me);

// One session is not another one even when the allocator hands out the same address: each session carries a
// serial (netgame_serial, never 0). *seen = the last one looked at (0 = none). 1 = this serial is a new one.
int ng_session_is_new(uint32_t *seen, uint32_t serial);

#endif
