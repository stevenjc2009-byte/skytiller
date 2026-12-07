// hud_xfer.h - the TRANSFER FUEL submenu of the SYSTEMS tab (bottom-screen flight HUD): touch + drawing.
// Layout and rules are plain data in sim/dock_xfer.c. hud_systems.c opens it (the TRANSFER button);
// hud_bottom.c calls hud_xfer_update / hud_xfer_draw in place of the SYSTEMS buttons while it is open.
#ifndef SKY_HUD_XFER_H
#define SKY_HUD_XFER_H

#include "flight.h"

void hud_xfer_open(void);
void hud_xfer_close(void);   // flight_reset_state: a new flight starts with the submenu shut
// 1 while the submenu is open (it has used the touch; the SYSTEMS buttons must not): closes itself
// when the ships come apart. Call from hud_bottom_update, SYSTEMS tab.
int hud_xfer_update(Craft *c);
// 1 when the submenu was drawn (draw nothing else over the SYSTEMS area), 0 when it is closed.
int hud_xfer_draw(const Craft *c);

// One tap on a submenu button (dock_xfer.h XFER_BTN_*) with the toast + log. Returns 1 to close the menu.
int flight_act_xfer(int btn);

#endif
