// net_proto.h - multiplayer message numbers, limits and payload layouts (docs/MULTIPLAYER.md).
// Host-compilable: the game, the local-play host and the Linux server all use this file.
#ifndef SKY_NET_PROTO_H
#define SKY_NET_PROTO_H

#include <stdint.h>

#define NET_MAGIC 0x5354        // "ST"
#define NET_PROTO_VER 1
#define NET_PORT 25580          // UDP
#define NET_MTU 1200            // biggest datagram (3DS local wireless allows 1478)
#define NET_MSG_MAX 12288       // biggest reliable message
#define NET_PLAYERS 2           // ids 1..2, 0 = the relay / nobody
#define NET_NAME_LEN 12         // with the ending 0
#define NET_CODE_LEN 12         // join code, with the ending 0 ("" = none)
#define NET_UID_STRIDE 1000000  // player p hands out uids p * stride + n
#define NET_KEEPALIVE_MS 1000
#define NET_TIMEOUT_MS 10000

enum {                  // payloads, in order (u8 / u16 / u32 / f32 / f64 little endian)
    NM_HELLO = 1,       // u16 NET_PROTO_VER, str name, str code, u32 clientId, u8 wantPad
    NM_WELCOME,         // u32 token, u8 player, u8 pad, f64 worldTime, u32 relayMs
    NM_REFUSE,          // u8 NET_REFUSE_*
    NM_PLAYERS,         // u8 count, then per player: u8 id, str name, u8 connected, u8 scene
    NM_PING,            // u32 senderMs
    NM_PONG,            // u32 senderMs echoed, u32 relayMs, f64 worldTime
    NM_CLOCK,           // u32 relayMs, f64 worldTime, u8 warpLevel (index of world_warp_levels)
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
    NM_UNDOCK,          // u32 uid, u16 port
    NM_EVENT,           // u8 EventType, u32 uid, f64 dx, f64 dy (from the craft), f32 size, u16 part
    NM_FLAG,            // u8 body, f64 ang, str label
    NM_BYE,             // -
    NM_GROUP,           // several of CRAFT / GONE that belong together (a merge, a split, a staging):
                        // u8 type, u16 len, bytes, repeated. The relay takes all of it or none of it
    NM_SYNCED,          // relay: everything stored has been sent to the player who joined
    NM_COUNT
};
// Sent reliable ordered: WELCOME PLAYERS WARP CRAFT GONE OWN HIT DOCK_REQ DOCK_OK UNDOCK FLAG GROUP SYNCED.
// The rest are sent once and may be lost.

enum { NET_REFUSE_FULL = 1, NET_REFUSE_VERSION, NET_REFUSE_CODE };
enum { NET_GONE_DESTROYED = 1, NET_GONE_MERGED, NET_GONE_REMOVED };
enum { NET_SCENE_LOBBY = 0, NET_SCENE_BUILD, NET_SCENE_FLY };

#endif
