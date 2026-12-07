// builder_site.h - the builder's CHANGE LAUNCH SITE screen (menu row BMI_SITE, modal BM_SITE).
// Where everything sits and what it says is core/siteui.c (host-tested); this file wires it to g_game, the net
// session and the screens. builder_site.c = state + touch + bottom screen, builder_site_draw.c = the top screen.
#ifndef SKY_BUILDER_SITE_H
#define SKY_BUILDER_SITE_H

#include "../core/siteui.h"

void bld_site_open(void);          // from the menu: sets g_bld.modal = BM_SITE
void bld_site_update(void);        // every frame while BM_SITE is up (touch, relay answers, closing)
void bld_site_draw(void);          // bottom screen
void bld_site_draw_top(void);      // top screen: the Earth, the five berths side by side, the craft on its pad
const SiteUi *bld_site_ui(void);
const SiteView *bld_site_view(void);   // as of this frame (refreshed by update and draw)
// The craft's width (m) as the launch check measures it, 0 = no parts. Over LAUNCHSITE_CRAFT_WIDTH is too wide.
float bld_design_width(void);

#endif
