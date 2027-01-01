/* FastCi - ASM-accelerated multi-language transitive dependency scanner.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "fastci/dep_scan.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FCI_DEP_MAX_FILES   16384U
/* MSVC includer-chain mode: most unique includer directories per visit, and most
 * (file, chain) visits per scan. Exceeding either fails the scan (compile uncached). */
#define DEP_MAX_CHAIN_DIRS   256U
#define DEP_MAX_CHAIN_VISITS (FCI_DEP_MAX_FILES * 8U)
#define FCI_DEP_MAX_FILE_SZ (16U * 1024U * 1024U)

static bool dep_ascii_ieq(const char *a, const char *b) {
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static bool dep_ascii_istarts(const uint8_t *s, size_t len, const char *prefix) {
    size_t plen = strlen(prefix);
    if (len < plen) {
        return false;
    }
    for (size_t i = 0; i < plen; ++i) {
        if (tolower(s[i]) != tolower((unsigned char)prefix[i])) {
            return false;
        }
    }
    return true;
}

static bool dep_has_suffix(const char *s, const char *suf) {
    size_t slen  = strlen(s);
    size_t sufln = strlen(suf);
    if (slen < sufln) {
        return false;
    }
    return strcmp(s + (slen - sufln), suf) == 0;
}

fci_lang_t fci_lang_from_name(const char *name) {
    if (name == NULL || name[0] == '\0' || dep_ascii_ieq(name, "auto")) {
        return FCI_LANG_AUTO;
    }
    if (dep_ascii_ieq(name, "c") || dep_ascii_ieq(name, "cpp") ||
        dep_ascii_ieq(name, "c++") || dep_ascii_ieq(name, "cxx") ||
        dep_ascii_ieq(name, "objc") || dep_ascii_ieq(name, "cuda")) {
        return FCI_LANG_C;
    }
    if (dep_ascii_ieq(name, "asm") || dep_ascii_ieq(name, "s") ||
        dep_ascii_ieq(name, "nasm") || dep_ascii_ieq(name, "masm") ||
        dep_ascii_ieq(name, "gas")) {
        return FCI_LANG_ASM;
    }
    if (dep_ascii_ieq(name, "rust") || dep_ascii_ieq(name, "rs")) {
        return FCI_LANG_RUST;
    }
    if (dep_ascii_ieq(name, "go") || dep_ascii_ieq(name, "golang")) {
        return FCI_LANG_GO;
    }
    if (dep_ascii_ieq(name, "zig")) {
        return FCI_LANG_ZIG;
    }
    if (dep_ascii_ieq(name, "python") || dep_ascii_ieq(name, "py")) {
        return FCI_LANG_PYTHON;
    }
    if (dep_ascii_ieq(name, "js") || dep_ascii_ieq(name, "ts") ||
        dep_ascii_ieq(name, "javascript") || dep_ascii_ieq(name, "typescript") ||
        dep_ascii_ieq(name, "node")) {
        return FCI_LANG_JS;
    }
    if (dep_ascii_ieq(name, "java") || dep_ascii_ieq(name, "kotlin") ||
        dep_ascii_ieq(name, "kt") || dep_ascii_ieq(name, "jvm")) {
        return FCI_LANG_JAVA;
    }
    if (dep_ascii_ieq(name, "csharp") || dep_ascii_ieq(name, "cs") ||
        dep_ascii_ieq(name, "c#") || dep_ascii_ieq(name, "dotnet")) {
        return FCI_LANG_CSHARP;
    }
    if (dep_ascii_ieq(name, "swift")) {
        return FCI_LANG_SWIFT;
    }
    return FCI_LANG_AUTO;
}

fci_lang_t fci_lang_detect_ext(const char *path) {
    if (path == NULL) {
        return FCI_LANG_AUTO;
    }
    const char *dot = strrchr(path, '.');
    if (dot == NULL) {
        return FCI_LANG_AUTO;
    }
    if (dep_ascii_ieq(dot, ".c") || dep_ascii_ieq(dot, ".h") ||
        dep_ascii_ieq(dot, ".cc") || dep_ascii_ieq(dot, ".hh") ||
        dep_ascii_ieq(dot, ".cpp") || dep_ascii_ieq(dot, ".hpp") ||
        dep_ascii_ieq(dot, ".cxx") || dep_ascii_ieq(dot, ".hxx") ||
        dep_ascii_ieq(dot, ".c++") || dep_ascii_ieq(dot, ".cp") ||
        dep_ascii_ieq(dot, ".m") || dep_ascii_ieq(dot, ".mm") ||
        dep_ascii_ieq(dot, ".cu") || dep_ascii_ieq(dot, ".cuh")) {
        return FCI_LANG_C;
    }
    if (dep_ascii_ieq(dot, ".s") || dep_ascii_ieq(dot, ".sx") ||
        dep_ascii_ieq(dot, ".asm") || dep_ascii_ieq(dot, ".inc")) {
        return FCI_LANG_ASM;
    }
    if (dep_ascii_ieq(dot, ".rs")) {
        return FCI_LANG_RUST;
    }
    if (dep_ascii_ieq(dot, ".go")) {
        return FCI_LANG_GO;
    }
    if (dep_ascii_ieq(dot, ".zig")) {
        return FCI_LANG_ZIG;
    }
    if (dep_ascii_ieq(dot, ".py") || dep_ascii_ieq(dot, ".pyi")) {
        return FCI_LANG_PYTHON;
    }
    if (dep_ascii_ieq(dot, ".js") || dep_ascii_ieq(dot, ".ts") ||
        dep_ascii_ieq(dot, ".jsx") || dep_ascii_ieq(dot, ".tsx") ||
        dep_ascii_ieq(dot, ".mjs") || dep_ascii_ieq(dot, ".cjs") ||
        dep_ascii_ieq(dot, ".mts") || dep_ascii_ieq(dot, ".cts")) {
        return FCI_LANG_JS;
    }
    if (dep_ascii_ieq(dot, ".java") || dep_ascii_ieq(dot, ".kt") ||
        dep_ascii_ieq(dot, ".kts")) {
        return FCI_LANG_JAVA;
    }
    if (dep_ascii_ieq(dot, ".cs")) {
        return FCI_LANG_CSHARP;
    }
    if (dep_ascii_ieq(dot, ".swift")) {
        return FCI_LANG_SWIFT;
    }
    return FCI_LANG_AUTO;
}

/* GCC/Clang run the C preprocessor over `.S` and `.sx` assembly files. The
 * match is case-sensitive even on Windows: `.s` is assembled directly. */
static bool dep_is_preprocessed_asm(const char *path) {
    if (path == NULL) {
        return false;
    }
    size_t n = strlen(path);
    if (n >= 2U && path[n - 2U] == '.' && path[n - 1U] == 'S') {
        return true;
    }
    if (n >= 3U && path[n - 3U] == '.' && path[n - 2U] == 's' && path[n - 1U] == 'x') {
        return true;
    }
    return false;
}

const char *fci_lang_name(fci_lang_t lang) {
    switch (lang) {
        case FCI_LANG_C:      return "c";
        case FCI_LANG_ASM:    return "asm";
        case FCI_LANG_RUST:   return "rust";
        case FCI_LANG_GO:     return "go";
        case FCI_LANG_ZIG:    return "zig";
        case FCI_LANG_PYTHON: return "python";
        case FCI_LANG_JS:     return "js";
        case FCI_LANG_JAVA:   return "java";
        case FCI_LANG_CSHARP: return "csharp";
        case FCI_LANG_SWIFT:  return "swift";
        case FCI_LANG_AUTO:
        default:              return "auto";
    }
}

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

/* Normalize path slashes to '/' and collapse redundant '/./' and 'a/../'.
 * Returns false if OOM or if the normalized result does not fit in out_cap. */
static bool normalize_path_checked(const char *in, char *out, size_t out_cap) {
    if (out_cap == 0U || in == NULL) {
        return false;
    }
    size_t ilen = strlen(in);
    char   stack_tmp[FCI_MAX_PATH];
    char  *tmp = (ilen < sizeof(stack_tmp)) ? stack_tmp : (char *)malloc(ilen + 1U);
    if (tmp == NULL) {
        out[0] = '\0';
        return false;
    }
    for (size_t i = 0; i < ilen; ++i) {
        tmp[i] = (in[i] == '\\') ? '/' : in[i];
    }
    tmp[ilen] = '\0';

    /* Dynamic component stack (stack fast path up to 256 components, heap fallback beyond) */
    const char  *stack_parts[256];
    size_t       stack_plens[256];
    const char **parts     = stack_parts;
    size_t      *plens     = stack_plens;
    size_t       parts_cap = 256U;
    size_t       nparts    = 0;
    bool         ok        = true;
    bool         has_drive = (ilen >= 2U && tmp[1] == ':');
    bool         is_unc    = (!has_drive && ilen >= 3U &&
                              tmp[0] == '/' && tmp[1] == '/' && tmp[2] != '/');
    bool         absolute  = (!has_drive && tmp[0] == '/');
    size_t       min_parts = is_unc ? 2U : 0U;
    size_t       pos       = 0;

    if (has_drive) {
        pos = 2U;
        if (tmp[pos] == '/') {
            pos++;
        }
    } else if (is_unc) {
        pos = 2U;
    } else if (absolute) {
        pos = 1U;
    }

    while (pos < ilen && ok) {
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
            if (nparts > min_parts && !(plens[nparts - 1U] == 2U &&
                                        parts[nparts - 1U][0] == '.' &&
                                        parts[nparts - 1U][1] == '.')) {
                nparts--;
                continue;
            }
            if (absolute || has_drive) {
                continue;
            }
        }
        if (nparts == parts_cap) {
            size_t       ncap = parts_cap * 2U;
            const char **np   = (parts == stack_parts)
                                ? (const char **)malloc(ncap * sizeof(const char *))
                                : (const char **)realloc((void *)parts, ncap * sizeof(const char *));
            if (np == NULL) {
                ok = false;
                break;
            }
            if (parts == stack_parts) {
                memcpy(np, stack_parts, nparts * sizeof(const char *));
            }
            parts = np;

            size_t *nl = (plens == stack_plens)
                         ? (size_t *)malloc(ncap * sizeof(size_t))
                         : (size_t *)realloc(plens, ncap * sizeof(size_t));
            if (nl == NULL) {
                ok = false;
                break;
            }
            if (plens == stack_plens) {
                memcpy(nl, stack_plens, nparts * sizeof(size_t));
            }
            plens     = nl;
            parts_cap = ncap;
        }
        parts[nparts] = tmp + start;
        plens[nparts] = len;
        nparts++;
    }

    size_t w = 0;
    if (ok) {
        if (has_drive) {
            if (w + 3U >= out_cap) {
                ok = false;
            } else {
                out[w++] = tmp[0];
                out[w++] = ':';
                out[w++] = '/';
            }
        } else if (is_unc) {
            if (w + 2U >= out_cap) {
                ok = false;
            } else {
                out[w++] = '/';
                out[w++] = '/';
            }
        } else if (absolute) {
            if (w + 1U >= out_cap) {
                ok = false;
            } else {
                out[w++] = '/';
            }
        }
    }

    for (size_t i = 0; i < nparts && ok; ++i) {
        if (i > 0) {
            if (w + 1U >= out_cap) {
                ok = false;
                break;
            }
            out[w++] = '/';
        }
        if (w + plens[i] >= out_cap) {
            ok = false;
            break;
        }
        memcpy(out + w, parts[i], plens[i]);
        w += plens[i];
    }

    if (ok) {
        out[w] = '\0';
    } else {
        out[0] = '\0';
    }
    if (parts != stack_parts) {
        free((void *)parts);
    }
    if (plens != stack_plens) {
        free(plens);
    }
    if (tmp != stack_tmp) {
        free(tmp);
    }
    return ok;
}

static void normalize_path(const char *in, char *out, size_t out_cap) {
    (void)normalize_path_checked(in, out, out_cap);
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

#define DEP_CTX_NONE UINT32_MAX

/* Work queue of files to scan. Each entry also records the include context it was
 * reached from (cur_ctx at push time), so MSVC-style lookups can walk the chain of
 * open includers ("parent, grandparent, ...") when resolving #include "...". */
typedef struct {
    char      **items;
    uint32_t   *ctx;
    fci_lang_t *langs;
    size_t      head;
    size_t      tail;
    size_t      cap;
    uint32_t    cur_ctx;
    fci_lang_t  cur_lang;
} path_queue_t;

static bool pq_push(path_queue_t *q, const char *p) {
    if (q->tail == q->cap) {
        size_t    ncap = (q->cap == 0) ? 64U : (q->cap * 2U);
        char    **ni   = (char **)realloc(q->items, ncap * sizeof(char *));
        if (ni == NULL) {
            return false;
        }
        q->items = ni;
        uint32_t *nc = (uint32_t *)realloc(q->ctx, ncap * sizeof(uint32_t));
        if (nc == NULL) {
            return false;
        }
        q->ctx = nc;
        fci_lang_t *nl = (fci_lang_t *)realloc(q->langs, ncap * sizeof(fci_lang_t));
        if (nl == NULL) {
            return false;
        }
        q->langs = nl;
        q->cap   = ncap;
    }
    size_t len = strlen(p);
    char  *cp  = (char *)malloc(len + 1U);
    if (cp == NULL) {
        return false;
    }
    memcpy(cp, p, len + 1U);
    q->ctx[q->tail]      = q->cur_ctx;
    q->langs[q->tail]    = q->cur_lang;
    q->items[q->tail++]  = cp;
    return true;
}

static void pq_free(path_queue_t *q) {
    for (size_t i = q->head; i < q->tail; ++i) {
        free(q->items[i]);
    }
    free(q->items);
    free(q->ctx);
    free(q->langs);
    memset(q, 0, sizeof(*q));
}

/* One visit of a file in MSVC includer-chain mode: its directory and the visit that
 * included it. Visits form a tree rooted at the entry file. */
typedef struct {
    char    *dir;
    uint32_t parent;
} dep_ctx_t;

typedef struct {
    dep_ctx_t *items;
    size_t     count;
    size_t     cap;
} dep_ctx_vec_t;

static bool dep_ctx_push(dep_ctx_vec_t *v, const char *dir, uint32_t parent, uint32_t *id_out) {
    if (v->count >= (size_t)DEP_CTX_NONE) {
        return false;
    }
    if (v->count == v->cap) {
        size_t     ncap = (v->cap == 0U) ? 64U : (v->cap * 2U);
        dep_ctx_t *ni   = (dep_ctx_t *)realloc(v->items, ncap * sizeof(dep_ctx_t));
        if (ni == NULL) {
            return false;
        }
        v->items = ni;
        v->cap   = ncap;
    }
    size_t len = strlen(dir);
    char  *cp  = (char *)malloc(len + 1U);
    if (cp == NULL) {
        return false;
    }
    memcpy(cp, dir, len + 1U);
    v->items[v->count].dir    = cp;
    v->items[v->count].parent = parent;
    *id_out                   = (uint32_t)v->count;
    v->count++;
    return true;
}

static void dep_ctx_free(dep_ctx_vec_t *v) {
    for (size_t i = 0U; i < v->count; ++i) {
        free(v->items[i].dir);
    }
    free(v->items);
    memset(v, 0, sizeof(*v));
}

#define FCI_DEP_MAX_INCLUDE_LEN 65536U

enum {
    DEP_PROBE_REG_CHECKED = 0x01U,
    DEP_PROBE_REG_YES     = 0x02U,
    DEP_PROBE_DIR_CHECKED = 0x04U,
    DEP_PROBE_DIR_YES     = 0x08U,
    DEP_PROBE_MAX_CAP     = 65536U
};

typedef struct {
    char    *path;
    uint64_t hash;
    uint8_t  state;
} dep_probe_slot_t;

typedef struct {
    dep_probe_slot_t *slots;
    size_t            cap;
    size_t            count;
} dep_probe_cache_t;

static void dep_probe_init(dep_probe_cache_t *pc, size_t init_cap) {
    memset(pc, 0, sizeof(*pc));
    size_t cap = 64U;
    while (cap < init_cap) {
        cap <<= 1U;
    }
    pc->slots = (dep_probe_slot_t *)calloc(cap, sizeof(dep_probe_slot_t));
    if (pc->slots != NULL) {
        pc->cap = cap;
    }
}

static void dep_probe_free(dep_probe_cache_t *pc) {
    if (pc == NULL) {
        return;
    }
    for (size_t i = 0U; i < pc->cap; ++i) {
        free(pc->slots[i].path);
    }
    free(pc->slots);
    memset(pc, 0, sizeof(*pc));
}

static bool dep_probe_grow(dep_probe_cache_t *pc) {
    if (pc->cap >= (size_t)DEP_PROBE_MAX_CAP) {
        return false;
    }
    size_t            ncap   = pc->cap * 2U;
    dep_probe_slot_t *nslots = (dep_probe_slot_t *)calloc(ncap, sizeof(dep_probe_slot_t));
    if (nslots == NULL) {
        return false;
    }
    size_t mask = ncap - 1U;
    for (size_t i = 0U; i < pc->cap; ++i) {
        if (pc->slots[i].path != NULL) {
            size_t idx = (size_t)(pc->slots[i].hash & mask);
            while (nslots[idx].path != NULL) {
                idx = (idx + 1U) & mask;
            }
            nslots[idx] = pc->slots[i];
        }
    }
    free(pc->slots);
    pc->slots = nslots;
    pc->cap   = ncap;
    return true;
}

static dep_probe_slot_t *dep_probe_lookup_or_insert(dep_probe_cache_t *pc,
                                                    const char *path,
                                                    size_t plen) {
    if (pc == NULL || pc->slots == NULL || pc->cap == 0U || plen == 0U) {
        return NULL;
    }
    uint64_t h    = fci_mix64(path, plen, 0xA0761D6478BD642FULL);
    size_t   mask = pc->cap - 1U;
    size_t   idx  = (size_t)(h & mask);
    while (pc->slots[idx].path != NULL) {
        if (pc->slots[idx].hash == h && strcmp(pc->slots[idx].path, path) == 0) {
            return &pc->slots[idx];
        }
        idx = (idx + 1U) & mask;
    }
    if ((pc->count + 1U) * 10U >= pc->cap * 7U) {
        if (!dep_probe_grow(pc)) {
            return NULL;
        }
        mask = pc->cap - 1U;
        idx  = (size_t)(h & mask);
        while (pc->slots[idx].path != NULL) {
            idx = (idx + 1U) & mask;
        }
    }
    char *copy = (char *)malloc(plen + 1U);
    if (copy == NULL) {
        return NULL;
    }
    memcpy(copy, path, plen + 1U);
    pc->slots[idx].path  = copy;
    pc->slots[idx].hash  = h;
    pc->slots[idx].state = 0U;
    pc->count++;
    return &pc->slots[idx];
}

static bool dep_probe_is_reg_file(dep_probe_cache_t *pc, const char *path) {
    dep_probe_slot_t *slot = dep_probe_lookup_or_insert(pc, path, strlen(path));
    if (slot != NULL && (slot->state & DEP_PROBE_REG_CHECKED) != 0U) {
        return (slot->state & DEP_PROBE_REG_YES) != 0U;
    }
    bool yes = fci_is_regular_file(path);
    if (slot != NULL) {
        slot->state |= (uint8_t)DEP_PROBE_REG_CHECKED;
        if (yes) {
            slot->state |= (uint8_t)(DEP_PROBE_REG_YES | DEP_PROBE_DIR_CHECKED);
        }
    }
    return yes;
}

static bool dep_probe_is_dir(dep_probe_cache_t *pc, const char *path) {
    dep_probe_slot_t *slot = dep_probe_lookup_or_insert(pc, path, strlen(path));
    if (slot != NULL && (slot->state & DEP_PROBE_DIR_CHECKED) != 0U) {
        return (slot->state & DEP_PROBE_DIR_YES) != 0U;
    }
    bool yes = fci_is_dir(path);
    if (slot != NULL) {
        slot->state |= (uint8_t)DEP_PROBE_DIR_CHECKED;
        if (yes) {
            slot->state |= (uint8_t)(DEP_PROBE_DIR_YES | DEP_PROBE_REG_CHECKED);
        }
    }
    return yes;
}

static bool dep_path_eq(const char *a, const char *b) {
#if defined(FCI_OS_WINDOWS)
    return dep_ascii_ieq(a, b);
#else
    return strcmp(a, b) == 0;
#endif
}

static bool is_abs_path_str(const char *p) {
    if (p == NULL || p[0] == '\0') {
        return false;
    }
    return (p[0] == '/' || p[0] == '\\' || p[1] == ':');
}

/* Join optional base_dir + rel_path (using dynamic staging when unnormalized join exceeds
 * FCI_MAX_PATH), normalize, and check if the resulting regular file exists.
 * Sets *path_overflow if the normalized path itself exceeds out_cap or cannot be allocated. */
static bool try_resolve_join_norm(const char *base_dir, const char *rel_path,
                                  char *resolved_out, size_t out_cap,
                                  bool *path_overflow, dep_probe_cache_t *pc) {
    if (rel_path == NULL || rel_path[0] == '\0' || out_cap == 0U) {
        return false;
    }

    char        stack_cand[FCI_MAX_PATH];
    char       *cand = stack_cand;
    const char *raw  = rel_path;

    if (base_dir != NULL && base_dir[0] != '\0') {
        size_t blen     = strlen(base_dir);
        size_t rlen     = strlen(rel_path);
        bool   has_sep  = (base_dir[blen - 1U] == '/' || base_dir[blen - 1U] == '\\');
        size_t need     = blen + (has_sep ? 0U : 1U) + rlen + 1U;
        if (need > sizeof(stack_cand)) {
            cand = (char *)malloc(need);
            if (cand == NULL) {
                if (path_overflow != NULL) *path_overflow = true;
                return false;
            }
        }
        memcpy(cand, base_dir, blen);
        size_t off = blen;
        if (!has_sep) {
            cand[off++] = '/';
        }
        memcpy(cand + off, rel_path, rlen + 1U);
        raw = cand;
    }

    char norm[FCI_MAX_PATH];
    bool norm_ok = normalize_path_checked(raw, norm, sizeof(norm));
    if (cand != stack_cand) {
        free(cand);
    }
    if (!norm_ok) {
        if (path_overflow != NULL) *path_overflow = true;
        return false;
    }

    if (dep_probe_is_reg_file(pc, norm)) {
        size_t nlen = strlen(norm);
        if (nlen >= out_cap) {
            if (path_overflow != NULL) *path_overflow = true;
            return false;
        }
        memcpy(resolved_out, norm, nlen + 1U);
        return true;
    }
    return false;
}

static bool try_resolve_base(const char *base, const char *inc_name,
                             char *resolved_out, size_t out_cap,
                             bool *path_overflow, dep_probe_cache_t *pc);

/* Apple frameworks are directories named Foo.framework. An include such as
 * <Foo/Foo.h> resolves to <search-dir>/Foo.framework/Headers/Foo.h (or the
 * private/versioned variants), not to <search-dir>/Foo/Foo.h. */
static bool try_resolve_framework(const char *base, const char *inc_name,
                                  char *resolved_out, size_t out_cap,
                                  bool *path_overflow, dep_probe_cache_t *pc) {
    const char *slash = strchr(inc_name, '/');
    if (slash == NULL || slash == inc_name || slash[1] == '\0') {
        return false;
    }
    size_t flen = (size_t)(slash - inc_name);
    if (flen >= 128U) {
        return false;
    }
    /* Fast negative gate: avoid 4 stat() probes when <base>/<Name>.framework does not exist. */
    {
        char fw_rel[160];
        char fw_dir[FCI_MAX_PATH];
        memcpy(fw_rel, inc_name, flen);
        memcpy(fw_rel + flen, ".framework", 11U);
        if (fci_path_join(fw_dir, sizeof(fw_dir), base, fw_rel) == FCI_OK &&
            !dep_probe_is_dir(pc, fw_dir)) {
            return false;
        }
    }
    const char *rest = slash + 1U;
    static const char *const k_suffix[] = {
        ".framework/Headers/",
        ".framework/PrivateHeaders/",
        ".framework/Versions/Current/Headers/",
        ".framework/Versions/Current/PrivateHeaders/"
    };
    char rel[FCI_MAX_PATH];
    for (size_t i = 0U; i < sizeof(k_suffix) / sizeof(k_suffix[0]); ++i) {
        size_t need = flen + strlen(k_suffix[i]) + strlen(rest) + 1U;
        if (need > sizeof(rel)) {
            if (path_overflow != NULL) *path_overflow = true;
            continue;
        }
        char *p = rel;
        memcpy(p, inc_name, flen);
        p += flen;
        size_t slen = strlen(k_suffix[i]);
        memcpy(p, k_suffix[i], slen);
        p += slen;
        size_t rlen = strlen(rest);
        memcpy(p, rest, rlen + 1U);
        if (try_resolve_join_norm(base, rel, resolved_out, out_cap, path_overflow, pc)) {
            return true;
        }
    }
    return false;
}

static bool try_resolve_base(const char *base, const char *inc_name,
                             char *resolved_out, size_t out_cap,
                             bool *path_overflow, dep_probe_cache_t *pc) {
    if (try_resolve_join_norm(base, inc_name, resolved_out, out_cap, path_overflow, pc)) {
        return true;
    }
    return try_resolve_framework(base, inc_name, resolved_out, out_cap, path_overflow, pc);
}

static bool try_resolve_in_dir(const char *idir, const char *inc_name,
                               const char *workspace_root, const char *relative_base,
                               char *resolved_out, size_t out_cap,
                               bool *path_overflow, dep_probe_cache_t *pc) {
    if (idir == NULL || idir[0] == '\0') {
        return false;
    }

    if (is_abs_path_str(idir)) {
        return try_resolve_base(idir, inc_name, resolved_out, out_cap, path_overflow, pc);
    }

    /* Relative dir: try the compiler's working directory first (job cwd / ccache cwd),
     * then workspace_root/idir (skipping when identical to relative_base), then raw idir. */
    bool have_rel = (relative_base != NULL && relative_base[0] != '\0');
    if (have_rel) {
        char base_dir[FCI_MAX_PATH];
        if (fci_path_join(base_dir, sizeof(base_dir), relative_base, idir) == FCI_OK) {
            if (try_resolve_base(base_dir, inc_name, resolved_out, out_cap, path_overflow, pc)) {
                return true;
            }
        } else if (path_overflow != NULL) {
            *path_overflow = true;
        }
    }
    if (workspace_root != NULL && workspace_root[0] != '\0' &&
        (!have_rel || !dep_path_eq(relative_base, workspace_root))) {
        char base_dir[FCI_MAX_PATH];
        if (fci_path_join(base_dir, sizeof(base_dir), workspace_root, idir) == FCI_OK) {
            if (try_resolve_base(base_dir, inc_name, resolved_out, out_cap, path_overflow, pc)) {
                return true;
            }
        } else if (path_overflow != NULL) {
            *path_overflow = true;
        }
    }
    return try_resolve_base(idir, inc_name, resolved_out, out_cap, path_overflow, pc);
}

static bool resolve_include_ex(const char *current_file, const char *inc_name, bool quoted,
                               const char *workspace_root, const char *relative_base,
                               const char *const *chain_dirs, size_t chain_count,
                               const char *const *quote_dirs, size_t quote_dir_count,
                               const char *const *include_dirs, size_t include_dir_count,
                               char *resolved_out, size_t out_cap,
                               bool *path_overflow, dep_probe_cache_t *pc) {
    if (path_overflow != NULL) {
        *path_overflow = false;
    }

    /* 0. Direct absolute #include path (e.g. #include "/abs/path/header.h") */
    if (is_abs_path_str(inc_name)) {
        return try_resolve_join_norm(NULL, inc_name, resolved_out, out_cap, path_overflow, pc);
    }

    /* 1. For #include "...", search directory of current file first */
    if (quoted) {
        char cur_dir[FCI_MAX_PATH];
        dir_of_path(current_file, cur_dir, sizeof(cur_dir));
        if (try_resolve_join_norm(cur_dir, inc_name, resolved_out, out_cap, path_overflow, pc)) {
            return true;
        }
        /* 1b. MSVC / clang-cl: then the directories of the currently open include files,
         *     parent first, then grandparent, up to the source file (chain_dirs). */
        for (size_t i = 0; i < chain_count; ++i) {
            if (try_resolve_join_norm(chain_dirs[i], inc_name, resolved_out, out_cap, path_overflow, pc)) {
                return true;
            }
        }
        /* 2. For #include "...", search -iquote directories before -I / env paths */
        for (size_t i = 0; i < quote_dir_count; ++i) {
            if (try_resolve_in_dir(quote_dirs[i], inc_name, workspace_root, relative_base,
                                   resolved_out, out_cap, path_overflow, pc)) {
                return true;
            }
        }
    }

    /* 3. Search explicit + compiler-ordered include_dirs */
    for (size_t i = 0; i < include_dir_count; ++i) {
        if (try_resolve_in_dir(include_dirs[i], inc_name, workspace_root, relative_base,
                               resolved_out, out_cap, path_overflow, pc)) {
            return true;
        }
    }

    /* 4. For quoted includes, also check workspace root as fallback */
    if (quoted && workspace_root != NULL && workspace_root[0] != '\0') {
        if (try_resolve_join_norm(workspace_root, inc_name, resolved_out, out_cap, path_overflow, pc)) {
            return true;
        }
    }

    return false;
}

static bool dep_dir_contains_file(const char *norm_dir, const char *norm_file) {
    size_t dlen = strlen(norm_dir);
    if (dlen == 0U) {
        return false;
    }
    if (dlen == 1U && norm_dir[0] == '/') {
        return norm_file[0] == '/';
    }
    if (norm_dir[dlen - 1U] == '/') {
        dlen--;
    }
    if (strlen(norm_file) <= dlen) {
        return false;
    }
    if (norm_file[dlen] != '/') {
        return false;
    }
#if defined(FCI_OS_WINDOWS)
    for (size_t i = 0; i < dlen; ++i) {
        if (tolower((unsigned char)norm_dir[i]) != tolower((unsigned char)norm_file[i])) {
            return false;
        }
    }
    return true;
#else
    return memcmp(norm_dir, norm_file, dlen) == 0;
#endif
}

static bool normalize_search_dir(const char *idir, const char *workspace_root,
                                 const char *relative_base,
                                 char *out, size_t out_cap) {
    if (idir == NULL || idir[0] == '\0') {
        return false;
    }
    if (is_abs_path_str(idir)) {
        return normalize_path_checked(idir, out, out_cap);
    }
    if (relative_base != NULL && relative_base[0] != '\0') {
        char base_dir[FCI_MAX_PATH];
        if (fci_path_join(base_dir, sizeof(base_dir), relative_base, idir) == FCI_OK &&
            normalize_path_checked(base_dir, out, out_cap) &&
            fci_is_dir(out)) {
            return true;
        }
    }
    if (workspace_root != NULL && workspace_root[0] != '\0') {
        char base_dir[FCI_MAX_PATH];
        if (fci_path_join(base_dir, sizeof(base_dir), workspace_root, idir) == FCI_OK &&
            normalize_path_checked(base_dir, out, out_cap)) {
            return true;
        }
    }
    if (relative_base != NULL && relative_base[0] != '\0') {
        char base_dir[FCI_MAX_PATH];
        if (fci_path_join(base_dir, sizeof(base_dir), relative_base, idir) == FCI_OK &&
            normalize_path_checked(base_dir, out, out_cap)) {
            return true;
        }
    }
    return normalize_path_checked(idir, out, out_cap);
}

static bool resolve_include_next_ex(const char *current_file, const char *inc_name, bool quoted,
                                    const char *workspace_root, const char *relative_base,
                                    const char *const *quote_dirs, size_t quote_dir_count,
                                    const char *const *include_dirs, size_t include_dir_count,
                                    char *resolved_out, size_t out_cap,
                                    bool *path_overflow, dep_probe_cache_t *pc) {
    if (path_overflow != NULL) {
        *path_overflow = false;
    }
    if (is_abs_path_str(inc_name)) {
        return try_resolve_join_norm(NULL, inc_name, resolved_out, out_cap, path_overflow, pc);
    }

    char norm_cur[FCI_MAX_PATH];
    char cur_dir[FCI_MAX_PATH];
    if (!normalize_path_checked(current_file, norm_cur, sizeof(norm_cur))) {
        norm_cur[0] = '\0';
        cur_dir[0]  = '\0';
    } else {
        dir_of_path(norm_cur, cur_dir, sizeof(cur_dir));
    }

    size_t q_count = quoted ? quote_dir_count : 0U;
    size_t total   = q_count + include_dir_count;
    if (total == 0U) {
        return false;
    }

    size_t exact_idx  = total;
    size_t prefix_idx = total;
    for (size_t i = 0; i < total; ++i) {
        const char *d = (i < q_count) ? quote_dirs[i] : include_dirs[i - q_count];
        char        norm_d[FCI_MAX_PATH];
        if (!normalize_search_dir(d, workspace_root, relative_base, norm_d, sizeof(norm_d))) {
            continue;
        }
        if (cur_dir[0] != '\0' && exact_idx == total && dep_path_eq(norm_d, cur_dir)) {
            exact_idx = i;
            break;
        }
        if (norm_cur[0] != '\0' && prefix_idx == total && dep_dir_contains_file(norm_d, norm_cur)) {
            prefix_idx = i;
        }
    }

    size_t start_idx = 0U;
    if (exact_idx < total) {
        start_idx = exact_idx + 1U;
    } else if (prefix_idx < total) {
        start_idx = prefix_idx + 1U;
    }

    for (size_t i = start_idx; i < total; ++i) {
        const char *d = (i < q_count) ? quote_dirs[i] : include_dirs[i - q_count];
        if (try_resolve_in_dir(d, inc_name, workspace_root, relative_base,
                               resolved_out, out_cap, path_overflow, pc)) {
            if (norm_cur[0] != '\0' && dep_path_eq(resolved_out, norm_cur)) {
                continue;
            }
            return true;
        }
    }
    return false;
}

static bool resolve_forced_include(const char *inc_name, const char *entry_dir,
                                   const char *workspace_root, const char *relative_base,
                                   bool use_msvc_env,
                                   const char *const *quote_dirs, size_t quote_dir_count,
                                   const char *const *include_dirs, size_t include_dir_count,
                                   char *resolved_out, size_t out_cap,
                                   bool *path_overflow, dep_probe_cache_t *pc) {
    if (path_overflow != NULL) {
        *path_overflow = false;
    }
    if (inc_name == NULL || inc_name[0] == '\0') {
        return false;
    }
    if (is_abs_path_str(inc_name)) {
        return try_resolve_join_norm(NULL, inc_name, resolved_out, out_cap, path_overflow, pc);
    }

    if (use_msvc_env) {
        if (entry_dir != NULL && entry_dir[0] != '\0' &&
            try_resolve_join_norm(entry_dir, inc_name, resolved_out, out_cap, path_overflow, pc)) {
            return true;
        }
        for (size_t i = 0; i < include_dir_count; ++i) {
            if (try_resolve_in_dir(include_dirs[i], inc_name, workspace_root, relative_base,
                                   resolved_out, out_cap, path_overflow, pc)) {
                return true;
            }
        }
        if (relative_base != NULL && relative_base[0] != '\0' &&
            try_resolve_join_norm(relative_base, inc_name, resolved_out, out_cap, path_overflow, pc)) {
            return true;
        }
        if (workspace_root != NULL && workspace_root[0] != '\0' &&
            try_resolve_join_norm(workspace_root, inc_name, resolved_out, out_cap, path_overflow, pc)) {
            return true;
        }
        return false;
    }

    if (relative_base != NULL && relative_base[0] != '\0' &&
        try_resolve_join_norm(relative_base, inc_name, resolved_out, out_cap, path_overflow, pc)) {
        return true;
    }
    if (workspace_root != NULL && workspace_root[0] != '\0' &&
        try_resolve_join_norm(workspace_root, inc_name, resolved_out, out_cap, path_overflow, pc)) {
        return true;
    }
    for (size_t i = 0; i < quote_dir_count; ++i) {
        if (try_resolve_in_dir(quote_dirs[i], inc_name, workspace_root, relative_base,
                               resolved_out, out_cap, path_overflow, pc)) {
            return true;
        }
    }
    for (size_t i = 0; i < include_dir_count; ++i) {
        if (try_resolve_in_dir(include_dirs[i], inc_name, workspace_root, relative_base,
                               resolved_out, out_cap, path_overflow, pc)) {
            return true;
        }
    }
    if (entry_dir != NULL && entry_dir[0] != '\0' &&
        try_resolve_join_norm(entry_dir, inc_name, resolved_out, out_cap, path_overflow, pc)) {
        return true;
    }
    return false;
}

static bool resolve_include(const char *current_file, const char *inc_name, bool quoted,
                            const char *workspace_root,
                            const char *const *include_dirs, size_t include_dir_count,
                            char *resolved_out, size_t out_cap) {
    return resolve_include_ex(current_file, inc_name, quoted, workspace_root, NULL,
                              NULL, 0U, NULL, 0U, include_dirs, include_dir_count,
                              resolved_out, out_cap, NULL, NULL);
}

static size_t skip_quoted_span(const uint8_t *line, size_t line_len, size_t pos,
                               bool single_quote_strings) {
    uint8_t q = line[pos];
    if (q == '"' || (single_quote_strings && (q == '\'' || q == '`'))) {
        size_t i = pos + 1U;
        while (i < line_len) {
            if (line[i] == '\\' && i + 1U < line_len) {
                i += 2U;
                continue;
            }
            if (line[i] == q) {
                return i + 1U;
            }
            i++;
        }
        return pos + 1U;
    }
    if (q == '\'') {
        /* C/C++/Rust/Java/C# char literal ('x', '\n', '\x2f') without swallowing Rust lifetimes ('a). */
        size_t i = pos + 1U;
        if (i < line_len && line[i] == '\\') {
            i += (i + 1U < line_len) ? 2U : 1U;
            size_t lim = (pos + 12U < line_len) ? (pos + 12U) : line_len;
            while (i < lim && line[i] != '\'') {
                i++;
            }
            if (i < lim && line[i] == '\'') {
                return i + 1U;
            }
        } else if (i + 1U < line_len && line[i] != '\'' && line[i + 1U] == '\'') {
            return i + 2U;
        }
    }
    return pos + 1U;
}

/* Return index of first unquoted `//` on a line, or line_len if absent. */
static size_t strip_line_comment(const uint8_t *line, size_t line_len,
                                 bool single_quote_strings) {
    if (fci_find_byte(line, line_len, '/') >= line_len) {
        return line_len;
    }
    bool   in_block = false;
    size_t c        = 0U;
    while (c < line_len) {
        if (in_block) {
            size_t star = fci_find_byte(line + c, line_len - c, '*');
            if (star >= line_len - c) {
                break;
            }
            c += star;
            if (c + 1U < line_len && line[c + 1U] == '/') {
                in_block = false;
                c += 2U;
            } else {
                c++;
            }
            continue;
        }
        uint8_t ch = line[c];
        if (ch == '"' || ch == '\'' || (single_quote_strings && ch == '`')) {
            c = skip_quoted_span(line, line_len, c, single_quote_strings);
            continue;
        }
        if (ch == '/' && c + 1U < line_len) {
            if (line[c + 1U] == '/') {
                return c;
            }
            if (line[c + 1U] == '*') {
                in_block = true;
                c += 2U;
                continue;
            }
        }
        c++;
    }
    return line_len;
}

/* Advance C-style block/line comment state across a single line, ignoring
 * delimiters inside string/char literals so glob patterns do not blind scanning. */
static void update_c_comments_ex(const uint8_t *line, size_t line_len,
                                 bool *in_block_comment, bool single_quote_strings) {
    if (!*in_block_comment && fci_find_byte(line, line_len, '/') >= line_len) {
        return;
    }
    size_t c = 0;
    while (c < line_len) {
        if (*in_block_comment) {
            size_t star = fci_find_byte(line + c, line_len - c, '*');
            if (star >= line_len - c) {
                break;
            }
            c += star;
            if (c + 1U < line_len && line[c + 1U] == '/') {
                *in_block_comment = false;
                c += 2U;
            } else {
                c++;
            }
        } else {
            uint8_t ch = line[c];
            if (ch == '"' || ch == '\'' || (single_quote_strings && ch == '`')) {
                c = skip_quoted_span(line, line_len, c, single_quote_strings);
                continue;
            }
            if (ch == '/' && c + 1U < line_len) {
                if (line[c + 1U] == '/') {
                    break;
                }
                if (line[c + 1U] == '*') {
                    *in_block_comment = true;
                    c += 2U;
                    continue;
                }
            }
            c++;
        }
    }
}

static void update_c_comments(const uint8_t *line, size_t line_len, bool *in_block_comment) {
    update_c_comments_ex(line, line_len, in_block_comment, false);
}

static bool try_enqueue_file(const char *base_dir, const char *rel_path, path_queue_t *queue) {
    char cand[FCI_MAX_PATH];
    char norm[FCI_MAX_PATH];
    if (base_dir != NULL && base_dir[0] != '\0') {
        if (fci_path_join(cand, sizeof(cand), base_dir, rel_path) != FCI_OK) {
            return false;
        }
    } else {
        (void)snprintf(cand, sizeof(cand), "%s", rel_path);
    }
    normalize_path(cand, norm, sizeof(norm));
    if (fci_is_regular_file(norm)) {
        (void)pq_push(queue, norm);
        return true;
    }
    return false;
}

static bool resolve_search_base(const char *dir, const char *workspace_root,
                                char *out, size_t out_cap) {
    if (dir == NULL || dir[0] == '\0') {
        return false;
    }
    if (is_abs_path_str(dir)) {
        (void)snprintf(out, out_cap, "%s", dir);
        return true;
    }
    if (workspace_root != NULL && workspace_root[0] != '\0') {
        return fci_path_join(out, out_cap, workspace_root, dir) == FCI_OK;
    }
    (void)snprintf(out, out_cap, "%s", dir);
    return true;
}

/* Enqueue direct child files in `dir` matching `ext` (once per directory+ext
 * via visited_dirs), optionally skipping the entry file itself. */
static void enqueue_dir_siblings(const char *dir, const char *ext, bool skip_go_tests,
                                 const char *skip_file,
                                 dep_set_t *visited_dirs, path_queue_t *queue,
                                 bool *opaque) {
    char norm_dir[FCI_MAX_PATH];
    normalize_path(dir, norm_dir, sizeof(norm_dir));
    if (norm_dir[0] == '\0' || !fci_is_dir(norm_dir)) {
        return;
    }
    char key[FCI_MAX_PATH + 32];
    (void)snprintf(key, sizeof(key), "%s\n%s%s", norm_dir, ext,
                   skip_go_tests ? "\nnotest" : "");
    uint64_t dh = fci_mix64(key, strlen(key), 0x9E3779B97F4A7C15ULL);
    if (dep_set_contains(visited_dirs, key, dh)) {
        return;
    }
    fci_digest_t zero_d;
    memset(&zero_d, 0, sizeof(zero_d));
    (void)dep_set_insert(visited_dirs, key, dh, &zero_d);

    fci_str_list_t files;
    memset(&files, 0, sizeof(files));
    if (fci_walk_files_strict(norm_dir, false, false, &files, NULL) != FCI_OK) {
        if (opaque != NULL) *opaque = true;
        fci_str_list_free(&files);
        return;
    }
    for (size_t i = 0; i < files.count; ++i) {
        const char *rel = files.paths[i];
        /* Only direct siblings in this package/directory */
        if (strchr(rel, '/') != NULL || strchr(rel, '\\') != NULL) {
            continue;
        }
        if (!dep_has_suffix(rel, ext)) {
            continue;
        }
        if (skip_go_tests && dep_has_suffix(rel, "_test.go")) {
            continue;
        }
        if (skip_file != NULL && skip_file[0] != '\0') {
            char cand[FCI_MAX_PATH];
            if (fci_path_join(cand, sizeof(cand), norm_dir, rel) != FCI_OK) {
                continue;
            }
            char norm_cand[FCI_MAX_PATH];
            normalize_path(cand, norm_cand, sizeof(norm_cand));
            if (dep_path_eq(norm_cand, skip_file)) {
                continue;
            }
        }
        (void)try_enqueue_file(norm_dir, rel, queue);
    }
    fci_str_list_free(&files);
}

/* Enqueue every matching file under `dir` recursively (used for Swift module
 * directories, whose sources may live in arbitrary subdirectories). */
static void enqueue_dir_tree(const char *dir, const char *ext,
                             const char *skip_file,
                             dep_set_t *visited_dirs, path_queue_t *queue,
                             bool *opaque) {
    char norm_dir[FCI_MAX_PATH];
    normalize_path(dir, norm_dir, sizeof(norm_dir));
    if (norm_dir[0] == '\0' || !fci_is_dir(norm_dir)) {
        return;
    }
    char key[FCI_MAX_PATH + 32];
    (void)snprintf(key, sizeof(key), "%s\n%s\ntree", norm_dir, ext);
    uint64_t dh = fci_mix64(key, strlen(key), 0x9E3779B97F4A7C15ULL);
    if (dep_set_contains(visited_dirs, key, dh)) {
        return;
    }
    fci_digest_t zero_d;
    memset(&zero_d, 0, sizeof(zero_d));
    (void)dep_set_insert(visited_dirs, key, dh, &zero_d);

    fci_str_list_t files;
    memset(&files, 0, sizeof(files));
    if (fci_walk_files_strict(norm_dir, false, false, &files, NULL) != FCI_OK) {
        if (opaque != NULL) *opaque = true;
        fci_str_list_free(&files);
        return;
    }
    for (size_t i = 0U; i < files.count; ++i) {
        const char *rel = files.paths[i];
        if (!dep_has_suffix(rel, ext)) {
            continue;
        }
        if (skip_file != NULL && skip_file[0] != '\0') {
            char cand[FCI_MAX_PATH];
            if (fci_path_join(cand, sizeof(cand), norm_dir, rel) != FCI_OK) continue;
            char norm_cand[FCI_MAX_PATH];
            normalize_path(cand, norm_cand, sizeof(norm_cand));
            if (dep_path_eq(norm_cand, skip_file)) continue;
        }
        (void)try_enqueue_file(norm_dir, rel, queue);
    }
    fci_str_list_free(&files);
}

/* Resolves the Swift module directory containing `current_file`: the nearest
 * `.../Sources/<Module>` or `.../Tests/<Module>` ancestor for SwiftPM layouts,
 * otherwise the file's own directory. Swift module sources can be nested
 * below that directory (for example Sources/Math/Utils/Add.swift). */
static void swift_module_dir(const char *current_file, char *out, size_t out_cap) {
    dir_of_path(current_file, out, out_cap);
    const char *base_end = NULL;
    const char *p        = current_file;
    while (*p != '\0') {
        while (*p == '/' || *p == '\\') p++;
        const char *start = p;
        while (*p != '\0' && *p != '/' && *p != '\\') p++;
        size_t len = (size_t)(p - start);
        bool   is_root =
            (len == 7U && memcmp(start, "Sources", 7U) == 0) ||
            (len == 6U && memcmp(start, "Source", 6U) == 0) ||
            (len == 5U && memcmp(start, "Tests", 5U) == 0) ||
            (len == 4U && memcmp(start, "Test", 4U) == 0);
        if (!is_root) continue;
        const char *q = p;
        while (*q == '/' || *q == '\\') q++;
        if (*q == '\0') break;
        const char *mod_start = q;
        while (*q != '\0' && *q != '/' && *q != '\\') q++;
        if (q == mod_start) continue;
        base_end = q;
    }
    if (base_end != NULL) {
        size_t n = (size_t)(base_end - current_file);
        if (n > 0U && n < out_cap) {
            char candidate[FCI_MAX_PATH];
            if (n < sizeof(candidate)) {
                memcpy(candidate, current_file, n);
                candidate[n] = '\0';
                char norm[FCI_MAX_PATH];
                normalize_path(candidate, norm, sizeof(norm));
                if (norm[0] != '\0' && fci_is_dir(norm)) {
                    (void)snprintf(out, out_cap, "%s", norm);
                    return;
                }
            }
        }
    }
    char norm[FCI_MAX_PATH];
    normalize_path(out, norm, sizeof(norm));
    (void)snprintf(out, out_cap, "%s", norm);
}

static bool is_ident_char(uint8_t ch) {
    return isalnum(ch) || ch == '_';
}

static bool is_path_ident_char(uint8_t ch) {
    return isalnum(ch) || ch == '_' || ch == '.' || ch == '-';
}

static void file_stem_of(const char *path, char *out, size_t out_cap) {
    const char *sl   = strrchr(path, '/');
    const char *base = (sl != NULL) ? (sl + 1) : path;
    const char *dot  = strrchr(base, '.');
    size_t      len  = (dot != NULL) ? (size_t)(dot - base) : strlen(base);
    if (len >= out_cap) {
        len = out_cap - 1U;
    }
    memcpy(out, base, len);
    out[len] = '\0';
}

/* Check whether a physical line (already stripped of trailing '\r') ends with a
 * C/C++ Translation Phase 2 backslash-newline continuation (allowing trailing
 * spaces/tabs between '\\' and newline as accepted by GCC/Clang). */
static bool c_line_has_continuation(const uint8_t *line, size_t line_len, size_t *out_trim_len) {
    if (line_len == 0U) {
        return false;
    }
    uint8_t last = line[line_len - 1U];
    if (last != '\\' && last != ' ' && last != '\t') {
        return false;
    }
    size_t t = line_len;
    while (t > 0U && (line[t - 1U] == ' ' || line[t - 1U] == '\t')) {
        t--;
    }
    if (t > 0U && line[t - 1U] == '\\') {
        *out_trim_len = t - 1U;
        return true;
    }
    return false;
}

/* Skip spaces, tabs, and inline C block comments on a logical line.
 * Sets *unclosed_block_comment = true if a block comment starts without closing on this line. */
static void skip_c_ws_and_comments(const uint8_t *line, size_t line_len,
                                   size_t *k_inout, bool *unclosed_block_comment) {
    size_t k = *k_inout;
    while (k < line_len) {
        if (line[k] == ' ' || line[k] == '\t') {
            k++;
            continue;
        }
        if (line[k] == '/' && k + 1U < line_len && line[k + 1U] == '*') {
            k += 2U;
            bool closed = false;
            while (k < line_len) {
                size_t star = fci_find_byte(line + k, line_len - k, '*');
                if (star >= line_len - k) {
                    break;
                }
                k += star;
                if (k + 1U < line_len && line[k + 1U] == '/') {
                    k += 2U;
                    closed = true;
                    break;
                }
                k++;
            }
            if (!closed) {
                *unclosed_block_comment = true;
                *k_inout                = line_len;
                return;
            }
            continue;
        }
        break;
    }
    *k_inout = k;
}

/* Advance past a multi-line C block comment until its closing delimiter, stopping right
 * after the closing delimiter so a directive on the same line is still inspected. */
static void skip_c_block_comment_inline(const uint8_t *buf, size_t len,
                                        size_t *pos, bool *in_block_comment) {
    size_t p = *pos;
    while (p < len) {
        size_t star = fci_find_byte(buf + p, len - p, '*');
        if (star >= len - p) {
            *pos = len;
            return;
        }
        p += star;
        if (p + 1U < len && buf[p + 1U] == '/') {
            *in_block_comment = false;
            *pos              = p + 2U;
            return;
        }
        p++;
    }
    *pos = len;
}

static bool splice_buf_append(uint8_t **buf, size_t *len, size_t *cap,
                              const uint8_t *src, size_t n) {
    if (n == 0U) {
        return true;
    }
    if (*len + n > *cap) {
        size_t ncap = (*cap == 0U) ? 512U : (*cap * 2U);
        while (ncap < *len + n) {
            ncap *= 2U;
        }
        uint8_t *nb = (uint8_t *)realloc(*buf, ncap);
        if (nb == NULL) {
            return false;
        }
        *buf = nb;
        *cap = ncap;
    }
    memcpy(*buf + *len, src, n);
    *len += n;
    return true;
}

/* Check whether an accumulated logical line prefix could be an include-like directive. */
/* Length of a directive introducer at line[k]: '#', the digraph "%:" (C95/C++),
 * or the trigraph "??=" (ISO modes / -trigraphs). Treating "??=" as '#' even when
 * trigraphs are off only over-approximates: such a line is not valid code anyway. */
static size_t c_directive_intro_len(const uint8_t *line, size_t len, size_t k) {
    if (k >= len) {
        return 0U;
    }
    if (line[k] == '#') {
        return 1U;
    }
    if (line[k] == '%' && k + 1U < len && line[k + 1U] == ':') {
        return 2U;
    }
    if (line[k] == '?' && k + 2U < len && line[k + 1U] == '?' && line[k + 2U] == '=') {
        return 3U;
    }
    return 0U;
}

static bool c_prefix_could_be_include_dir(const uint8_t *line, size_t line_len) {
    size_t k        = 0U;
    bool   unclosed = false;
    skip_c_ws_and_comments(line, line_len, &k, &unclosed);
    if (unclosed) {
        return false;
    }
    if (k >= line_len) {
        return true;
    }
    size_t intro = c_directive_intro_len(line, line_len, k);
    if (intro == 0U) {
        /* A partial "%" or "??" may still become a directive introducer. */
        return (line_len - k == 1U && (line[k] == '%' || line[k] == '?')) ||
               (line_len - k == 2U && line[k] == '?' && line[k + 1U] == '?');
    }
    k += intro;
    skip_c_ws_and_comments(line, line_len, &k, &unclosed);
    if (unclosed) {
        return false;
    }
    if (k >= line_len) {
        return true;
    }
    size_t d0 = k;
    while (k < line_len && is_ident_char(line[k])) {
        k++;
    }
    size_t dlen = k - d0;
    if (dlen == 0U) {
        return false;
    }
    if (k == line_len) {
        /* Still accumulating identifier */
        return (dlen <= 12U && memcmp(line + d0, "include_next", dlen) == 0) ||
               (dlen <= 6U  && memcmp(line + d0, "import", dlen) == 0);
    }
    return (dlen == 7U  && memcmp(line + d0, "include", 7U) == 0) ||
           (dlen == 6U  && memcmp(line + d0, "import", 6U) == 0) ||
           (dlen == 12U && memcmp(line + d0, "include_next", 12U) == 0);
}

/* `#include NAME` with a bare identifier operand: remember NAME (once). Any other operand
 * (function-like macro, token pasting, ...) is opaque. */
static void record_computed_operand(const uint8_t *line, size_t len, size_t k,
                                   fci_str_list_t *names, bool *opaque) {
    size_t s = k;
    while (k < len && is_ident_char(line[k])) k++;
    size_t e    = k;
    bool   unc  = false;
    skip_c_ws_and_comments(line, len, &k, &unc);
    bool   bare = e > s && !(line[s] >= '0' && line[s] <= '9') && k >= len && !unc && e - s < 128U;
    if (!bare || names == NULL) {
        if (opaque != NULL) *opaque = true;
        return;
    }
    char name[128];
    memcpy(name, line + s, e - s);
    name[e - s] = '\0';
    for (size_t i = 0; i < names->count; ++i) {
        if (strcmp(names->paths[i], name) == 0) return;
    }
    if (fci_str_list_push(names, name) != FCI_OK && opaque != NULL) {
        *opaque = true;
    }
}

static size_t skip_pp_ws_backward(const uint8_t *buf, size_t j) {
    for (;;) {
        while (j > 0U && (buf[j - 1U] == ' ' || buf[j - 1U] == '\t')) {
            j--;
        }
        /* Backslash-newline continuation (`\` followed by optional CR + LF) */
        if (j >= 2U && buf[j - 1U] == '\n') {
            size_t k = j - 1U;
            if (k > 0U && buf[k - 1U] == '\r') {
                k--;
            }
            if (k > 0U && buf[k - 1U] == '\\') {
                j = k - 1U;
                continue;
            }
        }
        /* Inline C-style block comment */
        if (j >= 4U && buf[j - 1U] == '/' && buf[j - 2U] == '*') {
            size_t k = j - 2U;
            bool found = false;
            while (k >= 2U) {
                if (buf[k - 2U] == '/' && buf[k - 1U] == '*') {
                    j = k - 2U;
                    found = true;
                    break;
                }
                k--;
            }
            if (found) {
                continue;
            }
        }
        break;
    }
    return j;
}

/* Does the buffer contain a `#define NAME` directive (object- or function-like)? Textual and
 * conservative: a match inside a comment or string also counts as a definition. */
static bool buffer_defines_macro(const uint8_t *buf, size_t len, const char *name) {
    size_t nlen = strlen(name);
    for (size_t i = 0; i + nlen <= len; ++i) {
        if (memcmp(buf + i, name, nlen) != 0) continue;
        if (i + nlen < len && is_ident_char(buf[i + nlen])) continue;
        if (i > 0U && is_ident_char(buf[i - 1U])) continue;
        /* Walk back over whitespace/comments/continuations, "define", "#", to line start. */
        size_t j = skip_pp_ws_backward(buf, i);
        if (j < 6U || memcmp(buf + j - 6U, "define", 6U) != 0) continue;
        j -= 6U;
        j = skip_pp_ws_backward(buf, j);
        if (j >= 1U && buf[j - 1U] == '#') {
            j--;
        } else if (j >= 2U && buf[j - 2U] == '%' && buf[j - 1U] == ':') {
            j -= 2U; /* digraph %: */
        } else if (j >= 3U && buf[j - 3U] == '?' && buf[j - 2U] == '?' && buf[j - 1U] == '=') {
            j -= 3U; /* trigraph ??= */
        } else {
            continue;
        }
        j = skip_pp_ws_backward(buf, j);
        if (j == 0U || buf[j - 1U] == '\n') return true;
    }
    return false;
}

/* Strip C block comments and line comments outside string and character
 * literals, replacing each comment with a single space (Phase 3).
 * Returns NULL with *out_len = len when no comment is present. */
static uint8_t *dep_strip_c_comments(const uint8_t *buf, size_t len, size_t *out_len, bool *oom) {
    *out_len = len;
    *oom     = false;
    bool has_comment = false;
    for (size_t i = 0U; i + 1U < len; ++i) {
        if (buf[i] == '/' && (buf[i + 1U] == '*' || buf[i + 1U] == '/')) {
            has_comment = true;
            break;
        }
    }
    if (!has_comment) {
        return NULL;
    }
    uint8_t *out = (uint8_t *)malloc(len + 1U);
    if (out == NULL) {
        *oom = true;
        return NULL;
    }
    size_t o = 0U;
    size_t i = 0U;
    while (i < len) {
        uint8_t c = buf[i];
        if (c == '"' || c == '\'') {
            uint8_t q = c;
            out[o++] = c;
            i++;
            while (i < len) {
                uint8_t sc = buf[i];
                out[o++] = sc;
                i++;
                if (sc == '\\' && i < len) {
                    out[o++] = buf[i++];
                    continue;
                }
                if (sc == q || sc == '\n') {
                    break;
                }
            }
            continue;
        }
        if (c == '/' && i + 1U < len && buf[i + 1U] == '/') {
            out[o++] = ' ';
            i += 2U;
            while (i < len && buf[i] != '\n') {
                i++;
            }
            continue;
        }
        if (c == '/' && i + 1U < len && buf[i + 1U] == '*') {
            out[o++] = ' ';
            i += 2U;
            while (i + 1U < len && !(buf[i] == '*' && buf[i + 1U] == '/')) {
                i++;
            }
            i = (i + 1U < len) ? (i + 2U) : len;
            continue;
        }
        out[o++] = c;
        i++;
    }
    out[o]   = '\0';
    *out_len = o;
    return out;
}

/* Single-pass SIMD scan jumping via fci_find_byte('_') instead of 3 full-buffer passes. */
static bool buffer_has_time_macro_raw(const uint8_t *buf, size_t len) {
    size_t i = 0U;
    while (i + 8U <= len) {
        size_t off = fci_find_byte(buf + i, len - i, '_');
        i += off;
        if (i + 8U > len) {
            break;
        }
        if (buf[i + 1U] == '_') {
            uint8_t c2 = buf[i + 2U];
            if (c2 == 'D' && memcmp(buf + i, "__DATE__", 8U) == 0) {
                return true;
            }
            if (c2 == 'T') {
                if (memcmp(buf + i, "__TIME__", 8U) == 0) {
                    return true;
                }
                if (i + 13U <= len && memcmp(buf + i, "__TIMESTAMP__", 13U) == 0) {
                    return true;
                }
            }
        }
        i++;
    }
    return false;
}

static bool buffer_has_time_macro(const uint8_t *buf, size_t len) {
    if (!buffer_has_time_macro_raw(buf, len)) {
        return false;
    }
    size_t   clen = len;
    bool     oom  = false;
    uint8_t *c    = dep_strip_c_comments(buf, len, &clen, &oom);
    if (oom) {
        return true;
    }
    if (c == NULL) {
        return true;
    }
    bool r = buffer_has_time_macro_raw(c, clen);
    free(c);
    return r;
}

/* Inline assembly such as __asm__(".incbin \"blob.bin\"") reads files that the
 * C scanner does not model. Any occurrence makes the translation unit unsafe
 * to reuse, because the embedded bytes are not part of the key.
 * Single-pass SIMD scan jumping via fci_find_byte('.'). */
static bool buffer_has_asm_file_directive_raw(const uint8_t *buf, size_t len) {
    size_t i = 0U;
    while (i + 7U < len) {
        size_t off = fci_find_byte(buf + i, len - i, '.');
        i += off;
        if (i + 7U >= len) {
            break;
        }
        size_t nlen = 0U;
        if (buf[i + 1U] == 'i') {
            if (memcmp(buf + i + 2U, "ncbin", 5U) == 0) {
                nlen = 7U;
            } else if (i + 8U < len && memcmp(buf + i + 2U, "nclude", 6U) == 0) {
                nlen = 8U;
            }
        }
        if (nlen != 0U) {
            size_t j = i + nlen;
            while (j < len && (buf[j] == ' ' || buf[j] == '\t')) {
                j++;
            }
            if (j < len && buf[j] == '"') {
                return true;
            }
            if (j + 1U < len && buf[j] == '\\' && buf[j + 1U] == '"') {
                return true;
            }
        }
        i++;
    }
    return false;
}

/* Copy of buf with Phase 2 backslash-newline splices removed, or NULL with
 * *out_len = len when there is none. *oom is set if the copy cannot be made. */
static uint8_t *dep_unsplice(const uint8_t *buf, size_t len, size_t *out_len, bool *oom) {
    *out_len = len;
    *oom     = false;
    bool   any = false;
    size_t i   = 0U;
    while (i < len) {
        i += fci_find_byte(buf + i, len - i, '\\');
        if (i >= len) {
            break;
        }
        if ((i + 1U < len && buf[i + 1U] == '\n') ||
            (i + 2U < len && buf[i + 1U] == '\r' && buf[i + 2U] == '\n')) {
            any = true;
            break;
        }
        i++;
    }
    if (!any) {
        return NULL;
    }
    uint8_t *out = (uint8_t *)malloc(len + 1U);
    if (out == NULL) {
        *oom = true;
        return NULL;
    }
    size_t o = 0U;
    for (i = 0U; i < len; ++i) {
        if (buf[i] == '\\') {
            if (i + 1U < len && buf[i + 1U] == '\n') {
                i += 1U;
                continue;
            }
            if (i + 2U < len && buf[i + 1U] == '\r' && buf[i + 2U] == '\n') {
                i += 2U;
                continue;
            }
        }
        out[o++] = buf[i];
    }
    *out_len = o;
    return out;
}

/* "incbin" as a token anywhere (with or without the dot): covers directives
 * built by macros (STR(.incbin)) or spelled in uppercase-free helper macros. */
static bool buffer_has_incbin_token(const uint8_t *b, size_t n) {
    size_t i = 0U;
    while (i + 6U <= n) {
        i += fci_find_byte(b + i, n - i, 'i');
        if (i + 6U > n) {
            break;
        }
        if (memcmp(b + i, "incbin", 6U) == 0 &&
            (i == 0U || !is_ident_char(b[i - 1U])) &&
            (i + 6U >= n || !is_ident_char(b[i + 6U]))) {
            return true;
        }
        i++;
    }
    return false;
}

static void dep_skip_ws_comments_ml(const uint8_t *b, size_t n, size_t *pos) {
    size_t j = *pos;
    while (j < n) {
        if (b[j] == ' ' || b[j] == '\t' || b[j] == '\r' || b[j] == '\n' ||
            b[j] == '\f' || b[j] == '\v') {
            j++;
        } else if (b[j] == '/' && j + 1U < n && b[j + 1U] == '/') {
            while (j < n && b[j] != '\n') j++;
        } else if (b[j] == '/' && j + 1U < n && b[j + 1U] == '*') {
            j += 2U;
            while (j + 1U < n && !(b[j] == '*' && b[j + 1U] == '/')) j++;
            j = (j + 1U < n) ? j + 2U : n;
        } else {
            break;
        }
    }
    *pos = j;
}

/* GNU inline asm operand whose concatenated string literals spell a file
 * directive, e.g. asm(".inc" "bin \"f\""). The rolling window sees the text
 * the assembler gets after literal concatenation. */
static bool asm_operand_reads_file(const uint8_t *b, size_t n) {
    size_t i = 0U;
    while (i + 3U <= n) {
        i += fci_find_byte(b + i, n - i, 'a');
        if (i + 3U > n) {
            break;
        }
        size_t s = i;
        while (s > 0U && b[s - 1U] == '_') s--;
        size_t e = i + 3U;
        while (e < n && b[e] == '_') e++;
        bool kw = memcmp(b + i, "asm", 3U) == 0 && (i - s == 0U || i - s == 2U) &&
                  (e - (i + 3U) == 0U || e - (i + 3U) == 2U) &&
                  (s == 0U || !is_ident_char(b[s - 1U])) &&
                  (e >= n || !is_ident_char(b[e]));
        if (!kw) {
            i++;
            continue;
        }
        size_t j = e;
        for (;;) {
            dep_skip_ws_comments_ml(b, n, &j);
            size_t q0 = j;
            while (j < n && is_ident_char(b[j])) j++;
            if (j == q0) break; /* not a qualifier (volatile, goto, inline, ...) */
        }
        if (j >= n || b[j] != '(') {
            i = e;
            continue;
        }
        char   win[8];
        size_t wn    = 0U;
        int    depth = 0;
        while (j < n) {
            uint8_t c = b[j];
            if (c == '(') {
                depth++;
            } else if (c == ')') {
                if (--depth == 0) break;
            } else if (c == '\'') {
                j++;
                while (j < n && b[j] != '\'' && b[j] != '\n') {
                    if (b[j] == '\\') j++;
                    j++;
                }
            } else if (c == '"') {
                j++;
                while (j < n && b[j] != '"' && b[j] != '\n') {
                    uint8_t ch = b[j];
                    if (ch == '\\' && j + 1U < n) {
                        j++;
                        ch = b[j];
                    }
                    if (wn == sizeof(win)) {
                        memmove(win, win + 1, sizeof(win) - 1U);
                        wn--;
                    }
                    win[wn++] = (char)tolower(ch);
                    if ((wn >= 7U && memcmp(win + wn - 7U, ".incbin", 7U) == 0) ||
                        (wn >= 8U && memcmp(win + wn - 8U, ".include", 8U) == 0)) {
                        return true;
                    }
                    j++;
                }
            }
            j++;
        }
        i = e;
    }
    return false;
}

/* Conservative: false positives only disable caching. Fast-path scans raw
 * unspliced bytes with zero allocations; only when a candidate match hits do
 * we strip C comments (Phase 3) so comments such as Linux's nospec-branch.h
 * note mentioning asm(".include ...") stay cacheable. */
static bool buffer_has_asm_file_directive(const uint8_t *buf, size_t len) {
    size_t   ulen = len;
    bool     oom  = false;
    uint8_t *u    = dep_unsplice(buf, len, &ulen, &oom);
    if (oom) {
        return true;
    }
    const uint8_t *b = (u != NULL) ? u : buf;
    bool hit = buffer_has_asm_file_directive_raw(b, ulen) ||
               buffer_has_incbin_token(b, ulen) ||
               asm_operand_reads_file(b, ulen);
    if (!hit) {
        free(u);
        return false;
    }
    size_t   clen = ulen;
    uint8_t *c    = dep_strip_c_comments(b, ulen, &clen, &oom);
    free(u);
    if (oom) {
        return true;
    }
    if (c == NULL) {
        return true;
    }
    bool r = buffer_has_asm_file_directive_raw(c, clen) ||
             buffer_has_incbin_token(c, clen) ||
             asm_operand_reads_file(c, clen);
    free(c);
    return r;
}

/* Trigraph forms the scanner does not model: "??/" ending a line splices it
 * (ISO modes / -trigraphs). Callers treat a hit as an opaque include. */
static bool buffer_has_trigraph_splice(const uint8_t *buf, size_t len) {
    size_t i = 0U;
    while (i + 3U < len) {
        i += fci_find_byte(buf + i, len - i, '?');
        if (i + 3U >= len) {
            break;
        }
        if (buf[i + 1U] == '?' && buf[i + 2U] == '/' &&
            (buf[i + 3U] == '\n' || (buf[i + 3U] == '\r' && i + 4U < len && buf[i + 4U] == '\n'))) {
            return true;
        }
        i++;
    }
    return false;
}

/* Check for preprocessor `#import` (or digraph `%:import` / trigraph `??=import`)
 * directives (used by MSVC COM type libraries, which emit unmodeled .tlh/.tli
 * side outputs). */
static bool buffer_has_import_directive(const uint8_t *buf, size_t len) {
    size_t i = 0U;
    while (i < len) {
        size_t line_end = i + fci_find_byte(buf + i, len - i, '\n');
        size_t j        = i;
        while (j < line_end && (buf[j] == ' ' || buf[j] == '\t' || buf[j] == '\r')) {
            j++;
        }
        size_t intro = 0U;
        if (j < line_end && buf[j] == '#') {
            intro = 1U;
        } else if (j + 1U < line_end && buf[j] == '%' && buf[j + 1U] == ':') {
            intro = 2U;
        } else if (j + 2U < line_end && buf[j] == '?' && buf[j + 1U] == '?' && buf[j + 2U] == '=') {
            intro = 3U;
        }
        if (intro > 0U) {
            j += intro;
            while (j < line_end && (buf[j] == ' ' || buf[j] == '\t')) {
                j++;
            }
            if (j + 6U < line_end && memcmp(buf + j, "import", 6U) == 0) {
                uint8_t after = buf[j + 6U];
                if (after == ' ' || after == '\t' || after == '"' || after == '<') {
                    return true;
                }
            }
        }
        i = (line_end < len) ? (line_end + 1U) : len;
    }
    return false;
}

/* Check for C++20 module declarations/imports (`import foo;`, `import <hdr>;`,
 * `import "hdr";`, `export import foo;`, `export module foo;`, `module foo;`).
 * These directives trigger compiler module/header-unit lookups that the
 * #include scanner does not model, so callers must treat the unit uncacheable. */
static bool buffer_has_cpp_module_directive(const uint8_t *buf, size_t len) {
    size_t i            = 0U;
    bool   at_stmt_start = true;
    while (i < len) {
        uint8_t c = buf[i];
        if (c == (uint8_t)'/' && i + 1U < len && buf[i + 1U] == (uint8_t)'/') {
            i += 2U;
            while (i < len && buf[i] != (uint8_t)'\n') i++;
            continue;
        }
        if (c == (uint8_t)'/' && i + 1U < len && buf[i + 1U] == (uint8_t)'*') {
            i += 2U;
            while (i + 1U < len &&
                   !(buf[i] == (uint8_t)'*' && buf[i + 1U] == (uint8_t)'/')) {
                i++;
            }
            i = (i + 1U < len) ? (i + 2U) : len;
            continue;
        }
        if (c == (uint8_t)'"' || c == (uint8_t)'\'') {
            uint8_t q = c;
            i++;
            while (i < len) {
                if (buf[i] == (uint8_t)'\\' && i + 1U < len) {
                    i += 2U;
                    continue;
                }
                if (buf[i] == q) {
                    i++;
                    break;
                }
                if (buf[i] == (uint8_t)'\n' && q == (uint8_t)'\'') {
                    break;
                }
                i++;
            }
            at_stmt_start = false;
            continue;
        }
        if (c == (uint8_t)'#' && at_stmt_start) {
            i++;
            while (i < len) {
                if (buf[i] == (uint8_t)'\\' && i + 1U < len &&
                    (buf[i + 1U] == (uint8_t)'\n' ||
                     (buf[i + 1U] == (uint8_t)'\r' && i + 2U < len &&
                      buf[i + 2U] == (uint8_t)'\n'))) {
                    i += (buf[i + 1U] == (uint8_t)'\n') ? 2U : 3U;
                    continue;
                }
                if (buf[i] == (uint8_t)'\n') {
                    i++;
                    break;
                }
                i++;
            }
            continue;
        }
        if (c == (uint8_t)' ' || c == (uint8_t)'\t' || c == (uint8_t)'\r' ||
            c == (uint8_t)'\n' || c == (uint8_t)'\f' || c == (uint8_t)'\v') {
            i++;
            continue;
        }
        if (isalpha(c) || c == (uint8_t)'_') {
            size_t s0 = i;
            while (i < len && (isalnum(buf[i]) || buf[i] == (uint8_t)'_')) i++;
            size_t n = i - s0;
            const uint8_t *t = buf + s0;
            bool is_import = (n == 6U && memcmp(t, "import", 6U) == 0);
            bool is_export = (n == 6U && memcmp(t, "export", 6U) == 0);
            bool is_module = (n == 6U && memcmp(t, "module", 6U) == 0);
            if (at_stmt_start && (is_import || is_export || is_module)) {
                size_t j = i;
                while (j < len && (buf[j] == (uint8_t)' ' || buf[j] == (uint8_t)'\t' ||
                                    buf[j] == (uint8_t)'\r' || buf[j] == (uint8_t)'\n')) {
                    j++;
                }
                if (j < len) {
                    if (is_import) {
                        uint8_t nc = buf[j];
                        if (nc == (uint8_t)'<' || nc == (uint8_t)'"' ||
                            nc == (uint8_t)':' || isalpha(nc) || nc == (uint8_t)'_') {
                            return true;
                        }
                    } else if (is_export) {
                        size_t k = j;
                        if (k + 6U <= len && memcmp(buf + k, "module", 6U) == 0 &&
                            (k + 6U == len || !isalnum(buf[k + 6U]))) {
                            return true;
                        }
                        if (k + 6U <= len && memcmp(buf + k, "import", 6U) == 0 &&
                            (k + 6U == len || !isalnum(buf[k + 6U]))) {
                            return true;
                        }
                    } else {
                        uint8_t nc = buf[j];
                        if (nc == (uint8_t)':' || nc == (uint8_t)';' ||
                            isalpha(nc) || nc == (uint8_t)'_') {
                            return true;
                        }
                    }
                }
            }
            at_stmt_start = false;
            continue;
        }
        if (c == (uint8_t)';' || c == (uint8_t)'{' || c == (uint8_t)'}') {
            at_stmt_start = true;
            i++;
            continue;
        }
        at_stmt_start = false;
        i++;
    }
    return false;
}

void fci_dep_check_c_safety(const uint8_t *buf, size_t len,
                            bool *has_time_macros,
                            bool *has_asm_file_directive,
                            bool *has_import_directive) {
    if (has_time_macros != NULL)        *has_time_macros        = false;
    if (has_asm_file_directive != NULL) *has_asm_file_directive = false;
    if (has_import_directive != NULL)   *has_import_directive   = false;
    if (buf == NULL || len == 0U) {
        return;
    }
    if (has_time_macros != NULL) {
        *has_time_macros = buffer_has_time_macro(buf, len);
    }
    if (has_asm_file_directive != NULL) {
        *has_asm_file_directive = buffer_has_asm_file_directive(buf, len);
    }
    if (has_import_directive != NULL) {
        *has_import_directive = buffer_has_import_directive(buf, len) ||
                                buffer_has_cpp_module_directive(buf, len);
    }
}

/* C23 __has_include / __has_embed (and the _next variant) reprobe the file
 * system during preprocessing. Hash literal operands exactly like an include;
 * for macro operands reuse the computed-include safety net. A newly created
 * file changes the next scan's digest, so absence needs no separate marker. */
static fci_status_t scan_has_include_ops(
    const uint8_t *line, size_t len, size_t start,
    const char *current_file, const char *workspace_root, const char *relative_base,
    const char *const *chain_dirs, size_t chain_count,
    const char *const *quote_dirs, size_t quote_dir_count,
    const char *const *include_dirs, size_t include_dir_count,
    path_queue_t *queue, size_t *unresolved_sys,
    bool *has_computed_include, fci_str_list_t *computed_macros, bool *computed_opaque,
    dep_probe_cache_t *pc) {
    static const char *const names[] = {
        "__has_include_next", "__has_include", "__has_embed"
    };
    size_t i = start;
    while (i < len) {
        const char *match = NULL;
        size_t      mlen  = 0U;
        for (size_t n = 0U; n < sizeof(names) / sizeof(names[0]); ++n) {
            size_t nlen = strlen(names[n]);
            if (i + nlen <= len && memcmp(line + i, names[n], nlen) == 0 &&
                (i == 0U || !is_ident_char(line[i - 1U])) &&
                (i + nlen >= len || !is_ident_char(line[i + nlen]))) {
                match = names[n];
                mlen  = nlen;
                break;
            }
        }
        if (match == NULL) {
            i++;
            continue;
        }
        i += mlen;

        bool unclosed = false;
        skip_c_ws_and_comments(line, len, &i, &unclosed);
        if (unclosed) {
            if (has_computed_include != NULL) *has_computed_include = true;
            if (computed_opaque != NULL) *computed_opaque = true;
            continue;
        }
        if (i >= len || line[i] != '(') {
            continue;
        }
        i++;
        skip_c_ws_and_comments(line, len, &i, &unclosed);
        if (unclosed) {
            if (has_computed_include != NULL) *has_computed_include = true;
            if (computed_opaque != NULL) *computed_opaque = true;
            continue;
        }
        if (i < len && (line[i] == '"' || line[i] == '<')) {
            bool    quoted    = (line[i] == '"');
            uint8_t closer    = quoted ? (uint8_t)'"' : (uint8_t)'>';
            i++;
            size_t close_off = fci_find_byte(line + i, len - i, closer);
            if (close_off == 0U || close_off >= (len - i)) {
                continue;
            }
            if (close_off >= FCI_DEP_MAX_INCLUDE_LEN) {
                return FCI_ERR_LIMIT;
            }
            char  stack_inc[512];
            char *inc_name = (close_off < sizeof(stack_inc))
                             ? stack_inc
                             : (char *)malloc(close_off + 1U);
            if (inc_name == NULL) {
                return FCI_ERR_NOMEM;
            }
            memcpy(inc_name, line + i, close_off);
            inc_name[close_off] = '\0';

            char resolved[FCI_MAX_PATH];
            bool path_overflow = false;
            bool found         = false;
            if (strcmp(match, "__has_include_next") == 0) {
                found = resolve_include_next_ex(current_file, inc_name, quoted,
                                                workspace_root, relative_base,
                                                quote_dirs, quote_dir_count,
                                                include_dirs, include_dir_count,
                                                resolved, sizeof(resolved),
                                                &path_overflow, pc);
            } else {
                found = resolve_include_ex(current_file, inc_name, quoted,
                                           workspace_root, relative_base,
                                           chain_dirs, chain_count,
                                           quote_dirs, quote_dir_count,
                                           include_dirs, include_dir_count,
                                           resolved, sizeof(resolved),
                                           &path_overflow, pc);
            }
            if (inc_name != stack_inc) {
                free(inc_name);
            }
            if (found) {
                if (!pq_push(queue, resolved)) {
                    return FCI_ERR_NOMEM;
                }
            } else if (path_overflow) {
                return FCI_ERR_LIMIT;
            } else if (!quoted && unresolved_sys != NULL) {
                (*unresolved_sys)++;
            }
            i += close_off + 1U;
        } else {
            if (has_computed_include != NULL) *has_computed_include = true;
            size_t s = i;
            while (i < len && is_ident_char(line[i])) {
                i++;
            }
            size_t e     = i;
            size_t j     = i;
            bool   unc2  = false;
            skip_c_ws_and_comments(line, len, &j, &unc2);
            if (e > s && e - s < 128U && !unc2 && j < len && line[j] == ')') {
                char name[128];
                memcpy(name, line + s, e - s);
                name[e - s] = '\0';
                if (computed_macros != NULL) {
                    bool seen = false;
                    for (size_t n = 0U; n < computed_macros->count; ++n) {
                        if (strcmp(computed_macros->paths[n], name) == 0) {
                            seen = true;
                            break;
                        }
                    }
                    if (!seen && fci_str_list_push(computed_macros, name) != FCI_OK &&
                        computed_opaque != NULL) {
                        *computed_opaque = true;
                    }
                }
                i = j + 1U;
            } else if (computed_opaque != NULL) {
                *computed_opaque = true;
            }
        }
    }
    return FCI_OK;
}

/* Scan a C/C++/ObjC source buffer using SIMD/SWAR fci_find_byte().
 * Supports Translation Phase 2 backslash-newline splicing (LF and CRLF), inline comments,
 * #include, #import, and #include_next, and flags computed/macro includes so callers
 * can safely bypass caching.
 * Returns FCI_ERR_LIMIT if an include path cannot be represented within FCI_MAX_PATH
 * (or exceeds FCI_DEP_MAX_INCLUDE_LEN), or FCI_ERR_NOMEM on allocation failure. */
static fci_status_t scan_c_buffer(const uint8_t *buf, size_t len,
                                  const char *current_file,
                                  const char *workspace_root, const char *relative_base,
                                  const char *const *chain_dirs, size_t chain_count,
                                  const char *const *quote_dirs, size_t quote_dir_count,
                                  const char *const *include_dirs, size_t include_dir_count,
                                  path_queue_t *queue,
                                  size_t *unresolved_sys,
                                  bool *has_computed_include,
                                  bool *has_import_directive,
                                  bool *has_time_macros,
                                  fci_str_list_t *computed_macros,
                                  bool *computed_opaque,
                                  bool *has_asm_file_directive,
                                  dep_probe_cache_t *pc) {
    if (has_time_macros != NULL && !*has_time_macros &&
        buffer_has_time_macro(buf, len)) {
        *has_time_macros = true;
    }
    if (has_asm_file_directive != NULL && !*has_asm_file_directive &&
        !dep_is_preprocessed_asm(current_file) &&
        buffer_has_asm_file_directive(buf, len)) {
        *has_asm_file_directive = true;
    }
    if (has_import_directive != NULL && !*has_import_directive &&
        buffer_has_cpp_module_directive(buf, len)) {
        *has_import_directive = true;
    }
    if (buffer_has_trigraph_splice(buf, len)) {
        /* A "??/" line splice can hide or build a directive the scanner cannot see. */
        if (has_computed_include != NULL) *has_computed_include = true;
        if (computed_opaque != NULL) *computed_opaque = true;
    }
    const size_t k_max_splice_len = FCI_DEP_MAX_INCLUDE_LEN + 4096U;
    bool         in_block_comment = false;
    size_t       pos              = 0;
    uint8_t     *splice_buf       = NULL;
    size_t       splice_cap       = 0;
    fci_status_t status           = FCI_OK;

    while (pos < len) {
        if (in_block_comment) {
            skip_c_block_comment_inline(buf, len, &pos, &in_block_comment);
            continue;
        }

        size_t         nl_off   = fci_find_byte(buf + pos, len - pos, '\n');
        size_t         line_end = pos + nl_off;
        size_t         line_len = nl_off;
        const uint8_t *line     = buf + pos;

        if (line_len > 0 && line[line_len - 1U] == '\r') {
            line_len--;
        }

        size_t         trim_len   = 0;
        const uint8_t *logic_line = line;
        size_t         logic_len  = line_len;
        bool           skip_parse = false;

        if (line_end < len && c_line_has_continuation(line, line_len, &trim_len)) {
            /* Phase 2 backslash-newline splicing slow path */
            size_t splice_len = 0;
            bool   draining   = false;
            if (!splice_buf_append(&splice_buf, &splice_len, &splice_cap, line, trim_len)) {
                status = FCI_ERR_NOMEM;
                break;
            }
            pos = line_end + 1U;
            while (pos < len) {
                size_t         cnl  = fci_find_byte(buf + pos, len - pos, '\n');
                size_t         cend = pos + cnl;
                size_t         clen = cnl;
                const uint8_t *cl   = buf + pos;
                if (clen > 0 && cl[clen - 1U] == '\r') {
                    clen--;
                }
                size_t ctrim = 0;
                bool   more  = (cend < len) && c_line_has_continuation(cl, clen, &ctrim);
                size_t chunk = more ? ctrim : clen;

                if (draining) {
                    update_c_comments(cl, chunk, &in_block_comment);
                } else if (splice_len + chunk > k_max_splice_len) {
                    if (c_prefix_could_be_include_dir(splice_buf, splice_len)) {
                        status = FCI_ERR_LIMIT;
                        break;
                    }
                    /* Large non-include continuation (e.g. multi-line #define): drain safely */
                    update_c_comments(splice_buf, splice_len, &in_block_comment);
                    update_c_comments(cl, chunk, &in_block_comment);
                    draining   = true;
                    skip_parse = true;
                } else {
                    if (!splice_buf_append(&splice_buf, &splice_len, &splice_cap, cl, chunk)) {
                        status = FCI_ERR_NOMEM;
                        break;
                    }
                }

                pos = (cend < len) ? (cend + 1U) : len;
                if (!more) {
                    break;
                }
            }
            if (status != FCI_OK) {
                break;
            }
            if (skip_parse) {
                continue;
            }
            logic_line = splice_buf;
            logic_len  = splice_len;
        } else {
            pos = (line_end < len) ? (line_end + 1U) : len;
        }

        if (logic_len == 0U) {
            continue;
        }

        size_t k            = 0;
        bool   unclosed_cmt = false;
        skip_c_ws_and_comments(logic_line, logic_len, &k, &unclosed_cmt);

        size_t intro_len = unclosed_cmt ? 0U : c_directive_intro_len(logic_line, logic_len, k);
        if (intro_len != 0U) {
            k += intro_len;
            skip_c_ws_and_comments(logic_line, logic_len, &k, &unclosed_cmt);
            if (!unclosed_cmt && k < logic_len) {
                size_t d0 = k;
                while (k < logic_len && is_ident_char(logic_line[k])) {
                    k++;
                }
                size_t dlen    = k - d0;
                bool   is_inc  = false;
                bool   is_next = false;
                if (dlen == 7U && memcmp(logic_line + d0, "include", 7U) == 0) {
                    is_inc = true;
                } else if (dlen == 6U && memcmp(logic_line + d0, "import", 6U) == 0) {
                    is_inc = true;
                    if (has_import_directive != NULL) {
                        *has_import_directive = true;
                    }
                } else if (dlen == 12U && memcmp(logic_line + d0, "include_next", 12U) == 0) {
                    is_inc  = true;
                    is_next = true;
                } else if (dlen == 5U && memcmp(logic_line + d0, "embed", 5U) == 0) {
                    /* C23 #embed reads a file whose bytes become the initializer. */
                    is_inc = true;
                }

                if (is_inc) {
                    skip_c_ws_and_comments(logic_line, logic_len, &k, &unclosed_cmt);
                    if (unclosed_cmt) {
                        if (has_computed_include != NULL) {
                            *has_computed_include = true;
                        }
                        if (computed_opaque != NULL) {
                            *computed_opaque = true;
                        }
                    } else if (k < logic_len && (logic_line[k] == '"' || logic_line[k] == '<')) {
                        bool    quoted    = (logic_line[k] == '"');
                        uint8_t closer    = quoted ? (uint8_t)'"' : (uint8_t)'>';
                        k++;
                        size_t  close_off = fci_find_byte(logic_line + k, logic_len - k, closer);
                        if (close_off > 0 && close_off < (logic_len - k)) {
                            if (close_off >= FCI_DEP_MAX_INCLUDE_LEN) {
                                status = FCI_ERR_LIMIT;
                                break;
                            }
                            char  stack_inc[512];
                            char *inc_name = (close_off < sizeof(stack_inc))
                                             ? stack_inc
                                             : (char *)malloc(close_off + 1U);
                            if (inc_name == NULL) {
                                status = FCI_ERR_NOMEM;
                                break;
                            }
                            memcpy(inc_name, logic_line + k, close_off);
                            inc_name[close_off] = '\0';
                            if (strstr(inc_name, "??") != NULL) {
                                /* Trigraphs in a header name are replaced in phase 1
                                 * when enabled: the real name is not this spelling. */
                                if (has_computed_include != NULL) *has_computed_include = true;
                                if (computed_opaque != NULL) *computed_opaque = true;
                            }

                            char resolved[FCI_MAX_PATH];
                            bool path_overflow = false;
                            bool found         = is_next
                                                 ? resolve_include_next_ex(current_file, inc_name, quoted,
                                                                           workspace_root, relative_base,
                                                                           quote_dirs, quote_dir_count,
                                                                           include_dirs, include_dir_count,
                                                                           resolved, sizeof(resolved),
                                                                           &path_overflow, pc)
                                                 : resolve_include_ex(current_file, inc_name, quoted,
                                                                      workspace_root, relative_base,
                                                                      chain_dirs, chain_count,
                                                                      quote_dirs, quote_dir_count,
                                                                      include_dirs, include_dir_count,
                                                                      resolved, sizeof(resolved),
                                                                      &path_overflow, pc);
                            if (inc_name != stack_inc) {
                                free(inc_name);
                            }

                            if (found) {
                                if (!pq_push(queue, resolved)) {
                                    status = FCI_ERR_NOMEM;
                                    break;
                                }
                            } else if (path_overflow) {
                                status = FCI_ERR_LIMIT;
                                break;
                            } else if (!quoted) {
                                (*unresolved_sys)++;
                            }
                        }
                    } else if (k < logic_len &&
                               !(logic_line[k] == '/' && k + 1U < logic_len && logic_line[k + 1U] == '/')) {
                        /* Macro/computed include operand (e.g. #include HEADER_MACRO) */
                        if (has_computed_include != NULL) {
                            *has_computed_include = true;
                        }
                        record_computed_operand(logic_line, logic_len, k, computed_macros,
                                                computed_opaque);
                    }
                } else {
                    /* __has_include / __has_embed may appear in #if, #elif and
                     * macro definitions; their literal operands are real inputs. */
                    fci_status_t has_st = scan_has_include_ops(
                        logic_line, logic_len, k, current_file, workspace_root, relative_base,
                        chain_dirs, chain_count,
                        quote_dirs, quote_dir_count, include_dirs, include_dir_count,
                        queue, unresolved_sys, has_computed_include,
                        computed_macros, computed_opaque, pc);
                    if (has_st != FCI_OK) {
                        status = has_st;
                        break;
                    }
                }
            }
        }

        update_c_comments(logic_line, logic_len, &in_block_comment);
    }

    free(splice_buf);
    return status;
}

/* Scan GAS / NASM / MASM assembly sources (.include, .incbin, %include, INCLUDE) */
static fci_status_t asm_add_include(const uint8_t *name_src, size_t nlen,
                                    const char *current_file,
                                    const char *workspace_root, const char *relative_base,
                                    const char *const *search_dirs, size_t search_dir_count,
                                    path_queue_t *queue, size_t *unresolved_sys,
                                    dep_probe_cache_t *pc) {
    if (name_src == NULL || nlen == 0U) {
        return FCI_OK;
    }
    if (nlen >= FCI_DEP_MAX_INCLUDE_LEN) {
        return FCI_ERR_LIMIT;
    }
    char  stack_inc[512];
    char *inc_name = (nlen < sizeof(stack_inc))
                     ? stack_inc
                     : (char *)malloc(nlen + 1U);
    if (inc_name == NULL) {
        return FCI_ERR_NOMEM;
    }
    memcpy(inc_name, name_src, nlen);
    inc_name[nlen] = '\0';

    char resolved[FCI_MAX_PATH];
    bool path_overflow = false;
    bool found = false;

    if (is_abs_path_str(inc_name)) {
        if (try_resolve_join_norm(NULL, inc_name, resolved,
                                  sizeof(resolved), &path_overflow, pc)) {
            if (!pq_push(queue, resolved)) {
                if (inc_name != stack_inc) free(inc_name);
                return FCI_ERR_NOMEM;
            }
            found = true;
        }
    } else {
        /* GAS/NASM resolve .include/.incbin against the assembler working
         * directory and its -I paths; MASM also searches the including file's
         * directory. Hash every existing candidate so the chosen convention
         * cannot leave a stale object. */
        char asm_cur_dir[FCI_MAX_PATH];
        dir_of_path(current_file, asm_cur_dir, sizeof(asm_cur_dir));
        for (size_t ci = 0U; ci < search_dir_count + 3U; ++ci) {
            const char *base;
            if (ci == 0U) {
                base = (relative_base != NULL && relative_base[0] != '\0')
                       ? relative_base : ".";
            } else if (ci == 1U) {
                base = asm_cur_dir;
            } else if (ci == 2U) {
                base = workspace_root;
            } else {
                base = search_dirs[ci - 3U];
            }
            if (base == NULL || base[0] == '\0') continue;
            if (try_resolve_in_dir(base, inc_name, workspace_root,
                                   relative_base, resolved,
                                   sizeof(resolved), &path_overflow, pc)) {
                if (!pq_push(queue, resolved)) {
                    if (inc_name != stack_inc) free(inc_name);
                    return FCI_ERR_NOMEM;
                }
                found = true;
            }
            if (path_overflow) break;
        }
    }
    if (inc_name != stack_inc) {
        free(inc_name);
    }
    if (path_overflow) {
        return FCI_ERR_LIMIT;
    }
    if (!found) {
        (*unresolved_sys)++;
    }
    return FCI_OK;
}

/* Scan GAS / NASM / MASM assembly sources (.include, .incbin, %include,
 * INCLUDE, incbin), including directives following labels or multiple
 * statements on one line. Computed/unparseable operands mark the scan opaque. */
static fci_status_t scan_asm_buffer(const uint8_t *buf, size_t len,
                                    const char *current_file,
                                    const char *workspace_root, const char *relative_base,
                                    const char *const *search_dirs, size_t search_dir_count,
                                    path_queue_t *queue,
                                    size_t *unresolved_sys,
                                    bool *opaque,
                                    dep_probe_cache_t *pc) {
    size_t pos = 0U;
    while (pos < len) {
        size_t         nl_off   = fci_find_byte(buf + pos, len - pos, '\n');
        size_t         line_end = pos + nl_off;
        size_t         line_len = nl_off;
        const uint8_t *line     = buf + pos;

        if (line_len > 0 && line[line_len - 1U] == '\r') {
            line_len--;
        }

        size_t k         = 0U;
        bool   stmt_st   = true;
        while (k < line_len) {
            while (k < line_len && (line[k] == ' ' || line[k] == '\t')) k++;
            if (k >= line_len) break;
            uint8_t c = line[k];
            if (c == (uint8_t)'#') break;
            if (c == (uint8_t)'/' && k + 1U < line_len && line[k + 1U] == (uint8_t)'/') {
                break;
            }
            if (c == (uint8_t)';') {
                size_t j = k + 1U;
                while (j < line_len && (line[j] == ' ' || line[j] == '\t')) j++;
                if (j >= line_len) break;
                uint8_t nc = line[j];
                bool next_stmt = (nc == (uint8_t)'.' || nc == (uint8_t)'%' ||
                                  dep_ascii_istarts(line + j, line_len - j, "include") ||
                                  dep_ascii_istarts(line + j, line_len - j, "incbin"));
                if (!next_stmt && (is_ident_char(nc) || nc == (uint8_t)'.' ||
                                   nc == (uint8_t)'$' || nc == (uint8_t)'@')) {
                    size_t t = j;
                    while (t < line_len && (is_ident_char(line[t]) || line[t] == (uint8_t)'.' ||
                                            line[t] == (uint8_t)'$' || line[t] == (uint8_t)'@')) {
                        t++;
                    }
                    if (t < line_len && line[t] == (uint8_t)':') next_stmt = true;
                }
                if (!next_stmt) break; /* MASM/NASM comment */
                k       = j;
                stmt_st = true;
                continue;
            }
            if (c == (uint8_t)'"' || c == (uint8_t)'\'') {
                uint8_t q = c;
                size_t  j = k + 1U;
                bool    closed = false;
                while (j < line_len) {
                    if (line[j] == q) {
                        j++;
                        closed = true;
                        break;
                    }
                    j++;
                }
                if (!closed) {
                    if (opaque != NULL) *opaque = true;
                    break;
                }
                k       = j;
                stmt_st = false;
                continue;
            }
            /* Optional label `name:` (possibly dot-prefixed) before a directive. */
            if (is_ident_char(line[k]) || line[k] == (uint8_t)'.' ||
                line[k] == (uint8_t)'$' || line[k] == (uint8_t)'@') {
                size_t j = k;
                while (j < line_len && (is_ident_char(line[j]) || line[j] == (uint8_t)'.' ||
                                        line[j] == (uint8_t)'$' || line[j] == (uint8_t)'@')) {
                    j++;
                }
                if (j > k && j < line_len && line[j] == (uint8_t)':') {
                    k       = j + 1U;
                    stmt_st = true;
                    continue;
                }
            }

            size_t dlen    = 0U;
            bool   matched = false;
            if (line[k] == (uint8_t)'.') {
                if (dep_ascii_istarts(line + k, line_len - k, ".include") &&
                    (k + 8U == line_len ||
                     line[k + 8U] == (uint8_t)' ' || line[k + 8U] == (uint8_t)'\t' ||
                     line[k + 8U] == (uint8_t)';' || line[k + 8U] == (uint8_t)'"' ||
                     line[k + 8U] == (uint8_t)'\'')) {
                    dlen    = 8U;
                    matched = true;
                } else if (dep_ascii_istarts(line + k, line_len - k, ".incbin") &&
                           (k + 7U == line_len ||
                            line[k + 7U] == (uint8_t)' ' || line[k + 7U] == (uint8_t)'\t' ||
                            line[k + 7U] == (uint8_t)';' || line[k + 7U] == (uint8_t)'"' ||
                            line[k + 7U] == (uint8_t)'\'')) {
                    dlen    = 7U;
                    matched = true;
                }
            } else if (line[k] == (uint8_t)'%') {
                if (dep_ascii_istarts(line + k, line_len - k, "%include") &&
                    (k + 8U == line_len ||
                     line[k + 8U] == (uint8_t)' ' || line[k + 8U] == (uint8_t)'\t' ||
                     line[k + 8U] == (uint8_t)';' || line[k + 8U] == (uint8_t)'"' ||
                     line[k + 8U] == (uint8_t)'\'')) {
                    dlen    = 8U;
                    matched = true;
                } else if (dep_ascii_istarts(line + k, line_len - k, "%incbin") &&
                           (k + 7U == line_len ||
                            line[k + 7U] == (uint8_t)' ' || line[k + 7U] == (uint8_t)'\t' ||
                            line[k + 7U] == (uint8_t)';' || line[k + 7U] == (uint8_t)'"' ||
                            line[k + 7U] == (uint8_t)'\'')) {
                    dlen    = 7U;
                    matched = true;
                }
            } else if (stmt_st) {
                if (dep_ascii_istarts(line + k, line_len - k, "include") &&
                    (k + 7U == line_len ||
                     line[k + 7U] == (uint8_t)' ' || line[k + 7U] == (uint8_t)'\t' ||
                     line[k + 7U] == (uint8_t)';' || line[k + 7U] == (uint8_t)'"' ||
                     line[k + 7U] == (uint8_t)'\'')) {
                    dlen    = 7U;
                    matched = true;
                } else if (dep_ascii_istarts(line + k, line_len - k, "incbin") &&
                           (k + 6U == line_len ||
                            line[k + 6U] == (uint8_t)' ' || line[k + 6U] == (uint8_t)'\t' ||
                            line[k + 6U] == (uint8_t)';' || line[k + 6U] == (uint8_t)'"' ||
                            line[k + 6U] == (uint8_t)'\'')) {
                    dlen    = 6U;
                    matched = true;
                }
            }

            if (matched) {
                size_t p = k + dlen;
                while (p < line_len && (line[p] == ' ' || line[p] == '\t')) p++;
                if (p >= line_len || line[p] == (uint8_t)';' ||
                    line[p] == (uint8_t)'#' ||
                    (line[p] == (uint8_t)'/' && p + 1U < line_len &&
                     line[p + 1U] == (uint8_t)'/')) {
                    if (opaque != NULL) *opaque = true;
                    k       = p;
                    stmt_st = false;
                    continue;
                }
                const uint8_t *name_src = NULL;
                size_t         nlen     = 0U;
                bool           computed = false;
                if (line[p] == (uint8_t)'"' || line[p] == (uint8_t)'\'') {
                    uint8_t q = line[p++];
                    size_t  cpos = fci_find_byte(line + p, line_len - p, q);
                    if (cpos > 0U && cpos < line_len - p) {
                        name_src = line + p;
                        nlen     = cpos;
                        p += cpos + 1U;
                    } else {
                        if (opaque != NULL) *opaque = true;
                        k       = line_len;
                        stmt_st = false;
                        continue;
                    }
                } else {
                    size_t start = p;
                    while (p < line_len && line[p] != (uint8_t)' ' &&
                           line[p] != (uint8_t)'\t' && line[p] != (uint8_t)';' &&
                           line[p] != (uint8_t)'#' && line[p] != (uint8_t)',') {
                        p++;
                    }
                    if (p > start) {
                        name_src = line + start;
                        nlen     = p - start;
                        if (line[start] == (uint8_t)'%' || line[start] == (uint8_t)'!' ||
                            line[start] == (uint8_t)'$' || line[start] == (uint8_t)'@' ||
                            line[start] == (uint8_t)'<') {
                            computed = true;
                        }
                    } else {
                        computed = true;
                    }
                }
                if (computed && opaque != NULL) *opaque = true;
                if (nlen > 0U && name_src != NULL) {
                    fci_status_t ast = asm_add_include(name_src, nlen, current_file,
                                                       workspace_root, relative_base,
                                                       search_dirs, search_dir_count,
                                                       queue, unresolved_sys, pc);
                    if (ast != FCI_OK) {
                        return ast;
                    }
                }
                k       = p;
                stmt_st = false;
                continue;
            }

            /* Skip a non-directive token/statement chunk. */
            while (k < line_len && line[k] != (uint8_t)' ' && line[k] != (uint8_t)'\t' &&
                   line[k] != (uint8_t)';' && line[k] != (uint8_t)'"' &&
                   line[k] != (uint8_t)'\'') {
                k++;
            }
            if (k < line_len && (line[k] == (uint8_t)' ' || line[k] == (uint8_t)'\t')) {
                k++;
            }
            stmt_st = false;
        }
        pos = (line_end < len) ? (line_end + 1U) : len;
    }
    return FCI_OK;
}

typedef enum {
    RUST_TOK_EOF = 0,
    RUST_TOK_IDENT,
    RUST_TOK_STRING,
    RUST_TOK_PUNCT
} rust_tok_kind_t;

typedef struct {
    rust_tok_kind_t kind;
    const uint8_t  *start;
    size_t          len;
    const uint8_t  *str;
    size_t          str_len;
    bool            str_raw;
    bool            str_escape;
} rust_tok_t;

static bool rust_ident_start(uint8_t c) {
    return (c >= (uint8_t)'A' && c <= (uint8_t)'Z') ||
           (c >= (uint8_t)'a' && c <= (uint8_t)'z') ||
           c == (uint8_t)'_' || c >= 0x80U;
}

static bool rust_ident_cont(uint8_t c) {
    return rust_ident_start(c) || (c >= (uint8_t)'0' && c <= (uint8_t)'9');
}

static bool rust_tok_is(const rust_tok_t *t, const char *lit) {
    if (t->kind != RUST_TOK_IDENT) return false;
    size_t n = strlen(lit);
    return t->len == n && memcmp(t->start, lit, n) == 0;
}

static bool rust_tok_punct_is(const rust_tok_t *t, uint8_t ch) {
    return t->kind == RUST_TOK_PUNCT && t->len == 1U && t->start[0] == ch;
}

static bool rust_try_raw_string(const uint8_t *buf, size_t len, size_t pos,
                                size_t *end_out, const uint8_t **content_out,
                                size_t *content_len_out) {
    size_t p = pos;
    if (p < len && buf[p] == (uint8_t)'r') {
        p++;
    } else if (p + 1U < len &&
               (buf[p] == (uint8_t)'b' || buf[p] == (uint8_t)'c') &&
               buf[p + 1U] == (uint8_t)'r') {
        p += 2U;
    } else {
        return false;
    }
    size_t hashes = 0U;
    while (p < len && buf[p] == (uint8_t)'#') {
        hashes++;
        p++;
    }
    if (p >= len || buf[p] != (uint8_t)'"') return false;
    p++;
    size_t content_start = p;
    while (p < len) {
        if (buf[p] == (uint8_t)'"') {
            size_t h = 0U;
            while (h < hashes && p + 1U + h < len &&
                   buf[p + 1U + h] == (uint8_t)'#') {
                h++;
            }
            if (h == hashes) {
                *end_out         = p + 1U + hashes;
                *content_out     = buf + content_start;
                *content_len_out = p - content_start;
                return true;
            }
        }
        p++;
    }
    *end_out         = len;
    *content_out     = buf + content_start;
    *content_len_out = len - content_start;
    return true;
}

/* Tokenize just enough Rust to see macro calls, module declarations and
 * attributes across whitespace, newlines and (nested) comments. Comments,
 * string/char literals and raw strings are skipped as single tokens. */
static void rust_tok_next(const uint8_t *buf, size_t len, size_t *pos,
                          rust_tok_t *tok) {
    memset(tok, 0, sizeof(*tok));
    tok->kind = RUST_TOK_EOF;
    size_t p  = *pos;
    for (;;) {
        while (p < len &&
               (buf[p] == (uint8_t)' ' || buf[p] == (uint8_t)'\t' ||
                buf[p] == (uint8_t)'\r' || buf[p] == (uint8_t)'\n' ||
                buf[p] == (uint8_t)'\f' || buf[p] == (uint8_t)'\v')) {
            p++;
        }
        if (p + 1U < len && buf[p] == (uint8_t)'/' && buf[p + 1U] == (uint8_t)'/') {
            p += 2U;
            while (p < len && buf[p] != (uint8_t)'\n') p++;
            continue;
        }
        if (p + 1U < len && buf[p] == (uint8_t)'/' && buf[p + 1U] == (uint8_t)'*') {
            unsigned depth = 1U;
            p += 2U;
            while (p < len && depth > 0U) {
                if (p + 1U < len && buf[p] == (uint8_t)'/' &&
                    buf[p + 1U] == (uint8_t)'*') {
                    depth++;
                    p += 2U;
                } else if (p + 1U < len && buf[p] == (uint8_t)'*' &&
                           buf[p + 1U] == (uint8_t)'/') {
                    depth--;
                    p += 2U;
                } else {
                    p++;
                }
            }
            continue;
        }
        if (p >= len) {
            *pos      = len;
            tok->kind = RUST_TOK_EOF;
            return;
        }
        if (buf[p] == (uint8_t)'\'') {
            size_t limit  = (p + 16U < len) ? (p + 16U) : len;
            size_t q      = p + 1U;
            bool   closed = false;
            if (q < len && buf[q] == (uint8_t)'\\') {
                q += 2U;
                while (q < limit && buf[q] != (uint8_t)'\'' &&
                       buf[q] != (uint8_t)'\n' && buf[q] != (uint8_t)'\r') {
                    if (buf[q] == (uint8_t)'\\' && q + 1U < len) {
                        q += 2U;
                    } else {
                        q++;
                    }
                }
                if (q < limit && buf[q] == (uint8_t)'\'') {
                    q++;
                    closed = true;
                }
            } else {
                while (q < limit && buf[q] != (uint8_t)'\'' &&
                       buf[q] != (uint8_t)'\n' && buf[q] != (uint8_t)'\r') {
                    q++;
                }
                if (q > p + 1U && q < limit && buf[q] == (uint8_t)'\'') {
                    q++;
                    closed = true;
                }
            }
            if (closed) {
                p = q;
                continue; /* char literal: emit no tokens */
            }
        }
        break;
    }

    size_t         end     = 0U;
    const uint8_t *content = NULL;
    size_t         clen    = 0U;
    if (rust_try_raw_string(buf, len, p, &end, &content, &clen)) {
        tok->kind       = RUST_TOK_STRING;
        tok->start      = buf + p;
        tok->len        = end - p;
        tok->str        = content;
        tok->str_len    = clen;
        tok->str_raw    = true;
        tok->str_escape = false;
        *pos            = end;
        return;
    }
    if (buf[p] == (uint8_t)'"') {
        size_t q   = p + 1U;
        bool   esc = false;
        while (q < len) {
            uint8_t ch = buf[q];
            if (ch == (uint8_t)'\\') {
                esc = true;
                q++;
                if (q < len) q++;
                continue;
            }
            if (ch == (uint8_t)'"') {
                q++;
                break;
            }
            q++;
        }
        bool terminated = (q > p + 1U && buf[q - 1U] == (uint8_t)'"');
        tok->kind       = RUST_TOK_STRING;
        tok->start      = buf + p;
        tok->len        = q - p;
        tok->str        = buf + p + 1U;
        tok->str_len    = terminated ? (q - p - 2U) : (q - p - 1U);
        tok->str_raw    = false;
        tok->str_escape = esc;
        *pos            = q;
        return;
    }
    if (buf[p] == (uint8_t)'\'') {
        tok->kind  = RUST_TOK_PUNCT;
        tok->start = buf + p;
        tok->len   = 1U;
        *pos       = p + 1U;
        return;
    }
    if (rust_ident_start(buf[p])) {
        size_t q = p + 1U;
        while (q < len && rust_ident_cont(buf[q])) q++;
        tok->kind  = RUST_TOK_IDENT;
        tok->start = buf + p;
        tok->len   = q - p;
        *pos       = q;
        return;
    }
    tok->kind  = RUST_TOK_PUNCT;
    tok->start = buf + p;
    tok->len   = 1U;
    *pos       = p + 1U;
}

static int rust_hex_val(uint8_t c) {
    if (c >= (uint8_t)'0' && c <= (uint8_t)'9') return (int)(c - (uint8_t)'0');
    if (c >= (uint8_t)'a' && c <= (uint8_t)'f') return (int)(c - (uint8_t)'a') + 10;
    if (c >= (uint8_t)'A' && c <= (uint8_t)'F') return (int)(c - (uint8_t)'A') + 10;
    return -1;
}

static bool rust_tok_decode_string(const rust_tok_t *tok, char *out, size_t cap) {
    if (tok == NULL || tok->kind != RUST_TOK_STRING || out == NULL || cap == 0U) {
        return false;
    }
    if (tok->str_raw || !tok->str_escape) {
        if (tok->str_len >= cap) return false;
        if (tok->str_len > 0U && memchr(tok->str, 0, tok->str_len) != NULL) {
            return false;
        }
        if (tok->str_len > 0U) memcpy(out, tok->str, tok->str_len);
        out[tok->str_len] = '\0';
        return true;
    }
    size_t i = 0U;
    size_t o = 0U;
    while (i < tok->str_len) {
        uint8_t c = tok->str[i++];
        if (c == 0U) return false;
        if (c != (uint8_t)'\\') {
            if (o + 1U >= cap) return false;
            out[o++] = (char)c;
            continue;
        }
        if (i >= tok->str_len) return false;
        uint8_t e = tok->str[i++];
        uint8_t decoded;
        switch (e) {
            case '\\': decoded = (uint8_t)'\\'; break;
            case '"':  decoded = (uint8_t)'"';  break;
            case '\'': decoded = (uint8_t)'\''; break;
            case 'n':  decoded = (uint8_t)'\n'; break;
            case 'r':  decoded = (uint8_t)'\r'; break;
            case 't':  decoded = (uint8_t)'\t'; break;
            case '0':  decoded = 0U;            break;
            case 'x': {
                if (i + 1U >= tok->str_len) return false;
                int hi = rust_hex_val(tok->str[i]);
                int lo = rust_hex_val(tok->str[i + 1U]);
                if (hi < 0 || lo < 0) return false;
                decoded = (uint8_t)(((unsigned)hi << 4U) | (unsigned)lo);
                i += 2U;
                break;
            }
            case '\n': {
                while (i < tok->str_len &&
                       (tok->str[i] == (uint8_t)' ' || tok->str[i] == (uint8_t)'\t' ||
                        tok->str[i] == (uint8_t)'\r' || tok->str[i] == (uint8_t)'\n')) {
                    i++;
                }
                continue;
            }
            case '\r': {
                if (i < tok->str_len && tok->str[i] == (uint8_t)'\n') i++;
                while (i < tok->str_len &&
                       (tok->str[i] == (uint8_t)' ' || tok->str[i] == (uint8_t)'\t' ||
                        tok->str[i] == (uint8_t)'\r' || tok->str[i] == (uint8_t)'\n')) {
                    i++;
                }
                continue;
            }
            default: return false;
        }
        if (decoded == 0U) return false;
        if (o + 1U >= cap) return false;
        out[o++] = (char)decoded;
    }
    out[o] = '\0';
    return true;
}

static void rust_env_name_add(fci_str_list_t *names, bool *opaque,
                              const char *name, size_t len) {
    if (names == NULL || opaque == NULL || *opaque) return;
    if (len == 0U || len >= 256U) {
        *opaque = true;
        return;
    }
    char copy[256];
    memcpy(copy, name, len);
    copy[len] = '\0';
    for (size_t i = 0U; i < len; ++i) {
        unsigned char c = (unsigned char)copy[i];
        if (c < 0x20U || c == 0x7FU || c == '=') {
            *opaque = true;
            return;
        }
    }
    for (size_t i = 0U; i < names->count; ++i) {
        if (strcmp(names->paths[i], copy) == 0) return;
    }
    if (fci_str_list_push(names, copy) != FCI_OK) *opaque = true;
}

/* Collect literal env!/option_env! reads and include/include_str/include_bytes
 * literal paths from a Rust source. A non-literal macro operand marks the
 * scan opaque so the caller compiles uncached instead of guessing. */
static void scan_rust_macros_buffer(const uint8_t *buf, size_t len,
                                    const char *current_file,
                                    const char *workspace_root,
                                    const char *cur_dir,
                                    const char *const *search_dirs, size_t search_dir_count,
                                    path_queue_t *queue,
                                    fci_str_list_t *env_names, bool *env_opaque) {
    size_t pos = 0U;
    for (;;) {
        rust_tok_t tok;
        rust_tok_next(buf, len, &pos, &tok);
        if (tok.kind == RUST_TOK_EOF) break;
        if (tok.kind != RUST_TOK_IDENT) continue;
        bool is_env = rust_tok_is(&tok, "env") || rust_tok_is(&tok, "option_env");
        bool is_inc = rust_tok_is(&tok, "include") || rust_tok_is(&tok, "include_str") ||
                      rust_tok_is(&tok, "include_bytes");
        if (!is_env && !is_inc) continue;

        size_t     look = pos;
        rust_tok_t bang;
        rust_tok_t open;
        rust_tok_t arg;
        rust_tok_next(buf, len, &look, &bang);
        if (!rust_tok_punct_is(&bang, (uint8_t)'!')) continue;
        rust_tok_next(buf, len, &look, &open);
        if (!rust_tok_punct_is(&open, (uint8_t)'(') &&
            !rust_tok_punct_is(&open, (uint8_t)'[') &&
            !rust_tok_punct_is(&open, (uint8_t)'{')) {
            *env_opaque = true;
            continue;
        }
        rust_tok_next(buf, len, &look, &arg);
        char lit[FCI_MAX_PATH];
        if (arg.kind == RUST_TOK_STRING &&
            rust_tok_decode_string(&arg, lit, sizeof(lit))) {
            if (is_env) {
                rust_env_name_add(env_names, env_opaque, lit, strlen(lit));
            } else {
                char resolved[FCI_MAX_PATH];
                if (!try_enqueue_file(cur_dir, lit, queue)) {
                    if (resolve_include(current_file, lit, true, workspace_root,
                                        search_dirs, search_dir_count, resolved,
                                        sizeof(resolved))) {
                        (void)pq_push(queue, resolved);
                    }
                }
            }
        } else {
            *env_opaque = true;
        }
    }
}

static void scan_rust_mods_buffer(const uint8_t *buf, size_t len,
                                  const char *current_file,
                                  const char *workspace_root,
                                  const char *cur_dir, const char *cur_stem,
                                  bool is_root_mod,
                                  const char *const *search_dirs, size_t search_dir_count,
                                  path_queue_t *queue, size_t *unresolved_sys,
                                  bool *opaque) {
    char     pending_path[512];
    pending_path[0] = '\0';
    char     inline_names[64][128];
    unsigned frame_brace[64];
    unsigned inline_count = 0U;
    unsigned brace_depth  = 0U;
    size_t   pos          = 0U;
    for (;;) {
        rust_tok_t tok;
        rust_tok_next(buf, len, &pos, &tok);
        if (tok.kind == RUST_TOK_EOF) break;
        if (rust_tok_punct_is(&tok, (uint8_t)'#')) {
            size_t     p = pos;
            rust_tok_t t;
            rust_tok_next(buf, len, &p, &t);
            if (rust_tok_punct_is(&t, (uint8_t)'!')) continue; /* inner attr */
            if (!rust_tok_punct_is(&t, (uint8_t)'[')) continue;
            unsigned depth = 1U;
            while (depth > 0U) {
                rust_tok_next(buf, len, &p, &t);
                if (t.kind == RUST_TOK_EOF) break;
                if (rust_tok_punct_is(&t, (uint8_t)'[')) {
                    depth++;
                } else if (rust_tok_punct_is(&t, (uint8_t)']')) {
                    depth--;
                } else if (rust_tok_is(&t, "path")) {
                    size_t     q = p;
                    rust_tok_t eq;
                    rust_tok_t val;
                    rust_tok_next(buf, len, &q, &eq);
                    rust_tok_next(buf, len, &q, &val);
                    if (rust_tok_punct_is(&eq, (uint8_t)'=') &&
                        val.kind == RUST_TOK_STRING) {
                        char attr[sizeof(pending_path)];
                        pending_path[0] = '\0';
                        if (rust_tok_decode_string(&val, attr, sizeof(attr)) &&
                            attr[0] != '\0') {
                            (void)snprintf(pending_path, sizeof(pending_path), "%s", attr);
                        }
                        p = q;
                    }
                }
            }
            pos = p;
            continue;
        }
        if (rust_tok_punct_is(&tok, (uint8_t)'{')) {
            brace_depth++;
            continue;
        }
        if (rust_tok_punct_is(&tok, (uint8_t)'}')) {
            if (inline_count > 0U && frame_brace[inline_count - 1U] == brace_depth) {
                inline_count--;
            }
            if (brace_depth > 0U) brace_depth--;
            continue;
        }
        if (!rust_tok_is(&tok, "mod")) {
            if (rust_tok_is(&tok, "fn") || rust_tok_is(&tok, "struct") ||
                rust_tok_is(&tok, "enum") || rust_tok_is(&tok, "union") ||
                rust_tok_is(&tok, "trait") || rust_tok_is(&tok, "impl") ||
                rust_tok_is(&tok, "type") || rust_tok_is(&tok, "const") ||
                rust_tok_is(&tok, "static") || rust_tok_is(&tok, "use") ||
                rust_tok_is(&tok, "extern") || rust_tok_is(&tok, "macro_rules")) {
                pending_path[0] = '\0';
            }
            continue;
        }

        size_t     p = pos;
        rust_tok_t name;
        rust_tok_t semi;
        rust_tok_next(buf, len, &p, &name);
        if (name.kind != RUST_TOK_IDENT || name.len == 0U || name.len >= 128U) {
            pending_path[0] = '\0';
            continue;
        }
        rust_tok_next(buf, len, &p, &semi);
        char mod_name[128];
        memcpy(mod_name, name.start, name.len);
        mod_name[name.len] = '\0';
        if (rust_tok_punct_is(&semi, (uint8_t)'{')) {
            /* Inline module: its external child modules resolve beneath the
             * nested inline path (e.g. lib.rs `mod foo { mod bar; }` ->
             * foo/bar.rs or foo/bar/mod.rs). */
            if (pending_path[0] != '\0' && opaque != NULL) *opaque = true;
            pending_path[0] = '\0';
            brace_depth++;
            if (inline_count >= 64U) {
                if (opaque != NULL) *opaque = true;
            } else {
                memcpy(inline_names[inline_count], mod_name, strlen(mod_name) + 1U);
                frame_brace[inline_count] = brace_depth;
                inline_count++;
            }
            pos = p;
            continue;
        }
        if (!rust_tok_punct_is(&semi, (uint8_t)';')) {
            pending_path[0] = '\0';
            if (opaque != NULL) *opaque = true;
            pos = p;
            continue;
        }

        char prefix[1024];
        prefix[0] = '\0';
        bool prefix_ok = true;
        if (!is_root_mod) {
            int pn = snprintf(prefix, sizeof(prefix), "%s", cur_stem);
            if (pn <= 0 || (size_t)pn >= sizeof(prefix)) prefix_ok = false;
        }
        for (unsigned in = 0U; in < inline_count && prefix_ok; ++in) {
            size_t pl = strlen(prefix);
            int    pn = snprintf(prefix + pl, sizeof(prefix) - pl, "%s%s",
                                 (pl > 0U) ? "/" : "", inline_names[in]);
            if (pn <= 0 || (size_t)pn >= sizeof(prefix) - pl) prefix_ok = false;
        }
        if (!prefix_ok && opaque != NULL) *opaque = true;

        bool found = false;
        if (pending_path[0] != '\0') {
            if (prefix_ok && prefix[0] != '\0') {
                char sub_attr[1600];
                (void)snprintf(sub_attr, sizeof(sub_attr), "%s/%s", prefix, pending_path);
                found = try_enqueue_file(cur_dir, sub_attr, queue);
            }
            if (!found) {
                found = try_enqueue_file(cur_dir, pending_path, queue);
            }
            if (!found) {
                char resolved[FCI_MAX_PATH];
                if (resolve_include(current_file, pending_path, true,
                                    workspace_root, search_dirs, search_dir_count,
                                    resolved, sizeof(resolved))) {
                    (void)pq_push(queue, resolved);
                    found = true;
                }
            }
            if (!found && opaque != NULL) *opaque = true;
            pending_path[0] = '\0';
        }
        if (!found && prefix_ok) {
            char rel1[1800];
            char rel2[1800];
            if (prefix[0] != '\0') {
                (void)snprintf(rel1, sizeof(rel1), "%s/%s.rs", prefix, mod_name);
                (void)snprintf(rel2, sizeof(rel2), "%s/%s/mod.rs", prefix, mod_name);
                found = try_enqueue_file(cur_dir, rel1, queue) ||
                        try_enqueue_file(cur_dir, rel2, queue);
            } else {
                (void)snprintf(rel1, sizeof(rel1), "%s.rs", mod_name);
                (void)snprintf(rel2, sizeof(rel2), "%s/mod.rs", mod_name);
                found = try_enqueue_file(cur_dir, rel1, queue) ||
                        try_enqueue_file(cur_dir, rel2, queue);
            }
            if (!found && !is_root_mod && inline_count == 0U) {
                /* Preserve fallback for legacy non-root sibling layout. */
                char rel3[512];
                char rel4[512];
                (void)snprintf(rel3, sizeof(rel3), "%s.rs", mod_name);
                (void)snprintf(rel4, sizeof(rel4), "%s/mod.rs", mod_name);
                found = try_enqueue_file(cur_dir, rel3, queue) ||
                        try_enqueue_file(cur_dir, rel4, queue);
                (void)snprintf(rel1, sizeof(rel1), "%s", rel3);
            }
            if (!found) {
                char resolved[FCI_MAX_PATH];
                if (resolve_include(current_file, rel1, false,
                                    workspace_root, search_dirs, search_dir_count,
                                    resolved, sizeof(resolved))) {
                    (void)pq_push(queue, resolved);
                    found = true;
                }
            }
        }
        if (!found) {
            (*unresolved_sys)++;
            if (opaque != NULL) *opaque = true;
        }
        pos = p;
    }
    if (brace_depth != 0U || inline_count != 0U) {
        if (opaque != NULL) *opaque = true;
    }
}

/* Scan Rust sources: mod foo;, #[path = "..."], include!, include_str!,
 * include_bytes!, env! and option_env!. Token-based so whitespace, newlines
 * and comments between tokens do not hide dependencies or env reads. */
static void scan_rust_buffer(const uint8_t *buf, size_t len,
                             const char *current_file,
                             const char *workspace_root,
                             const char *const *search_dirs, size_t search_dir_count,
                             path_queue_t *queue,
                             size_t *unresolved_sys,
                             fci_str_list_t *env_names, bool *env_opaque,
                             bool *opaque) {
    char cur_dir[FCI_MAX_PATH];
    char cur_stem[256];
    dir_of_path(current_file, cur_dir, sizeof(cur_dir));
    file_stem_of(current_file, cur_stem, sizeof(cur_stem));
    bool is_root_mod = (strcmp(cur_stem, "lib") == 0 ||
                        strcmp(cur_stem, "main") == 0 ||
                        strcmp(cur_stem, "mod") == 0);
    scan_rust_macros_buffer(buf, len, current_file, workspace_root, cur_dir,
                            search_dirs, search_dir_count, queue,
                            env_names, env_opaque);
    scan_rust_mods_buffer(buf, len, current_file, workspace_root, cur_dir, cur_stem,
                          is_root_mod, search_dirs, search_dir_count,
                          queue, unresolved_sys, opaque);
}

/* Resolve a Go package import path against workspace/search dirs */
static void resolve_go_import(const char *pkg, bool include_tests,
                              const char *workspace_root,
                              const char *const *search_dirs, size_t search_dir_count,
                              dep_set_t *visited_dirs, path_queue_t *queue,
                              size_t *unresolved_sys, bool *opaque) {
    char cand[FCI_MAX_PATH];
    bool found = false;

    /* Try exact relative path and progressively stripped module prefixes
     * (e.g. github.com/u/r/pkg -> pkg) until no slash remains. */
    const char *sub = pkg;
    for (int depth = 0; depth < 64 && sub != NULL && *sub != '\0' && !found; ++depth) {
        if (workspace_root != NULL && workspace_root[0] != '\0') {
            if (fci_path_join(cand, sizeof(cand), workspace_root, sub) == FCI_OK &&
                fci_is_dir(cand)) {
                enqueue_dir_siblings(cand, ".go", !include_tests, NULL, visited_dirs, queue,
                                     opaque);
                found = true;
                break;
            }
        }
        for (size_t i = 0; i < search_dir_count && !found; ++i) {
            char base[FCI_MAX_PATH];
            if (resolve_search_base(search_dirs[i], workspace_root, base, sizeof(base)) &&
                fci_path_join(cand, sizeof(cand), base, sub) == FCI_OK &&
                fci_is_dir(cand)) {
                enqueue_dir_siblings(cand, ".go", !include_tests, NULL, visited_dirs, queue,
                                     opaque);
                found = true;
            }
        }
        const char *slash = strchr(sub, '/');
        sub               = (slash != NULL) ? (slash + 1) : NULL;
    }

    if (!found) {
        (*unresolved_sys)++;
    }
}

static void go_skip_ws_comments(const uint8_t *buf, size_t len, size_t *pos) {
    size_t p = *pos;
    for (;;) {
        while (p < len && (buf[p] == ' ' || buf[p] == '\t' || buf[p] == '\r' ||
                           buf[p] == '\n' || buf[p] == '\f' || buf[p] == '\v')) {
            p++;
        }
        if (p + 1U < len && buf[p] == '/' && buf[p + 1U] == '/') {
            p += 2U;
            while (p < len && buf[p] != '\n') p++;
            continue;
        }
        if (p + 1U < len && buf[p] == '/' && buf[p + 1U] == '*') {
            p += 2U;
            while (p + 1U < len && !(buf[p] == '*' && buf[p + 1U] == '/')) p++;
            p = (p + 1U < len) ? (p + 2U) : len;
            continue;
        }
        break;
    }
    *pos = p;
}

/* Decode a Go interpreted or raw string literal starting at *pos. */
static bool go_read_string_literal(const uint8_t *buf, size_t len, size_t *pos,
                                   char *out, size_t out_cap, bool *opaque) {
    if (*pos >= len) return false;
    uint8_t quote = buf[*pos];
    if (quote != (uint8_t)'"' && quote != (uint8_t)'`') return false;
    size_t p = *pos + 1U;
    size_t o = 0U;
    while (p < len) {
        uint8_t c = buf[p++];
        if (c == quote) {
            out[o] = '\0';
            *pos = p;
            return true;
        }
        if (quote == (uint8_t)'"' && c == (uint8_t)'\\') {
            if (p >= len) {
                if (opaque != NULL) *opaque = true;
                return false;
            }
            uint8_t e = buf[p++];
            if (e == (uint8_t)'\\' || e == (uint8_t)'"' || e == (uint8_t)'\'') c = e;
            else if (e == (uint8_t)'n') c = (uint8_t)'\n';
            else if (e == (uint8_t)'r') c = (uint8_t)'\r';
            else if (e == (uint8_t)'t') c = (uint8_t)'\t';
            else if (e == (uint8_t)'a') c = (uint8_t)'\a';
            else if (e == (uint8_t)'b') c = (uint8_t)'\b';
            else if (e == (uint8_t)'f') c = (uint8_t)'\f';
            else if (e == (uint8_t)'v') c = (uint8_t)'\v';
            else {
                if (opaque != NULL) *opaque = true;
                return false;
            }
        } else if (quote == (uint8_t)'"' && (c == (uint8_t)'\n' || c == 0U)) {
            if (opaque != NULL) *opaque = true;
            return false;
        }
        if (o + 1U >= out_cap) {
            if (opaque != NULL) *opaque = true;
            return false;
        }
        out[o++] = (char)c;
    }
    if (opaque != NULL) *opaque = true;
    return false;
}

/* Scan all Go import declarations token-wise: handles import blocks with multiple
 * specs on one line, aliases, comments, and interpreted/raw string path literals. */
static void scan_go_imports(const uint8_t *buf, size_t len,
                            bool include_tests,
                            const char *workspace_root,
                            const char *const *search_dirs, size_t search_dir_count,
                            dep_set_t *visited_dirs, path_queue_t *queue,
                            size_t *unresolved_sys, bool *opaque) {
    size_t p = 0U;
    while (p < len) {
        uint8_t c = buf[p];
        if (c == (uint8_t)'/' && p + 1U < len && buf[p + 1U] == (uint8_t)'/') {
            p += 2U;
            while (p < len && buf[p] != (uint8_t)'\n') p++;
            continue;
        }
        if (c == (uint8_t)'/' && p + 1U < len && buf[p + 1U] == (uint8_t)'*') {
            p += 2U;
            while (p + 1U < len && !(buf[p] == (uint8_t)'*' && buf[p + 1U] == (uint8_t)'/')) p++;
            p = (p + 1U < len) ? (p + 2U) : len;
            continue;
        }
        if (c == (uint8_t)'"' || c == (uint8_t)'\'' || c == (uint8_t)'`') {
            uint8_t q = c;
            p++;
            while (p < len) {
                if (q != (uint8_t)'`' && buf[p] == (uint8_t)'\\') {
                    p = (p + 1U < len) ? (p + 2U) : len;
                    continue;
                }
                if (buf[p] == q) {
                    p++;
                    break;
                }
                p++;
            }
            continue;
        }
        if (!is_ident_char(c)) {
            p++;
            continue;
        }
        size_t s0 = p;
        while (p < len && is_ident_char(buf[p])) p++;
        if (!(p - s0 == 6U && memcmp(buf + s0, "import", 6U) == 0)) continue;

        go_skip_ws_comments(buf, len, &p);
        if (p >= len) break;
        if (buf[p] == (uint8_t)'(') {
            p++;
            while (p < len) {
                go_skip_ws_comments(buf, len, &p);
                if (p >= len) break;
                if (buf[p] == (uint8_t)')') {
                    p++;
                    break;
                }
                if (buf[p] == (uint8_t)'"' || buf[p] == (uint8_t)'`') {
                    char path[512];
                    bool opq = false;
                    size_t q0 = p;
                    if (go_read_string_literal(buf, len, &p, path, sizeof(path), &opq)) {
                        resolve_go_import(path, include_tests, workspace_root,
                                          search_dirs, search_dir_count,
                                          visited_dirs, queue, unresolved_sys, opaque);
                    } else {
                        if (opq && opaque != NULL) *opaque = true;
                        if (p <= q0) p = q0 + 1U;
                    }
                    continue;
                }
                p++;
            }
            continue;
        }
        /* Single import declaration: optional alias then a string literal. */
        while (p < len) {
            go_skip_ws_comments(buf, len, &p);
            if (p >= len) break;
            uint8_t ch = buf[p];
            if (ch == (uint8_t)'"' || ch == (uint8_t)'`') {
                char path[512];
                bool opq = false;
                size_t q0 = p;
                if (go_read_string_literal(buf, len, &p, path, sizeof(path), &opq)) {
                    resolve_go_import(path, include_tests, workspace_root,
                                      search_dirs, search_dir_count,
                                      visited_dirs, queue, unresolved_sys, opaque);
                } else {
                    if (opq && opaque != NULL) *opaque = true;
                    if (p <= q0) p = q0 + 1U;
                }
                break;
            }
            if (ch == (uint8_t)';') {
                p++;
                break;
            }
            if (ch == (uint8_t)'.' || ch == (uint8_t)'_' || is_ident_char(ch)) {
                p++;
                while (p < len && is_ident_char(buf[p])) p++;
                continue;
            }
            break;
        }
    }
}

static void go_process_embed(const uint8_t *line, size_t line_len, size_t k,
                             const char *cur_dir, path_queue_t *queue,
                             size_t *unresolved_sys, bool *opaque) {
    size_t p = k + 10U;
    bool any = false;
    while (p < line_len) {
        while (p < line_len && (line[p] == ' ' || line[p] == '\t')) p++;
        if (p >= line_len) break;
        any = true;
        char pat[512];
        bool opq = false;
        if (line[p] == (uint8_t)'"' || line[p] == (uint8_t)'`') {
            size_t q0 = p;
            if (!go_read_string_literal(line, line_len, &p, pat, sizeof(pat), &opq)) {
                if (opaque != NULL) *opaque = true;
                if (p <= q0) p = q0 + 1U;
                continue;
            }
        } else {
            size_t s0 = p;
            while (p < line_len && line[p] != ' ' && line[p] != '\t') p++;
            size_t plen = p - s0;
            if (plen == 0U || plen >= sizeof(pat)) {
                if (opaque != NULL) *opaque = true;
                continue;
            }
            memcpy(pat, line + s0, plen);
            pat[plen] = '\0';
        }
        const char *pat_resolve = pat;
        if (strncmp(pat_resolve, "all:", 4U) == 0) {
            pat_resolve += 4U; /* Go 1.18+ embeds hidden/_ files too; walk includes all. */
        }
        bool meta = (pat_resolve[0] == '\0' || pat_resolve[0] == '/');
        for (size_t i = 0U; pat_resolve[i] != '\0' && !meta; ++i) {
            if (pat_resolve[i] == '*' || pat_resolve[i] == '?' ||
                pat_resolve[i] == '[' || pat_resolve[i] == '\\') {
                meta = true;
            } else if (pat_resolve[i] == '.' && pat_resolve[i + 1U] == '.' &&
                       (pat_resolve[i + 2U] == '/' || pat_resolve[i + 2U] == '\0')) {
                meta = true;
            }
        }
        if (meta) {
            if (opaque != NULL) *opaque = true;
            continue;
        }
        if (try_enqueue_file(cur_dir, pat_resolve, queue)) {
            continue;
        }
        char dir_path[FCI_MAX_PATH];
        if (fci_path_join(dir_path, sizeof(dir_path), cur_dir, pat_resolve) == FCI_OK &&
            fci_is_dir(dir_path)) {
            fci_str_list_t files;
            memset(&files, 0, sizeof(files));
            fci_status_t wst = fci_walk_files_strict(dir_path, false, false, &files, NULL);
            if (wst == FCI_OK) {
                for (size_t i = 0U; i < files.count; ++i) {
                    const char *rel = files.paths[i];
                    if (rel != NULL && rel[0] != '\0') {
                        (void)try_enqueue_file(dir_path, rel, queue);
                    }
                }
            } else if (opaque != NULL) {
                *opaque = true;
            }
            fci_str_list_free(&files);
            continue;
        }
        if (unresolved_sys != NULL) (*unresolved_sys)++;
    }
    if (!any && opaque != NULL) *opaque = true;
}

/* Scan Go sources: same-package sibling .go files, import statements, and //go:embed */
static void scan_go_buffer(const uint8_t *buf, size_t len,
                           const char *current_file,
                           const char *workspace_root,
                           const char *const *search_dirs, size_t search_dir_count,
                           dep_set_t *visited_dirs, path_queue_t *queue,
                           size_t *unresolved_sys, bool *opaque) {
    bool is_test_file = dep_has_suffix(current_file, "_test.go");
    char cur_dir[FCI_MAX_PATH];
    dir_of_path(current_file, cur_dir, sizeof(cur_dir));
    enqueue_dir_siblings(cur_dir, ".go", !is_test_file, current_file, visited_dirs, queue,
                         opaque);
    scan_go_imports(buf, len, is_test_file, workspace_root, search_dirs,
                    search_dir_count, visited_dirs, queue, unresolved_sys, opaque);

    bool   in_block_comment = false;
    size_t pos              = 0;

    while (pos < len) {
        size_t         nl_off   = fci_find_byte(buf + pos, len - pos, '\n');
        size_t         line_end = pos + nl_off;
        size_t         line_len = nl_off;
        const uint8_t *line     = buf + pos;

        if (line_len > 0 && line[line_len - 1U] == '\r') {
            line_len--;
        }

        if (!in_block_comment) {
            size_t k = 0;
            while (k < line_len && (line[k] == ' ' || line[k] == '\t')) {
                k++;
            }
            if (k + 10U < line_len && memcmp(line + k, "//go:embed", 10U) == 0 &&
                (line[k + 10U] == ' ' || line[k + 10U] == '\t')) {
                go_process_embed(line, line_len, k, cur_dir, queue,
                                 unresolved_sys, opaque);
            }
        }

        update_c_comments(line, line_len, &in_block_comment);
        pos = (line_end < len) ? (line_end + 1U) : len;
    }
}

static bool zig_read_string(const uint8_t *buf, size_t len, size_t *pos,
                            char *out, size_t out_cap, bool *opaque) {
    if (*pos >= len || buf[*pos] != (uint8_t)'"') return false;
    size_t p = *pos + 1U;
    size_t o = 0U;
    while (p < len) {
        uint8_t c = buf[p++];
        if (c == (uint8_t)'"') {
            out[o] = '\0';
            *pos = p;
            return true;
        }
        if (c == (uint8_t)'\\') {
            if (p >= len) {
                if (opaque != NULL) *opaque = true;
                return false;
            }
            uint8_t e = buf[p++];
            if (e == (uint8_t)'\\' || e == (uint8_t)'"' || e == (uint8_t)'\'') c = e;
            else if (e == (uint8_t)'n') c = (uint8_t)'\n';
            else if (e == (uint8_t)'r') c = (uint8_t)'\r';
            else if (e == (uint8_t)'t') c = (uint8_t)'\t';
            else {
                if (opaque != NULL) *opaque = true;
                return false;
            }
        } else if (c == 0U || c == (uint8_t)'\n' || c == (uint8_t)'\r') {
            if (opaque != NULL) *opaque = true;
            return false;
        }
        if (o + 1U >= out_cap) {
            if (opaque != NULL) *opaque = true;
            return false;
        }
        out[o++] = (char)c;
    }
    if (opaque != NULL) *opaque = true;
    return false;
}

static void zig_skip_ws_comments(const uint8_t *buf, size_t len, size_t *pos) {
    size_t p = *pos;
    for (;;) {
        while (p < len && (buf[p] == ' ' || buf[p] == '\t' || buf[p] == '\r' ||
                           buf[p] == '\n' || buf[p] == '\f' || buf[p] == '\v')) {
            p++;
        }
        if (p + 1U < len && buf[p] == '/' && buf[p + 1U] == '/') {
            p += 2U;
            while (p < len && buf[p] != '\n') p++;
            continue;
        }
        if (p + 1U < len && buf[p] == '/' && buf[p + 1U] == '*') {
            p += 2U;
            while (p + 1U < len && !(buf[p] == '*' && buf[p + 1U] == '/')) p++;
            p = (p + 1U < len) ? (p + 2U) : len;
            continue;
        }
        break;
    }
    *pos = p;
}

static bool zig_push_path(const uint8_t *buf, size_t len, size_t *p,
                          const char *current_file, const char *workspace_root,
                          const char *const *search_dirs, size_t search_dir_count,
                          path_queue_t *queue, size_t *unresolved_sys,
                          bool *opaque, bool is_c_header) {
    zig_skip_ws_comments(buf, len, p);
    if (*p >= len || buf[*p] != (uint8_t)'(') {
        if (opaque != NULL) *opaque = true;
        return false;
    }
    (*p)++;
    zig_skip_ws_comments(buf, len, p);
    char target[512];
    bool opq = false;
    size_t q0 = *p;
    if (!zig_read_string(buf, len, p, target, sizeof(target), &opq)) {
        if (opaque != NULL) *opaque = true;
        if (*p <= q0) *p = q0 + 1U;
        return false;
    }
    zig_skip_ws_comments(buf, len, p);
    if (*p < len && buf[*p] == (uint8_t)',') {
        (*p)++;
        zig_skip_ws_comments(buf, len, p);
    }
    if (*p >= len || buf[*p] != (uint8_t)')') {
        /* Computed/concatenated operand or extra argument: do not cache. */
        if (opaque != NULL) *opaque = true;
        return false;
    }
    (*p)++;
    char resolved[FCI_MAX_PATH];
    if (resolve_include(current_file, target, true,
                        workspace_root, search_dirs, search_dir_count,
                        resolved, sizeof(resolved))) {
        fci_lang_t saved = queue->cur_lang;
        if (is_c_header) queue->cur_lang = FCI_LANG_C;
        bool ok = pq_push(queue, resolved);
        queue->cur_lang = saved;
        return ok;
    }
    (*unresolved_sys)++;
    if (is_c_header && opaque != NULL) *opaque = true;
    return true;
}

/* Parse @cImport({ @cInclude("h"); ... }) including @cDefine/@cUndef. Literal
 * headers are resolved; any computed or unrecognized form marks the scan opaque. */
static void zig_parse_cimport(const uint8_t *buf, size_t len, size_t *pos_io,
                              const char *current_file, const char *workspace_root,
                              const char *const *search_dirs, size_t search_dir_count,
                              path_queue_t *queue, size_t *unresolved_sys,
                              bool *opaque) {
    size_t p = *pos_io;
    zig_skip_ws_comments(buf, len, &p);
    if (p >= len || buf[p] != (uint8_t)'(') {
        if (opaque != NULL) *opaque = true;
        *pos_io = p;
        return;
    }
    p++;
    zig_skip_ws_comments(buf, len, &p);
    if (p >= len || buf[p] != (uint8_t)'{') {
        /* Single-expression form `@cImport(@cInclude("h"))` with a literal
         * include can still be modeled; everything else stays opaque. */
        size_t after_open = p;
        bool   handled = false;
        if (p < len && buf[p] == (uint8_t)'@') {
            p++;
            size_t s0 = p;
            while (p < len && (isalnum(buf[p]) || buf[p] == (uint8_t)'_')) p++;
            size_t nlen = p - s0;
            if (nlen == 8U && memcmp(buf + s0, "cInclude", 8U) == 0) {
                if (zig_push_path(buf, len, &p, current_file, workspace_root,
                                  search_dirs, search_dir_count, queue,
                                  unresolved_sys, opaque, true)) {
                    zig_skip_ws_comments(buf, len, &p);
                    if (p < len && buf[p] == (uint8_t)')') {
                        p++;
                        handled = true;
                    }
                }
            }
        }
        if (handled) {
            *pos_io = p;
            return;
        }
        /* Leave the expression for the main scanner (which may still see a
         * nested @cInclude), but conservatively mark the scan opaque. */
        if (opaque != NULL) *opaque = true;
        *pos_io = after_open;
        return;
    }
    p++;
    unsigned depth = 1U;
    while (p < len && depth > 0U) {
        zig_skip_ws_comments(buf, len, &p);
        if (p >= len) break;
        uint8_t c = buf[p];
        if (c == (uint8_t)'}') {
            p++;
            depth--;
            continue;
        }
        if (c == (uint8_t)';' || c == (uint8_t)',') {
            p++;
            continue;
        }
        if (c == (uint8_t)'{') {
            depth++;
            p++;
            continue;
        }
        if (c != (uint8_t)'@') {
            if (opaque != NULL) *opaque = true;
            p++;
            continue;
        }
        p++;
        size_t s0 = p;
        while (p < len && (isalnum(buf[p]) || buf[p] == (uint8_t)'_')) p++;
        size_t nlen = p - s0;
        if (nlen == 8U && memcmp(buf + s0, "cInclude", 8U) == 0) {
            if (!zig_push_path(buf, len, &p, current_file, workspace_root,
                               search_dirs, search_dir_count, queue,
                               unresolved_sys, opaque, true)) {
                if (opaque != NULL) *opaque = true;
            }
            continue;
        }
        if ((nlen == 7U && memcmp(buf + s0, "cDefine", 7U) == 0) ||
            (nlen == 5U && memcmp(buf + s0, "cUndef", 5U) == 0)) {
            zig_skip_ws_comments(buf, len, &p);
            if (p >= len || buf[p] != (uint8_t)'(') {
                if (opaque != NULL) *opaque = true;
                continue;
            }
            p++;
            for (;;) {
                zig_skip_ws_comments(buf, len, &p);
                if (p < len && buf[p] == (uint8_t)')') {
                    p++;
                    break;
                }
                char tmp[512];
                bool qopq = false;
                size_t q0 = p;
                if (!zig_read_string(buf, len, &p, tmp, sizeof(tmp), &qopq)) {
                    if (opaque != NULL) *opaque = true;
                    if (p <= q0) p = q0 + 1U;
                    break;
                }
                zig_skip_ws_comments(buf, len, &p);
                if (p < len && buf[p] == (uint8_t)',') {
                    p++;
                    continue;
                }
                if (p < len && buf[p] == (uint8_t)')') {
                    p++;
                    break;
                }
                if (opaque != NULL) *opaque = true;
                break;
            }
            continue;
        }
        if (opaque != NULL) *opaque = true;
    }
    zig_skip_ws_comments(buf, len, &p);
    if (depth != 0U || p >= len || buf[p] != (uint8_t)')') {
        if (opaque != NULL) *opaque = true;
    } else {
        p++;
    }
    *pos_io = p;
}

/* Scan Zig sources: @import("..."), @embedFile("..."), @cImport/@cInclude.
 * Computed operands (e.g. @embedFile("a" ++ ".bin")) mark the scan opaque so
 * callers do not cache stale results. */
static void scan_zig_buffer(const uint8_t *buf, size_t len,
                            const char *current_file,
                            const char *workspace_root,
                            const char *const *search_dirs, size_t search_dir_count,
                            path_queue_t *queue,
                            size_t *unresolved_sys, bool *opaque) {
    size_t p = 0U;
    while (p < len) {
        uint8_t c = buf[p];
        if (c == (uint8_t)'/' && p + 1U < len && buf[p + 1U] == (uint8_t)'/') {
            p += 2U;
            while (p < len && buf[p] != (uint8_t)'\n') p++;
            continue;
        }
        if (c == (uint8_t)'/' && p + 1U < len && buf[p + 1U] == (uint8_t)'*') {
            p += 2U;
            while (p + 1U < len && !(buf[p] == (uint8_t)'*' && buf[p + 1U] == (uint8_t)'/')) p++;
            p = (p + 1U < len) ? (p + 2U) : len;
            continue;
        }
        if (c == (uint8_t)'"' || c == (uint8_t)'\'') {
            uint8_t q = c;
            p++;
            while (p < len) {
                if (buf[p] == (uint8_t)'\\') {
                    p = (p + 1U < len) ? (p + 2U) : len;
                    continue;
                }
                if (buf[p] == q) {
                    p++;
                    break;
                }
                p++;
            }
            continue;
        }
        if (c != (uint8_t)'@') {
            p++;
            continue;
        }
        p++;
        size_t s0 = p;
        while (p < len && (isalnum(buf[p]) || buf[p] == (uint8_t)'_')) p++;
        size_t nlen = p - s0;
        bool is_import = (nlen == 6U && memcmp(buf + s0, "import", 6U) == 0);
        bool is_embed  = (nlen == 9U && memcmp(buf + s0, "embedFile", 9U) == 0);
        bool is_cinc   = (nlen == 8U && memcmp(buf + s0, "cInclude", 8U) == 0);
        bool is_cimp   = (nlen == 7U && memcmp(buf + s0, "cImport", 7U) == 0);
        if (is_cimp) {
            zig_parse_cimport(buf, len, &p, current_file, workspace_root,
                              search_dirs, search_dir_count, queue,
                              unresolved_sys, opaque);
            continue;
        }
        if (!is_import && !is_embed && !is_cinc) continue;
        (void)zig_push_path(buf, len, &p, current_file, workspace_root,
                            search_dirs, search_dir_count, queue,
                            unresolved_sys, opaque, is_cinc);
    }
}

/* Resolve Python module path (a/b/c -> a/b/c.py or a/b/c/__init__.py) */
static bool try_resolve_py_mod(const char *base_dir, const char *mod_slash, path_queue_t *queue) {
    char rel[1056];
    int  n = snprintf(rel, sizeof(rel), "%s.py", mod_slash);
    if (n > 0 && (size_t)n < sizeof(rel) && try_enqueue_file(base_dir, rel, queue)) {
        return true;
    }
    n = snprintf(rel, sizeof(rel), "%s/__init__.py", mod_slash);
    if (n > 0 && (size_t)n < sizeof(rel) && try_enqueue_file(base_dir, rel, queue)) {
        return true;
    }
    return false;
}

static void enqueue_python_package_inits(const char *base_dir, const char *mod_slash,
                                         path_queue_t *queue) {
    if (base_dir == NULL || mod_slash == NULL || mod_slash[0] == '\0') return;
    size_t len = strlen(mod_slash);
    for (size_t i = 0U; i < len; ++i) {
        if (mod_slash[i] != '/') continue;
        char rel[1056];
        int  n = snprintf(rel, sizeof(rel), "%.*s/__init__.py", (int)i, mod_slash);
        if (n > 0 && (size_t)n < sizeof(rel)) {
            (void)try_enqueue_file(base_dir, rel, queue);
        }
    }
}

static void resolve_python_module(const char *cur_dir, size_t leading_dots,
                                  const char *dotted_mod, const char *imported_sym,
                                  const char *workspace_root,
                                  const char *const *search_dirs, size_t search_dir_count,
                                  path_queue_t *queue, size_t *unresolved_sys) {
    char slash_mod[512];
    size_t mlen = strlen(dotted_mod);
    if (mlen >= sizeof(slash_mod)) {
        return;
    }
    for (size_t i = 0; i < mlen; ++i) {
        slash_mod[i] = (dotted_mod[i] == '.') ? '/' : dotted_mod[i];
    }
    slash_mod[mlen] = '\0';

    if (leading_dots > 0) {
        char base[FCI_MAX_PATH];
        (void)snprintf(base, sizeof(base), "%s", cur_dir);
        for (size_t d = 1U; d < leading_dots; ++d) {
            char parent[FCI_MAX_PATH];
            dir_of_path(base, parent, sizeof(parent));
            (void)snprintf(base, sizeof(base), "%s", parent);
        }
        bool found = try_enqueue_file(base, "__init__.py", queue);
        if (mlen > 0) {
            if (try_resolve_py_mod(base, slash_mod, queue)) found = true;
            enqueue_python_package_inits(base, slash_mod, queue);
        }
        if (imported_sym != NULL && imported_sym[0] != '\0') {
            char combined[1024];
            if (mlen > 0) {
                (void)snprintf(combined, sizeof(combined), "%s/%s", slash_mod, imported_sym);
            } else {
                (void)snprintf(combined, sizeof(combined), "%s", imported_sym);
            }
            if (try_resolve_py_mod(base, combined, queue)) found = true;
            enqueue_python_package_inits(base, combined, queue);
        }
        if (!found) {
            (*unresolved_sys)++;
        }
        return;
    }

    if (mlen == 0) {
        return;
    }

    bool found = false;
    if (try_resolve_py_mod(cur_dir, slash_mod, queue)) found = true;
    enqueue_python_package_inits(cur_dir, slash_mod, queue);
    for (size_t i = 0; i < search_dir_count; ++i) {
        char base[FCI_MAX_PATH];
        if (resolve_search_base(search_dirs[i], workspace_root, base, sizeof(base))) {
            if (try_resolve_py_mod(base, slash_mod, queue)) found = true;
            enqueue_python_package_inits(base, slash_mod, queue);
        }
    }
    if (workspace_root != NULL && workspace_root[0] != '\0') {
        if (try_resolve_py_mod(workspace_root, slash_mod, queue)) found = true;
        enqueue_python_package_inits(workspace_root, slash_mod, queue);
    }

    /* `from pkg import name` may import a submodule pkg/name.py even when
     * pkg/__init__.py exists. Resolve both candidates (over-approximation). */
    if (imported_sym != NULL && imported_sym[0] != '\0') {
        char combined[1024];
        int  n = snprintf(combined, sizeof(combined), "%s/%s", slash_mod, imported_sym);
        if (n > 0 && (size_t)n < sizeof(combined)) {
            if (try_resolve_py_mod(cur_dir, combined, queue)) found = true;
            enqueue_python_package_inits(cur_dir, combined, queue);
            for (size_t i = 0; i < search_dir_count; ++i) {
                char base[FCI_MAX_PATH];
                if (resolve_search_base(search_dirs[i], workspace_root, base,
                                        sizeof(base))) {
                    if (try_resolve_py_mod(base, combined, queue)) found = true;
                    enqueue_python_package_inits(base, combined, queue);
                }
            }
            if (workspace_root != NULL && workspace_root[0] != '\0') {
                if (try_resolve_py_mod(workspace_root, combined, queue)) found = true;
                enqueue_python_package_inits(workspace_root, combined, queue);
            }
        }
    }
    if (!found) {
        (*unresolved_sys)++;
    }
}

/* Scan Python sources: `import a.b` and `from .pkg import sym` */
static bool py_is_ws(uint8_t c) {
    return c == (uint8_t)' ' || c == (uint8_t)'\t' ||
           c == (uint8_t)'\r' || c == (uint8_t)'\n';
}

static bool py_read_static_string(const uint8_t *s, size_t slen, size_t *pos,
                                  char *out, size_t out_cap) {
    size_t p = *pos;
    while (p < slen && py_is_ws(s[p])) p++;
    if (p >= slen) return false;
    bool raw = false;
    if (!(s[p] == (uint8_t)'\'' || s[p] == (uint8_t)'"')) {
        size_t pref_start = p;
        while (p < slen && p - pref_start < 2U && isalpha(s[p])) {
            uint8_t c = s[p];
            if (c == (uint8_t)'r' || c == (uint8_t)'R') {
                raw = true;
            } else if (c != (uint8_t)'u' && c != (uint8_t)'U' &&
                       c != (uint8_t)'b' && c != (uint8_t)'B') {
                return false;
            }
            p++;
        }
        if (p == pref_start || p >= slen ||
            !(s[p] == (uint8_t)'\'' || s[p] == (uint8_t)'"')) {
            return false;
        }
    }
    uint8_t q = s[p++];
    if (p + 1U < slen && s[p] == q && s[p + 1U] == q) {
        return false; /* triple-quoted */
    }
    size_t o = 0U;
    while (p < slen) {
        uint8_t c = s[p++];
        if (c == q) {
            if (o >= out_cap) return false;
            out[o] = '\0';
            *pos = p;
            return true;
        }
        if (c == (uint8_t)'\\') {
            if (p >= slen) return false;
            uint8_t e = s[p++];
            if (raw) {
                c = e;
            } else if (e == (uint8_t)'n') {
                c = (uint8_t)'\n';
            } else if (e == (uint8_t)'t') {
                c = (uint8_t)'\t';
            } else if (e == (uint8_t)'r') {
                c = (uint8_t)'\r';
            } else if (e == (uint8_t)'\\' || e == (uint8_t)'\'' ||
                       e == (uint8_t)'"') {
                c = e;
            } else {
                return false;
            }
        }
        if (o + 1U >= out_cap) return false;
        out[o++] = (char)c;
    }
    return false;
}

static void py_skip_any_string(const uint8_t *s, size_t slen, size_t *pos) {
    size_t p = *pos;
    uint8_t q = s[p];
    bool triple = (p + 2U < slen && s[p + 1U] == q && s[p + 2U] == q);
    p += triple ? 3U : 1U;
    while (p < slen) {
        if (s[p] == (uint8_t)'\\' && p + 1U < slen) {
            p += 2U;
            continue;
        }
        if (triple) {
            if (s[p] == q && p + 2U < slen && s[p + 1U] == q && s[p + 2U] == q) {
                p += 3U;
                break;
            }
        } else if (s[p] == q) {
            p++;
            break;
        } else if (s[p] == (uint8_t)'\n') {
            break;
        }
        p++;
    }
    *pos = p;
}

/* Dynamic Python import call sites (`__import__("pkg")`,
 * `importlib.import_module("pkg")`). A literal single-argument call is
 * resolved like a regular import; any computed/non-literal call marks the
 * scan opaque so the action is not cached on an invisible dependency. */
static void py_scan_dynamic_imports(const uint8_t *s, size_t slen,
                                    const char *cur_dir,
                                    const char *workspace_root,
                                    const char *const *search_dirs, size_t search_dir_count,
                                    path_queue_t *queue, size_t *unresolved_sys,
                                    bool *opaque) {
    size_t p         = 0U;
    bool   after_def = false;
    while (p < slen) {
        uint8_t c = s[p];
        if (c == (uint8_t)'\'' || c == (uint8_t)'"') {
            py_skip_any_string(s, slen, &p);
            after_def = false;
            continue;
        }
        if (c == (uint8_t)'#') {
            break;
        }
        if (!(isalpha(c) || c == (uint8_t)'_' || c >= 0x80U)) {
            if (c != (uint8_t)' ' && c != (uint8_t)'\t' &&
                c != (uint8_t)'\r' && c != (uint8_t)'\n') {
                after_def = false;
            }
            p++;
            continue;
        }
        size_t s0 = p;
        while (p < slen && (is_ident_char(s[p]) || s[p] >= 0x80U)) p++;
        size_t tlen = p - s0;
        if ((tlen == 3U && memcmp(s + s0, "def", 3U) == 0) ||
            (tlen == 5U && memcmp(s + s0, "class", 5U) == 0)) {
            after_def = true;
            continue;
        }
        bool is_dunder_import =
            (tlen == 10U && memcmp(s + s0, "__import__", 10U) == 0);
        bool is_import_module =
            (tlen == 13U && memcmp(s + s0, "import_module", 13U) == 0);
        if (after_def) {
            after_def = false;
            continue;
        }
        if (!is_dunder_import && !is_import_module) {
            continue;
        }
        size_t q = p;
        while (q < slen && py_is_ws(s[q])) q++;
        if (q >= slen || s[q] != (uint8_t)'(') {
            continue;
        }
        q++;
        char mod[512];
        if (!py_read_static_string(s, slen, &q, mod, sizeof(mod))) {
            if (opaque != NULL) *opaque = true;
            continue;
        }
        while (q < slen && py_is_ws(s[q])) q++;
        if (q >= slen || s[q] != (uint8_t)')') {
            if (opaque != NULL) *opaque = true;
            continue;
        }
        if (mod[0] == '\0' || mod[0] == '.') {
            if (opaque != NULL) *opaque = true;
            continue;
        }
        resolve_python_module(cur_dir, 0U, mod, NULL, workspace_root,
                              search_dirs, search_dir_count, queue, unresolved_sys);
    }
}

/* Parse a complete Python import statement after comment stripping and
 * backslash/parenthesized line joining. */
static void py_parse_import_stmt(const char *stmt, size_t slen,
                                 const char *cur_dir,
                                 const char *workspace_root,
                                 const char *const *search_dirs, size_t search_dir_count,
                                 path_queue_t *queue, size_t *unresolved_sys,
                                 bool *opaque) {
    const uint8_t *s = (const uint8_t *)stmt;
    size_t         k = 0U;
    while (k < slen && py_is_ws(s[k])) k++;
    py_scan_dynamic_imports(s, slen, cur_dir, workspace_root,
                            search_dirs, search_dir_count,
                            queue, unresolved_sys, opaque);

    if (k + 4U <= slen && memcmp(s + k, "from", 4U) == 0 &&
        (k + 4U == slen || s[k + 4U] == (uint8_t)' ' ||
         s[k + 4U] == (uint8_t)'\t')) {
        k += 4U;
        while (k < slen && py_is_ws(s[k])) k++;
        size_t dots = 0U;
        while (k < slen && s[k] == (uint8_t)'.') {
            dots++;
            k++;
        }
        size_t m0 = k;
        while (k < slen && (is_ident_char(s[k]) || s[k] == (uint8_t)'.')) k++;
        size_t mlen = k - m0;
        char   mod[256];
        if (mlen < sizeof(mod)) {
            memcpy(mod, s + m0, mlen);
            mod[mlen] = '\0';
        } else {
            mod[0] = '\0';
        }
        while (k < slen && py_is_ws(s[k])) k++;

        if (!(k + 6U <= slen && memcmp(s + k, "import", 6U) == 0 &&
              (k + 6U == slen || py_is_ws(s[k + 6U]) ||
               s[k + 6U] == (uint8_t)'('))) {
            resolve_python_module(cur_dir, dots, mod, NULL, workspace_root,
                                  search_dirs, search_dir_count, queue, unresolved_sys);
            return;
        }
        k += 6U;
        bool resolved_any = false;
        while (k < slen) {
            while (k < slen &&
                   (py_is_ws(s[k]) || s[k] == (uint8_t)'(' || s[k] == (uint8_t)')' ||
                    s[k] == (uint8_t)',')) {
                k++;
            }
            if (k >= slen || s[k] == (uint8_t)';') break;
            if (s[k] == (uint8_t)'*') {
                resolve_python_module(cur_dir, dots, mod, NULL, workspace_root,
                                      search_dirs, search_dir_count, queue,
                                      unresolved_sys);
                resolved_any = true;
                k++;
                continue;
            }
            if (!is_ident_char(s[k])) {
                k++;
                continue;
            }
            size_t s0 = k;
            while (k < slen && is_ident_char(s[k])) k++;
            size_t sl = k - s0;
            if (sl > 0U && sl < 128U) {
                char sym[128];
                memcpy(sym, s + s0, sl);
                sym[sl] = '\0';
                resolve_python_module(cur_dir, dots, mod, sym, workspace_root,
                                      search_dirs, search_dir_count, queue,
                                      unresolved_sys);
                resolved_any = true;
            }
            while (k < slen && py_is_ws(s[k])) k++;
            if (k + 2U <= slen && memcmp(s + k, "as", 2U) == 0 &&
                (k + 2U == slen || !is_ident_char(s[k + 2U]))) {
                k += 2U;
                while (k < slen && py_is_ws(s[k])) k++;
                while (k < slen && is_ident_char(s[k])) k++;
            }
        }
        if (!resolved_any) {
            resolve_python_module(cur_dir, dots, mod, NULL, workspace_root,
                                  search_dirs, search_dir_count, queue, unresolved_sys);
        }
        return;
    }

    if (k + 6U <= slen && memcmp(s + k, "import", 6U) == 0 &&
        (k + 6U == slen || s[k + 6U] == (uint8_t)' ' ||
         s[k + 6U] == (uint8_t)'\t')) {
        k += 6U;
        while (k < slen) {
            while (k < slen &&
                   (py_is_ws(s[k]) || s[k] == (uint8_t)',')) {
                k++;
            }
            if (k >= slen || s[k] == (uint8_t)';') break;
            size_t m0 = k;
            while (k < slen && (is_ident_char(s[k]) || s[k] == (uint8_t)'.')) k++;
            size_t mlen = k - m0;
            if (mlen > 0U && mlen < 256U) {
                char mod[256];
                memcpy(mod, s + m0, mlen);
                mod[mlen] = '\0';
                resolve_python_module(cur_dir, 0U, mod, NULL, workspace_root,
                                      search_dirs, search_dir_count, queue,
                                      unresolved_sys);
            }
            while (k < slen && py_is_ws(s[k])) k++;
            if (k + 2U <= slen && memcmp(s + k, "as", 2U) == 0 &&
                (k + 2U == slen || !is_ident_char(s[k + 2U]))) {
                k += 2U;
                while (k < slen && py_is_ws(s[k])) k++;
                while (k < slen && is_ident_char(s[k])) k++;
            } else if (k < slen && s[k] != (uint8_t)',' && s[k] != (uint8_t)';') {
                k++;
            }
        }
    }
}

/* Split a logical Python line into top-level statements at ';' and ':' outside
 * strings/brackets, then parse import statements from every segment. */
static void py_scan_import_segments(const char *stmt, size_t slen,
                                    const char *cur_dir,
                                    const char *workspace_root,
                                    const char *const *search_dirs,
                                    size_t search_dir_count,
                                    path_queue_t *queue,
                                    size_t *unresolved_sys,
                                    bool *opaque) {
    size_t seg_start = 0U;
    unsigned depth = 0U;
    uint8_t quote = 0U;
    bool triple = false;
    bool esc = false;
    for (size_t i = 0U; i <= slen; ++i) {
        uint8_t c = (i < slen) ? (uint8_t)stmt[i] : (uint8_t)';';
        if (quote != 0U) {
            if (esc) {
                esc = false;
            } else if (c == (uint8_t)'\\') {
                esc = true;
            } else if (triple) {
                if (c == quote && i + 2U < slen &&
                    (uint8_t)stmt[i + 1U] == quote && (uint8_t)stmt[i + 2U] == quote) {
                    quote = 0U;
                    triple = false;
                    i += 2U;
                }
            } else if (c == quote) {
                quote = 0U;
            }
            continue;
        }
        if (c == (uint8_t)'\'' || c == (uint8_t)'"') {
            if (i + 2U < slen && (uint8_t)stmt[i + 1U] == c &&
                (uint8_t)stmt[i + 2U] == c) {
                quote = c;
                triple = true;
                i += 2U;
            } else {
                quote = c;
            }
            continue;
        }
        if (c == (uint8_t)'(' || c == (uint8_t)'[' || c == (uint8_t)'{') {
            depth++;
            continue;
        }
        if ((c == (uint8_t)')' || c == (uint8_t)']' || c == (uint8_t)'}') && depth > 0U) {
            depth--;
            continue;
        }
        if (i == slen || (depth == 0U && (c == (uint8_t)';' || c == (uint8_t)':'))) {
            if (i > seg_start) {
                py_parse_import_stmt(stmt + seg_start, i - seg_start, cur_dir,
                                     workspace_root, search_dirs, search_dir_count,
                                     queue, unresolved_sys, opaque);
            }
            seg_start = i + 1U;
        }
    }
}

static void py_stmt_append(char *stmt, size_t cap, size_t *slen, bool *truncated,
                           uint8_t ch) {
    if (*slen + 1U < cap) {
        stmt[(*slen)++] = (char)ch;
    } else {
        *truncated = true;
    }
}

/* Scan Python sources: `import a.b`, `from .pkg import sym`, including
 * parenthesized/bracketed lists, backslash continuations, multiple statements
 * per line and inline compound-statement suites. Strings (including triple
 * quoted literals spanning lines), escapes and comments are tracked so bracket
 * characters inside literals do not consume later import statements. */
static void scan_python_buffer(const uint8_t *buf, size_t len,
                               const char *current_file,
                               const char *workspace_root,
                               const char *const *search_dirs, size_t search_dir_count,
                               path_queue_t *queue,
                               size_t *unresolved_sys,
                               bool *opaque) {
    char     cur_dir[FCI_MAX_PATH];
    dir_of_path(current_file, cur_dir, sizeof(cur_dir));
    char     stmt[16384];
    size_t   slen = 0U;
    bool     has_import = false;
    bool     truncated  = false;
    unsigned depth      = 0U;
    uint8_t  triple     = 0U;
    bool     line_cont  = false;
    size_t   pos        = 0U;

    while (pos < len) {
        size_t         nl_off   = fci_find_byte(buf + pos, len - pos, '\n');
        size_t         line_end = pos + nl_off;
        size_t         line_len = nl_off;
        const uint8_t *line     = buf + pos;
        if (line_len > 0U && line[line_len - 1U] == (uint8_t)'\r') {
            line_len--;
        }
        line_cont = false;

        size_t i = 0U;
        while (i < line_len) {
            uint8_t c = line[i];
            if (triple != 0U) {
                if (c == (uint8_t)'\\' && i + 1U < line_len) {
                    py_stmt_append(stmt, sizeof(stmt), &slen, &truncated, c);
                    py_stmt_append(stmt, sizeof(stmt), &slen, &truncated, line[i + 1U]);
                    i += 2U;
                    continue;
                }
                if (c == triple && i + 2U < line_len && line[i + 1U] == triple &&
                    line[i + 2U] == triple) {
                    py_stmt_append(stmt, sizeof(stmt), &slen, &truncated, c);
                    py_stmt_append(stmt, sizeof(stmt), &slen, &truncated, c);
                    py_stmt_append(stmt, sizeof(stmt), &slen, &truncated, c);
                    triple = 0U;
                    i += 3U;
                    continue;
                }
                py_stmt_append(stmt, sizeof(stmt), &slen, &truncated, c);
                i++;
                continue;
            }
            if (c == (uint8_t)'#') {
                break;
            }
            if (c == (uint8_t)'\'' || c == (uint8_t)'"') {
                if (i + 2U < line_len && line[i + 1U] == c && line[i + 2U] == c) {
                    py_stmt_append(stmt, sizeof(stmt), &slen, &truncated, c);
                    py_stmt_append(stmt, sizeof(stmt), &slen, &truncated, c);
                    py_stmt_append(stmt, sizeof(stmt), &slen, &truncated, c);
                    triple = c;
                    i += 3U;
                    continue;
                }
                py_stmt_append(stmt, sizeof(stmt), &slen, &truncated, c);
                i++;
                bool closed = false;
                while (i < line_len) {
                    uint8_t sc = line[i];
                    if (sc == (uint8_t)'\\') {
                        py_stmt_append(stmt, sizeof(stmt), &slen, &truncated, sc);
                        i++;
                        if (i < line_len) {
                            py_stmt_append(stmt, sizeof(stmt), &slen, &truncated, line[i]);
                            i++;
                        }
                        continue;
                    }
                    py_stmt_append(stmt, sizeof(stmt), &slen, &truncated, sc);
                    i++;
                    if (sc == c) {
                        closed = true;
                        break;
                    }
                }
                if (!closed && opaque != NULL) {
                    *opaque = true;
                }
                continue;
            }
            if (c == (uint8_t)'\\') {
                size_t j = i + 1U;
                while (j < line_len && (line[j] == (uint8_t)' ' || line[j] == (uint8_t)'\t')) {
                    j++;
                }
                if (j >= line_len || line[j] == (uint8_t)'#') {
                    line_cont = true;
                    break;
                }
            }
            if (c == (uint8_t)'(' || c == (uint8_t)'[' || c == (uint8_t)'{') {
                depth++;
            } else if (c == (uint8_t)')' || c == (uint8_t)']' || c == (uint8_t)'}') {
                if (depth > 0U) {
                    depth--;
                } else if (opaque != NULL) {
                    *opaque = true;
                }
            }
            if (isalpha(c) || c == (uint8_t)'_' || c >= 0x80U) {
                size_t s0 = i;
                while (i < line_len &&
                       (is_ident_char(line[i]) || line[i] >= 0x80U)) {
                    i++;
                }
                size_t tlen = i - s0;
                if ((tlen == 6U && memcmp(line + s0, "import", 6U) == 0) ||
                    (tlen == 4U && memcmp(line + s0, "from", 4U) == 0) ||
                    (tlen == 10U && memcmp(line + s0, "__import__", 10U) == 0) ||
                    (tlen == 13U && memcmp(line + s0, "import_module", 13U) == 0)) {
                    has_import = true;
                }
                for (size_t t = s0; t < i; ++t) {
                    py_stmt_append(stmt, sizeof(stmt), &slen, &truncated, line[t]);
                }
                continue;
            }
            py_stmt_append(stmt, sizeof(stmt), &slen, &truncated, c);
            i++;
        }

        py_stmt_append(stmt, sizeof(stmt), &slen, &truncated, (uint8_t)' ');
        bool logical_end = (!line_cont && depth == 0U && triple == 0U);
        if (logical_end) {
            if (has_import) {
                if (truncated) {
                    if (opaque != NULL) *opaque = true;
                } else {
                    stmt[slen] = '\0';
                    py_scan_import_segments(stmt, slen, cur_dir, workspace_root,
                                            search_dirs, search_dir_count, queue,
                                            unresolved_sys, opaque);
                }
            }
            slen       = 0U;
            has_import = false;
            truncated  = false;
            depth      = 0U;
        }
        pos = (line_end < len) ? (line_end + 1U) : len;
    }

    if (depth > 0U || triple != 0U || line_cont || (has_import && truncated)) {
        if (opaque != NULL) *opaque = true;
    }
}

static bool js_enqueue_spec_in_base(const char *base, const char *spec,
                                    path_queue_t *queue) {
    static const char *const k_exts[] = {
        "", ".ts", ".tsx", ".mts", ".cts", ".js", ".jsx", ".mjs", ".cjs", ".json",
        "/index.ts", "/index.tsx", "/index.js", "/index.jsx"
    };
    static const struct {
        const char *from;
        const char *to[2];
    } k_ts_map[] = {
        {".js",  {".ts",  ".tsx"}},
        {".jsx", {".tsx", NULL}},
        {".mjs", {".mts", NULL}},
        {".cjs", {".cts", NULL}}
    };
    bool found = false;
    for (size_t e = 0U; e < sizeof(k_exts) / sizeof(k_exts[0]); ++e) {
        char rel[512];
        int n = snprintf(rel, sizeof(rel), "%s%s", spec, k_exts[e]);
        if (n > 0 && (size_t)n < sizeof(rel) && try_enqueue_file(base, rel, queue)) {
            found = true;
        }
    }
    size_t slen = strlen(spec);
    for (size_t m = 0U; m < sizeof(k_ts_map) / sizeof(k_ts_map[0]); ++m) {
        size_t flen = strlen(k_ts_map[m].from);
        if (slen <= flen || strcmp(spec + slen - flen, k_ts_map[m].from) != 0) {
            continue;
        }
        for (size_t t = 0U; t < 2U && k_ts_map[m].to[t] != NULL; ++t) {
            char alt[512];
            int n = snprintf(alt, sizeof(alt), "%.*s%s", (int)(slen - flen), spec,
                             k_ts_map[m].to[t]);
            if (n > 0 && (size_t)n < sizeof(alt) && try_enqueue_file(base, alt, queue)) {
                found = true;
            }
        }
    }
    return found;
}

/* Extract a simple JSON string field (e.g. package.json "main"/"module"). */
static bool js_json_string_field(const uint8_t *buf, size_t len, const char *key,
                                 char *out, size_t cap) {
    size_t klen = strlen(key);
    bool   found = false;
    for (size_t i = 0U; i + klen + 3U <= len && !found; ++i) {
        if (buf[i] != (uint8_t)'"') continue;
        if (memcmp(buf + i + 1U, key, klen) != 0) continue;
        if (buf[i + 1U + klen] != (uint8_t)'"') continue;
        size_t j = i + 2U + klen;
        while (j < len && (buf[j] == (uint8_t)' ' || buf[j] == (uint8_t)'\t' ||
                           buf[j] == (uint8_t)'\n' || buf[j] == (uint8_t)'\r')) {
            j++;
        }
        if (j >= len || buf[j] != (uint8_t)':') continue;
        j++;
        while (j < len && (buf[j] == (uint8_t)' ' || buf[j] == (uint8_t)'\t' ||
                           buf[j] == (uint8_t)'\n' || buf[j] == (uint8_t)'\r')) {
            j++;
        }
        if (j >= len || buf[j] != (uint8_t)'"') continue;
        j++;
        size_t o = 0U;
        bool   ok = true;
        while (j < len) {
            uint8_t c = buf[j++];
            if (c == (uint8_t)'"') break;
            if (c == (uint8_t)'\\') {
                if (j >= len) { ok = false; break; }
                uint8_t e = buf[j++];
                if (e == (uint8_t)'"' || e == (uint8_t)'\\' || e == (uint8_t)'/') c = e;
                else if (e == (uint8_t)'n') c = (uint8_t)'\n';
                else if (e == (uint8_t)'r') c = (uint8_t)'\r';
                else if (e == (uint8_t)'t') c = (uint8_t)'\t';
                else { ok = false; break; }
            }
            if (o + 1U >= cap) { ok = false; break; }
            out[o++] = (char)c;
        }
        if (ok && j <= len && j > 0U && buf[j - 1U] == (uint8_t)'"' && o > 0U) {
            out[o] = '\0';
            found = true;
        }
    }
    return found;
}

static bool js_try_node_modules(const char *spec, const char *cur_dir,
                                const char *workspace_root, path_queue_t *queue) {
    char pkg[256];
    char sub[512];
    pkg[0] = '\0';
    sub[0] = '\0';
    size_t slen = strlen(spec);
    if (slen == 0U) return false;
    size_t pkg_end = 0U;
    if (spec[0] == '@') {
        const char *slash = strchr(spec, '/');
        if (slash == NULL) return false;
        const char *slash2 = strchr(slash + 1, '/');
        pkg_end = (slash2 != NULL) ? (size_t)(slash2 - spec) : slen;
    } else {
        const char *slash = strchr(spec, '/');
        pkg_end = (slash != NULL) ? (size_t)(slash - spec) : slen;
    }
    if (pkg_end == 0U || pkg_end >= sizeof(pkg)) return false;
    memcpy(pkg, spec, pkg_end);
    pkg[pkg_end] = '\0';
    if (pkg_end < slen) {
        size_t sublen = slen - pkg_end - 1U;
        if (sublen >= sizeof(sub)) return false;
        memcpy(sub, spec + pkg_end + 1U, sublen);
        sub[sublen] = '\0';
    }

    char ws_norm[FCI_MAX_PATH];
    ws_norm[0] = '\0';
    if (workspace_root != NULL && workspace_root[0] != '\0') {
        normalize_path(workspace_root, ws_norm, sizeof(ws_norm));
    }
    char dir[FCI_MAX_PATH];
    normalize_path((cur_dir != NULL && cur_dir[0] != '\0') ? cur_dir : ".", dir, sizeof(dir));
    bool found = false;
    for (unsigned level = 0U; level < 64U; ++level) {
        char nm[FCI_MAX_PATH];
        if (fci_path_join(nm, sizeof(nm), dir, "node_modules") == FCI_OK && fci_is_dir(nm)) {
            if (js_enqueue_spec_in_base(nm, spec, queue)) {
                found = true;
            }
            char rel_json[600];
            int  jn = snprintf(rel_json, sizeof(rel_json), "%s/package.json", pkg);
            if (jn > 0 && (size_t)jn < sizeof(rel_json) &&
                try_enqueue_file(nm, rel_json, queue)) {
                char full_json[FCI_MAX_PATH];
                if (fci_path_join(full_json, sizeof(full_json), nm, rel_json) == FCI_OK) {
                    uint8_t *data = NULL;
                    size_t   dlen = 0U;
                    if (fci_read_file(full_json, 256U * 1024U, &data, &dlen, NULL) == FCI_OK) {
                        char pkg_dir[FCI_MAX_PATH];
                        bool have_pkg_dir = (sub[0] == '\0' &&
                            fci_path_join(pkg_dir, sizeof(pkg_dir), nm, pkg) == FCI_OK);
                        static const char *const k_fields[] = {"main", "module", "exports"};
                        for (size_t fi = 0U;
                             fi < sizeof(k_fields) / sizeof(k_fields[0]); ++fi) {
                            char field[512];
                            field[0] = '\0';
                            if (!have_pkg_dir ||
                                !js_json_string_field(data, dlen, k_fields[fi], field,
                                                      sizeof(field)) ||
                                field[0] == '\0') {
                                continue;
                            }
                            const char *main_rel = field;
                            while (main_rel[0] == '.' && main_rel[1] == '/') main_rel += 2U;
                            if (main_rel[0] != '\0' &&
                                js_enqueue_spec_in_base(pkg_dir, main_rel, queue)) {
                                found = true;
                            }
                        }
                        free(data);
                    }
                }
            }
            if (sub[0] != '\0') {
                char pkg_dir[FCI_MAX_PATH];
                if (fci_path_join(pkg_dir, sizeof(pkg_dir), nm, pkg) == FCI_OK &&
                    js_enqueue_spec_in_base(pkg_dir, sub, queue)) {
                    found = true;
                }
            }
        }
        if (ws_norm[0] != '\0' && dep_path_eq(dir, ws_norm)) break;
        char parent[FCI_MAX_PATH];
        dir_of_path(dir, parent, sizeof(parent));
        if (strcmp(parent, dir) == 0) break;
        (void)snprintf(dir, sizeof(dir), "%s", parent);
    }
    return found;
}

/* Resolve a JS/TS module specifier with standard extension & index probing,
 * including TypeScript's NodeNext mapping of .js/.jsx/.mjs/.cjs specifiers to
 * their .ts/.tsx/.mts/.cts source files. Unresolved specifiers make the scan
 * opaque so callers cannot cache a partial dependency graph. */
static void resolve_js_spec(const char *spec, const char *cur_dir,
                            const char *workspace_root,
                            const char *const *search_dirs, size_t search_dir_count,
                            path_queue_t *queue, size_t *unresolved_sys,
                            bool *opaque) {
    bool is_rel = (spec[0] == '.');
    if (is_rel) {
        if (!js_enqueue_spec_in_base(cur_dir, spec, queue)) {
            (*unresolved_sys)++;
            if (opaque != NULL) *opaque = true;
        }
        return;
    }

    bool found = false;
    for (size_t i = 0U; i < search_dir_count; ++i) {
        char base[FCI_MAX_PATH];
        if (!resolve_search_base(search_dirs[i], workspace_root, base, sizeof(base))) {
            continue;
        }
        if (js_enqueue_spec_in_base(base, spec, queue)) {
            found = true;
        }
        char nm[FCI_MAX_PATH];
        if (fci_path_join(nm, sizeof(nm), base, "node_modules") == FCI_OK &&
            fci_is_dir(nm) && js_enqueue_spec_in_base(nm, spec, queue)) {
            found = true;
        }
    }
    if (!found && js_try_node_modules(spec, cur_dir, workspace_root, queue)) {
        found = true;
    }
    if (!found) {
        (*unresolved_sys)++;
        if (opaque != NULL) *opaque = true;
    }
}

static bool js_ident_char(uint8_t c) {
    return (c >= (uint8_t)'A' && c <= (uint8_t)'Z') ||
           (c >= (uint8_t)'a' && c <= (uint8_t)'z') ||
           (c >= (uint8_t)'0' && c <= (uint8_t)'9') ||
           c == (uint8_t)'_' || c == (uint8_t)'$' || c >= 0x80U;
}

static void js_skip_ws_comments(const uint8_t *buf, size_t len, size_t *pos,
                                bool *opaque) {
    size_t p = *pos;
    for (;;) {
        while (p < len &&
               (buf[p] == (uint8_t)' ' || buf[p] == (uint8_t)'\t' ||
                buf[p] == (uint8_t)'\r' || buf[p] == (uint8_t)'\n' ||
                buf[p] == (uint8_t)'\f' || buf[p] == (uint8_t)'\v')) {
            p++;
        }
        if (p + 1U < len && buf[p] == (uint8_t)'/' && buf[p + 1U] == (uint8_t)'/') {
            p += 2U;
            while (p < len && buf[p] != (uint8_t)'\n') p++;
            continue;
        }
        if (p + 1U < len && buf[p] == (uint8_t)'/' && buf[p + 1U] == (uint8_t)'*') {
            p += 2U;
            bool closed = false;
            while (p + 1U < len) {
                if (buf[p] == (uint8_t)'*' && buf[p + 1U] == (uint8_t)'/') {
                    p += 2U;
                    closed = true;
                    break;
                }
                p++;
            }
            if (!closed) {
                p = len;
                if (opaque != NULL) *opaque = true;
            }
            continue;
        }
        break;
    }
    *pos = p;
}

static void js_skip_string_literal(const uint8_t *buf, size_t len, size_t *pos,
                                   bool *opaque) {
    if (*pos >= len) return;
    uint8_t q = buf[*pos];
    if (q != (uint8_t)'\'' && q != (uint8_t)'"' && q != (uint8_t)'`') return;
    size_t p = *pos + 1U;
    bool closed = false;
    while (p < len) {
        uint8_t c = buf[p];
        if (c == (uint8_t)'\\') {
            p = (p + 1U < len) ? (p + 2U) : len;
            continue;
        }
        if (q != (uint8_t)'`' && (c == (uint8_t)'\n' || c == (uint8_t)'\r')) {
            if (opaque != NULL) *opaque = true;
            break;
        }
        if (c == q) {
            p++;
            closed = true;
            break;
        }
        p++;
    }
    if (!closed && opaque != NULL) *opaque = true;
    *pos = p;
}

/* Skip a JS regex literal starting at '/', respecting escaped slashes and
 * character classes. Returns false (and marks opaque) if it runs to EOL/EOF. */
static bool js_skip_regex_literal(const uint8_t *buf, size_t len, size_t *pos,
                                  bool *opaque) {
    size_t p = *pos + 1U;
    bool   in_class = false;
    while (p < len) {
        uint8_t c = buf[p];
        if (c == (uint8_t)'\\') {
            p = (p + 1U < len) ? (p + 2U) : len;
            continue;
        }
        if (c == (uint8_t)'\n' || c == (uint8_t)'\r') {
            if (opaque != NULL) *opaque = true;
            *pos = p;
            return false;
        }
        if (c == (uint8_t)'[') {
            in_class = true;
        } else if (c == (uint8_t)']') {
            in_class = false;
        } else if (c == (uint8_t)'/' && !in_class) {
            p++;
            while (p < len && js_ident_char(buf[p])) p++;
            *pos = p;
            return true;
        }
        p++;
    }
    if (opaque != NULL) *opaque = true;
    *pos = len;
    return false;
}

static bool js_read_spec_string(const uint8_t *buf, size_t len, size_t *pos,
                                char *out, size_t cap) {
    if (*pos >= len) return false;
    uint8_t q = buf[*pos];
    if (q != (uint8_t)'\'' && q != (uint8_t)'"' && q != (uint8_t)'`') return false;
    size_t p = *pos + 1U;
    size_t o = 0U;
    while (p < len) {
        uint8_t c = buf[p++];
        if (c == q) {
            out[o] = '\0';
            *pos = p;
            return true;
        }
        if (q == (uint8_t)'`' && c == (uint8_t)'$' &&
            p < len && buf[p] == (uint8_t)'{') {
            return false; /* dynamic template expression */
        }
        if (c == (uint8_t)'\\') {
            if (p >= len) return false;
            uint8_t e = buf[p++];
            if (e == (uint8_t)'\\' || e == (uint8_t)'/' || e == (uint8_t)'\'' ||
                e == (uint8_t)'"' || e == (uint8_t)'`') {
                c = e;
            } else if (e == (uint8_t)'n') {
                c = (uint8_t)'\n';
            } else if (e == (uint8_t)'r') {
                c = (uint8_t)'\r';
            } else if (e == (uint8_t)'t') {
                c = (uint8_t)'\t';
            } else {
                return false;
            }
        }
        if (c == 0U || o + 1U >= cap) return false;
        out[o++] = (char)c;
    }
    return false;
}

/* Parse the first argument of require(...) / import(...). Only a complete
 * static string literal followed by ')' or ',' is accepted; everything else
 * (computed expression, template with ${...}, concatenation) returns false. */
static bool js_classify_call_spec(const uint8_t *buf, size_t len, size_t open_paren,
                                  char *spec, size_t cap, bool *opaque) {
    size_t q = open_paren + 1U;
    js_skip_ws_comments(buf, len, &q, opaque);
    if (q >= len) return false;
    if (buf[q] != (uint8_t)'\'' && buf[q] != (uint8_t)'"' && buf[q] != (uint8_t)'`') {
        return false;
    }
    size_t q2 = q;
    if (!js_read_spec_string(buf, len, &q2, spec, cap)) {
        return false;
    }
    size_t after = q2;
    js_skip_ws_comments(buf, len, &after, opaque);
    if (after < len && (buf[after] == (uint8_t)')' || buf[after] == (uint8_t)',')) {
        return true;
    }
    return false;
}

static bool js_tok_eq(const uint8_t *s, size_t n, const char *lit) {
    size_t ln = strlen(lit);
    return n == ln && memcmp(s, lit, n) == 0;
}

static bool js_tok_expects_expr(const uint8_t *s, size_t n) {
    static const char *const k_kw[] = {
        "return", "throw", "case", "delete", "typeof", "void", "new", "in",
        "of", "instanceof", "yield", "await", "else", "do", "try", "finally",
        "extends"
    };
    for (size_t i = 0U; i < sizeof(k_kw) / sizeof(k_kw[0]); ++i) {
        if (js_tok_eq(s, n, k_kw[i])) return true;
    }
    return false;
}

static bool js_tok_control(const uint8_t *s, size_t n) {
    return js_tok_eq(s, n, "if") || js_tok_eq(s, n, "while") ||
           js_tok_eq(s, n, "for") || js_tok_eq(s, n, "with") ||
           js_tok_eq(s, n, "switch") || js_tok_eq(s, n, "catch");
}

typedef struct {
    bool     regex_allowed;
    bool     expr_brace_allowed;
    bool     prev_was_dot;
    bool     pending_control_paren;
    unsigned paren_depth;
    uint8_t  paren_control[64];
    unsigned brace_depth;
    uint8_t  brace_expr[64];
} js_lex_state_t;

static void js_scan_tokens(const uint8_t *buf, size_t len, size_t *pos_io,
                           bool stop_at_rbrace,
                           const char *cur_dir, const char *workspace_root,
                           const char *const *search_dirs, size_t search_dir_count,
                           path_queue_t *queue, size_t *unresolved_sys,
                           bool *opaque, unsigned depth);

static void js_skip_template(const uint8_t *buf, size_t len, size_t *pos_io,
                             const char *cur_dir, const char *workspace_root,
                             const char *const *search_dirs, size_t search_dir_count,
                             path_queue_t *queue, size_t *unresolved_sys,
                             bool *opaque, unsigned depth) {
    size_t p = *pos_io + 1U;
    while (p < len) {
        uint8_t c = buf[p];
        if (c == (uint8_t)'\\') {
            p = (p + 1U < len) ? (p + 2U) : len;
            continue;
        }
        if (c == (uint8_t)'`') {
            p++;
            *pos_io = p;
            return;
        }
        if (c == (uint8_t)'$' && p + 1U < len && buf[p + 1U] == (uint8_t)'{') {
            p += 2U;
            if (depth >= 32U) {
                if (opaque != NULL) *opaque = true;
                *pos_io = len;
                return;
            }
            js_scan_tokens(buf, len, &p, true, cur_dir, workspace_root,
                           search_dirs, search_dir_count, queue, unresolved_sys,
                           opaque, depth + 1U);
            continue;
        }
        p++;
    }
    if (opaque != NULL) *opaque = true;
    *pos_io = p;
}

/* Parse the specifier of a static import/export declaration starting after the
 * keyword. Updates *pos past the specifier on success. Handles comments and
 * newlines between tokens, multiple declarations per line, and rejects
 * dynamic import()/import.meta and non-re-export forms. */
static bool js_parse_static_spec_after(const uint8_t *buf, size_t len, size_t *pos,
                                       char *spec, size_t cap, bool is_export,
                                       bool *opaque) {
    size_t p = *pos;
    js_skip_ws_comments(buf, len, &p, opaque);
    if (p >= len) return false;
    if (is_export) {
        if (p + 4U <= len && memcmp(buf + p, "type", 4U) == 0 &&
            (p + 4U == len || !js_ident_char(buf[p + 4U]))) {
            p += 4U;
            js_skip_ws_comments(buf, len, &p, opaque);
        }
        if (p >= len || (buf[p] != (uint8_t)'{' && buf[p] != (uint8_t)'*')) {
            return false;
        }
    } else {
        if (buf[p] == (uint8_t)'(' || buf[p] == (uint8_t)'.') {
            return false;
        }
        if (buf[p] == (uint8_t)'\'' || buf[p] == (uint8_t)'"') {
            size_t q = p;
            if (js_read_spec_string(buf, len, &q, spec, cap)) {
                *pos = q;
                return true;
            }
            return false;
        }
    }
    size_t limit = (len - p > 8192U) ? (p + 8192U) : len;
    while (p < limit) {
        js_skip_ws_comments(buf, len, &p, opaque);
        if (p >= limit) break;
        uint8_t c = buf[p];
        if (c == (uint8_t)';') return false;
        if (c == (uint8_t)'\'' || c == (uint8_t)'"' || c == (uint8_t)'`') {
            js_skip_string_literal(buf, len, &p, opaque);
            if (p > limit) break;
            continue;
        }
        if (!js_ident_char(c)) {
            p++;
            continue;
        }
        size_t s0 = p;
        while (p < limit && js_ident_char(buf[p])) p++;
        if (p - s0 == 4U && memcmp(buf + s0, "from", 4U) == 0) {
            size_t q = p;
            js_skip_ws_comments(buf, len, &q, opaque);
            if (q < limit &&
                (buf[q] == (uint8_t)'\'' || buf[q] == (uint8_t)'"' ||
                 buf[q] == (uint8_t)'`')) {
                size_t q2 = q;
                if (js_read_spec_string(buf, len, &q2, spec, cap)) {
                    *pos = q2;
                    return true;
                }
            }
        }
    }
    return false;
}

static void js_scan_tokens(const uint8_t *buf, size_t len, size_t *pos_io,
                           bool stop_at_rbrace,
                           const char *cur_dir, const char *workspace_root,
                           const char *const *search_dirs, size_t search_dir_count,
                           path_queue_t *queue, size_t *unresolved_sys,
                           bool *opaque, unsigned depth) {
    size_t p = *pos_io;
    js_lex_state_t st;
    memset(&st, 0, sizeof(st));
    st.regex_allowed = true;

    while (p < len) {
        js_skip_ws_comments(buf, len, &p, opaque);
        if (p >= len) break;
        uint8_t c = buf[p];

        if (c == (uint8_t)'/') {
            if (st.regex_allowed) {
                if (!js_skip_regex_literal(buf, len, &p, opaque)) {
                    /* Keep scanning after the malformed regex literal. */
                }
                st.regex_allowed = false;
            } else {
                p++;
                if (p < len && buf[p] == (uint8_t)'=') p++;
                st.regex_allowed = true;
            }
            st.expr_brace_allowed = st.regex_allowed;
            st.prev_was_dot = false;
            continue;
        }
        if (c == (uint8_t)'\'' || c == (uint8_t)'"') {
            js_skip_string_literal(buf, len, &p, opaque);
            st.regex_allowed      = false;
            st.expr_brace_allowed = false;
            st.prev_was_dot       = false;
            continue;
        }
        if (c == (uint8_t)'`') {
            js_skip_template(buf, len, &p, cur_dir, workspace_root,
                             search_dirs, search_dir_count, queue,
                             unresolved_sys, opaque, depth);
            st.regex_allowed      = false;
            st.expr_brace_allowed = false;
            st.prev_was_dot       = false;
            continue;
        }
        if ((c >= (uint8_t)'0' && c <= (uint8_t)'9')) {
            p++;
            while (p < len && (js_ident_char(buf[p]) || buf[p] == (uint8_t)'.')) p++;
            st.regex_allowed      = false;
            st.expr_brace_allowed = false;
            st.prev_was_dot       = false;
            continue;
        }
        if (js_ident_char(c)) {
            size_t s0 = p;
            while (p < len && js_ident_char(buf[p])) p++;
            size_t       n    = p - s0;
            const uint8_t *s  = buf + s0;
            bool         was_dot = st.prev_was_dot;
            bool is_require = js_tok_eq(s, n, "require");
            bool is_import  = js_tok_eq(s, n, "import");
            bool is_export  = js_tok_eq(s, n, "export");

            if (!was_dot && (is_require || is_import)) {
                size_t look = p;
                js_skip_ws_comments(buf, len, &look, opaque);
                bool optional_call = false;
                if (look + 2U < len && buf[look] == (uint8_t)'?' &&
                    buf[look + 1U] == (uint8_t)'.') {
                    size_t l2 = look + 2U;
                    js_skip_ws_comments(buf, len, &l2, opaque);
                    if (l2 < len && buf[l2] == (uint8_t)'(') {
                        optional_call = true;
                        look = l2;
                    }
                }
                if ((look < len && buf[look] == (uint8_t)'(') || optional_call) {
                    char spec[512];
                    if (js_classify_call_spec(buf, len, look, spec,
                                              sizeof(spec), opaque)) {
                        resolve_js_spec(spec, cur_dir, workspace_root,
                                        search_dirs, search_dir_count,
                                        queue, unresolved_sys, opaque);
                    } else if (opaque != NULL) {
                        *opaque = true;
                    }
                } else if (is_import) {
                    if (look < len && buf[look] == (uint8_t)'.') {
                        /* import.meta */
                    } else {
                        char spec[512];
                        if (js_parse_static_spec_after(buf, len, &p, spec,
                                                       sizeof(spec), false, opaque)) {
                            resolve_js_spec(spec, cur_dir, workspace_root,
                                            search_dirs, search_dir_count,
                                            queue, unresolved_sys, opaque);
                            st.regex_allowed      = false;
                            st.expr_brace_allowed = false;
                            st.prev_was_dot       = false;
                            continue;
                        }
                    }
                }
            } else if (!was_dot && is_export) {
                char spec[512];
                if (js_parse_static_spec_after(buf, len, &p, spec,
                                               sizeof(spec), true, opaque)) {
                    resolve_js_spec(spec, cur_dir, workspace_root,
                                    search_dirs, search_dir_count,
                                    queue, unresolved_sys, opaque);
                    st.regex_allowed      = false;
                    st.expr_brace_allowed = false;
                    st.prev_was_dot       = false;
                    continue;
                }
            }

            bool expects_expr = !was_dot && js_tok_expects_expr(s, n);
            bool block_kw = !was_dot &&
                            (js_tok_eq(s, n, "else") || js_tok_eq(s, n, "do") ||
                             js_tok_eq(s, n, "try") || js_tok_eq(s, n, "finally"));
            st.prev_was_dot            = false;
            st.regex_allowed           = expects_expr;
            st.expr_brace_allowed      = expects_expr && !block_kw;
            st.pending_control_paren   = !was_dot && js_tok_control(s, n);
            continue;
        }

        st.prev_was_dot = false;
        switch (c) {
            case '(':
                if (st.paren_depth < sizeof(st.paren_control)) {
                    st.paren_control[st.paren_depth++] =
                        st.pending_control_paren ? 1U : 0U;
                }
                st.pending_control_paren = false;
                st.regex_allowed = true;
                st.expr_brace_allowed = true;
                p++;
                break;
            case ')': {
                bool ctrl = false;
                if (st.paren_depth > 0U) {
                    ctrl = (st.paren_control[--st.paren_depth] != 0U);
                }
                st.regex_allowed = ctrl;
                st.expr_brace_allowed = false;
                p++;
                break;
            }
            case '[':
                st.regex_allowed = true;
                st.expr_brace_allowed = true;
                p++;
                break;
            case ']':
                st.regex_allowed = false;
                st.expr_brace_allowed = false;
                p++;
                break;
            case '{':
                if (st.brace_depth < sizeof(st.brace_expr)) {
                    st.brace_expr[st.brace_depth] =
                        st.expr_brace_allowed ? 1U : 0U;
                } else if (opaque != NULL) {
                    *opaque = true;
                }
                st.brace_depth++;
                st.regex_allowed = true;
                st.expr_brace_allowed = false;
                p++;
                break;
            case '}': {
                if (stop_at_rbrace && st.brace_depth == 0U) {
                    p++;
                    *pos_io = p;
                    return;
                }
                bool closed_expr = false;
                if (st.brace_depth > 0U) {
                    st.brace_depth--;
                    if (st.brace_depth < sizeof(st.brace_expr)) {
                        closed_expr = (st.brace_expr[st.brace_depth] != 0U);
                    }
                }
                /* After a block `}` a regex literal may start a statement;
                 * after an object-literal `}` a `/` is division. */
                st.regex_allowed = !closed_expr;
                st.expr_brace_allowed = false;
                p++;
                break;
            }
            case '.':
                if (p + 2U < len && buf[p + 1U] == (uint8_t)'.' &&
                    buf[p + 2U] == (uint8_t)'.') {
                    p += 3U;
                    st.regex_allowed = true;
                    st.expr_brace_allowed = true;
                } else {
                    p++;
                    st.regex_allowed = false;
                    st.expr_brace_allowed = false;
                    st.prev_was_dot  = true;
                }
                break;
            case '?':
                if (p + 1U < len && buf[p + 1U] == (uint8_t)'.') {
                    p += 2U;
                    st.regex_allowed = false;
                    st.expr_brace_allowed = false;
                    st.prev_was_dot  = true;
                } else {
                    p++;
                    st.regex_allowed = true;
                    st.expr_brace_allowed = true;
                }
                break;
            case '+':
            case '-': {
                bool inc = (p + 1U < len && buf[p + 1U] == c);
                p += inc ? 2U : 1U;
                st.regex_allowed = !inc;
                st.expr_brace_allowed = !inc;
                break;
            }
            case '=':
                if (p + 1U < len && buf[p + 1U] == (uint8_t)'>') {
                    /* Arrow: `{` after `=>` opens a block body, not an object. */
                    p += 2U;
                    st.regex_allowed = true;
                    st.expr_brace_allowed = false;
                } else {
                    p++;
                    st.regex_allowed = true;
                    st.expr_brace_allowed = true;
                }
                break;
            case ';': case ':': case ',': case '!': case '*':
            case '%': case '&': case '|': case '^': case '~': case '<':
            case '>':
                p++;
                st.regex_allowed = true;
                st.expr_brace_allowed = true;
                break;
            default:
                p++;
                st.regex_allowed = true;
                st.expr_brace_allowed = true;
                break;
        }
    }
    if (stop_at_rbrace && opaque != NULL) {
        *opaque = true;
    }
    *pos_io = p;
}

/* Scan JS / TypeScript sources: import ... from '...', export ... from '...',
 * require('...'), dynamic import(), regex literals, and comments. Non-static
 * call specifiers and unresolved specifiers mark the scan opaque. */
static void scan_js_buffer(const uint8_t *buf, size_t len,
                           const char *current_file,
                           const char *workspace_root,
                           const char *const *search_dirs, size_t search_dir_count,
                           path_queue_t *queue,
                           size_t *unresolved_sys,
                           bool *opaque) {
    char   cur_dir[FCI_MAX_PATH];
    dir_of_path(current_file, cur_dir, sizeof(cur_dir));
    size_t pos = 0U;
    js_scan_tokens(buf, len, &pos, false, cur_dir, workspace_root,
                   search_dirs, search_dir_count, queue, unresolved_sys,
                   opaque, 0U);
}

static bool java_enqueue_class_in_base(const char *base, const char *slash,
                                       path_queue_t *queue) {
    static const char *const k_exts[] = {".java", ".kt", ".kts"};
    for (size_t e = 0U; e < sizeof(k_exts) / sizeof(k_exts[0]); ++e) {
        char rel[512];
        int n = snprintf(rel, sizeof(rel), "%s%s", slash, k_exts[e]);
        if (n > 0 && (size_t)n < sizeof(rel) && try_enqueue_file(base, rel, queue)) {
            return true;
        }
    }
    return false;
}

static bool java_enqueue_package_in_base(const char *base, const char *slash,
                                         path_queue_t *queue, bool *opaque) {
    char dir[FCI_MAX_PATH];
    if (fci_path_join(dir, sizeof(dir), base, slash) != FCI_OK || !fci_is_dir(dir)) {
        return false;
    }
    fci_str_list_t files;
    memset(&files, 0, sizeof(files));
    fci_status_t wst = fci_walk_files_strict(dir, false, false, &files, NULL);
    if (wst != FCI_OK) {
        if (opaque != NULL) *opaque = true;
        fci_str_list_free(&files);
        return false;
    }
    for (size_t i = 0U; i < files.count; ++i) {
        const char *rel = files.paths[i];
        if (rel == NULL || rel[0] == '\0' || strchr(rel, '/') != NULL ||
            strchr(rel, '\\') != NULL) {
            continue;
        }
        if (dep_has_suffix(rel, ".java") || dep_has_suffix(rel, ".kt") ||
            dep_has_suffix(rel, ".kts")) {
            (void)try_enqueue_file(dir, rel, queue);
        }
    }
    fci_str_list_free(&files);
    return true;
}

static bool java_try_roots(const char *slash, bool wildcard_pkg,
                           const char *workspace_root,
                           const char *const *search_dirs, size_t search_dir_count,
                           path_queue_t *queue, bool *opaque) {
    static const char *const k_roots[] = {"", "src/main/java", "src/main/kotlin", "src"};
    for (size_t i = 0U; i < search_dir_count; ++i) {
        char base[FCI_MAX_PATH];
        if (!resolve_search_base(search_dirs[i], workspace_root, base, sizeof(base))) {
            continue;
        }
        bool ok = wildcard_pkg ? java_enqueue_package_in_base(base, slash, queue, opaque)
                               : java_enqueue_class_in_base(base, slash, queue);
        if (ok) return true;
    }
    if (workspace_root != NULL && workspace_root[0] != '\0') {
        for (size_t r = 0U; r < sizeof(k_roots) / sizeof(k_roots[0]); ++r) {
            char base[FCI_MAX_PATH];
            if (k_roots[r][0] == '\0') {
                (void)snprintf(base, sizeof(base), "%s", workspace_root);
            } else if (fci_path_join(base, sizeof(base), workspace_root, k_roots[r]) != FCI_OK) {
                continue;
            }
            bool ok = wildcard_pkg ? java_enqueue_package_in_base(base, slash, queue, opaque)
                                   : java_enqueue_class_in_base(base, slash, queue);
            if (ok) return true;
        }
    }
    return false;
}

static bool java_resolve_class(const char *slash,
                               const char *workspace_root,
                               const char *const *search_dirs, size_t search_dir_count,
                               path_queue_t *queue, bool *opaque) {
    char prefix[512];
    int n = snprintf(prefix, sizeof(prefix), "%s", slash);
    if (n <= 0 || (size_t)n >= sizeof(prefix)) return false;
    for (;;) {
        if (java_try_roots(prefix, false, workspace_root, search_dirs,
                           search_dir_count, queue, opaque)) {
            return true;
        }
        char *last_sl = strrchr(prefix, '/');
        if (last_sl == NULL) break;
        *last_sl = '\0';
        if (prefix[0] == '\0') break;
    }
    return false;
}

/* Blank comments and string/char/text-block literals with spaces (preserving
 * line breaks) so Java/Kotlin imports after leading/trailing block comments
 * and outside literals are parsed reliably. */
static uint8_t *dep_sanitize_java(const uint8_t *buf, size_t len, bool *opaque) {
    uint8_t *out = (uint8_t *)malloc(len + 1U);
    if (out == NULL) {
        if (opaque != NULL) *opaque = true;
        return NULL;
    }
    size_t i = 0U;
    while (i < len) {
        uint8_t c = buf[i];
        if (c == (uint8_t)'/' && i + 1U < len && buf[i + 1U] == (uint8_t)'/') {
            out[i] = (uint8_t)' ';
            i++;
            while (i < len && buf[i] != (uint8_t)'\n') {
                out[i] = (uint8_t)' ';
                i++;
            }
            continue;
        }
        if (c == (uint8_t)'/' && i + 1U < len && buf[i + 1U] == (uint8_t)'*') {
            out[i] = (uint8_t)' ';
            out[i + 1U] = (uint8_t)' ';
            i += 2U;
            bool closed = false;
            while (i < len) {
                if (buf[i] == (uint8_t)'*' && i + 1U < len && buf[i + 1U] == (uint8_t)'/') {
                    out[i] = (uint8_t)' ';
                    out[i + 1U] = (uint8_t)' ';
                    i += 2U;
                    closed = true;
                    break;
                }
                out[i] = (buf[i] == (uint8_t)'\n') ? (uint8_t)'\n' : (uint8_t)' ';
                i++;
            }
            if (!closed && opaque != NULL) *opaque = true;
            continue;
        }
        if (c == (uint8_t)'"' && i + 2U < len &&
            buf[i + 1U] == (uint8_t)'"' && buf[i + 2U] == (uint8_t)'"') {
            out[i] = out[i + 1U] = out[i + 2U] = (uint8_t)' ';
            i += 3U;
            bool closed = false;
            while (i < len) {
                if (buf[i] == (uint8_t)'\\' && i + 1U < len) {
                    out[i] = (uint8_t)' ';
                    out[i + 1U] = (buf[i + 1U] == (uint8_t)'\n') ? (uint8_t)'\n' : (uint8_t)' ';
                    i += 2U;
                    continue;
                }
                if (buf[i] == (uint8_t)'"' && i + 2U < len &&
                    buf[i + 1U] == (uint8_t)'"' && buf[i + 2U] == (uint8_t)'"') {
                    out[i] = out[i + 1U] = out[i + 2U] = (uint8_t)' ';
                    i += 3U;
                    closed = true;
                    break;
                }
                out[i] = (buf[i] == (uint8_t)'\n') ? (uint8_t)'\n' : (uint8_t)' ';
                i++;
            }
            if (!closed && opaque != NULL) *opaque = true;
            continue;
        }
        if (c == (uint8_t)'"' || c == (uint8_t)'\'') {
            out[i] = (uint8_t)' ';
            i++;
            bool closed = false;
            while (i < len) {
                if (buf[i] == (uint8_t)'\\' && i + 1U < len) {
                    out[i] = (uint8_t)' ';
                    out[i + 1U] = (buf[i + 1U] == (uint8_t)'\n') ? (uint8_t)'\n' : (uint8_t)' ';
                    i += 2U;
                    continue;
                }
                if (buf[i] == (uint8_t)'\n') {
                    out[i] = (uint8_t)'\n';
                    i++;
                    if (opaque != NULL) *opaque = true;
                    break;
                }
                if (buf[i] == c) {
                    out[i] = (uint8_t)' ';
                    i++;
                    closed = true;
                    break;
                }
                out[i] = (uint8_t)' ';
                i++;
            }
            if (!closed && opaque != NULL) *opaque = true;
            continue;
        }
        out[i] = c;
        i++;
    }
    out[len] = '\0';
    return out;
}

/* Scan Java / Kotlin sources: direct same-package siblings, `import [static]
 * a.b.ClassName;`, wildcard package/static imports (`a.b.*`), nested/member
 * imports and several import declarations on one line. */
static void scan_java_buffer(const uint8_t *buf, size_t len,
                             const char *current_file,
                             const char *workspace_root,
                             const char *const *search_dirs, size_t search_dir_count,
                             dep_set_t *visited_dirs, path_queue_t *queue,
                             size_t *unresolved_sys, bool *opaque) {
    char cur_dir[FCI_MAX_PATH];
    dir_of_path(current_file, cur_dir, sizeof(cur_dir));
    enqueue_dir_siblings(cur_dir, ".java", false, current_file, visited_dirs, queue, opaque);
    enqueue_dir_siblings(cur_dir, ".kt",   false, current_file, visited_dirs, queue, opaque);
    enqueue_dir_siblings(cur_dir, ".kts",  false, current_file, visited_dirs, queue, opaque);

    uint8_t *clean = dep_sanitize_java(buf, len, opaque);
    if (clean == NULL) {
        return;
    }
    size_t pos = 0U;
    while (pos < len) {
        size_t         nl_off   = fci_find_byte(clean + pos, len - pos, '\n');
        size_t         line_end = pos + nl_off;
        size_t         line_len = nl_off;
        const uint8_t *line     = clean + pos;

        if (line_len > 0 && line[line_len - 1U] == '\r') {
            line_len--;
        }

        size_t clen = line_len;
        size_t k = 0U;
        while (k < clen) {
            while (k < clen && (line[k] == ' ' || line[k] == '\t' || line[k] == ';')) k++;
            if (!(k + 7U <= clen && memcmp(line + k, "import", 6U) == 0 &&
                  (line[k + 6U] == ' ' || line[k + 6U] == '\t'))) {
                break;
            }
            k += 6U;
            while (k < clen && (line[k] == ' ' || line[k] == '\t')) k++;
            bool is_static = false;
            if (k + 7U <= clen && memcmp(line + k, "static", 6U) == 0 &&
                (line[k + 6U] == ' ' || line[k + 6U] == '\t')) {
                is_static = true;
                k += 6U;
                while (k < clen && (line[k] == ' ' || line[k] == '\t')) k++;
            }
            size_t s0 = k;
            while (k < clen && (is_path_ident_char(line[k]) || line[k] == '*')) k++;
            size_t sl = k - s0;
            if (sl > 0U && sl < 400U) {
                char raw[400];
                memcpy(raw, line + s0, sl);
                raw[sl] = '\0';
                bool wildcard = (sl >= 2U && raw[sl - 2U] == '.' && raw[sl - 1U] == '*');
                if (wildcard) {
                    raw[sl - 2U] = '\0';
                }
                if (is_static && !wildcard) {
                    char *last_dot = strrchr(raw, '.');
                    if (last_dot != NULL) {
                        *last_dot = '\0';
                    } else {
                        raw[0] = '\0';
                    }
                }
                if (raw[0] != '\0') {
                    char slash[400];
                    size_t rl = strlen(raw);
                    for (size_t i = 0U; i < rl; ++i) {
                        slash[i] = (raw[i] == '.') ? '/' : raw[i];
                    }
                    slash[rl] = '\0';
                    bool found = (wildcard && !is_static)
                                     ? (java_try_roots(slash, true, workspace_root,
                                                       search_dirs, search_dir_count,
                                                       queue, opaque) ||
                                        java_resolve_class(slash, workspace_root,
                                                           search_dirs, search_dir_count,
                                                           queue, opaque))
                                     : java_resolve_class(slash, workspace_root,
                                                          search_dirs, search_dir_count,
                                                          queue, opaque);
                    if (!found) (*unresolved_sys)++;
                }
            }
            while (k < clen && line[k] != ';') {
                if (line[k] == ' ' || line[k] == '\t') {
                    k++;
                    continue;
                }
                /* Kotlin alias (`as Name`) or other trailing tokens end this import. */
                break;
            }
        }
        pos = (line_end < len) ? (line_end + 1U) : len;
    }
    free(clean);
}

static size_t csharp_parse_dotted(const uint8_t *line, size_t len, size_t *pos,
                                  char *out, size_t out_cap) {
    size_t p = *pos;
    while (p < len && (line[p] == ' ' || line[p] == '\t')) p++;
    if (p + 8U <= len && memcmp(line + p, "global::", 8U) == 0) {
        p += 8U;
    }
    size_t s0 = p;
    while (p < len && is_path_ident_char(line[p])) p++;
    size_t sl = p - s0;
    if (sl == 0U || sl >= out_cap) return 0U;
    memcpy(out, line + s0, sl);
    out[sl] = '\0';
    *pos = p;
    return sl;
}

static bool csharp_first_ns_matches_path(const char *raw, const char *cur_dir) {
    const char *dot = strchr(raw, '.');
    size_t      nlen = (dot != NULL) ? (size_t)(dot - raw) : strlen(raw);
    if (nlen == 0U) return false;
    char dir[FCI_MAX_PATH];
    (void)snprintf(dir, sizeof(dir), "%s", cur_dir);
    for (unsigned step = 0U; step < 64U; ++step) {
        const char *base = dir;
        for (const char *p = dir; *p != '\0'; ++p) {
            if (*p == '/' || *p == '\\') base = p + 1;
        }
        size_t blen = strlen(base);
        if (blen == nlen) {
            bool eq = true;
            for (size_t i = 0U; i < nlen; ++i) {
                unsigned char a = (unsigned char)base[i];
                unsigned char b = (unsigned char)raw[i];
                if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + ('a' - 'A'));
                if (b >= 'A' && b <= 'Z') b = (unsigned char)(b + ('a' - 'A'));
                if (a != b) {
                    eq = false;
                    break;
                }
            }
            if (eq) return true;
        }
        char parent[FCI_MAX_PATH];
        dir_of_path(dir, parent, sizeof(parent));
        if (strcmp(parent, dir) == 0) break;
        (void)snprintf(dir, sizeof(dir), "%s", parent);
    }
    return false;
}

static bool csharp_resolve_using(const char *raw, const char *cur_dir,
                                 const char *workspace_root,
                                 const char *const *search_dirs, size_t search_dir_count,
                                 dep_set_t *visited_dirs, path_queue_t *queue,
                                 bool *opaque) {
    char slash[400];
    size_t raw_len = strlen(raw);
    if (raw_len == 0U || raw_len >= sizeof(slash)) return false;
    for (size_t i = 0U; i < raw_len; ++i) {
        slash[i] = (raw[i] == '.') ? '/' : raw[i];
    }
    slash[raw_len] = '\0';

    for (;;) {
        bool found = false;
        char rel_cs[420];
        (void)snprintf(rel_cs, sizeof(rel_cs), "%s.cs", slash);
        for (size_t i = 0U; i < search_dir_count && !found; ++i) {
            char base[FCI_MAX_PATH];
            char cand[FCI_MAX_PATH];
            if (!resolve_search_base(search_dirs[i], workspace_root, base, sizeof(base))) {
                continue;
            }
            if (try_enqueue_file(base, rel_cs, queue)) {
                found = true;
            } else if (fci_path_join(cand, sizeof(cand), base, slash) == FCI_OK &&
                       fci_is_dir(cand)) {
                enqueue_dir_siblings(cand, ".cs", false, NULL, visited_dirs, queue, opaque);
                found = true;
            }
        }
        if (!found && workspace_root != NULL && workspace_root[0] != '\0') {
            char cand[FCI_MAX_PATH];
            if (try_enqueue_file(workspace_root, rel_cs, queue)) {
                found = true;
            } else if (fci_path_join(cand, sizeof(cand), workspace_root, slash) == FCI_OK &&
                       fci_is_dir(cand)) {
                enqueue_dir_siblings(cand, ".cs", false, NULL, visited_dirs, queue, opaque);
                found = true;
            }
        }
        if (found) return true;
        char *last_sl = strrchr(slash, '/');
        if (last_sl == NULL) break;
        *last_sl = '\0';
        if (slash[0] == '\0') break;
    }

    /* Nested project layouts (e.g. src/App/Models/User.cs with `using App.Models`):
     * the namespace root maps to the project directory, not the workspace root.
     * Try every namespace suffix under every ancestor of the current source. */
    char orig_slash[400];
    for (size_t i = 0U; i < raw_len; ++i) {
        orig_slash[i] = (raw[i] == '.') ? '/' : raw[i];
    }
    orig_slash[raw_len] = '\0';
    char anc[FCI_MAX_PATH];
    (void)snprintf(anc, sizeof(anc), "%s", cur_dir);
    for (unsigned step = 0U; step < 64U; ++step) {
        const char *seg = orig_slash;
        for (;;) {
            char rel_cs[420];
            char cand[FCI_MAX_PATH];
            (void)snprintf(rel_cs, sizeof(rel_cs), "%s.cs", seg);
            if (try_enqueue_file(anc, rel_cs, queue)) {
                return true;
            }
            if (fci_path_join(cand, sizeof(cand), anc, seg) == FCI_OK &&
                fci_is_dir(cand)) {
                enqueue_dir_siblings(cand, ".cs", false, NULL, visited_dirs, queue, opaque);
                return true;
            }
            const char *next = strchr(seg, '/');
            if (next == NULL) break;
            seg = next + 1;
        }
        char parent[FCI_MAX_PATH];
        dir_of_path(anc, parent, sizeof(parent));
        if (strcmp(parent, anc) == 0) break;
        (void)snprintf(anc, sizeof(anc), "%s", parent);
    }

    /* Unresolved namespace whose root segment matches an enclosing directory
     * name is almost certainly internal (source-generated or missing file):
     * mark opaque instead of silently caching a stale dependency graph. */
    if (opaque != NULL && csharp_first_ns_matches_path(raw, cur_dir)) {
        *opaque = true;
    }
    return false;
}

/* Scan C# sources: same-directory sibling .cs files + `using [global]
 * [static] Namespace.Sub;` including aliases (`using A = Ns.Type;`) and
 * multiple directives on one line. */
static void scan_csharp_buffer(const uint8_t *buf, size_t len,
                               const char *current_file,
                               const char *workspace_root,
                               const char *const *search_dirs, size_t search_dir_count,
                               dep_set_t *visited_dirs, path_queue_t *queue,
                               size_t *unresolved_sys, bool *opaque) {
    char cur_dir[FCI_MAX_PATH];
    dir_of_path(current_file, cur_dir, sizeof(cur_dir));
    enqueue_dir_siblings(cur_dir, ".cs", false, current_file, visited_dirs, queue, opaque);

    bool   in_block_comment = false;
    size_t pos              = 0;

    while (pos < len) {
        size_t         nl_off   = fci_find_byte(buf + pos, len - pos, '\n');
        size_t         line_end = pos + nl_off;
        size_t         line_len = nl_off;
        const uint8_t *line     = buf + pos;

        if (line_len > 0 && line[line_len - 1U] == '\r') {
            line_len--;
        }

        if (!in_block_comment) {
            size_t clen = strip_line_comment(line, line_len, false);
            size_t k = 0U;
            while (k < clen) {
                while (k < clen && (line[k] == ' ' || line[k] == '\t' || line[k] == ';')) k++;
                if (k >= clen) break;
                size_t q = k;
                if (q + 7U <= clen && memcmp(line + q, "global", 6U) == 0 &&
                    (line[q + 6U] == ' ' || line[q + 6U] == '\t')) {
                    q += 6U;
                    while (q < clen && (line[q] == ' ' || line[q] == '\t')) q++;
                }
                if (!(q + 6U <= clen && memcmp(line + q, "using", 5U) == 0 &&
                      (line[q + 5U] == ' ' || line[q + 5U] == '\t'))) {
                    break;
                }
                q += 5U;
                while (q < clen && (line[q] == ' ' || line[q] == '\t')) q++;
                if (q + 7U <= clen && memcmp(line + q, "static", 6U) == 0 &&
                    (line[q + 6U] == ' ' || line[q + 6U] == '\t')) {
                    q += 6U;
                    while (q < clen && (line[q] == ' ' || line[q] == '\t')) q++;
                }
                char raw[400];
                size_t sl = csharp_parse_dotted(line, clen, &q, raw, sizeof(raw));
                if (sl == 0U) break;
                while (q < clen && (line[q] == ' ' || line[q] == '\t')) q++;
                if (q < clen && line[q] == '=') {
                    q++;
                    sl = csharp_parse_dotted(line, clen, &q, raw, sizeof(raw));
                    if (sl == 0U) break;
                    while (q < clen && (line[q] == ' ' || line[q] == '\t')) q++;
                }
                if (q < clen && line[q] == ';') {
                    if (!csharp_resolve_using(raw, cur_dir, workspace_root, search_dirs,
                                              search_dir_count, visited_dirs, queue, opaque)) {
                        (*unresolved_sys)++;
                    }
                    k = q + 1U;
                } else {
                    break;
                }
            }
        }

        update_c_comments(line, line_len, &in_block_comment);
        pos = (line_end < len) ? (line_end + 1U) : len;
    }
}

static bool swift_word_at(const uint8_t *line, size_t len, size_t pos,
                          const char *word) {
    size_t wl = strlen(word);
    if (wl == 0U || pos + wl > len || memcmp(line + pos, word, wl) != 0) return false;
    if (pos > 0U && is_ident_char(line[pos - 1U])) return false;
    if (pos + wl < len && is_ident_char(line[pos + wl])) return false;
    return true;
}

/* Skip balanced parentheses starting at line[(*p) == '(' (best effort). */
static void swift_skip_parens(const uint8_t *line, size_t len, size_t *p) {
    if (*p >= len || line[*p] != (uint8_t)'(') return;
    size_t q = *p + 1U;
    unsigned depth = 1U;
    uint8_t quote = 0U;
    while (q < len && depth > 0U) {
        uint8_t c = line[q++];
        if (quote != 0U) {
            if (c == (uint8_t)'\\') q++;
            else if (c == quote) quote = 0U;
            continue;
        }
        if (c == (uint8_t)'"' || c == (uint8_t)'\'') quote = c;
        else if (c == (uint8_t)'(') depth++;
        else if (c == (uint8_t)')') depth--;
    }
    *p = q;
}

/* Blank Swift comments (nested block comments and line comments), ordinary
 * strings, raw strings and multiline """ strings, preserving line breaks so
 * comment openers or quote characters inside string literals cannot hide later imports. */
static uint8_t *dep_sanitize_swift(const uint8_t *buf, size_t len, bool *opaque) {
    uint8_t *out = (uint8_t *)malloc(len + 1U);
    if (out == NULL) {
        if (opaque != NULL) *opaque = true;
        return NULL;
    }
    size_t i = 0U;
    while (i < len) {
        uint8_t c = buf[i];
        if (c == (uint8_t)'/' && i + 1U < len && buf[i + 1U] == (uint8_t)'/') {
            out[i] = (uint8_t)' ';
            i++;
            while (i < len && buf[i] != (uint8_t)'\n') {
                out[i] = (uint8_t)' ';
                i++;
            }
            continue;
        }
        if (c == (uint8_t)'/' && i + 1U < len && buf[i + 1U] == (uint8_t)'*') {
            unsigned depth = 1U;
            out[i] = (uint8_t)' ';
            out[i + 1U] = (uint8_t)' ';
            i += 2U;
            while (i < len && depth > 0U) {
                if (i + 1U < len && buf[i] == (uint8_t)'/' && buf[i + 1U] == (uint8_t)'*') {
                    out[i] = (uint8_t)' ';
                    out[i + 1U] = (uint8_t)' ';
                    i += 2U;
                    depth++;
                } else if (i + 1U < len && buf[i] == (uint8_t)'*' && buf[i + 1U] == (uint8_t)'/') {
                    out[i] = (uint8_t)' ';
                    out[i + 1U] = (uint8_t)' ';
                    i += 2U;
                    depth--;
                } else {
                    out[i] = (buf[i] == (uint8_t)'\n') ? (uint8_t)'\n' : (uint8_t)' ';
                    i++;
                }
            }
            if (depth != 0U && opaque != NULL) *opaque = true;
            continue;
        }

        size_t start = i;
        size_t hashes = 0U;
        size_t j = i;
        if (buf[j] == (uint8_t)'#') {
            while (j < len && buf[j] == (uint8_t)'#') {
                hashes++;
                j++;
            }
            if (j >= len || buf[j] != (uint8_t)'"') {
                out[i] = buf[i];
                i++;
                continue;
            }
        } else if (buf[j] != (uint8_t)'"') {
            out[i] = buf[i];
            i++;
            continue;
        }
        bool triple = (j + 2U < len && buf[j + 1U] == (uint8_t)'"' &&
                       buf[j + 2U] == (uint8_t)'"');
        size_t open = hashes + (triple ? 3U : 1U);
        for (size_t k = 0U; k < open && start + k < len; ++k) {
            out[start + k] = (uint8_t)' ';
        }
        i = start + open;
        bool closed = false;
        while (i < len) {
            if (triple) {
                if (buf[i] == (uint8_t)'"' && i + 2U < len &&
                    buf[i + 1U] == (uint8_t)'"' && buf[i + 2U] == (uint8_t)'"') {
                    size_t k = i + 3U;
                    size_t m = 0U;
                    while (m < hashes && k + m < len && buf[k + m] == (uint8_t)'#') m++;
                    if (m == hashes) {
                        for (size_t t = 0U; t < 3U + hashes && i + t < len; ++t) {
                            out[i + t] = (uint8_t)' ';
                        }
                        i += 3U + hashes;
                        closed = true;
                        break;
                    }
                }
            } else if (buf[i] == (uint8_t)'"') {
                size_t k = i + 1U;
                size_t m = 0U;
                while (m < hashes && k + m < len && buf[k + m] == (uint8_t)'#') m++;
                if (m == hashes) {
                    for (size_t t = 0U; t < 1U + hashes && i + t < len; ++t) {
                        out[i + t] = (uint8_t)' ';
                    }
                    i += 1U + hashes;
                    closed = true;
                    break;
                }
            }
            if (buf[i] == (uint8_t)'\\') {
                if (hashes == 0U) {
                    out[i] = (uint8_t)' ';
                    i++;
                    if (i < len) {
                        out[i] = (buf[i] == (uint8_t)'\n') ? (uint8_t)'\n' : (uint8_t)' ';
                        i++;
                    }
                    continue;
                }
                size_t k = i + 1U;
                size_t m = 0U;
                while (m < hashes && k + m < len && buf[k + m] == (uint8_t)'#') m++;
                if (m == hashes && k + m < len) {
                    for (size_t t = 0U; t <= hashes && i + t < len; ++t) {
                        out[i + t] = (uint8_t)' ';
                    }
                    if (k + m < len) out[k + m] = (uint8_t)' ';
                    i = k + m + 1U;
                    continue;
                }
                out[i] = (uint8_t)' ';
                i++;
                continue;
            }
            if (!triple && (buf[i] == (uint8_t)'\n' || buf[i] == (uint8_t)'\r')) {
                if (opaque != NULL) *opaque = true;
                break;
            }
            out[i] = (buf[i] == (uint8_t)'\n') ? (uint8_t)'\n' : (uint8_t)' ';
            i++;
        }
        if (!closed && opaque != NULL) *opaque = true;
    }
    out[len] = '\0';
    return out;
}

/* Scan Swift sources: same-module sibling .swift files + `import [kind] Module`
 * under search dirs / Sources/<Module>, including attributes (@testable, ...)
 * and access-level modifiers (public/private/...). */
static void scan_swift_buffer(const uint8_t *buf, size_t len,
                              const char *current_file,
                              const char *workspace_root,
                              const char *const *search_dirs, size_t search_dir_count,
                              dep_set_t *visited_dirs, path_queue_t *queue,
                              size_t *unresolved_sys, bool *opaque) {
    static const char *const k_modifiers[] = {
        "public", "internal", "package", "private", "fileprivate"
    };
    static const char *const k_kinds[] = {
        "typealias", "struct", "class", "enum", "protocol", "let", "var", "func"
    };
    char cur_dir[FCI_MAX_PATH];
    dir_of_path(current_file, cur_dir, sizeof(cur_dir));
    char module_dir[FCI_MAX_PATH];
    swift_module_dir(current_file, module_dir, sizeof(module_dir));
    enqueue_dir_tree(module_dir, ".swift", current_file, visited_dirs, queue, opaque);

    uint8_t *clean = dep_sanitize_swift(buf, len, opaque);
    if (clean == NULL) {
        return;
    }
    size_t pos = 0U;
    while (pos < len) {
        size_t         nl_off   = fci_find_byte(clean + pos, len - pos, '\n');
        size_t         line_end = pos + nl_off;
        size_t         line_len = nl_off;
        const uint8_t *line     = clean + pos;

        if (line_len > 0 && line[line_len - 1U] == '\r') {
            line_len--;
        }

        size_t clen = line_len;
        size_t k = 0U;
        while (k < clen) {
            while (k < clen && (line[k] == ' ' || line[k] == '\t' || line[k] == ';')) k++;
            if (k >= clen) break;
            size_t q = k;
            for (;;) {
                while (q < clen && (line[q] == ' ' || line[q] == '\t')) q++;
                if (q < clen && line[q] == (uint8_t)'@') {
                    q++;
                    while (q < clen && (isalnum(line[q]) || line[q] == '_')) q++;
                    while (q < clen && (line[q] == ' ' || line[q] == '\t')) q++;
                    if (q < clen && line[q] == '(') {
                        swift_skip_parens(line, clen, &q);
                    }
                    continue;
                }
                bool matched_mod = false;
                for (size_t i = 0U; i < sizeof(k_modifiers) / sizeof(k_modifiers[0]); ++i) {
                    if (swift_word_at(line, clen, q, k_modifiers[i])) {
                        q += strlen(k_modifiers[i]);
                        matched_mod = true;
                        break;
                    }
                }
                if (matched_mod) continue;
                break;
            }
            if (!(q + 7U <= clen && memcmp(line + q, "import", 6U) == 0 &&
                  (line[q + 6U] == ' ' || line[q + 6U] == '\t'))) {
                break;
            }
            q += 6U;
            while (q < clen && (line[q] == ' ' || line[q] == '\t')) q++;
            for (size_t i = 0U; i < sizeof(k_kinds) / sizeof(k_kinds[0]); ++i) {
                if (swift_word_at(line, clen, q, k_kinds[i])) {
                    q += strlen(k_kinds[i]);
                    while (q < clen && (line[q] == ' ' || line[q] == '\t')) q++;
                    break;
                }
            }
            size_t s0 = q;
            while (q < clen && is_ident_char(line[q])) q++;
            size_t sl = q - s0;
            if (sl > 0U && sl < 128U) {
                char mod[128];
                memcpy(mod, line + s0, sl);
                mod[sl] = '\0';
                bool found = false;
                for (size_t i = 0U; i < search_dir_count && !found; ++i) {
                    char base[FCI_MAX_PATH];
                    char cand[FCI_MAX_PATH];
                    if (resolve_search_base(search_dirs[i], workspace_root, base, sizeof(base)) &&
                        fci_path_join(cand, sizeof(cand), base, mod) == FCI_OK &&
                        fci_is_dir(cand)) {
                        enqueue_dir_tree(cand, ".swift", NULL, visited_dirs, queue, opaque);
                        found = true;
                    }
                }
                if (!found && workspace_root != NULL && workspace_root[0] != '\0') {
                    char src_mod[256];
                    char cand[FCI_MAX_PATH];
                    (void)snprintf(src_mod, sizeof(src_mod), "Sources/%s", mod);
                    if (fci_path_join(cand, sizeof(cand), workspace_root, src_mod) == FCI_OK &&
                        fci_is_dir(cand)) {
                        enqueue_dir_tree(cand, ".swift", NULL, visited_dirs, queue, opaque);
                        found = true;
                    }
                }
                if (!found) {
                    (*unresolved_sys)++;
                }
            }
            /* Advance past the rest of this import declaration to a possible `;`. */
            k = q;
            while (k < clen && line[k] != (uint8_t)';') k++;
            if (k < clen) k++;
        }
        pos = (line_end < len) ? (line_end + 1U) : len;
    }
    free(clean);
}

static int cmp_dep_node_ptr(const void *a, const void *b) {
    const dep_node_t *const *pa = (const dep_node_t *const *)a;
    const dep_node_t *const *pb = (const dep_node_t *const *)b;
    return strcmp((*pa)->path, (*pb)->path);
}

typedef struct {
    const char **items;
    char       **owned;
    size_t       count;
    size_t       cap;
    size_t       owned_count;
    size_t       owned_cap;
} dep_dir_vec_t;

static void dep_dir_vec_free(dep_dir_vec_t *v) {
    if (v == NULL) return;
    for (size_t i = 0; i < v->owned_count; ++i) {
        free(v->owned[i]);
    }
    free(v->owned);
    free((void *)v->items);
    memset(v, 0, sizeof(*v));
}

static bool dep_dir_vec_push_ref(dep_dir_vec_t *v, const char *s) {
    if (s == NULL || s[0] == '\0') return true;
    if (v->count == v->cap) {
        size_t       ncap = (v->cap == 0U) ? 16U : (v->cap * 2U);
        const char **ni   = (const char **)realloc((void *)v->items, ncap * sizeof(const char *));
        if (ni == NULL) return false;
        v->items = ni;
        v->cap   = ncap;
    }
    v->items[v->count++] = s;
    return true;
}

static bool dep_dir_vec_push_copy(dep_dir_vec_t *v, const char *s, size_t len) {
    if (v->owned_count == v->owned_cap) {
        size_t ncap = (v->owned_cap == 0U) ? 16U : (v->owned_cap * 2U);
        char **no   = (char **)realloc(v->owned, ncap * sizeof(char *));
        if (no == NULL) return false;
        v->owned     = no;
        v->owned_cap = ncap;
    }
    char *cp = (char *)malloc(len + 1U);
    if (cp == NULL) return false;
    memcpy(cp, s, len);
    cp[len] = '\0';
    v->owned[v->owned_count++] = cp;
    return dep_dir_vec_push_ref(v, cp);
}

static bool dep_dir_vec_append_env(dep_dir_vec_t *v, const char *env_name,
                                   char sep, bool empty_is_dot, bool strip_quotes) {
    const char *ev = fci_getenv(env_name);
    if (ev == NULL || ev[0] == '\0') {
        return true;
    }
    const char *p = ev;
    for (;;) {
        const char *q    = strchr(p, sep);
        size_t      slen = (q != NULL) ? (size_t)(q - p) : strlen(p);
        const char *seg  = p;
        if (strip_quotes) {
            while (slen > 0U && (seg[0] == ' ' || seg[0] == '\t')) { seg++; slen--; }
            while (slen > 0U && (seg[slen - 1U] == ' ' || seg[slen - 1U] == '\t')) { slen--; }
            if (slen >= 2U && seg[0] == '"' && seg[slen - 1U] == '"') {
                seg++;
                slen -= 2U;
            }
        }
        if (slen == 0U) {
            if (empty_is_dot && !dep_dir_vec_push_ref(v, ".")) {
                return false;
            }
        } else {
            if (!dep_dir_vec_push_copy(v, seg, slen)) {
                return false;
            }
        }
        if (q == NULL) break;
        p = q + 1;
    }
    return true;
}

static void dep_detect_entry_c_dialects(const char *const *entry_files, size_t entry_count,
                                        bool force_cpp, bool force_objc,
                                        bool *want_c, bool *want_cpp,
                                        bool *want_objc, bool *want_objcpp) {
    *want_c      = false;
    *want_cpp    = false;
    *want_objc   = false;
    *want_objcpp = false;
    for (size_t i = 0; i < entry_count; ++i) {
        const char *ep = entry_files[i];
        if (ep == NULL || ep[0] == '\0') continue;
        const char *dot = strrchr(ep, '.');
        if (dot == NULL) continue;
        if (dep_ascii_ieq(dot, ".mm")) {
            *want_objcpp = true;
        } else if (dep_ascii_ieq(dot, ".m")) {
            if (force_cpp) *want_objcpp = true;
            else *want_objc = true;
        } else if (strcmp(dot, ".C") == 0 ||
                   dep_ascii_ieq(dot, ".cc") || dep_ascii_ieq(dot, ".cpp") ||
                   dep_ascii_ieq(dot, ".cxx") || dep_ascii_ieq(dot, ".c++") ||
                   dep_ascii_ieq(dot, ".cp") || dep_ascii_ieq(dot, ".hh") ||
                   dep_ascii_ieq(dot, ".hpp") || dep_ascii_ieq(dot, ".hxx") ||
                   dep_ascii_ieq(dot, ".cu")) {
            *want_cpp = true;
        } else if (strcmp(dot, ".c") == 0 || dep_ascii_ieq(dot, ".i")) {
            if (force_objc && force_cpp) *want_objcpp = true;
            else if (force_objc) *want_objc = true;
            else if (force_cpp) *want_cpp = true;
            else *want_c = true;
        }
    }
    if (!*want_c && !*want_cpp && !*want_objc && !*want_objcpp) {
        if (force_objc && force_cpp) *want_objcpp = true;
        else if (force_objc) *want_objc = true;
        else if (force_cpp) *want_cpp = true;
        else {
            *want_c   = true;
            *want_cpp = true;
        }
    }
}

static bool dep_is_primary_source_ext(const char *path) {
    if (path == NULL) {
        return false;
    }
    const char *slash = strrchr(path, '/');
    const char *bs    = strrchr(path, '\\');
    const char *base  = (slash != NULL && (bs == NULL || slash > bs)) ? (slash + 1)
                        : ((bs != NULL) ? (bs + 1) : path);
    const char *dot   = strrchr(base, '.');
    if (dot == NULL) {
        return false;
    }
    return dep_ascii_ieq(dot, ".c")   || dep_ascii_ieq(dot, ".cc")  ||
           dep_ascii_ieq(dot, ".cpp") || dep_ascii_ieq(dot, ".cxx") ||
           dep_ascii_ieq(dot, ".c++") || dep_ascii_ieq(dot, ".cp")  ||
           dep_ascii_ieq(dot, ".m")   || dep_ascii_ieq(dot, ".mm")  ||
           dep_ascii_ieq(dot, ".cu")  || dep_ascii_ieq(dot, ".s")   ||
           dep_ascii_ieq(dot, ".sx");
}

/* GCC automatically prefers <header>.gch (a PCH file, or a directory of
 * flag-specific PCHs) when it resolves an include. The header bytes alone do
 * not describe the compiled result, so hash the implicit PCH tree as part of
 * the dependency set. */
static fci_status_t dep_hash_implicit_gch(fci_statcache_t *sc, const char *path,
                                          dep_set_t *seen,
                                          fci_dep_scan_result_t *out,
                                          fci_err_t *err) {
    char gch[FCI_MAX_PATH];
    int  n = snprintf(gch, sizeof(gch), "%s.gch", path);
    if (n <= 0 || (size_t)n >= sizeof(gch)) {
        return FCI_OK;
    }
    fci_stat_t st;
    if (fci_stat(gch, &st) != FCI_OK || !st.exists) {
        return FCI_OK;
    }

    fci_digest_t dig;
    uint64_t     bytes = 0U;
    if (st.is_dir) {
        fci_str_list_t files;
        memset(&files, 0, sizeof(files));
        fci_status_t ws = fci_walk_files_strict(gch, true, false, &files, err);
        if (ws != FCI_OK) {
            return ws;
        }
        fci_blake3_t acc;
        fci_blake3_init(&acc);
        for (size_t i = 0U; i < files.count; ++i) {
            char full[FCI_MAX_PATH];
            if (fci_path_join(full, sizeof(full), gch, files.paths[i]) != FCI_OK) {
                continue;
            }
            fci_digest_t fd;
            uint64_t     fb = 0U;
            if (fci_statcache_hash_file(sc, full, &fd, &fb, NULL, err) != FCI_OK) {
                fci_str_list_free(&files);
                return FCI_ERR_IO;
            }
            uint64_t rl = (uint64_t)strlen(files.paths[i]);
            uint8_t  le[8];
            fci_store_le64(le, rl);
            fci_blake3_update(&acc, le, 8U);
            fci_blake3_update(&acc, files.paths[i], (size_t)rl);
            fci_blake3_update(&acc, fd.bytes, 32U);
            bytes += fb;
        }
        fci_str_list_free(&files);
        fci_blake3_final(&acc, &dig);
    } else {
        if (fci_statcache_hash_file(sc, gch, &dig, &bytes, NULL, err) != FCI_OK) {
            return FCI_ERR_IO;
        }
    }

    uint64_t gh = fci_mix64(gch, strlen(gch), 0x9E3779B97F4A7C15ULL);
    if (dep_set_contains(seen, gch, gh)) {
        return FCI_OK;
    }
    if (!dep_set_insert(seen, gch, gh, &dig)) {
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM inserting implicit PCH node");
    }
    out->files_scanned++;
    out->bytes_scanned += bytes;
    return FCI_OK;
}

fci_status_t fci_dep_scan_ex(fci_lang_t lang,
                             const char *workspace_root,
                             const char *const *entry_files, size_t entry_count,
                             const char *const *search_dirs, size_t search_dir_count,
                             const fci_dep_scan_c_opts_t *c_opts,
                             fci_statcache_t *statcache,
                             bool record_paths,
                             fci_dep_scan_result_t *out,
                             fci_err_t *err) {
    if (out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "null out in fci_dep_scan");
    }
    memset(out, 0, sizeof(*out));

    bool use_env_inc  = (c_opts != NULL) ? c_opts->use_env_includes : true;
    bool use_msvc_env = (c_opts != NULL) ? c_opts->use_msvc_env     : false;
    bool msvc_fi_ord  = (c_opts != NULL) ? (c_opts->use_msvc_env || c_opts->msvc_forced_include_order) : false;
    bool no_std_inc   = (c_opts != NULL) ? c_opts->no_std_inc       : false;
    bool no_std_pp    = (c_opts != NULL) ? c_opts->no_std_inc_pp    : false;
    bool force_cpp    = (c_opts != NULL) ? c_opts->force_cpp        : false;
    bool force_objc   = (c_opts != NULL) ? c_opts->force_objc       : false;
    bool chain_mode   = (c_opts != NULL) ? c_opts->msvc_includer_dirs : false;
    const char *relative_base = (c_opts != NULL) ? c_opts->relative_base : NULL;

    const char *const *quote_dirs           = (c_opts != NULL) ? c_opts->quote_dirs           : NULL;
    size_t             quote_dir_count      = (c_opts != NULL) ? c_opts->quote_dir_count      : 0U;
    const char *const *forced_includes      = (c_opts != NULL) ? c_opts->forced_includes      : NULL;
    size_t             forced_include_count = (c_opts != NULL) ? c_opts->forced_include_count : 0U;

    bool has_c_entries = (lang == FCI_LANG_C || lang == FCI_LANG_ASM);
    if (!has_c_entries && lang == FCI_LANG_AUTO) {
        for (size_t i = 0; i < entry_count; ++i) {
            if (entry_files[i] != NULL) {
                fci_lang_t el = fci_lang_detect_ext(entry_files[i]);
                if (el == FCI_LANG_C || el == FCI_LANG_ASM) {
                    has_c_entries = true;
                    break;
                }
            }
        }
    }

    dep_dir_vec_t      eff_dirs;
    memset(&eff_dirs, 0, sizeof(eff_dirs));
    const char *const *eff_search_dirs  = search_dirs;
    size_t             eff_search_count = search_dir_count;

    if (has_c_entries && (use_env_inc || use_msvc_env)) {
        for (size_t i = 0; i < search_dir_count; ++i) {
            if (!dep_dir_vec_push_ref(&eff_dirs, search_dirs[i])) {
                dep_dir_vec_free(&eff_dirs);
                return fci_err_set(err, FCI_ERR_NOMEM, "OOM copying dep_scan search dirs");
            }
        }
#if defined(FCI_OS_WINDOWS)
        const char posix_sep = ';';
#else
        const char posix_sep = ':';
#endif
        if (use_msvc_env) {
            if (!no_std_inc) {
                if (!dep_dir_vec_append_env(&eff_dirs, "INCLUDE", ';', false, true) ||
                    !dep_dir_vec_append_env(&eff_dirs, "EXTERNAL_INCLUDE", ';', false, true)) {
                    dep_dir_vec_free(&eff_dirs);
                    return fci_err_set(err, FCI_ERR_NOMEM, "OOM expanding MSVC include env");
                }
            }
        } else if (use_env_inc) {
            bool want_c = false, want_cpp = false, want_objc = false, want_objcpp = false;
            dep_detect_entry_c_dialects(entry_files, entry_count, force_cpp, force_objc,
                                        &want_c, &want_cpp, &want_objc, &want_objcpp);
            if (!dep_dir_vec_append_env(&eff_dirs, "CPATH", posix_sep, true, false)) {
                dep_dir_vec_free(&eff_dirs);
                return fci_err_set(err, FCI_ERR_NOMEM, "OOM expanding CPATH");
            }
            if (!no_std_inc) {
                if ((want_c && !dep_dir_vec_append_env(&eff_dirs, "C_INCLUDE_PATH", posix_sep, true, false)) ||
                    (want_cpp && !no_std_pp && !dep_dir_vec_append_env(&eff_dirs, "CPLUS_INCLUDE_PATH", posix_sep, true, false)) ||
                    (want_objc && !dep_dir_vec_append_env(&eff_dirs, "OBJC_INCLUDE_PATH", posix_sep, true, false)) ||
                    (want_objcpp && !no_std_pp && !dep_dir_vec_append_env(&eff_dirs, "OBJCPLUS_INCLUDE_PATH", posix_sep, true, false))) {
                    dep_dir_vec_free(&eff_dirs);
                    return fci_err_set(err, FCI_ERR_NOMEM, "OOM expanding C/C++ include env");
                }
            }
        }
        eff_search_dirs  = eff_dirs.items;
        eff_search_count = eff_dirs.count;
    }

    /* Non-C scanners resolve relative search/include directories against the
     * job working directory (relative_base), not always workspace_root. Make
     * those bases absolute once so every language scanner gets the same
     * compiler-cwd semantics for relative include dirs. */
    if (!has_c_entries && relative_base != NULL && relative_base[0] != '\0') {
        for (size_t i = 0; i < search_dir_count; ++i) {
            const char *sd = search_dirs[i];
            if (sd == NULL || sd[0] == '\0') {
                continue;
            }
            if (is_abs_path_str(sd)) {
                if (!dep_dir_vec_push_ref(&eff_dirs, sd)) {
                    dep_dir_vec_free(&eff_dirs);
                    return fci_err_set(err, FCI_ERR_NOMEM, "OOM copying dep_scan search dirs");
                }
                continue;
            }
            char joined[FCI_MAX_PATH];
            if (fci_path_join(joined, sizeof(joined), relative_base, sd) == FCI_OK) {
                if (!is_abs_path_str(joined)) {
                    char cwd[FCI_MAX_PATH];
                    char absj[FCI_MAX_PATH];
                    if (fci_getcwd(cwd, sizeof(cwd), NULL) == FCI_OK &&
                        fci_path_join(absj, sizeof(absj), cwd, joined) == FCI_OK) {
                        size_t jl = strlen(absj);
                        if (jl < sizeof(joined)) {
                            memcpy(joined, absj, jl + 1U);
                        }
                    }
                }
                if (!dep_dir_vec_push_copy(&eff_dirs, joined, strlen(joined))) {
                    dep_dir_vec_free(&eff_dirs);
                    return fci_err_set(err, FCI_ERR_NOMEM, "OOM copying dep_scan search dirs");
                }
            } else if (!dep_dir_vec_push_ref(&eff_dirs, sd)) {
                dep_dir_vec_free(&eff_dirs);
                return fci_err_set(err, FCI_ERR_NOMEM, "OOM copying dep_scan search dirs");
            }
        }
        eff_search_dirs  = eff_dirs.items;
        eff_search_count = eff_dirs.count;
    }

    dep_set_t seen;
    dep_set_t visited_dirs;
    /* MSVC includer-chain mode: a file is (re)scanned once per distinct chain of
     * includer directories, since that chain decides what its #include "..." finds. */
    dep_ctx_vec_t ctxs;
    dep_set_t     visited_ctx;
    memset(&ctxs, 0, sizeof(ctxs));
    memset(&visited_ctx, 0, sizeof(visited_ctx));
    if (!dep_set_init(&seen, 128U)) {
        dep_dir_vec_free(&eff_dirs);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM initializing dep_scan hash set");
    }
    if (!dep_set_init(&visited_dirs, 64U)) {
        dep_set_free(&seen);
        dep_dir_vec_free(&eff_dirs);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM initializing dep_scan dir set");
    }

    if (chain_mode && !dep_set_init(&visited_ctx, 128U)) {
        dep_set_free(&visited_dirs);
        dep_ctx_free(&ctxs);
        dep_set_free(&visited_ctx);
        dep_set_free(&seen);
        dep_dir_vec_free(&eff_dirs);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM initializing dep_scan context set");
    }

    path_queue_t q;
    memset(&q, 0, sizeof(q));
    q.cur_ctx  = DEP_CTX_NONE;
    q.cur_lang = FCI_LANG_AUTO;
    dep_probe_cache_t pc;
    dep_probe_init(&pc, 256U);

    char first_entry_dir[FCI_MAX_PATH];
    first_entry_dir[0] = '\0';

    for (size_t i = 0; i < entry_count; ++i) {
        if (entry_files[i] == NULL || entry_files[i][0] == '\0') {
            continue;
        }
        char norm[FCI_MAX_PATH];
        bool norm_ok = false;
        if (!is_abs_path_str(entry_files[i]) && workspace_root != NULL && workspace_root[0] != '\0') {
            size_t blen    = strlen(workspace_root);
            size_t rlen    = strlen(entry_files[i]);
            bool   has_sep = (workspace_root[blen - 1U] == '/' || workspace_root[blen - 1U] == '\\');
            size_t need    = blen + (has_sep ? 0U : 1U) + rlen + 1U;
            char   stack_full[FCI_MAX_PATH];
            char  *full = (need <= sizeof(stack_full)) ? stack_full : (char *)malloc(need);
            if (full == NULL) {
                dep_probe_free(&pc);
                pq_free(&q);
                dep_set_free(&visited_dirs);
                dep_ctx_free(&ctxs);
                dep_set_free(&visited_ctx);
                dep_set_free(&seen);
                dep_dir_vec_free(&eff_dirs);
                return fci_err_set(err, FCI_ERR_NOMEM, "OOM joining entry file path");
            }
            memcpy(full, workspace_root, blen);
            size_t off = blen;
            if (!has_sep) {
                full[off++] = '/';
            }
            memcpy(full + off, entry_files[i], rlen + 1U);
            norm_ok = normalize_path_checked(full, norm, sizeof(norm));
            if (full != stack_full) {
                free(full);
            }
        } else {
            norm_ok = normalize_path_checked(entry_files[i], norm, sizeof(norm));
        }
        if (!norm_ok) {
            dep_probe_free(&pc);
            pq_free(&q);
            dep_set_free(&visited_dirs);
            dep_ctx_free(&ctxs);
            dep_set_free(&visited_ctx);
            dep_set_free(&seen);
            dep_dir_vec_free(&eff_dirs);
            return fci_err_set(err, FCI_ERR_LIMIT, "entry file path exceeds supported length limit");
        }
        if (first_entry_dir[0] == '\0') {
            dir_of_path(norm, first_entry_dir, sizeof(first_entry_dir));
        }
        q.cur_lang = FCI_LANG_AUTO;
        if (!pq_push(&q, norm)) {
            dep_probe_free(&pc);
            pq_free(&q);
            dep_set_free(&visited_dirs);
            dep_ctx_free(&ctxs);
            dep_set_free(&visited_ctx);
            dep_set_free(&seen);
            dep_dir_vec_free(&eff_dirs);
            return fci_err_set(err, FCI_ERR_NOMEM, "OOM queuing entry file");
        }
    }

    /* Enqueue compiler forced-include headers (-include, -imacros, /FI) so their contents
     * and transitive includes are hashed into the dependency graph. */
    for (size_t i = 0; i < forced_include_count; ++i) {
        const char *fi = forced_includes[i];
        if (fi == NULL || fi[0] == '\0') {
            dep_probe_free(&pc);
            pq_free(&q);
            dep_set_free(&visited_dirs);
            dep_ctx_free(&ctxs);
            dep_set_free(&visited_ctx);
            dep_set_free(&seen);
            dep_dir_vec_free(&eff_dirs);
            return fci_err_set(err, FCI_ERR_INVAL, "empty forced include path");
        }
        char resolved[FCI_MAX_PATH];
        bool path_overflow = false;
        bool found         = resolve_forced_include(fi, first_entry_dir, workspace_root,
                                                    relative_base, msvc_fi_ord,
                                                    quote_dirs, quote_dir_count,
                                                    eff_search_dirs, eff_search_count,
                                                    resolved, sizeof(resolved), &path_overflow, &pc);
        if (!found) {
            dep_probe_free(&pc);
            pq_free(&q);
            dep_set_free(&visited_dirs);
            dep_ctx_free(&ctxs);
            dep_set_free(&visited_ctx);
            dep_set_free(&seen);
            dep_dir_vec_free(&eff_dirs);
            if (path_overflow) {
                return fci_err_set(err, FCI_ERR_LIMIT, "forced include path exceeds supported length limit");
            }
            return fci_err_set(err, FCI_ERR_NOTFOUND, "forced include not found: %s", fi);
        }
        /* MSVC treats /FI as an #include "..." on the first line of the source:
         * the source file (the first visit, id 0) is its includer. */
        q.cur_ctx  = (chain_mode && first_entry_dir[0] != '\0') ? 0U : DEP_CTX_NONE;
        q.cur_lang = FCI_LANG_C;
        bool pushed = pq_push(&q, resolved);
        q.cur_ctx   = DEP_CTX_NONE;
        q.cur_lang  = FCI_LANG_AUTO;
        if (!pushed) {
            dep_probe_free(&pc);
            pq_free(&q);
            dep_set_free(&visited_dirs);
            dep_ctx_free(&ctxs);
            dep_set_free(&visited_ctx);
            dep_set_free(&seen);
            dep_dir_vec_free(&eff_dirs);
            return fci_err_set(err, FCI_ERR_NOMEM, "OOM queuing forced include");
        }
    }

    bool in_preprocessed_asm = false;
    for (size_t i = 0; i < entry_count; ++i) {
        if (dep_is_preprocessed_asm(entry_files[i])) {
            in_preprocessed_asm = true;
            break;
        }
    }

    while (q.head < q.tail) {
        uint32_t   item_ctx  = q.ctx[q.head];
        fci_lang_t item_lang = q.langs[q.head];
        char      *path      = q.items[q.head++];
        uint64_t   ph        = fci_mix64(path, strlen(path), 0x9E3779B97F4A7C15ULL);
        bool     revisit  = dep_set_contains(&seen, path, ph);
        if (revisit && !chain_mode) {
            free(path);
            continue;
        }

        /* Includer chain for this visit: unique directories of the open include files,
         * parent first, excluding this file's own directory (searched first anyway). */
        const char *chain[DEP_MAX_CHAIN_DIRS];
        size_t      chain_n = 0U;
        uint32_t    my_ctx  = DEP_CTX_NONE;
        if (chain_mode) {
            char my_dir[FCI_MAX_PATH];
            dir_of_path(path, my_dir, sizeof(my_dir));
            bool   chain_over = false;
            size_t key_len    = strlen(path) + 1U;
            for (uint32_t c = item_ctx; c != DEP_CTX_NONE && c < ctxs.count; c = ctxs.items[c].parent) {
                const char *d   = ctxs.items[c].dir;
                bool        dup = dep_path_eq(d, my_dir);
                for (size_t j = 0U; j < chain_n && !dup; ++j) {
                    dup = dep_path_eq(chain[j], d);
                }
                if (dup) {
                    continue;
                }
                if (chain_n == DEP_MAX_CHAIN_DIRS) {
                    chain_over = true;
                    break;
                }
                chain[chain_n++] = d;
                key_len += strlen(d) + 1U;
            }
            if (chain_over || visited_ctx.count >= DEP_MAX_CHAIN_VISITS) {
                free(path);
                dep_probe_free(&pc);
                pq_free(&q);
                dep_set_free(&visited_dirs);
                dep_ctx_free(&ctxs);
                dep_set_free(&visited_ctx);
                dep_set_free(&seen);
                dep_dir_vec_free(&eff_dirs);
                fci_dep_scan_result_free(out);
                return fci_err_set(err, FCI_ERR_LIMIT,
                                   "dep_scan exceeded MSVC includer-chain limits");
            }
            /* Visit key: path, then each chain dir, '\n'-separated (never in a path). */
            char *vkey = (char *)malloc(key_len);
            if (vkey == NULL) {
                free(path);
                dep_probe_free(&pc);
                pq_free(&q);
                dep_set_free(&visited_dirs);
                dep_ctx_free(&ctxs);
                dep_set_free(&visited_ctx);
                dep_set_free(&seen);
                dep_dir_vec_free(&eff_dirs);
                fci_dep_scan_result_free(out);
                return fci_err_set(err, FCI_ERR_NOMEM, "OOM building dep_scan visit key");
            }
            size_t off = strlen(path);
            memcpy(vkey, path, off);
            for (size_t j = 0U; j < chain_n; ++j) {
                size_t dl = strlen(chain[j]);
                vkey[off++] = '\n';
                memcpy(vkey + off, chain[j], dl);
                off += dl;
            }
            vkey[off]   = '\0';
            uint64_t vh = fci_mix64(vkey, off, 0x9E3779B97F4A7C15ULL);
            fci_digest_t no_dig;
            memset(&no_dig, 0, sizeof(no_dig));
            bool done   = dep_set_contains(&visited_ctx, vkey, vh);
            bool ok     = done || (dep_set_insert(&visited_ctx, vkey, vh, &no_dig) &&
                                   dep_ctx_push(&ctxs, my_dir, item_ctx, &my_ctx));
            free(vkey);
            if (!ok) {
                free(path);
                dep_probe_free(&pc);
                pq_free(&q);
                dep_set_free(&visited_dirs);
                dep_ctx_free(&ctxs);
                dep_set_free(&visited_ctx);
                dep_set_free(&seen);
                dep_dir_vec_free(&eff_dirs);
                fci_dep_scan_result_free(out);
                return fci_err_set(err, FCI_ERR_NOMEM, "OOM recording dep_scan visit");
            }
            if (done) {
                free(path);
                continue;
            }
        }
        q.cur_ctx = my_ctx;
        if (!revisit && seen.count >= FCI_DEP_MAX_FILES) {
            free(path);
            dep_probe_free(&pc);
            pq_free(&q);
            dep_set_free(&visited_dirs);
            dep_ctx_free(&ctxs);
            dep_set_free(&visited_ctx);
            dep_set_free(&seen);
            dep_dir_vec_free(&eff_dirs);
            fci_dep_scan_result_free(out);
            return fci_err_set(err, FCI_ERR_LIMIT, "dep_scan exceeded %u files",
                               (unsigned)FCI_DEP_MAX_FILES);
        }

        uint8_t     *data = NULL;
        size_t       len  = 0;
        fci_stat_t   fmeta;
        fci_status_t st   = fci_read_file_meta(path, FCI_DEP_MAX_FILE_SZ, &data, &len,
                                               &fmeta, err);
        if (st != FCI_OK) {
            free(path);
            dep_probe_free(&pc);
            pq_free(&q);
            dep_set_free(&visited_dirs);
            dep_ctx_free(&ctxs);
            dep_set_free(&visited_ctx);
            dep_set_free(&seen);
            dep_dir_vec_free(&eff_dirs);
            fci_dep_scan_result_free(out);
            return st;
        }

        fci_digest_t fdig;
        if (!revisit) {
            fci_statcache_hash_buffer_ex(statcache, path, data, len, &fmeta, &fdig, NULL);
        }

        if (!revisit && !dep_set_insert(&seen, path, ph, &fdig)) {
            free(data);
            free(path);
            dep_probe_free(&pc);
            pq_free(&q);
            dep_set_free(&visited_dirs);
            dep_ctx_free(&ctxs);
            dep_set_free(&visited_ctx);
            dep_set_free(&seen);
            dep_dir_vec_free(&eff_dirs);
            fci_dep_scan_result_free(out);
            return fci_err_set(err, FCI_ERR_NOMEM, "OOM inserting dep_scan node");
        }

        if (!revisit) {
            out->files_scanned++;
            out->bytes_scanned += (uint64_t)len;
        }

        if (dep_is_preprocessed_asm(path)) {
            in_preprocessed_asm = true;
        }

        /* Auto-detect per-file language unless caller forced a specific scanner;
         * non-code embedded assets (e.g. #embed .bin/.png/NUL-containing blobs) are
         * hashed without parsing imports. Headers included from preprocessed
         * assembly (.S/.sx) go through cpp as well. */
        fci_lang_t file_lang = fci_lang_detect_ext(path);
        bool       is_bin_asset = false;
        if (seen.count > 1U && file_lang == FCI_LANG_AUTO) {
            size_t probe = (len < 4096U) ? len : 4096U;
            if (probe > 0U && memchr(data, 0, probe) != NULL) {
                is_bin_asset = true;
            } else {
                const char *dot = strrchr(path, '.');
                if (dot != NULL &&
                    (dep_ascii_ieq(dot, ".bin") || dep_ascii_ieq(dot, ".dat") ||
                     dep_ascii_ieq(dot, ".png") || dep_ascii_ieq(dot, ".jpg") ||
                     dep_ascii_ieq(dot, ".jpeg") || dep_ascii_ieq(dot, ".gif") ||
                     dep_ascii_ieq(dot, ".webp") || dep_ascii_ieq(dot, ".ico") ||
                     dep_ascii_ieq(dot, ".wasm") || dep_ascii_ieq(dot, ".zip") ||
                     dep_ascii_ieq(dot, ".gz") || dep_ascii_ieq(dot, ".zst") ||
                     dep_ascii_ieq(dot, ".tar") || dep_ascii_ieq(dot, ".pdf") ||
                     dep_ascii_ieq(dot, ".ttf") || dep_ascii_ieq(dot, ".otf") ||
                     dep_ascii_ieq(dot, ".woff") || dep_ascii_ieq(dot, ".woff2") ||
                     dep_ascii_ieq(dot, ".wav") || dep_ascii_ieq(dot, ".mp3") ||
                     dep_ascii_ieq(dot, ".mp4") || dep_ascii_ieq(dot, ".json") ||
                     dep_ascii_ieq(dot, ".xml") || dep_ascii_ieq(dot, ".yaml") ||
                     dep_ascii_ieq(dot, ".yml") || dep_ascii_ieq(dot, ".txt") ||
                     dep_ascii_ieq(dot, ".md") || dep_ascii_ieq(dot, ".csv") ||
                     dep_ascii_ieq(dot, ".svg") || dep_ascii_ieq(dot, ".spv"))) {
                    is_bin_asset = true;
                }
            }
        }
        fci_lang_t eff_lang;
        if (is_bin_asset) {
            eff_lang = FCI_LANG_AUTO;
        } else if (lang == FCI_LANG_AUTO) {
            if (file_lang != FCI_LANG_AUTO) {
                eff_lang = file_lang;
            } else if (item_lang == FCI_LANG_C || item_lang == FCI_LANG_ASM) {
                /* Unknown-extension headers (.inl/.tpp/.ipp/custom) reached
                 * from C/C++/ASM inherit the includer language. */
                eff_lang = item_lang;
            } else {
                eff_lang = FCI_LANG_AUTO;
            }
        } else if (lang == FCI_LANG_C) {
            eff_lang = FCI_LANG_C;
        } else if (lang == FCI_LANG_ASM) {
            if (in_preprocessed_asm &&
                (file_lang == FCI_LANG_C ||
                 (file_lang == FCI_LANG_AUTO && item_lang == FCI_LANG_C))) {
                eff_lang = FCI_LANG_C;
            } else if (file_lang == FCI_LANG_C && item_lang == FCI_LANG_C) {
                eff_lang = FCI_LANG_C;
            } else if (file_lang == FCI_LANG_AUTO && item_lang == FCI_LANG_ASM) {
                eff_lang = FCI_LANG_ASM;
            } else {
                eff_lang = FCI_LANG_ASM;
            }
        } else if (item_lang == FCI_LANG_C &&
                   (file_lang == FCI_LANG_C || file_lang == FCI_LANG_AUTO)) {
            /* e.g. Zig @cInclude header pulled in by the C scanner. */
            eff_lang = FCI_LANG_C;
        } else if (file_lang == FCI_LANG_AUTO && seen.count > 1U) {
            eff_lang = FCI_LANG_AUTO;
        } else {
            eff_lang = lang;
        }

        if (!msvc_fi_ord && !revisit &&
            (eff_lang == FCI_LANG_C || (eff_lang == FCI_LANG_ASM && in_preprocessed_asm)) &&
            !dep_is_primary_source_ext(path)) {
            fci_status_t gch_st = dep_hash_implicit_gch(statcache, path, &seen, out, err);
            if (gch_st != FCI_OK) {
                free(data);
                free(path);
                dep_probe_free(&pc);
                pq_free(&q);
                dep_set_free(&visited_dirs);
                dep_ctx_free(&ctxs);
                dep_set_free(&visited_ctx);
                dep_set_free(&seen);
                dep_dir_vec_free(&eff_dirs);
                fci_dep_scan_result_free(out);
                return gch_st;
            }
        }

        /* A revisit only re-resolves includes under a new includer chain: keep the
         * unresolved counters from the first visit. */
        size_t  unresolved_scratch = 0U;
        size_t *unres = revisit ? &unresolved_scratch : &out->unresolved_system_includes;
        fci_status_t scan_st = FCI_OK;
        switch (eff_lang) {
            case FCI_LANG_C:
                q.cur_lang = FCI_LANG_C;
                scan_st = scan_c_buffer(data, len, path, workspace_root, relative_base,
                                        chain, chain_n,
                                        quote_dirs, quote_dir_count,
                                        eff_search_dirs, eff_search_count,
                                        &q, unres,
                                        &out->has_computed_include,
                                        &out->has_import_directive,
                                        &out->has_time_macros,
                                        &out->computed_macros, &out->computed_opaque,
                                        &out->has_asm_file_directive, &pc);
                break;
            case FCI_LANG_ASM: {
                size_t unresolved_before = *unres;
                q.cur_lang = FCI_LANG_ASM;
                scan_st = scan_asm_buffer(data, len, path, workspace_root, relative_base,
                                          eff_search_dirs, eff_search_count,
                                          &q, unres, &out->has_opaque_dep, &pc);
                if (*unres > unresolved_before) {
                    out->unresolved_asm_include = true;
                    out->has_opaque_dep        = true;
                }
                if (scan_st == FCI_OK && (dep_is_preprocessed_asm(path) || in_preprocessed_asm)) {
                    /* .S/.sx and included asm fragments go through cpp before the assembler:
                     * scan #include, #embed and __has_include as well as assembler directives.
                     * Pass NULL for has_asm_file_directive because scan_asm_buffer above already
                     * modeled .include/.incbin in this assembly file. */
                    q.cur_lang = FCI_LANG_C;
                    scan_st = scan_c_buffer(data, len, path, workspace_root, relative_base,
                                            chain, chain_n,
                                            quote_dirs, quote_dir_count,
                                            eff_search_dirs, eff_search_count,
                                            &q, unres,
                                            &out->has_computed_include,
                                            &out->has_import_directive,
                                            &out->has_time_macros,
                                            &out->computed_macros, &out->computed_opaque,
                                            NULL, &pc);
                }
                break;
            }
            case FCI_LANG_RUST:
                q.cur_lang = FCI_LANG_RUST;
                scan_rust_buffer(data, len, path, workspace_root,
                                 eff_search_dirs, eff_search_count,
                                 &q, &out->unresolved_system_includes,
                                 &out->rust_env_names, &out->rust_env_opaque,
                                 &out->has_opaque_dep);
                break;
            case FCI_LANG_GO:
                q.cur_lang = FCI_LANG_GO;
                scan_go_buffer(data, len, path, workspace_root,
                               eff_search_dirs, eff_search_count,
                               &visited_dirs, &q, &out->unresolved_system_includes,
                               &out->has_opaque_dep);
                break;
            case FCI_LANG_ZIG:
                q.cur_lang = FCI_LANG_ZIG;
                scan_zig_buffer(data, len, path, workspace_root,
                                eff_search_dirs, eff_search_count,
                                &q, &out->unresolved_system_includes,
                                &out->has_opaque_dep);
                break;
            case FCI_LANG_PYTHON:
                q.cur_lang = FCI_LANG_PYTHON;
                scan_python_buffer(data, len, path, workspace_root,
                                   eff_search_dirs, eff_search_count,
                                   &q, &out->unresolved_system_includes,
                                   &out->has_opaque_dep);
                break;
            case FCI_LANG_JS:
                q.cur_lang = FCI_LANG_JS;
                scan_js_buffer(data, len, path, workspace_root,
                               eff_search_dirs, eff_search_count,
                               &q, &out->unresolved_system_includes,
                               &out->has_opaque_dep);
                break;
            case FCI_LANG_JAVA:
                q.cur_lang = FCI_LANG_JAVA;
                scan_java_buffer(data, len, path, workspace_root,
                                 eff_search_dirs, eff_search_count,
                                 &visited_dirs, &q, &out->unresolved_system_includes,
                                 &out->has_opaque_dep);
                break;
            case FCI_LANG_CSHARP:
                q.cur_lang = FCI_LANG_CSHARP;
                scan_csharp_buffer(data, len, path, workspace_root,
                                   eff_search_dirs, eff_search_count,
                                   &visited_dirs, &q, &out->unresolved_system_includes,
                                   &out->has_opaque_dep);
                break;
            case FCI_LANG_SWIFT:
                q.cur_lang = FCI_LANG_SWIFT;
                scan_swift_buffer(data, len, path, workspace_root,
                                  eff_search_dirs, eff_search_count,
                                  &visited_dirs, &q, &out->unresolved_system_includes,
                                  &out->has_opaque_dep);
                break;
            case FCI_LANG_AUTO:
            default:
                break;
        }

        free(data);
        free(path);
        if (scan_st != FCI_OK) {
            dep_probe_free(&pc);
            pq_free(&q);
            dep_set_free(&visited_dirs);
            dep_ctx_free(&ctxs);
            dep_set_free(&visited_ctx);
            dep_set_free(&seen);
            dep_dir_vec_free(&eff_dirs);
            fci_dep_scan_result_free(out);
            return fci_err_set(err, scan_st,
                               (scan_st == FCI_ERR_LIMIT)
                               ? "include path exceeds supported length limit"
                               : "OOM while scanning dependencies");
        }
    }
    dep_probe_free(&pc);
    pq_free(&q);
    dep_set_free(&visited_dirs);
    dep_ctx_free(&ctxs);
    dep_set_free(&visited_ctx);
    dep_dir_vec_free(&eff_dirs);

    /* Computed includes only: is any of their macro names #defined in a scanned file? */
    if (out->computed_macros.count > 0U && !out->computed_opaque) {
        for (size_t i = 0; i < seen.cap && !out->computed_macro_defined; ++i) {
            if (seen.slots[i].path == NULL) continue;
            uint8_t *fdata = NULL;
            size_t   flen  = 0U;
            if (fci_read_file(seen.slots[i].path, FCI_DEP_MAX_FILE_SZ, &fdata, &flen, NULL) != FCI_OK) {
                out->computed_opaque = true; /* cannot tell: stay conservative */
                break;
            }
            for (size_t m = 0; m < out->computed_macros.count; ++m) {
                if (buffer_defines_macro(fdata, flen, out->computed_macros.paths[m])) {
                    out->computed_macro_defined = true;
                    break;
                }
            }
            free(fdata);
        }
    }

    /* Sort all discovered nodes for a 100% deterministic combined digest */
    dep_node_t **sorted = NULL;
    if (seen.count > 0) {
        sorted = (dep_node_t **)malloc(seen.count * sizeof(dep_node_t *));
        if (sorted == NULL) {
            dep_set_free(&seen);
            fci_dep_scan_result_free(out);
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
    static const char k_tag[] = "fastci-deps-v2\0";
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

fci_status_t fci_dep_scan(fci_lang_t lang,
                          const char *workspace_root,
                          const char *const *entry_files, size_t entry_count,
                          const char *const *search_dirs, size_t search_dir_count,
                          fci_statcache_t *statcache,
                          bool record_paths,
                          fci_dep_scan_result_t *out,
                          fci_err_t *err) {
    return fci_dep_scan_ex(lang, workspace_root, entry_files, entry_count,
                           search_dirs, search_dir_count, NULL, statcache,
                           record_paths, out, err);
}

fci_status_t fci_dep_scan_c(const char *workspace_root,
                            const char *const *entry_files, size_t entry_count,
                            const char *const *include_dirs, size_t include_dir_count,
                            bool record_paths,
                            fci_dep_scan_result_t *out,
                            fci_err_t *err) {
    return fci_dep_scan_ex(FCI_LANG_C, workspace_root, entry_files, entry_count,
                           include_dirs, include_dir_count, NULL, NULL,
                           record_paths, out, err);
}

void fci_dep_scan_result_free(fci_dep_scan_result_t *res) {
    if (res == NULL) {
        return;
    }
    fci_str_list_free(&res->resolved_files);
    fci_str_list_free(&res->computed_macros);
    fci_str_list_free(&res->rust_env_names);
    memset(res, 0, sizeof(*res));
}
