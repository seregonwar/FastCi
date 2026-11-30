/* FastCi - Error codes and structured error context.
 * Copyright (c) 2026 Seregon. SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#ifndef FCI_ERR_H
#define FCI_ERR_H

#include "fastci/types.h"
#include <stdarg.h>
#include <stdio.h>

typedef enum {
    FCI_OK              =   0,
    FCI_ERR_NOMEM       =  -1,
    FCI_ERR_IO          =  -2,
    FCI_ERR_INVAL       =  -3,
    FCI_ERR_PARSE       =  -4,
    FCI_ERR_CYCLE       =  -5,
    FCI_ERR_NOTFOUND    =  -6,
    FCI_ERR_UNSAFE_PATH =  -7,
    FCI_ERR_UNSAFE      =  -7,
    FCI_ERR_LIMIT       =  -8,
    FCI_ERR_TIMEOUT     =  -9,
    FCI_ERR_SPAWN       = -10,
    FCI_ERR_JOB_FAILED  = -11,
    FCI_ERR_ARCHIVE     = -12,
    FCI_ERR_OVERFLOW    = -13,
    FCI_ERR_CORRUPT     = -14,
    FCI_ERR_UNSUP       = -15
} fci_status_t;

typedef struct {
    fci_status_t code;
    char         msg[512];
} fci_err_t;

static inline void fci_err_clear(fci_err_t *err) {
    if (err != NULL) {
        err->code = FCI_OK;
        err->msg[0] = '\0';
    }
}

static inline const char *fci_status_str(fci_status_t st) {
    switch (st) {
        case FCI_OK:              return "ok";
        case FCI_ERR_NOMEM:       return "out of memory";
        case FCI_ERR_IO:          return "I/O error";
        case FCI_ERR_INVAL:       return "invalid argument";
        case FCI_ERR_PARSE:       return "parse error";
        case FCI_ERR_CYCLE:       return "dependency cycle";
        case FCI_ERR_NOTFOUND:    return "not found";
        case FCI_ERR_UNSAFE_PATH: return "unsafe path rejected";
        case FCI_ERR_LIMIT:       return "resource limit exceeded";
        case FCI_ERR_TIMEOUT:     return "timeout exceeded";
        case FCI_ERR_SPAWN:       return "process spawn failed";
        case FCI_ERR_JOB_FAILED:  return "job failed";
        case FCI_ERR_ARCHIVE:     return "archive error";
        case FCI_ERR_OVERFLOW:    return "integer overflow";
        case FCI_ERR_CORRUPT:     return "data corruption detected";
        case FCI_ERR_UNSUP:       return "unsupported operation";
        default:                  return "unknown error";
    }
}

FCI_PRINTF(3, 4)
static inline fci_status_t fci_err_set(fci_err_t *err, fci_status_t code, const char *fmt, ...) {
    if (err != NULL) {
        err->code = code;
        if (fmt != NULL) {
            va_list ap;
            va_start(ap, fmt);
            (void)vsnprintf(err->msg, sizeof(err->msg), fmt, ap);
            va_end(ap);
        } else {
            (void)snprintf(err->msg, sizeof(err->msg), "%s", fci_status_str(code));
        }
    }
    return code;
}

#endif /* FCI_ERR_H */
