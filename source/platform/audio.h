// audio.h - sound through the 3DS sound chip (ndsp). The chip mixes; the game only starts,
// stops and sets volumes. Without the sound chip's program on the SD card (dspfirm.cdc)
// everything here does nothing and audio_why_not() says so.
#ifndef SKY_AUDIO_H
#define SKY_AUDIO_H

#include <stdbool.h>
#include "../core/snd_logic.h"

void audio_init(void);       // after gfx_init (textures get their memory first)
void audio_shutdown(void);
void audio_frame(void);      // once per frame, after the updates
const char *audio_why_not(void);   // NULL = sound works, else one short line

void audio_play(int id, float gain);          // one effect (gain 0..1)
// The engine loop. Call every step it should be heard: a frame without a call fades it out,
// so a pause, the end of a scene or a crash never leaves it running.
void audio_engine(float gain, float rate);
void audio_set_volume(int sound, int music);  // 0..SND_VOL_MAX, 0 = off

bool audio_cmd(const char *text);   // emulator scripts: "snd state | play N | suspend | resume"

#endif
