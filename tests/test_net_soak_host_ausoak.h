// test_net_soak_host_ausoak.h - the hostile seat, the stranger probes and the session watch of the soak (see test_net_soak_host_ausoak.c).
#ifndef SKY_TEST_NET_SOAK_HOST_AUSOAK_H
#define SKY_TEST_NET_SOAK_HOST_AUSOAK_H

#include "test_net_soak_ausoak.h"

#define SK_PROBE_NODE 13                // the address a stranger's probe comes from: its answers are kept
#define SK_JUNK_NODE 14                 // addresses that only send junk

void sk_probe_take(Sk *k, const void *d, size_t n);
void sk_hostile_take(Sk *k, const unsigned char *d, size_t n);
void sk_hostile_step(Sk *k, NetSend send, void *user);
void sk_note_reborn(Sk *k, int c);
void sk_watch_session(Sk *k, int c);    // after console c's frame: a new session token = a rejoin: the old one must be dead

#endif
