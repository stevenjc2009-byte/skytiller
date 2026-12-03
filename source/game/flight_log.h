// flight_log.h - the flight log of this SD card (GAME-7): list of records, its file
// (skytiller/flightlog.txt) and the FLIGHT LOG scene of the main menu ("flightlog").
#ifndef SKY_FLIGHT_LOG_H
#define SKY_FLIGHT_LOG_H

#include "../sim/flightlog.h"

const FlightLog *flight_log_get(void);
void flight_log_load(void);                        // once at startup
// Once per flight step: takes in what my ships did; queues the file when a ship is down (or
// every 30 s), at most every 5 s.
void flight_log_step(const World *w, float dt);
void flight_log_save(void);                        // leaving the flight: write now if anything changed

#endif
