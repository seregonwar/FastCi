/* FastCi - sJson-powered fastci.json manifest parser, matrix expander & DAG analyzer.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "fastci/manifest.h"

#include "hooks_internal.h"
#include "json_pal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *key;
    const char *val;
} kv_pair_t;

typedef struct {
    const char  *key;
    const char **vals;
    size_t       count;
} matrix_axis_t;

static const char *current_os_name(void) {
#if defined(FCI_OS_WINDOWS)
    return "windows";
#elif defined(FCI_OS_MACOS)
    return "macos";
#elif defined(FCI_OS_LINUX)
    return "linux";
#else
    return "posix";
#endif
}

static const char *current_arch_name(void) {
#if defined(FCI_ARCH_X86_64)
    return "x86_64";
#elif defined(FCI_ARCH_AARCH64)
    return "aarch64";
#else
    return "unknown";
#endif
}

static char *arena_dup_json_str(fci_arena_t *a, const JsonValue *v) {
    const char *s   = NULL;
    uint32_t    len = 0;
    if (json_get_string(v, &s, &len) != JSON_OK) {
        return NULL;
    }
    return fci_arena_strndup(a, s, (size_t)len);
}

static bool mem_contains(const char *hay, size_t hlen, const char *needle, size_t nlen) {
    if (nlen == 0) return true;
    if (hay == NULL || nlen > hlen) return false;
    for (size_t i = 0; i + nlen <= hlen; ++i) {
        if (memcmp(hay + i, needle, nlen) == 0) {
            return true;
        }
    }
    return false;
}

static bool is_valid_job_id(const char *id) {
    if (id == NULL || id[0] == '\0') {
        return false;
    }
    size_t len = strlen(id);
    if (len > 128U) {
        return false;
    }
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)id[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == ':' || c == '@' || c == '/') {
            continue;
        }
        return false;
    }
    return true;
}

static const char *lookup_env_var(const char *key,
                                  const fci_env_kv_t *job_env, size_t job_env_n,
                                  const fci_env_kv_t *glob_env, size_t glob_env_n) {
    for (size_t i = 0; i < job_env_n; ++i) {
        if (strcmp(job_env[i].key, key) == 0) {
            return job_env[i].val;
        }
    }
    for (size_t i = 0; i < glob_env_n; ++i) {
        if (strcmp(glob_env[i].key, key) == 0) {
            return glob_env[i].val;
        }
    }
    const char *osv = fci_getenv(key);
    return (osv != NULL) ? osv : "";
}

static const char *lookup_matrix_var(const char *key, const kv_pair_t *mat, size_t mat_n) {
    for (size_t i = 0; i < mat_n; ++i) {
        if (strcmp(mat[i].key, key) == 0) {
            return mat[i].val;
        }
    }
    return NULL;
}

/* Hard bounds on manifest variable expansion. A tiny manifest can reference the
 * same large matrix/env value from many jobs/arguments, so cap both each
 * expanded string (4 MiB) and the cumulative expansion per parse (64 MiB). */
#define FCI_EXPAND_MAX_STRING_BYTES (4U * 1024U * 1024U)
#define FCI_EXPAND_MAX_TOTAL_BYTES  (64U * 1024U * 1024U)
#define FCI_EXPAND_GROW_SLACK       64U

typedef struct {
    uint64_t total_bytes;
} expansion_budget_t;

static bool expand_reserve_len(expansion_budget_t *budget, size_t current_len,
                               size_t add_len, size_t *next_len_out, fci_err_t *err) {
    size_t next = 0U;
    if (fci_add_overflow_sz(current_len, add_len, &next) ||
        next > (size_t)FCI_EXPAND_MAX_STRING_BYTES) {
        (void)fci_err_set(err, FCI_ERR_LIMIT,
                          "expanded manifest string exceeds limit (%u bytes)",
                          (unsigned)FCI_EXPAND_MAX_STRING_BYTES);
        return false;
    }
    uint64_t used = (budget != NULL) ? budget->total_bytes : 0ULL;
    if (used > (uint64_t)FCI_EXPAND_MAX_TOTAL_BYTES ||
        (uint64_t)next > (uint64_t)FCI_EXPAND_MAX_TOTAL_BYTES - used) {
        (void)fci_err_set(err, FCI_ERR_LIMIT,
                          "total expanded manifest data exceeds limit (%u bytes)",
                          (unsigned)FCI_EXPAND_MAX_TOTAL_BYTES);
        return false;
    }
    *next_len_out = next;
    return true;
}

static bool expand_ensure_cap(char **buf, size_t *cap, size_t required, fci_err_t *err) {
    if (required <= *cap) {
        return true;
    }
    const size_t max_cap = (size_t)FCI_EXPAND_MAX_STRING_BYTES + 1U;
    size_t       ncap    = *cap;
    while (ncap < required) {
        size_t doubled = 0U;
        if (fci_mul_overflow_sz(ncap, 2U, &doubled) || doubled > max_cap) {
            ncap = max_cap;
        } else {
            ncap = doubled;
        }
    }
    char *nb = (char *)realloc(*buf, ncap);
    if (nb == NULL) {
        (void)fci_err_set(err, FCI_ERR_NOMEM, "OOM growing expansion buffer");
        return false;
    }
    *buf = nb;
    *cap = ncap;
    return true;
}

/* Expand ${matrix.k}, ${env.K}, ${workspace}, ${os}, ${arch}, ${cpus} into arena. */
static char *expand_vars(fci_arena_t *a, const char *src, size_t src_len,
                         const char *workspace,
                         const kv_pair_t *mat, size_t mat_n,
                         const fci_env_kv_t *job_env, size_t job_env_n,
                         const fci_env_kv_t *glob_env, size_t glob_env_n,
                         expansion_budget_t *budget, fci_err_t *err) {
    size_t initial = src_len;
    if (initial > (size_t)FCI_EXPAND_MAX_STRING_BYTES) {
        initial = (size_t)FCI_EXPAND_MAX_STRING_BYTES;
    }
    size_t cap = 0U;
    if (fci_add_overflow_sz(initial, FCI_EXPAND_GROW_SLACK, &cap) ||
        cap > (size_t)FCI_EXPAND_MAX_STRING_BYTES + 1U) {
        cap = (size_t)FCI_EXPAND_MAX_STRING_BYTES + 1U;
    }
    if (cap == 0U) {
        cap = 1U;
    }
    char *buf = (char *)malloc(cap);
    if (buf == NULL) {
        (void)fci_err_set(err, FCI_ERR_NOMEM, "OOM during variable expansion");
        return NULL;
    }
    size_t out_len = 0;

    char cpus_buf[16];
    (void)snprintf(cpus_buf, sizeof(cpus_buf), "%u", fci_os_cpu_count());

    size_t i = 0;
    while (i < src_len) {
        if (src[i] == '$' && (i + 1U) < src_len && src[i + 1U] == '{') {
            size_t close = i + 2U;
            while (close < src_len && src[close] != '}') {
                close++;
            }
            if (close < src_len && src[close] == '}') {
                size_t tok_len = close - (i + 2U);
                char   tok[256];
                if (tok_len >= sizeof(tok)) {
                    free(buf);
                    (void)fci_err_set(err, FCI_ERR_LIMIT, "variable name too long in manifest");
                    return NULL;
                }
                memcpy(tok, src + i + 2U, tok_len);
                tok[tok_len] = '\0';

                const char *rep = NULL;
                if (strncmp(tok, "matrix.", 7U) == 0) {
                    rep = lookup_matrix_var(tok + 7U, mat, mat_n);
                    if (rep == NULL) {
                        free(buf);
                        (void)fci_err_set(err, FCI_ERR_PARSE,
                                          "unknown matrix variable '${%s}'", tok);
                        return NULL;
                    }
                } else if (strncmp(tok, "env.", 4U) == 0) {
                    rep = lookup_env_var(tok + 4U, job_env, job_env_n, glob_env, glob_env_n);
                } else if (strcmp(tok, "workspace") == 0) {
                    rep = (workspace != NULL) ? workspace : ".";
                } else if (strcmp(tok, "os") == 0) {
                    rep = current_os_name();
                } else if (strcmp(tok, "arch") == 0) {
                    rep = current_arch_name();
                } else if (strcmp(tok, "cpus") == 0) {
                    rep = cpus_buf;
                } else {
                    free(buf);
                    (void)fci_err_set(err, FCI_ERR_PARSE, "unknown variable '${%s}'", tok);
                    return NULL;
                }

                size_t rlen = strlen(rep);
                size_t next_len = 0U;
                if (!expand_reserve_len(budget, out_len, rlen, &next_len, err)) {
                    free(buf);
                    return NULL;
                }
                if (!expand_ensure_cap(&buf, &cap, next_len + 1U, err)) {
                    free(buf);
                    return NULL;
                }
                if (rlen > 0) {
                    memcpy(buf + out_len, rep, rlen);
                }
                out_len = next_len;
                i = close + 1U;
                continue;
            }
        }
        size_t next_len = 0U;
        if (!expand_reserve_len(budget, out_len, 1U, &next_len, err)) {
            free(buf);
            return NULL;
        }
        if (!expand_ensure_cap(&buf, &cap, next_len + 1U, err)) {
            free(buf);
            return NULL;
        }
        buf[out_len] = src[i++];
        out_len = next_len;
    }
    buf[out_len] = '\0';

    char *res = fci_arena_strndup(a, buf, out_len);
    free(buf);
    if (res == NULL) {
        (void)fci_err_set(err, FCI_ERR_NOMEM, "arena OOM storing expanded string");
        return NULL;
    }
    if (budget != NULL) {
        uint64_t new_total = 0ULL;
        if (fci_add_overflow_u64(budget->total_bytes, (uint64_t)out_len, &new_total) ||
            new_total > (uint64_t)FCI_EXPAND_MAX_TOTAL_BYTES) {
            (void)fci_err_set(err, FCI_ERR_LIMIT,
                              "total expanded manifest data exceeds limit (%u bytes)",
                              (unsigned)FCI_EXPAND_MAX_TOTAL_BYTES);
            return NULL;
        }
        budget->total_bytes = new_total;
    }
    return res;
}

static fci_status_t parse_env_obj(fci_arena_t *a, const JsonValue *obj,
                                  const char *workspace,
                                  const kv_pair_t *mat, size_t mat_n,
                                  const fci_env_kv_t *glob_env, size_t glob_env_n,
                                  expansion_budget_t *budget,
                                  fci_env_kv_t **out_env, size_t *out_count,
                                  fci_err_t *err) {
    *out_env   = NULL;
    *out_count = 0;
    if (obj == NULL) {
        return FCI_OK;
    }
    if (!json_is_object(obj)) {
        return fci_err_set(err, FCI_ERR_PARSE, "'env' must be a JSON object");
    }
    uint32_t len = 0;
    (void)json_get_obj_len(obj, &len);
    if (len == 0) {
        return FCI_OK;
    }
    if (len > FCI_MAX_ENV) {
        return fci_err_set(err, FCI_ERR_LIMIT, "too many env entries (%u > %u)",
                           len, (unsigned)FCI_MAX_ENV);
    }

    fci_env_kv_t *arr = (fci_env_kv_t *)fci_arena_calloc(a, (size_t)len, sizeof(fci_env_kv_t));
    if (arr == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "arena OOM for env");
    }

    for (uint32_t i = 0; i < len; ++i) {
        const char *k    = NULL;
        uint32_t    klen = 0;
        JsonValue  *v    = NULL;
        if (json_obj_iter(obj, i, &k, &klen, &v) != JSON_OK) {
            return fci_err_set(err, FCI_ERR_PARSE, "failed iterating env object");
        }
        if (klen == 0) {
            return fci_err_set(err, FCI_ERR_PARSE, "empty env variable key");
        }
        arr[i].key = fci_arena_strndup(a, k, (size_t)klen);
        if (arr[i].key == NULL) {
            return fci_err_set(err, FCI_ERR_NOMEM, "arena OOM for env key");
        }
        const char *vs   = NULL;
        uint32_t    vlen = 0;
        if (json_is_string(v)) {
            (void)json_get_string(v, &vs, &vlen);
            arr[i].val = expand_vars(a, vs, (size_t)vlen, workspace,
                                     mat, mat_n, NULL, 0, glob_env, glob_env_n,
                                     budget, err);
            if (arr[i].val == NULL) {
                return err ? err->code : FCI_ERR_PARSE;
            }
        } else if (json_is_integer(v)) {
            int64_t iv = 0;
            (void)json_get_int(v, &iv);
            char nbuf[32];
            int  n = snprintf(nbuf, sizeof(nbuf), "%lld", (long long)iv);
            arr[i].val = fci_arena_strndup(a, nbuf, (size_t)(n > 0 ? n : 0));
        } else if (json_is_bool(v)) {
            bool bv = false;
            (void)json_get_bool(v, &bv);
            arr[i].val = fci_arena_strdup(a, bv ? "1" : "0");
        } else {
            return fci_err_set(err, FCI_ERR_PARSE,
                               "env value for '%s' must be string, integer, or bool", arr[i].key);
        }
        if (arr[i].val == NULL) {
            return fci_err_set(err, FCI_ERR_NOMEM, "arena OOM for env val");
        }
    }

    *out_env   = arr;
    *out_count = (size_t)len;
    return FCI_OK;
}

static fci_status_t parse_str_array(fci_arena_t *a, const JsonValue *arr_v,
                                    const char *field_name, size_t max_items,
                                    bool require_safe_rel,
                                    const char *workspace,
                                    const kv_pair_t *mat, size_t mat_n,
                                    const fci_env_kv_t *job_env, size_t job_env_n,
                                    const fci_env_kv_t *glob_env, size_t glob_env_n,
                                    expansion_budget_t *budget,
                                    const char ***out_items, size_t *out_count,
                                    fci_err_t *err) {
    *out_items = NULL;
    *out_count = 0;
    if (arr_v == NULL) {
        return FCI_OK;
    }
    if (!json_is_array(arr_v)) {
        return fci_err_set(err, FCI_ERR_PARSE, "'%s' must be a JSON array", field_name);
    }
    uint32_t len = 0;
    (void)json_get_arr_len(arr_v, &len);
    if (len == 0) {
        return FCI_OK;
    }
    if ((size_t)len > max_items) {
        return fci_err_set(err, FCI_ERR_LIMIT, "'%s' exceeds limit (%u > %zu)",
                           field_name, len, max_items);
    }

    const char **items = (const char **)fci_arena_calloc(a, (size_t)len, sizeof(const char *));
    if (items == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "arena OOM for '%s'", field_name);
    }

    for (uint32_t i = 0; i < len; ++i) {
        JsonValue  *elem = NULL;
        const char *s    = NULL;
        uint32_t    slen = 0;
        if (json_arr_get(arr_v, i, &elem) != JSON_OK || !json_is_string(elem)) {
            return fci_err_set(err, FCI_ERR_PARSE,
                               "'%s[%u]' must be a string", field_name, i);
        }
        (void)json_get_string(elem, &s, &slen);
        char *exp = expand_vars(a, s, (size_t)slen, workspace,
                                mat, mat_n, job_env, job_env_n, glob_env, glob_env_n,
                                budget, err);
        if (exp == NULL) {
            return err ? err->code : FCI_ERR_PARSE;
        }
        if (require_safe_rel) {
            const char *chk = exp;
            if ((strcmp(field_name, "inputs") == 0 ||
                 strcmp(field_name, "critical_inputs") == 0) &&
                exp[0] == '!') {
                chk = exp + 1;
            }
            if (!fci_path_is_safe_rel(chk)) {
                return fci_err_set(err, FCI_ERR_UNSAFE,
                                   "unsafe path in '%s': '%s'", field_name, exp);
            }
        }
        items[i] = exp;
    }

    *out_items = items;
    *out_count = (size_t)len;
    return FCI_OK;
}

typedef struct {
    fci_pipeline_t      *p;
    expansion_budget_t  *budget;
} manifest_hook_expand_ctx_t;

static char *manifest_hook_expand(fci_arena_t *a, const char *s, size_t len,
                                  void *ctx, fci_err_t *err) {
    manifest_hook_expand_ctx_t *hc = (manifest_hook_expand_ctx_t *)ctx;
    if (hc == NULL || hc->p == NULL) {
        (void)fci_err_set(err, FCI_ERR_INVAL, "invalid hook expansion context");
        return NULL;
    }
    return expand_vars(a, s, len, hc->p->workspace_root, NULL, 0, NULL, 0,
                       hc->p->global_env, hc->p->global_env_count,
                       hc->budget, err);
}

static fci_status_t parse_hook_registry_field(fci_pipeline_t *p, const JsonValue *hooks_v,
                                              expansion_budget_t *budget,
                                              fci_err_t *err) {
    p->hooks      = NULL;
    p->hook_count = 0U;
    if (hooks_v == NULL) {
        return FCI_OK;
    }
    if (!json_is_object(hooks_v)) {
        return fci_err_set(err, FCI_ERR_PARSE, "'hooks' must be a JSON object");
    }
    uint32_t count = 0U;
    (void)json_get_obj_len(hooks_v, &count);
    if ((size_t)count > (size_t)FCI_HOOK_MAX_HOOKS) {
        return fci_err_set(err, FCI_ERR_LIMIT, "too many hooks (%u > %u)",
                           count, (unsigned)FCI_HOOK_MAX_HOOKS);
    }
    if (count == 0U) {
        return FCI_OK;
    }
    fci_hook_def_t *hooks = (fci_hook_def_t *)fci_arena_calloc(&p->arena, (size_t)count,
                                                               sizeof(fci_hook_def_t));
    if (hooks == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "arena OOM for hooks registry");
    }
    manifest_hook_expand_ctx_t hctx;
    hctx.p      = p;
    hctx.budget = budget;
    for (uint32_t i = 0U; i < count; ++i) {
        const char *key  = NULL;
        uint32_t    klen = 0U;
        JsonValue  *hobj = NULL;
        if (json_obj_iter(hooks_v, i, &key, &klen, &hobj) != JSON_OK) {
            return fci_err_set(err, FCI_ERR_PARSE, "failed iterating 'hooks' object");
        }
        if (klen == 0U || klen > (uint32_t)FCI_HOOK_NAME_MAX ||
            memchr(key, '\0', (size_t)klen) != NULL) {
            return fci_err_set(err, FCI_ERR_PARSE, "invalid hook name");
        }
        char namebuf[FCI_HOOK_NAME_MAX + 1U];
        memcpy(namebuf, key, (size_t)klen);
        namebuf[klen] = '\0';
        if (!fci_hook_name_is_valid(namebuf)) {
            return fci_err_set(err, FCI_ERR_PARSE, "invalid hook name '%s'", namebuf);
        }
        for (size_t k = 0U; k < (size_t)i; ++k) {
            if (hooks[k].name != NULL && strcmp(hooks[k].name, namebuf) == 0) {
                return fci_err_set(err, FCI_ERR_PARSE, "duplicate hook name '%s'",
                                   namebuf);
            }
        }
        fci_status_t st = fci_hook_def_parse_json(&p->arena, hobj, namebuf,
                                                  p->workspace_root,
                                                  manifest_hook_expand, &hctx,
                                                  &hooks[i], err);
        if (st != FCI_OK) {
            return st;
        }
        p->hook_count = (size_t)i + 1U;
    }
    p->hooks = hooks;
    return FCI_OK;
}

/* Canonicalize a validated safe relative output path: use '/' separators, drop
 * duplicate separators and '.' segments, trim trailing separators. A path that
 * resolves to the workspace root is kept as ".". Case is preserved; overlap
 * checks apply platform case folding separately. */
static char *canonicalize_output_path(fci_arena_t *a, const char *path, fci_err_t *err) {
    if (path == NULL || !fci_path_is_safe_rel(path)) {
        (void)fci_err_set(err, FCI_ERR_UNSAFE, "unsafe path in 'outputs': '%s'",
                          path != NULL ? path : "");
        return NULL;
    }
    size_t len      = strlen(path);
    size_t alloc_sz = 0U;
    if (fci_add_overflow_sz(len, 1U, &alloc_sz)) {
        (void)fci_err_set(err, FCI_ERR_LIMIT, "output path too long");
        return NULL;
    }
    char *out = (char *)fci_arena_alloc(a, alloc_sz);
    if (out == NULL) {
        (void)fci_err_set(err, FCI_ERR_NOMEM, "arena OOM canonicalizing output path");
        return NULL;
    }
    size_t      pos = 0U;
    bool        any = false;
    const char *p   = path;
    while (*p != '\0') {
        while (*p == '/' || *p == '\\') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        const char *seg = p;
        while (*p != '\0' && *p != '/' && *p != '\\') {
            p++;
        }
        size_t seg_len = (size_t)(p - seg);
        if (seg_len == 1U && seg[0] == '.') {
            continue;
        }
        if (any) {
            out[pos++] = '/';
        }
        memcpy(out + pos, seg, seg_len);
        pos += seg_len;
        any = true;
    }
    if (!any) {
        out[pos++] = '.';
    }
    out[pos] = '\0';
    return out;
}

static fci_status_t parse_single_job(fci_pipeline_t *p, const JsonValue *jobj,
                                     const char *fallback_id,
                                     const kv_pair_t *mat, size_t mat_n,
                                     expansion_budget_t *budget,
                                     fci_job_t *out, fci_err_t *err) {
    memset(out, 0, sizeof(*out));
    fci_arena_t *a = &p->arena;

    /* Parse job-level env first so ${env.*} in cmd/inputs/outputs can reference it */
    JsonValue *env_v = NULL;
    if (json_obj_get(jobj, "env", &env_v) == JSON_OK) {
        fci_status_t st = parse_env_obj(a, env_v, p->workspace_root, mat, mat_n,
                                        p->global_env, p->global_env_count,
                                        budget, &out->env, &out->env_count, err);
        if (st != FCI_OK) {
            return st;
        }
    }

    /* Job ID */
    JsonValue  *id_v = NULL;
    const char *raw_id = NULL;
    uint32_t    raw_id_len = 0;
    if (json_obj_get(jobj, "id", &id_v) == JSON_OK) {
        if (!json_is_string(id_v)) {
            return fci_err_set(err, FCI_ERR_PARSE, "job 'id' must be a string");
        }
        (void)json_get_string(id_v, &raw_id, &raw_id_len);
    } else if (fallback_id != NULL) {
        raw_id     = fallback_id;
        raw_id_len = (uint32_t)strlen(fallback_id);
    } else {
        return fci_err_set(err, FCI_ERR_PARSE, "job missing required 'id' field");
    }

    out->id = expand_vars(a, raw_id, (size_t)raw_id_len, p->workspace_root,
                          mat, mat_n, out->env, out->env_count,
                          p->global_env, p->global_env_count, budget, err);
    if (out->id == NULL) {
        return err ? err->code : FCI_ERR_PARSE;
    }

    /* If matrix was used and id didn't embed matrix vars, auto-suffix for uniqueness */
    if (mat_n > 0 && !mem_contains(raw_id, (size_t)raw_id_len, "${matrix.", 9U)) {
        char id_buf[256];
        size_t pos = 0;
        int n = snprintf(id_buf, sizeof(id_buf), "%s", out->id);
        if (n < 0 || (size_t)n >= sizeof(id_buf)) {
            return fci_err_set(err, FCI_ERR_LIMIT, "job id too long");
        }
        pos = (size_t)n;
        for (size_t m = 0; m < mat_n; ++m) {
            n = snprintf(id_buf + pos, sizeof(id_buf) - pos, "-%s", mat[m].val);
            if (n < 0 || pos + (size_t)n >= sizeof(id_buf)) {
                return fci_err_set(err, FCI_ERR_LIMIT, "expanded matrix job id too long");
            }
            pos += (size_t)n;
        }
        out->id = fci_arena_strndup(a, id_buf, pos);
        if (out->id == NULL) {
            return fci_err_set(err, FCI_ERR_NOMEM, "arena OOM for matrix job id");
        }
    }

    if (!is_valid_job_id(out->id)) {
        return fci_err_set(err, FCI_ERR_PARSE, "invalid job id '%s'", out->id);
    }

    /* Display name */
    JsonValue *name_v = NULL;
    if (json_obj_get(jobj, "name", &name_v) == JSON_OK && json_is_string(name_v)) {
        const char *ns   = NULL;
        uint32_t    nlen = 0;
        (void)json_get_string(name_v, &ns, &nlen);
        out->name = expand_vars(a, ns, (size_t)nlen, p->workspace_root,
                                mat, mat_n, out->env, out->env_count,
                                p->global_env, p->global_env_count, budget, err);
        if (out->name == NULL) {
            return err ? err->code : FCI_ERR_PARSE;
        }
    } else {
        out->name = out->id;
    }

    /* cwd */
    JsonValue *cwd_v = NULL;
    if (json_obj_get(jobj, "cwd", &cwd_v) == JSON_OK) {
        if (!json_is_string(cwd_v)) {
            return fci_err_set(err, FCI_ERR_PARSE, "job '%s' cwd must be string", out->id);
        }
        const char *cs   = NULL;
        uint32_t    clen = 0;
        (void)json_get_string(cwd_v, &cs, &clen);
        if (clen > 0) {
            char *ce = expand_vars(a, cs, (size_t)clen, p->workspace_root,
                                   mat, mat_n, out->env, out->env_count,
                                   p->global_env, p->global_env_count, budget, err);
            if (ce == NULL) {
                return err ? err->code : FCI_ERR_PARSE;
            }
            if (strcmp(ce, ".") != 0 && !fci_path_is_safe_rel(ce)) {
                return fci_err_set(err, FCI_ERR_UNSAFE,
                                   "job '%s' unsafe cwd '%s'", out->id, ce);
            }
            out->cwd = (strcmp(ce, ".") == 0) ? "" : ce;
        } else {
            out->cwd = "";
        }
    } else {
        out->cwd = "";
    }

    /* cmd or shell */
    JsonValue *cmd_v   = NULL;
    JsonValue *shell_v = NULL;
    if (json_obj_get(jobj, "cmd", &cmd_v) == JSON_OK) {
        fci_status_t st = parse_str_array(a, cmd_v, "cmd", FCI_MAX_ARGV, false,
                                          p->workspace_root, mat, mat_n,
                                          out->env, out->env_count,
                                          p->global_env, p->global_env_count,
                                          budget, &out->cmd, &out->cmd_count, err);
        if (st != FCI_OK) {
            return st;
        }
    }
    if (json_obj_get(jobj, "shell", &shell_v) == JSON_OK) {
        if (!json_is_string(shell_v)) {
            return fci_err_set(err, FCI_ERR_PARSE, "job '%s' shell must be string", out->id);
        }
        const char *sh   = NULL;
        uint32_t    shln = 0;
        (void)json_get_string(shell_v, &sh, &shln);
        out->shell_cmd = expand_vars(a, sh, (size_t)shln, p->workspace_root,
                                     mat, mat_n, out->env, out->env_count,
                                     p->global_env, p->global_env_count, budget, err);
        if (out->shell_cmd == NULL) {
            return err ? err->code : FCI_ERR_PARSE;
        }
    }

    if (out->cmd_count == 0 && (out->shell_cmd == NULL || out->shell_cmd[0] == '\0')) {
        return fci_err_set(err, FCI_ERR_PARSE,
                           "job '%s' must define either 'cmd' array or 'shell' string", out->id);
    }

    /* Optional toolchain fingerprint command (e.g. ["rustc", "-vV"]) */
    JsonValue *tc_v = NULL;
    if (json_obj_get(jobj, "toolchain_cmd", &tc_v) == JSON_OK) {
        fci_status_t st = parse_str_array(a, tc_v, "toolchain_cmd", FCI_MAX_ARGV, false,
                                          p->workspace_root, mat, mat_n,
                                          out->env, out->env_count,
                                          p->global_env, p->global_env_count,
                                          budget, &out->toolchain_cmd, &out->toolchain_cmd_count, err);
        if (st != FCI_OK) {
            return st;
        }
    }

    /* needs, inputs, outputs, scan_c_deps, include_dirs */
    JsonValue *v = NULL;
    if (json_obj_get(jobj, "needs", &v) == JSON_OK) {
        fci_status_t st = parse_str_array(a, v, "needs", FCI_MAX_DEPS_PER_JOB, false,
                                          p->workspace_root, mat, mat_n,
                                          out->env, out->env_count,
                                          p->global_env, p->global_env_count,
                                          budget, &out->needs, &out->needs_count, err);
        if (st != FCI_OK) {
            return st;
        }
    }
    if (json_obj_get(jobj, "inputs", &v) == JSON_OK) {
        fci_status_t st = parse_str_array(a, v, "inputs", FCI_MAX_INPUTS, true,
                                          p->workspace_root, mat, mat_n,
                                          out->env, out->env_count,
                                          p->global_env, p->global_env_count,
                                          budget, &out->inputs, &out->inputs_count, err);
        if (st != FCI_OK) {
            return st;
        }
    }
    if (json_obj_get(jobj, "critical_inputs", &v) == JSON_OK) {
        fci_status_t st = parse_str_array(a, v, "critical_inputs", FCI_MAX_INPUTS, true,
                                          p->workspace_root, mat, mat_n,
                                          out->env, out->env_count,
                                          p->global_env, p->global_env_count,
                                          budget, &out->critical_inputs, &out->critical_inputs_count, err);
        if (st != FCI_OK) {
            return st;
        }
    }
    if (json_obj_get(jobj, "verify_inputs", &v) == JSON_OK) {
        if (!json_is_string(v)) {
            return fci_err_set(err, FCI_ERR_PARSE, "job '%s' verify_inputs must be string", out->id);
        }
        const char *vs   = NULL;
        uint32_t    vlen = 0;
        (void)json_get_string(v, &vs, &vlen);
        char *vexp = expand_vars(a, vs, (size_t)vlen, p->workspace_root,
                                 mat, mat_n, out->env, out->env_count,
                                 p->global_env, p->global_env_count, budget, err);
        if (vexp == NULL) {
            return err ? err->code : FCI_ERR_PARSE;
        }
        if (!fci_statcache_verify_from_name(vexp, &out->verify_inputs)) {
            return fci_err_set(err, FCI_ERR_PARSE,
                               "job '%s' invalid verify_inputs '%s' (expected fast|sample|strict)",
                               out->id, vexp);
        }
        out->has_verify_inputs = true;
    }
    if (json_obj_get(jobj, "outputs", &v) == JSON_OK) {
        fci_status_t st = parse_str_array(a, v, "outputs", FCI_MAX_OUTPUTS, true,
                                          p->workspace_root, mat, mat_n,
                                          out->env, out->env_count,
                                          p->global_env, p->global_env_count,
                                          budget, &out->outputs, &out->outputs_count, err);
        if (st != FCI_OK) {
            return st;
        }
        for (size_t oi = 0; oi < out->outputs_count; ++oi) {
            char *canon = canonicalize_output_path(a, out->outputs[oi], err);
            if (canon == NULL) {
                return err ? err->code : FCI_ERR_NOMEM;
            }
            out->outputs[oi] = canon;
        }
    }
    out->scan_deps_lang = FCI_LANG_AUTO;
    out->lang_name      = "auto";
    bool lang_explicit  = false;
    if (json_obj_get(jobj, "scan_deps", &v) == JSON_OK) {
        fci_status_t st = parse_str_array(a, v, "scan_deps", FCI_MAX_INPUTS, true,
                                          p->workspace_root, mat, mat_n,
                                          out->env, out->env_count,
                                          p->global_env, p->global_env_count,
                                          budget, &out->scan_c_deps, &out->scan_c_deps_count, err);
        if (st != FCI_OK) {
            return st;
        }
    } else if (json_obj_get(jobj, "scan_c_deps", &v) == JSON_OK) {
        out->scan_deps_lang = FCI_LANG_C;
        fci_status_t st = parse_str_array(a, v, "scan_c_deps", FCI_MAX_INPUTS, true,
                                          p->workspace_root, mat, mat_n,
                                          out->env, out->env_count,
                                          p->global_env, p->global_env_count,
                                          budget, &out->scan_c_deps, &out->scan_c_deps_count, err);
        if (st != FCI_OK) {
            return st;
        }
    }
    if (json_obj_get(jobj, "lang", &v) == JSON_OK) {
        if (!json_is_string(v)) {
            return fci_err_set(err, FCI_ERR_PARSE, "job '%s' lang must be string", out->id);
        }
        const char *ls   = NULL;
        uint32_t    llen = 0;
        (void)json_get_string(v, &ls, &llen);
        char *lexp = expand_vars(a, ls, (size_t)llen, p->workspace_root,
                                 mat, mat_n, out->env, out->env_count,
                                 p->global_env, p->global_env_count, budget, err);
        if (lexp == NULL) {
            return err ? err->code : FCI_ERR_PARSE;
        }
        out->scan_deps_lang = fci_lang_from_name(lexp);
        out->lang_name      = lexp;
        lang_explicit       = true;
    }
    if (json_obj_get(jobj, "include_dirs", &v) == JSON_OK ||
        json_obj_get(jobj, "search_dirs", &v) == JSON_OK) {
        fci_status_t st = parse_str_array(a, v, "include_dirs", 128U, true,
                                          p->workspace_root, mat, mat_n,
                                          out->env, out->env_count,
                                          p->global_env, p->global_env_count,
                                          budget, &out->include_dirs, &out->include_dirs_count, err);
        if (st != FCI_OK) {
            return st;
        }
    }

    /* Optional external dependency scanner hook reference */
    out->dep_hook      = NULL;
    out->dep_hook_name = NULL;
    JsonValue *dh_v    = NULL;
    if (json_obj_get(jobj, "dep_hook", &dh_v) == JSON_OK) {
        if (!json_is_string(dh_v)) {
            return fci_err_set(err, FCI_ERR_PARSE,
                               "job '%s' dep_hook must be a string", out->id);
        }
        const char *dhs  = NULL;
        uint32_t    dhln = 0U;
        (void)json_get_string(dh_v, &dhs, &dhln);
        if (dhln == 0U || memchr(dhs, '\0', (size_t)dhln) != NULL) {
            return fci_err_set(err, FCI_ERR_PARSE,
                               "job '%s' dep_hook must be a non-empty hook name", out->id);
        }
        char *dhexp = expand_vars(a, dhs, (size_t)dhln, p->workspace_root,
                                  mat, mat_n, out->env, out->env_count,
                                  p->global_env, p->global_env_count, budget, err);
        if (dhexp == NULL) {
            return err ? err->code : FCI_ERR_PARSE;
        }
        if (strlen(dhexp) > (size_t)FCI_HOOK_NAME_MAX ||
            !fci_hook_name_is_valid(dhexp)) {
            return fci_err_set(err, FCI_ERR_PARSE,
                               "job '%s' invalid dep_hook name '%s'", out->id, dhexp);
        }
        const fci_hook_def_t *found = NULL;
        for (size_t hi = 0U; hi < p->hook_count; ++hi) {
            if (p->hooks[hi].name != NULL && strcmp(p->hooks[hi].name, dhexp) == 0) {
                found = &p->hooks[hi];
                break;
            }
        }
        if (found == NULL) {
            return fci_err_set(err, FCI_ERR_PARSE,
                               "job '%s' dep_hook references unknown hook '%s'",
                               out->id, dhexp);
        }
        out->dep_hook      = found;
        out->dep_hook_name = found->name;
    } else if (lang_explicit) {
        const fci_hook_def_t *found = NULL;
        size_t                matches = 0U;
        for (size_t hi = 0U; hi < p->hook_count; ++hi) {
            if (fci_hook_language_matches(&p->hooks[hi], out->lang_name)) {
                found = &p->hooks[hi];
                matches++;
            }
        }
        if (matches > 1U) {
            return fci_err_set(err, FCI_ERR_PARSE,
                               "job '%s' lang '%s' matches multiple hooks; set dep_hook explicitly",
                               out->id, out->lang_name);
        }
        if (matches == 1U && found != NULL) {
            out->dep_hook      = found;
            out->dep_hook_name = found->name;
        }
    }

    /* Numeric & boolean resource hints */
    out->cpu_slots     = 1U;
    out->mem_mb        = 256U;
    out->retries       = 0U;
    out->timeout_ms    = 0ULL;
    out->weight        = 10U;
    out->cacheable     = (out->inputs_count > 0 || out->critical_inputs_count > 0 ||
                          out->outputs_count > 0 || out->scan_c_deps_count > 0 ||
                          out->dep_hook != NULL);
    out->allow_failure = false;

    int64_t iv = 0;
    bool    bv = false;
    if (json_obj_get(jobj, "cpu_slots", &v) == JSON_OK) {
        if (json_get_int(v, &iv) != JSON_OK || iv < 1 || iv > (int64_t)FCI_MAX_WORKERS) {
            return fci_err_set(err, FCI_ERR_PARSE, "job '%s' invalid cpu_slots", out->id);
        }
        out->cpu_slots = (uint32_t)iv;
    }
    if (json_obj_get(jobj, "mem_mb", &v) == JSON_OK ||
        json_obj_get(jobj, "ram_mb", &v) == JSON_OK) {
        if (json_get_int(v, &iv) != JSON_OK || iv < 1 || iv > 1048576) {
            return fci_err_set(err, FCI_ERR_PARSE, "job '%s' invalid mem_mb", out->id);
        }
        out->mem_mb = (uint32_t)iv;
    }
    if (json_obj_get(jobj, "retries", &v) == JSON_OK) {
        if (json_get_int(v, &iv) != JSON_OK || iv < 0 || iv > 10) {
            return fci_err_set(err, FCI_ERR_PARSE, "job '%s' invalid retries (0..10)", out->id);
        }
        out->retries = (uint32_t)iv;
    }
    if (json_obj_get(jobj, "timeout_ms", &v) == JSON_OK) {
        if (json_get_int(v, &iv) != JSON_OK || iv < 0) {
            return fci_err_set(err, FCI_ERR_PARSE, "job '%s' invalid timeout_ms", out->id);
        }
        out->timeout_ms = (uint64_t)iv;
    }
    if (json_obj_get(jobj, "weight", &v) == JSON_OK) {
        if (json_get_int(v, &iv) != JSON_OK || iv < 1 || iv > 1000000) {
            return fci_err_set(err, FCI_ERR_PARSE, "job '%s' invalid weight", out->id);
        }
        out->weight = (uint32_t)iv;
    }
    if (json_obj_get(jobj, "cache", &v) == JSON_OK) {
        if (json_get_bool(v, &bv) != JSON_OK) {
            return fci_err_set(err, FCI_ERR_PARSE, "job '%s' cache must be bool", out->id);
        }
        out->cacheable = bv;
    }
    if (json_obj_get(jobj, "allow_failure", &v) == JSON_OK) {
        if (json_get_bool(v, &bv) != JSON_OK) {
            return fci_err_set(err, FCI_ERR_PARSE, "job '%s' allow_failure must be bool", out->id);
        }
        out->allow_failure = bv;
    }

    return FCI_OK;
}

typedef struct {
    fci_job_t *items;
    size_t     count;
    size_t     cap;
} job_vec_t;

static fci_status_t job_vec_push(job_vec_t *jv, const fci_job_t *j, fci_err_t *err) {
    if (jv->count >= FCI_MAX_JOBS) {
        return fci_err_set(err, FCI_ERR_LIMIT, "pipeline exceeds FCI_MAX_JOBS (%u)",
                           (unsigned)FCI_MAX_JOBS);
    }
    if (jv->count == jv->cap) {
        size_t ncap = (jv->cap == 0) ? 16U : (jv->cap * 2U);
        if (ncap > FCI_MAX_JOBS) {
            ncap = FCI_MAX_JOBS;
        }
        fci_job_t *ni = (fci_job_t *)realloc(jv->items, ncap * sizeof(fci_job_t));
        if (ni == NULL) {
            return fci_err_set(err, FCI_ERR_NOMEM, "OOM growing job list");
        }
        jv->items = ni;
        jv->cap   = ncap;
    }
    jv->items[jv->count++] = *j;
    return FCI_OK;
}

static fci_status_t expand_job_entry(fci_pipeline_t *p, const JsonValue *jobj,
                                     const char *fallback_id, job_vec_t *out_jobs,
                                     expansion_budget_t *budget, fci_err_t *err) {
    if (!json_is_object(jobj)) {
        return fci_err_set(err, FCI_ERR_PARSE, "job entry must be a JSON object");
    }

    JsonValue *mat_v = NULL;
    if (json_obj_get(jobj, "matrix", &mat_v) != JSON_OK || json_is_null(mat_v)) {
        fci_job_t job;
        fci_status_t st = parse_single_job(p, jobj, fallback_id, NULL, 0, budget, &job, err);
        if (st != FCI_OK) {
            return st;
        }
        return job_vec_push(out_jobs, &job, err);
    }

    if (!json_is_object(mat_v)) {
        return fci_err_set(err, FCI_ERR_PARSE, "job 'matrix' must be a JSON object");
    }

    uint32_t axis_count = 0;
    (void)json_get_obj_len(mat_v, &axis_count);
    if (axis_count == 0) {
        fci_job_t job;
        fci_status_t st = parse_single_job(p, jobj, fallback_id, NULL, 0, budget, &job, err);
        if (st != FCI_OK) {
            return st;
        }
        return job_vec_push(out_jobs, &job, err);
    }
    if (axis_count > 16U) {
        return fci_err_set(err, FCI_ERR_LIMIT, "matrix has too many axes (%u > 16)", axis_count);
    }

    matrix_axis_t axes[16];
    memset(axes, 0, sizeof(axes));
    size_t total_combos = 1U;

    for (uint32_t a_idx = 0; a_idx < axis_count; ++a_idx) {
        const char *k    = NULL;
        uint32_t    klen = 0;
        JsonValue  *av   = NULL;
        if (json_obj_iter(mat_v, a_idx, &k, &klen, &av) != JSON_OK || !json_is_array(av)) {
            return fci_err_set(err, FCI_ERR_PARSE, "matrix axis must be an array");
        }
        uint32_t vlen = 0;
        (void)json_get_arr_len(av, &vlen);
        if (vlen == 0) {
            return fci_err_set(err, FCI_ERR_PARSE, "matrix axis cannot be empty");
        }
        if (fci_mul_overflow_sz(total_combos, (size_t)vlen, &total_combos) ||
            total_combos > FCI_MAX_MATRIX) {
            return fci_err_set(err, FCI_ERR_LIMIT,
                               "matrix Cartesian product exceeds limit (%u)",
                               (unsigned)FCI_MAX_MATRIX);
        }

        axes[a_idx].key   = fci_arena_strndup(&p->arena, k, (size_t)klen);
        axes[a_idx].vals  = (const char **)fci_arena_calloc(&p->arena, (size_t)vlen,
                                                            sizeof(const char *));
        axes[a_idx].count = (size_t)vlen;
        if (axes[a_idx].key == NULL || axes[a_idx].vals == NULL) {
            return fci_err_set(err, FCI_ERR_NOMEM, "arena OOM for matrix axis");
        }

        for (uint32_t j = 0; j < vlen; ++j) {
            JsonValue *ve = NULL;
            (void)json_arr_get(av, j, &ve);
            if (json_is_string(ve)) {
                axes[a_idx].vals[j] = arena_dup_json_str(&p->arena, ve);
            } else if (json_is_integer(ve)) {
                int64_t iv = 0;
                (void)json_get_int(ve, &iv);
                char nbuf[32];
                int  n = snprintf(nbuf, sizeof(nbuf), "%lld", (long long)iv);
                axes[a_idx].vals[j] = fci_arena_strndup(&p->arena, nbuf, (size_t)(n > 0 ? n : 0));
            } else {
                return fci_err_set(err, FCI_ERR_PARSE,
                                   "matrix values must be strings or integers");
            }
            if (axes[a_idx].vals[j] == NULL) {
                return fci_err_set(err, FCI_ERR_NOMEM, "arena OOM for matrix value");
            }
        }
    }

    /* Emit Cartesian product */
    kv_pair_t combo[16];
    for (size_t c = 0; c < total_combos; ++c) {
        size_t rem = c;
        for (size_t ax = axis_count; ax > 0; --ax) {
            size_t idx       = ax - 1U;
            size_t pick      = rem % axes[idx].count;
            rem             /= axes[idx].count;
            combo[idx].key   = axes[idx].key;
            combo[idx].val   = axes[idx].vals[pick];
        }
        fci_job_t job;
        fci_status_t st = parse_single_job(p, jobj, fallback_id, combo, axis_count,
                                           budget, &job, err);
        if (st != FCI_OK) {
            return st;
        }
        st = job_vec_push(out_jobs, &job, err);
        if (st != FCI_OK) {
            return st;
        }
    }
    return FCI_OK;
}

int32_t fci_pipeline_find_job(const fci_pipeline_t *p, const char *id) {
    if (p == NULL || id == NULL) {
        return -1;
    }
    for (size_t i = 0; i < p->job_count; ++i) {
        if (strcmp(p->jobs[i].id, id) == 0) {
            return (int32_t)i;
        }
    }
    return -1;
}

static uint64_t manifest_hash_id(const char *s) {
    uint64_t h = 14695981039346656037ULL;
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; ++p) {
        h ^= (uint64_t)(*p);
        h *= 1099511628211ULL;
    }
    return h;
}

/* ---- Output overlap detection (canonical paths, sorted flat entries) ---- */

#define FCI_OUTPUT_BITSET_WORDS ((FCI_MAX_JOBS + 63U) / 64U)

typedef struct {
    const char *path;
    size_t      job_idx;
    size_t      out_idx;
} output_entry_t;

typedef struct {
    const char *path;
    size_t      start;
    size_t      end;
} output_group_t;

static unsigned char output_fold_char(unsigned char c) {
#if defined(FCI_OS_WINDOWS) || defined(FCI_OS_MACOS)
    return (unsigned char)tolower(c);
#else
    return c;
#endif
}

/* Order '/' before every other byte so that paths form a preorder where each
 * path's descendant subtree is contiguous immediately after the path itself. */
static int output_char_rank(unsigned char c) {
    if (c == '/') {
        return 0;
    }
    return (int)output_fold_char(c) + 1;
}

static int output_path_cmp(const char *a, const char *b) {
    while (*a != '\0' && *b != '\0') {
        int ra = output_char_rank((unsigned char)*a);
        int rb = output_char_rank((unsigned char)*b);
        if (ra != rb) {
            return (ra < rb) ? -1 : 1;
        }
        a++;
        b++;
    }
    if (*a != '\0') return 1;
    if (*b != '\0') return -1;
    return 0;
}

static bool output_path_is_strict_ancestor(const char *anc, const char *path) {
    size_t alen = strlen(anc);
    for (size_t i = 0U; i < alen; ++i) {
        if (path[i] == '\0') {
            return false;
        }
        if (output_fold_char((unsigned char)anc[i]) !=
            output_fold_char((unsigned char)path[i])) {
            return false;
        }
    }
    return path[alen] == '/';
}

static int output_entry_cmp(const void *va, const void *vb) {
    const output_entry_t *a = (const output_entry_t *)va;
    const output_entry_t *b = (const output_entry_t *)vb;
    int c = output_path_cmp(a->path, b->path);
    if (c != 0) {
        return c;
    }
    if (a->job_idx != b->job_idx) {
        return (a->job_idx < b->job_idx) ? -1 : 1;
    }
    if (a->out_idx != b->out_idx) {
        return (a->out_idx < b->out_idx) ? -1 : 1;
    }
    return 0;
}

static bool overlap_bitset_has_unordered(const uint64_t *candidates,
                                         const uint64_t *ordered_row,
                                         size_t words) {
    for (size_t w = 0U; w < words; ++w) {
        if ((candidates[w] & ~ordered_row[w]) != 0ULL) {
            return true;
        }
    }
    return false;
}

static size_t overlap_bitset_first_unordered(const uint64_t *candidates,
                                             const uint64_t *ordered_row,
                                             size_t words) {
    for (size_t w = 0U; w < words; ++w) {
        uint64_t v = candidates[w] & ~ordered_row[w];
        if (v != 0ULL) {
            size_t bit = 0U;
            while ((v & 1ULL) == 0ULL) {
                v >>= 1U;
                bit++;
            }
            return w * 64U + bit;
        }
    }
    return SIZE_MAX;
}

static const output_entry_t *overlap_group_find_job(const output_entry_t *entries,
                                                    size_t start, size_t end,
                                                    size_t job_idx) {
    size_t lo = start;
    size_t hi = end;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2U;
        if (entries[mid].job_idx < job_idx) {
            lo = mid + 1U;
        } else {
            hi = mid;
        }
    }
    if (lo < end && entries[lo].job_idx == job_idx) {
        return &entries[lo];
    }
    return NULL;
}

static void overlap_group_adjust_counts(const output_entry_t *entries,
                                        size_t start, size_t end,
                                        uint32_t *job_counts,
                                        uint64_t *ancestor_bits,
                                        bool add) {
    size_t idx = start;
    while (idx < end) {
        size_t job_idx = entries[idx].job_idx;
        while (idx < end && entries[idx].job_idx == job_idx) {
            idx++;
        }
        if (add) {
            if (job_counts[job_idx] == 0U) {
                ancestor_bits[job_idx / 64U] |= (1ULL << (job_idx % 64U));
            }
            job_counts[job_idx]++;
        } else if (job_counts[job_idx] > 0U) {
            job_counts[job_idx]--;
            if (job_counts[job_idx] == 0U) {
                ancestor_bits[job_idx / 64U] &= ~(1ULL << (job_idx % 64U));
            }
        }
    }
}

static const output_entry_t *overlap_find_root_entry(const output_entry_t *entries,
                                                     size_t total, size_t job_idx) {
    for (size_t i = 0U; i < total; ++i) {
        if (entries[i].job_idx == job_idx && strcmp(entries[i].path, ".") == 0) {
            return &entries[i];
        }
    }
    return NULL;
}

static const output_entry_t *overlap_find_ancestor_entry(const output_entry_t *entries,
                                                         const output_group_t *stack,
                                                         size_t sp, size_t job_idx) {
    while (sp > 0U) {
        sp--;
        const output_entry_t *e =
            overlap_group_find_job(entries, stack[sp].start, stack[sp].end, job_idx);
        if (e != NULL) {
            return e;
        }
    }
    return NULL;
}

static void overlap_free_buffers(output_entry_t *entries, uint64_t *ordered,
                                 output_group_t *stack, uint32_t *job_counts) {
    free(entries);
    free(ordered);
    free(stack);
    free(job_counts);
}

static fci_status_t overlap_report_error(fci_err_t *err, const fci_pipeline_t *p,
                                         const output_entry_t *a,
                                         const output_entry_t *b) {
    if (a->job_idx > b->job_idx) {
        const output_entry_t *tmp = a;
        a = b;
        b = tmp;
    }
    return fci_err_set(err, FCI_ERR_INVAL,
                       "concurrent jobs '%s' and '%s' have overlapping outputs ('%s' vs '%s'); add a 'needs' dependency",
                       p->jobs[a->job_idx].id, p->jobs[b->job_idx].id,
                       a->path, b->path);
}

static fci_status_t check_output_overlaps(const fci_pipeline_t *p,
                                          const uint64_t *reach, size_t words,
                                          fci_err_t *err) {
    size_t n = p->job_count;
    size_t total = 0U;
    for (size_t i = 0U; i < n; ++i) {
        if (fci_add_overflow_sz(total, p->jobs[i].outputs_count, &total)) {
            return fci_err_set(err, FCI_ERR_NOMEM, "OOM checking DAG output overlap");
        }
    }
    if (total == 0U) {
        return FCI_OK;
    }
    if (words > (size_t)FCI_OUTPUT_BITSET_WORDS) {
        return fci_err_set(err, FCI_ERR_LIMIT, "too many jobs for output overlap check");
    }

    output_entry_t *entries = (output_entry_t *)malloc(total * sizeof(*entries));
    uint64_t       *ordered = (uint64_t *)calloc(n * words, sizeof(uint64_t));
    output_group_t *stack = (output_group_t *)malloc(total * sizeof(*stack));
    uint32_t       *job_counts = (uint32_t *)calloc(n, sizeof(uint32_t));
    if (entries == NULL || ordered == NULL || stack == NULL || job_counts == NULL) {
        overlap_free_buffers(entries, ordered, stack, job_counts);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM checking DAG output overlap");
    }

    size_t entry_count = 0U;
    for (size_t i = 0U; i < n; ++i) {
        for (size_t oi = 0U; oi < p->jobs[i].outputs_count; ++oi) {
            entries[entry_count].path    = p->jobs[i].outputs[oi];
            entries[entry_count].job_idx = i;
            entries[entry_count].out_idx = oi;
            entry_count++;
        }
    }

    /* ordered[j] = {j} union all jobs reachable from j or reaching j. */
    for (size_t i = 0U; i < n; ++i) {
        uint64_t *row = ordered + i * words;
        memcpy(row, reach + i * words, words * sizeof(uint64_t));
        row[i / 64U] |= (1ULL << (i % 64U));
    }
    for (size_t u = 0U; u < n; ++u) {
        const uint64_t *ru = reach + u * words;
        for (size_t v = 0U; v < n; ++v) {
            if ((ru[v / 64U] & (1ULL << (v % 64U))) != 0ULL) {
                ordered[v * words + u / 64U] |= (1ULL << (u % 64U));
            }
        }
    }

    qsort(entries, entry_count, sizeof(*entries), output_entry_cmp);

    uint64_t root_bits[FCI_OUTPUT_BITSET_WORDS];
    uint64_t group_bits[FCI_OUTPUT_BITSET_WORDS];
    uint64_t ancestor_bits[FCI_OUTPUT_BITSET_WORDS];
    memset(root_bits, 0, sizeof(root_bits));
    memset(ancestor_bits, 0, sizeof(ancestor_bits));
    for (size_t idx = 0U; idx < entry_count; ++idx) {
        if (strcmp(entries[idx].path, ".") == 0) {
            size_t j = entries[idx].job_idx;
            root_bits[j / 64U] |= (1ULL << (j % 64U));
        }
    }

    size_t sp     = 0U;
    size_t gstart = 0U;
    while (gstart < entry_count) {
        const char *gpath = entries[gstart].path;
        size_t      gend  = gstart + 1U;
        while (gend < entry_count && output_path_cmp(entries[gend].path, gpath) == 0) {
            gend++;
        }
        bool is_root_group = (strcmp(gpath, ".") == 0);

        /* Pop groups that are no longer proper ancestor directories of gpath. */
        while (sp > 0U) {
            const output_group_t *top = &stack[sp - 1U];
            if (output_path_is_strict_ancestor(top->path, gpath)) {
                break;
            }
            overlap_group_adjust_counts(entries, top->start, top->end,
                                        job_counts, ancestor_bits, false);
            sp--;
        }

        memset(group_bits, 0, sizeof(group_bits));
        for (size_t idx = gstart; idx < gend; ++idx) {
            size_t j = entries[idx].job_idx;
            group_bits[j / 64U] |= (1ULL << (j % 64U));
        }

        for (size_t idx = gstart; idx < gend; ) {
            size_t                  j   = entries[idx].job_idx;
            const output_entry_t   *cur = &entries[idx];
            const uint64_t         *oj  = ordered + j * words;
            const output_entry_t   *other = NULL;

            if (overlap_bitset_has_unordered(group_bits, oj, words)) {
                size_t bad = overlap_bitset_first_unordered(group_bits, oj, words);
                other = overlap_group_find_job(entries, gstart, gend, bad);
            }
            if (other == NULL && !is_root_group &&
                overlap_bitset_has_unordered(root_bits, oj, words)) {
                size_t bad = overlap_bitset_first_unordered(root_bits, oj, words);
                other = overlap_find_root_entry(entries, entry_count, bad);
            }
            if (other == NULL && overlap_bitset_has_unordered(ancestor_bits, oj, words)) {
                size_t bad = overlap_bitset_first_unordered(ancestor_bits, oj, words);
                other = overlap_find_ancestor_entry(entries, stack, sp, bad);
            }
            if (other != NULL) {
                fci_status_t st = overlap_report_error(err, p, cur, other);
                overlap_free_buffers(entries, ordered, stack, job_counts);
                return st;
            }

            while (idx < gend && entries[idx].job_idx == j) {
                idx++;
            }
        }

        if (!is_root_group) {
            stack[sp].path  = gpath;
            stack[sp].start = gstart;
            stack[sp].end   = gend;
            sp++;
            overlap_group_adjust_counts(entries, gstart, gend,
                                        job_counts, ancestor_bits, true);
        }
        gstart = gend;
    }

    overlap_free_buffers(entries, ordered, stack, job_counts);
    return FCI_OK;
}

static fci_status_t resolve_and_analyze_dag(fci_pipeline_t *p, fci_err_t *err) {
    size_t n = p->job_count;
    if (n == 0) {
        return fci_err_set(err, FCI_ERR_PARSE, "pipeline contains no jobs");
    }

    /* Build O(N) open-addressed hash table (id -> job index + 1; 0 == empty)
     * for duplicate detection and O(1) needs[] resolution. */
    size_t ht_cap = 16U;
    while (ht_cap < n * 2U) {
        if (ht_cap > SIZE_MAX / 2U) {
            return fci_err_set(err, FCI_ERR_NOMEM, "pipeline job table overflow");
        }
        ht_cap <<= 1U;
    }
    size_t    ht_mask = ht_cap - 1U;
    uint32_t *ht      = (uint32_t *)calloc(ht_cap, sizeof(uint32_t));
    if (ht == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM during DAG job index build");
    }
    for (size_t i = 0; i < n; ++i) {
        const char *id   = p->jobs[i].id;
        size_t      slot = (size_t)(manifest_hash_id(id) & (uint64_t)ht_mask);
        while (ht[slot] != 0U) {
            size_t existing = (size_t)(ht[slot] - 1U);
            if (strcmp(p->jobs[existing].id, id) == 0) {
                free(ht);
                return fci_err_set(err, FCI_ERR_PARSE, "duplicate job id '%s'", id);
            }
            slot = (slot + 1U) & ht_mask;
        }
        ht[slot] = (uint32_t)(i + 1U);
    }

    uint32_t *indeg      = (uint32_t *)calloc(n, sizeof(uint32_t));
    uint32_t *out_counts = (uint32_t *)calloc(n, sizeof(uint32_t));
    uint32_t *queue      = (uint32_t *)malloc(n * sizeof(uint32_t));
    p->topo_order        = (uint32_t *)fci_arena_calloc(&p->arena, n, sizeof(uint32_t));

    if (indeg == NULL || out_counts == NULL || queue == NULL || p->topo_order == NULL) {
        free(ht);
        free(indeg);
        free(out_counts);
        free(queue);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM during DAG analysis");
    }

    /* Resolve needs[] -> dep_indices[] via O(1) hash lookup */
    for (size_t i = 0; i < n; ++i) {
        fci_job_t *job = &p->jobs[i];
        if (job->needs_count == 0) {
            continue;
        }
        job->dep_indices = (uint32_t *)fci_arena_calloc(&p->arena, job->needs_count,
                                                        sizeof(uint32_t));
        if (job->dep_indices == NULL) {
            free(ht);
            free(indeg);
            free(out_counts);
            free(queue);
            return fci_err_set(err, FCI_ERR_NOMEM, "arena OOM for dep_indices");
        }
        size_t unique_deps = 0;
        for (size_t d = 0; d < job->needs_count; ++d) {
            const char *need = job->needs[d];
            int32_t     dep_idx = -1;
            size_t      slot    = (size_t)(manifest_hash_id(need) & (uint64_t)ht_mask);
            while (ht[slot] != 0U) {
                size_t cand = (size_t)(ht[slot] - 1U);
                if (strcmp(p->jobs[cand].id, need) == 0) {
                    dep_idx = (int32_t)cand;
                    break;
                }
                slot = (slot + 1U) & ht_mask;
            }
            if (dep_idx < 0) {
                free(ht);
                free(indeg);
                free(out_counts);
                free(queue);
                return fci_err_set(err, FCI_ERR_PARSE,
                                   "job '%s' depends on unknown job '%s'",
                                   job->id, job->needs[d]);
            }
            if ((size_t)dep_idx == i) {
                free(ht);
                free(indeg);
                free(out_counts);
                free(queue);
                return fci_err_set(err, FCI_ERR_CYCLE,
                                   "job '%s' cannot depend on itself", job->id);
            }
            bool dup = false;
            for (size_t k = 0; k < unique_deps; ++k) {
                if (job->dep_indices[k] == (uint32_t)dep_idx) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                job->dep_indices[unique_deps++] = (uint32_t)dep_idx;
                indeg[i]++;
                out_counts[dep_idx]++;
            }
        }
        job->dep_count = unique_deps;
    }
    free(ht);

    /* Build reverse adjacency list (u -> children depending on u) for O(V+E) Kahn + critical path */
    uint32_t **children = (uint32_t **)calloc(n, sizeof(uint32_t *));
    uint32_t  *child_pos = (uint32_t *)calloc(n, sizeof(uint32_t));
    if (children == NULL || child_pos == NULL) {
        free(indeg);
        free(out_counts);
        free(queue);
        free(children);
        free(child_pos);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM building DAG adjacency");
    }

    bool adj_oom = false;
    for (size_t u = 0; u < n; ++u) {
        if (out_counts[u] > 0) {
            children[u] = (uint32_t *)malloc((size_t)out_counts[u] * sizeof(uint32_t));
            if (children[u] == NULL) {
                adj_oom = true;
                break;
            }
        }
    }
    if (adj_oom) {
        for (size_t u = 0; u < n; ++u) {
            free(children[u]);
        }
        free(children);
        free(child_pos);
        free(indeg);
        free(out_counts);
        free(queue);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM allocating DAG child arrays");
    }

    for (size_t v = 0; v < n; ++v) {
        for (size_t d = 0; d < p->jobs[v].dep_count; ++d) {
            uint32_t u = p->jobs[v].dep_indices[d];
            children[u][child_pos[u]++] = (uint32_t)v;
        }
    }

    /* Kahn's algorithm */
    size_t qh = 0, qt = 0;
    for (size_t i = 0; i < n; ++i) {
        if (indeg[i] == 0) {
            queue[qt++] = (uint32_t)i;
        }
    }

    size_t visited = 0;
    while (qh < qt) {
        uint32_t u = queue[qh++];
        p->topo_order[visited]  = u;
        p->jobs[u].topo_rank    = (uint32_t)visited;
        visited++;

        for (uint32_t c = 0; c < out_counts[u]; ++c) {
            uint32_t v = children[u][c];
            if (--indeg[v] == 0) {
                queue[qt++] = v;
            }
        }
    }

    if (visited != n) {
        for (size_t u = 0; u < n; ++u) {
            free(children[u]);
        }
        free(children);
        free(child_pos);
        free(indeg);
        free(out_counts);
        free(queue);
        return fci_err_set(err, FCI_ERR_CYCLE,
                           "dependency cycle detected in pipeline DAG (%zu/%zu jobs ordered)",
                           visited, n);
    }

    /* Critical-path priority weight (reverse topological DP) */
    for (size_t r = n; r > 0; --r) {
        uint32_t u      = p->topo_order[r - 1U];
        uint32_t max_ch = 0;
        for (uint32_t c = 0; c < out_counts[u]; ++c) {
            uint32_t v = children[u][c];
            if (p->jobs[v].critical_path_weight > max_ch) {
                max_ch = p->jobs[v].critical_path_weight;
            }
        }
        uint64_t sum = (uint64_t)p->jobs[u].weight + (uint64_t)max_ch;
        p->jobs[u].critical_path_weight = (sum > UINT32_MAX) ? UINT32_MAX : (uint32_t)sum;
    }

    /* Detect overlapping declared outputs across unordered (potentially concurrent)
     * jobs to prevent parallel workspace corruption and poisoned CAS entries. */
    size_t jobs_with_outputs = 0U;
    for (size_t i = 0; i < n; ++i) {
        if (p->jobs[i].outputs_count > 0U) jobs_with_outputs++;
    }
    if (jobs_with_outputs > 1U) {
        size_t    words = (n + 63U) / 64U;
        uint64_t *reach = (uint64_t *)calloc(n * words, sizeof(uint64_t));
        if (reach == NULL) {
            for (size_t u = 0; u < n; ++u) free(children[u]);
            free(children);
            free(child_pos);
            free(indeg);
            free(out_counts);
            free(queue);
            return fci_err_set(err, FCI_ERR_NOMEM, "OOM checking DAG output overlap");
        }
        for (size_t r = n; r > 0; --r) {
            uint32_t  u    = p->topo_order[r - 1U];
            uint64_t *ru   = reach + ((size_t)u * words);
            for (uint32_t c = 0; c < out_counts[u]; ++c) {
                uint32_t  v  = children[u][c];
                uint64_t *rv = reach + ((size_t)v * words);
                ru[v / 64U] |= (1ULL << (v % 64U));
                for (size_t w = 0; w < words; ++w) {
                    ru[w] |= rv[w];
                }
            }
        }

        fci_status_t overlap_st = check_output_overlaps(p, reach, words, err);
        free(reach);
        if (overlap_st != FCI_OK) {
            for (size_t u = 0; u < n; ++u) free(children[u]);
            free(children);
            free(child_pos);
            free(indeg);
            free(out_counts);
            free(queue);
            return overlap_st;
        }
    }

    for (size_t u = 0; u < n; ++u) {
        free(children[u]);
    }
    free(children);
    free(child_pos);
    free(indeg);
    free(out_counts);
    free(queue);
    return FCI_OK;
}

fci_status_t fci_manifest_parse_mem(const char *json_text, size_t json_len,
                                    const char *workspace_root,
                                    fci_pipeline_t *out, fci_err_t *err) {
    if (json_text == NULL || out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid manifest_parse arguments");
    }
    memset(out, 0, sizeof(*out));
    if (json_len > (size_t)FCI_MAX_MANIFEST_BYTES) {
        return fci_err_set(err, FCI_ERR_LIMIT,
                           "manifest exceeds FCI_MAX_MANIFEST_BYTES (%u bytes)",
                           (unsigned)FCI_MAX_MANIFEST_BYTES);
    }
    expansion_budget_t exp_budget;
    memset(&exp_budget, 0, sizeof(exp_budget));
    if (!fci_arena_init(&out->arena, 32U * 1024U)) {
        return fci_err_set(err, FCI_ERR_NOMEM, "failed to initialize manifest arena");
    }

    JsonArena *ja = json_arena_create(NULL, 64U * 1024U);
    if (ja == NULL) {
        fci_arena_destroy(&out->arena);
        return fci_err_set(err, FCI_ERR_NOMEM, "failed to create sJson arena");
    }

    JsonError  jerr = JSON_OK;
    JsonValue *root = json_parse(ja, json_text, json_len, &jerr);
    if (root == NULL || !json_is_object(root)) {
        const char *msg = json_error_str(jerr);
        json_arena_destroy(ja);
        fci_arena_destroy(&out->arena);
        return fci_err_set(err, FCI_ERR_PARSE, "invalid fastci.json: %s",
                           msg ? msg : "root must be object");
    }

    JsonValue *v = NULL;
    /* Pipeline manifest schema v1: absent version means legacy/v1; any other
     * explicit value or non-string is rejected rather than silently ignored. */
    if (json_obj_get(root, "version", &v) == JSON_OK) {
        if (!json_is_string(v)) {
            json_arena_destroy(ja);
            fci_arena_destroy(&out->arena);
            return fci_err_set(err, FCI_ERR_PARSE,
                               "manifest 'version' must be the string \"1\"");
        }
        const char *vs   = NULL;
        uint32_t    vlen = 0;
        if (json_get_string(v, &vs, &vlen) != JSON_OK || vs == NULL ||
            vlen != 1U || vs[0] != '1') {
            json_arena_destroy(ja);
            fci_arena_destroy(&out->arena);
            return fci_err_set(err, FCI_ERR_UNSUP,
                               "unsupported manifest version (expected \"1\")");
        }
    }
    out->version = fci_arena_strdup(&out->arena, "1");
    if (out->version == NULL) {
        json_arena_destroy(ja);
        fci_arena_destroy(&out->arena);
        return fci_err_set(err, FCI_ERR_NOMEM, "arena OOM for manifest version");
    }

    /* Workspace root */
    if (workspace_root != NULL && workspace_root[0] != '\0') {
        out->workspace_root = fci_arena_strdup(&out->arena, workspace_root);
    } else {
        char cwd[FCI_MAX_PATH];
        if (fci_getcwd(cwd, sizeof(cwd), err) != FCI_OK) {
            json_arena_destroy(ja);
            fci_arena_destroy(&out->arena);
            return err ? err->code : FCI_ERR_IO;
        }
        out->workspace_root = fci_arena_strdup(&out->arena, cwd);
    }

    if (json_obj_get(root, "name", &v) == JSON_OK && json_is_string(v)) {
        out->name = arena_dup_json_str(&out->arena, v);
    } else {
        out->name = fci_arena_strdup(&out->arena, "fastci-pipeline");
    }

    out->cache_dir_explicit = false;
    if (json_obj_get(root, "cache_dir", &v) == JSON_OK && json_is_string(v)) {
        out->cache_dir = arena_dup_json_str(&out->arena, v);
        out->cache_dir_explicit = true;
    } else {
        out->cache_dir = fci_arena_strdup(&out->arena, ".fastci/cache");
    }

    out->verify_inputs = FCI_STATCACHE_SAMPLE;
    if (json_obj_get(root, "verify_inputs", &v) == JSON_OK) {
        if (!json_is_string(v)) {
            json_arena_destroy(ja);
            fci_arena_destroy(&out->arena);
            return fci_err_set(err, FCI_ERR_PARSE, "'verify_inputs' must be string");
        }
        char *vstr = arena_dup_json_str(&out->arena, v);
        if (vstr == NULL || !fci_statcache_verify_from_name(vstr, &out->verify_inputs)) {
            json_arena_destroy(ja);
            fci_arena_destroy(&out->arena);
            return fci_err_set(err, FCI_ERR_PARSE,
                               "invalid 'verify_inputs' (expected fast|sample|strict)");
        }
    }

    if (json_obj_get(root, "remote_cache", &v) == JSON_OK && json_is_string(v)) {
        const char *rs   = NULL;
        uint32_t    rlen = 0;
        (void)json_get_string(v, &rs, &rlen);
        if (rlen > 0) {
            out->remote_cache = expand_vars(&out->arena, rs, (size_t)rlen, out->workspace_root,
                                            NULL, 0, NULL, 0, NULL, 0, &exp_budget, err);
            if (out->remote_cache == NULL) {
                json_arena_destroy(ja);
                fci_arena_destroy(&out->arena);
                return err ? err->code : FCI_ERR_PARSE;
            }
        }
    }
    if (json_obj_get(root, "remote_read_only", &v) == JSON_OK) {
        bool ro = false;
        if (json_get_bool(v, &ro) == JSON_OK) {
            out->remote_read_only = ro;
        }
    }

    int64_t iv = 0;
    if (json_obj_get(root, "workers", &v) == JSON_OK && json_get_int(v, &iv) == JSON_OK && iv > 0) {
        out->default_workers = (iv > (int64_t)FCI_MAX_WORKERS) ? (uint32_t)FCI_MAX_WORKERS
                                                               : (uint32_t)iv;
    }
    if (json_obj_get(root, "max_ram_mb", &v) == JSON_OK && json_get_int(v, &iv) == JSON_OK && iv > 0) {
        out->max_ram_mb = (uint64_t)iv;
    }

    /* Global env */
    if (json_obj_get(root, "env", &v) == JSON_OK) {
        fci_status_t st = parse_env_obj(&out->arena, v, out->workspace_root,
                                        NULL, 0, NULL, 0, &exp_budget,
                                        &out->global_env, &out->global_env_count, err);
        if (st != FCI_OK) {
            json_arena_destroy(ja);
            fci_arena_destroy(&out->arena);
            return st;
        }
    }

    /* Optional external dependency scanner hooks registry */
    if (json_obj_get(root, "hooks", &v) == JSON_OK) {
        fci_status_t st = parse_hook_registry_field(out, v, &exp_budget, err);
        if (st != FCI_OK) {
            json_arena_destroy(ja);
            fci_arena_destroy(&out->arena);
            return st;
        }
    }

    /* Jobs: accept array OR object map */
    JsonValue *jobs_v = NULL;
    if (json_obj_get(root, "jobs", &jobs_v) != JSON_OK) {
        json_arena_destroy(ja);
        fci_arena_destroy(&out->arena);
        return fci_err_set(err, FCI_ERR_PARSE, "manifest missing required 'jobs' field");
    }

    job_vec_t jv;
    memset(&jv, 0, sizeof(jv));
    fci_status_t st = FCI_OK;

    if (json_is_array(jobs_v)) {
        uint32_t jlen = 0;
        (void)json_get_arr_len(jobs_v, &jlen);
        for (uint32_t i = 0; i < jlen; ++i) {
            JsonValue *je = NULL;
            (void)json_arr_get(jobs_v, i, &je);
            st = expand_job_entry(out, je, NULL, &jv, &exp_budget, err);
            if (st != FCI_OK) {
                break;
            }
        }
    } else if (json_is_object(jobs_v)) {
        uint32_t jlen = 0;
        (void)json_get_obj_len(jobs_v, &jlen);
        for (uint32_t i = 0; i < jlen; ++i) {
            const char *k    = NULL;
            uint32_t    klen = 0;
            JsonValue  *je   = NULL;
            (void)json_obj_iter(jobs_v, i, &k, &klen, &je);
            char *fid = fci_arena_strndup(&out->arena, k, (size_t)klen);
            if (fid == NULL) {
                st = fci_err_set(err, FCI_ERR_NOMEM, "arena OOM for job key");
                break;
            }
            st = expand_job_entry(out, je, fid, &jv, &exp_budget, err);
            if (st != FCI_OK) {
                break;
            }
        }
    } else {
        st = fci_err_set(err, FCI_ERR_PARSE, "'jobs' must be an array or object");
    }

    json_arena_destroy(ja);

    if (st != FCI_OK) {
        free(jv.items);
        fci_arena_destroy(&out->arena);
        return st;
    }

    /* Copy job structs into pipeline arena */
    out->job_count = jv.count;
    out->jobs      = (fci_job_t *)fci_arena_calloc(&out->arena, jv.count, sizeof(fci_job_t));
    if (jv.count > 0 && out->jobs == NULL) {
        free(jv.items);
        fci_arena_destroy(&out->arena);
        return fci_err_set(err, FCI_ERR_NOMEM, "arena OOM for jobs");
    }
    if (jv.count > 0) {
        memcpy(out->jobs, jv.items, jv.count * sizeof(fci_job_t));
    }
    free(jv.items);

    st = resolve_and_analyze_dag(out, err);
    if (st != FCI_OK) {
        fci_arena_destroy(&out->arena);
        memset(out, 0, sizeof(*out));
        return st;
    }
    return FCI_OK;
}

fci_status_t fci_manifest_load(const char *manifest_path,
                               const char *workspace_root,
                               fci_pipeline_t *out, fci_err_t *err) {
    if (manifest_path == NULL || out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid manifest_load arguments");
    }
    uint8_t *data = NULL;
    size_t   len  = 0;
    fci_status_t st = fci_read_file(manifest_path, FCI_MAX_MANIFEST_BYTES, &data, &len, err);
    if (st != FCI_OK) {
        return st;
    }
    st = fci_manifest_parse_mem((const char *)data, len, workspace_root, out, err);
    free(data);
    return st;
}

void fci_pipeline_destroy(fci_pipeline_t *p) {
    if (p == NULL) {
        return;
    }
    fci_arena_destroy(&p->arena);
    memset(p, 0, sizeof(*p));
}
