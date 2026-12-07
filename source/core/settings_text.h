// settings_text.h - the settings and their text form (GAME_DIR/settings.txt). Pure: host-tested.
#ifndef SKY_SETTINGS_TEXT_H
#define SKY_SETTINGS_TEXT_H

typedef struct {
    int showFps;        // debug overlay (timing_draw_overlay) on the top screen
    int fpsMode;        // 0 adaptive 60/30, 30 = locked 30, 60 = locked 60
    int invertRotate;   // 1 = circle pad left turns the craft right
    int soundVol;       // 0 (off) .. 10
    int musicVol;       // 0 (off) .. 10
    int debugMenu;      // 1 = flight pause menu offers DEBUG (teleport to every body); default 0
    int noShake;        // 1 = no camera shake at liftoff / in a crash; default 0 (shake on)
    int leftHand;       // 1 = bottom-screen buttons mirrored for the left hand; default 0
    int bigText;        // 1 = taller small text on the screens that have room; default 0
    int dimPanels;      // 1 = darker panels, softer text; default 0
    int noNavball;      // 1 = no attitude ball on the flight screen; default 0 (shown)
    int noVelArrow;     // 1 = no velocity arrow on the flight screen; default 0 (shown)
} Settings;

// Writes the "key value" lines into buf. Length written, -1 if cap is too small.
int settings_format(const Settings *s, char *buf, int cap);
// Reads the keys present in text into s; a missing key keeps what s already holds.
void settings_parse(const char *text, Settings *s);

#endif
