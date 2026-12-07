// continue_load.h - main menu CONTINUE FLIGHT when no flight is in memory: load the NEWEST saved flight.
// "Newest" is the order the game saved in (continue_pick.h): the slot files carry no usable modified time on the 3DS.
// Written to sdmc:/skytiller/saves/recent.idx by every finished slot save (worldsave.c); a missing, damaged or
// unreadable file only means the default order AUTO, QUICK, 1..9. A slot that is empty, damaged or of another
// version is skipped for the next one; if none loads the caller is told.
#ifndef SKY_CONTINUE_LOAD_H
#define SKY_CONTINUE_LOAD_H

typedef void (*ContDoneFn)(int ok, int slot);   // main thread; ok = the flight is loaded (g_game), slot = which

void cont_prefetch(void);            // read recent.idx in the background (once; cheap to call again)
void cont_note_saved(int slot);      // worldsave: slot (0..WORLDSAVE_FILES-1) has just been saved
int cont_start(ContDoneFn done);     // 1 = started, 0 = busy. done runs later - or before this returns if nothing is on the card
int cont_busy(void);                 // 1 while a start is running
int cont_known_empty(void);          // 1 once a start found no loadable save (until the next save)

#endif
