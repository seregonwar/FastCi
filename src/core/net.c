/* FastCi - Portable TCP socket helpers shared by remote CAS and distributed HTTP.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#if !defined(_WIN32) && !defined(_WIN64)
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif
#  if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#    define _DARWIN_C_SOURCE
#  endif
#else
#  if !defined(_WIN32_WINNT)
#    define _WIN32_WINNT 0x0601
#  elif _WIN32_WINNT < 0x0601
#    undef _WIN32_WINNT
#    define _WIN32_WINNT 0x0601
#  endif
#endif

#include "fastci/net.h"
#include "fastci/os.h"

#include <errno.h>
#include <limits.h>
#include <string.h>

#if defined(FCI_OS_WINDOWS)
#  include <windows.h>
#else
#  include <fcntl.h>
#endif

#if defined(FCI_OS_WINDOWS)
static BOOL CALLBACK fci_wsa_init_once_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    WSADATA wd;
    return (WSAStartup(MAKEWORD(2, 2), &wd) == 0) ? TRUE : FALSE;
}
#endif

void fci_net_init_once(void) {
#if defined(FCI_OS_WINDOWS)
    static INIT_ONCE s_wsa_once = INIT_ONCE_STATIC_INIT;
    (void)InitOnceExecuteOnce(&s_wsa_once, fci_wsa_init_once_cb, NULL, NULL);
#endif
}

void fci_sock_close(fci_sock_t s) {
    if (s == FCI_INVALID_SOCK) return;
#if defined(FCI_OS_WINDOWS)
    (void)closesocket(s);
#else
    (void)close(s);
#endif
}

void fci_sock_set_timeouts(fci_sock_t s, uint32_t timeout_ms) {
    if (timeout_ms == 0U) {
        timeout_ms = (uint32_t)FCI_NET_DEFAULT_TIMEOUT_MS;
    }
#if defined(FCI_OS_WINDOWS)
    DWORD tv = (DWORD)timeout_ms;
    (void)setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv, (int)sizeof(tv));
    (void)setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tv, (int)sizeof(tv));
#else
    struct timeval tv;
    tv.tv_sec  = (time_t)(timeout_ms / 1000U);
    tv.tv_usec = (suseconds_t)((timeout_ms % 1000U) * 1000U);
    (void)setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, (socklen_t)sizeof(tv));
    (void)setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, (socklen_t)sizeof(tv));
#endif
}

void fci_sock_set_nodelay(fci_sock_t s) {
    int one = 1;
    (void)setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one,
                     FCI_SOCKLEN_CAST(sizeof(one)));
#if !defined(FCI_OS_WINDOWS) && defined(SO_NOSIGPIPE)
    (void)setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, (const char *)&one,
                     FCI_SOCKLEN_CAST(sizeof(one)));
#endif
}

bool fci_sock_set_nonblock(fci_sock_t s, bool nonblock) {
#if defined(FCI_OS_WINDOWS)
    u_long mode = nonblock ? 1UL : 0UL;
    return ioctlsocket(s, (long)FIONBIO, &mode) == 0;
#else
    int fl = fcntl(s, F_GETFL, 0);
    if (fl < 0) return false;
    int nfl = nonblock ? (fl | O_NONBLOCK) : (fl & ~O_NONBLOCK);
    return fcntl(s, F_SETFL, nfl) == 0;
#endif
}

bool fci_sock_send_all(fci_sock_t s, const uint8_t *buf, size_t len) {
    size_t sent = 0U;
    while (sent < len) {
        size_t rem = len - sent;
        if (rem > 1048576U) rem = 1048576U;
#if defined(FCI_OS_WINDOWS)
        int n = send(s, (const char *)(buf + sent), (int)rem, 0);
        if (n <= 0) return false;
        sent += (size_t)n;
#else
        int flags = 0;
#  if defined(MSG_NOSIGNAL)
        flags = MSG_NOSIGNAL;
#  endif
        ssize_t n = send(s, buf + sent, rem, flags);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        sent += (size_t)n;
#endif
    }
    return true;
}

int64_t fci_sock_recv_some(fci_sock_t s, uint8_t *buf, size_t cap) {
    if (cap > 1048576U) cap = 1048576U;
#if defined(FCI_OS_WINDOWS)
    int n = recv(s, (char *)buf, (int)cap, 0);
    return (n < 0) ? -1 : (int64_t)n;
#else
    for (;;) {
        ssize_t n = recv(s, buf, cap, 0);
        if (n < 0 && errno == EINTR) continue;
        return (n < 0) ? -1 : (int64_t)n;
    }
#endif
}

int fci_sock_wait_ready(fci_sock_t s, bool for_write, uint64_t deadline_ns) {
    if (s == FCI_INVALID_SOCK) return -1;
#if defined(FCI_OS_WINDOWS)
    for (;;) {
        uint64_t now = fci_now_ns();
        if (now >= deadline_ns) return 0;
        uint64_t rem_ms = (deadline_ns - now + 999999ULL) / 1000000ULL;
        if (rem_ms == 0ULL) rem_ms = 1ULL;
        if (rem_ms > 0x7FFFFFFFULL) rem_ms = 0x7FFFFFFFULL;
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(s, &fds);
        struct timeval tv;
        tv.tv_sec  = (long)(rem_ms / 1000ULL);
        tv.tv_usec = (long)((rem_ms % 1000ULL) * 1000ULL);
        int sr = select(0, for_write ? NULL : &fds, for_write ? &fds : NULL, NULL, &tv);
        if (sr > 0) return 1;
        if (sr == 0) return 0;
        int we = WSAGetLastError();
        if (we == WSAEINTR) continue;
        return -1;
    }
#else
    for (;;) {
        uint64_t now = fci_now_ns();
        if (now >= deadline_ns) return 0;
        uint64_t rem_ms = (deadline_ns - now + 999999ULL) / 1000000ULL;
        if (rem_ms == 0ULL) rem_ms = 1ULL;
        int poll_ms = (rem_ms > (uint64_t)INT_MAX) ? INT_MAX : (int)rem_ms;
        struct pollfd pfd;
        pfd.fd      = s;
        pfd.events  = for_write ? POLLOUT : POLLIN;
        pfd.revents = 0;
        int pr = poll(&pfd, 1, poll_ms);
        if (pr > 0) {
            if ((pfd.revents & POLLNVAL) != 0) return -1;
            return 1;
        }
        if (pr == 0) return 0;
        if (errno == EINTR) continue;
        return -1;
    }
#endif
}

fci_net_io_result_t fci_sock_recv_some_deadline(fci_sock_t s, uint8_t *buf, size_t cap,
                                                uint64_t deadline_ns, int64_t *n_out) {
    if (n_out != NULL) *n_out = 0;
    if (s == FCI_INVALID_SOCK || buf == NULL) return FCI_NET_IO_ERROR;
    if (cap > 1048576U) cap = 1048576U;
    for (;;) {
        int ready = fci_sock_wait_ready(s, false, deadline_ns);
        if (ready == 0) return FCI_NET_IO_TIMEOUT;
        if (ready < 0) return FCI_NET_IO_ERROR;
#if defined(FCI_OS_WINDOWS)
        int n = recv(s, (char *)buf, (int)cap, 0);
        if (n >= 0) {
            if (n_out != NULL) *n_out = (int64_t)n;
            return FCI_NET_IO_OK;
        }
        int we = WSAGetLastError();
        if (we == WSAEINTR) continue;
        if (we == WSAEWOULDBLOCK || we == WSAETIMEDOUT) {
            if (fci_now_ns() >= deadline_ns) return FCI_NET_IO_TIMEOUT;
            continue;
        }
        return FCI_NET_IO_ERROR;
#else
        ssize_t n = recv(s, buf, cap, 0);
        if (n >= 0) {
            if (n_out != NULL) *n_out = (int64_t)n;
            return FCI_NET_IO_OK;
        }
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            if (fci_now_ns() >= deadline_ns) return FCI_NET_IO_TIMEOUT;
            continue;
        }
        return FCI_NET_IO_ERROR;
#endif
    }
}

fci_net_io_result_t fci_sock_send_all_deadline(fci_sock_t s, const uint8_t *buf, size_t len,
                                               uint64_t deadline_ns) {
    if (s == FCI_INVALID_SOCK || (buf == NULL && len > 0U)) return FCI_NET_IO_ERROR;
    size_t sent = 0U;
    fci_net_io_result_t rc = FCI_NET_IO_OK;
    /* Sending on a blocking socket after poll() can still block up to
     * SO_SNDTIMEO when the send buffer fills mid-transfer, overshooting the
     * absolute deadline. Use nonblocking sends (per-call MSG_DONTWAIT where
     * available, temporary nonblocking mode otherwise) and retry via poll. */
    bool toggled_nonblock = false;
#if defined(FCI_OS_WINDOWS)
    toggled_nonblock = fci_sock_set_nonblock(s, true);
#elif !defined(MSG_DONTWAIT)
    toggled_nonblock = fci_sock_set_nonblock(s, true);
#endif
    while (sent < len) {
        int ready = fci_sock_wait_ready(s, true, deadline_ns);
        if (ready == 0) {
            rc = FCI_NET_IO_TIMEOUT;
            break;
        }
        if (ready < 0) {
            rc = FCI_NET_IO_ERROR;
            break;
        }
        size_t rem = len - sent;
        if (rem > 1048576U) rem = 1048576U;
#if defined(FCI_OS_WINDOWS)
        int n = send(s, (const char *)(buf + sent), (int)rem, 0);
        if (n > 0) {
            sent += (size_t)n;
            continue;
        }
        if (n < 0) {
            int we = WSAGetLastError();
            if (we == WSAEINTR) continue;
            if (we == WSAEWOULDBLOCK || we == WSAETIMEDOUT) {
                if (fci_now_ns() >= deadline_ns) {
                    rc = FCI_NET_IO_TIMEOUT;
                    break;
                }
                continue;
            }
        }
        rc = FCI_NET_IO_ERROR;
        break;
#else
        int flags = 0;
#  if defined(MSG_NOSIGNAL)
        flags |= MSG_NOSIGNAL;
#  endif
#  if defined(MSG_DONTWAIT)
        flags |= MSG_DONTWAIT;
#  endif
        ssize_t n = send(s, buf + sent, rem, flags);
        if (n > 0) {
            sent += (size_t)n;
            continue;
        }
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                if (fci_now_ns() >= deadline_ns) {
                    rc = FCI_NET_IO_TIMEOUT;
                    break;
                }
                continue;
            }
        }
        rc = FCI_NET_IO_ERROR;
        break;
#endif
    }
    if (toggled_nonblock) {
        (void)fci_sock_set_nonblock(s, false);
    }
    return rc;
}

bool fci_sock_connect_timed(fci_sock_t s, const struct sockaddr *addr,
                            size_t addr_len, uint32_t timeout_ms) {
    if (timeout_ms == 0U) timeout_ms = (uint32_t)FCI_NET_DEFAULT_TIMEOUT_MS;
    if (!fci_sock_set_nonblock(s, true)) {
        return false;
    }
    int cr = connect(s, addr, FCI_SOCKLEN_CAST(addr_len));
    if (cr == 0) {
        return fci_sock_set_nonblock(s, false);
    }
#if defined(FCI_OS_WINDOWS)
    int werr = WSAGetLastError();
    if (werr != WSAEWOULDBLOCK && werr != WSAEINPROGRESS && werr != WSAEINVAL) {
        return false;
    }
    uint64_t deadline_ns = fci_now_ns() + (uint64_t)timeout_ms * 1000000ULL;
    for (;;) {
        uint64_t now = fci_now_ns();
        if (now >= deadline_ns) return false;
        uint64_t rem_ms = (deadline_ns - now + 999999ULL) / 1000000ULL;
        fd_set wfds, efds;
        FD_ZERO(&wfds);
        FD_ZERO(&efds);
        FD_SET(s, &wfds);
        FD_SET(s, &efds);
        struct timeval tv;
        tv.tv_sec  = (long)(rem_ms / 1000ULL);
        tv.tv_usec = (long)((rem_ms % 1000ULL) * 1000ULL);
        int sr = select(0, NULL, &wfds, &efds, &tv);
        if (sr <= 0) return false;
        int so_err = 0;
        int so_len = (int)sizeof(so_err);
        if (getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&so_err, &so_len) != 0 ||
            so_err != 0) {
            return false;
        }
        if (FD_ISSET(s, &efds) && !FD_ISSET(s, &wfds)) {
            return false;
        }
        return fci_sock_set_nonblock(s, false);
    }
#else
    if (errno != EINPROGRESS) {
        return false;
    }
    uint64_t deadline_ns = fci_now_ns() + (uint64_t)timeout_ms * 1000000ULL;
    for (;;) {
        uint64_t now = fci_now_ns();
        if (now >= deadline_ns) return false;
        uint64_t rem_ms = (deadline_ns - now + 999999ULL) / 1000000ULL;
        int poll_ms = (rem_ms > (uint64_t)INT_MAX) ? INT_MAX : (int)rem_ms;
        struct pollfd pfd;
        pfd.fd      = s;
        pfd.events  = POLLOUT;
        pfd.revents = 0;
        int pr = poll(&pfd, 1, poll_ms);
        if (pr < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (pr == 0) return false;
        int       so_err = 0;
        socklen_t so_len = (socklen_t)sizeof(so_err);
        if (getsockopt(s, SOL_SOCKET, SO_ERROR, &so_err, &so_len) != 0 ||
            so_err != 0) {
            return false;
        }
        return fci_sock_set_nonblock(s, false);
    }
#endif
}

fci_sock_t fci_sock_connect_addr(int family, int socktype, int protocol,
                                 const struct sockaddr *addr, size_t addrlen,
                                 uint32_t timeout_ms) {
    uint32_t eff_to = (timeout_ms > 0U) ? timeout_ms : (uint32_t)FCI_NET_DEFAULT_TIMEOUT_MS;
    fci_sock_t cand = socket(family, socktype, protocol);
    if (cand == FCI_INVALID_SOCK) return FCI_INVALID_SOCK;
    fci_sock_set_timeouts(cand, eff_to);
    fci_sock_set_nodelay(cand);
    if (fci_sock_connect_timed(cand, addr, addrlen, eff_to)) {
        return cand;
    }
    fci_sock_close(cand);
    return FCI_INVALID_SOCK;
}

fci_sock_t fci_sock_connect_host_ex(const char *host, const char *port, uint32_t timeout_ms,
                                    struct sockaddr_storage *addr_out, size_t *addrlen_out,
                                    int *family_out, int *socktype_out, int *protocol_out) {
    fci_net_init_once();
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *res = NULL;
    if (getaddrinfo(host, port, &hints, &res) != 0 || res == NULL) {
        return FCI_INVALID_SOCK;
    }

    uint32_t   eff_to            = (timeout_ms > 0U) ? timeout_ms : (uint32_t)FCI_NET_DEFAULT_TIMEOUT_MS;
    uint64_t   total_deadline_ns = fci_now_ns() + (uint64_t)eff_to * 1000000ULL;
    fci_sock_t s                 = FCI_INVALID_SOCK;
    for (struct addrinfo *ai = res; ai != NULL; ai = ai->ai_next) {
        uint64_t now = fci_now_ns();
        if (now >= total_deadline_ns) break;
        uint64_t rem_ms  = (total_deadline_ns - now + 999999ULL) / 1000000ULL;
        uint32_t step_ms = (rem_ms > (uint64_t)eff_to) ? eff_to : (uint32_t)rem_ms;
        if (step_ms == 0U) step_ms = 1U;
        fci_sock_t cand = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (cand == FCI_INVALID_SOCK) continue;
        fci_sock_set_timeouts(cand, eff_to);
        fci_sock_set_nodelay(cand);
        if (fci_sock_connect_timed(cand, ai->ai_addr, (size_t)ai->ai_addrlen, step_ms)) {
            s = cand;
            if (addr_out != NULL && addrlen_out != NULL &&
                (size_t)ai->ai_addrlen <= sizeof(*addr_out)) {
                memset(addr_out, 0, sizeof(*addr_out));
                memcpy(addr_out, ai->ai_addr, (size_t)ai->ai_addrlen);
                *addrlen_out = (size_t)ai->ai_addrlen;
                if (family_out != NULL)   *family_out   = ai->ai_family;
                if (socktype_out != NULL) *socktype_out = ai->ai_socktype;
                if (protocol_out != NULL) *protocol_out = ai->ai_protocol;
            }
            break;
        }
        fci_sock_close(cand);
    }
    freeaddrinfo(res);
    return s;
}

fci_sock_t fci_sock_connect_host(const char *host, const char *port, uint32_t timeout_ms) {
    return fci_sock_connect_host_ex(host, port, timeout_ms, NULL, NULL, NULL, NULL, NULL);
}
