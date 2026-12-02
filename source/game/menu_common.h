// menu_common.h - shared look of the title / menu / settings / saves scenes:
// space backdrop with a planet limb on the top screen, quiet one on the bottom.
#ifndef SKY_MENU_COMMON_H
#define SKY_MENU_COMMON_H

#include <stdint.h>

// Applies the saved frame-rate mode (timing_force_mode) and the clear colours.
void menu_apply_settings(void);

// Top screen: gradient + stars (call first) ... content ... then menu_top_planet()
// last (circles are expensive in citro2d and switch its mode).
// `t` = seconds-ish counter for the twinkle.
void menu_top_stars(float t);
// planetH = how many pixels of the planet rise above the bottom edge.
void menu_top_planet(float planetH);

// Bottom screen: gradient + a few faint stars.
void menu_bottom_bg(float t);

// Title strip at the top of a bottom screen ("SETTINGS" ...) with a thin rule.
void menu_bottom_heading(const char *text);

// A thin horizontal rule that fades out at both ends.
void menu_rule(float cx, float y, float halfW, uint32_t rgb);

// Draws the platform fps overlay when settings.showFps is on.
void menu_fps_overlay(int onTop);

#endif
