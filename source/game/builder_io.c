// builder_io.c - design slots (GAME_CRAFT_DIR/slotN.txt, 9 slots, auto names
// "CRAFT N") and the builder's autotest commands:
//   bp_pick DEF      pick a part (name, sprite name or index)
//   bp_drop X Y      move the ghost to local (X,Y) metres and attach it there
//   bp_select X Y    select the part at local (X,Y) (-1 if none)
//   bp_where X Y     log the bottom-screen pixel of local (X,Y)
//   bp_carry X Y PX PY  hold the part at local (X,Y) on the stylus at pixel (PX,PY)
//   bp_carry_end     let go of it there
//   bp_sym 0|1       symmetry off/on
//   bp_cat N         open category tab N
//   bp_clear         clear the design
//   bp_stats         log mass, parts, height, stages, dv/twr, view camera
//   bp_autosave 0|1  restore crafts/autosave.txt on entering the builder (off in autotest)
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "builder.h"
#include "game.h"
#include "../sim/blueprint.h"
#include "../sim/blueprint_join.h"
#include "../sim/starters.h"
#include "../platform/autotest.h"
#include "../platform/log.h"
#include "../platform/save.h"

void bld_slot_path(int slot, char *out, int len) {
    snprintf(out, (size_t)len, "%s/slot%d.txt", GAME_CRAFT_DIR, slot + 1);
}

// Saved names store spaces as '_' (the file format is word-based): copy with spaces back.
static void space_name(char *dst, size_t len, const char *src) {
    snprintf(dst, len, "%s", src);
    for (char *c = dst; *c; c++)
        if (*c == '_') *c = ' ';
}

void bld_refresh_slot(int k) {
    static Craft tmp;   // big: keep it off the stack
    char path[64];
    save_flush();   // a queued design save must be on the card before it is read back
    {
        bld_slot_path(k, path, (int)sizeof path);
        if (blueprint_load(&tmp, path) == 0) {
            space_name(g_bld.slotName[k], sizeof g_bld.slotName[k], tmp.name);
            g_bld.slotParts[k] = tmp.nparts;
        } else {
            // A file that is there but will not load is DAMAGED, never EMPTY:
            // saving over it asks first, like any used slot.
            char tmpPath[72];
            FILE *f = fopen(path, "r");
            if (!f) {
                snprintf(tmpPath, sizeof tmpPath, "%s.tmp", path);
                f = fopen(tmpPath, "r");
            }
            if (!f) {
                snprintf(tmpPath, sizeof tmpPath, "%s.bak", path);
                f = fopen(tmpPath, "r");
            }
            g_bld.slotName[k][0] = 0;
            g_bld.slotParts[k] = f ? BLD_SLOT_DAMAGED : -1;
            if (f) {
                fclose(f);
                log_printf("builder: slot %d damaged", k + 1);
            }
        }
    }
}

void bld_scan_slots(void) {
    for (int k = 0; k < BLD_SLOTS; k++) bld_refresh_slot(k);
}

// Hash of what makes up the design (not the derived positions), to tell unsaved edits.
static unsigned design_hash(const Craft *bp) {
    unsigned h = 2166136261u;
    int loose = bpj_pieces(bp, NULL) > 1;
    for (int i = 0; i < bp->nparts; i++) {
        const Part *p = &bp->parts[i];
        unsigned v[9] = { p->def, (unsigned)(p->parent + 1), p->attach, p->flip,
                          (unsigned)(p->stage + 1), (unsigned)(int)(p->attOff * 1000.0f),
                          (unsigned)(int)(p->sizeW * 1000.0f), (unsigned)(int)(p->sizeH * 1000.0f),
                          (unsigned)(int)(p->emptyFrac * 1000.0f) };
        for (int k = 0; k < 9; k++) h = (h ^ v[k]) * 16777619u;
        if (p->paint) h = (h ^ p->paint) * 16777619u;
        if (p->parent < 0 && loose) {   // where a piece that is not joined on stands
            h = (h ^ (unsigned)(int)lroundf(p->x * 100.0f)) * 16777619u;
            h = (h ^ (unsigned)(int)lroundf(p->y * 100.0f)) * 16777619u;
        }
    }
    return h;
}

int bld_design_dirty(void) {
    return g_game.blueprint.nparts > 0 && design_hash(&g_game.blueprint) != g_bld.cleanHash;
}

#define AUTOSAVE_PATH GAME_CRAFT_DIR "/autosave.txt"   // not slotN.txt, so no slot can clash

// The design as blueprint_save() writes it (blueprint_io.c, same text format), into a
// malloc'd buffer, so the SD write itself can go to the save worker. `name` overrides
// bp->name when not NULL. Returns the buffer (caller owns it) or NULL.
static char *encode_design(const Craft *bp, const char *name, size_t *len) {
    char nm[sizeof bp->name];
    snprintf(nm, sizeof nm, "%s", name ? name : bp->name);
    for (int i = 0; nm[i]; i++)
        if (nm[i] == ' ' || nm[i] == '\n' || nm[i] == '\t') nm[i] = '_';
    size_t cap = 96 + sizeof nm + (size_t)bp->nparts * 128, n;
    char *buf = (char *)malloc(cap);
    if (!buf) return NULL;
    int ver = blueprint_text_ver(bp);
    n = (size_t)snprintf(buf, cap, "SKYTILLER_CRAFT %d\nname %s\nparts %d\n", ver,
                         nm[0] ? nm : "ROCKET", bp->nparts);
    for (int i = 0; i < bp->nparts && n < cap; i++)
        n += (size_t)blueprint_part_line(buf + n, cap - n, &bp->parts[i], ver);
    if (n >= cap) { free(buf); return NULL; }
    *len = n;
    return buf;
}

static void autosave_done(bool ok, int parts) {
    log_printf("builder: autosave %d parts rc=%d", parts, ok ? 0 : -1);
}

// Autotest builds skip the autosave restore (scripts expect an empty builder) unless a
// script turns it on with "cmd bp_autosave 1" (tools/emu/gaps_autosave.txt).
static int s_autosaveTest;
int bld_autosave_restore_on(void) { return s_autosaveTest; }

void bld_autosave_save(void) {
    if (g_game.blueprint.nparts == 0) {
        // a deliberately emptied builder must not bring the old one back
        save_remove_async(AUTOSAVE_PATH, NULL, 0);
        log_printf("builder: autosave cleared");
        return;
    }
    size_t n = 0;
    char *buf = encode_design(&g_game.blueprint, NULL, &n);
    if (!buf || !save_write_async(AUTOSAVE_PATH, buf, n, autosave_done, g_game.blueprint.nparts))
        log_printf("builder: autosave %d parts rc=-1", g_game.blueprint.nparts);
}

int bld_autosave_load(void) {
    static Craft tmp;
    save_flush();   // the autosave written on leaving may still be queued
    if (blueprint_load(&tmp, AUTOSAVE_PATH) != 0 || tmp.nparts == 0) return 0;
    g_game.blueprint = tmp;
    space_name(g_game.bpName, sizeof g_game.bpName, tmp.name);
    g_bld.cleanHash = 0;   // never saved to a slot: LOAD must ask before replacing it
    log_printf("builder: autosave restored, %d parts", tmp.nparts);
    return 1;
}

// Design saves in flight on the save worker, per slot: the design hash and part count
// as queued, so the finished save marks the design clean only if it was not edited since.
static unsigned s_pendHash[BLD_SLOTS];
static int s_pendParts[BLD_SLOTS];

static void slot_save_done(bool ok, int slot) {
    Craft *bp = &g_game.blueprint;
    log_printf("builder: slot %d written rc=%d", slot + 1, ok ? 0 : -1);
    if (ok) {
        snprintf(g_bld.slotName[slot], sizeof g_bld.slotName[slot], "CRAFT %d", (slot + 1) % 10);
        g_bld.slotParts[slot] = s_pendParts[slot];
        if (bp->nparts > 0 && design_hash(bp) == s_pendHash[slot]) {
            snprintf(bp->name, sizeof bp->name, "CRAFT_%d", (slot + 1) % 10);
            snprintf(g_game.bpName, sizeof g_game.bpName, "CRAFT %d", slot + 1);
            g_bld.cleanHash = s_pendHash[slot];
        }
    }
    bld_toast(ok ? "DESIGN SAVED" : "SAVE FAILED", !ok);
}

// The file is written on the save worker (platform/save.c): "SAVING..." shows until it is
// on the card, then slot_save_done() says DESIGN SAVED / SAVE FAILED. Returns 0 if queued.
int bld_save_slot(int slot) {
    Craft *bp = &g_game.blueprint;
    char path[64], name[16];
    if (bp->nparts == 0) { bld_toast("NOTHING TO SAVE", 1); return -1; }
    snprintf(name, sizeof name, "CRAFT_%d", (slot + 1) % 10);
    bld_slot_path(slot, path, (int)sizeof path);
    size_t n = 0;
    char *buf = encode_design(bp, name, &n);
    s_pendHash[slot] = design_hash(bp);
    s_pendParts[slot] = bp->nparts;
    int rc = buf && save_write_async(path, buf, n, slot_save_done, slot) ? 0 : -1;
    bld_toast(rc == 0 ? "SAVING..." : "SAVE FAILED", rc != 0);
    log_printf("builder: save slot %d -> %s rc=%d", slot + 1, path, rc);
    return rc;
}

// QR import (builder_qr.c): the scanned design, under its own name, into a slot. The working
// design is not touched. The slot list shows it once it is on the card.
static char s_impName[BLD_SLOTS][16];
static int s_impParts[BLD_SLOTS];

static void import_done(bool ok, int slot) {
    log_printf("builder: qr import slot %d written rc=%d", slot + 1, ok ? 0 : -1);
    if (ok) {
        snprintf(g_bld.slotName[slot], sizeof g_bld.slotName[slot], "%s", s_impName[slot]);
        g_bld.slotParts[slot] = s_impParts[slot];
    }
    bld_toast(ok ? "DESIGN ADDED" : "SAVE FAILED", !ok);
}

int bld_import_slot(int slot, const Craft *bp) {
    char path[64];
    size_t n = 0;
    bld_slot_path(slot, path, (int)sizeof path);
    char *buf = encode_design(bp, NULL, &n);
    space_name(s_impName[slot], sizeof s_impName[slot], bp->name);
    s_impParts[slot] = bp->nparts;
    int rc = buf && save_write_async(path, buf, n, import_done, slot) ? 0 : -1;
    bld_toast(rc == 0 ? "SAVING..." : "SAVE FAILED", rc != 0);
    log_printf("builder: qr import %s (%d parts) -> slot %d rc=%d", bp->name, bp->nparts, slot + 1, rc);
    return rc;
}

// bp becomes the working design, exactly as it stands (its own stages and name).
void bld_load_craft(const Craft *bp) {
    bld_undo_clear();   // a different design: its history is gone
    g_game.blueprint = *bp;
    space_name(g_game.bpName, sizeof g_game.bpName, g_game.blueprint.name);
    bld_toast("DESIGN LOADED", 0);
    g_bld.sel = -1;
    g_bld.picked = -1;        // a ghost aimed at the old design must not drop on this one
    g_bld.ghostOn = 0;
    g_bld.manualStages = 1;   // keep the stages stored in the file
    g_bld.nStages = 0;        // rows come from this design's stages
    g_bld.selStage = -1;
    bld_reset_view();
    bld_after_edit();
    g_bld.cleanHash = design_hash(&g_game.blueprint);
}

int bld_load_slot(int slot) {
    char path[64];
    save_flush();   // never read a design file a queued save is still writing
    bld_slot_path(slot, path, (int)sizeof path);
    static Craft loaded;   // read aside: a bad file must not wipe the design on screen (big: off the stack)
    if (slot >= BLD_SLOTS) {   // a built-in design
        if (!starter_build(slot - BLD_SLOTS, &loaded)) return -1;
        bld_load_craft(&loaded);
        log_printf("builder: built-in %s loaded, %d parts", loaded.name, loaded.nparts);
        return 0;
    }
    int rc = blueprint_load(&loaded, path);
    if (rc != 0) {
        bld_toast("LOAD FAILED", 1);
        log_printf("builder: load slot %d rc=%d, design kept", slot + 1, rc);
        return rc;
    }
    bld_load_craft(&loaded);
    log_printf("builder: load slot %d rc=%d parts=%d", slot + 1, rc, g_game.blueprint.nparts);
    return rc;
}

void bld_log_stats(void) {
    const Craft *bp = &g_game.blueprint;
    log_printf("bp_stats: parts=%d mass=%.0fkg height=%.2fm stages=%d dv=%.0f crew=%d",
               bp->nparts, (double)g_bld.mass, (double)g_bld.height, g_bld.nst,
               (double)g_bld.dvTotal, craft_seats(bp));
    for (int s = 0; s < g_bld.nst; s++)
        log_printf("bp_stats: stage %d dv=%.0f twr=%.2f", s + 1, (double)g_bld.dv[s],
                   (double)g_bld.twr[s]);
    for (int i = 0; i < bp->nparts; i++) {
        const Part *p = &bp->parts[i];
        log_printf("bp_part %d %s par=%d att=%d x=%.2f y=%.2f st=%d fl=%d", i,
                   g_parts[p->def].sprite, p->parent, p->attach, (double)p->x, (double)p->y,
                   p->stage, p->flip);
    }
    log_printf("bp_view: scale=%.2f pos=%.2f,%.2f sym=%d sel=%d", (double)g_bld.botCam.scale,
               g_bld.botCam.pos.x, g_bld.botCam.pos.y, g_bld.sym, g_bld.sel);
}

static int two_floats(const char *s, float *a, float *b) {
    return sscanf(s, "%f %f", a, b) == 2;
}

static bool bld_cmd(const char *text) {
    float x, y;
    if (strncmp(text, "bp_pick ", 8) == 0) {
        int d = bl_find_part(text + 8);
        g_bld.picked = d;
        g_bld.hover = d;
        g_bld.ghostOn = 0;
        bld_select(-1);   // as a real grid tap: the picked part's card shows, not the old selection
        if (d >= 0 && bl_cat_visible((int)g_parts[d].cat)) g_bld.cat = (int)g_parts[d].cat;   // never a hidden tab
        log_printf("bp_pick %s -> %d", text + 8, d);
        return true;
    }
    if (strncmp(text, "bp_drop ", 8) == 0 && two_floats(text + 8, &x, &y)) {
        bld_ghost_at(x, y);
        int ok = bld_drop();
        log_printf("bp_drop %.2f %.2f -> %s, parts=%d", (double)x, (double)y, ok ? "ok" : "FAIL",
                   g_game.blueprint.nparts);
        return true;
    }
    if (strncmp(text, "bp_select ", 10) == 0 && two_floats(text + 10, &x, &y)) {
        bld_select(bld_pick(x, y));
        log_printf("bp_select -> %d", g_bld.sel);
        return true;
    }
    // A script cannot take a picture while the stylus is down, so these hold a drag still:
    // bp_carry takes the part at local (X,Y) on the stylus at bottom-screen (PX,PY), the same
    // calls a real drag makes; bp_carry_end lets go there (drop / delete / return).
    if (strncmp(text, "bp_carry ", 9) == 0) {
        int px, py;
        if (sscanf(text + 9, "%f %f %d %d", &x, &y, &px, &py) != 4) return false;
        Vec2f at = camera_to_screen(&g_bld.botCam, v2d((double)x, (double)y));
        g_bld.downX = (int)at.x;
        g_bld.downY = (int)at.y;
        bld_carry_start(bld_pick(x, y));
        if (g_bld.carrying) bld_carry_move(px, py);
        log_printf("bp_carry -> carrying %d over delete %d", g_bld.carrying, g_bld.overDel);
        return true;
    }
    if (strcmp(text, "bp_carry_end") == 0) { bld_carry_end(1); return true; }
    if (strncmp(text, "bp_where ", 9) == 0 && two_floats(text + 9, &x, &y)) {
        Vec2f p = camera_to_screen(&g_bld.botCam, v2d((double)x, (double)y));
        log_printf("bp_where %.2f %.2f -> px %.0f %.0f", (double)x, (double)y, (double)p.x,
                   (double)p.y);
        return true;
    }
    if (strncmp(text, "bp_sym ", 7) == 0) {
        g_bld.sym = atoi(text + 7) != 0;
        return true;
    }
    if (strncmp(text, "bp_cat ", 7) == 0) {
        int c = atoi(text + 7);
        if (bl_cat_visible(c)) { g_bld.cat = c; g_bld.scroll = 0.0f; }
        return true;
    }
    if (strcmp(text, "bp_undo") == 0) { bld_undo(); return true; }
    if (strcmp(text, "bp_redo") == 0) { bld_redo(); return true; }
    if (strncmp(text, "bp_size ", 8) == 0 && two_floats(text + 8, &x, &y)) { bld_size_set(x, y); return true; }
    if (strncmp(text, "bp_fill ", 8) == 0) { bld_size_fill((float)atof(text + 8) / 100.0f); return true; }
    if (strncmp(text, "bp_size_step ", 13) == 0 && two_floats(text + 13, &x, &y)) {
        bld_size_step((int)x, (int)y);   // the same step a - / + button makes
        return true;
    }
    if (strcmp(text, "bp_clear") == 0) { bld_clear(); return true; }
    if (strcmp(text, "bp_stats") == 0) { bld_log_stats(); return true; }
    if (strncmp(text, "bp_autosave ", 12) == 0) {
        s_autosaveTest = atoi(text + 12) != 0;
        log_printf("bp_autosave %d", s_autosaveTest);
        // The builder is already open (this handler is registered on the first entry): restore
        // now, as entering an empty builder does, so a fresh boot can show the design survived.
        if (s_autosaveTest && g_game.blueprint.nparts == 0 && bld_autosave_load()) {
            bld_toast("RESTORED YOUR LAST DESIGN", 0);
            g_bld.manualStages = 1;   // keep the stages stored in the file
            g_bld.nStages = 0;
            g_bld.selStage = -1;
            bld_after_edit();
        }
        return true;
    }
    return false;
}

void bld_register_cmds(void) {
    autotest_set_cmd_handler(bld_cmd);
}
