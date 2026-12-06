// savename.c - see savename.h.
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include "savename.h"
#include "worldsave_fmt.h"

int savename_clean(char *s, size_t n) {
    size_t max = WORLD_SAVENAME_LEN - 1, len = 0;
    if (!s || n == 0) return 0;
    if (max > n - 1) max = n - 1;
    for (size_t i = 0; i < n && s[i] && len < max; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 32 || c > 126 || (c == ' ' && len == 0)) continue;   // the font draws 32..126
        s[len++] = (char)toupper(c);
    }
    while (len > 0 && s[len - 1] == ' ') len--;
    s[len] = 0;
    return (int)len;
}

void *savename_rewrite(const void *data, size_t size, const char *name, size_t *outSize) {
    char bpName[WSFMT_NAME_LEN], tmp[64];
    World *w = (World *)malloc(sizeof(World));
    Craft *bp = (Craft *)malloc(sizeof(Craft));
    unsigned char *out = NULL;
    if (data && name && outSize && w && bp && wsfmt_decode(data, size, w, bp, bpName) == WSF_OK) {
        strncpy(tmp, name, sizeof tmp - 1);
        tmp[sizeof tmp - 1] = 0;
        int len = savename_clean(tmp, sizeof tmp);   // at most 20
        memset(w->saveName, 0, sizeof w->saveName);
        memcpy(w->saveName, tmp, (size_t)len);
        size_t n = wsfmt_encoded_size(w, bp);
        out = n ? (unsigned char *)malloc(n) : NULL;
        if (out && wsfmt_encode(w, bp, bpName, out, n) == n) *outSize = n;
        else { free(out); out = NULL; }
    }
    free(w);
    free(bp);
    return out;
}
