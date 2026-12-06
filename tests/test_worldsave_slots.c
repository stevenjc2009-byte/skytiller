// test_worldsave_slots.c - worldsave.c (slot save / load into g_game) on the host:
// the SD card calls are replaced by one in-memory file. Loading a flight must leave
// the builder's design alone and mark the flight as saved.
#include <stdarg.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "worldsave_fixture.h"
#include "../source/game/worldsave.c"

GameState g_game;

static unsigned char *s_file;
static size_t s_fileLen;

void log_printf(const char *fmt, ...) { (void)fmt; }

bool save_write_file(const char *path, const void *data, size_t size) {
    (void)path;
    free(s_file);
    s_file = (unsigned char *)malloc(size);
    memcpy(s_file, data, size);
    s_fileLen = size;
    return true;
}

static char s_pendingPath[128];   // save_pending() stub: this path has a queued job

bool save_pending(const char *path) { return s_pendingPath[0] && strcmp(path, s_pendingPath) == 0; }

void *save_read_file(const char *path, size_t *size_out) {
    (void)path;
    if (!s_file) return NULL;
    void *b = malloc(s_fileLen);
    memcpy(b, s_file, s_fileLen);
    *size_out = s_fileLen;
    return b;
}

// save_read_async() stub: no worker on the host, the read is done and delivered at once
// (on the 3DS `done` runs later, from save_pump). found = the stub file exists.
static int s_readAsyncCalls;
int save_read_async(const char *path, SaveReadFn done, int user) {
    size_t n = 0;
    s_readAsyncCalls++;
    void *d = save_read_file(path, &n);
    done(d, n, s_file != NULL, user);
    return 1;
}

TEST(worldsave_load_keeps_builder_design) {
    static Craft flown, design;
    memset(&g_game, 0, sizeof g_game);
    wsfix_fill(&g_game.world, &flown);
    g_game.launched = flown;            // the flight was launched with FIX_CRAFT_7
    g_game.flightActive = 1;
    g_game.savedTime = -1.0;
    CHECK(worldsave_flight_unsaved() == 1);   // launched, never saved
    CHECK(worldsave_save(1) == 0);
    CHECK(g_game.worldSlot == 1 && g_game.savedTime == g_game.world.time);
    CHECK(worldsave_flight_unsaved() == 0);
    g_game.world.time += 0.02;                  // it flies on: unsaved again
    CHECK(worldsave_flight_unsaved() == 1);
    g_game.flightActive = 0;                    // no flight: nothing to lose
    CHECK(worldsave_flight_unsaved() == 0);

    // Meanwhile the player built something else in the builder.
    memset(&design, 0, sizeof design);
    snprintf(design.name, sizeof design.name, "MY_NEW_ONE");
    design.nparts = 2;
    design.parts[1].parent = 0;
    g_game.blueprint = design;
    snprintf(g_game.bpName, sizeof g_game.bpName, "CRAFT 4");
    memset(&g_game.world, 0, sizeof g_game.world);
    memset(&g_game.launched, 0, sizeof g_game.launched);
    g_game.flightActive = 0;
    g_game.worldSlot = -1;
    g_game.savedTime = -1.0;

    int sn0 = g_game.world.serial;
    CHECK(worldsave_load(1) == 0);
    CHECK(g_game.world.serial != sn0 && g_game.world.serial > 0);   // another world to the map
    CHECK(memcmp(&g_game.blueprint, &design, sizeof design) == 0);   // design untouched
    CHECK(strcmp(g_game.bpName, "CRAFT 4") == 0);
    CHECK(strcmp(g_game.launched.name, "FIX_CRAFT_7") == 0 && g_game.launched.nparts == 10);
    CHECK(g_game.flightActive == 1 && g_game.worldSlot == 1);
    CHECK_NEAR(g_game.world.time, 123456.789, 0.0);
    CHECK(g_game.savedTime == g_game.world.time);   // just loaded: nothing to lose yet
    CHECK(worldsave_flight_unsaved() == 0);
}

// worldsave_slot_used(): the cheap free-slot check (flight SAVE of a new flight) must say
// "taken" exactly when worldsave_info() does not say "empty" (-1): file or .bak on the card,
// readable or not; plus a slot with a queued job. Real files in a scratch folder.
static void put_file(const char *name, const char *text) {
    char p[160];
    snprintf(p, sizeof p, "%s/%s", s_slotDir, name);
    FILE *f = fopen(p, "wb");
    CHECK(f != NULL);
    if (f) { fputs(text, f); fclose(f); }
}

static void drop_file(const char *name) {
    char p[160];
    snprintf(p, sizeof p, "%s/%s", s_slotDir, name);
    remove(p);
}

TEST(worldsave_slot_used_matches_info) {
    char desc[80], dir[64];
    snprintf(dir, sizeof dir, "build-host/wsslots-%d", (int)getpid());
#ifdef _WIN32
    mkdir(dir);
#else
    mkdir(dir, 0777);
#endif
    snprintf(s_slotDir, sizeof s_slotDir, "%s", dir);
    free(s_file);                   // the read stub reports every slot unreadable / absent
    s_file = NULL;
    s_pendingPath[0] = 0;
    const char *names[] = { "slot0.sav", "slot1.sav", "slot2.sav", "slot2.sav.bak" };
    for (int i = 0; i < 4; i++) drop_file(names[i]);
    memset(s_slotState, SLOT_UNKNOWN, sizeof s_slotState);   // new folder: nothing known

    for (int i = 0; i < WORLDSAVE_SLOTS; i++) {   // all empty
        CHECK(worldsave_slot_used(i) == 0);
        CHECK(worldsave_info(i, desc, (int)sizeof desc) == -1);
    }
    // Known empty now: answered without opening the card, so a file put there behind
    // worldsave's back (only this test does that) is not seen until it is forgotten.
    put_file("slot1.sav", "junk");              // unreadable file: taken, never "empty"
    put_file("slot2.sav.bak", "junk");          // only the .bak of a cut-off save: taken
    CHECK(worldsave_slot_used(1) == 0 && worldsave_slot_used(2) == 0);
    memset(s_slotState, SLOT_UNKNOWN, sizeof s_slotState);
    CHECK(worldsave_slot_used(0) == 0);
    CHECK(worldsave_slot_used(1) == 1);
    CHECK(worldsave_slot_used(2) == 1);
    for (int i = 0; i < WORLDSAVE_SLOTS; i++)
        CHECK_MSG((worldsave_slot_used(i) == 0) == (worldsave_info(i, desc, (int)sizeof desc) == -1),
                  "slot %d: slot_used and info disagree", i);
    snprintf(s_pendingPath, sizeof s_pendingPath, "%s/slot0.sav", dir);   // save queued, not on the card
    CHECK(worldsave_slot_used(0) == 1);
    s_pendingPath[0] = 0;
    CHECK(worldsave_slot_used(-1) == -1 && worldsave_slot_used(WORLDSAVE_FILES) == -1);

    // What the game itself does keeps it right: a read slot, a save, a delete.
    drop_file("slot1.sav");
    memset(s_slotState, SLOT_UNKNOWN, sizeof s_slotState);
    CHECK(worldsave_info_buf(1, NULL, 0, false, desc, (int)sizeof desc) == -1);   // read: empty
    put_file("slot1.sav", "junk");
    CHECK(worldsave_slot_used(1) == 0);                                            // from the read
    CHECK(worldsave_info_buf(1, "junk", 4, true, desc, (int)sizeof desc) == WORLDSAVE_DAMAGED);
    CHECK(worldsave_slot_used(1) == 1);                                            // read: damaged
    CHECK(worldsave_slot_used(2) == 1);            // the .bak: known taken now
    CHECK(worldsave_delete(1) == 0);
    CHECK(s_slotState[1] == SLOT_UNKNOWN && worldsave_slot_used(1) == 0);          // asks the card
    CHECK(s_slotState[2] == SLOT_TAKEN);                                           // others kept
    static Craft flown;
    memset(&g_game, 0, sizeof g_game);
    wsfix_fill(&g_game.world, &flown);
    g_game.launched = flown;
    CHECK(worldsave_save(1) == 0);                 // (stub write: nothing on the card)
    CHECK(worldsave_slot_used(1) == 1);            // taken by the save

    for (int i = 0; i < 4; i++) drop_file(names[i]);
    memset(s_slotState, SLOT_UNKNOWN, sizeof s_slotState);
    rmdir(dir);
    snprintf(s_slotDir, sizeof s_slotDir, "%s", GAME_WORLD_DIR);
}

// The saves screen reads slots off the frame (worldsave_read_async) and classifies / loads
// from the delivered bytes: worldsave_info_buf / worldsave_load_buf must give exactly what
// worldsave_info / worldsave_load give for the same file.
static void *s_got;
static size_t s_gotLen;
static int s_gotFound = -1, s_gotUser = -1;
static void got_read(void *data, size_t size, bool found, int user) {
    free(s_got);
    s_got = data;
    s_gotLen = size;
    s_gotFound = found;
    s_gotUser = user;
}

TEST(worldsave_buf_matches_sync) {
    static Craft flown;
    char d1[80], d2[80];
    memset(&g_game, 0, sizeof g_game);
    wsfix_fill(&g_game.world, &flown);
    g_game.launched = flown;
    g_game.flightActive = 1;
    CHECK(worldsave_save(0) == 0);              // the stub "card" now holds this save
    double t = g_game.world.time;

    CHECK(worldsave_read_async(2, got_read, 77) > 0);
    CHECK(s_got != NULL && s_gotLen == s_fileLen && s_gotFound == 1 && s_gotUser == 77);
    CHECK(worldsave_read_async(-1, got_read, 1) == 0 && worldsave_read_async(WORLDSAVE_FILES, got_read, 1) == 0);
    CHECK(worldsave_info(0, d1, (int)sizeof d1) == 0);
    CHECK(worldsave_info_buf(0, s_got, s_gotLen, true, d2, (int)sizeof d2) == 0);
    CHECK_MSG(strcmp(d1, d2) == 0, "desc '%s' vs '%s'", d1, d2);

    // Damaged (checksum) file: both say DAMAGED, never empty.
    unsigned char *bad = (unsigned char *)malloc(s_gotLen);
    memcpy(bad, s_got, s_gotLen);
    bad[s_gotLen - 1] ^= 0x5A;
    CHECK(worldsave_info_buf(0, bad, s_gotLen, true, d2, (int)sizeof d2) == WORLDSAVE_DAMAGED);
    CHECK(worldsave_info_buf(0, "junk", 4, true, d2, (int)sizeof d2) == WORLDSAVE_DAMAGED);
    // Nothing delivered: empty only when no file was there; a file that could not be read is damaged.
    CHECK(worldsave_info_buf(0, NULL, 0, false, d2, (int)sizeof d2) == -1);
    CHECK(worldsave_info_buf(0, NULL, 0, true, d2, (int)sizeof d2) == WORLDSAVE_DAMAGED);
    CHECK(worldsave_info_buf(-1, s_got, s_gotLen, true, d2, (int)sizeof d2) == -1);

    // Load from the bytes = load from the card; a damaged buffer changes nothing.
    memset(&g_game.world, 0, sizeof g_game.world);
    g_game.flightActive = 0;
    g_game.worldSlot = -1;
    CHECK(worldsave_load_buf(1, bad, s_gotLen) == -1);
    CHECK(worldsave_load_buf(1, NULL, 0) == -1);
    CHECK(g_game.flightActive == 0 && g_game.worldSlot == -1 && g_game.world.time == 0.0);
    CHECK(worldsave_load_buf(1, s_got, s_gotLen) == 0);
    CHECK(g_game.flightActive == 1 && g_game.worldSlot == 1 && g_game.world.time == t);
    CHECK(g_game.savedTime == t && strcmp(g_game.launched.name, "FIX_CRAFT_7") == 0);
    free(bad);
    free(s_got);
    s_got = NULL;
}

// flight_enter's prefetch: every slot not known yet is read (off the frame on the 3DS) and
// recorded, so the new-flight SAVE's worldsave_slot_used opens nothing; known slots are skipped.
TEST(worldsave_prefetch_reads_unknown_slots) {
    unsigned char junk[4] = { 'j', 'u', 'n', 'k' };
    memset(s_slotState, SLOT_UNKNOWN, sizeof s_slotState);
    free(s_file);                    // stub card: nothing there (the stub ignores the path)
    s_file = NULL;
    s_pendingPath[0] = 0;
    s_readAsyncCalls = 0;
    worldsave_prefetch_slots();
    CHECK(s_readAsyncCalls == WORLDSAVE_FILES && s_prefetching == 0);
    for (int i = 0; i < WORLDSAVE_FILES; i++) CHECK(s_slotState[i] == SLOT_EMPTY);
    worldsave_prefetch_slots();                      // all known: no read queued
    CHECK(s_readAsyncCalls == WORLDSAVE_FILES);

    s_slotState[1] = SLOT_UNKNOWN;                   // e.g. after a delete
    s_file = (unsigned char *)malloc(sizeof junk);
    memcpy(s_file, junk, sizeof junk);
    s_fileLen = sizeof junk;
    worldsave_prefetch_slots();
    CHECK(s_readAsyncCalls == WORLDSAVE_FILES + 1);
    CHECK(s_slotState[0] == SLOT_EMPTY && s_slotState[1] == SLOT_TAKEN && s_slotState[2] == SLOT_EMPTY);
    CHECK(worldsave_slot_used(1) == 1 && worldsave_slot_used(0) == 0);   // from the prefetch

    s_prefetching = 1 << 2;                          // a read of slot 2 already queued
    s_slotState[2] = SLOT_UNKNOWN;
    worldsave_prefetch_slots();
    CHECK(s_readAsyncCalls == WORLDSAVE_FILES + 1);  // not queued twice
    s_prefetching = 0;
    memset(s_slotState, SLOT_UNKNOWN, sizeof s_slotState);
    free(s_file);
    s_file = NULL;
}

// AUTO and QUICK are not manual slots: saving to them must leave the manual-slot bookkeeping
// (worldSlot, savedTime) alone, and loading one clears worldSlot (nothing to "save over").
TEST(worldsave_auto_quick_dont_touch_manual_slot) {
    static Craft flown;
    memset(&g_game, 0, sizeof g_game);
    wsfix_fill(&g_game.world, &flown);
    g_game.launched = flown;
    g_game.flightActive = 1;
    g_game.worldSlot = 2;
    g_game.savedTime = 5.0;
    CHECK(worldsave_save(WORLDSAVE_AUTO) == 0);
    CHECK(g_game.worldSlot == 2 && g_game.savedTime == 5.0);
    CHECK(worldsave_save(WORLDSAVE_QUICK) == 0);
    CHECK(g_game.worldSlot == 2 && g_game.savedTime == 5.0);
    CHECK(worldsave_flight_unsaved() == 1);     // still unsaved as far as slot 2 is concerned
    CHECK(strcmp(worldsave_slot_label(WORLDSAVE_AUTO), "AUTO") == 0);
    CHECK(strcmp(worldsave_slot_label(WORLDSAVE_QUICK), "QUICK") == 0);
    g_game.world.time = 0.0;
    CHECK(worldsave_load(WORLDSAVE_AUTO) == 0);
    CHECK(g_game.worldSlot == -1);
    CHECK_NEAR(g_game.world.time, 123456.789, 0.0);
}

// A flight started on a far pad finds the pads standing when it is loaded; one from a pad-less
// save gets the plain ground it was saved on.
TEST(worldsave_load_puts_the_pads_back) {
    static Craft flown;
    memset(&g_game, 0, sizeof g_game);
    wsfix_fill(&g_game.world, &flown);
    g_game.launched = flown;
    g_game.flightActive = 1;
    g_game.world.pad = 3;
    CHECK(worldsave_save(1) == 0);
    terrain_set_pads(1);
    g_game.world.pad = 0;
    CHECK(worldsave_load(1) == 0);
    CHECK(g_game.world.pad == 3 && terrain_pads() == TERRAIN_MAX_PADS);
    g_game.world.pad = 0;
    CHECK(worldsave_save(1) == 0);
    CHECK(worldsave_load(1) == 0);
    CHECK(terrain_pads() == 1);
    terrain_set_pads(1);
    free(s_file);
    s_file = NULL;
}
