// builder_site.c - see builder_site.h. State and touch, and the bottom screen.
#include "builder_site.h"
#include <stdio.h>
#include <string.h>
#include "builder.h"
#include "builder_site_act.h"
#include "game.h"
#include "netgame.h"
#include "../core/tapmute.h"
#include "../core/uiopt.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/sprites.h"
#include "../net/net_sync.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../platform/timing.h"
#include "../ui/ui.h"

static SiteUi s_ui;
static SiteView s_view;
static int s_origSite, s_origSlot;   // game.h launchSite / launchSlot when the screen opened (single player CANCEL)
static double s_lastT;

const SiteUi *bld_site_ui(void) { return &s_ui; }
const SiteView *bld_site_view(void) { return &s_view; }

float bld_design_width(void) {
    float x0, y0, x1, y1;
    if (g_game.blueprint.nparts <= 0) return 0.0f;
    craft_bounds(&g_game.blueprint, &x0, &y0, &x1, &y1);
    return x1 - x0;
}

// Who holds what, as the relay's table says now (online); empty when alone or not joined.
static void refresh_view(void) {
    NetSync *ns = g_game.online ? netgame_sync() : NULL;
    int b;
    memset(&s_view, 0, sizeof s_view);
    s_view.online = g_game.online != 0;
    if (!ns || !netgame_joined()) return;
    s_view.joined = 1;
    s_view.mySite = netsync_site(ns, &s_view.mySlot);
    for (b = 0; b < SU_BERTHS; b++) {
        int slot, site = launchsite_berth_site(b, &slot);
        int who = netsync_site_holder(ns, site, slot);
        const char *nm;
        s_view.holder[b] = who;
        if (!who) continue;
        nm = netsync_site_holder_name(ns, site, slot);
        if (!nm || !nm[0]) nm = netgame_name(who);
        siteui_name_clean(s_view.name[b], sizeof s_view.name[b], nm);
    }
}

static int net_claim(void *user, int site) {
    NetSync *ns = netgame_sync();
    (void)user;
    return ns && netsync_site_claim(ns, site);
}
static int net_release(void *user) {
    NetSync *ns = netgame_sync();
    (void)user;
    return ns && netsync_site_release(ns);
}
static const SiteNet k_net = { net_claim, net_release, NULL };

void bld_site_open(void) {
    int site, slot;
    refresh_view();
    s_origSite = g_game.launchSite;
    s_origSlot = g_game.launchSlot;
    if (g_game.online) {
        site = s_view.mySite;
        slot = s_view.mySlot;
    } else {
        site = g_game.launchSite ? g_game.launchSite : g_game.launchPad + 1;   // what game_launch would use
        slot = g_game.launchSlot;
    }
    siteui_open(&s_ui, g_game.online != 0, site, slot);
    s_lastT = timing_seconds();
    g_bld.modal = BM_SITE;
    log_printf("builder: launch site screen open, site %d slot %d%s", s_ui.entrySite, s_ui.entrySlot,
               g_game.online ? " online" : "");
}

static void close_screen(const char *why) {
    g_bld.modal = BM_NONE;
    log_printf("builder: launch site screen closed (%s)", why);
}

void bld_site_update(void) {
    double now = timing_seconds();
    float dt = (float)(now - s_lastT);
    int c, ctl = -1, left = uiopt_left() ? 1 : 0, act, what;
    s_lastT = now;
    if (dt < 0.0f) dt = 0.0f;
    if (dt > 0.1f) dt = 0.1f;
    refresh_view();
    if (input_pressed(KEY_B)) ctl = SU_CANCEL;
    else if (input_pressed(KEY_A)) ctl = SU_OK;
    else
        for (c = 0; c < SU_CONTROLS && ctl < 0; c++) {
            SuRect r;
            siteui_rect(c, left, &r);
            if (ui_tap(r.x, r.y, r.w, r.h)) ctl = c;
        }
    act = ctl >= 0 ? siteui_tap(&s_ui, &s_view, ctl, &k_net) : SU_ACT_NONE;
    what = bsa_decide(act, g_game.online != 0);
    if (what == BSA_SET_SITE) {
        g_game.launchSite = s_ui.spSite;
        g_game.launchSlot = s_ui.spSlot;
        log_printf("builder: launch site %d slot %d", s_ui.spSite, s_ui.spSlot);
    } else if (what == BSA_RESTORE_SITE) {
        g_game.launchSite = s_origSite;
        g_game.launchSlot = s_origSlot;
    } else if (what == BSA_CLOSE) {
        close_screen("ok");
        return;
    }
    if (g_game.online) {
        NetSync *ns = netgame_sync();
        int site, holder;
        if (ns && netsync_site_denied(ns, &site, &holder))
            siteui_denied(&s_ui, site, holder, holder ? netgame_name(holder) : "");
    }
    if (siteui_update(&s_ui, &s_view, &k_net, dt)) close_screen("cancel");
}

// ---- bottom screen ----
#define ROW_FILL RGBA(28, 32, 38, 215)
#define ROW_FILL_ON RGBA(84, 62, 34, 225)
#define ROW_FILL_DOWN RGBA(70, 78, 88, 230)

static uint32_t state_colour(int st) { return st == SU_MINE ? UI_ACCENT : st == SU_TAKEN ? UI_BAD : UI_GOOD; }

static void draw_row(int b) {
    SuRect r;
    char t[32];
    int st = siteui_state(&s_ui, &s_view, b), ok = siteui_selectable(&s_ui, &s_view, b);
    siteui_rect(b, 0, &r);
    tapmute_add(r.x, r.y, r.w, r.h, !ok);
    draw_panel(r.x, r.y, r.w, r.h, ok && ui_touching(r.x, r.y, r.w, r.h) ? ROW_FILL_DOWN : st == SU_MINE ? ROW_FILL_ON : ROW_FILL,
               st == SU_MINE ? UI_ACCENT : UI_PANEL_EDGE);
    font_draw(r.x + 10.0f, r.y + r.h * 0.5f, 1.0f, ok || st == SU_MINE ? UI_TEXT : UI_DIM, FONT_LEFT | FONT_VCENTER,
              launchsite_name(launchsite_berth_site(b, NULL)));
    siteui_row_text(&s_ui, &s_view, b, t, sizeof t);
    if (t[0]) font_draw(r.x + r.w - 10.0f, r.y + r.h * 0.5f, 1.0f, state_colour(st), FONT_RIGHT | FONT_VCENTER, t);
}

static void draw_slot(int b) {
    SuRect r;
    int st = siteui_state(&s_ui, &s_view, b), ok = siteui_selectable(&s_ui, &s_view, b);
    float lh = (float)font_small_h() + 2.0f;
    siteui_rect(b, 0, &r);
    tapmute_add(r.x, r.y, r.w, r.h, !ok);
    draw_panel(r.x, r.y, r.w, r.h, ok && ui_touching(r.x, r.y, r.w, r.h) ? ROW_FILL_DOWN : st == SU_MINE ? ROW_FILL_ON : ROW_FILL,
               st == SU_MINE ? UI_ACCENT : UI_PANEL_EDGE);
    font_draw(r.x + r.w * 0.5f, r.y + 4.0f, 1.0f, ok || st == SU_MINE ? UI_TEXT : UI_DIM, FONT_CENTER, b == 3 ? "SLOT A" : "SLOT B");
    if (!s_ui.online) {
        if (st == SU_MINE) font_draw(r.x + r.w * 0.5f, r.y + 4.0f + lh, 1.0f, UI_ACCENT, FONT_CENTER, "SELECTED");
    } else if (st == SU_TAKEN) {
        font_draw(r.x + r.w * 0.5f, r.y + 4.0f + lh, 1.0f, UI_BAD, FONT_CENTER, "TAKEN BY");
        font_draw(r.x + r.w * 0.5f, r.y + 4.0f + lh * 2.0f, 1.0f, UI_DIM, FONT_CENTER, siteui_row_name(&s_view, b));
    } else {
        font_draw(r.x + r.w * 0.5f, r.y + 4.0f + lh, 1.0f, state_colour(st), FONT_CENTER, st == SU_MINE ? "YOU" : "FREE");
    }
}

void bld_site_draw(void) {
    SuRect f, n;
    char t[64];
    int b, left = uiopt_left() ? 1 : 0;
    refresh_view();
    draw_rect(0.0f, 0.0f, 320.0f, 240.0f, RGBA(0, 0, 0, 200));
    font_draw(160.0f, 9.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG, "CHANGE LAUNCH SITE");
    for (b = 0; b < 3; b++) draw_row(b);
    siteui_joint_frame(&f);
    draw_panel(f.x, f.y, f.w, f.h, RGBA(18, 21, 26, 215), UI_PANEL_EDGE);
    font_draw(f.x + 8.0f, f.y + f.h * 0.5f, 1.0f, UI_TEXT, FONT_LEFT | FONT_VCENTER, launchsite_name(LAUNCHSITE_COUNT));
    draw_slot(3);
    draw_slot(4);
    siteui_note_rect(&n);
    siteui_note(&s_ui, &s_view, t, sizeof t);
    font_draw(n.x + n.w * 0.5f, n.y + n.h * 0.5f, 1.0f, s_ui.deniedT > 0.0f ? UI_BAD : UI_DIM, FONT_CENTER | FONT_VCENTER, t);
    {
        SuRect ok, cancel;
        int busy = s_ui.online && (s_ui.want || s_ui.waiting);
        siteui_rect(SU_OK, left, &ok);
        siteui_rect(SU_CANCEL, left, &cancel);
        ui_button(ok.x, ok.y, ok.w, ok.h, SPR_UI_CHECK, "OK", busy ? UI_DISABLED : 0);
        ui_button(cancel.x, cancel.y, cancel.w, cancel.h, SPR_UI_CROSS, "CANCEL", s_ui.reverting ? UI_DISABLED : 0);
    }
}
