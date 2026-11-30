/* FastCi - ASM-accelerated C/C++ #include dependency scanner.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/dep_scan.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FCI_DEP_MAX_FILES  16384U
#define FCI_DEP_MAX_FILE_SZ (16U * 1024U * 1024U)

typedef struct {
    char        *path;
    uint64_t     path_hash;
    fci_digest_t digest;
} dep_node_t;

typedef struct {
    dep_node_t *slots; /* open-addressed hash table */
    size_t      cap;   /* power of 2 */
    size_t      count;
} dep_set_t;

static bool dep_set_init(dep_set_t *s, size_t init_cap) {
    size_t cap = 64U;
    while (cap < init_cap) {
        cap <<= 1U;
    }
    s->slots = (dep_node_t *)calloc(cap, sizeof(dep_node_t));
    if (s->slots == NULL) {
        return false;
    }
    s->cap   = cap;
    s->count = 0;
    return true;
}

static void dep_set_free(dep_set_t *s) {
    if (s == NULL) {
        return;
    }
    for (size_t i = 0; i < s->cap; ++i) {
        free(s->slots[i].path);
    }
    free(s->slots);
    s->slots = NULL;
    s->cap   = 0;
    s->count = 0;
}

static bool dep_set_grow(dep_set_t *s) {
    size_t      ncap   = s->cap * 2U;
    dep_node_t *nslots = (dep_node_t *)calloc(ncap, sizeof(dep_node_t));
    if (nslots == NULL) {
        return false;
    }
    size_t mask = ncap - 1U;
    for (size_t i = 0; i < s->cap; ++i) {
        if (s->slots[i].path != NULL) {
            size_t idx = (size_t)(s->slots[i].path_hash & mask);
            while (nslots[idx].path != NULL) {
                idx = (idx + 1U) & mask;
            }
            nslots[idx] = s->slots[i];
        }
    }
    free(s->slots);
    s->slots = nslots;
    s->cap   = ncap;
    return true;
}

static bool dep_set_contains(const dep_set_t *s, const char *path, uint64_t h) {
    size_t mask = s->cap - 1U;
    size_t idx  = (size_t)(h & mask);
    while (s->slots[idx].path != NULL) {
        if (s->slots[idx].path_hash == h && strcmp(s->slots[idx].path, path) == 0) {
            return true;
        }
        idx = (idx + 1U) & mask;
    }
    return false;
}

static bool dep_set_insert(dep_set_t *s, const char *path, uint64_t h, const fci_digest_t *d) {
    if ((s->count + 1U) * 10U >= s->cap * 7U) {
        if (!dep_set_grow(s)) {
            return false;
        }
    }
    size_t mask = s->cap - 1U;
    size_t idx  = (size_t)(h & mask);
    while (s->slots[idx].path != NULL) {
        if (s->slots[idx].path_hash == h && strcmp(s->slots[idx].path, path) == 0) {
            return true;
        }
        idx = (idx + 1U) & mask;
    }
    size_t plen = strlen(path);
    char  *copy = (char *)malloc(plen + 1U);
    if (copy == NULL) {
        return false;
    }
    memcpy(copy, path, plen + 1U);
    s->slots[idx].path      = copy;
    s->slots[idx].path_hash = h;
    s->slots[idx].digest    = *d;
    s->count++;
    return true;
}

/* Normalize path slashes to '/' and collapse redundant '/./' and 'a/../' */
static void normalize_path(const char *in, char *out, size_t out_cap) {
    if (out_cap == 0) {
        return;
    }
    size_t ilen = strlen(in);
    char  *tmp  = (char *)malloc(ilen + 1U);
    if (tmp == NULL) {
        out[0] = '\0';
        return;
    }
    for (size_t i = 0; i < ilen; ++i) {
        tmp[i] = (in[i] == '\\') ? '/' : in[i];
    }
    tmp[ilen] = '\0';

    /* Simple component stack */
    const char *parts[256];
    size_t      plens[256];
    size_t      nparts   = 0;
    bool        absolute = (tmp[0] == '/');
    bool        has_drive = (ilen >= 2U && tmp[1] == ':');
    size_t      pos = 0;

    if (has_drive) {
        pos = 2U;
        if (tmp[pos] == '/') {
            pos++;
        }
    } else if (absolute) {
        pos = 1U;
    }

    while (pos < ilen) {
        while (pos < ilen && tmp[pos] == '/') {
            pos++;
        }
        if (pos >= ilen) {
            break;
        }
        size_t start = pos;
        while (pos < ilen && tmp[pos] != '/') {
            pos++;
        }
        size_t len = pos - start;
        if (len == 1U && tmp[start] == '.') {
            continue;
        }
        if (len == 2U && tmp[start] == '.' && tmp[start + 1U] == '.') {
            if (nparts > 0 && !(plens[nparts - 1U] == 2U &&
                                parts[nparts - 1U][0] == '.' &&
                                parts[nparts - 1U][1] == '.')) {
                nparts--;
            } else if (!absolute && !has_drive && nparts < 256U) {
                parts[nparts] = tmp + start;
                plens[nparts] = len;
                nparts++;
            }
            continue;
        }
        if (nparts < 256U) {
            parts[nparts] = tmp + start;
            plens[nparts] = len;
            nparts++;
        }
    }

    size_t w = 0;
    if (has_drive && w + 3U < out_cap) {
        out[w++] = tmp[0];
        out[w++] = ':';
        out[w++] = '/';
    } else if (absolute && w + 1U < out_cap) {
        out[w++] = '/';
    }

    for (size_t i = 0; i < nparts; ++i) {
        if (i > 0 && w + 1U < out_cap) {
            out[w++] = '/';
        }
        if (w + plens[i] < out_cap) {
            memcpy(out + w, parts[i], plens[i]);
            w += plens[i];
        }
    }
    out[w] = '\0';
    free(tmp);
}

static void dir_of_path(const char *path, char *out, size_t out_cap) {
    const char *sl = strrchr(path, '/');
    if (sl == NULL) {
        (void)snprintf(out, out_cap, ".");
        return;
    }
    size_t len = (size_t)(sl - path);
    if (len == 0) {
        (void)snprintf(out, out_cap, "/");
        return;
    }
    if (len >= out_cap) {
        len = out_cap - 1U;
    }
    memcpy(out, path, len);
    out[len] = '\0';
}

typedef struct {
    char  **items;
    size_t  head;
    size_t  tail;
    size_t  cap;
} path_queue_t;

static bool pq_push(path_queue_t *q, const char *p) {
    if (q->tail == q->cap) {
        size_t ncap = (q->cap == 0) ? 64U : (q->cap * 2U);
        char **ni   = (char **)realloc(q->items, ncap * sizeof(char *));
        if (ni == NULL) {
            return false;
        }
        q->items = ni;
        q->cap   = ncap;
    }
    size_t len = strlen(p);
    char  *cp  = (char *)malloc(len + 1U);
    if (cp == NULL) {
        return false;
    }
    memcpy(cp, p, len + 1U);
    q->items[q->tail++] = cp;
    return true;
}

static void pq_free(path_queue_t *q) {
    for (size_t i = q->head; i < q->tail; ++i) {
        free(q->items[i]);
    }
    free(q->items);
    memset(q, 0, sizeof(*q));
}

static bool resolve_include(const char *current_file, const char *inc_name, bool quoted,
                            const char *workspace_root,
                            const char *const *include_dirs, size_t include_dir_count,
                            char *resolved_out, size_t out_cap) {
    char cand[FCI_MAX_PATH];
    char norm[FCI_MAX_PATH];

    /* 1. For #include "...", search directory of current file first */
    if (quoted) {
        char cur_dir[FCI_MAX_PATH];
        dir_of_path(current_file, cur_dir, sizeof(cur_dir));
        if (fci_path_join(cand, sizeof(cand), cur_dir, inc_name) == FCI_OK) {
            normalize_path(cand, norm, sizeof(norm));
            if (fci_file_exists(norm) && !fci_is_dir(norm)) {
                (void)snprintf(resolved_out, out_cap, "%s", norm);
                return true;
            }
        }
    }

    /* 2. Search explicit include_dirs */
    for (size_t i = 0; i < include_dir_count; ++i) {
        const char *idir = include_dirs[i];
        char base_dir[FCI_MAX_PATH];
        if (idir == NULL || idir[0] == '\0') {
            continue;
        }
        /* Support both relative (under workspace_root) and absolute include dirs */
        if (idir[0] == '/' || (idir[0] != '\0' && idir[1] == ':')) {
            (void)snprintf(base_dir, sizeof(base_dir), "%s", idir);
        } else if (workspace_root != NULL && workspace_root[0] != '\0') {
            if (fci_path_join(base_dir, sizeof(base_dir), workspace_root, idir) != FCI_OK) {
                continue;
            }
        } else {
            (void)snprintf(base_dir, sizeof(base_dir), "%s", idir);
        }

        if (fci_path_join(cand, sizeof(cand), base_dir, inc_name) == FCI_OK) {
            normalize_path(cand, norm, sizeof(norm));
            if (fci_file_exists(norm) && !fci_is_dir(norm)) {
                (void)snprintf(resolved_out, out_cap, "%s", norm);
                return true;
            }
        }
    }

    /* 3. For quoted includes, also check workspace root as fallback */
    if (quoted && workspace_root != NULL && workspace_root[0] != '\0') {
        if (fci_path_join(cand, sizeof(cand), workspace_root, inc_name) == FCI_OK) {
            normalize_path(cand, norm, sizeof(norm));
            if (fci_file_exists(norm) && !fci_is_dir(norm)) {
                (void)snprintf(resolved_out, out_cap, "%s", norm);
                return true;
            }
        }
    }

    return false;
}

/* Scan a C/C++ source buffer using SIMD/SWAR fci_find_byte() to jump between lines,
 * tracking block comments and extracting every #include "..." and #include <...>. */
static void scan_includes_in_buffer(const uint8_t *buf, size_t len,
                                    const char *current_file,
                                    const char *workspace_root,
                                    const char *const *include_dirs, size_t include_dir_count,
                                    path_queue_t *queue,
                                    size_t *unresolved_sys) {
    bool   in_block_comment = false;
    size_t pos              = 0;

    while (pos < len) {
        size_t nl_off = fci_find_byte(buf + pos, len - pos, '\n');
        size_t line_end = pos + nl_off;
        size_t line_len = nl_off;
        const uint8_t *line = buf + pos;

        /* Trim trailing '\r' */
        if (line_len > 0 && line[line_len - 1U] == '\r') {
            line_len--;
        }

        if (!in_block_comment) {
            /* Skip leading whitespace */
            size_t k = 0;
            while (k < line_len && (line[k] == ' ' || line[k] == '\t')) {
                k++;
            }
            if (k < line_len && line[k] == '#') {
                k++;
                while (k < line_len && (line[k] == ' ' || line[k] == '\t')) {
                    k++;
                }
                if (k + 7U <= line_len && memcmp(line + k, "include", 7U) == 0) {
                    k += 7U;
                    /* Also allow include_next? Skip whitespace after include */
                    if (k < line_len && (line[k] == ' ' || line[k] == '\t' ||
                                         line[k] == '"' || line[k] == '<')) {
                        while (k < line_len && (line[k] == ' ' || line[k] == '\t')) {
                            k++;
                        }
                        if (k < line_len && (line[k] == '"' || line[k] == '<')) {
                            bool    quoted = (line[k] == '"');
                            uint8_t closer = quoted ? (uint8_t)'"' : (uint8_t)'>';
                            k++;
                            size_t close_off = fci_find_byte(line + k, line_len - k, closer);
                            if (close_off > 0 && close_off < (line_len - k) && close_off < 512U) {
                                char inc_name[512];
                                memcpy(inc_name, line + k, close_off);
                                inc_name[close_off] = '\0';

                                char resolved[FCI_MAX_PATH];
                                if (resolve_include(current_file, inc_name, quoted,
                                                    workspace_root, include_dirs, include_dir_count,
                                                    resolved, sizeof(resolved))) {
                                    (void)pq_push(queue, resolved);
                                } else if (!quoted) {
                                    (*unresolved_sys)++;
                                }
                            }
                        }
                    }
                }
            }
        }

        /* Update block comment state across this line (fast scan using fci_find_byte) */
        size_t c = 0;
        while (c < line_len) {
            if (in_block_comment) {
                size_t star = fci_find_byte(line + c, line_len - c, '*');
                if (star >= line_len - c) {
                    break;
                }
                c += star;
                if (c + 1U < line_len && line[c + 1U] == '/') {
                    in_block_comment = false;
                    c += 2U;
                } else {
                    c++;
                }
            } else {
                size_t slash = fci_find_byte(line + c, line_len - c, '/');
                if (slash >= line_len - c) {
                    break;
                }
                c += slash;
                if (c + 1U < line_len && line[c + 1U] == '/') {
                    break; /* rest of line is single-line comment */
                }
                if (c + 1U < line_len && line[c + 1U] == '*') {
                    in_block_comment = true;
                    c += 2U;
                } else {
                    c++;
                }
            }
        }

        pos = (line_end < len) ? (line_end + 1U) : len;
    }
}

static int cmp_dep_node_ptr(const void *a, const void *b) {
    const dep_node_t *const *pa = (const dep_node_t *const *)a;
    const dep_node_t *const *pb = (const dep_node_t *const *)b;
    return strcmp((*pa)->path, (*pb)->path);
}

fci_status_t fci_dep_scan_c(const char *workspace_root,
                            const char *const *entry_files, size_t entry_count,
                            const char *const *include_dirs, size_t include_dir_count,
                            bool record_paths,
                            fci_dep_scan_result_t *out,
                            fci_err_t *err) {
    if (out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "null out in fci_dep_scan_c");
    }
    memset(out, 0, sizeof(*out));

    dep_set_t seen;
    if (!dep_set_init(&seen, 128U)) {
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM initializing dep_scan hash set");
    }

    path_queue_t q;
    memset(&q, 0, sizeof(q));

    for (size_t i = 0; i < entry_count; ++i) {
        if (entry_files[i] == NULL || entry_files[i][0] == '\0') {
            continue;
        }
        char full[FCI_MAX_PATH];
        char norm[FCI_MAX_PATH];
        if (entry_files[i][0] == '/' ||
            (entry_files[i][0] != '\0' && entry_files[i][1] == ':')) {
            (void)snprintf(full, sizeof(full), "%s", entry_files[i]);
        } else if (workspace_root != NULL && workspace_root[0] != '\0') {
            if (fci_path_join(full, sizeof(full), workspace_root, entry_files[i]) != FCI_OK) {
                continue;
            }
        } else {
            (void)snprintf(full, sizeof(full), "%s", entry_files[i]);
        }
        normalize_path(full, norm, sizeof(norm));
        if (!pq_push(&q, norm)) {
            pq_free(&q);
            dep_set_free(&seen);
            return fci_err_set(err, FCI_ERR_NOMEM, "OOM queuing entry file");
        }
    }

    while (q.head < q.tail) {
        char *path = q.items[q.head++];
        uint64_t ph = fci_mix64(path, strlen(path), 0x9E3779B97F4A7C15ULL);
        if (dep_set_contains(&seen, path, ph)) {
            free(path);
            continue;
        }
        if (seen.count >= FCI_DEP_MAX_FILES) {
            free(path);
            pq_free(&q);
            dep_set_free(&seen);
            return fci_err_set(err, FCI_ERR_LIMIT, "dep_scan exceeded %u files",
                               (unsigned)FCI_DEP_MAX_FILES);
        }

        uint8_t *data = NULL;
        size_t   len  = 0;
        fci_status_t st = fci_read_file(path, FCI_DEP_MAX_FILE_SZ, &data, &len, err);
        if (st != FCI_OK) {
            free(path);
            pq_free(&q);
            dep_set_free(&seen);
            return st;
        }

        fci_digest_t fdig;
        fci_blake3(data, len, &fdig);

        if (!dep_set_insert(&seen, path, ph, &fdig)) {
            free(data);
            free(path);
            pq_free(&q);
            dep_set_free(&seen);
            return fci_err_set(err, FCI_ERR_NOMEM, "OOM inserting dep_scan node");
        }

        out->files_scanned++;
        out->bytes_scanned += (uint64_t)len;

        scan_includes_in_buffer(data, len, path, workspace_root,
                                include_dirs, include_dir_count,
                                &q, &out->unresolved_system_includes);

        free(data);
        free(path);
    }
    pq_free(&q);

    /* Sort all discovered nodes for a 100% deterministic combined digest */
    dep_node_t **sorted = NULL;
    if (seen.count > 0) {
        sorted = (dep_node_t **)malloc(seen.count * sizeof(dep_node_t *));
        if (sorted == NULL) {
            dep_set_free(&seen);
            return fci_err_set(err, FCI_ERR_NOMEM, "OOM sorting dep_scan results");
        }
        size_t k = 0;
        for (size_t i = 0; i < seen.cap; ++i) {
            if (seen.slots[i].path != NULL) {
                sorted[k++] = &seen.slots[i];
            }
        }
        qsort(sorted, seen.count, sizeof(dep_node_t *), cmp_dep_node_ptr);
    }

    /* Strip workspace_root prefix when hashing paths so caches relocate cleanly across checkouts */
    char norm_ws[FCI_MAX_PATH];
    size_t norm_ws_len = 0;
    if (workspace_root != NULL && workspace_root[0] != '\0') {
        normalize_path(workspace_root, norm_ws, sizeof(norm_ws));
        norm_ws_len = strlen(norm_ws);
    } else {
        norm_ws[0] = '\0';
    }

    fci_blake3_t hasher;
    fci_blake3_init(&hasher);
    static const char k_tag[] = "fastci-cdeps-v1\0";
    fci_blake3_update(&hasher, k_tag, sizeof(k_tag));

    for (size_t i = 0; i < seen.count; ++i) {
        const char *p = sorted[i]->path;
        if (norm_ws_len > 0 && strncmp(p, norm_ws, norm_ws_len) == 0 && p[norm_ws_len] == '/') {
            p += norm_ws_len + 1U;
        }
        uint64_t plen = (uint64_t)strlen(p);
        uint8_t  len_le[8];
        fci_store_le64(len_le, plen);
        fci_blake3_update(&hasher, len_le, 8U);
        fci_blake3_update(&hasher, p, (size_t)plen);
        fci_blake3_update(&hasher, sorted[i]->digest.bytes, 32U);

        if (record_paths) {
            (void)fci_str_list_push(&out->resolved_files, p);
        }
    }

    fci_blake3_final(&hasher, &out->combined_digest);

    free(sorted);
    dep_set_free(&seen);
    return FCI_OK;
}

void fci_dep_scan_result_free(fci_dep_scan_result_t *res) {
    if (res == NULL) {
        return;
    }
    fci_str_list_free(&res->resolved_files);
    memset(res, 0, sizeof(*res));
}
