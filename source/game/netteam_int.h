// netteam_int.h - shared by netteam.c and netteam_draw.c.
#ifndef SKY_NETTEAM_INT_H
#define SKY_NETTEAM_INT_H

#include "netteam.h"
#include "scene.h"
#include "../net/net_sync.h"
#include "../net/ngteam.h"

#define NT_SAY_REST_S 2.0       // s between two messages (the client's own limit too)

typedef struct {
    int page;                   // NTM_*
    const Scene *scene;         // the scene it was opened in: another one closes it
    char line[40];              // the newest message
    uint32_t lineCol;
    double lineUntil, sayRest;  // timing_seconds()
    NgAsk ask;
    int askShown;
    const NetSync *raceOf;      // the session `race` is of
    NetRace race;               // as last seen: the news is the difference
    double wentStart;           // the race whose GO was shown
} NtTeam;

extern NtTeam g_nt;

void nt_names(const char *names[NET_PLAYERS + 1]);
void nt_say(int what);
int nt_say_ready(void);
void nt_hand_over(void);
void nt_race(int op, int kind);
int nt_warp_level(void);        // what another player asks for (also after NO), 0 = nothing

#endif
