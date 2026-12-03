// main.c - the Skytiller multiplayer server: a UDP socket, the relay, and a save file.
//   skytiller-server [--port N] [--bind IPV4] [--code TEXT] [--data DIR] [--selftest] [--help]
// The join code may also come from the environment (SKYTILLER_CODE) so it need not show in `ps`.
// Saves world.sav (temp file, fsync, rename; .bak kept) every 60 s while changed or played, when the
// last player leaves, and on SIGTERM / SIGINT (Windows: Ctrl+C / Ctrl+Break). No root needed.
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock_t;
#define SOCK_BAD INVALID_SOCKET
#define sock_close closesocket
#define SOCK_SIGNALS 2
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int sock_t;
#define SOCK_BAD (-1)
#define sock_close close
#endif
#include "net/net_relay.h"
#include "selftest.h"
#include "store.h"

#define TICK_MS 33
#define SAVE_EVERY_MS 60000u
#define LEAVE_SAVE_MS 30000u     // at least this between two "last player left" saves
#define MAX_PER_TICK 512

static volatile sig_atomic_t g_stop;
static void on_signal(int s) { (void)s; g_stop = 1; }

static uint32_t now_ms(void) {
#ifdef _WIN32
    return (uint32_t)GetTickCount64() + 1000u;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u) + 1000u;
#endif
}

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...) {
    char line[400], stamp[32];
    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    va_list ap;
    stamp[0] = 0;
    if (tm) strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", tm);
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    printf("[%s] %s\n", stamp, line);
    fflush(stdout);
}

static sock_t g_sock = SOCK_BAD;

// Session tokens come from this, a new number each time: one seed could be found by trying.
static uint32_t random_number(void *user) {
    uint32_t s = (uint32_t)time(NULL) ^ (now_ms() * 2654435761u);
    (void)user;
#ifdef _WIN32
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);                   // Windows is only for trying it out
    s ^= (uint32_t)q.QuadPart * 2246822519u;
#else
    uint32_t u;
    FILE *f = fopen("/dev/urandom", "rb");
    if (f) {
        if (fread(&u, sizeof u, 1, f) == 1) s ^= u;
        fclose(f);
    }
    s ^= (uint32_t)getpid() << 16;
#endif
    return s;
}

static void relay_log(void *user, const char *line) { (void)user; say("%s", line); }

// An address is ip:port packed into 48 bits (host order ip in the high 32).
static void relay_send(void *user, uint64_t addr, const void *d, size_t n) {
    struct sockaddr_in sa;
    (void)user;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl((uint32_t)(addr >> 16));
    sa.sin_port = htons((uint16_t)(addr & 0xFFFF));
    sendto(g_sock, (const char *)d, (int)n, 0, (struct sockaddr *)&sa, sizeof sa);
}

static void usage(void) {
    printf("skytiller-server [--port N] [--bind IPV4] [--code TEXT] [--data DIR] [--selftest]\n"
           "  --port N     UDP port (default %d)\n"
           "  --bind IP    address to listen on (default 0.0.0.0)\n"
           "  --code TEXT  join code (default: env SKYTILLER_CODE, else none)\n"
           "  --data DIR   where world.sav lives (default .)\n"
           "  --selftest   run the built-in check and exit (0 = ok)\n",
           NET_PORT);
}

static int open_socket(const char *bindIp, int port) {
    struct sockaddr_in sa;
#ifdef _WIN32
    WSADATA wd;
    u_long nb = 1;
    if (WSAStartup(MAKEWORD(2, 2), &wd) != 0) return -1;
#endif
    g_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (g_sock == SOCK_BAD) return -1;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, bindIp, &sa.sin_addr) != 1) { fprintf(stderr, "bad --bind address\n"); return -1; }
    if (bind(g_sock, (struct sockaddr *)&sa, sizeof sa) != 0) return -1;
#ifdef _WIN32
    ioctlsocket(g_sock, FIONBIO, &nb);
#else
    fcntl(g_sock, F_SETFL, fcntl(g_sock, F_GETFL, 0) | O_NONBLOCK);
#endif
    return 0;
}

static void save_now(const char *dir, NetRelay *r, const char *why) {
    char err[300];
    if (store_save(dir, r, err, sizeof err) == 0) { relay_clean(r); say("saved world (%s)", why); }
    else say("SAVE FAILED (%s): %s", why, err);
}

int main(int argc, char **argv) {
    const char *bindIp = "0.0.0.0", *dir = ".", *code = getenv("SKYTILLER_CODE");
    int port = NET_PORT, i, selftest = 0;
    NetRelay *r;
    char msg[700];
    uint32_t lastSave, lastLeave, t, prevPlayers = 0;
    uint8_t buf[2048];
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--port") && i + 1 < argc) port = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--bind") && i + 1 < argc) bindIp = argv[++i];
        else if (!strcmp(argv[i], "--code") && i + 1 < argc) code = argv[++i];
        else if (!strcmp(argv[i], "--data") && i + 1 < argc) dir = argv[++i];
        else if (!strcmp(argv[i], "--selftest")) selftest = 1;
        else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) { usage(); return 0; }
        else { fprintf(stderr, "unknown option %s\n", argv[i]); usage(); return 2; }
    }
    if (selftest) return server_selftest(strcmp(dir, ".") ? dir : NULL);
    if (port < 1 || port > 65535) { fprintf(stderr, "bad --port\n"); return 2; }
    if (code && strlen(code) >= NET_CODE_LEN) { fprintf(stderr, "join code too long (max %d characters)\n", NET_CODE_LEN - 1); return 2; }
    if (open_socket(bindIp, port) != 0) { fprintf(stderr, "cannot listen on %s:%d\n", bindIp, port); return 1; }
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
#ifdef SIGBREAK
    signal(SIGBREAK, on_signal);
#endif
    r = relay_new(code, random_number(NULL), relay_send, relay_log, NULL);
    if (!r) { fprintf(stderr, "out of memory\n"); return 1; }
    relay_set_random(r, random_number, NULL);
    store_load(dir, r, msg, sizeof msg);
    say("%s", msg);
    say("skytiller-server listening on %s:%d udp, join code %s, data %s", bindIp, port, code && code[0] ? "set" : "none", dir);
    lastSave = now_ms();
    lastLeave = lastSave - LEAVE_SAVE_MS;
    while (!g_stop) {
        fd_set fds;
        struct timeval tv;
        int n = 0;
        FD_ZERO(&fds);
        FD_SET(g_sock, &fds);
        tv.tv_sec = 0;
        tv.tv_usec = TICK_MS * 1000;
        select((int)g_sock + 1, &fds, NULL, NULL, &tv);
        for (n = 0; n < MAX_PER_TICK; n++) {
            struct sockaddr_in from;
#ifdef _WIN32
            int fl = sizeof from;
#else
            socklen_t fl = sizeof from;
#endif
            int got = (int)recvfrom(g_sock, (char *)buf, sizeof buf, 0, (struct sockaddr *)&from, &fl);
            if (got < 0) break;
            if (got > NET_MTU || from.sin_family != AF_INET) continue;     // too big for us: drop
            relay_take(r, ((uint64_t)ntohl(from.sin_addr.s_addr) << 16) | ntohs(from.sin_port), buf, (size_t)got, now_ms());
        }
        t = now_ms();
        relay_step(r, t);
        if (prevPlayers > 0 && relay_players(r) == 0 && t - lastLeave >= LEAVE_SAVE_MS) {   // else: at the next minute
            lastLeave = t;
            save_now(dir, r, "last player left");
        }
        prevPlayers = (uint32_t)relay_players(r);
        if (t - lastSave >= SAVE_EVERY_MS) {
            lastSave = t;
            if (relay_dirty(r) || relay_players(r) > 0) save_now(dir, r, "periodic");
        }
    }
    say("stopping (signal)");
    save_now(dir, r, "shutdown");
    relay_free(r);
    sock_close(g_sock);
    return 0;
}
