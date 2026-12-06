// bmp.h - a 3DS screen copy turned into an upright 24-bit BMP (pictures a PC can open).
#ifndef SKY_BMP_H
#define SKY_BMP_H

#include <stddef.h>
#include <stdint.h>

#define BMP_HEADER 54

size_t bmp_size(int w, int h);   // bytes of the whole file; w * 3 must be a multiple of 4
// `lin`: the screen copy, screen column by column (x = 0 first), each column h pixels from the
// BOTTOM of the screen up, bytes B,G,R. `out`: bmp_size(w, h) bytes.
void bmp_from_screen(const uint8_t *lin, int w, int h, uint8_t *out);

#endif
