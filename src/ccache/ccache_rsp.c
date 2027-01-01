/* FastCi - Bounded @file.rsp response-file expansion (C/C++/MSVC/rustc).
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "ccache_internal.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/* ---- Bounded @file.rsp response-file expansion (C/C++/MSVC/rustc) ---- */

enum {
    RSP_MAX_DEPTH     = 4U,
    RSP_MAX_ARGS      = 4096U,
    RSP_MAX_FILE_SIZE = 2U * 1024U * 1024U
};



void rsp_vec_free(rsp_vec_t *v) {
    if (v == NULL) return;
    for (size_t i = 0; i < v->count; ++i) {
        free(v->items[i]);
    }
    free(v->items);
    v->items = NULL;
    v->count = 0;
    v->cap   = 0;
}

static bool rsp_vec_push(rsp_vec_t *v, const char *s, size_t len) {
    if (v->count >= RSP_MAX_ARGS) return false;
    if (v->count == v->cap) {
        size_t ncap = (v->cap == 0) ? 64U : (v->cap * 2U);
        if (ncap > RSP_MAX_ARGS) ncap = RSP_MAX_ARGS;
        char **ni = (char **)realloc(v->items, ncap * sizeof(char *));
        if (ni == NULL) return false;
        v->items = ni;
        v->cap   = ncap;
    }
    char *dup = (char *)malloc(len + 1U);
    if (dup == NULL) return false;
    if (len > 0) memcpy(dup, s, len);
    dup[len] = '\0';
    v->items[v->count++] = dup;
    return true;
}

static bool rsp_expand_file(const char *path, rsp_vec_t *out, uint32_t depth);

static bool rsp_expand_token(const char *tok, size_t len, rsp_vec_t *out, uint32_t depth) {
    if (len > 1U && tok[0] == '@') {
        if (depth >= RSP_MAX_DEPTH) return false;
        char fpath[FCI_MAX_PATH];
        if (len - 1U >= sizeof(fpath)) return false;
        memcpy(fpath, tok + 1U, len - 1U);
        fpath[len - 1U] = '\0';
        return rsp_expand_file(fpath, out, depth + 1U);
    }
    return rsp_vec_push(out, tok, len);
}

static bool rsp_expand_file(const char *path, rsp_vec_t *out, uint32_t depth) {
    const char *ws_only = fci_getenv("FASTCI_RSP_WORKSPACE_ONLY");
    if (ws_only != NULL && (strcmp(ws_only, "1") == 0 || strcmp(ws_only, "true") == 0)) {
        if (!fci_path_is_safe_rel(path)) {
            return false;
        }
    }
    uint8_t *data = NULL;
    size_t   len  = 0;
    if (fci_read_file(path, RSP_MAX_FILE_SIZE, &data, &len, NULL) != FCI_OK || data == NULL) {
        free(data);
        return false;
    }

    /* Bail safely on UTF-16 BOM response files so MSVC executes directly without misparsing */
    if (len >= 2U && ((data[0] == 0xFFU && data[1] == 0xFEU) ||
                      (data[0] == 0xFEU && data[1] == 0xFFU))) {
        free(data);
        return false;
    }

    size_t pos = 0;
    if (len >= 3U && data[0] == 0xEFU && data[1] == 0xBBU && data[2] == 0xBFU) {
        pos = 3U; /* Skip UTF-8 BOM */
    }

    char *tok = (char *)malloc(len + 1U);
    if (tok == NULL) {
        free(data);
        return false;
    }

    bool ok = true;
    while (pos < len && ok) {
        while (pos < len && isspace((unsigned char)data[pos])) pos++;
        if (pos >= len) break;

        size_t tlen      = 0;
        char   quote     = '\0';
        bool   had_quote = false;
        while (pos < len) {
            unsigned char c = data[pos];
            if (c == '\0') {
                ok = false; /* NUL byte indicates binary/UTF-16 */
                break;
            }
            if (quote != '\0') {
                if ((char)c == quote) {
                    quote = '\0';
                    pos++;
                } else if (quote == '"' && c == '\\') {
                    /* Count consecutive backslashes; only halve them when immediately
                     * followed by '"' so Windows paths/UNCs like "\\server\share" stay intact. */
                    size_t bs = 0U;
                    while (pos + bs < len && data[pos + bs] == '\\') bs++;
                    if (pos + bs < len && data[pos + bs] == '"') {
                        for (size_t k = 0U; k < bs / 2U; ++k) tok[tlen++] = '\\';
                        if ((bs & 1U) != 0U) {
                            tok[tlen++] = '"';
                            pos += bs + 1U;
                        } else {
                            pos += bs; /* next iteration closes the double quote */
                        }
                    } else {
                        for (size_t k = 0U; k < bs; ++k) tok[tlen++] = '\\';
                        pos += bs;
                    }
                } else {
                    tok[tlen++] = (char)c;
                    pos++;
                }
            } else {
                if (isspace(c)) break;
                if (c == '"' || c == '\'') {
                    quote     = (char)c;
                    had_quote = true;
                    pos++;
#if !defined(FCI_OS_WINDOWS)
                } else if (c == '\\' && pos + 1U < len) {
                    if (data[pos + 1U] == '\0') {
                        ok = false;
                        break;
                    }
                    tok[tlen++] = (char)data[pos + 1U];
                    pos += 2U;
#else
                } else if (c == '\\' && pos + 1U < len && data[pos + 1U] == '"') {
                    tok[tlen++] = '"';
                    pos += 2U;
#endif
                } else {
                    tok[tlen++] = (char)c;
                    pos++;
                }
            }
        }
        if (!ok || quote != '\0') {
            ok = false;
            break;
        }
        if ((tlen > 0U || had_quote) && !rsp_expand_token(tok, tlen, out, depth)) {
            ok = false;
            break;
        }
    }

    free(tok);
    free(data);
    return ok;
}

bool has_rsp_arg(const char *const *argv, size_t argc) {
    for (size_t i = 1U; i < argc; ++i) {
        if (argv[i] != NULL && argv[i][0] == '@' && argv[i][1] != '\0') {
            return true;
        }
    }
    return false;
}

bool expand_rsp_argv(const char *const *in_argv, size_t in_argc, rsp_vec_t *out) {
    memset(out, 0, sizeof(*out));
    if (in_argc == 0) return false;
    if (!rsp_vec_push(out, in_argv[0], strlen(in_argv[0]))) {
        rsp_vec_free(out);
        return false;
    }
    for (size_t i = 1U; i < in_argc; ++i) {
        if (in_argv[i] == NULL ||
            !rsp_expand_token(in_argv[i], strlen(in_argv[i]), out, 0U)) {
            rsp_vec_free(out);
            return false;
        }
    }
    return true;
}
