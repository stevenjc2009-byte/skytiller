// input_act.h - small pure input decisions, header-only (tests/test_audit_auinp.c).
#ifndef SKY_INPUT_ACT_H
#define SKY_INPUT_ACT_H

// Keys the ship ignores until let go (flight.heldMask), after a menu choice. A menu closed by the A / tap that
// chose RESUME (or SWITCH) leaves A still down: without this the jetpack fired for as long as the finger stayed
// on the button. Menu still up (SAVE, GOALS, DEBUG...): the mask stays as it is.
static inline unsigned ia_mask_after_menu(unsigned mask, unsigned held, int menuClosed) {
    return menuClosed ? held : mask;
}

// What the 3DS keyboard's OK leaves in a field that must not be empty: the typed text after cleaning (the font
// draws ASCII only, so "e-acute" cleans to nothing). 1 = keep it, 0 = treat as CANCEL.
static inline int ia_text_keep(const char *cleaned, int allowEmpty) {
    return allowEmpty || (cleaned && cleaned[0] != 0);
}

// The 14 physical buttons (libctru KEY_A B SELECT START DRIGHT DLEFT DUP DDOWN R L X Y = bits 0-11, ZL ZR = 14, 15).
// "Any key" must not be ~KEY_TOUCH: that also matches the circle pad / C-stick bits (24-31) and the touch-stick
// composites, so a stick nudge counted as a press and ended the crash panel early.
#define IA_BUTTON_BITS 0xCFFFu
static inline int ia_button_down(unsigned keys) { return (keys & IA_BUTTON_BITS) != 0; }

#endif
