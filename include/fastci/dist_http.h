/* FastCi - Distributed compilation HTTP transport (client + bounded server).
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 *
 * Phase 1 deliberately supports plain HTTP on a trusted LAN. Every request is
 * bounded (header/body/response), connections are short-lived, and the server
 * rejects malformed framing instead of guessing. HTTPS is provided by a
 * reverse proxy in front of the scheduler.
 */
#ifndef FCI_DIST_HTTP_H
#define FCI_DIST_HTTP_H

#include "fastci/err.h"
#include "fastci/types.h"

#define FCI_DIST_HTTP_METHOD_CAP 16U
#define FCI_DIST_HTTP_PATH_CAP   256U
#define FCI_DIST_HTTP_QUERY_CAP  256U
#define FCI_DIST_HTTP_AUTH_CAP   300U
#define FCI_DIST_HTTP_HEAD_CAP   32768U
#define FCI_DIST_HTTP_BODY_CAP   (1024U * 1024U)
#define FCI_DIST_HTTP_RESP_CAP   (1024U * 1024U)

typedef struct {
    char    method[FCI_DIST_HTTP_METHOD_CAP];
    char    path[FCI_DIST_HTTP_PATH_CAP];
    char    query[FCI_DIST_HTTP_QUERY_CAP];
    char    authorization[FCI_DIST_HTTP_AUTH_CAP];
    int64_t content_length; /* -1 when no Content-Length header */
} fci_dist_http_head_t;

/* Strict parser for one complete header block (must end with CRLFCRLF).
 * Rejects bare CR/LF, obs-fold, duplicate Content-Length/Authorization,
 * Transfer-Encoding, non-token header names and control bytes. HTTP/1.1
 * requests must carry a Host header. The parser never reads outside [data,
 * data+len). Exposed for unit tests and the fuzz harness. */
bool fci_dist_http_parse_head(const uint8_t *data, size_t len,
                              fci_dist_http_head_t *out);

typedef struct {
    const char *method;
    const char *path;
    const char *query;
    const char *body;
    size_t      body_len;
    const char *authorization; /* full header value, empty when absent */
} fci_dist_http_req_t;

typedef struct {
    int         status;       /* 0 means 200 */
    const char *allow;        /* optional Allow header for 405 */
    const char *content_type; /* optional Content-Type, NULL = application/json */
    char       *body;         /* malloc'ed by the handler, freed by the server */
    size_t      body_len;
} fci_dist_http_resp_t;

typedef void (*fci_dist_http_handler_fn)(const fci_dist_http_req_t *req,
                                         fci_dist_http_resp_t *resp, void *user);

/* Thread-safe control block: lets a test/deployment stop a blocking serve()
 * call and observe readiness/port without volatile flags or data races. */
typedef struct fci_dist_http_ctl fci_dist_http_ctl_t;

fci_dist_http_ctl_t *fci_dist_http_ctl_create(void);
void                 fci_dist_http_ctl_destroy(fci_dist_http_ctl_t *ctl);
void                 fci_dist_http_ctl_stop(fci_dist_http_ctl_t *ctl);
bool                 fci_dist_http_ctl_stopping(fci_dist_http_ctl_t *ctl);
bool                 fci_dist_http_ctl_ready(fci_dist_http_ctl_t *ctl);
uint16_t             fci_dist_http_ctl_port(fci_dist_http_ctl_t *ctl);

typedef struct {
    const char *bind_host;    /* default "127.0.0.1" */
    uint16_t    port;         /* 0 = ephemeral */
    size_t      max_body_bytes; /* 0 = FCI_DIST_HTTP_BODY_CAP */
    uint32_t    workers;      /* 0 = 4, capped at 32 */
    uint64_t    max_requests; /* 0 = unlimited (ctl still stops it) */
    fci_dist_http_ctl_t *ctl; /* optional stop/readiness block */
    bool        quiet;
} fci_dist_http_opts_t;

/* Blocking HTTP server. The handler must return a malloc'ed body or NULL.
 * Responses are always `Connection: close`; each connection serves exactly one
 * request, which keeps framing state (and its attack surface) tiny. */
fci_status_t fci_dist_http_serve(const fci_dist_http_opts_t *opts,
                                 fci_dist_http_handler_fn handler, void *user,
                                 fci_err_t *err);

typedef struct {
    char     host[256];
    char     port[16];
    char     token[FCI_DIST_HTTP_AUTH_CAP];
    uint32_t timeout_ms;
} fci_dist_http_client_t;

/* Parse http://host[:port] (IPv6 in brackets). A path/prefix is rejected in
 * phase 1 so request paths cannot be smuggled or doubled. */
fci_status_t fci_dist_http_client_init(fci_dist_http_client_t *client,
                                       const char *url, const char *token,
                                       uint32_t timeout_ms, fci_err_t *err);

/* Perform one request. Returns FCI_OK when a complete response was received
 * (including 4xx/5xx, reported through *status_out); protocol/network errors
 * return a non-OK status. On success *body_out is malloc'ed (NUL terminated)
 * and must be freed with free(); it is NULL when the body is empty. */
fci_status_t fci_dist_http_client_call(const fci_dist_http_client_t *client,
                                       const char *method, const char *path,
                                       const char *body, size_t body_len,
                                       int *status_out, char **body_out,
                                       size_t *body_len_out, fci_err_t *err);

#endif /* FCI_DIST_HTTP_H */
