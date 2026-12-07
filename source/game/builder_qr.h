// builder_qr.h - designs shared as QR codes (FEAT-5). From the SAVE DESIGN list, SHARE AS QR
// shows the working design as one QR code filling the top screen; from the LOAD DESIGN list,
// SCAN QR reads one with the outer camera, then the design is added to a slot under its own
// name (a used slot asks first, like SAVE). Text format: sim/blueprint_qr.h; codec: core/qr.h.
// Files: builder_qr.c (views, input, worker thread, autotest cmds), builder_qr_draw.c.
// Autotest: cmd qr_share | qr_scan | qr_inject DEG (the last shared code, rotated, as the
// camera picture) | qr_state.
#ifndef SKY_BUILDER_QR_H
#define SKY_BUILDER_QR_H

#include "../gfx/greytex.h"
#include "../sim/craft.h"

enum { QV_OFF = 0, QV_SHARE, QV_SCAN, QV_PICK, QV_CONFIRM };

typedef struct {
    int view;          // QV_*
    int from;          // the list it was opened from (BM_SAVE / BM_LOAD), back to it on close
    // share
    int making;        // the code is being made on the worker
    int ver, ecl, ms;  // made code: version, level, screen pixels a module (0 = none / failed)
    int failWhy, failChars, failMax;   // ms == 0: why (BPQR_FIT_*), the text length it needs, the most one code holds
    // scan
    int camOk;         // the camera runs
    int frames;        // camera pictures seen
    float noteT;       // seconds the "not a design" note stays up
    int pendSlot;      // QV_CONFIRM: slot waiting for YES
    Craft found;       // QV_PICK / QV_CONFIRM: the scanned design
    GreyTex codeTex;   // share code, one texel a module
    GreyTex camTex;    // camera preview, half size
} BuilderQr;

extern BuilderQr g_bqr;

// Builder hooks (builder.c): update runs before the builder's own dialogs and returns 1 while
// a QR view is up or it took the tap on its button; close stops the camera (scene leave).
int bld_qr_update(float dt);
void bld_qr_close(void);
void bld_qr_draw_top(void);
void bld_qr_draw_bottom(void);

// builder_qr.c -> builder_qr_draw.c
void bqr_button_rect(float *x, float *y, float *w, float *h);   // SHARE AS QR / SCAN QR

#endif
