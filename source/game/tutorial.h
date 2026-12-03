// tutorial.h - guided first flight (GAME-1): launch, panel, arrows and the SKIP button. Optional:
// it only runs when TUTORIAL is chosen in the main menu. Steps: tutor_step.h.
#ifndef SKY_TUTORIAL_H
#define SKY_TUTORIAL_H

// Starter rocket on the pad, tutorial on; the builder's design stays as it was. 0 = go to "flight".
int tutorial_launch(void);
void tutorial_stop(void);
void tutorial_step(float dt);       // flight, once per step; with the touch input of the SKIP button
void tutorial_draw_top(void);       // over the flight HUD
void tutorial_draw_bottom(void);    // over the flight buttons

#endif
