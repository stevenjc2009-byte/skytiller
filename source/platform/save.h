// save.h - SD card folders and atomic file helpers.
// Folders: sdmc:/skytiller/{crafts,shots,saves}.
#ifndef SKY_SAVE_H
#define SKY_SAVE_H

#include <stdbool.h>
#include <stddef.h>

#define SAVE_ROOT "sdmc:/skytiller"

// Creates the folders (each level separately; 3DS mkdir is single-level).
// Cheap after the first successful call.
bool save_init_dirs(void);

// Writes `path` atomically: data goes to path.tmp, the old file is kept as
// path.bak until the rename succeeds. Returns false on any failure.
// Waits for queued background jobs first (so writes never interleave).
bool save_write_file(const char *path, const void *data, size_t size);

// Reads a whole file (falls back to path.bak if `path` is missing). Returns a
// malloc'd buffer (caller frees; NUL-terminated for convenience) or NULL.
// Waits for queued background jobs first (never reads a file mid-write).
void *save_read_file(const char *path, size_t *size_out);

// ---- Background jobs (3DS: one worker thread; other builds run them at once) ----
// The SD write stalls a frame for 40-350 ms, so a pressed SAVE only encodes into a
// buffer on the main thread and queues the file work. Jobs run one at a time in the
// order queued (never interleaved); a queued job for the same path that has not
// started yet is replaced by the newer one (latest wins, same job id).
// `done` (may be NULL) runs on the main thread, from save_pump(), once the job is over.
typedef void (*SaveDoneFn)(bool ok, int user);

enum { SAVE_JOB_PENDING = 0, SAVE_JOB_OK = 1, SAVE_JOB_FAILED = 2 };

// Atomic write as save_write_file, in the background. Takes ownership of `data`
// (malloc'd; freed by the save module, also on failure). Returns a job id > 0, or 0 if
// the job could not be queued (out of memory: `data` is freed, `done` is NOT called).
int save_write_async(const char *path, void *data, size_t size, SaveDoneFn done, int user);
// Removes path, path.bak and path.tmp in the background. ok = at least one was removed.
int save_remove_async(const char *path, SaveDoneFn done, int user);
// Reads a whole file in the background, as save_read_file (path.bak if path is missing; runs
// after every job queued before it, so it sees their writes). `done` (main thread, from
// save_pump) gets a malloc'd NUL-terminated buffer it must free, or NULL; found = path or
// path.bak could be opened (a NULL with found = the file is there but could not be read).
// Reads never replace or get replaced by other jobs. Returns a job id > 0, or 0 (not queued,
// `done` is NOT called). A read SD access stalled the frame 31-76 ms (62 KB slot).
typedef void (*SaveReadFn)(void *data, size_t size, bool found, int user);
int save_read_async(const char *path, SaveReadFn done, int user);
// SAVE_JOB_PENDING until the job is over AND its `done` has run; then OK / FAILED.
// An id too old to be remembered reports OK.
int save_job_status(int id);
// Id of the most recently queued job (0 = none yet).
int save_last_job(void);
// True while any job is queued, running, or waiting for its `done`.
bool save_busy(void);
// True while a write / remove job for exactly this path is queued, running, or waiting for its
// `done` (its file may not be on the card yet / may still be there). Reads do not count.
// No file access.
bool save_pending(const char *path);
// Main thread, once per frame: runs `done` for finished jobs, logs failures.
void save_pump(void);
// Blocks until every queued job is over (and pumped).
void save_flush(void);
// save_flush, then stops the worker. Call before exit: no queued save is ever lost.
void save_shutdown(void);

#endif
