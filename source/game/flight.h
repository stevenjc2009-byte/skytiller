// flight.h - internal state shared by the flight scene files (flight*.c, hud*.c).
// The scene itself is `scene_flight` (flight.c). Not used by other modules.
#ifndef SKY_FLIGHT_H
#define SKY_FLIGHT_H

#include <stdint.h>
#include "game.h"
#include "../render/camera.h"

#define FLIGHT_MSGS 4

typedef struct {
    char text[40];
    float t;          // seconds left
    uint32_t col;
} FlightMsg;

typedef struct {
    Camera cam;
    float zoom, zoomTarget;   // px per metre
    int camUid;               // uid of the craft the camera follows (0 = active)
    int activeUid;            // uid of the active craft last step (detect switches)
    int mapOpen;
    int stagedFlag;           // a stage fired since the sound step last ran (the stage click)
    int padLock;              // circle pad ignored since the map was open, until it is back in the middle
    int paused, pauseSel;
    int goalsOpen;            // pause menu > GOALS screen showing (goals_view.c)
    char pauseNote[28];       // one line under PAUSED (QUICKLOAD could not load)
    float destroyedT;         // seconds since the active craft was lost (<0 = fine)
    int wasGrounded;
    // g-force from the velocity change between steps
    double prevT;
    Vec2d prevV;
    int prevValid, prevSoi;
    float gforce;
    int jetTouch;             // astronaut jetpack button held on the touch screen
    int evaPodSel;            // which crewed pod EVA leaves from (0-based among the live crewed pods)
    int bottomTab;            // bottom-screen tab: 0 CONTROL, 1 SYSTEMS (hud_bottom.c)
    uint32_t heldMask;        // keys still held from before (launch X, menu A, resume B): ignored until let go
    // camera offset (camera - craft, world frame) eased to 0 after a jump of the focus
    Vec2d camOff, camLastPos, camLastVel;
    double camLastT;
    int camLastUid;           // uid of the craft the camera followed last step (0 = none yet)
    int camSoi1;              // 1 + body the camera last showed (0 = never placed): the view holds there after a total loss
    Vec2d camRel;             // camera position relative to that body (it keeps moving on its orbit)
    FlightMsg msg[FLIGHT_MSGS];
    uint32_t frames;
} FlightState;

extern FlightState g_fl;
#ifdef AUTOTEST
extern int g_autotestNoHud;   // flight_cmds.c
#endif

// flight.c - actions shared by buttons, keys and the autotest commands
void flight_msg(const char *text, uint32_t col);
void flight_msg_drop(const char *text);   // take this message off now (no longer true)
void flight_reset_state(void);      // fresh camera/HUD state for the current world
int flight_cam_index(void);         // craft index the camera follows (-1 none)
int flight_active_ok(void);         // active craft exists and is controllable
void flight_act_stage(void);
void flight_act_abort(void);            // asks first; a second call within 3 s fires the pod away
void flight_abort_draw(float x, float y, float w, float h);
void flight_act_warp(int delta);
void flight_act_sas(void);
void flight_act_sas_mode(int mode);  // SasMode (resources.h); also turns SAS on
void flight_act_sas_cycle(int dir);  // next (+1) / previous (-1) SAS mode
void flight_act_rcs(void);
void flight_act_toggle(PartKind kind, const char *name);  // res_toggle + toast
// Live parts of one kind on c; *on (may be NULL) = how many have any of stateMask (PS_*).
int flight_parts_of(const Craft *c, PartKind kind, int stateMask, int *on);
void flight_act_map(void);
void flight_map_close(void);   // does nothing when it is not open
void flight_act_eva(void);
void flight_act_eva_pod(void);      // cycle the EVA pod (only when the craft has several)
void flight_act_board(void);
void flight_act_flag(void);
int flight_can_chutes(void);        // staging offers a direct chute/leg call
void flight_act_chutes(void);
void flight_act_cut_chutes(void);   // cut every open chute loose (SYSTEMS tab: CHUTE shows CUT)
void flight_act_legs(void);
void flight_act_revert(void);
void flight_act_scene(const char *name);
void flight_act_save(void);
void flight_idle_step(float dt);           // one step without the player's keys (multiplayer never pauses)
// flight_dock.c - docking (GAME-3)
void flight_act_undock(void);              // undock the active craft at its docked port pair
void flight_act_fuel(void);                // move fuel over the docked join: off, in, out (GAME-4)
void flight_act_transfer(void);            // one crew member from the EVA pod to another pod
int flight_is_docked(const Craft *c);      // c holds a docked port pair
int flight_can_transfer(const Craft *c);   // two pods, someone aboard, a seat to spare
void hud_draw_rendezvous(const World *w);  // hud_rdv.c: distance / relative speed to a craft within 2 km
// flight_auto.c - AUTO slot (timer + new sphere of influence) and QUICKSAVE / QUICKLOAD
void flight_autosave_reset(void);          // flight start / load: the timer starts again
void flight_autosave_step(float dt);       // once per unpaused step
void flight_autosave_request(void);        // the active craft entered another SOI
void flight_autosave_interval(double gameSeconds);   // emulator scripts: 0 = default
void flight_act_quicksave(void);
void flight_act_quickload(void);           // async read; loads into the running flight
int flight_quickload_busy(void);
// Can the active astronaut board something right now (pod with a free seat in reach)?
int flight_board_near(void);

// flight_snd.c
void flight_snd_step(const World *w);  // after world_step, before the events are cleared

// flight_view.c - camera + world drawing (top screen)
void flight_view_fit_zoom(void);
void flight_view_update(float dt);
void flight_view_crash(const WorldEvent *e);   // shakes the view (flight_shake.h)
void flight_view_draw(void);
void flight_cycle_target(void);

// hud.c / hud_bottom.c
void hud_draw_top(void);
void hud_draw_messages(void);       // event/warning lines only (also over the map)
void hud_bottom_update(void);       // touch handling, once per fixed step
void hud_bottom_draw(void);

// flight_pause.c - pause overlay (START) and the craft-destroyed panel
void flight_pause_update(void);
void flight_pause_draw_top(void);
void flight_pause_draw_bottom(void);
int flight_destroyed_panel(void);   // 1 => destroyed panel is showing
void flight_destroyed_update(void); // crash-panel step (skips the wait on any button)

// goals_view.c - goals screen (pause menu > GOALS)
void flight_goals_update(void);
void flight_goals_draw_top(void);
void flight_goals_draw_bottom(void);

#endif
