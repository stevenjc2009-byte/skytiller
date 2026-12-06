// tapmute.h - which bottom-screen controls are greyed out, so a tap on one makes no sound (ASK-A8).
// Each draw of the bottom screen lists its controls and panels in drawing order; the one drawn last
// under the finger decides (a panel or live button over a greyed one hides it).
#ifndef SKY_TAPMUTE_H
#define SKY_TAPMUTE_H

#define TAPMUTE_MAX 128   // boxes per screen; if ever full, every tap sounds

void tapmute_clear(void);   // before the bottom screen is drawn
void tapmute_add(float x, float y, float w, float h, int disabled);
int tapmute_silent(int px, int py);   // 1: the control at this point is greyed out

#endif
