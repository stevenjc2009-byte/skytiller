// netprobe.h - feasibility probe for the network layers (AUTOTEST builds only), run from a script:
//   cmd netprobe HOST:PORT [LOOKUPNAME [SOCBUF_KB]]
// Name lookup, 50 echoed datagrams of 1200 bytes at 10 Hz (round trip), then local wireless init /
// scan / create, with memory numbers and the worst frame time of every step. All lines start with
// "NETPROBE" in autotest.log; a panel shows the numbers on the bottom screen. The script is held
// until the probe ends. Needs tools/emu/net_echo.py running on the PC for the UDP part.
#ifndef SKY_NETPROBE_H
#define SKY_NETPROBE_H

#ifdef AUTOTEST
void netprobe_frame(void);                // once per frame, after autotest_frame()
void netprobe_draw_bottom(void);          // after the bottom screen is drawn
#else
static inline void netprobe_frame(void) {}
static inline void netprobe_draw_bottom(void) {}
#endif

#endif
