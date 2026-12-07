// updater.h - the in-game updater: looks for a newer release on GitHub, downloads its CIA over HTTPS
// and installs it. All network work is on one background thread; every call here returns at once.
//
//   updater_check()     reads update.txt of the newest release
//   updater_install()   only in state FOUND (or FAILED after a found one): download + install
//   updater_cancel()    stops a check or download soon (the thread notices within about a second)
// The CIA is installed while it downloads, but only committed when its size and SHA-256 are right.
#ifndef SKY_UPDATER_H
#define SKY_UPDATER_H

#include <stdbool.h>
#include <stdint.h>
#include "net/updfeed.h"

enum {
    UPD_IDLE = 0,       // nothing done yet
    UPD_CHECKING,
    UPD_CURRENT,        // this is the newest version
    UPD_FOUND,          // updater_info() is newer
    UPD_CHECK_FAILED,   // updater_error()
    UPD_LOADING,        // downloading + writing
    UPD_FINISHING,      // last step of the install
    UPD_DONE,           // installed: updater_restart()
    UPD_FAILED          // updater_error(); nothing was changed
};

void updater_check(void);
void updater_install(void);
void updater_cancel(void);
void updater_frame(void);               // main thread, every frame: ends finished threads
void updater_shutdown(void);            // waits for the thread (game exit)
int updater_state(void);
bool updater_busy(void);                // thread still using Wi-Fi
const UpdInfo *updater_info(void);      // valid once FOUND
float updater_progress(void);           // 0..1 while LOADING
const char *updater_error(void);        // capitals, at most 46 letters a line; "" = none
const char *updater_error_code(void);   // "E56 H0" = libcurl code + HTTP status of the failure; "" = none
void updater_restart(void);             // ask main to leave and start the new version
bool updater_restart_wanted(void);
void updater_set_base(const char *base);  // tests only: another release address ("http://..." allowed)
bool updater_cmd(const char *text);       // autotest: upd_base URL, upd_check, upd_install, upd_status

#endif
