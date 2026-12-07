// test_emuscripts.c - tools/emu scripts that tap the UI: every `touch X Y` / `drag` / `pull` start must land on the
// control the script means, and every run of `press DDOWN` must have the right length. Written after the UI
// overhaul left menu_flow, pil_pics, builder_sym and bui_tabs tapping other controls than they said.
// Each script gets an ORDERED list of what it taps, one token per tap (the same coordinate is a different control
// in a different state, so order and count are exact). Tokens:
//   tab:CAT  cell:CAT:NAME|N  scroll:CAT:NAME|N  pull:CAT:NAME|N  empty:CAT   builder grid (scroll tracked from the drags)
//   bar:K strip:K mbtn zoom:K mrow:K slot:K starter:K mno myes site:K|OK       builder bars, menu, modals, site screen
//   hud:NAME mode:I sys:I   flight bottom screen        mm:I   main menu item        dbg:NAME   debug menu
//   map:NAME  list:BODY|*   map buttons / BODIES rows    Dn  a run of n DDOWN       ~  any tap (the view, the map)
// Rects come from the real code where it links (bl_*, siteui, saveslots, mapview_btns.h) or are READ OUT of the game
// source text (hud_bottom.c R_*), the rest mirror game-only code and are pinned by pin() on the source line.
// `cmd opt 1 0 0` in a script switches the hand (uiopt_set), so the lay_flight_left rects are mirrored too.
// AUEMU_DIR overrides the script directory (sabotage arms run on copies).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "sim/blueprint.h"
#include "sim/bodies.h"
#include "core/uiopt.h"
#include "core/siteui.h"
#include "core/saveslots.h"
#include "game/builder_logic.h"
#include "../source/game/mapview_btns.h"
#include "../source/game/mapview_fmt.h"

typedef struct { float x, y, w, h; } R;
typedef struct { char k; float x, y, ex, ey; int n, left; } Op;   // k: T touch, G drag, P pull, R DDOWN run (n)
enum { MAXOP = 64 };

static const char *sdir(void) { const char *e = getenv("AUEMU_DIR"); return e && *e ? e : "tools/emu"; }

// ---- game source text: pins and read-out numbers ----
static const char *src(const char *file) {
    static char *buf[16]; static char nm[16][64]; int i;
    for (i = 0; i < 16; i++) {
        if (buf[i] && strcmp(nm[i], file) == 0) return buf[i];
        if (!buf[i]) {
            char p[128]; FILE *f; long n;
            snprintf(p, sizeof p, "source/%s", file);
            f = fopen(p, "rb");
            if (!f) { CHECK_MSG(0, "cannot open %s", p); return ""; }
            fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
            buf[i] = (char *)calloc((size_t)n + 1, 1);
            if (fread(buf[i], 1, (size_t)n, f) != (size_t)n) CHECK_MSG(0, "short read %s", p);
            fclose(f);
            snprintf(nm[i], sizeof nm[i], "%s", file);
            return buf[i];
        }
    }
    return "";
}
static void pin(const char *file, const char *text) { CHECK_MSG(strstr(src(file), text) != NULL, "%s no longer has: %s", file, text); }
static const char *nextnum(const char *p) { while (*p && !((*p >= '0' && *p <= '9') || *p == '-')) p++; return p; }
static float src_num(const char *file, const char *key) {   // "#define KEY 12.0f"
    const char *p = strstr(src(file), key);
    if (!p) { CHECK_MSG(0, "%s: %s not found", file, key); return 0; }
    return strtof(nextnum(p + strlen(key)), NULL);
}
static R src_rect(const char *file, const char *key, int idx) {   // "R_X = { x, y, w, h };" (idx-th rect of an array)
    const char *p = strstr(src(file), key);
    float v[4]; int i; R r = { 0, 0, 0, 0 };
    if (!p || !(p = strchr(p, '{'))) { CHECK_MSG(0, "%s: %s not found", file, key); return r; }
    for (i = 0; i < idx * 4 + 4; i++) {
        char *q; float f = strtof(nextnum(p), &q);
        p = q;
        if (i >= idx * 4) v[i - idx * 4] = f;
    }
    r.x = v[0]; r.y = v[1]; r.w = v[2]; r.h = v[3];
    return r;
}

// ---- the script ----
static int parse(const char *file, Op *ops, int max) {
    char p[160], ln[200]; FILE *f; int n = 0, run = 0, left = 0, a, b, c, d, e;
    snprintf(p, sizeof p, "%s/%s", sdir(), file);
    f = fopen(p, "r");
    if (!f) return -1;
    while (fgets(ln, sizeof ln, f)) {
        int ign = !strncmp(ln, "wait", 4) || !strncmp(ln, "shot", 4) || !strncmp(ln, "log", 3) || ln[0] == '#' || ln[0] == '\n' || ln[0] == '\r';
        if (!strncmp(ln, "press DDOWN", 11)) { run++; continue; }
        if (ign) continue;
        if (run && n < max) { ops[n].k = 'R'; ops[n].n = run; ops[n].left = left; n++; }
        run = 0;
        if (sscanf(ln, "cmd opt %d %d %d", &a, &b, &c) == 3) left = a;
        if (n >= max) continue;
        if (sscanf(ln, "touch %d %d", &a, &b) == 2) { ops[n].k = 'T'; ops[n].x = (float)a; ops[n].y = (float)b; ops[n].ex = ops[n].x; ops[n].ey = ops[n].y; ops[n].left = left; n++; }
        else if (sscanf(ln, "drag %d %d %d %d %d", &a, &b, &c, &d, &e) == 5 || sscanf(ln, "pull %d %d %d %d", &a, &b, &c, &d) >= 4) {
            ops[n].k = ln[0] == 'd' ? 'G' : 'P'; ops[n].x = (float)a; ops[n].y = (float)b; ops[n].ex = (float)c; ops[n].ey = (float)d; ops[n].left = left; n++;
        }
    }
    if (run && n < max) { ops[n].k = 'R'; ops[n].n = run; ops[n].left = left; n++; }
    fclose(f);
    return n;
}

// ---- rect tables (the hand is already set) ----
static int catof(const char *s) {
    int c;
    for (c = 0; c < CAT_COUNT; c++) if (!strcmp(part_cat_name((PartCat)c), s)) return c;
    return -1;
}
static int partof(int cat, const char *s, int *n) {   // grid index of NAME or number N inside the category
    int ids[P_COUNT], k; *n = bl_cat_parts(cat, ids, P_COUNT);
    if (*s >= '0' && *s <= '9') return atoi(s);
    for (k = 0; k < *n; k++) {   // '_' stands for a space in the token
        char nm[48]; int i; snprintf(nm, sizeof nm, "%s", g_parts[ids[k]].name);
        for (i = 0; nm[i]; i++) if (nm[i] == ' ') nm[i] = '_';
        if (!strcmp(nm, s)) return k;
    }
    return -2;
}
static int namedidx(const char *s, const char *const *names, int cnt) {
    int i; for (i = 0; i < cnt; i++) if (!strcmp(s, names[i])) return i;
    return -1;
}
static R mir(float x, float y, float w, float h) { R r; r.x = uiopt_mx(x, w); r.y = y; r.w = w; r.h = h; return r; }
static R sr(const SuRect *s) { R r; r.x = s->x; r.y = s->y; r.w = s->w; r.h = s->h; return r; }
static int body_of(const char *s) {
    int i; for (i = 0; i < BODY_COUNT; i++) { const char *a = g_bodies[i].name, *b = s; while (*a && *b && (*a | 32) == (*b | 32)) { a++; b++; } if (!*a && !*b) return i; }
    return -1;
}
static int list_body(float y) {   // BODIES list of a map at Earth: mirrors mapview_list.c (pinned in test_pins)
    int list[BODY_COUNT], n = mv_cycle_list(BODY_EARTH, list), i;
    for (i = 0; i < n; i++) { float t = (218.0f - 2.0f - (20.0f + 14.0f * (float)n)) + 18.0f + 14.0f * (float)i; if (y >= t && y < t + 14.0f) return list[i]; }
    return -1;
}

// 1 = tap resolved and inside, 0 = wrong, with `why` filled
static int hit(const R *r, float x, float y) { return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h; }

static int check_tok(const char *tok, const Op *o, int *scroll, int *cat, char *why) {
    char a[48] = "", b[48] = ""; R r; const char *c1, *c2;
    static const char *const hudn[] = { "SLIDER", "STAGE", "SAS", "ABORT", "RCS", "TAB0", "TAB1", "WARPDN", "WARPUP", "MAP", "PAUSE", "EVA", "EVA2", "POD", "BOARD", "FLAG", "VIEW", "ZOUT", "ZIN" };
    static const char *const hudk[] = { "R_SLIDER = {", "R_STAGE = {", "R_SAS = {", "R_ABORT = {", "R_RCS = {", "R_TAB[2] = {", "R_TAB[2] = {", "R_WARPDN = {", "R_WARPUP = {", "R_MAP = {", "R_PAUSE = {", "R_EVA = {", "R_EVA2 = {", "R_POD = {", "R_BOARD = {", "R_FLAG = {", "R_VIEW = {", "R_ZOUT = {", "R_ZIN = {" };
    static const char *const mapn[] = { "CRAFTS", "BODIES", "FOCUS", "AUTO", "CLOSE", "PREV", "NEXT", "DOCK", "DEL", "WARP", "LAND", "TEAM", "MARK", "ZOUT", "ZIN" };
    static const float k_sx[5] = { 2.0f, 52.0f, 96.0f, 2.0f, 67.0f }, k_sw[5] = { 48.0f, 42.0f, 34.0f, 63.0f, 63.0f };
    float x = o->x, y = o->y; int k;
    why[0] = 0;
    if (!strcmp(tok, "~")) return 1;
    if (!strcmp(tok, "free")) {   // a map/view tap that must not hit any map button (mirrored for the hand)
        for (k = 0; k < B_COUNT; k++) { r = mir(k_btn[k][0], k_btn[k][1], k_btn[k][2], k_btn[k][3]); if (hit(&r, x, y)) { snprintf(why, 160, "(%d,%d) is on map button %d", (int)x, (int)y, k); return 0; } }
        return 1;
    }
    if (tok[0] == 'D' && tok[1] >= '0' && tok[1] <= '9') {
        if (o->k != 'R') { snprintf(why, 160, "wanted a run of DDOWN, found a touch"); return 0; }
        if (o->n != atoi(tok + 1)) { snprintf(why, 160, "%d DDOWN, want %s", o->n, tok + 1); return 0; }
        return 1;
    }
    if (o->k == 'R') { snprintf(why, 160, "found %d DDOWN where %s was wanted", o->n, tok); return 0; }
    why[0] = 0;
    c1 = strchr(tok, ':'); c2 = c1 ? strchr(c1 + 1, ':') : NULL;
    snprintf(a, sizeof a, "%.*s", (int)(c1 ? c1 - tok : (long)strlen(tok)), tok);
    if (c1) snprintf(b, sizeof b, "%.*s", (int)(c2 ? c2 - c1 - 1 : (long)strlen(c1 + 1)), c1 + 1);
    if (!strcmp(a, "tab")) {
        *cat = catof(b); *scroll = 0;
        if (bl_tab_hit(x, y) != *cat || *cat < 0) { snprintf(why, 160, "(%g,%g) is tab %d, want %s", (double)x, (double)y, bl_tab_hit(x, y), b); return 0; }
        return 1;
    }
    if (!strcmp(a, "cell") || !strcmp(a, "scroll") || !strcmp(a, "pull") || !strcmp(a, "empty")) {
        int n = 0, idx = -1, at, hitidx, g;
        *cat = catof(b);
        if (*cat < 0) { snprintf(why, 160, "unknown category %s", b); return 0; }
        if (c2) { idx = partof(*cat, c2 + 1, &n); if (idx < 0) { snprintf(why, 160, "no part %s in %s", c2 + 1, b); return 0; } } else { int ids[P_COUNT]; n = bl_cat_parts(*cat, ids, P_COUNT); }
        hitidx = bl_grid_hit(x, y, (float)*scroll, n);
        if (!strcmp(a, "empty")) { if (hitidx != -1) { snprintf(why, 160, "(%g,%g) hits grid cell %d, wanted none", (double)x, (double)y, hitidx); return 0; } return 1; }
        if (hitidx != idx) { snprintf(why, 160, "(%g,%g) at scroll %d hits grid cell %d, want %d (%s)", (double)x, (double)y, *scroll, hitidx, idx, c2 ? c2 + 1 : "?"); return 0; }
        g = bl_grid_gesture((int)(o->ex - x), (int)(o->ey - y));
        if (!strcmp(a, "cell") && o->k != 'T') { snprintf(why, 160, "wanted a tap, found a drag"); return 0; }
        if (!strcmp(a, "scroll") || !strcmp(a, "pull")) {
            if (o->k == 'T' || g != (a[0] == 's' ? BLG_SCROLL : BLG_PULL)) { snprintf(why, 160, "drag %g,%g -> %g,%g is not a %s gesture", (double)x, (double)y, (double)o->ex, (double)o->ey, a); return 0; }
            if (a[0] == 's') { at = (int)bl_grid_snap_scroll((float)*scroll + (y - o->ey), n); *scroll = at; }
        }
        return 1;
    }
    if (!strcmp(a, "bar")) { k = atoi(b); r = mir(2.0f + (float)k * 45.3f, (float)BL_BAR_Y + 1.0f, 44.0f, (float)BL_BAR_H - 2.0f); }
    else if (!strcmp(a, "strip")) { k = atoi(b); r.x = bl_left_x() + k_sx[k]; r.y = (float)BL_BAR_Y + 1.0f; r.w = k_sw[k]; r.h = (float)BL_BAR_H - 2.0f; }
    else if (!strcmp(a, "mbtn")) r = mir((float)(BL_VIEW_X + BL_VIEW_W) - 24.0f, 2.0f, 22.0f, 22.0f);
    else if (!strcmp(a, "zoom")) r = mir((float)(BL_VIEW_X + BL_VIEW_W) - 48.0f - (float)atoi(b) * 24.0f, 2.0f, 22.0f, 22.0f);
    else if (!strcmp(a, "mrow")) { SuRect s; siteui_menu_rect(atoi(b), 8, &s); r = sr(&s); }
    else if (!strcmp(a, "slot")) { SlotRect s; saveslots_bld_rect(atoi(b), &s); r.x = s.x; r.y = s.y; r.w = s.w; r.h = s.h; }
    else if (!strcmp(a, "starter")) { r.x = 44.0f + (float)atoi(b) * 80.0f; r.y = 36.0f; r.w = 72.0f; r.h = 30.0f; }
    else if (!strcmp(a, "mno") || !strcmp(a, "myes")) { r.x = a[1] == 'n' ? 206.0f : 44.0f; r.y = 174.0f; r.w = 70.0f; r.h = 26.0f; }
    else if (!strcmp(a, "site")) { SuRect s; siteui_rect(!strcmp(b, "OK") ? SU_OK : atoi(b), uiopt_left(), &s); r = sr(&s); }
    else if (!strcmp(a, "hud")) {
        k = namedidx(b, hudn, (int)(sizeof hudn / sizeof hudn[0]));
        if (k < 0) { snprintf(why, 160, "unknown hud control %s", b); return 0; }
        r = src_rect("game/hud_bottom.c", hudk[k], !strcmp(b, "TAB1")); r = mir(r.x, r.y, r.w, r.h);
    }
    else if (!strcmp(a, "mode")) r = mir(src_num("game/hud_bottom.c", "#define MODE_X0") + (float)atoi(b) * src_num("game/hud_bottom.c", "#define MODE_STEP"), src_num("game/hud_bottom.c", "#define MODE_Y"), src_num("game/hud_bottom.c", "#define MODE_W"), src_num("game/hud_bottom.c", "#define MODE_H"));
    else if (!strcmp(a, "sys")) { k = atoi(b); r = mir(src_num("game/hud_bottom.c", "#define SYS_X0") + (float)(k % 4) * src_num("game/hud_bottom.c", "#define SYS_STEP"), k < 4 ? 136.0f : 188.0f, src_num("game/hud_bottom.c", "#define SYS_W"), 48.0f); }
    else if (!strcmp(a, "mm")) {   // main menu: 4 full rows, then pairs (menu.c btn_x/btn_y/btn_w)
        float bx = src_num("game/menu.c", "#define BTN_X"), bw = src_num("game/menu.c", "#define BTN_W"), bh = src_num("game/menu.c", "#define BTN_H");
        float by = src_num("game/menu.c", "#define BTN_Y0"), gap = src_num("game/menu.c", "#define BTN_GAP"), pw = src_num("game/menu.c", "#define PAIR_W");
        int i = atoi(b), pairs = 4, row = i < pairs ? i : pairs + (i - pairs) / 2, right = i >= pairs && ((i - pairs) & 1);
        r.x = right ? bx + pw + 6.0f : bx; r.w = i < pairs ? bw : right ? bw - pw - 6.0f : pw; r.y = by + (float)row * (bh + gap); r.h = bh;
    }
    else if (!strcmp(a, "dbg")) {
        float ax = 156.0f, aw = src_num("game/debugmenu.c", "#define ACT_W"), tw = src_num("game/debugmenu.c", "#define TOG_W"), th = src_num("game/debugmenu.c", "#define TOG_H");
        if (!strcmp(b, "ORBIT")) r = mir(ax, src_num("game/debugmenu.c", "#define ACT_Y"), aw, src_num("game/debugmenu.c", "#define ACT_H"));
        else if (!strcmp(b, "AUTOPILOT")) r = mir(ax, src_num("game/debugmenu.c", "#define TOG_Y"), tw, th);
        else { snprintf(why, 160, "unknown dbg control %s", b); return 0; }
    }
    else if (!strcmp(a, "map")) {
        k = namedidx(b, mapn, B_COUNT);
        if (k < 0) { snprintf(why, 160, "unknown map button %s", b); return 0; }
        r = mir(k_btn[k][0], k_btn[k][1], k_btn[k][2], k_btn[k][3]);
    }
    else if (!strcmp(a, "list")) {
        float off = uiopt_mx(4.0f, 164.0f) - 4.0f; int body = list_body(y), want = strcmp(b, "*") ? body_of(b) : body;
        if (body < 0 || body != want || x < 4.0f + off || x >= 168.0f + off) { snprintf(why, 160, "(%g,%g) hits list body %d, want %s", (double)x, (double)y, body, b); return 0; }
        return 1;
    }
    else { snprintf(why, 160, "unknown token %s", tok); return 0; }
    if (!hit(&r, x, y)) { snprintf(why, 160, "(%g,%g) misses %s %.0f,%.0f %.0fx%.0f", (double)x, (double)y, tok, (double)r.x, (double)r.y, (double)r.w, (double)r.h); return 0; }
    return 1;
}

static void script_is(const char *file, const char *expect) {
    Op ops[MAXOP]; char buf[512], why[160], *tok, *sp; int n = parse(file, ops, MAXOP), i = 0, scroll = 0, cat = 0, want = 0;
    CHECK_MSG(n >= 0, "%s: script missing in %s", file, sdir());
    if (n < 0) return;
    snprintf(buf, sizeof buf, "%s", expect);
    for (tok = strtok_r(buf, " ", &sp); tok; tok = strtok_r(NULL, " ", &sp), i++) {
        want++;
        if (i >= n) { CHECK_MSG(0, "%s: token %d (%s) has no tap, the script ends after %d ops", file, i, tok, n); continue; }
        uiopt_set(ops[i].left, 0, 0);
        bl_set_legacy(0);
        CHECK_MSG(check_tok(tok, &ops[i], &scroll, &cat, why), "%s op %d %s: %s", file, i, tok, why);
    }
    uiopt_set(0, 0, 0);
    CHECK_MSG(n == want, "%s: %d taps/runs in the script, %d expected", file, n, want);
}

TEST(emuscripts_pins_on_mirrored_game_rects) {
    pin("game/builder_menu.c", "*x = uiopt_mx(2.0f + (float)k * 45.3f, *w);");
    pin("game/builder_menu.c", "k_x[5] = { 2.0f, 52.0f, 96.0f, 2.0f, 67.0f }, k_w[5] = { 48.0f, 42.0f, 34.0f, 63.0f, 63.0f };");
    pin("game/builder_menu.c", "*x = uiopt_mx((float)(BL_VIEW_X + BL_VIEW_W) - 24.0f, *w);");
    pin("game/builder_menu.c", "*x = uiopt_mx((float)(BL_VIEW_X + BL_VIEW_W) - 48.0f - (float)k * 24.0f, *w);");
    pin("game/builder_menu.c", "*x = k == BLD_MODAL_NO ? 206.0f : 44.0f;");
    pin("game/builder_menu.c", "*w = 70.0f; *h = 26.0f;");
    pin("game/builder_menu.c", "*y = 174.0f;");
    pin("game/builder_menu.c", "siteui_menu_rect(k, bld_menu_rows(), &r);");
    pin("game/builder_starters.c", "*x = 44.0f + (float)k * 80.0f;");
    pin("game/builder_starters.c", "*y = 36.0f;");
    pin("game/builder_starters.c", "*w = 72.0f;");
    pin("game/menu.c", "int row = i < PAIRS ? i : PAIRS + (i - PAIRS) / 2;");
    pin("game/menu.c", "return BTN_Y0 + (float)row * (BTN_H + BTN_GAP);");
    pin("game/menu.c", "BTN_X + PAIR_W + 6.0f");
    pin("game/menu.c", "BTN_W - PAIR_W - 6.0f");
    pin("game/menu.c", "#define PAIRS M_SETTINGS");
    pin("game/hud_bottom.c", "return uiopt_mx(r->x, r->w);");
    pin("game/hud_bottom.c", "{ SYS_X0 + (float)(i % 4) * SYS_STEP, i < 4 ? 136.0f : 188.0f, SYS_W, 48.0f }");
    pin("game/hud_bottom.c", "{ MODE_X0 + (float)i * MODE_STEP, MODE_Y, MODE_W, MODE_H }");
    pin("game/debugmenu.c", "#define ACT_X uiopt_mx(156.0f, ACT_W)");
    pin("game/mapview_list.c", "#define RH 14.0f");
    pin("game/mapview_list.c", "#define PX 4.0f");
    pin("game/mapview_list.c", "#define PW 164.0f");
    pin("game/mapview_list.c", "#define PY_B (MV_BAR_Y - 2.0f - s_h)");
    pin("game/mapview_list.c", "#define ROW0 (PY_C + 18.0f)");
    CHECK(BL_BAR_Y == 212 && BL_BAR_H == 28 && BL_VIEW_X == 134 && BL_VIEW_W == 186);   // the 213/26/296 maths above
}

TEST(emuscripts_grid_drag_snaps_to_whole_rows) {   // the 70 px scroll drags used by bui_tabs / builder_sym
    int n_fuel = bl_cat_parts(CAT_FUEL, (int[P_COUNT]){ 0 }, P_COUNT), n_aero = bl_cat_parts(CAT_AERO, (int[P_COUNT]){ 0 }, P_COUNT);
    CHECK_NEAR(bl_grid_snap_scroll(70.0f, n_aero), 82.0f, 0.01);   // AERO: 17 parts, 6 rows, 2 hidden = 82 max
    CHECK_NEAR(bl_grid_snap_scroll(70.0f, n_fuel), 82.0f, 0.01);
    CHECK(bl_grid_gesture(0, -70) == BLG_SCROLL && bl_grid_gesture(177, -8) == BLG_PULL);
}

TEST(emuscripts_docking_ports_show_without_scrolling) {   // dock_parts.txt drags an empty area: nothing to scroll in COUPLING
    int ids[P_COUNT], n = bl_cat_parts(CAT_COUPLING, ids, P_COUNT), k, ports = 0;
    for (k = 0; k < n; k++) if (strstr(g_parts[ids[k]].name, "Dock") && k < 12) ports++;
    CHECK_MSG(ports == 2, "%d docking ports on the first four COUPLING rows", ports);
    CHECK(bl_grid_max_scroll(n) == 0.0f);
}

TEST(emuscripts_missing_script_fails_not_passes) {
    Op ops[4];
    CHECK(parse("no_such_script_auemu.txt", ops, 4) == -1);
}

TEST(emuscripts_main_menu_flow) {
    script_is("menu_flow.txt", "D3 D1 D1 D1 D1 D2 mm:4");   // BUILD -> LOAD -> MULTIPLAYER -> SETTINGS; last tap = SETTINGS button
}

TEST(emuscripts_builder_scripts) {
    script_is("pil_pics.txt", "mbtn mrow:7 site:2 site:OK mbtn mrow:2 starter:2 bar:6");   // menu, CHANGE LAUNCH SITE, PAD 3, OK, LOAD, LANDER, GO
    script_is("builder_sym.txt", "strip:0 tab:AERO scroll:AERO:10 pull:AERO:Fin strip:0 pull:AERO:Fin");
    script_is("bui_tabs.txt", "tab:COMMAND tab:FUEL scroll:FUEL:10 tab:ENGINES tab:COUPLING tab:AERO tab:UTILITY scroll:UTILITY:10 tab:POWER tab:MINING tab:POWER cell:POWER:Sun_Tile tab:MINING cell:MINING:Ore_Drill");
    script_is("builder_build.txt", "tab:COMMAND cell:COMMAND:Acorn_Pod pull:COMMAND:Acorn_Pod");
    script_is("dock_parts.txt", "tab:COUPLING empty:COUPLING empty:COUPLING");
    script_is("builder_menu.txt", "mbtn mrow:5 mrow:0 mbtn mrow:5 mbtn mrow:4 mbtn mrow:1 mbtn mrow:2 mbtn mrow:3 mno mbtn mrow:6");
    script_is("builder_launch.txt", "bar:6 mbtn mrow:1 slot:0 mbtn mrow:3 myes mbtn mrow:2 slot:0 bar:6");
    script_is("fix_builder.txt", "mbtn mrow:5 mbtn mrow:1 slot:0 slot:0 mbtn mrow:1 slot:1 mbtn mrow:2 slot:2 mbtn mrow:1 slot:2");
}

TEST(emuscripts_flight_scripts) {
    script_is("hud_buttons.txt", "hud:SLIDER hud:SLIDER hud:SAS hud:SAS mode:1 hud:RCS hud:RCS hud:TAB1 hud:TAB0 hud:ZIN hud:ZOUT hud:VIEW hud:WARPUP hud:WARPDN hud:STAGE hud:MAP hud:MAP hud:PAUSE");
    script_is("chute_deploy.txt", "hud:TAB1 sys:0 hud:TAB1 sys:0");
    script_is("ladder_climb.txt", "bar:6 hud:EVA");
    script_is("fuel_line.txt", "hud:STAGE");
    script_is("fair_deploy.txt", "bar:6 hud:STAGE hud:STAGE");
    script_is("drill_dig.txt", "bar:6");
    script_is("bugs_flag.txt", "hud:FLAG hud:FLAG");
    script_is("bugs_pods.txt", "bar:6 hud:POD hud:EVA2");
    script_is("fui_bottom.txt", "hud:TAB1 hud:TAB0 mode:0 mode:1 mode:2 mode:3 mode:4 mode:5 hud:SAS D1 hud:RCS hud:RCS bar:6 hud:TAB1 sys:0 sys:1 sys:2 sys:3 sys:4 sys:5 sys:6 sys:7 hud:RCS hud:TAB0 hud:EVA hud:TAB1");
    script_is("lay_flight.txt", "hud:TAB1 hud:TAB0 hud:RCS mode:1 hud:TAB1 hud:TAB0 map:BODIES list:* map:CRAFTS map:CRAFTS map:AUTO");
    script_is("lay_flight_big.txt", "hud:TAB1 hud:TAB0 hud:RCS mode:1 hud:TAB1 hud:TAB0 map:BODIES list:* map:CRAFTS map:CRAFTS map:AUTO");
    script_is("lay_flight_dim.txt", "hud:TAB1 hud:TAB0 hud:RCS mode:1 hud:TAB1 hud:TAB0 map:BODIES list:* map:CRAFTS map:CRAFTS map:AUTO");
    script_is("lay_flight_left.txt", "hud:TAB1 hud:TAB0 hud:RCS mode:1 hud:TAB1 hud:TAB0 map:BODIES list:* map:CRAFTS map:CRAFTS map:AUTO");
    script_is("lay_flight_all.txt", "hud:TAB1 hud:TAB0 hud:RCS mode:1 hud:TAB1 hud:TAB0 map:BODIES list:* map:CRAFTS map:CRAFTS map:FOCUS");   // FOCUS: kept as written, intent unconfirmed
}

TEST(emuscripts_autopilot_and_map_scripts) {   // settings 4 DDOWN = DEBUG MENU, pause 8 DDOWN = DEBUG, AUTOPILOT toggle, then the map
    script_is("autopilot_moon.txt", "D4 D8 dbg:AUTOPILOT map:BODIES list:MOON map:AUTO D4");
    script_is("autopilot_mars.txt", "D4 D8 dbg:AUTOPILOT map:BODIES list:MARS map:AUTO D4");
    script_is("map_fly.txt", "D4 D8 dbg:AUTOPILOT map:BODIES list:MOON map:AUTO map:AUTO");
    script_is("dock_ap.txt", "D4 D8 dbg:AUTOPILOT map:DOCK free free free free map:PREV");
}

TEST(emuscripts_debug_menu_ui_counts) {   // D1 = Earth -> Moon (then DRIGHT = LAND), D1 again = Moon -> Mars (DRIGHT = VIEW); last tap = ORBIT row
    script_is("debug_menu_ui.txt", "D4 D8 D1 D8 D1 dbg:ORBIT D4");
    CHECK(BODY_EARTH + 1 == BODY_MOON && BODY_MOON + 1 == BODY_MARS);
}

TEST(emuscripts_parts_each_picks_exist) {   // parts_each.txt is generated: every `cmd bp_pick N` must still be a part of some tab
    char p[160], ln[200]; FILE *f; int picks = 0, n, id, c, stale = 0;
    snprintf(p, sizeof p, "%s/parts_each.txt", sdir());
    f = fopen(p, "r");
    CHECK_MSG(f != NULL, "parts_each.txt missing");
    if (!f) return;
    while (fgets(ln, sizeof ln, f)) {
        int ids[P_COUNT], k, found = 0;
        if (sscanf(ln, "cmd bp_pick %d", &id) != 1) continue;
        picks++;
        for (c = 0; c < CAT_COUNT && !found; c++) {
            bl_set_legacy(1);
            n = bl_cat_parts(c, ids, P_COUNT);
            for (k = 0; k < n; k++) if (ids[k] == id) found = 1;
        }
        bl_set_legacy(0);
        if (!found) { stale++; CHECK_MSG(0, "parts_each.txt picks id %d, which is in no category", id); }
    }
    fclose(f);
    CHECK(picks > 90 && stale == 0);
}
