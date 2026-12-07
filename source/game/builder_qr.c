// builder_qr.c - see builder_qr.h. Making a code (up to ~40 ms) and reading a camera picture
// (up to a few hundred ms) run on a worker thread, same core, one priority step below the
// game, so the frame never waits for them. One job at a time: the codec's tables are shared.
#include <3ds.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "builder.h"
#include "builder_qr.h"
#include "game.h"
#include "../core/qr.h"
#include "../platform/autotest.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../platform/qrcam.h"
#include "../sim/blueprint_qr.h"
#include "../ui/ui.h"

#define IMG 128                               // code texture side (version 23 + quiet zone)
#define PREV_W (QRCAM_W / 2)
#define PREV_H (QRCAM_H / 2)
#define WORK_BYTES (QRCAM_W * QRCAM_H + QRCAM_W * QRCAM_H / 16)

BuilderQr g_bqr;

enum { JOB_NONE = 0, JOB_ENCODE, JOB_SCAN };

static Thread s_th;
static int s_thTried;
static LightEvent s_wake;
static int s_job, s_seq, s_busy, s_doneSeq;   // s_busy / s_doneSeq: written by the worker
static int s_want, s_wantJob;                 // main: job waited for (seq), job to post
static int s_rc, s_readCode;                  // job result; scan: some code was read
static Craft s_in, s_out;                     // encode input, scan output
static BpqrFit s_fit;                         // why the last encode made no code
static QrCode s_code;                         // the last code made (share; qr_inject)
static int s_codeOk, s_injectHold, s_fresh;   // fresh: s_cam not read yet
static uint8_t s_cam[QRCAM_W * QRCAM_H];      // newest picture (main thread)
static uint8_t s_frame[QRCAM_W * QRCAM_H];    // picture being read (worker)
static uint8_t s_work[WORK_BYTES];
static uint8_t s_text[BPQR_TEXT_MAX];
static uint8_t s_img[IMG * IMG];
static uint8_t s_prev[PREV_W * PREV_H];

void bqr_button_rect(float *x, float *y, float *w, float *h) {   // left of CLOSE (206..276)
    *x = 44.0f;
    *y = 174.0f;
    *w = 150.0f;
    *h = 26.0f;
}

static void run_job(int job) {
    if (job == JOB_ENCODE) {
        s_rc = 0;   // pixels a module: 3 up to version 13 (fills the screen), then 2
        if (bpqr_make_code(&s_in, NULL, 13, &s_code) == 0) s_rc = 3;
        else if (bpqr_make_code(&s_in, NULL, 23, &s_code) == 0) s_rc = 2;
        if (s_rc > 0 && 236 / (s_code.size + 8) > s_rc) s_rc = 236 / (s_code.size + 8);   // small codes fill the screen too
        if (s_rc == 0) bpqr_fit(&s_in, NULL, 23, &s_fit);
    } else if (job == JOB_SCAN) {
        int len = 0;
        s_readCode = qr_scan_work_size(QRCAM_W, QRCAM_H) <= WORK_BYTES &&
                     qr_scan(s_frame, QRCAM_W, QRCAM_H, s_work, s_text, BPQR_TEXT_MAX, &len) == 0;
        s_rc = s_readCode ? bpqr_unpack((const char *)s_text, len, &s_out) : -1;
    }
}

static void worker(void *arg) {
    (void)arg;
    for (;;) {
        LightEvent_Wait(&s_wake);
        int seq = __atomic_load_n(&s_seq, __ATOMIC_ACQUIRE);
        run_job(s_job);
        __atomic_store_n(&s_doneSeq, seq, __ATOMIC_RELEASE);
        __atomic_store_n(&s_busy, 0, __ATOMIC_RELEASE);
    }
}

// Starts the queued job if the worker is free (inputs are copied now, while it is idle).
static void pump_jobs(void) {
    if (!s_wantJob || __atomic_load_n(&s_busy, __ATOMIC_ACQUIRE)) return;
    if (!s_thTried) {
        s_thTried = 1;
        LightEvent_Init(&s_wake, RESET_ONESHOT);
        s32 prio = 0x30;
        svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
        s_th = threadCreate(worker, NULL, 32 * 1024, prio < 0x3F ? prio + 1 : 0x3F, -2, true);
        if (!s_th) log_printf("qr: no worker thread - jobs run in the foreground");
    }
    s_job = s_wantJob;
    s_wantJob = JOB_NONE;
    if (s_job == JOB_ENCODE) s_in = g_game.blueprint;
    else {
        memcpy(s_frame, s_cam, sizeof s_frame);
        s_fresh = s_injectHold = 0;
    }
    s_want = s_seq + 1;
    if (!s_th) {
        run_job(s_job);
        s_seq = s_doneSeq = s_want;
        return;
    }
    __atomic_store_n(&s_busy, 1, __ATOMIC_RELEASE);
    __atomic_store_n(&s_seq, s_want, __ATOMIC_RELEASE);
    LightEvent_Signal(&s_wake);
}

static void show_code(void) {
    int n = s_code.size + 8;   // 4 modules of quiet zone each side
    memset(s_img, 255, sizeof s_img);
    for (int y = 0; y < s_code.size; y++)
        for (int x = 0; x < s_code.size; x++)
            if (s_code.m[y * s_code.size + x]) s_img[(y + 4) * IMG + x + 4] = 0;
    greytex_upload(&g_bqr.codeTex, s_img, n, n, IMG);
}

static void show_preview(void) {
    for (int y = 0; y < PREV_H; y++) {
        const uint8_t *a = s_cam + 2 * y * QRCAM_W, *b = a + QRCAM_W;
        for (int x = 0; x < PREV_W; x++)
            s_prev[y * PREV_W + x] = (uint8_t)((a[2 * x] + a[2 * x + 1] + b[2 * x] + b[2 * x + 1]) >> 2);
    }
    greytex_upload(&g_bqr.camTex, s_prev, PREV_W, PREV_H, PREV_W);
}

static void finish_job(void) {
    int job = s_job;
    s_want = 0;
    if (job == JOB_ENCODE && g_bqr.view == QV_SHARE) {
        g_bqr.making = 0;
        g_bqr.ms = s_rc;
        g_bqr.failWhy = s_rc > 0 ? 0 : s_fit.reason;
        g_bqr.failChars = s_fit.chars;
        g_bqr.failMax = s_fit.maxChars;
        s_codeOk = s_rc > 0;
        if (s_codeOk) {
            g_bqr.ver = s_code.ver;
            g_bqr.ecl = s_code.ecl;
            show_code();
        }
        log_printf("qr: share %s v%d ecl %d, %d px a module", s_codeOk ? "ok" : "FAILED", s_code.ver,
                   s_code.ecl, s_rc);
        if (!s_codeOk) log_printf("qr: share refused, reason %d: %d bytes, %d characters, one code holds %d", s_fit.reason,
                                  s_fit.bytes, s_fit.chars, s_fit.maxChars);
    } else if (job == JOB_SCAN && g_bqr.view == QV_SCAN) {
        if (s_rc == 0) {
            g_bqr.found = s_out;
            qrcam_stop();
            g_bqr.camOk = 0;
            g_bqr.view = QV_PICK;
            log_printf("qr: scan found %s, %d parts (v%d, %d fixed)", s_out.name, s_out.nparts,
                       g_qrInfo.ver, g_qrInfo.corrected);
        } else if (s_readCode) {
            if (g_bqr.noteT <= 0.0f) log_printf("qr: scan read a code that is not a design");
            g_bqr.noteT = 2.5f;
        }
    }
}

static void open_view(int v) {
    const Craft *bp = &g_game.blueprint;
    if (v == QV_SHARE && bp->nparts == 0) {
        bld_toast("NOTHING TO SHARE", 1);
        return;
    }
    if (!g_bqr.codeTex.ok && !greytex_init(&g_bqr.codeTex, IMG, IMG, true)) return;
    if (!g_bqr.camTex.ok && !greytex_init(&g_bqr.camTex, 512, 256, false)) return;
    g_bqr.from = g_bld.modal == BM_LOAD ? BM_LOAD : BM_SAVE;
    g_bld.modal = BM_NONE;
    g_bqr.view = v;
    g_bqr.noteT = 0.0f;
    g_bqr.frames = 0;
    s_want = 0;   // whatever the worker still does is for an older view
    if (v == QV_SHARE) {
        g_bqr.making = 1;
        g_bqr.ms = 0;
        s_wantJob = JOB_ENCODE;
    } else {
        s_wantJob = JOB_NONE;
        s_injectHold = s_fresh = 0;
        g_bqr.camOk = qrcam_start() == 0;
    }
    log_printf("qr: open %s (%d parts), camera %d", v == QV_SHARE ? "share" : "scan", bp->nparts,
               g_bqr.camOk);
}

void bld_qr_close(void) {
    qrcam_stop();
    g_bqr.camOk = 0;
    s_wantJob = JOB_NONE;
    s_want = 0;
    if (g_bqr.view != QV_OFF) {
        g_bqr.view = QV_OFF;
        g_bld.modal = g_bqr.from;
        log_printf("qr: closed");
    }
}

static void import_to(int slot) {
    bld_import_slot(slot, &g_bqr.found);
    bld_qr_close();
}

// The last code made, rotated `deg` at 4 px a module, as the next camera picture.
static void inject(float deg) {
    if (g_bqr.view != QV_SCAN || !s_codeOk) {
        log_printf("qr_inject: needs the scan view and a shared code first");
        return;
    }
    float a = deg * 3.14159265f / 180.0f, half = (float)s_code.size * 0.5f;
    int c = (int)(cosf(a) * 65536.0f / 4.0f), s = (int)(sinf(a) * 65536.0f / 4.0f);
    for (int y = 0; y < QRCAM_H; y++) {
        int dy = y - QRCAM_H / 2, dx = -QRCAM_W / 2;
        int u = c * dx + s * dy + (int)(half * 65536.0f), t = -s * dx + c * dy + (int)(half * 65536.0f);
        for (int x = 0; x < QRCAM_W; x++, u += c, t -= s) {
            int mx = u >> 16, my = t >> 16, dark = 0;
            if (u >= 0 && t >= 0 && mx < s_code.size && my < s_code.size)
                dark = s_code.m[my * s_code.size + mx];
            s_cam[y * QRCAM_W + x] = (uint8_t)(dark ? 40 : 215);
        }
    }
    g_bqr.frames++;
    show_preview();
    s_injectHold = s_fresh = 1;   // camera pictures wait until this one is being read
    log_printf("qr_inject: v%d at %.0f deg", s_code.ver, (double)deg);
}

static bool qr_cmd(const char *t) {
    if (strcmp(t, "qr_share") == 0) {
        g_bld.modal = BM_SAVE;
        open_view(QV_SHARE);
        return true;
    }
    if (strcmp(t, "qr_scan") == 0) {
        g_bld.modal = BM_LOAD;
        open_view(QV_SCAN);
        return true;
    }
    if (strncmp(t, "qr_inject", 9) == 0) {
        inject((float)atof(t + 9));
        return true;
    }
    if (strcmp(t, "qr_state") == 0) {
        log_printf("qr_state: view %d ms %d v%d camera %d frames %d busy %d", g_bqr.view, g_bqr.ms,
                   g_bqr.ver, g_bqr.camOk, g_bqr.frames, __atomic_load_n(&s_busy, __ATOMIC_ACQUIRE));
        return true;
    }
    return false;
}

static int tap_modal(int k) {
    float x, y, w, h;
    bld_modal_rect(k, &x, &y, &w, &h);
    return ui_tap(x, y, w, h);
}

static void update_pick(void) {
    if (input_pressed(KEY_B) || tap_modal(BLD_MODAL_NO)) {
        bld_qr_close();
        return;
    }
    for (int k = 0; k < BLD_SLOTS; k++) {
        if (!tap_modal(k)) continue;
        if (g_bld.slotParts[k] != -1) {   // a design (or a damaged file) is there: ask first
            g_bqr.pendSlot = k;
            g_bqr.view = QV_CONFIRM;
        } else {
            import_to(k);
        }
        return;
    }
}

int bld_qr_update(float dt) {
    static int reg;
    if (!reg) {
        reg = 1;
        autotest_set_cmd_handler(qr_cmd);
    }
    if (s_want && !__atomic_load_n(&s_busy, __ATOMIC_ACQUIRE) &&
        __atomic_load_n(&s_doneSeq, __ATOMIC_ACQUIRE) == s_want)
        finish_job();
    if (g_bqr.view == QV_OFF) {
        float x, y, w, h;
        bqr_button_rect(&x, &y, &w, &h);
        if ((g_bld.modal != BM_SAVE && g_bld.modal != BM_LOAD) || !ui_tap(x, y, w, h)) return 0;
        open_view(g_bld.modal == BM_SAVE ? QV_SHARE : QV_SCAN);
        return 1;
    }
    if (g_bqr.noteT > 0.0f) g_bqr.noteT -= dt;
    switch (g_bqr.view) {
    case QV_SHARE:
        if (input_pressed(KEY_B) || tap_modal(BLD_MODAL_NO)) bld_qr_close();
        break;
    case QV_SCAN:
        if (input_pressed(KEY_B) || tap_modal(BLD_MODAL_NO)) {
            bld_qr_close();
            break;
        }
        if (!s_injectHold && g_bqr.camOk && qrcam_poll(s_cam)) {
            g_bqr.frames++;
            s_fresh = 1;
            show_preview();
        }
        if (s_fresh && !s_want && !s_wantJob) s_wantJob = JOB_SCAN;
        break;
    case QV_PICK: update_pick(); break;
    case QV_CONFIRM:
        if (input_pressed(KEY_A) || tap_modal(BLD_MODAL_YES)) import_to(g_bqr.pendSlot);
        else if (input_pressed(KEY_B) || tap_modal(BLD_MODAL_NO)) g_bqr.view = QV_PICK;
        break;
    default: break;
    }
    pump_jobs();
    return 1;
}
