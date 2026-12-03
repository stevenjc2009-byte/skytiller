// test_net_meet_util.h - ships with docking ports, and putting one nose to nose with another (four-player tests).
#ifndef SKY_TEST_NET_MEET_UTIL_H
#define SKY_TEST_NET_MEET_UTIL_H

#include "test_net_sync_util.h"

void nm_ship(Craft *bp, int ports);             // pod, tank, engine (1 port on top) or a second port below (2)
// Console k's craft ub with its port pb to port pa of craft ua, `gap` m apart, closing at v m/s.
// pa, pb: which of the craft's docking ports (0, 1).
void nm_face(NtSim *n, int k, int ua, int pa, int ub, int pb, double gap, double v);
int nm_mine(const NtSim *n, int k);             // uid of console k's first own craft, -1 = none
int nm_one(NtSim *n);                           // condition: one craft in every running world, and all agree
int nm_dock(NtSim *n, int k, int ua, int pa, int ub, int crafts);   // k flies ub to ua until that many crafts are left. 1 = done
int nm_owner(const NtSim *n, int uid);          // the console that owns it, -1 = none or several

#endif
