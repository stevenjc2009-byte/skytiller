// qrcam.c - see qrcam.h. Outer right camera at VGA, RGB565, 15 fps, auto exposure / white
// balance; each finished picture re-arms the transfer.
#include <3ds.h>
#include <stdlib.h>
#include "qrcam.h"
#include "log.h"

#define BYTES (QRCAM_W * QRCAM_H * 2)
#define STOP_WAIT_MS 300        // qrcam_stop waits at most this long for the camera to let go of the buffer

static int s_on;
static u16 *s_buf;
static u16 *s_zombie;           // a buffer the camera still may write to: never freed, reused by the next start
static Handle s_ev;
static u32 s_unit;

static void arm(void) {
    if (s_ev) {
        svcCloseHandle(s_ev);
        s_ev = 0;
    }
    CAMU_SetReceiving(&s_ev, s_buf, PORT_CAM1, BYTES, (s16)s_unit);
}

int qrcam_start(void) {
    if (s_on) return 0;
    s_buf = s_zombie ? s_zombie : (u16 *)linearAlloc(BYTES);
    s_zombie = NULL;
    if (!s_buf) return -1;
    Result r = camInit();
    if (R_FAILED(r)) {
        log_printf("qrcam: camInit failed %08lx", (unsigned long)r);
        linearFree(s_buf);
        s_buf = NULL;
        return -1;
    }
    CAMU_SetSize(SELECT_OUT1, SIZE_VGA, CONTEXT_A);
    CAMU_SetOutputFormat(SELECT_OUT1, OUTPUT_RGB_565, CONTEXT_A);
    CAMU_SetFrameRate(SELECT_OUT1, FRAME_RATE_15);
    CAMU_SetNoiseFilter(SELECT_OUT1, true);
    CAMU_SetAutoExposure(SELECT_OUT1, true);
    CAMU_SetAutoWhiteBalance(SELECT_OUT1, true);
    CAMU_SetTrimming(PORT_CAM1, false);
    CAMU_GetMaxBytes(&s_unit, QRCAM_W, QRCAM_H);
    CAMU_SetTransferBytes(PORT_CAM1, s_unit, QRCAM_W, QRCAM_H);
    r = CAMU_Activate(SELECT_OUT1);
    if (R_FAILED(r)) {
        log_printf("qrcam: activate failed %08lx", (unsigned long)r);
        camExit();
        linearFree(s_buf);
        s_buf = NULL;
        return -1;
    }
    CAMU_ClearBuffer(PORT_CAM1);
    CAMU_StartCapture(PORT_CAM1);
    arm();
    s_on = 1;
    log_printf("qrcam: started, unit %lu", (unsigned long)s_unit);
    return 0;
}

// true = the camera port is idle: no transfer into s_buf can still be running.
static bool port_idle(void) {
    for (int ms = 0; ms <= STOP_WAIT_MS; ms += 5) {
        bool busy = true;
        if (R_FAILED(CAMU_IsBusy(&busy, PORT_CAM1))) return false;
        if (!busy) return true;
        svcSleepThread(5 * 1000000LL);
    }
    return false;
}

void qrcam_stop(void) {
    if (!s_on) return;
    CAMU_StopCapture(PORT_CAM1);
    // CAMU_SetReceiving armed a DMA transfer into s_buf; the camera process may be mid-frame when the
    // capture is stopped, so the buffer is only given back once the port reports idle. The transfer
    // that was armed but never got a frame is dropped by ClearBuffer.
    bool idle = port_idle();
    CAMU_ClearBuffer(PORT_CAM1);
    CAMU_Activate(SELECT_NONE);
    if (s_ev) svcCloseHandle(s_ev);
    s_ev = 0;
    camExit();
    if (idle) linearFree(s_buf);
    else {                                  // cannot prove the DMA is over: keep the memory, reuse it next start
        s_zombie = s_buf;
        log_printf("qrcam: port still busy after %d ms, buffer kept", STOP_WAIT_MS);
    }
    s_buf = NULL;
    s_on = 0;
    log_printf("qrcam: stopped");
}

int qrcam_poll(uint8_t *grey) {
    if (!s_on || !s_ev || svcWaitSynchronization(s_ev, 0) != 0) return 0;
    GSPGPU_InvalidateDataCache(s_buf, BYTES);
    // RGB565 -> luma (0.30 R + 0.59 G + 0.11 B on 5/6/5-bit channels scaled to 8 bits)
    for (int i = 0; i < QRCAM_W * QRCAM_H; i++) {
        unsigned p = s_buf[i];
        unsigned r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
        grey[i] = (uint8_t)((r * 632u + g * 612u + b * 232u) >> 8);
    }
    arm();
    return 1;
}
