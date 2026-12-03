// autotest.h - scripted input + screenshots for emulator tests (AUTOTEST
// builds only; in release builds every function is a harmless no-op).
//
// Script: sdmc:/skytiller/autotest.txt, one command per line ('#' = comment):
//   wait N                 do nothing for N frames
//   press KEY [F]          hold KEY for F frames (default 1), then 1 frame released
//   hold KEY N             start holding KEY (until `release KEY`), then wait N frames
//   release KEY|ALL        stop holding
//   touch X Y [F]          touch bottom screen at X,Y for F frames (default 1) + 1 up frame
//   drag X1 Y1 X2 Y2 N     touch moving X1,Y1 -> X2,Y2 over N frames, then lift
//   pull X1 Y1 X2 Y2 N H   the same, then down H frames more while the script goes on
//   shot NAME              screenshot of the next rendered frame (shot.h)
//   cmd TEXT               run TEXT through the registered command handlers
//   log TEXT               write TEXT to the log
//   quit                   write QUIT to the log and exit the app
// KEY names: see input_key_from_name(). End of script = quit.
// Log: sdmc:/skytiller/autotest.log - every command with frame number and fps
// stats, every log_printf() line, and a final "QUIT" line.
#ifndef SKY_AUTOTEST_H
#define SKY_AUTOTEST_H

#include <3ds.h>
#include <stdbool.h>

typedef struct {
    u32 keys;
    bool touching;
    int tx, ty;
} AutotestInput;

// Handler for `cmd TEXT`; return true if it understood TEXT. Several may be
// registered (max 8); the newest is asked first.
typedef bool (*AutotestCmdFn)(const char *text);

void autotest_init(void);           // load script, open log (before gfx_init)
void autotest_frame(void);          // once per frame, before input_update()
bool autotest_get_input(AutotestInput *out);  // false = no script running
void autotest_after_frame(void);    // after gfx_frame_end(): takes pending shots
bool autotest_quit_requested(void);
void autotest_set_cmd_handler(AutotestCmdFn fn);
// While busy() returns true the script does not read its next line (frames, input and the app go on).
// A long async test (netprobe) holds the script this way. NULL = no hold.
void autotest_set_hold(bool (*busy)(void));
void autotest_shutdown(void);

#endif
