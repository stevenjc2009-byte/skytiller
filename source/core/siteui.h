// siteui.h - the builder's "CHANGE LAUNCH SITE" screen without a screen: where every control sits (bottom
// screen 320 x 240), where the berths and the craft are drawn on the top screen preview, what each site says
// about itself (FREE / YOU / TAKEN BY NAME), which ones may be tapped, and the claim that goes to the relay.
// Pure: host-tested (tests/test_siteui.c). game/builder_site.c wires it to g_game, the net session and the draw
// calls; game/builder_menu.c asks it for the menu rows (the menu got a 9th row).
//
// Controls 0..4 are the five berths of sim/launchsite.h: berth 0, 1, 2 = PAD 1, PAD 2, PAD 3 (one row each),
// berth 3 and 4 = slot A and B of the JOINT PAD. Then OK and CANCEL.
#ifndef SKY_SITEUI_H
#define SKY_SITEUI_H

#include <stddef.h>
#include "../sim/launchsite.h"

#define SU_BERTHS LAUNCHSITE_BERTHS   // 5
enum { SU_OK = SU_BERTHS, SU_CANCEL, SU_CONTROLS };
#define SU_NAME_LEN 12                // a player's name as the net layer gives it (NET_NAME_LEN)

typedef struct { float x, y, w, h; } SuRect;

// ---- bottom screen ----
#define SU_MIN_TARGET 24.0f           // no control is smaller than this either way
// Where control `ctl` (0 .. SU_CONTROLS - 1) is. `left` = left-handed layout: OK and CANCEL swap sides.
void siteui_rect(int ctl, int left, SuRect *r);
void siteui_joint_frame(SuRect *r);   // the panel round the JOINT PAD's two slot buttons
// The control at a touch point, -1 = none. Berth rows take the whole row, so a tap between slot A and B or on the
// joint pad's label hits nothing.
int siteui_hit(float x, float y, int left);
// The one line of words under the list (denied / waiting): a strip, not a control.
void siteui_note_rect(SuRect *r);

// ---- the builder menu (BM_MENU): `rows` rows from the top; 8 fit at the old pitch, 9 need a tighter one ----
#define SU_MENU_X 85.0f
#define SU_MENU_W 150.0f
#define SU_MENU_H 22.0f
#define SU_MENU_PANEL_BOTTOM 234.0f   // the panel (77, 4, 166 x 230) ends here
void siteui_menu_rect(int pos, int rows, SuRect *r);

// ---- state ----
typedef struct {
    int joined;                         // online: joined, the table is there (nothing can be claimed before)
    int online;                         // 1 = multiplayer: who holds what comes from the relay
    int mySite, mySlot;                 // online: my site 1..4 (0 = none) and my space on it
    int holder[SU_BERTHS];              // online: player id on each berth, 0 = free
    char name[SU_BERTHS][SU_NAME_LEN];  // ... and his name, capitals, "" = unknown (copied: the net layer's pointer dies)
} SiteView;

// What a tap on the relay side calls. claim: 1 = sent, 0 = not now (rest between two, queue full). release: same.
typedef struct {
    int (*claim)(void *user, int site);
    int (*release)(void *user);
    void *user;
} SiteNet;

typedef struct {
    int online;
    int spSite, spSlot;                 // single player: the choice (game.h launchSite / launchSlot)
    int entrySite, entrySlot;           // what it was when the screen opened (CANCEL goes back to it)
    int want;                           // online: site asked for and not sent yet (the rest between two claims), 0 = none
    float wantT;
    int waiting;                        // online: the claim is sent, the table has not shown me there yet
    int askedSite;                      // ... the site it asked for
    float waitT;
    int reverting;                      // CANCEL: putting the entry site back, the screen closes when it is done
    int revSent;                        // ... the claim / release that does it is sent
    int revFail;                        // ... the relay refused it (somebody took the old site): stay where I am
    float revT;
    int deniedSite;                     // the last refusal, shown for a while
    int deniedHolder;                   // ... and the player who has it (0 = nobody / no such site)
    char deniedName[SU_NAME_LEN];
    float deniedT;
    char noteExtra[44];                 // "TAKEN BY BOB" for a tap on a taken berth (not sent: it is known)
    float noteT;
} SiteUi;

enum { SU_ACT_NONE = 0, SU_ACT_SELECT, SU_ACT_CLAIM, SU_ACT_REFUSED, SU_ACT_CLOSE, SU_ACT_CANCEL };

// Row states for the pictures and the words.
enum { SU_FREE = 0, SU_MINE, SU_TAKEN };

void siteui_open(SiteUi *u, int online, int site, int slot);   // site 1..4 / slot 0..1 now (single player: g_game's)
int siteui_my_berth(const SiteUi *u, const SiteView *v);       // the berth the screen shows as chosen, -1 = none
int siteui_state(const SiteUi *u, const SiteView *v, int berth);   // SU_*
int siteui_selectable(const SiteUi *u, const SiteView *v, int berth);   // 1 = a tap on it does something
// A tap on control `ctl`. SU_ACT_SELECT = single player took the choice (read spSite / spSlot), SU_ACT_CLAIM = the
// relay was asked (or will be, next siteui_update), SU_ACT_REFUSED = taken / not now, SU_ACT_CLOSE = OK pressed and
// nothing is waiting, SU_ACT_CANCEL = CANCEL pressed (the screen closes when siteui_update says so).
int siteui_tap(SiteUi *u, const SiteView *v, int ctl, const SiteNet *net);
// Every frame while the screen is up. Sends a claim that had to wait, forgets one nobody answered, and finishes a
// CANCEL. Returns 1 = a CANCEL is complete: close the screen now.
int siteui_update(SiteUi *u, const SiteView *v, const SiteNet *net, float dt);
// The relay refused a claim of mine (netsync_site_denied): who has the site, 0 = nobody / no such site.
void siteui_denied(SiteUi *u, int site, int holder, const char *holderName);

// ---- words (all capitals, fit the row they are drawn in) ----
// Status text of a berth: "FREE", "YOU", "TAKEN BY BOB", "TAKEN BY" (slot buttons: the name goes on its own line, see
// siteui_row_name).
void siteui_row_text(const SiteUi *u, const SiteView *v, int berth, char *out, size_t n);
const char *siteui_row_name(const SiteView *v, int berth);     // the holder's name when taken, else ""
// The line under the list: a refusal, "ASKING..." or a hint. Never empty.
void siteui_note(const SiteUi *u, const SiteView *v, char *out, size_t n);
// Upper-case a name from the net into out (n bytes incl. the 0), only letters, digits, space and .-_ survive.
void siteui_name_clean(char *out, size_t n, const char *name);

// ---- top screen preview: five berths side by side on the flat strip, true to scale ----
#define SU_STRIP_X0 4.0f              // the strip lives in a box 392 wide
#define SU_STRIP_W 392.0f
#define SU_STRIP_TOP 126.0f           // y of the box (the Earth and the words are above it)
#define SU_STRIP_GROUND 206.0f        // y of the ground line
#define SU_STRIP_MAX_H 76.0f          // the craft may be this tall on screen
#define SU_STRIP_SCALE 0.8f           // px per metre at most (one berth pitch = 80 px)
typedef struct {
    float scale;                      // px per metre, same both ways
    float x[SU_BERTHS];               // screen x of the centre of each berth
    float groundY;
    float slabW;                      // width of the pad slab: the 60 m craft budget at this scale
} SiteStrip;
void siteui_strip(float craftHeightM, SiteStrip *s);
int siteui_too_wide(float craftWidthM);   // 1 = wider than the 60 m craft budget (launchsite.h)

// The Earth disc of the preview: centre, radius, the pin on top where the pads are (angle 90 degrees = straight up).
#define SU_EARTH_CX 60.0f
#define SU_EARTH_CY 62.0f
#define SU_EARTH_R 44.0f

#endif
