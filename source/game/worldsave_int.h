// worldsave_int.h - internals shared by worldsave_fmt.c (header, checks),
// worldsave_io.c (field-by-field payload, version 2+) and worldsave_v1.c (old raw
// struct payload). Pure, host-compilable.
#ifndef SKY_WORLDSAVE_INT_H
#define SKY_WORLDSAVE_INT_H

#include <stddef.h>
#include <stdint.h>
#include "worldsave_fmt.h"

// Header layout (little endian u32 fields), the same for every version:
//  0 magic[4] "SKYW" | 4 version | 8,12,16 v1: sizeof World/Craft/Part, v2+: 0 |
// 20 payload length | 24 checksum | 28 bpName[24] | 52 desc[64]
#define WSH_NAME 28
#define WSH_DESC (WSH_NAME + WSFMT_NAME_LEN)
#define WSH_SIZE (WSH_DESC + WSFMT_DESC_LEN)

void ws_put32(unsigned char *p, uint32_t v);
uint32_t ws_get32(const unsigned char *p);

// Payload stream. Writing with p == NULL only counts bytes.
typedef struct {
    unsigned char *p;
    size_t n, cap;   // bytes done / available
    int rd;          // 1 = reading into the structs
    int ver;         // version of the data (reading: the file's; writing: WSFMT_VERSION)
    int err;         // WSF_SHORT (ran past the end) or WSF_RANGE (bad count)
} WsIo;

// Reads or writes the whole payload: blueprint, then world. Reading expects zeroed structs
// (fields a file version does not have keep their zero / default).
void wsio_payload(WsIo *s, Craft *bp, World *w);
// Fills what a file older than v3 did not keep (charge in command parts / batteries, mono).
// Older than v5: fairing halves. v6: the docked ship. Call on loaded, checked structs; no-op for this version.
void wsio_upgrade(Craft *bp, World *w, int ver);

// Version 1 (raw structs, up to commit bfd7412): 1 if the header's size words match
// the frozen v1 layout; the payload size; unpack into zeroed current structs.
int wsv1_sizes_ok(const unsigned char *hdr);
size_t wsv1_payload_size(void);
int wsv1_decode(const unsigned char *payload, Craft *bp, World *w);   // 0 ok, -1 no memory

#endif
