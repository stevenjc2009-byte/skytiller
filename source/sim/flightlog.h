// flightlog.h - flight log of records (GAME-7): the highest, fastest, longest and farthest of every
// ship of mine. flightrec_step() keeps the numbers of each craft (Craft.rec, saved with the flight);
// FlightLog is the list kept for good on the SD card, one row per craft name plus the best of all.
// Host-compilable.
#ifndef SKY_FLIGHTLOG_H
#define SKY_FLIGHTLOG_H

#include <stddef.h>
#include "world.h"

#define FLIGHTREC_REST 30   // steps at rest that end a flight (physics.c LAND_FRAMES)

// Once per world step: every rocket of mine (Craft.remote == 0). Reads the craft, changes only rec.
void flightrec_step(World *w);
// Seconds of the flight going on now (0 when down).
double flightrec_air_time(const World *w, const Craft *c);

enum { FLOG_ALT = 0, FLOG_SPEED, FLOG_TIME, FLOG_LAND, FLOG_KINDS };
#define FLOG_MAX 32            // rows kept; a new name pushes out the one flown longest ago
typedef struct {
    char name[16];
    double v[FLOG_KINDS];      // m above Earth, m/s, s, m from the launch place; 0 = none yet
} FlogRow;
typedef struct {
    FlogRow row[FLOG_MAX];     // newest flown first
    int n;
    FlogRow best[FLOG_KINDS];  // best[k]: the name and value of the best of all in v[k]
} FlightLog;

// Takes one craft's numbers into the list (kept per name, biggest wins). Returns 1 if a record
// grew or a row was added, else 0.
int flog_add(FlightLog *L, const char *name, const double v[FLOG_KINDS]);
// Takes in every flown rocket of mine. Returns 1 if anything changed.
int flog_from_world(FlightLog *L, const World *w);
// Text form (file). Returns the length written (without the 0), 0 if it does not fit.
size_t flog_write(const FlightLog *L, char *out, size_t cap);
#define FLOG_TEXT_MAX ((FLOG_MAX + FLOG_KINDS + 1) * 100)
// Reads the text form; bad lines are skipped. L is emptied first. Returns the rows read.
int flog_read(FlightLog *L, const char *text, size_t len);
// "12.3 KM", "451 M/S", "1H 02M 10S" ... for value v of kind k ("-" when 0).
void flog_text(char *buf, int n, int k, double v);

#endif
