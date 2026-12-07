// ngteam.c - multiplayer TEAM words (ngteam.h).
#include <stdio.h>
#include <string.h>
#include "net/ngteam.h"

static const char *const k_say[NET_SAY_COUNT] = { "WAIT", "READY", "LAUNCHING", "NICE", "GO", "HELP",
                                                  "COMING", "LET'S DOCK", "YES", "NO", "OOPS", "THANKS" };
static const char *const k_goal[NET_RACE_KINDS] = { "REACH ORBIT", "ORBIT THE MOON", "LAND ON THE MOON", "LAND ON MARS" };

const char *ng_say_words(int what) { return what >= 0 && what < NET_SAY_COUNT ? k_say[what] : "?"; }
int ng_say_clean(char *out, size_t cap, const char *in, int maxLen) {
    size_t n = 0;
    int space = 1;                                  // 1 at the start: leading spaces are dropped
    if (!out || cap == 0) return 0;
    out[0] = 0;
    if (!in) return 0;
    if (maxLen < 0 || (size_t)maxLen > cap - 1) maxLen = (int)(cap - 1);
    for (; *in && (int)n < maxLen; in++) {
        unsigned char ch = (unsigned char)*in;
        if (ch < 32 || ch > 126) continue;
        if (ch >= 'a' && ch <= 'z') ch = (unsigned char)(ch - 32);
        if (ch == ' ') {
            if (space) continue;
            space = 1;
        } else space = 0;
        out[n++] = (char)ch;
    }
    while (n > 0 && out[n - 1] == ' ') n--;         // the cap may have ended on a space
    out[n] = 0;
    return (int)n;
}

const char *ng_race_goal(int kind) { return kind >= 0 && kind < NET_RACE_KINDS ? k_goal[kind] : "?"; }

void ng_race_clock(char *out, size_t cap, double secs) {
    long s;
    if (!(secs > 0.0)) secs = 0.0;
    if (secs > 3599999.0) secs = 3599999.0;      // 999:59:59
    s = (long)secs;
    if (s >= 3600) snprintf(out, cap, "%ld:%02ld:%02ld", s / 3600, s / 60 % 60, s % 60);
    else snprintf(out, cap, "%ld:%02ld", s / 60, s % 60);
}

static int in(int mask, int p) { return p >= 1 && p <= NET_PLAYERS && (mask >> (p - 1) & 1); }

int ng_race_rows(const NetRace *q, int me, double now, const char *const *names, char a[NG_RACE_ROW], char b[NG_RACE_ROW]) {
    char t[16];
    if (q->state != NET_RACE_OPEN && q->state != NET_RACE_RUN) return 0;
    snprintf(a, NG_RACE_ROW, "%s", ng_race_goal(q->kind));
    if (q->state == NET_RACE_OPEN) {
        snprintf(b, NG_RACE_ROW, "%s", in(q->joined, me) ? "RACE: WAITING" : "RACE: JOIN IN TEAM");
        return 1;
    }
    if (now < q->start) {
        unsigned left = q->start - now < 98.0 ? (unsigned)(q->start - now) + 1u : 99u;
        snprintf(b, NG_RACE_ROW, "RACE STARTS IN %u", left % 100u);
        return 1;
    }
    if (q->winner) {
        ng_race_clock(t, sizeof t, q->finish[q->winner] - q->start);
        snprintf(b, NG_RACE_ROW, "%.*s %s", NG_RACE_ROW - 2 - (int)strlen(t), q->winner == me ? "YOU WON" : names[q->winner], t);
        return 1;
    }
    ng_race_clock(t, sizeof t, now - q->start);
    snprintf(b, NG_RACE_ROW, "RACE %s", t);
    return 1;
}

int ng_race_news(const NetRace *was, const NetRace *is, int me, const char *const *names, char *out, size_t cap, int *who) {
    char t[16];
    int p, again = was->state != NET_RACE_RUN || was->start != is->start;   // not the same running race
    *who = 0;
    if (is->state == NET_RACE_OPEN) {
        if (was->state == NET_RACE_OPEN || is->host == me || is->host < 1 || is->host > NET_PLAYERS) return 0;
        *who = is->host;
        snprintf(out, cap, "%s ASKS FOR A RACE", names[is->host]);
        return 1;
    }
    if (is->state == NET_RACE_RUN && again) {
        if (is->late) return 0;                                              // found running when I joined: not a start I can get ready for
        snprintf(out, cap, "RACE: %s - GET READY", ng_race_goal(is->kind));
        return 1;
    }
    if (is->state == NET_RACE_NONE && was->state == NET_RACE_RUN) {          // gone while it ran (the relay started again: a race is not saved)
        snprintf(out, cap, "THE RACE WAS STOPPED");
        return 1;
    }
    if (is->state != NET_RACE_RUN && is->state != NET_RACE_DONE) {
        if (was->state != NET_RACE_OPEN || !in(was->joined, me)) return 0;
        snprintf(out, cap, "THE RACE WAS CALLED OFF");
        return 1;
    }
    if (again) return 0;                                                     // joined after it: old news
    if (is->winner && !was->winner) {
        *who = is->winner;
        ng_race_clock(t, sizeof t, is->finish[is->winner] - is->start);      // no time: all the others left
        snprintf(out, cap, "%s WON THE RACE%s%s", is->winner == me ? "YOU" : names[is->winner],
                 is->finish[is->winner] > 0.0 ? " " : "", is->finish[is->winner] > 0.0 ? t : "");
        return 1;
    }
    for (p = 1; p <= NET_PLAYERS; p++)
        if (is->finish[p] > 0.0 && !(was->finish[p] > 0.0)) {
            *who = p;
            ng_race_clock(t, sizeof t, is->finish[p] - is->start);
            snprintf(out, cap, "%s FINISHED %s", p == me ? "YOU" : names[p], t);
            return 1;
        }
    if (is->state == NET_RACE_DONE && was->state != NET_RACE_DONE && !is->winner) {
        snprintf(out, cap, "RACE OVER - NOBODY WON");
        return 1;
    }
    for (p = 1; p <= NET_PLAYERS; p++)
        if (in(is->left, p) && !in(was->left, p)) {
            *who = p;
            snprintf(out, cap, "%s LEFT THE RACE", p == me ? "YOU" : names[p]);
            return 1;
        }
    return 0;
}

int ng_ask_step(NgAsk *a, int level, int player) {
    if (level != a->level || player != a->player) {
        a->level = level;
        a->player = player;
        a->hidden = 0;
    }
    return a->level > 0 && !a->hidden;
}

void ng_ask_hide(NgAsk *a) { a->hidden = 1; }

int ng_ask_frame(NgAsk *a, int joined, int level, int player) {
    return joined ? ng_ask_step(a, level, player) : ng_ask_step(a, 0, 0);
}

int ng_race_mine(const NetRace *q, int me) {
    return q->state == NET_RACE_RUN && me >= 1 && me <= NET_PLAYERS && in(q->joined, me) && !in(q->left, me) &&
           q->finish[me] <= 0.0;
}

int ng_race_cheats(int cheats, const NetRace *q, int me) { return ng_race_mine(q, me) ? 0 : cheats; }

int ng_session_is_new(uint32_t *seen, uint32_t serial) {
    if (*seen == serial) return 0;
    *seen = serial;
    return serial != 0;
}
