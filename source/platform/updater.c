// updater.c - see updater.h. Thread: soc + ssl services, curl (mbedTLS) with the CA list in romfs.
#include "updater.h"

#include <3ds.h>
#include <curl/curl.h>
#include <mbedtls/sha256.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/version.h"
#include "log.h"
#include "net_uds.h"
#include "soc_share.h"
#include "updater_cia.h"

#define BASE_URL "https://github.com/stevenjc2009-byte/skytiller"
#define CA_PATH "romfs:/cacert.pem"
#define STACK 0x20000
#define SOC_BYTES 0x100000
#define FEED_MAX 2048
#define CHECK_TRIES 3
#define INSTALL_TRIES 4
#define RETRY_WAIT_MS 1500
#define SHUTDOWN_WAIT_MS 2000           // updater_shutdown never waits longer than this for the thread

static LightLock s_lock = 1;            // guards s_state, s_err, s_info, s_got
static int s_state;
static char s_err[96];
static char s_code[24];                 // "E56 H0": curl code + HTTP status of the failure, "" = none
static UpdInfo s_info;
static uint32_t s_got;
static volatile bool s_stop, s_threadDone;
static Thread s_thread;
static bool s_install, s_restart, s_curl, s_held;
static char s_base[128] = BASE_URL;

typedef struct {
    char *buf;                          // feed text
    size_t n;
    UpdCia *cia;                        // NULL while reading the feed
    mbedtls_sha256_context sha;
    uint32_t got, want;
    const char *why;                    // my own reason for stopping the transfer
    int curl;                           // CURLcode of the last transfer (0 = ok)
    long http;                          // HTTP status of the last transfer (0 = none)
} Job;

static void set(int state, const char *err)
{
    LightLock_Lock(&s_lock);
    s_state = state;
    snprintf(s_err, sizeof s_err, "%s", err ? err : "");
    LightLock_Unlock(&s_lock);
    log_printf("updater: state %d %s", state, err ? err : "");
}

int updater_state(void)
{
    LightLock_Lock(&s_lock);
    int s = s_state;
    LightLock_Unlock(&s_lock);
    return s;
}

static size_t on_feed(char *p, size_t sz, size_t nm, void *ud)
{
    Job *j = (Job *)ud;
    size_t n = sz * nm;
    if (j->n + n > FEED_MAX) { j->why = "BAD ANSWER FROM GITHUB"; return 0; }
    memcpy(j->buf + j->n, p, n);
    j->n += n;
    return n;
}

static size_t on_cia(char *p, size_t sz, size_t nm, void *ud)
{
    Job *j = (Job *)ud;
    size_t n = sz * nm;
    if (n > j->want - j->got) { j->why = "THE DOWNLOAD IS TOO BIG"; return 0; }
    if (!updcia_write(j->cia, p, n)) { j->why = "CANNOT WRITE - IS THE SD CARD FULL?"; return 0; }
    mbedtls_sha256_update_ret(&j->sha, (const unsigned char *)p, n);
    j->got += (uint32_t)n;
    LightLock_Lock(&s_lock);
    s_got = j->got;
    LightLock_Unlock(&s_lock);
    return n;
}

static int on_tick(void *ud, curl_off_t a, curl_off_t b, curl_off_t c, curl_off_t d)
{
    (void)ud; (void)a; (void)b; (void)c; (void)d;
    return s_stop ? 1 : 0;
}

// What went wrong, in words the player can act on.
static const char *words(CURLcode c, long http)
{
    switch (c) {
    case CURLE_COULDNT_RESOLVE_HOST: case CURLE_COULDNT_CONNECT: return "NO INTERNET CONNECTION";
    case CURLE_OPERATION_TIMEDOUT: return "GITHUB DID NOT ANSWER IN TIME";
    case CURLE_PEER_FAILED_VERIFICATION: return "NOT SECURE - IS THE 3DS DATE RIGHT?";
    case CURLE_ABORTED_BY_CALLBACK: return "CANCELLED";
    case CURLE_HTTP_RETURNED_ERROR: return http == 404 ? "NO RELEASE FOUND ON GITHUB" : "GITHUB SAID NO - TRY LATER";
    case CURLE_OUT_OF_MEMORY: return "OUT OF MEMORY";
    default: return "THE CONNECTION FAILED";
    }
}

static const char *fetch(const char *url, Job *j, const struct curl_blob *ca, curl_write_callback cb)
{
    CURL *h = curl_easy_init();
    bool test = strncmp(s_base, "http://", 7) == 0;     // only updater_set_base (tests) can do this
    const char *proto = test ? "http" : "https";
    long http = 0;
    CURLcode c;
    j->curl = 0;
    j->http = 0;
    j->why = NULL;
    if (!h) return "OUT OF MEMORY";
    curl_easy_setopt(h, CURLOPT_URL, url);
    curl_easy_setopt(h, CURLOPT_USERAGENT, "Skytiller/" GAME_VERSION);
    curl_easy_setopt(h, CURLOPT_PROTOCOLS_STR, proto);
    curl_easy_setopt(h, CURLOPT_REDIR_PROTOCOLS_STR, proto);
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(h, CURLOPT_MAXREDIRS, 6L);
    curl_easy_setopt(h, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(h, CURLOPT_CAINFO_BLOB, ca);
    curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 40L);
    curl_easy_setopt(h, CURLOPT_LOW_SPEED_LIMIT, 64L);
    curl_easy_setopt(h, CURLOPT_LOW_SPEED_TIME, 40L);
    curl_easy_setopt(h, CURLOPT_BUFFERSIZE, 0x8000L);
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, cb);
    curl_easy_setopt(h, CURLOPT_WRITEDATA, j);
    curl_easy_setopt(h, CURLOPT_XFERINFOFUNCTION, on_tick);
    curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L);
    c = curl_easy_perform(h);
    curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &http);
    curl_easy_cleanup(h);
    j->curl = (int)c;
    j->http = http;
    if (c == CURLE_OK) return NULL;
    log_printf("updater: curl %d (%s) http %ld", (int)c, curl_easy_strerror(c), http);
    return j->why ? j->why : words(c, http);
}

// Shown on the failure screen: what libcurl and the server said, e.g. "E56 H0". NULL = forget it.
static void note_code(const Job *j)
{
    LightLock_Lock(&s_lock);
    if (!j || j->curl == (int)CURLE_ABORTED_BY_CALLBACK) s_code[0] = 0;       // none, or the player's own cancel
    else snprintf(s_code, sizeof s_code, "E%d H%ld", j->curl, j->http);
    LightLock_Unlock(&s_lock);
    if (j) log_printf("updater: failed E%d H%ld", j->curl, j->http);
}

// A pause between two tries that the CANCEL button can end. true = cancelled.
static bool retry_wait(void)
{
    int i;
    for (i = 0; i < RETRY_WAIT_MS / 100 && !s_stop; i++) svcSleepThread(100 * 1000000LL);
    return s_stop;
}

static const char *do_check(const struct curl_blob *ca, UpdInfo *u)
{
    Job j;
    char url[192];
    const char *e;
    int tries;
    memset(&j, 0, sizeof j);
    j.buf = (char *)malloc(FEED_MAX);
    if (!j.buf) return "OUT OF MEMORY";
    snprintf(url, sizeof url, "%s/releases/latest/download/update.txt", s_base);
    for (tries = 1;; tries++) {
        j.n = 0;
        e = fetch(url, &j, ca, on_feed);
        note_code(e ? &j : NULL);
        if (!e || tries >= CHECK_TRIES || !upd_transient(j.curl, j.http)) break;
        log_printf("updater: check try %d failed, trying again", tries);
        if (retry_wait()) { e = "CANCELLED"; break; }
    }
    if (!e && upd_parse(u, j.buf, j.n) < 0) e = "BAD ANSWER FROM GITHUB";
    free(j.buf);
    return e;
}

static const char *do_install(const struct curl_blob *ca, const UpdInfo *u)
{
    Job j;
    char url[192];
    unsigned char sum[32];
    const char *e;
    int tries;
    memset(&j, 0, sizeof j);
    if (upd_url(url, sizeof url, s_base, u) < 0) return "BAD ANSWER FROM GITHUB";
    j.want = u->size;
    for (tries = 1;; tries++) {
        e = updcia_start(&j.cia);
        if (e) return e;
        j.got = 0;
        LightLock_Lock(&s_lock);
        s_got = 0;
        LightLock_Unlock(&s_lock);
        mbedtls_sha256_init(&j.sha);
        mbedtls_sha256_starts_ret(&j.sha, 0);
        e = fetch(url, &j, ca, on_cia);
        mbedtls_sha256_finish_ret(&j.sha, sum);
        mbedtls_sha256_free(&j.sha);
        note_code(e ? &j : NULL);
        if (!e) break;
        updcia_cancel(j.cia);               // a half-written install cannot resume: start a new one
        if (tries >= INSTALL_TRIES || j.why || !upd_transient(j.curl, j.http)) return e;
        log_printf("updater: download try %d failed, trying again", tries);
        if (retry_wait()) return "CANCELLED";
    }
    if (j.got != u->size || memcmp(sum, u->sha, sizeof sum) != 0) {
        updcia_cancel(j.cia);
        return "THE DOWNLOAD IS DAMAGED - TRY AGAIN";
    }
    set(UPD_FINISHING, NULL);
    return updcia_finish(j.cia);
}

// The CA list from romfs. NULL data = not readable.
static void load_ca(struct curl_blob *ca)
{
    FILE *f = fopen(CA_PATH, "rb");
    long n;
    ca->data = NULL;
    ca->len = 0;
    ca->flags = CURL_BLOB_NOCOPY;
    if (!f) return;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    rewind(f);
    if (n > 0 && (ca->data = malloc((size_t)n + 1)) != NULL) {
        if (fread(ca->data, 1, (size_t)n, f) == (size_t)n) {
            ((char *)ca->data)[n] = 0;
            ca->len = (size_t)n + 1;            // mbedTLS wants the closing zero counted
        } else { free(ca->data); ca->data = NULL; }
    }
    fclose(f);
}

static const char *run(UpdInfo *u, bool install)
{
    struct curl_blob ca;
    const char *e;
    Result rc = socshare_get(SOC_BYTES);
    if (rc != 0) return rc == SOCSHARE_NOMEM ? "OUT OF MEMORY" : "WI-FI IS OFF";
    if (R_FAILED(sslcInit(0))) { socshare_put(); return "THE SECURE CONNECTION DID NOT START"; }
    load_ca(&ca);
    if (!ca.data) e = "THE GAME'S CERTIFICATE FILE IS MISSING";
    else e = install ? do_install(&ca, u) : do_check(&ca, u);
    free(ca.data);
    sslcExit();
    socshare_put();
    return e;
}

static void thread_main(void *arg)
{
    UpdInfo u;
    const char *e;
    (void)arg;
    LightLock_Lock(&s_lock);
    u = s_info;
    LightLock_Unlock(&s_lock);
    e = run(&u, s_install);
    if (s_install) set(e ? UPD_FAILED : UPD_DONE, e);
    else if (e) set(UPD_CHECK_FAILED, e);
    else if (!upd_newer(&u, GAME_VERSION)) set(UPD_CURRENT, NULL);
    else {
        LightLock_Lock(&s_lock);
        s_info = u;
        LightLock_Unlock(&s_lock);
        set(UPD_FOUND, NULL);
    }
    s_threadDone = true;
}

static void start(bool install)
{
    s32 prio = 0x30;
    int fail = install ? UPD_FAILED : UPD_CHECK_FAILED;
    if (netuds_active()) { set(fail, "LOCAL WIRELESS IS ACTIVE"); return; }
    if (!s_curl) s_curl = curl_global_init(CURL_GLOBAL_DEFAULT) == 0;
    s_stop = false;
    s_threadDone = false;
    s_install = install;
    s_got = 0;
    s_code[0] = 0;
    if (!install) memset(&s_info, 0, sizeof s_info);    // no thread runs here: what was found before is out of date
    set(install ? UPD_LOADING : UPD_CHECKING, NULL);
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    prio = prio + 8 > 0x3F ? 0x3F : prio + 8;
    s_thread = threadCreate(thread_main, NULL, STACK, (int)prio, -2, false);
    if (!s_thread) set(fail, "OUT OF MEMORY");
}

void updater_check(void)
{
    if (s_thread || updater_state() == UPD_DONE) return;
    start(false);
}

void updater_install(void)
{
    int st = updater_state();
    if (s_thread || (st != UPD_FOUND && st != UPD_FAILED) || s_info.size == 0) return;
    start(true);
}

void updater_cancel(void) { s_stop = true; }

void updater_frame(void)
{
    bool hold = s_thread && s_install;          // an install is not put to sleep or left half way
    if (hold != s_held) {
        s_held = hold;
        aptSetSleepAllowed(!hold);
        aptSetHomeAllowed(!hold);
    }
    if (!s_thread || !s_threadDone) return;
    threadJoin(s_thread, U64_MAX);
    threadFree(s_thread);
    s_thread = NULL;
}

// The thread sees s_stop in curl's progress callback, but not while the resolver is inside a DNS lookup
// (that call has no way to be interrupted and can take a minute). So the wait is bounded: a thread
// that is still inside the lookup after SHUTDOWN_WAIT_MS is let go (detached: it frees itself when the
// lookup returns, sees s_stop, and ends; the process may be gone by then), and libcurl is then left
// as it is, since that thread still uses it.
void updater_shutdown(void)
{
    bool orphan = false;
    s_stop = true;
    if (s_thread) {
        int i;
        for (i = 0; i < SHUTDOWN_WAIT_MS / 20 && !s_threadDone; i++) svcSleepThread(20 * 1000000LL);
        if (s_threadDone) {                     // set last by the thread: this join is a moment
            threadJoin(s_thread, U64_MAX);
            threadFree(s_thread);
        } else {
            log_printf("updater: exit while the thread is still in a lookup, not waiting for it");
            threadDetach(s_thread);
            orphan = true;
        }
        s_thread = NULL;
    }
    if (s_curl && !orphan) curl_global_cleanup();
    s_curl = false;
}

bool updater_busy(void) { return s_thread != NULL; }
// A copy taken under the lock: the check thread writes s_info (~170 bytes) just before it sets
// UPD_FOUND, and update_scene draws it in every state, so a read of s_info itself could be torn.
const UpdInfo *updater_info(void)
{
    static UpdInfo view;
    LightLock_Lock(&s_lock);
    view = s_info;
    LightLock_Unlock(&s_lock);
    return &view;
}

float updater_progress(void)
{
    LightLock_Lock(&s_lock);
    float p = s_info.size ? (float)s_got / (float)s_info.size : 0.0f;
    LightLock_Unlock(&s_lock);
    return p;
}

const char *updater_error(void) { return s_err; }
const char *updater_error_code(void) { return s_code; }
void updater_restart(void) { s_restart = true; }
bool updater_restart_wanted(void) { return s_restart; }
void updater_set_base(const char *base) { snprintf(s_base, sizeof s_base, "%s", base); }

bool updater_cmd(const char *text)
{
#ifdef AUTOTEST
    if (strncmp(text, "upd_base ", 9) == 0) updater_set_base(text + 9);
    else if (strcmp(text, "upd_check") == 0) updater_check();
    else if (strcmp(text, "upd_install") == 0) updater_install();
    else if (strcmp(text, "upd_status") == 0)
        log_printf("UPDSTATUS state=%d busy=%d have=%s new=%s got=%d%% error=\"%s\"", updater_state(), updater_busy(),
                   GAME_VERSION, s_info.verText, (int)(updater_progress() * 100.0f), s_err);
    else return false;
    return true;
#else
    (void)text;
    return false;
#endif
}
