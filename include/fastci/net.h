/* FastCi - Portable TCP socket helpers shared by remote CAS and distributed HTTP.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef FCI_NET_H
#define FCI_NET_H

#include "fastci/types.h"

#if defined(FCI_OS_WINDOWS)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
typedef SOCKET fci_sock_t;
#  define FCI_INVALID_SOCK INVALID_SOCKET
#  define FCI_SOCKLEN_CAST(x) ((int)(x))
#else
#  include <arpa/inet.h>
#  include <netdb.h>
#  include <netinet/in.h>
#  include <netinet/tcp.h>
#  include <poll.h>
#  include <sys/socket.h>
#  include <sys/time.h>
#  include <sys/types.h>
#  include <unistd.h>
typedef int fci_sock_t;
#  define FCI_INVALID_SOCK (-1)
#  define FCI_SOCKLEN_CAST(x) ((socklen_t)(x))
#endif

enum {
    FCI_NET_DEFAULT_TIMEOUT_MS = 10000U
};

typedef enum {
    FCI_NET_IO_OK      = 0, /* operation completed; *n_out may be 0 on EOF */
    FCI_NET_IO_TIMEOUT = 1, /* absolute monotonic deadline expired */
    FCI_NET_IO_ERROR   = 2  /* socket error/disconnect */
} fci_net_io_result_t;

void       fci_net_init_once(void);
void       fci_sock_close(fci_sock_t s);
void       fci_sock_set_timeouts(fci_sock_t s, uint32_t timeout_ms);
void       fci_sock_set_nodelay(fci_sock_t s);
bool       fci_sock_set_nonblock(fci_sock_t s, bool nonblock);
bool       fci_sock_send_all(fci_sock_t s, const uint8_t *buf, size_t len);
int64_t    fci_sock_recv_some(fci_sock_t s, uint8_t *buf, size_t cap);
/* Wait until `s` is readable/writable or the absolute fci_now_ns() deadline
 * expires. Returns 1 when ready, 0 on timeout, -1 on error. */
int        fci_sock_wait_ready(fci_sock_t s, bool for_write, uint64_t deadline_ns);
/* Single recv bounded by an absolute monotonic deadline (no per-read reset). */
fci_net_io_result_t fci_sock_recv_some_deadline(fci_sock_t s, uint8_t *buf, size_t cap,
                                                uint64_t deadline_ns, int64_t *n_out);
/* Send all bytes bounded by one absolute monotonic deadline. */
fci_net_io_result_t fci_sock_send_all_deadline(fci_sock_t s, const uint8_t *buf, size_t len,
                                               uint64_t deadline_ns);
bool       fci_sock_connect_timed(fci_sock_t s, const struct sockaddr *addr,
                                  size_t addr_len, uint32_t timeout_ms);
fci_sock_t fci_sock_connect_addr(int family, int socktype, int protocol,
                                 const struct sockaddr *addr, size_t addrlen,
                                 uint32_t timeout_ms);
fci_sock_t fci_sock_connect_host_ex(const char *host, const char *port, uint32_t timeout_ms,
                                    struct sockaddr_storage *addr_out, size_t *addrlen_out,
                                    int *family_out, int *socktype_out, int *protocol_out);
fci_sock_t fci_sock_connect_host(const char *host, const char *port, uint32_t timeout_ms);

#endif /* FCI_NET_H */
