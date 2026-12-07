// netteam_type.c - TYPE... on the MESSAGES page: the 3DS keyboard for a typed team message (netteam_type.h).
// The keyboard stops the main loop: the session is kept alive around it (netsync_before_block / after_block).
// Keep it short in flight: the relay drops a console that is silent for 30 s.
#include <3ds.h>
#include <stdio.h>
#include <string.h>
#include "netteam_int.h"
#include "netteam_type.h"
#include "netgame_int.h"
#include "../platform/autotest.h"
#include "../platform/log.h"
#include "../platform/timing.h"
#include "../ui/ui.h"

void nt_type(void) {
    NetSync *s = netgame_sync();
    SwkbdState kb;
    AutotestInput ai;
    char tmp[128], sent[NET_SAYTEXT_LEN + 1], b[40];
    int ok, rc;
    if (!s || !nt_say_ready()) return;
    if (autotest_get_input(&ai)) { log_printf("netteam: keyboard skipped (script running)"); return; }
    tmp[0] = 0;
    swkbdInit(&kb, SWKBD_TYPE_NORMAL, 2, NET_SAYTEXT_LEN);
    swkbdSetHintText(&kb, "TEAM MESSAGE");
    swkbdSetButton(&kb, SWKBD_BUTTON_LEFT, "CANCEL", false);
    swkbdSetButton(&kb, SWKBD_BUTTON_RIGHT, "SEND", true);
    swkbdSetValidation(&kb, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
    netsync_before_block(s, ng_now(), ngtr_client_send, NULL);
    ok = swkbdInputText(&kb, tmp, sizeof tmp) == SWKBD_BUTTON_RIGHT;
    netsync_after_block(s, ng_now());
    timing_reset_window();      // the keyboard took seconds: no catch-up steps
    ui_drop_touch();
    rc = ntt_submit(s, ok, tmp, sent);
    if (rc == NTT_SENT) {
        g_nt.sayRest = timing_seconds() + NT_SAY_REST_S;
        snprintf(b, sizeof b, "SENT: %s", sent);
        netteam_show(NTM_CLOSED);
        netteam_tell(b, UI_DIM);
    } else if (rc == NTT_FAILED) {
        netteam_tell("NOT SENT - TRY AGAIN", UI_BAD);
    }
}
