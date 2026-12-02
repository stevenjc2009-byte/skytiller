// qrcam.c - see qrcam.h. Outer right camera at VGA, RGB565, 15 fps, auto exposure / white
// balance; each finished picture re-arms the transfer.
#include <3ds.h>
#include <stdlib.h>
#include "qrcam.h"
#include "log.h"

#define BYTES (QRCAM_W * QRCAM_H * 2)

static int s_on;
static u16 *s_buf;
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
    s_buf = (u16 *)linearAlloc(BYTES);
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

void qrcam_stop(void) {
    if (!s_on) return;
    CAMU_StopCapture(PORT_CAM1);
    CAMU_Activate(SELECT_NONE);
    if (s_ev) svcCloseHandle(s_ev);
    s_ev = 0;
    camExit();
    linearFree(s_buf);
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
