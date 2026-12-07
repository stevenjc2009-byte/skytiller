// settings_text.c - see settings_text.h.
#include <stdio.h>
#include <string.h>

#include "settings_text.h"
#include "snd_logic.h"

#define KEYS 12   // keys never contain one another: the parser finds them with strstr

static const char *const k_key[KEYS] = { "showFps", "fpsMode", "invertRotate", "debugMenu", "soundVol", "musicVol",
                                         "noShake", "leftHand", "bigText", "dimPanels", "noNavball", "noVelArrow" };

static void fields(Settings *s, int *out[KEYS]) {
    int *f[KEYS] = { &s->showFps, &s->fpsMode, &s->invertRotate, &s->debugMenu, &s->soundVol, &s->musicVol,
                     &s->noShake, &s->leftHand, &s->bigText, &s->dimPanels, &s->noNavball, &s->noVelArrow };
    memcpy(out, f, sizeof f);
}

int settings_format(const Settings *s, char *buf, int cap) {
    Settings c = *s;
    int *f[KEYS];
    fields(&c, f);
    int n = 0;
    for (int i = 0; i < KEYS; i++) {
        int w = snprintf(buf + n, (size_t)(cap - n), "%s %d\n", k_key[i], *f[i]);
        if (w < 0 || w >= cap - n) return -1;
        n += w;
    }
    return n;
}

void settings_parse(const char *text, Settings *s) {
    // Old files may still carry hudScale / tutorialSeen lines: unknown keys are ignored.
    int *f[KEYS];
    fields(s, f);
    for (int i = 0; i < KEYS; i++) {
        const char *p = strstr(text, k_key[i]);
        if (p) sscanf(p + strlen(k_key[i]), "%d", f[i]);
    }
    s->soundVol = snd_vol_clamp(s->soundVol);
    s->musicVol = snd_vol_clamp(s->musicVol);
    s->noNavball = s->noNavball != 0;
    s->noVelArrow = s->noVelArrow != 0;
}
