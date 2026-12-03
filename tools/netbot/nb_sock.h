// nb_sock.h - one non-blocking UDP socket to the server (winsock or POSIX), and a millisecond clock.
#ifndef NB_SOCK_H
#define NB_SOCK_H
#include <stddef.h>
#include <stdint.h>

int nbs_open(const char *hostport, int defaultPort);   // 0 ok, -1 failed (message on stderr)
int nbs_send(const void *d, size_t n);                  // 0 sent, -1 error
int nbs_recv(void *buf, size_t cap);                    // bytes, 0 = nothing (only datagrams from the server)
void nbs_close(void);
uint32_t nbs_ms(void);                                  // monotonic milliseconds
void nbs_sleep(unsigned ms);
long nbs_rss_kb(void);                                  // this process, KB

#endif
