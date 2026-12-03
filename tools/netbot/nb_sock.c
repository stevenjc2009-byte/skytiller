// nb_sock.c - see nb_sock.h.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <psapi.h>
typedef SOCKET sock_t;
#define BAD INVALID_SOCKET
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int sock_t;
#define BAD (-1)
#endif
#include "nb_sock.h"

static sock_t g_s = BAD;
static struct sockaddr_in g_peer;

int nbs_open(const char *hostport, int defaultPort) {
    char host[200], *colon;
    int port = defaultPort;
    struct addrinfo hints, *res = NULL;
#ifdef _WIN32
    WSADATA wd;
    u_long nb = 1;
    if (WSAStartup(MAKEWORD(2, 2), &wd) != 0) return -1;
    timeBeginPeriod(1);
#endif
    snprintf(host, sizeof host, "%s", hostport);
    colon = strrchr(host, ':');
    if (colon) { *colon = 0; port = atoi(colon + 1); }
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host, NULL, &hints, &res) != 0 || !res) { fprintf(stderr, "netbot: cannot resolve %s\n", host); return -1; }
    memcpy(&g_peer, res->ai_addr, sizeof g_peer);
    g_peer.sin_port = htons((uint16_t)port);
    freeaddrinfo(res);
    g_s = socket(AF_INET, SOCK_DGRAM, 0);
    if (g_s == BAD) return -1;
#ifdef _WIN32
    ioctlsocket(g_s, FIONBIO, &nb);
    {   // a Windows UDP socket reports ICMP "port unreachable" as a read error: switch that off
        DWORD off = 0, ret = 0;
        WSAIoctl(g_s, _WSAIOW(IOC_VENDOR, 12), &off, sizeof off, NULL, 0, &ret, NULL, NULL);
    }
#else
    fcntl(g_s, F_SETFL, fcntl(g_s, F_GETFL, 0) | O_NONBLOCK);
#endif
    return 0;
}

int nbs_send(const void *d, size_t n) {
    if (g_s == BAD) return -1;
    return sendto(g_s, (const char *)d, (int)n, 0, (struct sockaddr *)&g_peer, sizeof g_peer) < 0 ? -1 : 0;
}

int nbs_recv(void *buf, size_t cap) {
    struct sockaddr_in from;
#ifdef _WIN32
    int fl = sizeof from;
#else
    socklen_t fl = sizeof from;
#endif
    for (;;) {
        int n;
        if (g_s == BAD) return 0;
        n = (int)recvfrom(g_s, (char *)buf, (int)cap, 0, (struct sockaddr *)&from, &fl);
        if (n <= 0) return 0;
        if (from.sin_addr.s_addr == g_peer.sin_addr.s_addr && from.sin_port == g_peer.sin_port) return n;
    }
}

void nbs_close(void) {
    if (g_s == BAD) return;
#ifdef _WIN32
    closesocket(g_s);
#else
    close(g_s);
#endif
    g_s = BAD;
}

uint32_t nbs_ms(void) {
#ifdef _WIN32
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (uint32_t)((uint64_t)c.QuadPart * 1000u / (uint64_t)f.QuadPart);
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
#endif
}

void nbs_sleep(unsigned ms) {
#ifdef _WIN32
    Sleep(ms);
#else
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
#endif
}

long nbs_rss_kb(void) {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc)) return (long)(pmc.WorkingSetSize / 1024);
    return 0;
#else
    long pages = 0, rss = 0;
    FILE *f = fopen("/proc/self/statm", "r");
    if (!f) return 0;
    if (fscanf(f, "%ld %ld", &pages, &rss) != 2) rss = 0;
    fclose(f);
    return rss * 4;
#endif
}
