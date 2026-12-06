// photo.c - see photo.h.
#include <3ds.h>
#include <stdio.h>
#include <time.h>
#include "photo.h"
#include "flight.h"
#include "../platform/log.h"
#include "../platform/save.h"
#include "../platform/shot.h"
#include "../platform/timing.h"
#include "../ui/ui.h"

#define PHOTO_DIR SAVE_ROOT "/photos"
#define NOTE_S 4.0   // seconds the result stays on the pause screen

enum { PH_IDLE, PH_WANTED, PH_DRAWN };
static int s_state, s_writing, s_ok;
static double s_noteUntil;

static void finish(bool ok, int user) {
    (void)user;
    s_writing = 0;
    s_ok = ok;
    s_noteUntil = timing_seconds() + NOTE_S;
    // the pause screen has its own line (photo_note): only a resumed flight needs this one
    if (!g_fl.paused) flight_msg(ok ? "PHOTO SAVED" : "PHOTO FAILED", ok ? UI_GOOD : UI_BAD);
    log_printf("photo: %s", ok ? "on the card" : "write FAILED");
}

void photo_request(void) {
    if (!photo_busy()) s_state = PH_WANTED;   // one at a time
}

int photo_busy(void) { return s_writing || s_state != PH_IDLE; }

int photo_frame(void) {
    if (s_state == PH_IDLE) return 0;
    s_state = PH_DRAWN;
    return 1;
}

// Named by the date and time to the thousandth of a second, so no two photos share a name and
// the card is never searched here (opening one file took 24 ms on the main thread).
static void new_name(char *out, size_t n) {
    time_t now = time(NULL);
    const struct tm *t = localtime(&now);
    char stamp[32] = "photo";
    if (t) strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", t);
    snprintf(out, n, PHOTO_DIR "/%s-%03u.bmp", stamp, (unsigned)(osGetTime() % 1000));
}

void photo_after_frame(void) {
    if (s_state != PH_DRAWN) return;
    s_state = PH_IDLE;
    u64 t0 = svcGetSystemTick();
    char path[96];
    size_t size = 0;
    new_name(path, sizeof path);
    void *bmp = save_init_dirs() ? shot_top_bmp(&size) : NULL;
    s_writing = bmp && save_write_async(path, bmp, size, finish, 0) > 0;   // takes `bmp`
    log_printf("photo: %s bytes=%u queued=%d main thread %.1f ms", bmp ? path : "-", (unsigned)size, s_writing,
               (double)(svcGetSystemTick() - t0) * 1000.0 / (double)SYSCLOCK_ARM11);
    if (!s_writing) finish(false, 0);
}

const char *photo_note(int *good) {
    *good = 1;
    if (photo_busy()) return "SAVING PHOTO...";
    if (timing_seconds() >= s_noteUntil) return NULL;
    *good = s_ok;
    return s_ok ? "PHOTO SAVED IN SKYTILLER/PHOTOS" : "PHOTO FAILED";
}
