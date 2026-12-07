// siteui.c - see siteui.h.
#include "siteui.h"
#include <stdio.h>
#include <string.h>

#define WANT_GIVE_UP_S 1.0f    // a claim the relay's rest kept back is dropped after this
#define ASK_WAIT_S 2.0f        // a claim with no answer (table, SITE_DENIED) is forgotten after this
#define REVERT_WAIT_S 1.5f     // CANCEL waits this long for the old site to come back, then closes anyway
#define NOTE_S 3.0f

// ---- layout ----
static const SuRect k_rect[SU_CONTROLS] = {
    { 10.0f, 30.0f, 300.0f, 30.0f },    // PAD 1
    { 10.0f, 64.0f, 300.0f, 30.0f },    // PAD 2
    { 10.0f, 98.0f, 300.0f, 30.0f },    // PAD 3
    { 100.0f, 135.0f, 96.0f, 40.0f },   // JOINT PAD slot A
    { 202.0f, 135.0f, 96.0f, 40.0f },   // JOINT PAD slot B
    { 180.0f, 200.0f, 130.0f, 32.0f },  // OK
    { 10.0f, 200.0f, 130.0f, 32.0f },   // CANCEL
};

void siteui_rect(int ctl, int left, SuRect *r) {
    if (ctl < 0 || ctl >= SU_CONTROLS) { r->x = r->y = r->w = r->h = 0.0f; return; }
    *r = k_rect[ctl];
    if (left && ctl >= SU_OK) r->x = 320.0f - r->x - r->w;   // the thumb side holds OK
}

void siteui_joint_frame(SuRect *r) {
    r->x = 10.0f; r->y = 132.0f; r->w = 300.0f; r->h = 46.0f;
}

void siteui_note_rect(SuRect *r) {
    r->x = 10.0f; r->y = 181.0f; r->w = 300.0f; r->h = 14.0f;
}

int siteui_hit(float x, float y, int left) {
    int c;
    for (c = 0; c < SU_CONTROLS; c++) {
        SuRect r;
        siteui_rect(c, left, &r);
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return c;
    }
    return -1;
}

void siteui_menu_rect(int pos, int rows, SuRect *r) {
    float y0 = 28.0f, pitch = 25.0f;
    if (rows > 8) {   // one more row than the panel held: start higher, keep the 22 px rows, tighten the gap
        y0 = 24.0f;
        pitch = (float)(int)((SU_MENU_PANEL_BOTTOM - 4.0f - SU_MENU_H - y0) / (float)(rows - 1));
        if (pitch < SU_MENU_H) pitch = SU_MENU_H;
    }
    r->x = SU_MENU_X;
    r->w = SU_MENU_W;
    r->h = SU_MENU_H;
    r->y = y0 + (float)pos * pitch;
}

// ---- state ----
void siteui_open(SiteUi *u, int online, int site, int slot) {
    memset(u, 0, sizeof *u);
    u->online = online != 0;
    if (!u->online) {
        site = launchsite_clamp(site);
        if (!launchsite_slot_valid(site, slot)) slot = 0;
    } else {
        if (!launchsite_valid(site)) site = 0;   // none (an older relay, or not joined)
        if (!launchsite_slot_valid(site, slot)) slot = 0;
    }
    u->spSite = u->entrySite = site;
    u->spSlot = u->entrySlot = slot;
}

int siteui_my_berth(const SiteUi *u, const SiteView *v) {
    if (u->online) return v->joined && launchsite_valid(v->mySite) ? launchsite_berth(v->mySite, v->mySlot) : -1;
    return launchsite_berth(u->spSite, u->spSlot);
}

int siteui_state(const SiteUi *u, const SiteView *v, int berth) {
    if (berth < 0 || berth >= SU_BERTHS) return SU_FREE;
    if (berth == siteui_my_berth(u, v)) return SU_MINE;
    if (u->online && v->holder[berth] != 0) return SU_TAKEN;
    return SU_FREE;
}

int siteui_selectable(const SiteUi *u, const SiteView *v, int berth) {
    int st;
    if (berth < 0 || berth >= SU_BERTHS) return 0;
    if (!u->online) return 1;
    if (!v->joined) return 0;
    st = siteui_state(u, v, berth);
    if (st == SU_TAKEN) return 0;
    if (st == SU_MINE) return 1;
    if (launchsite_berth_site(berth, NULL) == LAUNCHSITE_COUNT) {
        // The relay answers a claim of the joint pad with its first free space (the claim carries no space), and
        // never moves a player who is on it already: A / B can be chosen only as far as that gives them.
        if (v->mySite == LAUNCHSITE_COUNT) return 0;
        return berth == launchsite_berth(LAUNCHSITE_COUNT, 0) || v->holder[launchsite_berth(LAUNCHSITE_COUNT, 0)] != 0;
    }
    return 1;
}

static void send_want(SiteUi *u, const SiteNet *net) {
    if (!u->want || !net || !net->claim) return;
    if (net->claim(net->user, u->want)) {
        u->askedSite = u->want;
        u->want = 0;
        u->waiting = 1;
        u->waitT = 0.0f;
    }
}

static void say(SiteUi *u, const char *text) {
    snprintf(u->noteExtra, sizeof u->noteExtra, "%s", text);
    u->noteT = NOTE_S;
}

int siteui_tap(SiteUi *u, const SiteView *v, int ctl, const SiteNet *net) {
    int site, slot;
    if (ctl < 0 || ctl >= SU_CONTROLS || u->reverting) return SU_ACT_NONE;
    if (ctl == SU_OK) return u->online && (u->want || u->waiting) ? SU_ACT_NONE : SU_ACT_CLOSE;
    if (ctl == SU_CANCEL) {
        u->reverting = 1;
        u->revT = 0.0f;
        u->revSent = 0;
        u->want = 0;
        if (!u->online) { u->spSite = u->entrySite; u->spSlot = u->entrySlot; }
        return SU_ACT_CANCEL;
    }
    site = launchsite_berth_site(ctl, &slot);
    if (!siteui_selectable(u, v, ctl)) {
        if (u->online && !v->joined) say(u, "NOT CONNECTED YET");
        else if (siteui_state(u, v, ctl) == SU_TAKEN) {
            char t[44];
            const char *nm = siteui_row_name(v, ctl);
            snprintf(t, sizeof t, "%.9s TAKEN BY %.11s", launchsite_name(site), nm);
            say(u, t);
        } else say(u, "THE JOINT PAD GIVES THE FIRST FREE SPACE");
        return SU_ACT_REFUSED;
    }
    if (!u->online) {
        u->spSite = site;
        u->spSlot = slot;
        return SU_ACT_SELECT;
    }
    if (siteui_state(u, v, ctl) == SU_MINE) return SU_ACT_NONE;
    u->want = site;
    u->wantT = 0.0f;
    u->waiting = 0;
    u->deniedT = 0.0f;
    send_want(u, net);
    return SU_ACT_CLAIM;
}

int siteui_update(SiteUi *u, const SiteView *v, const SiteNet *net, float dt) {
    if (u->deniedT > 0.0f) u->deniedT -= dt;
    if (u->noteT > 0.0f) u->noteT -= dt;
    if (!u->online) return u->reverting;
    if (u->want) {
        u->wantT += dt;
        send_want(u, net);
        if (u->want && u->wantT > WANT_GIVE_UP_S) { u->want = 0; say(u, "NOT SENT, TAP AGAIN"); }
    }
    if (u->waiting) {
        u->waitT += dt;
        if ((v->joined && v->mySite == u->askedSite) || u->waitT > ASK_WAIT_S) u->waiting = 0;
    }
    if (!u->reverting) return 0;
    if (u->waiting) return 0;                 // the claim still on its way lands first, then it is put back
    if (!v->joined || u->revFail) return 1;
    if (v->mySite == u->entrySite) return 1;
    u->revT += dt;
    if (u->revT > REVERT_WAIT_S) return 1;
    if (!u->revSent && net) {
        if (u->entrySite) u->revSent = net->claim && net->claim(net->user, u->entrySite);
        else u->revSent = net->release && net->release(net->user);
    }
    return 0;
}

void siteui_denied(SiteUi *u, int site, int holder, const char *holderName) {
    u->waiting = 0;
    u->want = 0;
    u->deniedSite = site;
    u->deniedHolder = holder;
    siteui_name_clean(u->deniedName, sizeof u->deniedName, holderName ? holderName : "");
    u->deniedT = NOTE_S;
    if (u->reverting) u->revFail = 1;
}

// ---- words ----
void siteui_name_clean(char *out, size_t n, const char *name) {
    size_t k = 0;
    if (n == 0) return;
    for (; name && *name && k + 1 < n; name++) {
        char c = *name;
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '.' || c == '-' || c == '_') out[k++] = c;
    }
    out[k] = 0;
}

const char *siteui_row_name(const SiteView *v, int berth) {
    if (berth < 0 || berth >= SU_BERTHS || v->name[berth][0] == 0) return "SOMEONE";
    return v->name[berth];
}

void siteui_row_text(const SiteUi *u, const SiteView *v, int berth, char *out, size_t n) {
    int st = siteui_state(u, v, berth);
    if (!u->online) snprintf(out, n, "%s", st == SU_MINE ? "SELECTED" : "");
    else if (st == SU_MINE) snprintf(out, n, "YOU");
    else if (st == SU_TAKEN) snprintf(out, n, "TAKEN BY %.11s", siteui_row_name(v, berth));
    else snprintf(out, n, "FREE");
}

void siteui_note(const SiteUi *u, const SiteView *v, char *out, size_t n) {
    if (u->deniedT > 0.0f) {
        if (!launchsite_valid(u->deniedSite)) snprintf(out, n, "NO SUCH SITE");
        else if (u->deniedName[0]) snprintf(out, n, "%s TAKEN BY %.11s", launchsite_name(u->deniedSite), u->deniedName);
        else snprintf(out, n, "%s IS TAKEN", launchsite_name(u->deniedSite));
    } else if (u->noteT > 0.0f && u->noteExtra[0]) snprintf(out, n, "%s", u->noteExtra);
    else if (u->reverting) snprintf(out, n, "PUTTING IT BACK...");
    else if (u->online && (u->want || u->waiting)) snprintf(out, n, "ASKING FOR THE SITE...");
    else if (u->online && !v->joined) snprintf(out, n, "NOT CONNECTED YET");
    else snprintf(out, n, "TAP A SITE. CANCEL PUTS IT BACK");
}

// ---- top screen ----
void siteui_strip(float craftHeightM, SiteStrip *s) {
    int b;
    float sc = SU_STRIP_SCALE;
    if (craftHeightM > 0.0f && craftHeightM * sc > SU_STRIP_MAX_H) sc = SU_STRIP_MAX_H / craftHeightM;
    if (sc < 0.2f) sc = 0.2f;
    s->scale = sc;
    s->groundY = SU_STRIP_GROUND;
    s->slabW = (float)LAUNCHSITE_CRAFT_WIDTH * sc;
    for (b = 0; b < SU_BERTHS; b++)
        s->x[b] = SU_STRIP_X0 + SU_STRIP_W * 0.5f + ((float)b - 2.0f) * (float)LAUNCHSITE_PITCH * sc;
}

int siteui_too_wide(float craftWidthM) { return (double)craftWidthM > LAUNCHSITE_CRAFT_WIDTH + 0.01; }
