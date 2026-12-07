// builder_site_act.h - what the CHANGE LAUNCH SITE screen does with the answer siteui_tap gave (builder_site.c),
// as a plain decision so tests/test_mpclient_aumpg.c can check it. Header-only.
#ifndef SKY_BUILDER_SITE_ACT_H
#define SKY_BUILDER_SITE_ACT_H

#include "../core/siteui.h"

enum { BSA_NONE = 0, BSA_SET_SITE, BSA_RESTORE_SITE, BSA_CLOSE };

// SELECT = single player took the choice: remember it. CANCEL alone puts the old site back, but online the site
// is the relay's to give (a claim already made is released by siteui), so the game's own value is left alone.
static inline int bsa_decide(int act, int online) {
    if (act == SU_ACT_SELECT) return BSA_SET_SITE;
    if (act == SU_ACT_CANCEL && !online) return BSA_RESTORE_SITE;
    if (act == SU_ACT_CLOSE) return BSA_CLOSE;
    return BSA_NONE;
}

#endif
