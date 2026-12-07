// test_aufz_fuzz.c - robustness fuzzing of every loader (agent aufz, 2026-12-07).
// Valid data is built with the real writers, then mutated thousands of times (bit flips, truncation at every
// length, byte insertion / deletion, huge / negative counts, version field 0..255, random multi-mutations)
// and fed to the loader. Each case must: not crash, not hang (watchdog: 10 s without progress ends the run
// naming the case), refuse or accept consistently, leave the caller's data alone when it refuses, and an
// accepted load must hold the invariants the rest of the game relies on.
//   World save   wsfmt_decode / wsfmt_peek / worldsave_load_buf (+ wsio_upgrade, versions 1..11, the fixtures)
//   Design text  blueprint_load (versions 1..5)        Design QR  bpqr_unpack (formats 1..6, CRC repaired)
//   QR image     qr_decode_grid / qr_scan              Settings   settings_parse / settings_format
//   Update feed  upd_parse                             net.cfg    ngcfg_parse / ngcfg_srv_* (synthetic text only)
//   Slot lists   saveslots_*, savethumb_make, savename_rewrite (what saves.c / saves_extra.c call: those two
//                files include <3ds.h> and cannot be built on the host)
// This MinGW has no AddressSanitizer: tools/fuzz_loaders.sh links tests/fuzz_guard/aufz_guard.c (guard pages
// behind every heap block, canary on the slack) so an out-of-bounds read / write faults at once. Every input
// buffer here is an exact-size heap block for that reason. AUFZ_LEVEL=2 (env) runs the full sweeps.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOGDI
#define NOUSER
#include <windows.h>
#endif
#include "t.h"
#include "sim/blueprint.h"
#include "sim/blueprint_qr.h"
#include "sim/goals.h"
#include "sim/paint.h"
#include "sim/part_flip.h"
#include "sim/starters.h"
#include "sim/terrain.h"
#include "sim/world.h"
#include "core/qr.h"
#include "core/saveslots.h"
#include "core/settings_text.h"
#include "net/ngcfg.h"
#include "net/updfeed.h"
#include "../source/game/game.h"
#include "../source/game/savename.h"
#include "../source/game/savethumb.h"
#include "../source/game/worldsave.h"
#include "../source/game/worldsave_fmt.h"
#include "../source/game/worldsave_int.h"

#define FIX_DIR "tests/fixtures/"
static const char *scratch_path(void) {   // one per process: two runs side by side must not share a file
    static char path[64];
    if (!path[0]) snprintf(path, sizeof path, "build/aufz_scratch_%u.txt", (unsigned)
#ifdef _WIN32
        GetCurrentProcessId()
#else
        0
#endif
        );
    return path;
}
#define SCRATCH scratch_path()

// blueprint_save removes then renames; a virus scanner holding the file for a moment fails that on Windows: retry.
static int save_retry(const Craft *bp, const char *path) {
    for (int i = 0; i < 20; i++) {
        if (blueprint_save(bp, path) == 0) return 0;
#ifdef _WIN32
        Sleep(50);
#endif
    }
    return -1;
}

// ---------------------------------------------------------------- harness
static int aufz_level(void) {
    static int lv;
    if (!lv) { const char *e = getenv("AUFZ_LEVEL"); lv = e && atoi(e) >= 2 ? 2 : 1; }
    return lv;
}

static volatile long s_beat;
static const char *volatile s_phase = "";
static volatile long s_case;
static volatile int s_active;
static const unsigned char *volatile s_lastD;   // the input in flight, dumped when the watchdog fires
static volatile size_t s_lastN;
#ifdef _WIN32
static HANDLE s_mainThread;
#endif

#ifdef _WIN32
static LONG WINAPI crash_filter(EXCEPTION_POINTERS *ep) {
    printf("AUFZ CRASH 0x%08lx in phase '%s' case %ld\n", (unsigned long)ep->ExceptionRecord->ExceptionCode, s_phase, s_case);
    fflush(stdout);
    return EXCEPTION_CONTINUE_SEARCH;
}
static DWORD WINAPI watchdog(LPVOID arg) {
    long last = -1;
    int stuck = 0;
    (void)arg;
    for (;;) {
        Sleep(1000);
        if (!s_active) { stuck = 0; continue; }
        if (s_beat == last) {
            if (++stuck >= 10) {
                printf("AUFZ HANG: no progress for 10 s in phase '%s' case %ld\n", s_phase, s_case);
                fflush(stdout);
                if (s_mainThread && getenv("AUFZ_WHERE")) {   // where is it stuck: RIP and the return addresses on its stack, as offsets into the exe
                    CONTEXT cx;
                    char *base = (char *)GetModuleHandleA(NULL);
                    SuspendThread(s_mainThread);
                    cx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
                    if (GetThreadContext(s_mainThread, &cx)) {
                        unsigned long long *sp = (unsigned long long *)cx.Rsp;
                        printf("   rip +0x%llx\n", (unsigned long long)cx.Rip - (unsigned long long)base);
                        for (int q = 0; q < 400; q++)
                            if (sp[q] > (unsigned long long)base && sp[q] < (unsigned long long)base + 0x600000) printf("   stack +0x%llx\n", sp[q] - (unsigned long long)base);
                    }
                }
                if (s_lastD) { FILE *hf = fopen("build/aufz_hang_case.bin", "wb"); if (hf) { fwrite(s_lastD, 1, s_lastN, hf); fclose(hf); } }
                _exit(98);
            }
        } else { stuck = 0; last = s_beat; }
    }
    return 0;
}
#endif

static void arm(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
#ifdef _WIN32
    static int done;
    if (!done) {
        done = 1;
        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &s_mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
        SetUnhandledExceptionFilter(crash_filter);
        CreateThread(NULL, 0, watchdog, NULL, 0, NULL);
    }
#endif
    s_active = 1;
}
static void disarm(void) { s_active = 0; }
static void beat(const char *phase, long n) { s_phase = phase; s_case = n; s_beat++; }

static uint32_t s_rng = 0x2545F491u;
static uint32_t rnd(void) { s_rng ^= s_rng << 13; s_rng ^= s_rng >> 17; s_rng ^= s_rng << 5; return s_rng; }
static uint32_t rndn(uint32_t n) { return n ? rnd() % n : 0; }

static unsigned char *xdup(const void *p, size_t n) {   // exact-size heap copy (guard page right behind it)
    unsigned char *d = (unsigned char *)malloc(n ? n : 1);
    if (n) memcpy(d, p, n);
    return d;
}

static unsigned char *read_file(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    unsigned char *b = NULL;
    long len;
    *n = 0;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (len = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0) {
        b = (unsigned char *)malloc((size_t)len);
        if (b && fread(b, 1, (size_t)len, f) == (size_t)len) *n = (size_t)len;
    }
    fclose(f);
    return b;
}

// The byte values / replacement words every text format is tried with.
static const unsigned char k_bytes[] = { 0x00, '\n', '\r', ' ', '=', '|', '-', '+', '0', '9', 'a', 'Z', '%', ':', '.', 0x7F, 0x80, 0xFF };
static const char *const k_words[] = { "", "-", "-1", "0", "1", "2", "5", "6", "255", "256", "9999", "2147483647", "2147483648", "-2147483648",
    "4294967295", "4294967296", "99999999999999999999", "1e999", "-1e999", "nan", "inf", "-inf", "0x7fffffff", "1.5", "+5", "00000000",
    "ffffffff", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" };
#define NWORDS ((int)(sizeof k_words / sizeof k_words[0]))
#define NBYTES ((int)(sizeof k_bytes / sizeof k_bytes[0]))

typedef void (*TextCase)(const unsigned char *t, size_t n);

// Every mutation class on a text, each case an exact-size heap block handed to cb.
static int s_pct = 100;   // share of the generated cases actually run (slow loaders: file I/O per case)
static void mutate_text(const unsigned char *base, size_t n, const char *phase, int nrandom, TextCase cb) {
    long c = 0;
    size_t i, j, k, tokStart;
    int w, lv = aufz_level();
    size_t bitStride = lv >= 2 ? 1 : (n > 600 ? 5 : 1);
    unsigned char *m = (unsigned char *)malloc(n + 400);
#define RUN(d_, n_) do { if (s_pct >= 100 || rndn(100) < (uint32_t)s_pct) cb(d_, n_); } while (0)
    arm();
    for (i = 0; i <= n; i++) {   // truncation at every length
        beat(phase, c++);
        unsigned char *d = xdup(base, i);
        RUN(d, i);
        free(d);
    }
    for (i = 0; i < n * 8; i += bitStride) {   // bit flips
        beat(phase, c++);
        memcpy(m, base, n);
        m[i >> 3] ^= (unsigned char)(1u << (i & 7));
        unsigned char *d = xdup(m, n);
        RUN(d, n);
        free(d);
    }
    for (i = 0; i < n; i++) {   // delete one byte, insert one byte of each interesting value, overwrite with each
        beat(phase, c++);
        memcpy(m, base, i);
        memcpy(m + i, base + i + 1, n - i - 1);
        unsigned char *d = xdup(m, n - 1);
        RUN(d, n - 1);
        free(d);
        for (j = 0; j < (size_t)NBYTES; j++) {
            if (lv < 2 && (i + j) % 3) continue;
            beat(phase, c++);
            memcpy(m, base, i);
            m[i] = k_bytes[j];
            memcpy(m + i + 1, base + i, n - i);
            d = xdup(m, n + 1);
            RUN(d, n + 1);
            free(d);
            memcpy(m, base, n);
            m[i] = k_bytes[j];
            d = xdup(m, n);
            RUN(d, n);
            free(d);
        }
    }
    // every token (run of letters, digits, . - +) replaced by every word
    for (i = 0; i < n; i = tokStart + 1) {
        while (i < n && !((base[i] >= '0' && base[i] <= '9') || (base[i] >= 'a' && base[i] <= 'z') || (base[i] >= 'A' && base[i] <= 'Z') || base[i] == '-' || base[i] == '.')) i++;
        if (i >= n) break;
        tokStart = i;
        k = i;
        while (k < n && !(base[k] == ' ' || base[k] == '\n' || base[k] == '\r' || base[k] == '=' || base[k] == '|')) k++;
        if (lv < 2 && tokStart % 2) { tokStart = k > tokStart ? k - 1 : tokStart; continue; }
        for (w = 0; w < NWORDS; w++) {
            size_t wl = strlen(k_words[w]), tot = tokStart + wl + (n - k);
            beat(phase, c++);
            memcpy(m, base, tokStart);
            memcpy(m + tokStart, k_words[w], wl);
            memcpy(m + tokStart + wl, base + k, n - k);
            unsigned char *d = xdup(m, tot);
            RUN(d, tot);
            free(d);
        }
        tokStart = k > tokStart ? k - 1 : tokStart;
    }
    for (i = 0; i < (size_t)nrandom; i++) {   // 1..6 random edits
        size_t len = n;
        int e, ne = 1 + (int)rndn(6);
        beat(phase, c++);
        memcpy(m, base, n);
        for (e = 0; e < ne; e++) {
            size_t at = len ? rndn((uint32_t)len) : 0;
            switch (rndn(5)) {
            case 0: if (len) m[at] ^= (unsigned char)(1u << rndn(8)); break;
            case 1: if (len) m[at] = k_bytes[rndn(NBYTES)]; break;
            case 2: if (len > 1) { memmove(m + at, m + at + 1, len - at - 1); len--; } break;
            case 3: if (len + 1 < n + 390) { memmove(m + at + 1, m + at, len - at); m[at] = k_bytes[rndn(NBYTES)]; len++; } break;
            default: if (len) len = at; break;
            }
        }
        unsigned char *d = xdup(m, len);
        RUN(d, len);
        free(d);
    }
    free(m);
    disarm();
}
#undef RUN

// ---------------------------------------------------------------- world saves
static uint32_t fnv32(const unsigned char *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

// Length word + checksum made right for whatever the payload now is, so the mutation reaches the parser.
static void seal(unsigned char *d, size_t n) {
    if (n < WSH_SIZE) return;
    ws_put32(d + 20, (uint32_t)(n - WSH_SIZE));
    ws_put32(d + 24, fnv32(d + WSH_SIZE, n - WSH_SIZE));
}

static void make_world(World *w, Craft *bp, int rich) {
    static Craft c;
    blueprint_clear(bp);
    starter_build(rich ? 1 : 0, bp);
    world_init(w);
    blueprint_spawn(bp, &c, w->time, w->nextUid++, 0);
    snprintf(c.name, sizeof c.name, "Falcon");
    world_set_active(w, world_add_craft(w, &c));
    w->time = 3725.0;
    if (!rich) return;
    for (int k = 0; k < 3; k++) {   // docked ships, paint, flags, goals, records, pad / site: every optional field set
        Craft d;
        starter_build(k % STARTER_COUNT, bp);
        blueprint_spawn(bp, &d, w->time, w->nextUid++, 0);
        d.kind = k == 1 ? CRAFT_DEBRIS : k == 2 ? CRAFT_ASTRONAUT : CRAFT_ROCKET;
        d.soi = k;
        d.rec.flown = 1 + k; d.rec.topAlt = 1000.0 * k; d.been = 5u + (unsigned)k;
        d.driveM = 12.5f; d.driveBody = k; d.teleported = k & 1;
        d.keepUid = d.uid;
        for (int p = 0; p < d.nparts; p++) {
            d.parts[p].paint = paint_make(1 + p % 7, p % PAINT_PATTERNS);
            d.parts[p].ship = (uint8_t)(p % 3);
            d.parts[p].sizeW = 1.0f + 0.1f * (float)(p % 5);
            d.parts[p].inv = (uint8_t)(p & 1);
        }
        snprintf(d.ships[0].name, sizeof d.ships[0].name, "SHIP%d", k);
        snprintf(d.ships[1].name, sizeof d.ships[1].name, "OTHER%d", k);
        world_add_craft(w, &d);
    }
    for (int k = 0; k < 4; k++) {
        w->flags[k].body = k % BODY_COUNT;
        w->flags[k].ang = 0.5 * k;
        snprintf(w->flags[k].label, sizeof w->flags[k].label, "FLAG%d", k);
        w->flags[k].noGoal = (uint8_t)(k & 1);
    }
    w->nflags = 4;
    for (int b = 0; b < BODY_COUNT; b++) w->goals[b] = (uint16_t)goals_possible(b);
    w->warpIndex = 2;
    w->pad = 2;
    snprintf(w->saveName, sizeof w->saveName, "MY SAVE");
}

typedef struct { unsigned char *d; size_t n; const char *name; } Img;
static Img s_img[2];

static void need_images(void) {
    static World w; static Craft bp;
    if (s_img[0].d) return;
    for (int k = 0; k < 2; k++) {
        make_world(&w, &bp, k);
        size_t n = wsfmt_encoded_size(&w, &bp);
        s_img[k].d = (unsigned char *)malloc(n);
        s_img[k].n = n;
        s_img[k].name = k ? "rich" : "simple";
        if (wsfmt_encode(&w, &bp, "MY ROCKET", s_img[k].d, n) != n) { free(s_img[k].d); s_img[k].d = NULL; s_img[k].n = 0; }
    }
}

// What an accepted world must satisfy, written independently of worldsave_fmt.c's own checks.
static int world_sane(const World *w, const Craft *bp, char *why, size_t whyCap) {
#define BAD(...) do { snprintf(why, whyCap, __VA_ARGS__); return 0; } while (0)
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS) BAD("active %d", w->active);
    if (w->nflags < 0 || w->nflags > WORLD_MAX_FLAGS) BAD("nflags %d", w->nflags);
    if (w->warpIndex < 0 || w->warpIndex >= world_warp_count) BAD("warpIndex %d", w->warpIndex);
    if (w->nevents != 0) BAD("nevents %d", w->nevents);
    if (!isfinite(w->time)) BAD("time");
    if (w->pad > TERRAIN_MAX_PADS) BAD("pad %d", w->pad);
    for (int i = 0; i < w->nflags; i++)
        if (w->flags[i].body < 0 || w->flags[i].body >= BODY_COUNT || !isfinite(w->flags[i].ang)) BAD("flag %d", i);
    for (int b = 0; b < BODY_COUNT; b++)
        if (w->goals[b] & ~goals_possible(b)) BAD("goals %d", b);
    for (int i = -1; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = i < 0 ? bp : &w->crafts[i];
        if (c->nparts < 0 || c->nparts > CRAFT_MAX_PARTS) BAD("craft %d nparts %d", i, c->nparts);
        if ((int)c->kind < 0 || (int)c->kind > (int)CRAFT_ASTRONAUT) { if (c->alive) BAD("craft %d kind %d", i, (int)c->kind); }
        if (c->alive && i >= 0 && (c->soi < 0 || c->soi >= BODY_COUNT)) BAD("craft %d soi %d", i, c->soi);
        if (c->alive && i >= 0 && (c->orbit.body < 0 || c->orbit.body >= BODY_COUNT) && c->onRails) BAD("craft %d orbit.body %d", i, c->orbit.body);
        for (int p = 0; p < c->nparts; p++) {
            const Part *q = &c->parts[p];
            if (q->def >= P_COUNT) BAD("craft %d part %d def %d", i, p, q->def);
            if (q->parent < -1 || q->parent >= c->nparts) BAD("craft %d part %d parent %d", i, p, q->parent);
            if (q->ship > CRAFT_SHIPS) BAD("craft %d part %d ship %d", i, p, q->ship);
            if (q->dockWith > c->nparts) BAD("craft %d part %d dockWith %d", i, p, q->dockWith);
            if (c->alive && (!isfinite(q->x) || !isfinite(q->y) || !isfinite(q->fuel))) BAD("craft %d part %d not finite", i, p);
        }
        if (c->alive && (!isfinite(c->pos.x) || !isfinite(c->pos.y) || !isfinite(c->vel.x) || !isfinite(c->vel.y) || !isfinite(c->rot)))
            BAD("craft %d state not finite", i);
        // mass, inertia, centre and size are derived (craft_recompute runs in wsio_upgrade, after the loader's own checks)
        if (c->alive && (!isfinite(c->mass) || !isfinite(c->inertia) || !isfinite(c->com.x) || !isfinite(c->com.y) || !isfinite(c->halfExtent)))
            BAD("craft %d derived state not finite (mass %g inertia %g halfExtent %g)", i, (double)c->mass, (double)c->inertia, (double)c->halfExtent);
    }
    return 1;
#undef BAD
}

typedef struct { long cases, ok, fail, smoke; long byCode[10]; long badOk, badFail; char first[160]; } WsStat;
static WsStat s_ws;
static World *s_w, *s_wRef;
static Craft *s_bp, *s_bpRef;
static char s_nameRef[WSFMT_NAME_LEN];

static void ws_note(const char *fmt, const char *phase, long n, const char *why) {
    if (!s_ws.first[0]) snprintf(s_ws.first, sizeof s_ws.first, fmt, phase, n, why);
}

static int s_smoke;   // 1 = also step the world / load it through worldsave_load_buf for every Nth accepted case
static void ws_case(const unsigned char *d, size_t n) {
    char name[WSFMT_NAME_LEN], why[96], desc[WSFMT_DESC_LEN];
    int terrPads = terrain_pads(), terrSites = terrain_sites();
    unsigned char *keep = xdup(d, n);
    int r, peek;
    s_ws.cases++;
    s_lastD = d; s_lastN = n;
    memset(s_w, 0x5A, sizeof *s_w);
    memset(s_bp, 0x5A, sizeof *s_bp);
    memset(name, 0x5A, sizeof name);
    peek = wsfmt_peek(d, n, desc, sizeof desc);
    r = wsfmt_decode(d, n, s_w, s_bp, name);
    if (memcmp(keep, d, n) != 0) { s_ws.badOk++; ws_note("input modified (%s case %ld) %s", s_phase, s_case, ""); }
    free(keep);
    if (terrain_pads() != terrPads || terrain_sites() != terrSites) { s_ws.badOk++; ws_note("terrain state changed by decode (%s case %ld) %s", s_phase, s_case, ""); terrain_set_pads(terrPads); if (terrSites) terrain_set_sites(1); }
    if (r >= -7 && r <= 0) s_ws.byCode[-r]++;
    if (r != WSF_OK) {
        s_ws.fail++;
        if (memcmp(s_w, s_wRef, sizeof *s_w) != 0 || memcmp(s_bp, s_bpRef, sizeof *s_bp) != 0 || memcmp(name, s_nameRef, sizeof name) != 0) {
            s_ws.badFail++;
            ws_note("refused (%s case %ld) but the caller's data was touched%s", s_phase, s_case, "");
        }
        return;
    }
    s_ws.ok++;
    if (peek != WSF_OK) { s_ws.badOk++; ws_note("decode ok but peek %s", s_phase, s_case, ""); }
    if (!world_sane(s_w, s_bp, why, sizeof why)) { s_ws.badOk++; ws_note("accepted a bad world (%s case %ld): %s", s_phase, s_case, why); return; }
    if (s_smoke && s_ws.ok % s_smoke == 0) {   // what the game does next: load it, then run it a moment
        static GameState before;
        char w2[96];
        int rc;
        s_ws.smoke++;
        memcpy(&before, &g_game, sizeof before);
        rc = worldsave_load_buf(0, d, n);
        if (rc != 0) {   // load_buf re-checks after the re-stack (craft_relayout rebuilds mass / inertia): a refusal is fine if g_game is untouched
            if (memcmp(&g_game, &before, sizeof before) != 0) { s_ws.badOk++; ws_note("load_buf refused but changed g_game (%s case %ld)%s", s_phase, s_case, ""); }
            memcpy(&g_game, &before, sizeof before);
        }
        else {
            if (!world_sane(&g_game.world, &g_game.launched, w2, sizeof w2)) { s_ws.badOk++; ws_note("load_buf produced a bad world (%s case %ld): %s", s_phase, s_case, w2); }
            for (int i = 0; i < 3; i++) world_step(&g_game.world, 1.0 / 60.0);
            memcpy(&g_game, &before, sizeof before);
        }
    }
}

static void ws_report(const char *what) {
    printf("  aufz world save [%s]: %ld cases, %ld accepted, %ld refused (short %ld magic %ld version %ld sizes %ld crc %ld range %ld args %ld), %ld load+step\n",
           what, s_ws.cases, s_ws.ok, s_ws.fail, s_ws.byCode[1], s_ws.byCode[2], s_ws.byCode[3], s_ws.byCode[4], s_ws.byCode[5], s_ws.byCode[6], s_ws.byCode[7], s_ws.smoke);
}

static void ws_setup(void) {
    if (s_w) return;
    s_w = (World *)malloc(sizeof(World)); s_wRef = (World *)malloc(sizeof(World));
    s_bp = (Craft *)malloc(sizeof(Craft)); s_bpRef = (Craft *)malloc(sizeof(Craft));
    memset(s_wRef, 0x5A, sizeof(World));
    memset(s_bpRef, 0x5A, sizeof(Craft));
    memset(s_nameRef, 0x5A, sizeof s_nameRef);
    need_images();
}

// Sweeps of one file image. sealed: payload edits get a correct length word + checksum.
static void ws_sweep(const unsigned char *img, size_t n, const char *phase, int nrandom) {
    int lv = aufz_level();
    size_t i, j;
    long c = 0;
    unsigned char *m = (unsigned char *)malloc(n + 16);
    static const uint32_t k32[] = { 0, 1, 2, 3, 24, 25, 120, 121, 255, 256, 0xFFFF, 0x10000, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFEu, 0xFFFFFFFFu };
    arm();
    for (i = 0; i <= n; i++) {   // truncated at every length: header untouched / payload length + checksum repaired
        unsigned char *d;
        beat(phase, c++);
        d = xdup(img, i); ws_case(d, i); free(d);
        if (i >= WSH_SIZE) { memcpy(m, img, i); seal(m, i); d = xdup(m, i); ws_case(d, i); free(d); }
    }
    for (i = 0; i < n * 8; i += (lv >= 2 ? 1 : 23)) {   // every bit (default: every 23rd), sealed and not
        unsigned char *d;
        beat(phase, c++);
        memcpy(m, img, n);
        m[i >> 3] ^= (unsigned char)(1u << (i & 7));
        d = xdup(m, n); ws_case(d, n); free(d);
        if (i >> 3 >= WSH_SIZE) { seal(m, n); d = xdup(m, n); ws_case(d, n); free(d); }
    }
    for (i = WSH_SIZE; i < n; i++) {   // delete / insert a byte, sealed
        unsigned char *d;
        beat(phase, c++);
        memcpy(m, img, i); memcpy(m + i, img + i + 1, n - i - 1);
        seal(m, n - 1); d = xdup(m, n - 1); ws_case(d, n - 1); free(d);
        if (lv < 2 && i % 3) continue;
        memcpy(m, img, i); m[i] = 0xFF; memcpy(m + i + 1, img + i, n - i);
        seal(m, n + 1); d = xdup(m, n + 1); ws_case(d, n + 1); free(d);
        memcpy(m, img, i); m[i] = 0; memcpy(m + i + 1, img + i, n - i);
        seal(m, n + 1); d = xdup(m, n + 1); ws_case(d, n + 1); free(d);
    }
    for (i = WSH_SIZE; i + 4 <= n; i += (lv >= 2 ? 1 : 5)) {   // huge / negative counts: a 32-bit word stamped at every offset
        for (j = 0; j < sizeof k32 / sizeof k32[0]; j++) {
            unsigned char *d;
            if (lv < 2 && (i + j) % 2) continue;
            beat(phase, c++);
            memcpy(m, img, n);
            ws_put32(m + i, k32[j]);
            seal(m, n);
            d = xdup(m, n); ws_case(d, n); free(d);
        }
    }
    for (i = 0; i < 24; i += 4) {   // header words (sizes, length, checksum) stamped
        for (j = 0; j < sizeof k32 / sizeof k32[0]; j++) {
            unsigned char *d;
            beat(phase, c++);
            memcpy(m, img, n);
            ws_put32(m + i, k32[j]);
            d = xdup(m, n); ws_case(d, n); free(d);
        }
    }
    for (i = 0; i < 256; i++) {   // the version field 0..255 alone, and with every later-field cut off one byte at a time
        unsigned char *d;
        beat(phase, c++);
        memcpy(m, img, n);
        ws_put32(m + 4, (uint32_t)i);
        d = xdup(m, n); ws_case(d, n); free(d);
        for (j = 0; j < (lv >= 2 ? 40u : 8u); j++) {   // an older version's file is shorter: cut the tail and repair
            size_t cut = j * (lv >= 2 ? 1 : 5);
            if (cut >= n - WSH_SIZE) break;
            beat(phase, c++);
            memcpy(m, img, n - cut);
            ws_put32(m + 4, (uint32_t)i);
            seal(m, n - cut);
            d = xdup(m, n - cut); ws_case(d, n - cut); free(d);
        }
    }
    for (i = 0; i < (size_t)nrandom; i++) {   // random multi-edits of the payload, random version, sealed
        unsigned char *d;
        size_t len = n;
        int e, ne = 1 + (int)rndn(8);
        beat(phase, c++);
        memcpy(m, img, n);
        for (e = 0; e < ne; e++) {
            size_t at = WSH_SIZE + rndn((uint32_t)(n - WSH_SIZE));
            switch (rndn(4)) {
            case 0: m[at] ^= (unsigned char)(1u << rndn(8)); break;
            case 1: m[at] = (unsigned char)rndn(256); break;
            case 2: if (at + 4 <= len) ws_put32(m + at, k32[rndn(sizeof k32 / sizeof k32[0])]); break;
            default: if (at + 8 <= len) { ws_put32(m + at, rnd()); ws_put32(m + at + 4, rnd()); } break;   // a random double
            }
        }
        if (rndn(3) == 0) ws_put32(m + 4, 1 + rndn(WSFMT_VERSION));
        seal(m, len);
        d = xdup(m, len); ws_case(d, len); free(d);
    }
    free(m);
    disarm();
}

static void ws_check_clean(const char *what, int mustAccept) {
    ws_report(what);
    CHECK_MSG(s_ws.badOk == 0 && s_ws.badFail == 0, "%s: %ld accepted-bad, %ld refused-but-touched; first: %s", what, s_ws.badOk, s_ws.badFail, s_ws.first);
    if (mustAccept) CHECK_MSG(s_ws.ok > 0, "%s: no mutation was accepted, the fuzz never reached the payload", what);
}

TEST(aufz_world_images_are_the_real_writers) {
    need_images();
    for (int k = 0; k < 2; k++) {
        World w; Craft bp; char nm[WSFMT_NAME_LEN];
        CHECK_MSG(s_img[k].d != NULL, "image %d did not encode", k);
        if (!s_img[k].d) continue;
        printf("  aufz image %s: %u bytes\n", s_img[k].name, (unsigned)s_img[k].n);
        CHECK(ws_get32(s_img[k].d + 4) == WSFMT_VERSION);
        CHECK(wsfmt_decode(s_img[k].d, s_img[k].n, &w, &bp, nm) == WSF_OK);
    }
}

TEST(aufz_world_save_mutations) {
    ws_setup();
    for (int k = 0; k < 2; k++) {
        char ph[32];
        if (!s_img[k].d) { CHECK(0); continue; }
        memset(&s_ws, 0, sizeof s_ws);
        s_smoke = 40;
        snprintf(ph, sizeof ph, "world-%s", s_img[k].name);
        ws_sweep(s_img[k].d, s_img[k].n, ph, aufz_level() >= 2 ? 40000 : 2500);
        ws_check_clean(ph, 1);
    }
    s_smoke = 0;
}

// The old-version fixtures (v1 raw structs, v2..v7 field files) go through the same sweeps.
TEST(aufz_world_fixture_mutations) {
    static const char *const f[] = { "worldsave_v1.sav", "worldsave_v2.sav", "worldsave_v3.sav", "worldsave_v4.sav", "goal_worldsave_v6.sav",
                                     "worldsave_v6_13.sav", "worldsave_v7.sav", "worldsave_v7_15.sav", "worldsave_v7_pad.sav", "paint_worldsave_v7.sav", "runway_worldsave_v7.sav" };
    ws_setup();
    for (size_t k = 0; k < sizeof f / sizeof f[0]; k++) {
        char path[128], ph[64];
        if (aufz_level() < 2 && k != 0 && k != 1 && k != 3 && k != 4 && k != 8 && k != 9) continue;   // all of them at AUFZ_LEVEL=2
        size_t n;
        unsigned char *img;
        snprintf(path, sizeof path, FIX_DIR "%s", f[k]);
        img = read_file(path, &n);
        CHECK_MSG(img != NULL, "fixture %s missing", path);
        if (!img) continue;
        memset(&s_ws, 0, sizeof s_ws);
        s_smoke = 20;
        snprintf(ph, sizeof ph, "fixture-%s", f[k]);
        ws_case(img, n);   // the file itself loads
        CHECK_MSG(s_ws.ok == 1, "fixture %s does not load (%ld)", f[k], s_ws.fail);
        if (n > 20000) {   // v1 raw-struct files are 60+ KB: sample, bits every 97th
            unsigned char *m = (unsigned char *)malloc(n);
            long c = 0;
            arm();
            for (size_t i = 0; i < n * 8; i += (aufz_level() >= 2 ? 3 : 197)) {
                unsigned char *d;
                beat(ph, c++);
                memcpy(m, img, n);
                m[i >> 3] ^= (unsigned char)(1u << (i & 7));
                if (i >> 3 >= WSH_SIZE) seal(m, n);
                d = xdup(m, n); ws_case(d, n); free(d);
            }
            for (size_t i = 0; i <= n; i += (aufz_level() >= 2 ? 1 : 211)) {
                unsigned char *d;
                beat(ph, c++);
                memcpy(m, img, i);
                if (i >= WSH_SIZE) seal(m, i);
                d = xdup(m, i); ws_case(d, i); free(d);
            }
            for (int i = 0; i < (aufz_level() >= 2 ? 60000 : 2000); i++) {   // random words over the raw structs, sealed
                unsigned char *d;
                beat(ph, c++);
                memcpy(m, img, n);
                for (int e = 0; e < 4; e++) {
                    size_t at = WSH_SIZE + rndn((uint32_t)(n - WSH_SIZE - 4));
                    ws_put32(m + at, rndn(3) ? rnd() : (rndn(2) ? 0xFFFFFFFFu : 0x7FFFFFFFu));
                }
                seal(m, n);
                d = xdup(m, n); ws_case(d, n); free(d);
            }
            disarm();
            free(m);
        } else {
            ws_sweep(img, n, ph, aufz_level() >= 2 ? 15000 : 800);
        }
        ws_check_clean(f[k], 0);
        free(img);
    }
    s_smoke = 0;
}

// A refused slot leaves the running game exactly as it was (worldsave_load_buf into g_game).
TEST(aufz_world_refused_load_leaves_game_state) {
    static GameState before;
    unsigned char *m;
    long changed = 0, refused = 0, c = 0;
    ws_setup();
    memset(&g_game, 0, sizeof g_game);
    make_world(&g_game.world, &g_game.launched, 1);
    g_game.flightActive = 1;
    g_game.worldSlot = 3;
    g_game.savedTime = 12.5;
    memcpy(&before, &g_game, sizeof before);
    m = (unsigned char *)malloc(s_img[1].n);
    arm();
    for (size_t i = 0; i <= s_img[1].n + 4; i += (aufz_level() >= 2 ? 1 : 3)) {   // truncations, sealed and not, with junk after
        unsigned char *d;
        size_t len = i > s_img[1].n ? s_img[1].n : i;
        beat("load-truncate", c++);
        memcpy(m, s_img[1].d, len);
        if (i & 1 && len >= WSH_SIZE) seal(m, len);
        d = xdup(m, len);
        int rc = worldsave_load_buf(1, d, len);
        free(d);
        if (rc != 0) {
            refused++;
            if (memcmp(&before, &g_game, sizeof before) != 0) { changed++; memcpy(&g_game, &before, sizeof before); }
        } else memcpy(&g_game, &before, sizeof before);
    }
    for (int i = 0; i < (aufz_level() >= 2 ? 8000 : 800); i++) {   // random sealed edits
        unsigned char *d;
        size_t at = WSH_SIZE + rndn((uint32_t)(s_img[1].n - WSH_SIZE - 4));
        beat("load-random", c++);
        memcpy(m, s_img[1].d, s_img[1].n);
        ws_put32(m + at, rndn(2) ? 0xFFFFFFFFu : rnd());
        seal(m, s_img[1].n);
        d = xdup(m, s_img[1].n);
        int rc = worldsave_load_buf(1, d, s_img[1].n);
        free(d);
        if (rc != 0) {
            refused++;
            if (memcmp(&before, &g_game, sizeof before) != 0) { changed++; memcpy(&g_game, &before, sizeof before); }
        } else memcpy(&g_game, &before, sizeof before);
    }
    disarm();
    free(m);
    printf("  aufz load_buf: %ld refused loads, %ld changed g_game\n", refused, changed);
    CHECK(refused > 100);
    CHECK_MSG(changed == 0, "%ld refused loads changed g_game", changed);
    CHECK(worldsave_load_buf(1, NULL, 0) == -1);
    CHECK(worldsave_load_buf(-1, s_img[0].d, s_img[0].n) == -1);
    CHECK(worldsave_load_buf(WORLDSAVE_FILES, s_img[0].d, s_img[0].n) == -1);
}

// savename_rewrite / savethumb_make / worldsave_info_buf are what saves.c and saves_extra.c call on every slot file.
static void list_case(const unsigned char *d, size_t n) {
    static SaveThumb th;
    char desc[80];
    size_t out = 0;
    void *r;
    s_case++;
    desc[0] = 0;
    worldsave_info_buf(0, d, n, true, desc, (int)sizeof desc);
    CHECK_MSG(memchr(desc, 0, sizeof desc) != NULL, "worldsave_info_buf desc not terminated");
    savethumb_make(d, n, &th);
    CHECK_MSG(th.ok == 0 || (th.craft.nparts > 0 && th.craft.nparts <= CRAFT_MAX_PARTS && th.body >= 0 && th.body < BODY_COUNT), "thumb ok with bad data");
    r = savename_rewrite(d, n, "ABC DEF", &out);
    if (r) {
        World w; Craft bp;
        int rc = wsfmt_decode(r, out, &w, &bp, NULL);
        CHECK_MSG(rc == WSF_OK && strcmp(w.saveName, "ABC DEF") == 0, "rewrite not readable: rc %d", rc);
        if (rc != WSF_OK) { FILE *f = fopen("build/aufz_list_fail.bin", "wb"); if (f) { fwrite(d, 1, n, f); fclose(f); } }
        free(r);
    }
}

TEST(aufz_save_list_consumers) {
    unsigned char *m;
    long c = 0;
    ws_setup();
    m = (unsigned char *)malloc(s_img[1].n + 8);
    arm();
    for (size_t i = 0; i <= s_img[1].n; i += 7) {
        unsigned char *d;
        beat("list-trunc", c++);
        memcpy(m, s_img[1].d, i);
        if (i & 1 && i >= WSH_SIZE) seal(m, i);
        d = xdup(m, i); s_case = c; list_case(d, i); free(d);
    }
    for (int i = 0; i < (aufz_level() >= 2 ? 6000 : 600); i++) {
        unsigned char *d;
        size_t at = WSH_SIZE + rndn((uint32_t)(s_img[1].n - WSH_SIZE - 4));
        beat("list-random", c++);
        memcpy(m, s_img[1].d, s_img[1].n);
        ws_put32(m + at, rndn(2) ? 0xFFFFFFFFu : rnd());
        seal(m, s_img[1].n);
        d = xdup(m, s_img[1].n); s_case = c; list_case(d, s_img[1].n); free(d);
    }
    disarm();
    free(m);
    CHECK(savename_rewrite(NULL, 0, "X", &(size_t){0}) == NULL);
    CHECK(savename_rewrite(s_img[0].d, s_img[0].n, NULL, &(size_t){0}) == NULL);
    char nm[8] = { ' ', ' ', 'a', 'b', '\x01', 'c', ' ', ' ' };
    CHECK(savename_clean(nm, sizeof nm) >= 0);
    CHECK(savename_clean(nm, 0) == 0 && savename_clean(NULL, 5) == 0);
}

// ---------------------------------------------------------------- design text (blueprint_load)
static int design_sane(const Craft *bp, int allowEmpty, char *why, size_t cap) {
#define BAD2(...) do { snprintf(why, cap, __VA_ARGS__); return 0; } while (0)
    if (bp->nparts < 0 || bp->nparts > CRAFT_MAX_PARTS) BAD2("nparts %d", bp->nparts);
    if (!allowEmpty && bp->nparts < 1) BAD2("empty");
    if (memchr(bp->name, 0, sizeof bp->name) == NULL) BAD2("name not terminated");
    for (int i = 0; i < bp->nparts; i++) {
        const Part *p = &bp->parts[i];
        if (p->def >= P_COUNT || !part_buildable(p->def)) BAD2("part %d def %d", i, p->def);
        if (p->parent < -1 || p->parent >= i) BAD2("part %d parent %d", i, p->parent);
        if (p->parent < 0 && p->attach != ATT_ROOT) BAD2("part %d root with attach %d", i, p->attach);
        if (p->attach > ATT_SIDE_R) BAD2("part %d attach %d", i, p->attach);
        if (p->stage < -1 || p->stage >= CRAFT_MAX_PARTS) BAD2("part %d stage %d", i, p->stage);
        if (!paint_ok(p->paint)) BAD2("part %d paint %d", i, p->paint);
        if (!isfinite(p->x) || !isfinite(p->y) || !isfinite(p->attOff) || !isfinite(p->sizeW) || !isfinite(p->sizeH) || !isfinite(p->emptyFrac) || !isfinite(p->fuel))
            BAD2("part %d not finite", i);
        if (fabsf(p->attOff) > 64.0f || p->sizeW < 0.0f || p->sizeW > 20.0f || p->sizeH < 0.0f || p->sizeH > 20.0f || p->emptyFrac < 0.0f || p->emptyFrac > 1.0f)
            BAD2("part %d out of range", i);
    }
    return 1;
#undef BAD2
}

static long s_bpCases, s_bpOk, s_bpBad, s_bpWrongClear;
static char s_bpFirst[160];

static void bp_case(const unsigned char *d, size_t n) {
    static Craft bp;
    char why[96];
    FILE *f = fopen(SCRATCH, "wb");
    int rc;
    s_bpCases++;
    if (getenv("AUFZ_VERBOSE") && s_bpCases % 1000 == 0) { printf("   bp cases %ld\n", s_bpCases); }
    if (!f) return;
    fwrite(d, 1, n, f);
    fclose(f);
    memset(&bp, 0x5A, sizeof bp);
    rc = blueprint_load(&bp, SCRATCH);
    if (rc == 0) {
        s_bpOk++;
        if (!design_sane(&bp, 1, why, sizeof why)) { s_bpBad++; if (!s_bpFirst[0]) snprintf(s_bpFirst, sizeof s_bpFirst, "%s case %ld: %s", s_phase, s_case, why); }
    } else if (bp.nparts != 0 || bp.name[0] == 0x5A) {   // refused: the design is cleared (documented), never half loaded
        s_bpWrongClear++;
        if (!s_bpFirst[0]) snprintf(s_bpFirst, sizeof s_bpFirst, "%s case %ld: refused but nparts=%d", s_phase, s_case, bp.nparts);
    }
}

static void design_samples(Craft out[6]) {
    for (int k = 0; k < 6; k++) blueprint_clear(&out[k]);
    starter_build(0, &out[0]);                      // plain, version 2
    starter_build(1, &out[1]);                      // painted, version 4 (patterns: QR 5)
    for (int i = 0; i < out[1].nparts; i++) out[1].parts[i].paint = paint_make(1 + i % 7, i % PAINT_PATTERNS);
    starter_build(2, &out[2]);                      // pieces (version 3): a loose tank root
    {
        int t = out[2].nparts++;
        memset(&out[2].parts[t], 0, sizeof out[2].parts[t]);
        out[2].parts[t].def = P_TANK_2x2; out[2].parts[t].parent = -1; out[2].parts[t].stage = -1; out[2].parts[t].x = 7.5f; out[2].parts[t].y = -3.0f;
    }
    starter_build(0, &out[3]);                      // upside-down tank (version 5 / QR 6)
    for (int i = 0; i < out[3].nparts; i++)
        if (part_flip_ok(out[3].parts[i].def) && out[3].parts[i].parent >= 0 && out[3].parts[i].attach <= ATT_BOTTOM) { out[3].parts[i].flip = 1; break; }
    starter_build(1, &out[4]);                      // sized tanks and fill
    for (int i = 0; i < out[4].nparts; i++) if (g_parts[out[4].parts[i].def].kind == PK_TANK) { out[4].parts[i].sizeW = 1.5f; out[4].parts[i].emptyFrac = 0.25f; out[4].parts[i].attOff = 0.5f; }
    for (int i = 0; i < out[4].nparts; i++) out[4].parts[i].paint = paint_make(1 + i % 7, i % 2);   // painted, nothing past the stripe: QR format 4
    blueprint_clear(&out[5]);                       // a big design: as many parts as will attach
    blueprint_place_root(&out[5], P_POD1);
    for (int i = 1; i < 110; i++) {
        int def = (int)rndn(P_COUNT), par = (int)rndn((uint32_t)out[5].nparts), at = 1 + (int)rndn(4);
        if (!part_buildable(def)) continue;
        blueprint_attach(&out[5], def, par, at, 0.0f, 0);
    }
    blueprint_autostage(&out[5]);
    snprintf(out[5].name, sizeof out[5].name, "BIG");
}

TEST(aufz_blueprint_text_mutations) {
    static Craft samples[6];
    int ver[6];
    long total = 0;
    design_samples(samples);
    for (int k = 0; k < 6; k++) {
        unsigned char *txt;
        size_t n;
        char ph[40];
        blueprint_text_ver(&samples[k]);
        ver[k] = blueprint_text_ver(&samples[k]);
        CHECK_MSG(save_retry(&samples[k], SCRATCH) == 0, "sample %d did not save", k);
        txt = read_file(SCRATCH, &n);
        CHECK(txt != NULL);
        if (!txt) continue;
        s_bpCases = s_bpOk = s_bpBad = s_bpWrongClear = 0;
        s_bpFirst[0] = 0;
        snprintf(ph, sizeof ph, "text-%d(v%d,%dp)", k, ver[k], samples[k].nparts);
        bp_case(txt, n);
        CHECK_MSG(s_bpOk == 1, "sample %d does not load back", k);
        if (k < 5) {   // the big one is ~7 KB of text: random edits only, below
            s_pct = aufz_level() >= 2 ? 100 : 5;
            mutate_text(txt, n, ph, aufz_level() >= 2 ? 20000 : 300, bp_case);
            s_pct = 100;
        } else {
            long c = 0;
            arm();
            for (int i = 0; i < (aufz_level() >= 2 ? 15000 : 300); i++) {
                size_t len = n;
                unsigned char *m = xdup(txt, n), *d;
                int ne = 1 + (int)rndn(5);
                beat(ph, c++);
                for (int e = 0; e < ne; e++) {
                    size_t at = rndn((uint32_t)len);
                    if (rndn(2)) m[at] = k_bytes[rndn(NBYTES)]; else if (rndn(2)) m[at] ^= (unsigned char)(1u << rndn(8)); else len = at ? at : 1;
                }
                d = xdup(m, len); free(m);
                bp_case(d, len);
                free(d);
            }
            disarm();
            for (size_t i = 0; i <= n; i += (aufz_level() >= 2 ? 13 : 97)) { unsigned char *d = xdup(txt, i); bp_case(d, i); free(d); }
        }
        total += s_bpCases;
        printf("  aufz blueprint text [%s]: %ld cases, %ld accepted\n", ph, s_bpCases, s_bpOk);
        CHECK_MSG(s_bpBad == 0 && s_bpWrongClear == 0, "%s: %ld accepted-bad, %ld refused-not-cleared; first: %s", ph, s_bpBad, s_bpWrongClear, s_bpFirst);
        free(txt);
    }
    // the version line 0..255 / negative / huge, with the rest valid; and counts
    {
        unsigned char *txt;
        size_t n;
        char line[96];
        FILE *f;
        save_retry(&samples[1], SCRATCH);
        txt = read_file(SCRATCH, &n);
        s_bpFirst[0] = 0; s_bpBad = s_bpWrongClear = 0;
        s_phase = "text-version";
        for (int v = -300; v <= 300; v++) {
            const char *rest = (const char *)memchr(txt, '\n', n);
            f = fopen(SCRATCH, "wb");
            fprintf(f, "SKYTILLER_CRAFT %d", v);
            fwrite(rest, 1, n - (size_t)(rest - (const char *)txt), f);
            fclose(f);
            s_case = v;
            {
                Craft *bp = (Craft *)malloc(sizeof *bp);
                int rc = blueprint_load(bp, SCRATCH);
                CHECK_MSG(rc != 0 || (v >= 1 && v <= 5), "version %d accepted", v);
                if (rc == 0 && !design_sane(bp, 1, line, sizeof line)) { s_bpBad++; snprintf(s_bpFirst, sizeof s_bpFirst, "version %d: %s", v, line); }
                free(bp);
            }
        }
        for (int k = 0; k < 14; k++) {
            static const char *const cnt[] = { "-1", "0", "1", "119", "120", "121", "127", "128", "255", "2147483647", "-2147483648", "4294967296", "99999999999999999999", "" };
            f = fopen(SCRATCH, "wb");
            fprintf(f, "SKYTILLER_CRAFT 2\nname X\nparts %s\n", cnt[k]);
            for (int i = 0; i < 130; i++) fprintf(f, "pod -1 0 0 0 0 -1 0 0 0\n");
            fclose(f);
            s_case = 1000 + k;
            {
                Craft *bp = (Craft *)malloc(sizeof *bp);
                int rc = blueprint_load(bp, SCRATCH);
                if (rc == 0 && !design_sane(bp, 1, line, sizeof line)) { s_bpBad++; snprintf(s_bpFirst, sizeof s_bpFirst, "count %s: %s", cnt[k], line); }
                free(bp);
            }
        }
        CHECK_MSG(s_bpBad == 0, "version / count sweep: %s", s_bpFirst);
        free(txt);
    }
    printf("  aufz blueprint text: %ld cases in all\n", total);
    remove(SCRATCH);
}

// ---------------------------------------------------------------- design QR
static const char s_b45[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";
static unsigned crc16x(const uint8_t *d, int n) {
    unsigned c = 0xFFFF;
    for (int i = 0; i < n; i++) { c ^= (unsigned)d[i] << 8; for (int k = 0; k < 8; k++) c = ((c << 1) ^ ((c & 0x8000) ? 0x1021u : 0u)) & 0xFFFFu; }
    return c;
}
static int b45_decode(const char *t, int len, uint8_t *o) {
    int n = 0;
    for (int i = 0; i < len; i += 3) {
        int chars = len - i >= 3 ? 3 : 2;
        unsigned v = 0, m = 1;
        for (int c = 0; c < chars; c++, m *= 45) v += (unsigned)(strchr(s_b45, t[i + c]) - s_b45) * m;
        if (chars == 3) o[n++] = (uint8_t)(v >> 8);
        o[n++] = (uint8_t)v;
    }
    return n;
}
// raw[0..n-3] payload; CRC rewritten in the last two bytes; text out (NUL-terminated); returns its length. v > 0xFFFF groups are possible
// only for invalid raw (never made here).
static int b45_encode_crc(uint8_t *raw, int n, char *out) {
    int k = 6;
    unsigned c = crc16x(raw, n - 2);
    raw[n - 2] = (uint8_t)(c >> 8);
    raw[n - 1] = (uint8_t)c;
    memcpy(out, "SKYT1:", 6);
    for (int i = 0; i < n; i += 2) {
        unsigned v = i + 1 < n ? (unsigned)raw[i] * 256u + raw[i + 1] : raw[i];
        int chars = i + 1 < n ? 3 : 2;
        for (int j = 0; j < chars; j++, v /= 45) out[k++] = s_b45[v % 45];
    }
    out[k] = 0;
    return k;
}

static long s_qrCases, s_qrOk, s_qrBad, s_qrNotClear, s_qrNoRepack;
static char s_qrFirst[160];
static int s_qrFormats[8];

static void qr_check_text(const char *text, int len) {   // text must be an exact-size heap block (not NUL-terminated)
    static Craft bp, b2;
    char why[96], again[BPQR_TEXT_MAX];
    int rc;
    s_qrCases++;
    memset(&bp, 0x5A, sizeof bp);
    rc = bpqr_unpack(text, len, &bp);
    if (rc == 0) {
        s_qrOk++;
        if (!design_sane(&bp, 0, why, sizeof why)) { s_qrBad++; if (!s_qrFirst[0]) snprintf(s_qrFirst, sizeof s_qrFirst, "%s case %ld: %s", s_phase, s_case, why); }
        else {   // share it again: must pack, and read back as the same parts
            int n = bpqr_pack(&bp, NULL, again, sizeof again);
            if (n < 0) s_qrNoRepack++;
            else if (bpqr_unpack(again, n, &b2) != 0 || b2.nparts != bp.nparts) { s_qrBad++; if (!s_qrFirst[0]) snprintf(s_qrFirst, sizeof s_qrFirst, "%s case %ld: repack does not read back", s_phase, s_case); }
        }
    } else if (bp.nparts != 0) {
        s_qrNotClear++;
        if (!s_qrFirst[0]) snprintf(s_qrFirst, sizeof s_qrFirst, "%s case %ld: refused, nparts=%d", s_phase, s_case, bp.nparts);
    }
}

static void qr_text_cb(const unsigned char *t, size_t n) { qr_check_text((const char *)t, (int)n); }

// A raw payload (CRC included) -> text -> unpack, as an exact-size block.
static void qr_raw_case(const uint8_t *raw, int n) {
    static char text[BPQR_TEXT_MAX + 64];
    uint8_t tmp[1500];
    int len;
    if (n < 3 || n > 1480) return;
    memcpy(tmp, raw, (size_t)n);
    len = b45_encode_crc(tmp, n, text);
    char *e = (char *)malloc((size_t)len);
    memcpy(e, text, (size_t)len);
    qr_check_text(e, len);
    free(e);
}

TEST(aufz_blueprint_qr_mutations) {
    static Craft samples[6];
    static char text[BPQR_TEXT_MAX];
    static uint8_t raw[1500], m[1500];
    design_samples(samples);
    for (int k = 0; k < 6; k++) {
        int n = bpqr_pack(&samples[k], NULL, text, sizeof text), nb, lv = aufz_level();
        char ph[40];
        long c = 0;
        CHECK_MSG(n > 0, "sample %d does not pack", k);
        if (n <= 0) continue;
        nb = b45_decode(text + 6, n - 6, raw);
        s_qrFormats[raw[0] >> 4 & 7]++;
        s_qrCases = s_qrOk = s_qrBad = s_qrNotClear = s_qrNoRepack = 0;
        s_qrFirst[0] = 0;
        snprintf(ph, sizeof ph, "qr-%d(fmt%d,%dp,%dB)", k, raw[0] >> 4, samples[k].nparts, nb);
        s_phase = ph;
        arm();
        {   // the clean one, and its length parameter cut / stretched on an exact-size block
            char *e = (char *)malloc((size_t)n);
            memcpy(e, text, (size_t)n);
            s_case = 0;
            qr_check_text(e, n);
            CHECK_MSG(s_qrOk == 1, "%s does not read back", ph);
            for (int len = -3; len <= n; len++) { beat(ph, c++); s_case = c; qr_check_text(e, len); }
            free(e);
        }
        mutate_text((const unsigned char *)text, (size_t)n, ph, lv >= 2 ? 6000 : 800, qr_text_cb);   // text-level damage (CRC catches it)
        arm();
        for (int i = 0; i < nb * 8; i++) {   // every single bit, CRC repaired
            beat(ph, c++); s_case = c;
            memcpy(m, raw, (size_t)nb);
            m[i >> 3] ^= (uint8_t)(0x80 >> (i & 7));
            qr_raw_case(m, nb);
        }
        for (int len = 3; len <= nb; len++) { beat(ph, c++); s_case = c; qr_raw_case(raw, len); }   // cut at every length, CRC repaired
        for (int i = 0; i < nb - 2; i++) {   // delete / insert / stamp one payload byte
            beat(ph, c++); s_case = c;
            memcpy(m, raw, (size_t)i); memcpy(m + i, raw + i + 1, (size_t)(nb - i - 1));
            qr_raw_case(m, nb - 1);
            for (int v = 0; v < 256; v += (lv >= 2 ? 1 : 15)) {
                memcpy(m, raw, (size_t)nb);
                m[i] = (uint8_t)v;
                qr_raw_case(m, nb);
                memcpy(m, raw, (size_t)i); m[i] = (uint8_t)v; memcpy(m + i + 1, raw + i, (size_t)(nb - i));
                qr_raw_case(m, nb + 1);
            }
        }
        for (int f = 0; f < 16; f++) {   // the format nibble 0..15 on every design
            beat(ph, c++); s_case = c;
            memcpy(m, raw, (size_t)nb);
            m[0] = (uint8_t)((f << 4) | (m[0] & 15));
            qr_raw_case(m, nb);
        }
        for (int i = 0; i < (lv >= 2 ? 60000 : 8000); i++) {   // 1..8 random bit-level edits, CRC repaired
            int ne = 1 + (int)rndn(8), len = nb;
            beat(ph, c++); s_case = c;
            memcpy(m, raw, (size_t)nb);
            for (int e = 0; e < ne; e++) {
                int at = (int)rndn((uint32_t)(len - 2));
                if (rndn(3) == 0) m[at] = (uint8_t)rndn(256);
                else if (rndn(2)) m[at] ^= (uint8_t)(1u << rndn(8));
                else if (rndn(2) && len > 6) { memmove(m + at, m + at + 1, (size_t)(len - at - 1)); len--; }
                else if (len < 1400) { memmove(m + at + 1, m + at, (size_t)(len - at)); m[at] = (uint8_t)rndn(256); len++; }
            }
            qr_raw_case(m, len);
        }
        disarm();
        printf("  aufz design QR [%s]: %ld cases, %ld accepted (%ld could not be re-shared)\n", ph, s_qrCases, s_qrOk, s_qrNoRepack);
        CHECK_MSG(s_qrBad == 0 && s_qrNotClear == 0, "%s: %ld accepted-bad, %ld refused-not-cleared; first: %s", ph, s_qrBad, s_qrNotClear, s_qrFirst);
        CHECK_MSG(s_qrOk > 1, "%s: no edit survived, the fuzz never reached the part parser", ph);
    }
    {   // the samples must have covered the formats the task names (2..6)
        int covered = 0;
        for (int f = 2; f <= 6; f++) covered += s_qrFormats[f] > 0;
        CHECK_MSG(covered == 5, "samples cover only %d of the QR formats 2..6", covered);
    }
}

// ---------------------------------------------------------------- QR image decoder
TEST(aufz_qr_image_decoder) {
    static QrCode q, m;
    static uint8_t out[QR_MAX_DATA + 16], work[200000];
    static uint8_t img[160 * 120];
    int len = 0, accepted = 0, cases = 0;
    long c = 0;
    arm();
    // a real code, then random module damage from 1 flip up to well past what Reed-Solomon can mend
    CHECK(qr_encode((const uint8_t *)"SKYT1:HELLO WORLD 0123456789", 28, QR_MODE_AUTO, QR_ECL_M, 1, 10, -1, &q) == 0);
    for (int i = 0; i < (aufz_level() >= 2 ? 4000 : 600); i++) {
        int flips = 1 + (int)rndn(i % 7 == 0 ? q.size * q.size / 3 : 40);
        beat("qr-grid", c++);
        memcpy(&m, &q, sizeof m);
        for (int f = 0; f < flips; f++) m.m[rndn((uint32_t)(q.size * q.size))] ^= 1;
        len = -1;
        if (qr_decode_grid(&m, out, (int)sizeof out, &len) == 0) { accepted++; if (len < 0 || len > QR_MAX_DATA) CHECK_MSG(0, "decode length %d", len); }
        cases++;
    }
    // random grids of every version
    for (int ver = 1; ver <= QR_MAX_VER; ver++) {
        for (int k = 0; k < (aufz_level() >= 2 ? 40 : 6); k++) {
            beat("qr-random-grid", c++);
            memset(&m, 0, sizeof m);
            m.ver = ver; m.size = ver * 4 + 17; m.ecl = (int)rndn(4); m.mask = (int)rndn(8);
            for (int i = 0; i < m.size * m.size; i++) m.m[i] = (uint8_t)(rnd() & 1);
            len = -1;
            if (qr_decode_grid(&m, out, (int)sizeof out, &len) == 0 && (len < 0 || len > QR_MAX_DATA)) CHECK_MSG(0, "random grid length %d", len);
            cases++;
        }
    }
    // pictures: noise, stripes, a damaged real code at every size; the scan must find nothing wrong or a clean result
    CHECK(qr_encode((const uint8_t *)"SKYT1:ABC", 9, QR_MODE_AUTO, QR_ECL_L, 1, 3, -1, &q) == 0);
    for (int i = 0; i < (aufz_level() >= 2 ? 1500 : 200); i++) {
        int w = 8 + (int)rndn(153), h = 8 + (int)rndn(113);
        beat("qr-scan", c++);
        if ((int)sizeof work < qr_scan_work_size(w, h)) continue;
        for (int p = 0; p < w * h; p++) img[p] = (uint8_t)(i % 3 == 0 ? rnd() : i % 3 == 1 ? ((p / (1 + i % 11)) & 1) * 255 : 200);
        if (i % 4 == 0) {   // paint the code in, flip some pixels
            int s = 3;
            for (int y = 0; y < q.size * s && y < h; y++)
                for (int x = 0; x < q.size * s && x < w; x++) img[y * w + x] = q.m[(y / s) * q.size + x / s] ? 0 : 255;
            for (int f = 0; f < 30; f++) img[rndn((uint32_t)(w * h))] ^= 0xFF;
        }
        len = -1;
        if (qr_scan(img, w, h, work, out, (int)sizeof out, &len) == 0 && (len < 0 || len > QR_MAX_DATA)) CHECK_MSG(0, "scan length %d", len);
        cases++;
    }
    disarm();
    printf("  aufz QR image decoder: %d cases, %d decoded\n", cases, accepted);
    CHECK(cases > 800);
}

// ---------------------------------------------------------------- settings
static long s_setCases, s_setBad;
static char s_setFirst[160];

static void set_case(const unsigned char *t, size_t n) {
    Settings s, ref;
    char *z = (char *)malloc(n + 1);   // settings_parse wants a NUL-terminated string (save_read_file adds one)
    s_setCases++;
    memcpy(z, t, n);
    z[n] = 0;
    memset(&s, 0, sizeof s);
    s.soundVol = 7; s.musicVol = 3; s.fpsMode = 30;
    ref = s;
    settings_parse(z, &s);
    free(z);
    if (s.soundVol < 0 || s.soundVol > 10 || s.musicVol < 0 || s.musicVol > 10 || (s.noNavball != 0 && s.noNavball != 1) || (s.noVelArrow != 0 && s.noVelArrow != 1)) {
        s_setBad++;
        if (!s_setFirst[0]) snprintf(s_setFirst, sizeof s_setFirst, "vol %d/%d nav %d vel %d", s.soundVol, s.musicVol, s.noNavball, s.noVelArrow);
    }
    if (n == 0 && memcmp(&s, &ref, sizeof s) != 0) { s_setBad++; snprintf(s_setFirst, sizeof s_setFirst, "empty file changed the settings"); }
}

TEST(aufz_settings_mutations) {
    Settings s;
    char buf[400];
    int n;
    unsigned char *txt;
    memset(&s, 0, sizeof s);
    s.showFps = 1; s.fpsMode = 60; s.soundVol = 10; s.musicVol = 4; s.leftHand = 1; s.noNavball = 1;
    n = settings_format(&s, buf, sizeof buf);
    CHECK(n > 0);
    txt = xdup(buf, (size_t)n);
    s_setCases = s_setBad = 0;
    mutate_text(txt, (size_t)n, "settings", aufz_level() >= 2 ? 30000 : 4000, set_case);
    free(txt);
    printf("  aufz settings: %ld cases\n", s_setCases);
    CHECK_MSG(s_setBad == 0, "%ld bad results; first: %s", s_setBad, s_setFirst);
    // format: every capacity, never past it, never an unterminated or cut line
    for (int cap = 0; cap <= n + 2; cap++) {
        char *b = (char *)malloc((size_t)cap ? (size_t)cap : 1);
        int r = settings_format(&s, b, cap);
        CHECK_MSG(cap >= n + 1 ? r == n : r == -1 || r == n, "format cap %d -> %d (len %d)", cap, r, n);
        free(b);
    }
    {   // round trip
        Settings back;
        char *z = (char *)malloc((size_t)n + 1);
        memcpy(z, buf, (size_t)n); z[n] = 0;
        memset(&back, 0, sizeof back);
        settings_parse(z, &back);
        free(z);
        CHECK(memcmp(&back, &s, sizeof s) == 0);
    }
}

// ---------------------------------------------------------------- update feed
static long s_upCases, s_upOk, s_upBad;
static char s_upFirst[160];

static void up_case(const unsigned char *t, size_t n) {
    UpdInfo u, z;
    int rc, a, b, c, i, dots = 0;
    s_upCases++;
    memset(&u, 0x5A, sizeof u);
    rc = upd_parse(&u, (const char *)t, n);
    if (rc != 0) {
        memset(&z, 0, sizeof z);
        if (memcmp(&u, &z, sizeof u) != 0) { s_upBad++; if (!s_upFirst[0]) snprintf(s_upFirst, sizeof s_upFirst, "refused but *u not zero"); }
        return;
    }
    s_upOk++;
    for (i = 0; u.verText[i]; i++) if (u.verText[i] == '.') dots++; else if (u.verText[i] < '0' || u.verText[i] > '9') dots = 99;
    if (i == 0 || i >= (int)sizeof u.verText || dots != 2 || sscanf(u.verText, "%d.%d.%d", &a, &b, &c) != 3 || a != u.ver[0] || b != u.ver[1] || c != u.ver[2] ||
        a > 999 || b > 999 || c > 999 || u.size == 0 || u.size > UPD_MAX_SIZE || u.nnotes < 0 || u.nnotes > UPD_NOTES) {
        s_upBad++;
        if (!s_upFirst[0]) snprintf(s_upFirst, sizeof s_upFirst, "accepted bad feed: ver '%s' size %u notes %d", u.verText, (unsigned)u.size, u.nnotes);
        return;
    }
    for (int k = 0; k < u.nnotes; k++) {
        size_t l = strlen(u.note[k]);
        if (l == 0 || l >= UPD_NOTE_LEN) { s_upBad++; snprintf(s_upFirst, sizeof s_upFirst, "note %d length %u", k, (unsigned)l); }
        for (size_t j = 0; j < l; j++) if (u.note[k][j] < ' ' || u.note[k][j] > 'Z') { s_upBad++; snprintf(s_upFirst, sizeof s_upFirst, "note char %d", u.note[k][j]); }
    }
    {   // the address built from it holds nothing but the version
        char url[160];
        int r = upd_url(url, sizeof url, "https://example.test/x", &u);
        if (r == 0 && strlen(url) != strlen("https://example.test/x/releases/download/v/skytiller.cia") + strlen(u.verText)) { s_upBad++; snprintf(s_upFirst, sizeof s_upFirst, "url shape"); }
        if (upd_url(url, 5, "https://example.test/x", &u) == 0) { s_upBad++; snprintf(s_upFirst, sizeof s_upFirst, "upd_url ignored a tiny cap"); }
        if (upd_url(url, 0, "https://example.test/x", &u) == 0) { s_upBad++; snprintf(s_upFirst, sizeof s_upFirst, "upd_url ignored cap 0"); }
    }
}

TEST(aufz_update_feed_mutations) {
    static const char good[] = "skytiller-update 1\nversion=0.3.2\nsize=4731840\nsha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n"
                               "note=WHAT IS NEW\nnote=Second line 100%\r\nnote=a\nnote=b\nnote=c\nnote=d\nnote=e\n";
    unsigned char *t = xdup(good, sizeof good - 1);
    int v[3];
    s_upCases = s_upOk = s_upBad = 0;
    s_upFirst[0] = 0;
    up_case(t, sizeof good - 1);
    CHECK_MSG(s_upOk == 1, "the good feed does not parse");
    mutate_text(t, sizeof good - 1, "updfeed", aufz_level() >= 2 ? 40000 : 5000, up_case);
    free(t);
    printf("  aufz update feed: %ld cases, %ld accepted\n", s_upCases, s_upOk);
    CHECK_MSG(s_upBad == 0, "%ld bad results; first: %s", s_upBad, s_upFirst);
    CHECK(s_upOk > 5);
    {   // oversize and NUL
        char *big = (char *)malloc(5000);
        UpdInfo u;
        memset(big, 'A', 5000);
        memcpy(big, good, sizeof good - 1);
        CHECK(upd_parse(&u, big, 5000) == -1);
        CHECK(upd_parse(&u, big, 2049) == -1);
        CHECK(upd_parse(&u, NULL, 10) == -1);
        CHECK(upd_parse(&u, good, 0) == -1);
        free(big);
    }
    for (int i = 0; i < 4000; i++) {   // version strings alone
        char s[16];
        int n = (int)rndn(14);
        for (int k = 0; k < n; k++) s[k] = "0123456789..-x +"[rndn(16)];
        s[n] = 0;
        if (upd_ver_parse(s, v) == 0) CHECK(v[0] >= 0 && v[0] <= 999 && v[1] >= 0 && v[1] <= 999 && v[2] >= 0 && v[2] <= 999);
    }
    CHECK(upd_ver_parse(NULL, v) == -1);
    CHECK(upd_newer(&(UpdInfo){ .ver = { 1, 2, 3 } }, NULL) == 0);
    for (int curl = -5; curl < 100; curl++) for (long http = -1; http < 700; http += 37) (void)upd_transient(curl, http);
}

// ---------------------------------------------------------------- net.cfg (synthetic text only)
static long s_ngCases, s_ngOk, s_ngBad;
static char s_ngFirst[200];

static int ng_str_ok(const char *s, size_t cap, int (*okc)(int)) {
    size_t l = 0;
    while (l < cap && s[l]) { if (!okc((unsigned char)s[l])) return 0; l++; }
    return l < cap;
}
static int ng_alnum(int c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static int ng_addr_c(int c) { return ng_alnum(c) || c == '.' || c == '-' || c == ':' || c == '_'; }
static int ng_name_c(int c) { return ng_alnum(c) || c == ' ' || c == '-' || c == '_'; }

static int ng_sane_x(const NgCfg *c, int strict, char *why, size_t cap) {
#define NB(...) do { snprintf(why, cap, __VA_ARGS__); return 0; } while (0)
    if (c->nsrv < 0 || c->nsrv > NGCFG_SRV_MAX) NB("nsrv %d", c->nsrv);
    if (c->pick < -1 || c->pick >= c->nsrv) NB("pick %d of %d", c->pick, c->nsrv);
    if (c->baked != 0 && c->baked != 1) NB("baked %d", c->baked);
    if (c->baked && c->nsrv < 1) NB("baked, empty list");
    if (!ng_str_ok(c->addr, sizeof c->addr, ng_addr_c) || !ng_str_ok(c->name, sizeof c->name, ng_name_c) || !ng_str_ok(c->code, sizeof c->code, ng_alnum)) NB("field text");
    if (strict && c->addr[0] && !ngcfg_addr_ok(c->addr)) NB("addr not ok '%s'", c->addr);
    if (c->pick >= 0 && (strcmp(c->addr, c->srv[c->pick].addr) != 0 || strcmp(c->code, c->srv[c->pick].code) != 0)) NB("addr/code not the picked server's");
    if (c->pick < 0 && (c->addr[0] || c->code[0])) NB("nothing picked but addr set");
    for (int i = 0; i < c->nsrv; i++)
        if (!ng_str_ok(c->srv[i].addr, sizeof c->srv[i].addr, ng_addr_c) || !ng_str_ok(c->srv[i].code, sizeof c->srv[i].code, ng_alnum) ||
            (strict && c->srv[i].addr[0] && !ngcfg_addr_ok(c->srv[i].addr))) NB("srv %d text", i);
    return 1;
#undef NB
}

static int ng_sane(const NgCfg *c, char *why, size_t cap) { return ng_sane_x(c, 1, why, cap); }

static void ng_case(const unsigned char *t, size_t n) {
    NgCfg c, back;
    char why[100], out[NGCFG_TEXT_MAX + 64];
    int rc;
    s_ngCases++;
    memset(&c, 0x5A, sizeof c);
    rc = ngcfg_parse(&c, (const char *)t, n);
    if (rc != 0) {
        NgCfg d;
        ngcfg_defaults(&d);
        if (memcmp(&c, &d, sizeof c) != 0) { s_ngBad++; if (!s_ngFirst[0]) snprintf(s_ngFirst, sizeof s_ngFirst, "refused but *c is not the defaults"); }
        return;
    }
    s_ngOk++;
    if (!ng_sane(&c, why, sizeof why)) { s_ngBad++; if (!s_ngFirst[0]) snprintf(s_ngFirst, sizeof s_ngFirst, "accepted: %s", why); return; }
    {   // write it and read it back: same servers, same pick
        size_t w = ngcfg_write(&c, out, NGCFG_TEXT_MAX);
        if (w == 0) return;   // did not fit: reported by ngcfg_write itself
        if (ngcfg_parse(&back, out, w) != 0 || !ng_sane(&back, why, sizeof why)) { s_ngBad++; if (!s_ngFirst[0]) snprintf(s_ngFirst, sizeof s_ngFirst, "written file does not read back: %s", why); return; }
        if (strcmp(back.addr, c.addr) != 0 || strcmp(back.code, c.code) != 0 || strcmp(back.name, c.name) != 0 || back.clientId != c.clientId) {
            s_ngBad++; if (!s_ngFirst[0]) snprintf(s_ngFirst, sizeof s_ngFirst, "read back differs");
        }
    }
}

TEST(aufz_netcfg_mutations) {
    static const char good[] = "skytiller-net 1\naddr=host.example:25580\nname=Test Pilot\ncode=ABC123\nid=0badf00d\nbake=00001234\n"
                               "srv=host.example:25580|ABC123\nsrv=other.test|ZZ9\nsrv=1.2.3.4:99|\nsrv=a|b\nsrv=bad addr|x\nsrv=c.d:70000|q\n";
    unsigned char *t = xdup(good, sizeof good - 1);
    s_ngCases = s_ngOk = s_ngBad = 0;
    s_ngFirst[0] = 0;
    ng_case(t, sizeof good - 1);
    CHECK_MSG(s_ngOk == 1 && s_ngBad == 0, "the synthetic file does not parse: %s", s_ngFirst);
    mutate_text(t, sizeof good - 1, "ngcfg", aufz_level() >= 2 ? 40000 : 5000, ng_case);
    free(t);
    printf("  aufz net.cfg: %ld cases, %ld accepted\n", s_ngCases, s_ngOk);
    CHECK_MSG(s_ngBad == 0, "%ld bad results; first: %s", s_ngBad, s_ngFirst);
    CHECK(s_ngOk > 20);
}

// Random operation sequences on the server list: the invariants hold after every step.
TEST(aufz_netcfg_list_operations) {
    static const char *const addrs[] = { "", "a", "host.example", "host.example:25580", "1.2.3.4:5", "x:0", "x:65536", "a:b", ":5", "h:1:2", "this.is.a.very.long.host.name.that.is.longer.than.forty.eight.characters.example" };
    static const char *const codes[] = { "", "A", "ZZ9", "abcdefghijklmnopqrstuvwxyz0123456789" };
    long bad = 0, c = 0;
    char why[100] = "", first[120] = "";
    arm();
    for (int run = 0; run < (aufz_level() >= 2 ? 6000 : 800); run++) {
        NgCfg cfg;
        ngcfg_defaults(&cfg);
        for (int step = 0; step < 40; step++) {
            char a[NGCFG_ADDR_LEN + 8], cd[NET_CODE_LEN + 8];
            int op = (int)rndn(9);
            beat("ngcfg-ops", c++);
            snprintf(a, sizeof a, "%s", addrs[rndn(sizeof addrs / sizeof addrs[0])]);
            snprintf(cd, sizeof cd, "%s", codes[rndn(sizeof codes / sizeof codes[0])]);
            switch (op) {
            case 0: ngcfg_srv_add(&cfg); break;
            case 1: ngcfg_srv_del(&cfg, (int)rndn(9) - 2); break;
            case 2: ngcfg_srv_edit(&cfg, a, cd); break;
            case 3: ngcfg_srv_pick(&cfg, (int)rndn(9) - 2); break;
            case 4: ngcfg_srv_tidy(&cfg); break;
            case 5: ngcfg_bake(&cfg, a, cd); break;
            case 6: ngcfg_clean_addr(a, sizeof a); ngcfg_clean_name(a, sizeof a); ngcfg_clean_code(cd, sizeof cd); break;
            case 7: { int p; char h[NGCFG_ADDR_LEN]; ngcfg_addr_split(a, h, sizeof h, &p); ngcfg_addr_split(a, h, 3, NULL); } break;
            default: ngcfg_srv_edit(&cfg, a, cd); ngcfg_srv_fixed(&cfg, (int)rndn(9) - 2); break;
            }
            if (ng_sane_x(&cfg, 0, why, sizeof why)) {   // and what is written must always be read back whole
                static char file[NGCFG_TEXT_MAX];
                NgCfg back;
                size_t w = ngcfg_write(&cfg, file, sizeof file);
                if (w && ngcfg_parse(&back, file, w) != 0) snprintf(why, sizeof why, "written file refused (addr '%s')", cfg.addr);
                else why[0] = 0;
            }
            if (why[0] || !ng_sane_x(&cfg, 0, why, sizeof why)) { bad++; if (!first[0]) snprintf(first, sizeof first, "run %d step %d op %d: %s", run, step, op, why); break; }
        }
    }
    disarm();
    CHECK_MSG(bad == 0, "%ld runs broke an invariant; first: %s", bad, first);
    CHECK(ngcfg_clean_name(NULL, 5) == 0 && ngcfg_clean_name((char[]){ 'a', 0 }, 0) == 0);
}

// ---------------------------------------------------------------- slot list layout (core/saveslots.c)
TEST(aufz_saveslots_layout_math) {
    char dst[8];
    SlotRect r;
    for (int rows = -3; rows <= 40; rows++) {
        CHECK(saveslots_pages(rows) >= 1);
        for (int sel = -70; sel <= 70; sel++) {
            for (int d = -3; d <= 3; d++) {
                int s = saveslots_step(sel, d, rows);
                CHECK_MSG(rows <= 0 ? s == 0 : (s >= 0 && s < rows), "step(%d,%d,%d)=%d", sel, d, rows, s);
            }
            if (rows > 0 && sel >= 0 && sel < rows)
                for (int dir = -1; dir <= 1; dir += 2) {
                    int f = saveslots_flip(sel, dir, rows);
                    CHECK_MSG(f >= 0 && f < rows, "flip(%d,%d,%d)=%d", sel, dir, rows, f);
                }
            saveslots_row_rect(sel, &r);
            CHECK(isfinite(r.y) && r.y >= 0.0f && r.y < 240.0f);
            saveslots_bld_rect(sel < 0 ? 0 : sel % 9, &r);
        }
        saveslots_page_of(rows); saveslots_page_first(rows);
    }
    saveslots_arrow_rect(0, &r); saveslots_arrow_rect(1, &r);
    for (size_t n = 0; n <= sizeof dst; n++) {
        for (int mc = -2; mc < 12; mc++) {
            memset(dst, 0x5A, sizeof dst);
            saveslots_fit(dst, n, "ABCDEFGHIJKLMNOP", mc);
            if (n > 0) {
                size_t l = strnlen(dst, n);
                CHECK_MSG(l < n && (int)l <= (mc < 0 ? 0 : mc), "fit n=%u max=%d len=%u", (unsigned)n, mc, (unsigned)l);
            }
            CHECK(n >= sizeof dst || dst[n] == 0x5A);   // nothing written past n
        }
    }
}

// Replays one saved case (AUFZ_REPLAY=path): decode, load into the game, step it. For chasing a hang the watchdog named.
TEST(aufz_replay_case) {
    const char *p = getenv("AUFZ_REPLAY");
    size_t n;
    unsigned char *img;
    if (!p) return;
    img = read_file(p, &n);
    CHECK_MSG(img != NULL, "cannot read %s", p);
    if (!img) return;
    ws_setup();
    memset(&s_ws, 0, sizeof s_ws);
    s_smoke = 1;
    s_phase = "replay";
    arm();
    if (getenv("AUFZ_STAGES")) {
        World *w = (World *)malloc(sizeof *w); Craft *b = (Craft *)malloc(sizeof *b); char nm[WSFMT_NAME_LEN];
        int r = wsfmt_decode(img, n, w, b, nm);
        printf("   decode -> %d\n", r);
        if (r == 0) {
            printf("   load_buf -> %d\n", worldsave_load_buf(0, img, n));
            for (int i = 0; i < 3; i++) { printf("   step %d\n", i); world_step(&g_game.world, 1.0 / 60.0); }
            printf("   steps done\n");
        }
    }
    if (getenv("AUFZ_REWRITE")) {   // rename through savename_rewrite, then decode what it wrote
        size_t out = 0;
        void *r = savename_rewrite(img, n, "ABC DEF", &out);
        World *w = (World *)malloc(sizeof *w); Craft *b = (Craft *)malloc(sizeof *b);
        printf("   rewrite -> %p (%u bytes), decode of it -> %d\n", r, (unsigned)out, r ? wsfmt_decode(r, out, w, b, NULL) : 99);
        if (r) { FILE *f = fopen("build/aufz_rewrite.bin", "wb"); if (f) { fwrite(r, 1, out, f); fclose(f); } }
        if (r) {
            World *w0 = (World *)malloc(sizeof *w0); Craft *b0 = (Craft *)malloc(sizeof *b0);
            wsfmt_decode(img, n, w0, b0, NULL);
            printf("   world active %d nflags %d warp %d nevents %d time %g\n", w0->active, w0->nflags, w0->warpIndex, w0->nevents, w0->time);
            for (int i = 0; i < WORLD_MAX_CRAFTS; i++) {
                const Craft *c = &w0->crafts[i];
                if (c->alive) printf("   craft %d nparts %d soi %d kind %d onRails %d parked %d pos %g,%g parkRel %g,%g mass %g com %g,%g he %g\n", i, c->nparts, c->soi, c->kind, c->onRails, c->parked, c->pos.x, c->pos.y, c->parkRel.x, c->parkRel.y, (double)c->mass, (double)c->com.x, (double)c->com.y, (double)c->halfExtent);
            }
            printf("   bp nparts %d alive %d\n", b0->nparts, b0->alive);
            free(w0); free(b0);
        }
        free(r); free(w); free(b);
    }
    if (getenv("AUFZ_DIFF")) {   // which bytes of World / Craft differ from this other file's decode
        size_t n2;
        unsigned char *o = read_file(getenv("AUFZ_DIFF"), &n2);
        World *w1 = (World *)malloc(sizeof *w1), *w2 = (World *)malloc(sizeof *w2);
        Craft *b1 = (Craft *)malloc(sizeof *b1), *b2 = (Craft *)malloc(sizeof *b2);
        char nm[WSFMT_NAME_LEN];
        if (o && wsfmt_decode(img, n, w1, b1, nm) == 0 && wsfmt_decode(o, n2, w2, b2, nm) == 0) {
            for (size_t i = 0; i < sizeof *w1; i++) if (((unsigned char *)w1)[i] != ((unsigned char *)w2)[i]) printf("   World byte %u\n", (unsigned)i);
            for (size_t i = 0; i < sizeof *b1; i++) if (((unsigned char *)b1)[i] != ((unsigned char *)b2)[i]) printf("   bp byte %u\n", (unsigned)i);
        }
    }
    ws_case(img, n);
    disarm();
    s_smoke = 0;
    printf("  aufz replay: %ld accepted, %ld refused, %ld loaded+stepped; %s\n", s_ws.ok, s_ws.fail, s_ws.smoke, s_ws.first);
    free(img);
}

// ---------------------------------------------------------------- regressions the fuzz found (each red before its fix)
static int decode_with(void (*edit)(World *, Craft *, double), double v, World *ow) {
    static World w; static Craft bp;
    size_t n;
    unsigned char *buf;
    char nm[WSFMT_NAME_LEN];
    int r;
    make_world(&w, &bp, 1);
    edit(&w, &bp, v);
    n = wsfmt_encoded_size(&w, &bp);
    buf = (unsigned char *)malloc(n);
    if (wsfmt_encode(&w, &bp, "X", buf, n) != n) { free(buf); return -99; }
    r = wsfmt_decode(buf, n, ow, &bp, nm);
    free(buf);
    return r;
}
static void ed_angv(World *w, Craft *bp, double v) { (void)bp; w->crafts[w->active].angv = v; }
static void ed_rot(World *w, Craft *bp, double v) { (void)bp; w->crafts[w->active].rot = v; }
static void ed_kind(World *w, Craft *bp, double v) { (void)bp; w->crafts[w->active].kind = (CraftKind)(int)v; }

// A finite but absurd spin / heading passed the loader and then hung world_step for good: wrap_angle() steps 2 pi at a time,
// so a heading past 2^55 never changes. (Found by the fuzz: goal_worldsave_v6.sav with one stamped word in angv.)
TEST(aufz_regress_absurd_spin_refused) {
    static World w;
    static const double bad[] = { 1e30, -1e30, 1e300, 1e9, -1e9, 1e6, 1e5 };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        CHECK_MSG(decode_with(ed_angv, bad[i], &w) != WSF_OK, "angv %g was accepted", bad[i]);
        CHECK_MSG(decode_with(ed_rot, bad[i], &w) != WSF_OK, "rot %g was accepted", bad[i]);
    }
    CHECK(decode_with(ed_angv, 12.5, &w) == WSF_OK && w.crafts[w.active].angv == 12.5);
    CHECK(decode_with(ed_angv, -300.0, &w) == WSF_OK);
    CHECK(decode_with(ed_rot, 3.1, &w) == WSF_OK && w.crafts[w.active].rot == 3.1);
    CHECK(decode_with(ed_rot, -3.1, &w) == WSF_OK);
}

// CraftKind has three values; the rest of the sim compares it with == and !=, so a stray one is a rocket that is neither
// debris nor an astronaut: accepted today, wrong in every switch that lists the three.
TEST(aufz_regress_unknown_craft_kind_refused) {
    static World w;
    static const double bad[] = { 3, 4, 16, 64, 128, 65492, -1, -7 };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        CHECK_MSG(decode_with(ed_kind, bad[i], &w) != WSF_OK, "craft kind %g was accepted", bad[i]);
    for (int k = 0; k <= 2; k++) CHECK(decode_with(ed_kind, k, &w) == WSF_OK);
}

// wsio_upgrade (legs_unbury -> craft_recompute) rebuilds mass / inertia / size AFTER the loader's range checks: a part stamped
// 1e29 m out passed them, came out with inertia = inf, and re-saving that world wrote a file the loader then refused.
static void ed_far(World *w, Craft *bp, double v) {
    (void)bp;
    for (int i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w->crafts[i].alive) for (int p = 1; p < w->crafts[i].nparts; p += 3) w->crafts[i].parts[p].x = (float)v;   // a part stamped far from the rest
}
TEST(aufz_regress_far_craft_does_not_load_with_infinite_inertia) {
    static World w, w2;
    static Craft bp;
    static const double dist[] = { 1e29, -6.5e29, 1e30, 1e38, 1e20 };
    char why[160] = "";
    for (size_t k = 0; k < sizeof dist / sizeof dist[0]; k++) {
        int r = decode_with(ed_far, dist[k], &w);
        if (r != WSF_OK) continue;   // refused outright is fine
        CHECK_MSG(world_sane(&w, &bp, why, sizeof why) || strstr(why, "derived") == NULL, "part x %g accepted but %s", dist[k], why);
        make_world(&w2, &bp, 1);
        size_t n = wsfmt_encoded_size(&w, &bp);
        unsigned char *buf = (unsigned char *)malloc(n);
        CHECK(buf && wsfmt_encode(&w, &bp, "X", buf, n) == n);
        if (buf) CHECK_MSG(wsfmt_decode(buf, n, &w2, &bp, NULL) == WSF_OK, "part x %g: the world that loaded cannot be saved and loaded again", dist[k]);
        free(buf);
    }
    CHECK(decode_with(ed_far, 40.0, &w) == WSF_OK);   // a part 40 m out still loads
}

// Writing a craft whose part count is absurd must be refused without reading past the end of the World (io_ships walked parts[]
// up to nparts before the count was checked). Heap blocks end at a guard page in the guard build, where this goes red.
TEST(aufz_regress_encode_absurd_part_count_stays_inside) {
    World *w = (World *)malloc(sizeof *w);
    Craft *bp = (Craft *)malloc(sizeof *bp);
    unsigned char buf[64];
    static const int bad[] = { CRAFT_MAX_PARTS + 1, 100000, 2000000, 0x7fffffff, -1, -100000 };
    CHECK(w && bp);
    if (!w || !bp) return;
    make_world(w, bp, 1);
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        int keep = w->crafts[w->active].nparts;
        w->crafts[w->active].nparts = bad[i];
        arm();
        CHECK_MSG(wsfmt_encoded_size(w, bp) == 0, "count %d: sized", bad[i]);
        CHECK_MSG(wsfmt_encode(w, bp, "X", buf, sizeof buf) == 0, "count %d: encoded", bad[i]);
        disarm();
        w->crafts[w->active].nparts = keep;
    }
    free(w); free(bp);
}

// An on-rails craft is propagated about orbit.body (g_bodies[body], body_pos(body)): a stored body past BODY_COUNT read outside the table.
static void ed_obody(World *w, Craft *bp, double v) { (void)bp; w->crafts[w->active].orbit.body = (int)v; }
static void ed_obody_rails(World *w, Craft *bp, double v) { (void)bp; w->crafts[w->active].onRails = 1; w->crafts[w->active].orbit.body = (int)v; }
TEST(aufz_regress_orbit_body_out_of_table_refused) {
    static World w;
    static const double bad[] = { BODY_COUNT, BODY_COUNT + 1, 99, 32767, 65536, -1, -2147483647 };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        CHECK_MSG(decode_with(ed_obody_rails, bad[i], &w) != WSF_OK, "on-rails orbit.body %g was accepted", bad[i]);
        CHECK_MSG(decode_with(ed_obody, bad[i], &w) != WSF_OK, "orbit.body %g was accepted", bad[i]);
    }
    for (int b = 0; b < BODY_COUNT; b++) CHECK(decode_with(ed_obody_rails, b, &w) == WSF_OK);
}

// A net.cfg with a typed-in address that is not host or host:port: ngcfg_srv_edit keeps the text, ngcfg_write writes it,
// and ngcfg_parse then refuses the WHOLE file, so the next start forgets the name, the id and every saved server.
TEST(aufz_regress_netcfg_bad_typed_address_does_not_poison_file) {
    static const char *const bad[] = { "host:abc", "host:99999", "host:", "a:b", ":25580", "host:0", "h:1:2" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        NgCfg c, back;
        char buf[NGCFG_TEXT_MAX];
        size_t n;
        ngcfg_defaults(&c);
        snprintf(c.name, sizeof c.name, "PILOT");
        c.clientId = 0x1234abcdu;
        CHECK(ngcfg_srv_edit(&c, "good.example:25580", "AB1") >= 0);
        CHECK(ngcfg_srv_add(&c) >= 0);
        CHECK(ngcfg_srv_edit(&c, bad[i], "") >= 0);
        n = ngcfg_write(&c, buf, sizeof buf);
        CHECK(n > 0);
        CHECK_MSG(ngcfg_parse(&back, buf, n) == 0, "address '%s': the written file is refused as a whole", bad[i]);
        CHECK_MSG(strcmp(back.name, "PILOT") == 0 && back.clientId == 0x1234abcdu, "address '%s': name / id lost", bad[i]);
        CHECK_MSG(back.nsrv >= 1 && strcmp(back.srv[0].addr, "good.example:25580") == 0, "address '%s': the good server was lost", bad[i]);
    }
}
