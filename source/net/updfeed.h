// updfeed.h - the updater's release note file (update.txt): parsing and version numbers. No 3DS headers.
//   skytiller-update 1
//   version=0.2.0
//   size=4731840
//   sha256=<64 hex digits>
//   note=WHAT IS NEW           (up to UPD_NOTES lines)
// The download address is never read from the file: it is built from the version.
#ifndef SKY_UPDFEED_H
#define SKY_UPDFEED_H

#include <stddef.h>
#include <stdint.h>

#define UPD_NOTES 6
#define UPD_NOTE_LEN 48
#define UPD_MAX_SIZE (64u * 1024u * 1024u)

typedef struct {
    int ver[3];
    char verText[12];
    uint32_t size;
    uint8_t sha[32];
    int nnotes;
    char note[UPD_NOTES][UPD_NOTE_LEN];
} UpdInfo;

// "1.2.3" (each 0..999, nothing else). 0 = good.
int upd_ver_parse(const char *s, int v[3]);
int upd_ver_cmp(const int a[3], const int b[3]);    // <0, 0, >0
// 0 = good (every needed line there once and valid). -1 = not a release note file; *u is all zero.
int upd_parse(UpdInfo *u, const char *text, size_t n);
int upd_newer(const UpdInfo *u, const char *have);  // 1 = the file's version is newer than `have`
// Address of a release file. 0 = good, -1 = did not fit.
int upd_url(char *out, size_t cap, const char *base, const UpdInfo *u);

// 1 = this transfer failure is worth another try (connection trouble, GitHub 5xx/429). 0 = it would fail
// again or must not be repeated (cancel, 404, write error, out of memory, bad certificate, curl OK).
// `curl` is libcurl's CURLcode number, `http` the last HTTP status (0 = none).
int upd_transient(int curl, long http);

#endif
