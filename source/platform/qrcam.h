// qrcam.h - the outer camera as a stream of grey pictures for the QR scanner (libctru cam:u).
// Buffers are allocated by qrcam_start and freed by qrcam_stop, never per frame.
#ifndef SKY_QRCAM_H
#define SKY_QRCAM_H

#include <stdint.h>

#define QRCAM_W 640
#define QRCAM_H 480

int qrcam_start(void);   // 0 = capturing, -1 = no camera (service missing / busy)
void qrcam_stop(void);   // safe to call when not started
// 1 = a new picture was converted into grey (QRCAM_W x QRCAM_H, 0 = black), 0 = none yet.
int qrcam_poll(uint8_t *grey);

#endif
