// test_audit_aust.c - scene / state machine audit checks (agent -aust).
#include "t.h"
#include "game/flight_pause_act.h"

// The LEAVE SESSION? question must never survive into a flight that is not online, or an unpaused one.
TEST(aust_leave_question_does_not_outlive_the_session) {
    int asking, paused, online;
    for (asking = 0; asking <= 1; asking++) {
        for (paused = 0; paused <= 1; paused++) {
            for (online = 0; online <= 1; online++) {
                int r = fpa_asking(asking, paused, online);
                if (!online) CHECK_MSG(r == 0, "offline, asking %d paused %d: still asking", asking, paused);
                else if (!paused) CHECK_MSG(r == 0, "online, asking %d, menu closed: still asking", asking);
                else CHECK(r == asking);   // online and paused: the player's own answer stands
            }
        }
    }
}
