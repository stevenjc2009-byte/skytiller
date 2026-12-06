// death_why.h - why the craft being flown was lost, for the CRAFT DESTROYED panel.
#ifndef SKY_DEATH_WHY_H
#define SKY_DEATH_WHY_H
#include "../sim/world.h"

#define WHY_KEEP 5.0     // s: a break older than this with the craft still flying was not its end

// Call once per world step, before the step's events are cleared.
void death_why_note(const World *w);
// The line ("HIT GROUND AT 18 M/S", "OVERHEATED", ...). Returns 0 and an empty buf if unknown.
int death_why_line(char *buf, int n);

#endif
