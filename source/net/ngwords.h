// ngwords.h - the plain words the player reads about multiplayer (all capitals: that is the font),
// and the wrap-safe millisecond helpers. Pure functions, host-compilable.
#ifndef SKY_NGWORDS_H
#define SKY_NGWORDS_H

#include <stdint.h>

enum { NGW_OFF = 0, NGW_SERVER, NGW_HOST, NGW_GUEST };   // same numbers as NG_* in game/netgame.h

typedef struct {
    int mode;               // NGW_*
    int sync;               // NS_* (net_sync.h)
    int refuse;             // NET_REFUSE_*
    int refuseVer;          // NET_REFUSE_VERSION: the version of the one who refused
    int sock;               // NETSOC_* (server mode)
    const char *sockErr;    // netsoc_error() text, may be NULL
    int socRefused;         // 1 = the server's address answered "port unreachable" since the session began
    int uds;                // NETUDS_* (local play)
    int32_t waitMs;         // ms in the state now (joining / lost), wrap-safe difference
} NgFacts;

// "" = nothing wrong. Else one short line that fits 300 px in the small font.
const char *ng_problem_words(const NgFacts *f);
const char *ng_refuse_words(int refuse);
// Which of the two games must be updated. theirs = the other side's version; local = a 3DS, not a server.
const char *ng_version_words(int theirs, int local);
const char *ng_scene_words(int scene);      // NET_SCENE_*: IN LOBBY / BUILDING / FLYING / RIDING
// now - then as a signed number: right across the 32 bit wrap.
int32_t ng_since(uint32_t now, uint32_t then);

#define NG_JOIN_WAIT_MS 5000    // no answer after this long is "not answering"

#endif
