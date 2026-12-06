// worldsave.h - save slots for a flight in progress (World + blueprint).
// Binary, versioned, written with save_write_file (atomic). Files:
// GAME_WORLD_DIR/slot<N>.sav.
#ifndef SKY_WORLDSAVE_H
#define SKY_WORLDSAVE_H

#include <stddef.h>
#include "game.h"
#include "../platform/save.h"

#define WORLDSAVE_SLOTS 3   // the manual slots 1..3 (SAVE, the new-flight slot search)
// Two more files, never one of the manual slots: the timed / SOI autosave and the QUICKSAVE.
// They are saved without touching worldSlot / savedTime (an autosave is not the player's SAVE)
// and a flight loaded from one has no manual slot until the next SAVE picks a free one.
#define WORLDSAVE_AUTO 3
#define WORLDSAVE_QUICK 4
#define WORLDSAVE_FILES 5   // every slot file the saves list shows: slots 1..3, AUTO, QUICK
// "1".."3", "AUTO", "QUICK" - the label of a slot in the saves list and messages.
const char *worldsave_slot_label(int slot);

int worldsave_save(int slot);            // g_game.world + blueprint -> slot (0..WORLDSAVE_FILES-1); 0 ok
int worldsave_load(int slot);            // slot -> g_game (flightActive=1); 0 ok
#define WORLDSAVE_DAMAGED 1
#define WORLDSAVE_OLDVER 2   // valid save of another format version / struct layout: cannot load, can delete
// 0 if the slot holds a save; fills a one-line description
// ("FALCON - MOON ORBIT - DAY 3") for the save menu. WORLDSAVE_DAMAGED if a
// file is there but cannot be read (bad magic, short, checksum); WORLDSAVE_OLDVER
// for a version/size mismatch; -1 only if the slot is truly empty.
int worldsave_info(int slot, char *desc, int descLen);
int worldsave_delete(int slot);
// The slot's file path (for a background write made outside worldsave.c: RENAME).
void worldsave_path(int slot, char *out, size_t n);

// Off-frame versions for the saves screen (a slot read stalled the frame 31-76 ms):
// queue a background read of the slot file (save_read_async, .bak fallback) ...
int worldsave_read_async(int slot, SaveReadFn done, int user);   // job id > 0, 0 = not queued
// ... then, with the bytes it delivered (buf may be NULL; found = a file or .bak was there),
// the same answers as worldsave_info / worldsave_load. Neither takes or frees `buf`.
int worldsave_info_buf(int slot, const void *buf, size_t n, bool found, char *desc, int descLen);
int worldsave_load_buf(int slot, const void *buf, size_t n);
// Cheap "is this slot taken?" for picking a free slot (no read, no checksum, no wait for
// queued saves): 1 if slot<N>.sav or its .bak is on the card (readable or not) or a save /
// delete job for it is still queued on the save worker; 0 if truly empty; -1 bad slot.
// Agrees with worldsave_info(): 0 here <=> worldsave_info() == -1 (once the worker is idle).
int worldsave_slot_used(int slot);
// Queue a background read of every slot worldsave_slot_used() would have to ask the card
// about, so the new-flight SAVE finds them known (flight_enter calls it). Cheap when known.
void worldsave_prefetch_slots(void);

// 1 if a flight is in progress that changed since it was last saved or loaded
// (LAUNCH / LOAD would lose it: ask first). Uses g_game.savedTime.
int worldsave_flight_unsaved(void);

#endif
