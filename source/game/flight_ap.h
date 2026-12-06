// flight_ap.h - the debug "FLY HERE AUTOMATICALLY" autopilot inside the flight scene:
// starts it from the map's NAVIGATE TO panel, runs it every step (sim/autopilot.h), hands
// control back on any flight input, and shows its status line on the top screen.
#ifndef SKY_FLIGHT_AP_H
#define SKY_FLIGHT_AP_H

#include "../sim/maneuver.h"
#include "../sim/world.h"

// Start flying the active craft to `body` (toast + log). 0 = refused (toast says why).
int flight_ap_start(World *w, int body);
// Stop at once; toast "AUTOPILOT OFF" when `toast` and it was running.
void flight_ap_stop(int toast);
// Start flying the map's maneuver nodes in order (toast + log). 0 = refused.
int flight_ap_start_nodes(World *w, const MnvBurn *list, int n);
// Start the DOCK run: the active craft docks with craft index `bIdx`. 0 = refused (toast says why).
int flight_ap_start_dock(World *w, int bIdx);
// Start the landing: the active craft comes down on the body it is at. 0 = refused (toast says why).
int flight_ap_start_land(World *w);
int flight_ap_running(void);
int flight_ap_dock(void);            // 1 = running, docking
int flight_ap_land(void);            // 1 = running, landing
const char *flight_ap_status(void);  // the status line of the run (also a few s after)
int flight_ap_node(void);            // 1 = running, flying the maneuver node
int flight_ap_target(void);          // body it is flying to (-1 = none)
// Once per step, before flight_controls' writes: a flight control used by the player stops
// the autopilot. Returns 1 while it still flies (skip the stick / throttle / stage / warp keys).
// px, py: circle pad as the ship sees it. Map open: nothing counts as a flight control.
int flight_ap_check_input(int mapOpen, float px, float py);
// Once per step, just before world_step: ap_update + ap_apply while it runs.
void flight_ap_step(World *w, float dt);
// Status panel (top screen, under the altitude panel): while running and a few s after.
void flight_ap_draw_status(float y);
int flight_ap_status_shown(void);   // 1 = that panel has something to show
// Autotest: one log line with phase, status, SOI, Pe, Ap.
void flight_ap_log_state(const World *w);

#endif
