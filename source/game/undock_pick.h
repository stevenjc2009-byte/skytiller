// undock_pick.h - multiplayer, three or more ships docked in one stack: a list on the bottom screen to
// choose which pair to undock. Open to the pilot and to everybody riding in the stack.
#ifndef SKY_UNDOCK_PICK_UI_H
#define SKY_UNDOCK_PICK_UI_H

int undock_pick_start(int slot);   // UNDOCK was asked on this craft. 1 = the list opened, 0 = nothing to choose
int undock_pick_open(void);        // 1 = it has the whole bottom screen
void undock_pick_close(void);
void undock_pick_frame(void);      // once per frame (netplay_frame): closes itself when the screen changes
void undock_pick_update(void);     // call instead of the screen's own while undock_pick_open()
void undock_pick_draw(void);

#endif
