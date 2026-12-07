// net_proto.h - multiplayer message numbers, limits and payload layouts (docs/MULTIPLAYER.md).
// Host-compilable: the game, the local-play host and the Linux server all use this file.
#ifndef SKY_NET_PROTO_H
#define SKY_NET_PROTO_H

#include <stdint.h>

#define NET_MAGIC 0x5354        // "ST"
#define NET_PROTO_VER 4         // in HELLO: two games of different numbers refuse each other (NET_REFUSE_VERSION)
#define NET_WIRE_VER 1          // in every datagram: never changed, so that an old game still gets that answer
#define NET_PORT 25580          // UDP
#define NET_MTU 1200            // biggest datagram (3DS local wireless allows 1478)
#define NET_MSG_MAX 12288       // biggest reliable message
#define NET_PLAYERS 4           // ids 1..4, 0 = the relay / nobody
#define NET_NAME_LEN 12         // with the ending 0
#define NET_CODE_LEN 12         // join code, with the ending 0 ("" = none)
#define NET_UID_STRIDE 1000000  // player p hands out uids p * stride + n
#define NET_KEEPALIVE_MS 1000
#define NET_TIMEOUT_MS 10000
#define NET_SAYTEXT_LEN 24      // letters in a typed team message (NM_SAYTEXT)
#define NET_SITES 4             // launch sites 1..4 (sim/launchsite.h): 1..3 hold one craft, 4 (the joint pad) two
#define NET_BERTHS 5            // places on them: site 1, 2, 3, then the two of site 4

enum {                  // payloads, in order (u8 / u16 / u32 / f32 / f64 little endian)
    NM_HELLO = 1,       // u16 NET_PROTO_VER, str name, str code, u32 clientId, u8 wantPad
    NM_WELCOME,         // u32 token, u8 player, u8 pad, f64 worldTime, u32 relayMs
    NM_REFUSE,          // u8 NET_REFUSE_*, u8 NET_PROTO_VER of the relay (missing: 1)
    NM_PLAYERS,         // u8 count, then per player: u8 id, str name, u8 connected, u8 scene, u8 pad
    NM_PING,            // u32 senderMs
    NM_PONG,            // u32 senderMs echoed, u32 relayMs, f64 worldTime
    NM_CLOCK,           // u32 relayMs, f64 worldTime, u8 warpLevel (index of world_warp_levels), u8 player who
                        // holds it down (0 = nobody), NET_PLAYERS times u8 level that player wants (255 = not flying)
    NM_WARP,            // u8 wantLevel, u8 canLevel, f64 stopAt (world time), u8 scene
    NM_CRAFT,           // u32 uid, u32 version, then net_craft bytes
    NM_POSE,            // u32 uid, then net_craft pose bytes
    NM_GONE,            // u32 uid, u8 NET_GONE_*
    NM_OWN,             // u32 uid, u8 player (the new owner)
    NM_HIT,             // u32 uidFrom, u32 uidTo, u16 partFrom, u16 partTo, f32 vin, f32 vt,
                        // f32 px, f32 py (contact in the hit craft's frame, from its com),
                        // f32 nx, f32 ny (normal in world axes, pointing at the hit craft), f32 impulse, f64 t
    NM_DOCK_REQ,        // u32 uidA, u16 portA, u32 uidB, u16 portB (A = the craft doing the merge)
    NM_DOCK_OK,         // same + u32 version of B (its CRAFT was sent just before)
    NM_UNDOCK,          // u32 uid, u16 port; from the relay also u8 player who asks
    NM_EVENT,           // u8 EventType, u32 uid, f64 dx, f64 dy (from the craft), f32 size, u16 part
    NM_FLAG,            // u8 body, f64 ang, str label
    NM_BYE,             // -
    NM_GROUP,           // several of CRAFT / GONE that belong together (a merge, a split, a staging):
                        // u8 type, u16 len, bytes, repeated. The relay takes all of it or none of it
    NM_SYNCED,          // relay: everything stored has been sent to the player who joined
    NM_SAY,             // u8 NET_SAY_*; from the relay: u8 player, u8 NET_SAY_*
    NM_RACE,            // to the relay: u8 NET_RACE_OP_*, u8 kind, u32 uid; from the relay: the whole race (NetRace),
                        // u8 state, kind, host, joined, left, winner, f64 start, NET_PLAYERS times f64 finish
    NM_MARK,            // "look here" on the map (net_mark.h): u8 body, u32 uid, f64 x, f64 y; from the relay
                        // u8 player first. Shown until its player clears it (MARKCLR) or leaves; one per player
    // ---- NET_PROTO_VER 4 ----
    NM_SAYTEXT,         // a typed team message: str text (1..NET_SAYTEXT_LEN printable letters); from the relay
                        // u8 player first. Same rate as SAY; each console cleans it again (ng_say_clean)
    NM_MARKCLR,         // to the relay: - (my mark is gone); from the relay: u8 player
    NM_KEEP,            // to the relay: u32 uid, u8 on (0 / 1) for a craft another player owns; the relay
                        // passes it to that owner only: u32 uid, u8 on, u8 player who asks
    // Launch sites: one player per berth (net_site_*), kept by the relay. A joining player is given the site
    // his pad number says (or another free one) at once; SITE_CLAIM moves him, SITE_RELEASE gives it up.
    NM_SITE_CLAIM,      // to the relay: u8 site (1..NET_SITES). Answer: SITES to everybody, or SITE_DENIED to him
    NM_SITE_RELEASE,    // to the relay: - (I hold no site any more). Answer: SITES to everybody
    NM_SITES,           // from the relay: NET_BERTHS times u8 player who holds that berth (0 = free). The whole table
    NM_SITE_DENIED,     // from the relay: u8 site asked, u8 player who holds it (0 = no such site). A claim over the rate limit gets no answer
    NM_COUNT
};
// Sent reliable ordered: WELCOME PLAYERS WARP CRAFT GONE OWN HIT DOCK_REQ DOCK_OK UNDOCK FLAG GROUP SYNCED SAY RACE MARK
// SAYTEXT MARKCLR KEEP SITE_CLAIM SITE_RELEASE SITES SITE_DENIED.
// The rest are sent once and may be lost.

// Launch sites (the same numbers as sim/launchsite.h, which a test compares): how many craft a site holds, and
// the berth (0..NET_BERTHS - 1) of a site's slot. 0 / -1 = no such site / slot.
static inline int net_site_cap(int site) { return site < 1 || site > NET_SITES ? 0 : site == NET_SITES ? 2 : 1; }
static inline int net_site_berth(int site, int slot) { return slot < 0 || slot >= net_site_cap(site) ? -1 : site - 1 + slot; }
enum { NET_REFUSE_FULL = 1, NET_REFUSE_VERSION, NET_REFUSE_CODE };
enum { NET_GONE_DESTROYED = 1, NET_GONE_MERGED, NET_GONE_REMOVED };
enum { NET_SCENE_LOBBY = 0, NET_SCENE_BUILD, NET_SCENE_FLY,
       NET_SCENE_RIDE };   // my craft is docked to a ship another player flies
// Ready-made messages (words: net_words_say). New ones at the end: the numbers go over the wire.
enum { NET_SAY_WAIT = 0, NET_SAY_READY, NET_SAY_LAUNCHING, NET_SAY_NICE, NET_SAY_GO, NET_SAY_HELP,
       NET_SAY_COMING, NET_SAY_DOCK, NET_SAY_YES, NET_SAY_NO, NET_SAY_OOPS, NET_SAY_THANKS, NET_SAY_COUNT };
// Races. OPEN: players join. RUN: from `start` (a few seconds ahead) the first to reach the goal wins.
enum { NET_RACE_NONE = 0, NET_RACE_OPEN, NET_RACE_RUN, NET_RACE_DONE };
enum { NET_RACE_ORBIT = 0, NET_RACE_MOON_ORBIT, NET_RACE_MOON_LAND, NET_RACE_MARS_LAND, NET_RACE_KINDS };
enum { NET_RACE_OP_OPEN = 1, NET_RACE_OP_JOIN, NET_RACE_OP_START, NET_RACE_OP_LEAVE, NET_RACE_OP_FINISH };
#define NET_RACE_COUNTDOWN 5.0  // s of world time (1x) between START and go
typedef struct {
    uint8_t state, kind, host, winner;   // host: who opened it; winner: 0 = not decided / nobody
    uint8_t joined, left;                // bit p - 1 per player
    double start;                        // world time
    double finish[NET_PLAYERS + 1];      // world time of reaching the goal, 0 = not yet
    uint8_t late;                        // console only, not on the wire: 1 = it came in what the relay sent on joining, so it is not news
} NetRace;

#endif
