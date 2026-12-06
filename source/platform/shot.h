// shot.h - screenshot of both screens as upright 24-bit BMPs:
//   sdmc:/skytiller/shots/NAME_top.bmp (400x240), NAME_bot.bmp (320x240).
// Call shot_capture() right AFTER gfx_frame_end(): it waits for that frame's
// GPU work, then copies the render targets themselves (the frame that was
// actually drawn, not the displayed/previous framebuffer).
#ifndef SKY_SHOT_H
#define SKY_SHOT_H

#include <stdbool.h>
#include <stddef.h>

bool shot_capture(const char *name);
// The top screen of the frame just ended, as a whole BMP file in a malloc'd buffer, or NULL.
void *shot_top_bmp(size_t *size);

#endif
