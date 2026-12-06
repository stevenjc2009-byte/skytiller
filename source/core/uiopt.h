// uiopt.h - the view options every drawing and touch path reads: left-handed layout,
// bigger text, dimmer panels. Pure: host-tested. Set from the settings (uiopt_set).
// Colours are citro2d u32 (r in the low byte, alpha in the high byte).
#ifndef SKY_UIOPT_H
#define SKY_UIOPT_H

#include <stdbool.h>
#include <stdint.h>

#define UIOPT_BOT_W 320.0f

void uiopt_set(int leftHand, int bigText, int dimPanels);
bool uiopt_left(void);
bool uiopt_big(void);
bool uiopt_dim(void);

// Left edge of a bottom-screen box (x, w) for the current hand. Only the position is
// mirrored: what is inside the box (icons, text, arrows) is drawn the same way round.
float uiopt_mx(float x, float w);

// Dim panels: text and icon tint, panel fill, panel edge. Unchanged when the option is off.
uint32_t uiopt_ink(uint32_t c);
uint32_t uiopt_fill(uint32_t c);
uint32_t uiopt_edge(uint32_t c);

#endif
