// saves_extra.h - the saves list's row pictures (NEW-14) and RENAME (NEW-13). 3DS side of
// savethumb.h / savename.h; saves.c owns the screen and calls in here.
#ifndef SKY_SAVES_EXTRA_H
#define SKY_SAVES_EXTRA_H

#include <stdbool.h>
#include <stddef.h>

// The line rename results are written to (saves.c's message line).
void saves_extra_bind(char *msg, size_t msgLen);
void saves_extra_reset(void);            // every row is about to be read again
void saves_extra_forget(int slot);       // the slot was deleted
// The slot file has been read (a save that lists as loadable): keep its picture and name.
void saves_extra_read(int slot, const void *data, size_t size);
const char *saves_extra_name(int slot);  // "" = the player gave none
// Little rocket and its planet; y = top of the row, h = its height.
void saves_extra_draw(int slot, float y, float h);
// The 3DS keyboard, then the new name is written to the slot file in the background.
void saves_extra_rename(int slot);
bool saves_extra_busy(void);             // that write is under way: the screen takes no input

#endif
