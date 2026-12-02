// save.c - see save.h
#include "save.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef __3DS__
#include <3ds.h>
#endif

#include "log.h"

static bool s_dirs_ok;

static bool make_dir(const char *p)
{
    if (mkdir(p, 0777) == 0 || errno == EEXIST) return true;
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

bool save_init_dirs(void)
{
    if (s_dirs_ok) return true;
    static const char *dirs[] = {
        SAVE_ROOT, SAVE_ROOT "/crafts", SAVE_ROOT "/shots", SAVE_ROOT "/saves",
    };
    bool ok = true;
    for (size_t i = 0; i < sizeof dirs / sizeof dirs[0]; i++) {
        if (!make_dir(dirs[i])) {
            log_printf("save: mkdir %s failed (errno %d)", dirs[i], errno);
            ok = false;
        }
    }
    s_dirs_ok = ok;
    return ok;
}

// The file work itself. Runs on the worker thread too: never logs (log.c is not
// thread-safe), the reason goes to err for the main thread to log.
static bool write_atomic(const char *path, const void *data, size_t size, char *err, size_t errn)
{
    char tmp[256], bak[256];
    err[0] = 0;
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp ||
        snprintf(bak, sizeof bak, "%s.bak", path) >= (int)sizeof bak) {
        snprintf(err, errn, "path too long");
        return false;
    }
    FILE *f = fopen(tmp, "wb");
    if (!f) {
        snprintf(err, errn, "cannot open %.80s", tmp);
        return false;
    }
    bool ok = fwrite(data, 1, size, f) == size;
    ok = (fclose(f) == 0) && ok;
    if (!ok) {
        remove(tmp);
        snprintf(err, errn, "write %.80s failed", tmp);
        return false;
    }
    // The 3DS FS cannot rename over an existing file: keep the old one as
    // .bak until the new one is in place.
    remove(bak);
    bool had_old = rename(path, bak) == 0;
    if (rename(tmp, path) != 0) {
        if (had_old) rename(bak, path);
        remove(tmp);
        snprintf(err, errn, "rename to %.70s failed", path);
        return false;
    }
    if (had_old) remove(bak);
    return true;
}

static bool remove_all(const char *path, char *err, size_t errn)
{
    char alt[260];
    bool ok = remove(path) == 0;   // only a .bak / .tmp may be left after a cut-off save
    snprintf(alt, sizeof alt, "%s.bak", path);
    ok |= remove(alt) == 0;
    snprintf(alt, sizeof alt, "%s.tmp", path);
    ok |= remove(alt) == 0;
    err[0] = 0;
    if (!ok) snprintf(err, errn, "nothing to remove at %.70s", path);
    return ok;
}

// ---- background jobs ----

#define JOB_MAX 8
#define STATUS_RING 32

enum { J_FREE, J_QUEUED, J_RUNNING, J_FINISHED };
enum { K_WRITE, K_REMOVE, K_READ };

typedef struct {
    int state, id, kind, user;
    char path[128];
    void *data;
    size_t size;
    SaveDoneFn done;
    SaveReadFn rdone;   // K_READ: gets `data` (ownership) from save_pump
    bool ok;
    char err[96];
} Job;

static Job s_jobs[JOB_MAX];
static int s_nextId = 1, s_lastId;
static int s_statusId[STATUS_RING];
static unsigned char s_status[STATUS_RING];

#ifdef __3DS__
static LightLock s_lock;
static LightEvent s_wake;
static Thread s_thread;
static volatile bool s_quit;
static bool s_inited, s_threadFailed;
static void lock(void) { LightLock_Lock(&s_lock); }
static void unlock(void) { LightLock_Unlock(&s_lock); }
static void nap(void) { svcSleepThread(1000000LL); }   // 1 ms: lets the lower-priority worker run
#else
static void lock(void) {}
static void unlock(void) {}
static void nap(void) {}
#endif

// Runs one job (worker thread, or the caller when there is no worker). `j` is RUNNING:
// nobody else touches it.
static void *read_with_bak(const char *path, size_t *size_out, bool *found);

static void run_job(Job *j)
{
    if (j->kind == K_READ) {   // keeps `data` for save_pump; ok = it was there (found)
        j->size = 0;
        j->data = read_with_bak(j->path, &j->size, &j->ok);
        return;
    }
    if (j->kind == K_WRITE) j->ok = write_atomic(j->path, j->data, j->size, j->err, sizeof j->err);
    else j->ok = remove_all(j->path, j->err, sizeof j->err);
    free(j->data);
    j->data = NULL;
}

// Oldest queued job (lowest id), or NULL. Call locked.
static Job *next_queued(void)
{
    Job *best = NULL;
    for (int i = 0; i < JOB_MAX; i++)
        if (s_jobs[i].state == J_QUEUED && (!best || s_jobs[i].id < best->id)) best = &s_jobs[i];
    return best;
}

#ifdef __3DS__
static void worker(void *arg)
{
    (void)arg;
    for (;;) {
        lock();
        Job *j = next_queued();
        if (!j) {
            bool quit = s_quit;
            unlock();
            if (quit) break;
            LightEvent_Wait(&s_wake);
            continue;
        }
        j->state = J_RUNNING;
        unlock();
        run_job(j);
        lock();
        j->state = J_FINISHED;
        unlock();
    }
}

static void start_worker(void)
{
    if (!s_inited) {
        LightLock_Init(&s_lock);
        LightEvent_Init(&s_wake, RESET_ONESHOT);
        s_inited = true;
    }
    if (s_thread || s_threadFailed) return;
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    // Same core, one step lower priority than the game: it writes while the main thread
    // waits for the GPU / vblank, and the frame never waits for the SD card.
    s_quit = false;
    s_thread = threadCreate(worker, NULL, 32 * 1024, prio < 0x3F ? prio + 1 : 0x3F, -2, false);
    if (!s_thread) {
        s_threadFailed = true;
        log_printf("save: no worker thread - saving in the foreground");
    }
}
#endif

static bool have_worker(void)
{
#ifdef __3DS__
    start_worker();
    return s_thread != NULL;
#else
    return false;
#endif
}

static void wake_worker(void)
{
#ifdef __3DS__
    if (s_thread) LightEvent_Signal(&s_wake);
#endif
}

static int queue_job(int kind, const char *path, void *data, size_t size, SaveDoneFn done,
                     SaveReadFn rdone, int user)
{
    if (strlen(path) >= sizeof s_jobs[0].path) {
        free(data);
        log_printf("save: path too long %s", path);
        return 0;
    }
    bool worker = have_worker();
    for (;;) {
        lock();
        // Latest wins: a queued job for this file that has not started takes the new data.
        for (int i = 0; i < JOB_MAX; i++) {
            Job *j = &s_jobs[i];
            // Reads never take part: a read must not drop a queued write, nor a write a read.
            if (kind != K_READ && j->state == J_QUEUED && j->kind != K_READ && strcmp(j->path, path) == 0) {
                free(j->data);
                j->kind = kind;
                j->data = data;
                j->size = size;
                j->done = done;
                j->user = user;
                int id = j->id;
                s_lastId = id;
                unlock();
                return id;
            }
        }
        Job *slot = NULL;
        for (int i = 0; i < JOB_MAX && !slot; i++)
            if (s_jobs[i].state == J_FREE) slot = &s_jobs[i];
        if (slot) {
            memset(slot, 0, sizeof *slot);
            slot->id = s_nextId++;
            slot->kind = kind;
            snprintf(slot->path, sizeof slot->path, "%s", path);
            slot->data = data;
            slot->size = size;
            slot->done = done;
            slot->rdone = rdone;
            slot->user = user;
            slot->state = worker ? J_QUEUED : J_RUNNING;
            s_statusId[slot->id % STATUS_RING] = slot->id;
            s_status[slot->id % STATUS_RING] = SAVE_JOB_PENDING;
            s_lastId = slot->id;
            unlock();
            if (worker) {
                wake_worker();
            } else {   // no worker: do it now; `done` still runs from save_pump()
                run_job(slot);
                lock();
                slot->state = J_FINISHED;
                unlock();
            }
            return slot->id;
        }
        unlock();
        save_pump();   // queue full (8 jobs): wait for one to finish
        nap();
    }
}

int save_write_async(const char *path, void *data, size_t size, SaveDoneFn done, int user)
{
    if (!data && size) return 0;
    return queue_job(K_WRITE, path, data, size, done, NULL, user);
}

int save_remove_async(const char *path, SaveDoneFn done, int user)
{
    return queue_job(K_REMOVE, path, NULL, 0, done, NULL, user);
}

int save_read_async(const char *path, SaveReadFn done, int user)
{
    return queue_job(K_READ, path, NULL, 0, NULL, done, user);
}

void save_pump(void)
{
    Job fin[JOB_MAX];
    int n = 0;
    lock();
    for (int i = 0; i < JOB_MAX; i++)
        if (s_jobs[i].state == J_FINISHED) {
            fin[n++] = s_jobs[i];
            s_jobs[i].state = J_FREE;
        }
    unlock();
    // Oldest first, so callbacks see the jobs in the order they were queued.
    for (int a = 1; a < n; a++)
        for (int b = a; b > 0 && fin[b].id < fin[b - 1].id; b--) {
            Job t = fin[b];
            fin[b] = fin[b - 1];
            fin[b - 1] = t;
        }
    for (int i = 0; i < n; i++) {
        if (!fin[i].ok && fin[i].err[0]) log_printf("save: %s", fin[i].err);
        if (fin[i].kind == K_READ) {   // the buffer goes to the reader (or is dropped)
            if (fin[i].rdone) fin[i].rdone(fin[i].data, fin[i].size, fin[i].ok, fin[i].user);
            else free(fin[i].data);
        }
        if (fin[i].done) fin[i].done(fin[i].ok, fin[i].user);
        if (s_statusId[fin[i].id % STATUS_RING] == fin[i].id)
            s_status[fin[i].id % STATUS_RING] = fin[i].ok ? SAVE_JOB_OK : SAVE_JOB_FAILED;
    }
}

int save_job_status(int id)
{
    save_pump();
    if (id <= 0 || s_statusId[id % STATUS_RING] != id) return SAVE_JOB_OK;
    return s_status[id % STATUS_RING];
}

int save_last_job(void) { return s_lastId; }

bool save_busy(void)
{
    bool busy = false;
    lock();
    for (int i = 0; i < JOB_MAX; i++)
        if (s_jobs[i].state != J_FREE) busy = true;
    unlock();
    return busy;
}

bool save_pending(const char *path)
{
    bool busy = false;
    lock();
    for (int i = 0; i < JOB_MAX && !busy; i++)
        if (s_jobs[i].state != J_FREE && s_jobs[i].kind != K_READ && strcmp(s_jobs[i].path, path) == 0)
            busy = true;
    unlock();
    return busy;
}

void save_flush(void)
{
    save_pump();
    while (save_busy()) {
        nap();
        save_pump();
    }
}

void save_shutdown(void)
{
    save_flush();
#ifdef __3DS__
    if (s_thread) {
        s_quit = true;
        LightEvent_Signal(&s_wake);
        threadJoin(s_thread, U64_MAX);
        threadFree(s_thread);
        s_thread = NULL;
    }
#endif
}

bool save_write_file(const char *path, const void *data, size_t size)
{
    char err[96];
    save_flush();   // after any queued job, never beside it
    bool ok = write_atomic(path, data, size, err, sizeof err);
    if (!ok) log_printf("save: %s", err);
    return ok;
}

// Whole file, or NULL. *opened (may be NULL) = the file could be opened.
static void *read_all(const char *path, size_t *size_out, bool *opened)
{
    FILE *f = fopen(path, "rb");
    if (opened) *opened = f != NULL;
    if (!f) return NULL;
    char *buf = NULL;
    if (fseek(f, 0, SEEK_END) == 0) {
        long n = ftell(f);
        if (n >= 0 && fseek(f, 0, SEEK_SET) == 0) {
            buf = malloc((size_t)n + 1);
            if (buf && fread(buf, 1, (size_t)n, f) == (size_t)n) {
                buf[n] = '\0';
                if (size_out) *size_out = (size_t)n;
            } else {
                free(buf);
                buf = NULL;
            }
        }
    }
    fclose(f);
    return buf;
}

// path, else path.bak. *found = either could be opened. Worker thread too: no logging.
static void *read_with_bak(const char *path, size_t *size_out, bool *found)
{
    bool a = false, b = false;
    void *d = read_all(path, size_out, &a);
    if (!d) {
        char bak[256];
        if (snprintf(bak, sizeof bak, "%s.bak", path) < (int)sizeof bak) d = read_all(bak, size_out, &b);
    }
    if (found) *found = a || b;
    return d;
}

void *save_read_file(const char *path, size_t *size_out)
{
    save_flush();   // a queued write to this file must land first
    return read_with_bak(path, size_out, NULL);
}
