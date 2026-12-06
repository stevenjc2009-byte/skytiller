// photo.h - PHOTO in the pause menu: the flight view, without the read-outs, saved as a
// 400x240 BMP in sdmc:/skytiller/photos/ (NEW-11). The SD write runs in the background.
#ifndef SKY_PHOTO_H
#define SKY_PHOTO_H

void photo_request(void);       // the next top frame is the view alone and is saved
int photo_frame(void);          // top draw: 1 = draw the flight view and nothing else
int photo_busy(void);           // a photo is still being taken or written
void photo_after_frame(void);   // main, right after gfx_frame_end
const char *photo_note(int *good);   // line for the pause screen, NULL = nothing to say

#endif
