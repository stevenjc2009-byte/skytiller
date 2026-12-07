// worldsave.c - slot files on the SD card; the format lives in worldsave_fmt.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "worldsave.h"
#include "worldsave_fmt.h"
#include "continue_load.h"
#include "../sim/blueprint.h"
#include "../sim/launchsite.h"
#include "../sim/terrain.h"
#include "../platform/log.h"
#include "../platform/save.h"
#ifdef __3DS__
#include "../platform/timing.h"
#include "../ui/ui.h"
#include "flight.h"
#endif

// Folder of the slot files (host tests point it at a scratch folder).
static char s_slotDir[64] = GAME_WORLD_DIR;

const char *worldsave_slot_label(int slot) {
    static const char *const n[WORLDSAVE_FILES] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "AUTO", "QUICK" };
    return slot >= 0 && slot < WORLDSAVE_FILES ? n[slot] : "?";
}

static void slot_path(int slot, char *out, size_t n) {
    if (slot == WORLDSAVE_AUTO) snprintf(out, n, "%s/auto.sav", s_slotDir);
    else if (slot == WORLDSAVE_QUICK) snprintf(out, n, "%s/quick.sav", s_slotDir);
    else snprintf(out, n, "%s/slot%d.sav", s_slotDir, slot);
}

void worldsave_path(int slot, char *out, size_t n) { slot_path(slot, out, n); }

// What this run knows of each slot: SLOT_UNKNOWN (ask the card), SLOT_EMPTY, SLOT_TAKEN.
// worldsave_slot_used() answers from it: the file opens it replaces cost 73 ms in one frame
// (emulator, measured, new-flight SAVE). Set only from what the game itself did or read;
// the save worker runs jobs in order and save_pump calls back in order, so the last word wins.
// After a delete it goes back to unknown (a .bak that would not go must still count).
enum { SLOT_UNKNOWN, SLOT_EMPTY, SLOT_TAKEN };
static unsigned char s_slotState[WORLDSAVE_FILES];   // all SLOT_UNKNOWN at boot

#ifdef __3DS__
// The SD write runs on the save worker (platform/save.c): a pressed SAVE stalled the frame
// 40-350 ms. The slot is marked saved at once; a failed write puts the old marks back.
static int s_prevSlot = -1, s_markSlot = -1;
static double s_prevTime = -1.0, s_markTime = -1.0;

static void save_done(bool ok, int slot) {
    log_printf("worldsave: save slot %d %s", slot, ok ? "ok" : "FAILED");
    if (slot >= 0 && slot < WORLDSAVE_FILES) s_slotState[slot] = ok ? SLOT_TAKEN : SLOT_UNKNOWN;
    if (ok) cont_note_saved(slot);   // main menu CONTINUE: this one is now the newest
    // "SAVED TO SLOT n" was shown when the write was queued: a card that is full or pulled says so here, not just in the log.
    if (!ok) flight_msg(slot == WORLDSAVE_AUTO ? "AUTOSAVE FAILED" : slot == WORLDSAVE_QUICK ? "QUICKSAVE FAILED" : "SAVE FAILED", UI_BAD);
    if (!ok && slot < WORLDSAVE_SLOTS && g_game.worldSlot == s_markSlot && g_game.savedTime == s_markTime) {
        g_game.worldSlot = s_prevSlot;
        g_game.savedTime = s_prevTime;
    }
}
#endif

int worldsave_save(int slot) {
    if (slot < 0 || slot >= WORLDSAVE_FILES) return -1;
    if (g_game.online) return -1;   // a shared world is never a single player save
    int manual = slot < WORLDSAVE_SLOTS;   // AUTO / QUICK leave worldSlot and savedTime alone
#ifdef __3DS__
    double t0 = timing_seconds();   // encode + queue cost on the main thread (the SD write is on the worker)
#endif
    // The design flown (REVERT relaunches it), not whatever the builder holds now.
    const Craft *bp = g_game.launched.nparts > 0 ? &g_game.launched : &g_game.blueprint;
    size_t n = wsfmt_encoded_size(&g_game.world, bp);
    void *buf = n ? malloc(n) : NULL;
    if (!buf) return -1;
    int rc = -1;
    if (wsfmt_encode(&g_game.world, bp, g_game.bpName, buf, n) == n) {
        char path[96];
        slot_path(slot, path, sizeof path);
#ifdef __3DS__
        if (manual) {
            s_prevSlot = g_game.worldSlot;
            s_prevTime = g_game.savedTime;
        }
        rc = save_write_async(path, buf, n, save_done, slot) > 0 ? 0 : -1;   // owns buf now
        buf = NULL;
        if (rc == 0) {
            s_slotState[slot] = SLOT_TAKEN;
            if (manual) {
                g_game.worldSlot = s_markSlot = slot;
                g_game.savedTime = s_markTime = g_game.world.time;   // nothing to lose until it flies on
            }
            log_printf("worldsave: slot %d queued, %u bytes, main thread %.1f ms", slot, (unsigned)n,
                       (timing_seconds() - t0) * 1000.0);
        } else {
            log_printf("worldsave: save slot %d FAILED", slot);
        }
#else
        rc = save_write_file(path, buf, n) ? 0 : -1;
        s_slotState[slot] = rc == 0 ? SLOT_TAKEN : SLOT_UNKNOWN;
        if (rc == 0 && manual) {
            g_game.worldSlot = slot;
            g_game.savedTime = g_game.world.time;   // nothing to lose until it flies on
        }
        log_printf("worldsave: save slot %d %s", slot, rc == 0 ? "ok" : "FAILED");
#endif
    }
    free(buf);
    return rc;
}

int worldsave_flight_unsaved(void) {
    // World time only moves while the flight runs (it is >= 0; a new flight has
    // savedTime -1), so any change since the last save / load shows as another time.
    return g_game.flightActive && g_game.world.time != g_game.savedTime;
}

int worldsave_load(int slot) {
    if (slot < 0 || slot >= WORLDSAVE_FILES) return -1;
    char path[96];
    slot_path(slot, path, sizeof path);
    size_t n = 0;
    void *buf = save_read_file(path, &n);
    if (!buf) return -1;
    int r = worldsave_load_buf(slot, buf, n);
    free(buf);
    return r;
}

int worldsave_load_buf(int slot, const void *buf, size_t n) {
    if (g_game.online) return -1;   // never over a shared world (a read asked for before the session began)
    if (slot < 0 || slot >= WORLDSAVE_FILES || !buf) return -1;
    World *w = (World *)malloc(sizeof(World));
    if (!w) return -1;
    Craft bp;
    int r = wsfmt_decode(buf, n, w, &bp, NULL);   // the stored design name is not used
    if (r != WSF_OK) {
        log_printf("worldsave: slot %d refused (%d)", slot, r);
        free(w);
        return -1;
    }
    // The builder's design (blueprint, bpName) is the player's work: loading a flight
    // never replaces it. REVERT relaunches the design this flight was flown with.
    // Part sizes can change between versions (2026-12-02: engines and legs got taller):
    // re-stack every craft on its nodes so nothing overlaps; a no-op when sizes match.
    for (int i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w->crafts[i].alive && craft_relayout(&w->crafts[i]))
            log_printf("worldsave: craft %d re-stacked", i);
    if (bp.nparts > 0) blueprint_layout(&bp);
    if (!wsfmt_valid(w, &bp)) {   // the re-stack rebuilds mass / inertia from the parts: absurd part positions overflow them
        log_printf("worldsave: slot %d refused (re-stacked state not finite)", slot);
        free(w);
        return -1;
    }
    w->serial = world_new_serial();
    g_game.world = *w;
    launchsite_set_ground(w, 0);   // the ground this flight was saved on
    g_game.launched = bp;
    g_game.flightActive = 1;
    g_game.worldSlot = slot < WORLDSAVE_SLOTS ? slot : -1;   // AUTO / QUICK: SAVE picks a manual slot
    g_game.savedTime = g_game.world.time;
    free(w);
    log_printf("worldsave: loaded slot %d", slot);
    return 0;
}

// True if the slot file (or its .bak) is on the card, readable or not.
static int slot_file_exists(const char *path) {
    char bak[100];
    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(bak, sizeof bak, "%s.bak", path);
        f = fopen(bak, "rb");
    }
    if (f) fclose(f);
    return f != NULL;
}

// wsfmt_peek result r (not WSF_OK) of a slot, found = a file or .bak is there -> the answer.
static int info_from_peek(int slot, int r, int found, char *desc, int descLen) {
    if (!found) return -1;
    // A file is there but cannot be read: never report it as empty, so nothing
    // saves over it unasked. An older/newer version is not "damaged".
    if (r == WSF_VERSION || r == WSF_SIZES) {
        snprintf(desc, (size_t)descLen, "OLD VERSION - CANNOT LOAD");
        log_printf("worldsave: slot %d other version (%d)", slot, r);
        return WORLDSAVE_OLDVER;
    }
    snprintf(desc, (size_t)descLen, "DAMAGED SAVE - CANNOT LOAD");
    log_printf("worldsave: slot %d damaged (%d)", slot, r);
    return WORLDSAVE_DAMAGED;
}

int worldsave_info(int slot, char *desc, int descLen) {
    if (slot < 0 || slot >= WORLDSAVE_FILES || !desc || descLen <= 0) return -1;
    char path[96];
    slot_path(slot, path, sizeof path);
    size_t n = 0;
    void *buf = save_read_file(path, &n);
    int r = buf ? wsfmt_peek(buf, n, desc, descLen) : WSF_SHORT;
    free(buf);
    int res = r == WSF_OK ? 0 : info_from_peek(slot, r, slot_file_exists(path), desc, descLen);
    s_slotState[slot] = res != -1 ? SLOT_TAKEN : SLOT_EMPTY;
    return res;
}

int worldsave_info_buf(int slot, const void *buf, size_t n, bool found, char *desc, int descLen) {
    if (slot < 0 || slot >= WORLDSAVE_FILES || !desc || descLen <= 0) return -1;
    int r = buf ? wsfmt_peek(buf, n, desc, descLen) : WSF_SHORT;
    int res = r == WSF_OK ? 0 : info_from_peek(slot, r, found || buf != NULL, desc, descLen);
    s_slotState[slot] = res != -1 ? SLOT_TAKEN : SLOT_EMPTY;   // buf = this slot as read just now
    return res;
}

int worldsave_read_async(int slot, SaveReadFn done, int user) {
    if (slot < 0 || slot >= WORLDSAVE_FILES) return 0;
    char path[96];
    slot_path(slot, path, sizeof path);
    return save_read_async(path, done, user);
}

static int s_prefetching;   // bit i: a prefetch read of slot i is queued

// Save worker -> save_pump: the prefetch read of slot `slot`; info_buf records what it found.
static void prefetch_done(void *data, size_t size, bool found, int slot) {
    char desc[80];
    if (slot >= 0 && slot < WORLDSAVE_FILES) {
        s_prefetching &= ~(1 << slot);
        worldsave_info_buf(slot, data, size, found, desc, (int)sizeof desc);
    }
    free(data);
}

void worldsave_prefetch_slots(void) {
    for (int i = 0; i < WORLDSAVE_FILES; i++) {
        if (s_slotState[i] != SLOT_UNKNOWN || (s_prefetching & (1 << i))) continue;
        s_prefetching |= 1 << i;   // before queuing: on the host the callback runs at once
        if (!worldsave_read_async(i, prefetch_done, i)) s_prefetching &= ~(1 << i);
    }
}

int worldsave_slot_used(int slot) {
    if (slot < 0 || slot >= WORLDSAVE_FILES) return -1;
    char path[96];
    slot_path(slot, path, sizeof path);
    // A queued write may not be on the card yet, a queued delete may not be done: taken.
    if (save_pending(path)) return 1;
    if (s_slotState[slot] == SLOT_UNKNOWN)
        s_slotState[slot] = slot_file_exists(path) ? SLOT_TAKEN : SLOT_EMPTY;
    return s_slotState[slot] == SLOT_TAKEN;
}

#ifdef __3DS__
// The delete job is over: whatever a read made of the slot meanwhile is stale; read it again.
static void delete_done(bool ok, int slot) {
    (void)ok;
    if (slot < 0 || slot >= WORLDSAVE_FILES) return;
    s_slotState[slot] = SLOT_UNKNOWN;
    worldsave_prefetch_slots();
}
#endif

int worldsave_delete(int slot) {
    if (slot < 0 || slot >= WORLDSAVE_FILES) return -1;
    char path[96];
    slot_path(slot, path, sizeof path);
    if (g_game.worldSlot == slot) g_game.worldSlot = -1;
    s_slotState[slot] = SLOT_UNKNOWN;   // save_pending covers the queued delete; after it, ask the card
#ifdef __3DS__
    // Removes path, .bak and .tmp on the save worker; save_job_status(save_last_job())
    // says when it is over and whether anything was removed.
    return save_remove_async(path, delete_done, slot) > 0 ? 0 : -1;
#else
    char alt[100];
    int ok = remove(path) == 0;   // only a .bak may be left after a cut-off save
    snprintf(alt, sizeof alt, "%s.bak", path);
    ok |= remove(alt) == 0;
    snprintf(alt, sizeof alt, "%s.tmp", path);
    ok |= remove(alt) == 0;
    return ok ? 0 : -1;
#endif
}
