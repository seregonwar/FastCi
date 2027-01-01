/* FastCi - `fastci init` workspace auto-discovery, step cacheability analysis
 * and deterministic impact estimate.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "fastci/init_scan.h"

#include "fastci/ccache.h"
#include "fastci/dep_scan.h"
#include "fastci/manifest.h"

#include "json_pal.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(FCI_OS_WINDOWS)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#else
#  include <dirent.h>
#endif

/* ---- small allocation/string helpers ---- */

static char *iscan_strdup(const char *s) {
    if (s == NULL) return NULL;
    size_t n = strlen(s);
    char  *p = (char *)malloc(n + 1U);
    if (p == NULL) return NULL;
    memcpy(p, s, n + 1U);
    return p;
}

static char *iscan_strndup(const char *s, size_t n) {
    char *p = (char *)malloc(n + 1U);
    if (p == NULL) return NULL;
    if (n > 0U && s != NULL) memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static FCI_PRINTF(1, 2) char *iscan_fmt(const char *fmt, ...) {
    va_list ap;
    va_list ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int need = vsnprintf(NULL, 0U, fmt, ap);
    va_end(ap);
    if (need < 0) {
        va_end(ap2);
        return NULL;
    }
    size_t cap = (size_t)need + 1U;
    char  *buf = (char *)malloc(cap);
    if (buf == NULL) {
        va_end(ap2);
        return NULL;
    }
    (void)vsnprintf(buf, cap, fmt, ap2);
    va_end(ap2);
    return buf;
}

static char *iscan_lower(const char *s) {
    if (s == NULL) return NULL;
    size_t n = strlen(s);
    char  *p = (char *)malloc(n + 1U);
    if (p == NULL) return NULL;
    for (size_t i = 0U; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        p[i] = (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : (char)c;
    }
    p[n] = '\0';
    return p;
}

static bool iscan_ends_with_ci(const char *s, const char *suffix) {
    if (s == NULL || suffix == NULL) return false;
    size_t sl = strlen(s);
    size_t xl = strlen(suffix);
    if (xl > sl) return false;
    const char *tail = s + (sl - xl);
    for (size_t i = 0U; i < xl; ++i) {
        unsigned char a = (unsigned char)tail[i];
        unsigned char b = (unsigned char)suffix[i];
        if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + ('a' - 'A'));
        if (b >= 'A' && b <= 'Z') b = (unsigned char)(b + ('a' - 'A'));
        if (a != b) return false;
    }
    return true;
}

static uint64_t iscan_sat_add(uint64_t a, uint64_t b) {
    if (a > UINT64_MAX - b) return UINT64_MAX;
    return a + b;
}

static void iscan_free_str_array(char **items, size_t count) {
    if (items != NULL) {
        for (size_t i = 0U; i < count; ++i) free(items[i]);
        free(items);
    }
}

/* ---- path/workspace helpers ---- */

static bool iscan_root_file(const fci_str_list_t *files, const char *name) {
    for (size_t i = 0U; i < files->count; ++i) {
        if (strcmp(files->paths[i], name) == 0) return true;
    }
    return false;
}

static bool iscan_dir_in(const char *root, const char *rel) {
    char p[FCI_MAX_PATH];
    if (fci_path_join(p, sizeof(p), root, rel) != FCI_OK) return false;
    return fci_is_dir(p);
}

static bool iscan_file_exists_in(const char *root, const char *rel) {
    char p[FCI_MAX_PATH];
    if (fci_path_join(p, sizeof(p), root, rel) != FCI_OK) return false;
    fci_stat_t st;
    return fci_stat(p, &st) == FCI_OK && st.exists && !st.is_dir;
}

static char *iscan_read_text(const char *root, const char *rel, size_t max_bytes) {
    char p[FCI_MAX_PATH];
    if (fci_path_join(p, sizeof(p), root, rel) != FCI_OK) return NULL;
    uint8_t *data = NULL;
    size_t   len  = 0U;
    if (fci_read_file(p, max_bytes, &data, &len, NULL) != FCI_OK || data == NULL) {
        free(data);
        return NULL;
    }
    return (char *)data;
}

static bool iscan_root_readable(const char *root) {
#if defined(FCI_OS_WINDOWS)
    char pat[FCI_MAX_PATH];
    size_t rl = strlen(root);
    if (rl + 3U > sizeof(pat)) return false;
    memcpy(pat, root, rl);
    size_t pos = rl;
    if (pos > 0U && pat[pos - 1U] != '/' && pat[pos - 1U] != '\\') {
        pat[pos++] = '\\';
    }
    pat[pos++] = '*';
    pat[pos] = '\0';
    for (size_t i = 0U; i < pos; ++i) {
        if (pat[i] == '/') pat[i] = '\\';
    }
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    FindClose(h);
    return true;
#else
    DIR *d = opendir(root);
    if (d == NULL) return false;
    closedir(d);
    return true;
#endif
}

static bool iscan_source_ext(const char *path) {
    static const char *const k_exts[] = {
        ".c", ".h", ".cc", ".cpp", ".cxx", ".c++", ".cp", ".hpp", ".hh", ".hxx",
        ".h++", ".m", ".mm", ".cu", ".s", ".asm", ".inc",
        ".rs", ".go", ".zig", ".py", ".pyi", ".rb", ".php", ".lua", ".pl",
        ".js", ".jsx", ".mjs", ".cjs", ".ts", ".tsx", ".vue", ".svelte",
        ".java", ".kt", ".kts", ".scala", ".cs", ".fs", ".fsx", ".vb",
        ".swift", ".dart", ".ex", ".exs", ".erl", ".clj", ".r", ".sql",
        ".html", ".htm", ".css", ".scss", ".less", ".proto", ".graphql", ".gql",
        ".sh", ".bash", ".ps1", ".cmake"
    };
    const char *dot = NULL;
    for (const char *p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            dot = NULL;
        } else if (*p == '.') {
            dot = p;
        }
    }
    if (dot == NULL) return false;
    char low[16];
    size_t n = strlen(dot);
    if (n >= sizeof(low)) return false;
    for (size_t i = 0U; i <= n; ++i) {
        unsigned char c = (unsigned char)dot[i];
        low[i] = (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : (char)c;
    }
    for (size_t i = 0U; i < sizeof(k_exts) / sizeof(k_exts[0]); ++i) {
        if (strcmp(low, k_exts[i]) == 0) return true;
    }
    return false;
}

/* ---- report/step/job management ---- */

static void iscan_report_clear(fci_init_report_t *r) {
    if (r == NULL) return;
    free(r->workspace_root);
    fci_str_list_free(&r->ecosystems);
    fci_str_list_free(&r->files);
    free(r->manifest_path);
    if (r->steps != NULL) {
        for (size_t i = 0U; i < r->step_count; ++i) {
            free(r->steps[i].id);
            free(r->steps[i].command);
            free(r->steps[i].source);
            free(r->steps[i].reason);
        }
        free(r->steps);
    }
    if (r->manifest_jobs != NULL) {
        for (size_t i = 0U; i < r->manifest_job_count; ++i) {
            fci_init_job_t *j = &r->manifest_jobs[i];
            free(j->id);
            free(j->shell);
            free(j->needs);
            iscan_free_str_array(j->inputs, j->input_count);
            iscan_free_str_array(j->outputs, j->output_count);
            iscan_free_str_array(j->scan_deps, j->scan_dep_count);
            free(j->lang);
            iscan_free_str_array(j->search_dirs, j->search_dir_count);
            iscan_free_str_array(j->env_keys, j->env_count);
            iscan_free_str_array(j->env_vals, j->env_count);
        }
        free(r->manifest_jobs);
    }
    free(r->confidence);
    free(r->basis);
    memset(r, 0, sizeof(*r));
}

void fci_init_report_free(fci_init_report_t *report) {
    iscan_report_clear(report);
}

static bool iscan_add_ecosystem(fci_init_report_t *r, const char *name) {
    for (size_t i = 0U; i < r->ecosystems.count; ++i) {
        if (strcmp(r->ecosystems.paths[i], name) == 0) return true;
    }
    return fci_str_list_push(&r->ecosystems, name) == FCI_OK;
}

static bool iscan_add_file(fci_init_report_t *r, const char *path) {
    for (size_t i = 0U; i < r->files.count; ++i) {
        if (strcmp(r->files.paths[i], path) == 0) return true;
    }
    return fci_str_list_push(&r->files, path) == FCI_OK;
}

static fci_init_job_t *iscan_report_add_job(fci_init_report_t *r, const char *id,
                                            const char *shell) {
    size_t n = r->manifest_job_count;
    fci_init_job_t *nj = (fci_init_job_t *)realloc(r->manifest_jobs,
                                                   (n + 1U) * sizeof(*nj));
    if (nj == NULL) return NULL;
    r->manifest_jobs = nj;
    fci_init_job_t *j = &r->manifest_jobs[n];
    memset(j, 0, sizeof(*j));
    j->id    = iscan_strdup(id);
    j->shell = iscan_strdup(shell);
    if (j->id == NULL || j->shell == NULL) {
        free(j->id);
        free(j->shell);
        memset(j, 0, sizeof(*j));
        return NULL;
    }
    r->manifest_job_count++;
    return j;
}

static bool iscan_job_set_needs(fci_init_job_t *j, const char *needs) {
    if (needs == NULL || needs[0] == '\0') return true;
    j->needs = iscan_strdup(needs);
    return j->needs != NULL;
}

static bool iscan_job_set_lang(fci_init_job_t *j, const char *lang) {
    if (lang == NULL) return true;
    j->lang = iscan_strdup(lang);
    return j->lang != NULL;
}

static bool iscan_job_add_input(fci_init_job_t *j, const char *s) {
    char **ni = (char **)realloc(j->inputs, (j->input_count + 1U) * sizeof(char *));
    if (ni == NULL) return false;
    j->inputs = ni;
    char *dup = iscan_strdup(s);
    if (dup == NULL) return false;
    j->inputs[j->input_count++] = dup;
    return true;
}

static bool iscan_job_add_output(fci_init_job_t *j, const char *s) {
    char **ni = (char **)realloc(j->outputs, (j->output_count + 1U) * sizeof(char *));
    if (ni == NULL) return false;
    j->outputs = ni;
    char *dup = iscan_strdup(s);
    if (dup == NULL) return false;
    j->outputs[j->output_count++] = dup;
    return true;
}

static bool iscan_job_add_scan_dep(fci_init_job_t *j, const char *s) {
    char **ni = (char **)realloc(j->scan_deps, (j->scan_dep_count + 1U) * sizeof(char *));
    if (ni == NULL) return false;
    j->scan_deps = ni;
    char *dup = iscan_strdup(s);
    if (dup == NULL) return false;
    j->scan_deps[j->scan_dep_count++] = dup;
    return true;
}

static bool iscan_job_add_search_dir(fci_init_job_t *j, const char *s) {
    char **ni = (char **)realloc(j->search_dirs,
                                 (j->search_dir_count + 1U) * sizeof(char *));
    if (ni == NULL) return false;
    j->search_dirs = ni;
    char *dup = iscan_strdup(s);
    if (dup == NULL) return false;
    j->search_dirs[j->search_dir_count++] = dup;
    return true;
}

static bool iscan_job_add_env(fci_init_job_t *j, const char *key, const char *val) {
    if (key == NULL || key[0] == '\0' || val == NULL) return false;
    for (size_t i = 0U; i < j->env_count; ++i) {
        if (j->env_keys[i] != NULL && strcmp(j->env_keys[i], key) == 0) {
            char *nv = iscan_strdup(val);
            if (nv == NULL) return false;
            free(j->env_vals[i]);
            j->env_vals[i] = nv;
            return true;
        }
    }
    char **nk = (char **)realloc(j->env_keys, (j->env_count + 1U) * sizeof(char *));
    if (nk == NULL) return false;
    j->env_keys = nk;
    char **nv = (char **)realloc(j->env_vals, (j->env_count + 1U) * sizeof(char *));
    if (nv == NULL) return false;
    j->env_vals = nv;
    char *kd = iscan_strdup(key);
    char *vd = iscan_strdup(val);
    if (kd == NULL || vd == NULL) {
        free(kd);
        free(vd);
        return false;
    }
    j->env_keys[j->env_count] = kd;
    j->env_vals[j->env_count] = vd;
    j->env_count++;
    return true;
}

static bool iscan_report_set_job_env(fci_init_report_t *r, const char *job_id,
                                     const char *key, const char *val) {
    if (r == NULL || job_id == NULL) return false;
    for (size_t i = 0U; i < r->manifest_job_count; ++i) {
        if (r->manifest_jobs[i].id != NULL &&
            strcmp(r->manifest_jobs[i].id, job_id) == 0) {
            return iscan_job_add_env(&r->manifest_jobs[i], key, val);
        }
    }
    return true;
}

static bool iscan_job_cacheable(const fci_init_job_t *j) {
    return j->input_count > 0U || j->output_count > 0U || j->scan_dep_count > 0U;
}

static char *iscan_job_default_reason(const fci_init_job_t *j, const char *note) {
    const char *suffix = (note != NULL && note[0] != '\0') ? note : "";
    const char *sep = (suffix[0] != '\0') ? "; " : "";
    if (j->input_count > 0U && j->output_count > 0U) {
        return iscan_fmt("declares inputs (%zu) and outputs (%zu); FastCi caches declared "
                         "outputs keyed by hashed inputs, command, environment, and upstream "
                         "action keys%s%s",
                         j->input_count, j->output_count, sep, suffix);
    }
    if (j->input_count > 0U) {
        return iscan_fmt("declares inputs (%zu) so the job is cacheable, but no outputs are "
                         "declared: cache hits replay captured stdout/stderr only, not "
                         "workspace artifacts; add outputs to restore artifacts%s%s",
                         j->input_count, sep, suffix);
    }
    if (j->output_count > 0U) {
        return iscan_fmt("declares outputs (%zu) only; the cache key covers command, "
                         "environment, and upstream keys but no source inputs; add inputs "
                         "for correct invalidation%s%s",
                         j->output_count, sep, suffix);
    }
    if (j->scan_dep_count > 0U) {
        return iscan_fmt("declares scan_deps (%zu) so the cache key tracks a static "
                         "dependency graph, but no outputs are declared: hits replay "
                         "logs only%s%s",
                         j->scan_dep_count, sep, suffix);
    }
    return iscan_fmt("no cacheable inputs, outputs, or scan_deps declared; FastCi manifest "
                     "parser marks jobs without cacheable inputs/outputs as uncacheable%s%s",
                     sep, suffix);
}

/* Reason storage for generated jobs: we extend by keeping a small private map
 * via manifest_jobs index aligned dynamic array inside a scan context, then
 * materialize steps right after discovery. To keep the public struct clean,
 * generated jobs carry their reason in a local array in scan_ctx_t. */

typedef struct {
    const char *root;
    fci_init_report_t *r;
    const fci_str_list_t *files;
    bool have_cmake;
    bool have_meson;
    bool have_ninja;
    bool cargo_workspace;
    char **job_reasons;
    size_t   job_reason_count;
    size_t   job_reason_cap;
    /* Interned generated glob patterns (for example case-exact extension and
     * directory variants); freed at the end of the scan. */
    char  **gen_patterns;
    size_t  gen_pattern_count;
    size_t  gen_pattern_cap;
} iscan_ctx_t;

static void iscan_ctx_free_patterns(iscan_ctx_t *ctx) {
    if (ctx == NULL) return;
    for (size_t i = 0U; i < ctx->gen_pattern_count; ++i) {
        free(ctx->gen_patterns[i]);
    }
    free(ctx->gen_patterns);
    ctx->gen_patterns      = NULL;
    ctx->gen_pattern_count = 0U;
    ctx->gen_pattern_cap   = 0U;
}

static void iscan_ctx_cleanup(iscan_ctx_t *ctx) {
    if (ctx == NULL) return;
    for (size_t i = 0U; i < ctx->job_reason_count; ++i) {
        free(ctx->job_reasons[i]);
    }
    free(ctx->job_reasons);
    ctx->job_reasons      = NULL;
    ctx->job_reason_count = 0U;
    ctx->job_reason_cap   = 0U;
    iscan_ctx_free_patterns(ctx);
}

static const char *iscan_ctx_pattern(iscan_ctx_t *ctx, const char *pattern) {
    if (ctx == NULL || pattern == NULL) return NULL;
    for (size_t i = 0U; i < ctx->gen_pattern_count; ++i) {
        if (strcmp(ctx->gen_patterns[i], pattern) == 0) return ctx->gen_patterns[i];
    }
    if (ctx->gen_pattern_count == ctx->gen_pattern_cap) {
        size_t ncap = (ctx->gen_pattern_cap == 0U) ? 16U : (ctx->gen_pattern_cap * 2U);
        char **np = (char **)realloc(ctx->gen_patterns, ncap * sizeof(char *));
        if (np == NULL) return NULL;
        ctx->gen_patterns    = np;
        ctx->gen_pattern_cap = ncap;
    }
    char *dup = iscan_strdup(pattern);
    if (dup == NULL) return NULL;
    ctx->gen_patterns[ctx->gen_pattern_count++] = dup;
    return dup;
}

static bool iscan_job_has_input(const fci_init_job_t *j, const char *s) {
    for (size_t i = 0U; i < j->input_count; ++i) {
        if (j->inputs[i] != NULL && strcmp(j->inputs[i], s) == 0) return true;
    }
    return false;
}

static bool iscan_job_add_input_unique(fci_init_job_t *j, const char *s) {
    if (iscan_job_has_input(j, s)) return true;
    return iscan_job_add_input(j, s);
}

static bool iscan_span_eq_ci(const char *a, const char *b, size_t n) {
    for (size_t k = 0U; k < n; ++k) {
        unsigned char ca = (unsigned char)a[k];
        unsigned char cb = (unsigned char)b[k];
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb + ('a' - 'A'));
        if (ca != cb) return false;
    }
    return true;
}

static bool iscan_files_have_ext(const iscan_ctx_t *ctx, const char *ext) {
    if (ctx == NULL || ctx->files == NULL) return false;
    for (size_t i = 0U; i < ctx->files->count; ++i) {
        if (iscan_ends_with_ci(ctx->files->paths[i], ext)) return true;
    }
    return false;
}

static bool iscan_files_have_nested_name(const iscan_ctx_t *ctx, const char *name) {
    if (ctx == NULL || ctx->files == NULL || name == NULL) return false;
    size_t n = strlen(name);
    for (size_t i = 0U; i < ctx->files->count; ++i) {
        const char *path = ctx->files->paths[i];
        size_t len = strlen(path);
        if (len > n && (path[len - n - 1U] == '/' || path[len - n - 1U] == '\\') &&
            iscan_ends_with_ci(path, name)) {
            return true;
        }
    }
    return false;
}

/* True when any discovered file lives under a directory named `segment`
 * (for example a nested crate's `src/` or `tests/` tree). */
static bool iscan_files_have_dir_segment(const iscan_ctx_t *ctx, const char *segment) {
    if (ctx == NULL || ctx->files == NULL || segment == NULL || segment[0] == '\0') {
        return false;
    }
    size_t slen = strlen(segment);
    for (size_t i = 0U; i < ctx->files->count; ++i) {
        const char *p = ctx->files->paths[i];
        while (p != NULL && *p != '\0') {
            while (*p == '/' || *p == '\\') p++;
            const char *start = p;
            while (*p != '\0' && *p != '/' && *p != '\\') p++;
            size_t len = (size_t)(p - start);
            if (len == slen) {
                bool equal = true;
                for (size_t k = 0U; k < len; ++k) {
                    unsigned char a = (unsigned char)start[k];
                    unsigned char b = (unsigned char)segment[k];
                    if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + ('a' - 'A'));
                    if (b >= 'A' && b <= 'Z') b = (unsigned char)(b + ('a' - 'A'));
                    if (a != b) {
                        equal = false;
                        break;
                    }
                }
                if (equal && *p != '\0') return true;
            }
        }
    }
    return false;
}

static bool iscan_str_array_contains(const char *const *items, size_t count, const char *s) {
    for (size_t i = 0U; i < count; ++i) {
        if (items[i] != NULL && strcmp(items[i], s) == 0) return true;
    }
    return false;
}

static bool iscan_basename_is(const char *path, const char *name) {
    if (path == NULL || name == NULL) return false;
    const char *base = path;
    for (const char *p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    return iscan_ends_with_ci(base, name) && strlen(base) == strlen(name);
}

static bool iscan_input_list_add(const char **in, size_t *n_in, size_t cap,
                                 const char *s) {
    if (iscan_str_array_contains(in, *n_in, s)) return true;
    if (*n_in >= cap) return false;
    in[(*n_in)++] = s;
    return true;
}

static bool iscan_input_list_add_pattern(iscan_ctx_t *ctx, const char **in,
                                         size_t *n_in, size_t cap, const char *pattern) {
    const char *interned = iscan_ctx_pattern(ctx, pattern);
    if (interned == NULL) return false;
    return iscan_input_list_add(in, n_in, cap, interned);
}

/* Adds the canonical extension glob plus one glob for every distinct casing
 * of that extension actually present in the discovered files (for example
 * the uppercase `.C` variant when `main.C` exists). Generated manifests are
 * matched case-sensitively, so a lowercase-only glob would silently drop
 * `.C`/`.CPP` inputs on Linux/macOS. */
static bool iscan_add_ext_glob(iscan_ctx_t *ctx, const char **in, size_t *n_in,
                               size_t cap, bool *has_glob, const char *ext) {
    if (ctx == NULL || ext == NULL || ext[0] == '\0') return true;
    size_t elen = strlen(ext);
    if (elen > 24U) return true;
    char pat[48];
    int  pn = snprintf(pat, sizeof(pat), "**/*%s", ext);
    if (pn <= 0 || (size_t)pn >= sizeof(pat)) return true;
    if (!iscan_input_list_add_pattern(ctx, in, n_in, cap, pat)) return false;
    if (has_glob != NULL) *has_glob = true;
    if (ctx->files == NULL) return true;
    for (size_t i = 0U; i < ctx->files->count; ++i) {
        const char *path = ctx->files->paths[i];
        size_t len = strlen(path);
        if (len < elen) continue;
        const char *suf = path + len - elen;
        if (memcmp(suf, ext, elen) == 0) continue;
        if (!iscan_span_eq_ci(suf, ext, elen)) continue;
        if (memchr(suf, '*', elen) != NULL || memchr(suf, '?', elen) != NULL ||
            memchr(suf, '[', elen) != NULL) {
            continue;
        }
        pn = snprintf(pat, sizeof(pat), "**/*%.*s", (int)elen, suf);
        if (pn <= 0 || (size_t)pn >= sizeof(pat)) continue;
        if (!iscan_input_list_add_pattern(ctx, in, n_in, cap, pat)) return false;
    }
    return true;
}

/* Adds the canonical directory-segment glob plus variants for any casing of
 * that directory segment present among the discovered files. */
static bool iscan_add_dir_segment_glob(iscan_ctx_t *ctx, const char **in,
                                       size_t *n_in, size_t cap, bool *has_glob,
                                       const char *segment) {
    if (ctx == NULL || segment == NULL || segment[0] == '\0') return true;
    char pat[FCI_MAX_PATH + 8];
    int  pn = snprintf(pat, sizeof(pat), "**/%s/**", segment);
    if (pn <= 0 || (size_t)pn >= sizeof(pat)) return false;
    if (!iscan_input_list_add_pattern(ctx, in, n_in, cap, pat)) return false;
    if (has_glob != NULL) *has_glob = true;
    if (ctx->files == NULL) return true;
    size_t slen = strlen(segment);
    for (size_t i = 0U; i < ctx->files->count; ++i) {
        const char *p = ctx->files->paths[i];
        while (p != NULL && *p != '\0') {
            while (*p == '/' || *p == '\\') p++;
            const char *start = p;
            while (*p != '\0' && *p != '/' && *p != '\\') p++;
            size_t len = (size_t)(p - start);
            if (len != slen || memcmp(start, segment, len) == 0) continue;
            if (!iscan_span_eq_ci(start, segment, len)) continue;
            if (memchr(start, '*', len) != NULL || memchr(start, '?', len) != NULL ||
                memchr(start, '[', len) != NULL) {
                continue;
            }
            char vpat[FCI_MAX_PATH + 8];
            int  vn = snprintf(vpat, sizeof(vpat), "**/%.*s/**", (int)len, start);
            if (vn > 0 && (size_t)vn < sizeof(vpat)) {
                if (!iscan_input_list_add_pattern(ctx, in, n_in, cap, vpat)) return false;
            }
        }
    }
    return true;
}

static bool iscan_add_nested_name_glob(iscan_ctx_t *ctx, const char **in,
                                       size_t *n_in, size_t cap, bool *has_glob,
                                       const char *name) {
    if (ctx == NULL || name == NULL || name[0] == '\0') return true;
    char pat[FCI_MAX_PATH + 8];
    int  pn = snprintf(pat, sizeof(pat), "**/%s", name);
    if (pn <= 0 || (size_t)pn >= sizeof(pat)) return false;
    if (!iscan_input_list_add_pattern(ctx, in, n_in, cap, pat)) return false;
    if (has_glob != NULL) *has_glob = true;
    if (ctx->files == NULL) return true;
    size_t nlen = strlen(name);
    for (size_t i = 0U; i < ctx->files->count; ++i) {
        const char *path = ctx->files->paths[i];
        const char *base = path;
        for (const char *p = path; *p != '\0'; ++p) {
            if (*p == '/' || *p == '\\') base = p + 1;
        }
        if (strlen(base) != nlen || memcmp(base, name, nlen) == 0) continue;
        if (!iscan_span_eq_ci(base, name, nlen)) continue;
        if (memchr(base, '*', nlen) != NULL || memchr(base, '?', nlen) != NULL ||
            memchr(base, '[', nlen) != NULL) {
            continue;
        }
        char vpat[FCI_MAX_PATH + 8];
        int  vn = snprintf(vpat, sizeof(vpat), "**/%s", base);
        if (vn > 0 && (size_t)vn < sizeof(vpat)) {
            if (!iscan_input_list_add_pattern(ctx, in, n_in, cap, vpat)) return false;
        }
    }
    return true;
}

static bool iscan_add_c_cpp_inputs(iscan_ctx_t *ctx,
                                   const char **in, size_t *n_in, size_t cap,
                                   bool *has_glob) {
    static const char *const k_sources[] = {
        ".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx",
        ".asm", ".m", ".mm", ".cu", ".s"
    };
    for (size_t i = 0U; i < sizeof(k_sources) / sizeof(k_sources[0]); ++i) {
        if (!iscan_files_have_ext(ctx, k_sources[i])) continue;
        if (!iscan_add_ext_glob(ctx, in, n_in, cap, has_glob, k_sources[i])) return false;
    }
    return true;
}

static bool iscan_ctx_push_reason(iscan_ctx_t *ctx, const char *reason) {
    if (ctx->job_reason_count == ctx->job_reason_cap) {
        size_t ncap = (ctx->job_reason_cap == 0U) ? 16U : (ctx->job_reason_cap * 2U);
        char **nr = (char **)realloc(ctx->job_reasons, ncap * sizeof(char *));
        if (nr == NULL) return false;
        ctx->job_reasons = nr;
        ctx->job_reason_cap = ncap;
    }
    char *dup = iscan_strdup(reason != NULL ? reason : "");
    if (dup == NULL) return false;
    ctx->job_reasons[ctx->job_reason_count++] = dup;
    return true;
}

/* Add a suggested job and its matching reason. Empty inputs/outputs are used
 * for uncacheable jobs so the generated manifest agrees with the classification. */
static bool iscan_rel_path_prefix(const char *prefix, const char *path) {
    size_t n = strlen(prefix);
    if (n == 0U) return true;
    for (size_t i = 0U; i < n; ++i) {
        if (path[i] == '\0') return false;
        unsigned char a = (unsigned char)prefix[i];
        unsigned char b = (unsigned char)path[i];
        if (a == '\\') a = '/';
        if (b == '\\') b = '/';
        if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + ('a' - 'A'));
        if (b >= 'A' && b <= 'Z') b = (unsigned char)(b + ('a' - 'A'));
        if (a != b) return false;
    }
    return path[n] == '\0' || path[n] == '/' || path[n] == '\\';
}

static bool iscan_output_paths_overlap(const char *a, const char *b) {
    return iscan_rel_path_prefix(a, b) || iscan_rel_path_prefix(b, a);
}

static bool iscan_task_output_conflicts(const fci_init_report_t *r, const char *output) {
    for (size_t j = 0U; j < r->manifest_job_count; ++j) {
        const fci_init_job_t *job = &r->manifest_jobs[j];
        for (size_t o = 0U; o < job->output_count; ++o) {
            if (job->outputs[o] != NULL &&
                iscan_output_paths_overlap(output, job->outputs[o])) {
                return true;
            }
        }
    }
    return false;
}

static bool iscan_add_suggested_job(iscan_ctx_t *ctx,
                                    const char *id, const char *shell,
                                    const char *needs,
                                    const char *const *inputs, size_t n_in,
                                    const char *const *outputs, size_t n_out,
                                    const char *const *scan_deps, size_t n_scan,
                                    const char *lang,
                                    const char *const *search_dirs, size_t n_sd,
                                    const char *explicit_reason,
                                    const char *cache_note) {
    fci_init_report_t *r = ctx->r;
    fci_init_job_t *j = iscan_report_add_job(r, id, shell);
    if (j == NULL) return false;
    if (!iscan_job_set_needs(j, needs) || !iscan_job_set_lang(j, lang)) return false;
    for (size_t i = 0U; i < n_in; ++i) {
        if (!iscan_job_add_input(j, inputs[i])) return false;
    }
    for (size_t i = 0U; i < n_out; ++i) {
        /* Never emit overlapping outputs for unordered jobs: FastCi's
         * manifest parser rejects concurrent jobs whose output trees overlap
         * (for example Cargo target/release and Maven target in the same
         * workspace). Keep the earlier job's output and let this job fall
         * back to log-only caching instead of generating an invalid manifest. */
        if (iscan_task_output_conflicts(r, outputs[i])) continue;
        if (!iscan_job_add_output(j, outputs[i])) return false;
    }
    for (size_t i = 0U; i < n_scan; ++i) {
        if (!iscan_job_add_scan_dep(j, scan_deps[i])) return false;
    }
    for (size_t i = 0U; i < n_sd; ++i) {
        if (!iscan_job_add_search_dir(j, search_dirs[i])) return false;
    }
    bool cacheable = iscan_job_cacheable(j);
    char *reason = (explicit_reason != NULL)
                       ? iscan_strdup(explicit_reason)
                       : iscan_job_default_reason(j, cacheable ? cache_note : NULL);
    if (reason == NULL) return false;
    bool ok = iscan_ctx_push_reason(ctx, reason);
    free(reason);
    return ok;
}

/* ---- workspace statistics and existing FastCi stats ---- */

static void iscan_count_workspace(const char *root, const fci_str_list_t *files,
                                  fci_init_report_t *r) {
    uint64_t source_files = 0U;
    uint64_t source_bytes = 0U;
    uint64_t workspace_files = 0U;
    uint64_t workspace_bytes = 0U;

    for (size_t i = 0U; i < files->count; ++i) {
        const char *rel = files->paths[i];
        char full[FCI_MAX_PATH];
        if (fci_path_join(full, sizeof(full), root, rel) != FCI_OK) continue;
        fci_stat_t st;
        if (fci_stat(full, &st) != FCI_OK || !st.exists || st.is_dir) continue;
        workspace_files++;
        workspace_bytes = iscan_sat_add(workspace_bytes, st.size);
        if (iscan_source_ext(rel)) {
            source_files++;
            source_bytes = iscan_sat_add(source_bytes, st.size);
        }
    }
    r->source_files    = source_files;
    r->source_bytes    = source_bytes;
    r->workspace_files = workspace_files;
    r->workspace_bytes = workspace_bytes;
    r->build_files     = (uint64_t)r->files.count;
}

static uint64_t iscan_ns_to_ms_round(uint64_t ns) {
    uint64_t ms = ns / 1000000ULL;
    if (ns % 1000000ULL >= 500000ULL) ms++;
    return ms;
}

static bool iscan_path_absolute(const char *p) {
    if (p == NULL || p[0] == '\0') return false;
    if (p[0] == '/' || p[0] == '\\') return true;
#if defined(FCI_OS_WINDOWS)
    if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) &&
        p[1] == ':') {
        return true;
    }
#endif
    return false;
}

static void iscan_read_existing_stats(const char *root, const char *manifest_cache_dir,
                                      fci_init_report_t *r) {
    const char *cdir_rel = (manifest_cache_dir != NULL && manifest_cache_dir[0] != '\0')
                               ? manifest_cache_dir
                               : ".fastci/cache";
    char cdir[FCI_MAX_PATH];
    if (iscan_path_absolute(cdir_rel)) {
        if (strlen(cdir_rel) >= sizeof(cdir)) return;
        (void)snprintf(cdir, sizeof(cdir), "%s", cdir_rel);
    } else if (fci_path_join(cdir, sizeof(cdir), root, cdir_rel) != FCI_OK) {
        return;
    }
    fci_ccache_summary_t summary;
    memset(&summary, 0, sizeof(summary));
    fci_err_t err;
    fci_err_clear(&err);
    if (fci_ccache_summary(cdir, &summary, &err) != FCI_OK) return;
    if (summary.calls == 0U) return;
    r->existing_stats_available    = true;
    r->stats_calls                 = summary.calls;
    r->stats_hits                  = summary.hits + summary.remote_hits;
    r->stats_misses                = summary.misses;
    r->stats_uncacheable           = summary.uncacheable;
    r->stats_miss_compile_ms       = iscan_ns_to_ms_round(summary.miss_exec_ns);
    r->stats_uncacheable_compile_ms = iscan_ns_to_ms_round(summary.direct_exec_ns);
}

/* ---- deterministic impact estimate ---- */

typedef enum {
    ISCAN_STEP_BUILD = 0,
    ISCAN_STEP_TEST,
    ISCAN_STEP_OTHER
} iscan_step_class_t;

static iscan_step_class_t iscan_classify_step(const char *id, const char *command) {
    char *low_id  = iscan_lower(id != NULL ? id : "");
    char *low_cmd = iscan_lower(command != NULL ? command : "");
    iscan_step_class_t cls = ISCAN_STEP_OTHER;
    if (low_id == NULL || low_cmd == NULL) {
        free(low_id);
        free(low_cmd);
        return ISCAN_STEP_OTHER;
    }
    if (strstr(low_id, "test") != NULL || strstr(low_id, "check") != NULL ||
        strstr(low_id, "lint") != NULL || strstr(low_cmd, "pytest") != NULL ||
        strstr(low_cmd, "ctest") != NULL || strstr(low_cmd, "cargo test") != NULL ||
        strstr(low_cmd, "go test") != NULL || strstr(low_cmd, "npm test") != NULL) {
        cls = ISCAN_STEP_TEST;
    } else if (strstr(low_id, "build") != NULL || strstr(low_id, "compile") != NULL ||
               strstr(low_id, "make") != NULL || strstr(low_cmd, "cmake") != NULL ||
               strstr(low_cmd, "ninja") != NULL || strstr(low_cmd, "meson") != NULL ||
               strstr(low_cmd, "cargo ") != NULL || strstr(low_cmd, "go build") != NULL ||
               strstr(low_cmd, "zig build") != NULL || strstr(low_cmd, "gradle") != NULL ||
               strstr(low_cmd, "mvn ") != NULL || strstr(low_cmd, "dotnet build") != NULL ||
               strstr(low_cmd, "swift build") != NULL || strstr(low_cmd, "xcodebuild") != NULL ||
               strstr(low_cmd, "esbuild") != NULL || strstr(low_cmd, "tsc") != NULL) {
        cls = ISCAN_STEP_BUILD;
    }
    free(low_id);
    free(low_cmd);
    return cls;
}

static uint64_t iscan_size_factor(const fci_init_report_t *r) {
    uint64_t factor = 1U;
    if (r->source_files > 1000U || r->source_bytes > 32ULL * 1024ULL * 1024ULL) {
        factor = 16U;
    } else if (r->source_files > 200U || r->source_bytes > 4ULL * 1024ULL * 1024ULL) {
        factor = 8U;
    } else if (r->source_files > 50U || r->source_bytes > 512ULL * 1024ULL) {
        factor = 4U;
    } else if (r->source_files > 10U || r->source_bytes > 64ULL * 1024ULL) {
        factor = 2U;
    }
    if (r->build_files >= 4U && factor < 16U) {
        factor *= 2U;
        if (factor > 16U) factor = 16U;
    }
    return factor;
}

static uint64_t iscan_round_up_100(uint64_t ms) {
    if (ms == 0U) return 0U;
    uint64_t rounded = ((ms + 99U) / 100U) * 100U;
    if (rounded == 0U) rounded = 100U;
    return rounded;
}

static bool iscan_compute_estimate(fci_init_report_t *r) {
    uint64_t size_factor = iscan_size_factor(r);
    uint64_t raw_low = 0U;
    uint64_t raw_high = 0U;

    for (size_t i = 0U; i < r->step_count; ++i) {
        const fci_init_step_t *st = &r->steps[i];
        if (!st->cacheable) continue;
        iscan_step_class_t cls = iscan_classify_step(st->id, st->command);
        uint64_t base_low = 100U;
        uint64_t base_high = 400U;
        if (cls == ISCAN_STEP_BUILD) {
            base_low = 300U;
            base_high = 1200U;
        } else if (cls == ISCAN_STEP_TEST) {
            base_low = 150U;
            base_high = 700U;
        }
        raw_low  = iscan_sat_add(raw_low, base_low * size_factor);
        raw_high = iscan_sat_add(raw_high, base_high * size_factor);
    }

    bool stats_calibrated = false;
    uint64_t avg_miss_ms = 0U;
    if (r->existing_stats_available && r->stats_misses > 0U &&
        r->stats_miss_compile_ms > 0U) {
        avg_miss_ms = (r->stats_miss_compile_ms + r->stats_misses - 1U) / r->stats_misses;
        if (avg_miss_ms == 0U) avg_miss_ms = 1U;
        stats_calibrated = true;
        if (r->cacheable_steps > 0U) {
            uint64_t csteps = (uint64_t)r->cacheable_steps;
            uint64_t cal_low  = 0U;
            uint64_t cal_high = 0U;
            if (csteps > UINT64_MAX / avg_miss_ms) {
                cal_low = UINT64_MAX;
                cal_high = UINT64_MAX;
            } else {
                cal_high = avg_miss_ms * csteps;
                cal_low  = cal_high / 4U;
            }
            /* Blend with the size heuristic so a single compiler timing sample
             * does not ignore multi-step projects, and multi-step builds keep a
             * sensible range. */
            if (cal_low < raw_low / 2U) cal_low = raw_low / 2U;
            if (cal_high < raw_high / 2U) cal_high = raw_high / 2U;
            raw_low  = cal_low;
            raw_high = cal_high;
        }
    }

    if (r->cacheable_steps == 0U) {
        r->saved_ms_low  = 0U;
        r->saved_ms_high = 0U;
    } else {
        uint64_t low  = iscan_round_up_100(raw_low);
        uint64_t high = iscan_round_up_100(raw_high);
        if (low < 100U) low = 100U;
        if (high <= low) high = low + 100U;
        r->saved_ms_low  = low;
        r->saved_ms_high = high;
    }

    const char *confidence = "low";
    if (r->cacheable_steps > 0U && r->existing_stats_available &&
        r->stats_misses >= 5U) {
        confidence = "medium";
    } else if (r->cacheable_steps > 0U && !r->existing_stats_available &&
               r->source_files >= 200U && r->source_bytes >= 4ULL * 1024ULL * 1024ULL) {
        confidence = "medium";
    }
    free(r->confidence);
    r->confidence = iscan_strdup(confidence);
    if (r->confidence == NULL) return false;

    char *basis = NULL;
    if (r->cacheable_steps == 0U) {
        basis = iscan_fmt("heuristic v1: no cacheable steps detected (source_files=%llu, "
                          "source_bytes=%llu, build_files=%llu); per-run savings estimated "
                          "as zero; heuristic only, not a benchmark",
                          (unsigned long long)r->source_files,
                          (unsigned long long)r->source_bytes,
                          (unsigned long long)r->build_files);
    } else if (stats_calibrated) {
        basis = iscan_fmt("heuristic v1: calibrated from existing FastCi stats "
                          "(calls=%llu, hits=%llu, misses=%llu, avg_miss_compile_ms=%llu) "
                          "for %zu cacheable step(s), %llu source file(s), %llu source "
                          "byte(s), %llu detected build file(s); rounded to 0.1 s; "
                          "heuristic only, not a benchmark",
                          (unsigned long long)r->stats_calls,
                          (unsigned long long)r->stats_hits,
                          (unsigned long long)r->stats_misses,
                          (unsigned long long)avg_miss_ms,
                          r->cacheable_steps,
                          (unsigned long long)r->source_files,
                          (unsigned long long)r->source_bytes,
                          (unsigned long long)r->build_files);
    } else if (r->existing_stats_available) {
        basis = iscan_fmt("heuristic v1: existing FastCi stats recorded calls=%llu, "
                          "hits=%llu, uncacheable=%llu but no miss timing; using "
                          "project-size heuristic for %zu cacheable step(s), %llu source "
                          "file(s), %llu source byte(s), %llu detected build file(s) "
                          "(size factor x%llu); rounded to 0.1 s; heuristic only, not a "
                          "benchmark",
                          (unsigned long long)r->stats_calls,
                          (unsigned long long)r->stats_hits,
                          (unsigned long long)r->stats_uncacheable,
                          r->cacheable_steps,
                          (unsigned long long)r->source_files,
                          (unsigned long long)r->source_bytes,
                          (unsigned long long)r->build_files,
                          (unsigned long long)size_factor);
    } else {
        basis = iscan_fmt("heuristic v1: project-size heuristic for %zu cacheable "
                          "step(s), %llu source file(s), %llu source byte(s), %llu "
                          "detected build file(s) (size factor x%llu); rounded to 0.1 s; "
                          "heuristic only, not a benchmark",
                          r->cacheable_steps,
                          (unsigned long long)r->source_files,
                          (unsigned long long)r->source_bytes,
                          (unsigned long long)r->build_files,
                          (unsigned long long)size_factor);
    }
    if (basis == NULL) return false;
    free(r->basis);
    r->basis = basis;
    return true;
}

/* ---- generated suggestions: package.json script classification ---- */

static bool iscan_script_tool_known(const char *low_cmd) {
    static const char *const k_tools[] = {
        "tsc", "esbuild", "webpack", "rollup", "vite", "vitest", "jest", "mocha",
        "ava", "tap", "eslint", "prettier", "stylelint", "babel", "swc", "parcel",
        "turbo", "nx", "ng", "vue-cli-service", "react-scripts",
        "gcc", "g++", "cc", "c++", "clang", "clang++", "cl", "clang-cl", "rustc",
        "cargo", "go", "zig", "swiftc", "swift", "dotnet", "mvn", "gradle",
        "cmake", "ninja", "make", "pytest"
    };
    if (low_cmd == NULL) return false;
    const char *p = low_cmd;
    for (;;) {
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0') return false;
        const char *tok = p;
        while (*p != '\0' && *p != ' ' && *p != '\t') p++;
        size_t len = (size_t)(p - tok);
        /* Environment assignments and runner flags are not the tool name. */
        if (tok[0] == '-') continue;
        bool has_eq = false;
        for (size_t i = 0U; i < len; ++i) {
            if (tok[i] == '=') {
                has_eq = true;
                break;
            }
        }
        if (has_eq) continue;
        if ((len == 3U && memcmp(tok, "npx", 3U) == 0) ||
            (len == 3U && memcmp(tok, "env", 3U) == 0) ||
            (len == 9U && memcmp(tok, "cross-env", 9U) == 0)) {
            continue;
        }
        /* Strip path and .exe suffix for the command basename. */
        size_t start = 0U;
        for (size_t i = 0U; i < len; ++i) {
            if (tok[i] == '/' || tok[i] == '\\') start = i + 1U;
        }
        if (len - start > 4U && memcmp(tok + len - 4U, ".exe", 4U) == 0) {
            len -= 4U;
        }
        size_t blen = len - start;
        for (size_t i = 0U; i < sizeof(k_tools) / sizeof(k_tools[0]); ++i) {
            if (strlen(k_tools[i]) == blen &&
                memcmp(tok + start, k_tools[i], blen) == 0) {
                return true;
            }
        }
        return false;
    }
}

/* Returns true when `word` occurs in `hay` bounded by non-word characters. */
static bool iscan_has_word(const char *hay, const char *word) {
    if (hay == NULL || word == NULL || word[0] == '\0') return false;
    size_t wl = strlen(word);
    const char *p = hay;
    while ((p = strstr(p, word)) != NULL) {
        bool left_ok  = (p == hay) || !(isalnum((unsigned char)p[-1]) || p[-1] == '_');
        bool right_ok = (p[wl] == '\0') ||
                        !(isalnum((unsigned char)p[wl]) || p[wl] == '_');
        if (left_ok && right_ok) return true;
        p += wl;
    }
    return false;
}

/* Returns NULL when the script is considered cacheable, else a reason string. */
static char *iscan_classify_npm_script(const char *name, const char *cmd,
                                       size_t cmd_len) {
    char *cmd_z = (cmd != NULL) ? iscan_strndup(cmd, cmd_len) : iscan_strdup("");
    char *low_cmd = iscan_lower(cmd_z != NULL ? cmd_z : "");
    char *low_name = iscan_lower(name != NULL ? name : "");
    if (low_cmd == NULL || low_name == NULL) {
        free(cmd_z);
        free(low_cmd);
        free(low_name);
        return iscan_strdup("out of memory classifying package script");
    }
    /* Trim check for empty command. */
    const char *p = cmd_z != NULL ? cmd_z : "";
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p == '\0') {
        free(cmd_z);
        free(low_cmd);
        free(low_name);
        return iscan_fmt("package.json script '%s' is empty; nothing to cache", name);
    }
    free(cmd_z);

    static const char *const k_long_running_names[] = {
        "start", "dev", "serve", "watch", "preview", "storybook", "nodemon"
    };
    for (size_t i = 0U; i < sizeof(k_long_running_names) / sizeof(k_long_running_names[0]); ++i) {
        if (strcmp(low_name, k_long_running_names[i]) == 0) {
            char *msg = iscan_fmt("package.json script '%s' starts a long-running "
                                  "dev/watch/server process; it has no bounded output to cache",
                                  name);
            free(low_cmd);
            free(low_name);
            return msg;
        }
    }

    static const char *const k_network[] = {
        "npm install", "npm ci", "npm i ", "npm publish", "yarn install", "yarn add",
        "yarn publish", "pnpm install", "pnpm add", "pnpm publish", "pip install",
        "pip3 install", "poetry install", "curl ", "curl\t", "wget ", "git clone",
        "go get", "cargo install", "apt-get", "apt ", "brew install", "docker pull",
        "docker push", "twine upload", "mvn deploy", "gradle publish", "scp ", "rsync "
    };
    for (size_t i = 0U; i < sizeof(k_network) / sizeof(k_network[0]); ++i) {
        if (strstr(low_cmd, k_network[i]) != NULL) {
            char *msg = iscan_fmt("package.json script '%s' invokes package-manager/"
                                  "network/publish command pattern '%s'; external mutable "
                                  "state and side effects are not safely cacheable",
                                  name, k_network[i]);
            free(low_cmd);
            free(low_name);
            return msg;
        }
    }

    static const char *const k_nondeterministic[] = {
        "$random", "%random%", "$(date", "`date", "date +", "openssl rand",
        "uuidgen", "/dev/urandom"
    };
    for (size_t i = 0U; i < sizeof(k_nondeterministic) / sizeof(k_nondeterministic[0]); ++i) {
        if (strstr(low_cmd, k_nondeterministic[i]) != NULL) {
            char *msg = iscan_fmt("package.json script '%s' contains non-deterministic "
                                  "pattern '%s' (time/random); output changes across runs",
                                  name, k_nondeterministic[i]);
            free(low_cmd);
            free(low_name);
            return msg;
        }
    }

    if ((iscan_has_word(low_cmd, "vite") && strstr(low_cmd, "vite build") == NULL) ||
        strstr(low_cmd, "webpack serve") != NULL || strstr(low_cmd, "next dev") != NULL ||
        strstr(low_cmd, "ng serve") != NULL) {
        char *msg = iscan_fmt("package.json script '%s' launches a development server; "
                              "it has no bounded cacheable output", name);
        free(low_cmd);
        free(low_name);
        return msg;
    }

    if (!iscan_script_tool_known(low_cmd)) {
        const char *q = low_cmd;
        while (*q == ' ' || *q == '\t') q++;
        size_t tlen = 0U;
        while (q[tlen] != '\0' && q[tlen] != ' ' && q[tlen] != '\t' &&
               tlen + 1U < 64U) {
            tlen++;
        }
        char tok[64];
        memcpy(tok, q, tlen);
        tok[tlen] = '\0';
        char *msg = iscan_fmt("package.json script '%s' invokes opaque command/tool '%s'; "
                              "FastCi cannot verify deterministic inputs or outputs for "
                              "arbitrary script steps (declare an explicit manifest job "
                              "with inputs/outputs if it is deterministic)",
                              name, tok[0] != '\0' ? tok : "(empty)");
        free(low_cmd);
        free(low_name);
        return msg;
    }

    free(low_cmd);
    free(low_name);
    return NULL;
}

static bool iscan_script_name_safe(const char *name) {
    if (name == NULL || name[0] == '\0') return false;
    for (const unsigned char *p = (const unsigned char *)name; *p != '\0'; ++p) {
        unsigned char c = *p;
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == ':' || c == '@' || c == '/') {
            continue;
        }
        return false;
    }
    return true;
}

static char *iscan_script_job_id(const fci_init_report_t *r, const char *name) {
    char base[160];
    if (strcmp(name, "build") == 0) {
        (void)snprintf(base, sizeof(base), "js-build");
    } else if (strcmp(name, "test") == 0) {
        (void)snprintf(base, sizeof(base), "js-test");
    } else {
        size_t pos = 0U;
        (void)snprintf(base, sizeof(base), "js-");
        pos = 3U;
        for (size_t i = 0U; name[i] != '\0' && pos + 1U < sizeof(base); ++i) {
            unsigned char c = (unsigned char)name[i];
            if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == ':' || c == '@') {
                base[pos++] = (char)c;
            } else {
                base[pos++] = '-';
            }
        }
        base[pos] = '\0';
    }
    char cand[192];
    (void)snprintf(cand, sizeof(cand), "%s", base);
    unsigned suffix = 2U;
    for (;;) {
        bool taken = false;
        for (size_t i = 0U; i < r->manifest_job_count; ++i) {
            if (r->manifest_jobs[i].id != NULL &&
                strcmp(r->manifest_jobs[i].id, cand) == 0) {
                taken = true;
                break;
            }
        }
        if (!taken) break;
        (void)snprintf(cand, sizeof(cand), "%s-%u", base, suffix++);
    }
    return iscan_strdup(cand);
}

static bool iscan_add_package_inputs(iscan_ctx_t *ctx, fci_init_job_t *j) {
    if (!iscan_job_add_input_unique(j, "package.json")) return false;
    static const char *const k_locks[] = {
        "package-lock.json", "yarn.lock", "pnpm-lock.yaml", "bun.lockb"
    };
    for (size_t i = 0U; i < sizeof(k_locks) / sizeof(k_locks[0]); ++i) {
        if (iscan_file_exists_in(ctx->root, k_locks[i])) {
            if (!iscan_job_add_input_unique(j, k_locks[i])) return false;
        }
    }
    if (iscan_file_exists_in(ctx->root, "tsconfig.json")) {
        if (!iscan_job_add_input_unique(j, "tsconfig.json")) return false;
    }
    static const char *const k_exts[] = {
        ".ts", ".tsx", ".js", ".jsx", ".mjs", ".cjs", ".vue", ".svelte", ".css",
        ".scss", ".less", ".html", ".json", ".yaml", ".yml", ".toml", ".txt",
        ".md", ".mdx", ".xml", ".graphql", ".gql", ".svg", ".png", ".jpg",
        ".jpeg", ".gif", ".webp", ".ico", ".woff", ".woff2", ".ttf", ".otf",
        ".wasm"
    };
    bool        has_glob = false;
    const char *pats[96];
    size_t      n_pats = 0U;
    for (size_t i = 0U; i < sizeof(k_exts) / sizeof(k_exts[0]); ++i) {
        if (!iscan_files_have_ext(ctx, k_exts[i])) continue;
        if (!iscan_add_ext_glob(ctx, pats, &n_pats,
                                sizeof(pats) / sizeof(pats[0]), &has_glob, k_exts[i])) {
            return false;
        }
    }
    /* Keep non-code assets under source/static trees in the key too: build
     * scripts bundle JSON data, images, fonts and public/static files that
     * would otherwise change the output of a cached log-only step. */
    static const char *const k_asset_dirs[] = {"src", "public", "static", "assets"};
    for (size_t i = 0U; i < sizeof(k_asset_dirs) / sizeof(k_asset_dirs[0]); ++i) {
        if (!iscan_files_have_dir_segment(ctx, k_asset_dirs[i])) continue;
        if (!iscan_add_dir_segment_glob(ctx, pats, &n_pats,
                                        sizeof(pats) / sizeof(pats[0]), &has_glob,
                                        k_asset_dirs[i])) {
            return false;
        }
    }
    for (size_t i = 0U; i < n_pats; ++i) {
        if (!iscan_job_add_input_unique(j, pats[i])) return false;
    }
    if (has_glob) {
        static const char *const k_excludes[] = {
            "!**/node_modules/**", "!**/dist/**", "!**/build/**",
            "!**/.next/**", "!**/coverage/**"
        };
        for (size_t i = 0U; i < sizeof(k_excludes) / sizeof(k_excludes[0]); ++i) {
            if (!iscan_job_add_input_unique(j, k_excludes[i])) return false;
        }
    }
    if (iscan_dir_in(ctx->root, "src")) {
        if (!iscan_job_add_search_dir(j, "src")) return false;
    }
    return true;
}

static bool iscan_detect_package_scripts(iscan_ctx_t *ctx) {
    if (!iscan_root_file(ctx->files, "package.json")) return true;
    fci_init_report_t *r = ctx->r;
    if (!iscan_add_ecosystem(r, "js") || !iscan_add_file(r, "package.json")) return false;
    char *text = iscan_read_text(ctx->root, "package.json", 2U * 1024U * 1024U);
    bool   parsed = false;
    bool   added_script = false;
    bool   have_test_job = false;
    bool   have_build_job = false;
    size_t test_job_idx = 0U;
    size_t build_job_idx = 0U;
    JsonArena *ja = NULL;
    JsonValue *root = NULL;
    JsonValue *scripts = NULL;
    if (text != NULL) {
        ja = json_arena_create(NULL, 32U * 1024U);
        if (ja != NULL) {
            JsonError jerr = JSON_OK;
            root = json_parse(ja, text, strlen(text), &jerr);
            if (root != NULL && json_is_object(root) &&
                json_obj_get(root, "scripts", &scripts) == JSON_OK &&
                scripts != NULL && json_is_object(scripts)) {
                uint32_t nscript = 0U;
                if (json_get_obj_len(scripts, &nscript) == JSON_OK && nscript > 0U) {
                    parsed = true;
                    for (uint32_t si = 0U; si < nscript; ++si) {
                        const char *key = NULL;
                        uint32_t klen = 0U;
                        JsonValue *v = NULL;
                        if (json_obj_iter(scripts, si, &key, &klen, &v) != JSON_OK ||
                            key == NULL || v == NULL || !json_is_string(v)) {
                            continue;
                        }
                        char *name = iscan_strndup(key, (size_t)klen);
                        const char *cmd = NULL;
                        uint32_t clen = 0U;
                        (void)json_get_string(v, &cmd, &clen);
                        if (name == NULL || cmd == NULL) {
                            free(name);
                            continue;
                        }
                        if (!iscan_script_name_safe(name)) {
                            /* Never emit a shell command sourced from an unsafe
                             * package.json script key. */
                            free(name);
                            continue;
                        }
                        char *command = (strcmp(name, "test") == 0)
                                            ? iscan_fmt("npm test")
                                            : iscan_fmt("npm run %s", name);
                        char *id = iscan_script_job_id(r, name);
                        if (command == NULL || id == NULL) {
                            free(name);
                            free(command);
                            free(id);
                            if (ja != NULL) json_arena_destroy(ja);
                            free(text);
                            return false;
                        }
                        char *uncache_reason = iscan_classify_npm_script(name, cmd, (size_t)clen);
                        fci_init_job_t *j = iscan_report_add_job(r, id, command);
                        if (j == NULL) {
                            free(name);
                            free(command);
                            free(id);
                            free(uncache_reason);
                            if (ja != NULL) json_arena_destroy(ja);
                            free(text);
                            return false;
                        }
                        added_script = true;
                        if (strcmp(name, "test") == 0 && !have_test_job) {
                            have_test_job = true;
                            test_job_idx = r->manifest_job_count - 1U;
                        } else if (strcmp(name, "build") == 0 && !have_build_job) {
                            have_build_job = true;
                            build_job_idx = r->manifest_job_count - 1U;
                        }
                        if (!iscan_job_set_lang(j, "js")) {
                            free(name);
                            free(command);
                            free(id);
                            free(uncache_reason);
                            if (ja != NULL) json_arena_destroy(ja);
                            free(text);
                            return false;
                        }
                        char *reason = NULL;
                        bool cacheable = false;
                        if (uncache_reason == NULL) {
                            /* Deterministic build/test/lint script: declare inputs so
                             * pipeline caching is meaningful; no outputs are known. */
                            if (!iscan_add_package_inputs(ctx, j)) {
                                free(name);
                                free(command);
                                free(id);
                                if (ja != NULL) json_arena_destroy(ja);
                                free(text);
                                return false;
                            }
                            cacheable = iscan_job_cacheable(j);
                            char note[256];
                            (void)snprintf(note, sizeof(note),
                                           "package.json script '%s' is treated as opaque "
                                           "to FastCi's compiler-level cache; pipeline caching "
                                           "relies on declared inputs only",
                                           name);
                            reason = iscan_job_default_reason(j, note);
                        } else {
                            reason = iscan_fmt("%s (generated step declares no inputs/outputs "
                                               "so FastCi marks it uncacheable)",
                                               uncache_reason);
                        }
                        free(uncache_reason);
                        free(name);
                        free(command);
                        free(id);
                        if (reason == NULL || !iscan_ctx_push_reason(ctx, reason)) {
                            free(reason);
                            if (ja != NULL) json_arena_destroy(ja);
                            free(text);
                            return false;
                        }
                        free(reason);
                        (void)cacheable;
                    }
                }
            }
        }
    }
    if (ja != NULL) json_arena_destroy(ja);
    free(text);

    /* Legacy init chained js-test after js-build whenever a build script
     * exists, independent of the key order in package.json. */
    if (have_test_job && have_build_job &&
        test_job_idx < r->manifest_job_count &&
        build_job_idx < r->manifest_job_count) {
        fci_init_job_t *tj = &r->manifest_jobs[test_job_idx];
        fci_init_job_t *bj = &r->manifest_jobs[build_job_idx];
        if (tj->needs == NULL && bj->id != NULL) {
            if (!iscan_job_set_needs(tj, bj->id)) {
                return false;
            }
        }
    }

    if (!parsed || !added_script) {
        /* Backward-compatible fallback: legacy js-build/js-test pair. */
        const char *fallback_reason =
            "package.json has no parsable scripts object; generated default npm step "
            "declares no outputs (hits replay logs only); add scripts/outputs to enable "
            "artifact caching";
        const char *test_reason =
            "package.json has no parsable scripts object; default npm test step declares "
            "no inputs/outputs so FastCi marks it uncacheable; add inputs/outputs or a "
            "scripts entry to enable caching";
        if (!iscan_add_suggested_job(ctx, "js-build", "npm run build", NULL,
                                     NULL, 0U, NULL, 0U, NULL, 0U, "js", NULL, 0U,
                                     fallback_reason, NULL)) {
            return false;
        }
        if (!iscan_add_package_inputs(
                ctx, &ctx->r->manifest_jobs[ctx->r->manifest_job_count - 1U])) {
            return false;
        }
        if (!iscan_add_suggested_job(ctx, "js-test", "npm test", "js-build",
                                     NULL, 0U, NULL, 0U, NULL, 0U, NULL, NULL, 0U,
                                     test_reason, NULL)) {
            return false;
        }
    }
    return true;
}

/* ---- generated suggestions: project/build systems ---- */

static bool iscan_add_build_test_pair(iscan_ctx_t *ctx,
                                      const char *build_id, const char *build_cmd,
                                      const char *test_id, const char *test_cmd,
                                      const char *const *in, size_t n_in,
                                      const char *const *out, size_t n_out,
                                      const char *lang,
                                      const char *const *sd, size_t n_sd,
                                      const char *build_note, const char *test_reason) {
    if (!iscan_add_suggested_job(ctx, build_id, build_cmd, NULL,
                                 in, n_in, out, n_out, NULL, 0U, lang, sd, n_sd,
                                 NULL, build_note)) {
        return false;
    }
    if (!iscan_add_suggested_job(ctx, test_id, test_cmd, build_id,
                                 NULL, 0U, NULL, 0U, NULL, 0U, NULL, NULL, 0U,
                                 test_reason, NULL)) {
        return false;
    }
    return true;
}

static bool iscan_tool_in_path(const char *tool) {
    if (tool == NULL || tool[0] == '\0') return false;
    const char *path = fci_getenv("PATH");
    if (path == NULL || path[0] == '\0') return false;
#if defined(FCI_OS_WINDOWS)
    const char sep = ';';
#else
    const char sep = ':';
#endif
    const char *p = path;
    for (;;) {
        const char *q = strchr(p, sep);
        size_t      l = (q != NULL) ? (size_t)(q - p) : strlen(p);
        while (l > 0U && (p[0] == ' ' || p[0] == '\t')) {
            p++;
            l--;
        }
        while (l > 0U && (p[l - 1U] == ' ' || p[l - 1U] == '\t')) l--;
        if (l > 0U && l < FCI_MAX_PATH - 8U) {
            char dir[FCI_MAX_PATH];
            memcpy(dir, p, l);
            dir[l] = '\0';
            char cand[FCI_MAX_PATH];
#if defined(FCI_OS_WINDOWS)
            int n = snprintf(cand, sizeof(cand), "%s\\%s.exe", dir, tool);
#else
            int n = snprintf(cand, sizeof(cand), "%s/%s", dir, tool);
#endif
            if (n > 0 && (size_t)n < sizeof(cand) && fci_is_regular_file(cand)) {
                return true;
            }
        }
        if (q == NULL) break;
        p = q + 1;
    }
    return false;
}

/* Prefer Ninja when it and a compiler driver are on PATH: CMake's compiler
 * launcher variables are only honored by Makefile/Ninja generators (not
 * Visual Studio), so this is what makes the Windows hybrid path effective. */
static bool iscan_cmake_ninja_available(void) {
    if (!iscan_tool_in_path("ninja")) return false;
#if defined(FCI_OS_WINDOWS)
    return iscan_tool_in_path("cl") || iscan_tool_in_path("clang") ||
           iscan_tool_in_path("gcc");
#else
    return iscan_tool_in_path("cc") || iscan_tool_in_path("gcc") ||
           iscan_tool_in_path("clang");
#endif
}

static bool iscan_detect_cmake(iscan_ctx_t *ctx) {
    if (!iscan_root_file(ctx->files, "CMakeLists.txt")) return true;
    ctx->have_cmake = true;
    fci_init_report_t *r = ctx->r;
    if (!iscan_add_ecosystem(r, "cmake") || !iscan_add_file(r, "CMakeLists.txt")) return false;
    const char *in[64];
    size_t n_in = 0U;
    size_t in_cap = sizeof(in) / sizeof(in[0]);
    const char *sd[2];
    size_t n_sd = 0U;
    const char *out[] = {"build"};
    bool nested_cmake = iscan_files_have_nested_name(ctx, "CMakeLists.txt");
    bool has_glob = false;
    if (nested_cmake) {
        if (!iscan_add_nested_name_glob(ctx, in, &n_in, in_cap, &has_glob,
                                        "CMakeLists.txt")) {
            return false;
        }
    } else {
        in[n_in++] = "CMakeLists.txt";
    }
    if (iscan_dir_in(ctx->root, "cmake")) {
        in[n_in++] = "cmake";
    }
    if (iscan_dir_in(ctx->root, "include")) {
        in[n_in++] = "include";
        sd[n_sd++] = "include";
    }
    if (iscan_dir_in(ctx->root, "src")) {
        in[n_in++] = "src";
        sd[n_sd++] = "src";
    }
    if (iscan_files_have_ext(ctx, ".cmake")) {
        if (!iscan_add_ext_glob(ctx, in, &n_in, in_cap, &has_glob, ".cmake")) return false;
    }
    if (!iscan_add_c_cpp_inputs(ctx, in, &n_in, in_cap, &has_glob)) return false;
    if (has_glob && !iscan_input_list_add(in, &n_in, in_cap, "!**/build/**")) {
        return false;
    }
    char cmake_cmd[512];
    int  cmn = snprintf(
        cmake_cmd, sizeof(cmake_cmd),
        "cmake -B build%s -DCMAKE_BUILD_TYPE=Release "
        "-DCMAKE_C_COMPILER_LAUNCHER=fastci -DCMAKE_CXX_COMPILER_LAUNCHER=fastci "
        "-DCMAKE_C_LINKER_LAUNCHER=fastci -DCMAKE_CXX_LINKER_LAUNCHER=fastci "
        "&& cmake --build build --parallel",
        iscan_cmake_ninja_available() ? " -G Ninja" : "");
    if (cmn <= 0 || (size_t)cmn >= sizeof(cmake_cmd)) {
        return false;
    }
    return iscan_add_build_test_pair(
        ctx, "c-build", cmake_cmd,
        "c-test", "ctest --test-dir build --output-on-failure --parallel",
        in, n_in, out, 1U, "c", sd, n_sd,
        "CMake project detected; CMakeLists files, cmake modules and C/C++ source "
        "globs are hashed (build directories excluded); hybrid DAG + compiler cache "
        "restores the whole build on clean hits and uses fastci compiler/linker launchers "
        "for per-TU caching on incremental edits",
        "no inputs, outputs, or scan_deps declared for the test step; FastCi manifest "
        "parser marks it uncacheable, so ctest reruns every build");
}

static bool iscan_makefile_target(const char *text, const char *target) {
    if (text == NULL || target == NULL) return false;
    const char *p = text;
    while (*p != '\0') {
        const char *eol = strchr(p, '\n');
        const char *end = (eol != NULL) ? eol : p + strlen(p);
        /* Only top-level, non-recipe lines. */
        if (*p != '\t' && *p != ' ' && *p != '#') {
            const char *colon = memchr(p, ':', (size_t)(end - p));
            if (colon != NULL) {
                const char *q = p;
                while (q < colon) {
                    while (q < colon && (*q == ' ' || *q == '\t')) q++;
                    const char *ts = q;
                    while (q < colon && *q != ' ' && *q != '\t') q++;
                    if (q > ts) {
                        size_t tl = strlen(target);
                        if ((size_t)(q - ts) == tl && memcmp(ts, target, tl) == 0) {
                            return true;
                        }
                    }
                }
            }
        }
        if (eol == NULL) break;
        p = eol + 1;
    }
    return false;
}

static bool iscan_makefile_var(const char *text, const char *name) {
    if (text == NULL || name == NULL) return false;
    size_t n = strlen(name);
    const char *p = text;
    while (*p != '\0') {
        const char *eol = strchr(p, '\n');
        const char *end = (eol != NULL) ? eol : p + strlen(p);
        if ((size_t)(end - p) > n && memcmp(p, name, n) == 0) {
            const char *q = p + n;
            while (q < end && (*q == ' ' || *q == '\t')) q++;
            if (q < end && *q == '=') return true;
        }
        if (eol == NULL) break;
        p = eol + 1;
    }
    return false;
}

static bool iscan_is_linux_kernel(const iscan_ctx_t *ctx, const char *marker) {
    if (!iscan_file_exists_in(ctx->root, "Kconfig")) return false;
    if (!iscan_dir_in(ctx->root, "arch") || !iscan_dir_in(ctx->root, "kernel") ||
        !iscan_dir_in(ctx->root, "scripts") || !iscan_dir_in(ctx->root, "include")) {
        return false;
    }
    char *text = iscan_read_text(ctx->root, marker, 512U * 1024U);
    if (text == NULL) return false;
    bool kernel = iscan_makefile_var(text, "VERSION") &&
                  iscan_makefile_var(text, "PATCHLEVEL") &&
                  iscan_makefile_var(text, "SUBLEVEL");
    free(text);
    return kernel;
}

static bool iscan_detect_make(iscan_ctx_t *ctx) {
    static const char *const k_markers[] = {"GNUmakefile", "makefile", "Makefile"};
    const char *marker = NULL;
    for (size_t i = 0U; i < sizeof(k_markers) / sizeof(k_markers[0]); ++i) {
        if (iscan_root_file(ctx->files, k_markers[i])) {
            if (!iscan_add_file(ctx->r, k_markers[i])) return false;
            if (marker == NULL) marker = k_markers[i];
        }
    }
    if (marker == NULL) return true;
    fci_init_report_t *r = ctx->r;
    if (!iscan_add_ecosystem(r, "make")) return false;
    if (iscan_is_linux_kernel(ctx, marker)) {
        if (!iscan_add_ecosystem(r, "linux-kernel")) return false;
        if (!iscan_add_file(r, "Kconfig")) return false;
        const char *in[64];
        size_t n_in = 0U;
        in[n_in++] = marker;
        in[n_in++] = "Kconfig";
        if (iscan_file_exists_in(ctx->root, "Kbuild")) {
            in[n_in++] = "Kbuild";
        }
        static const char *const k_kernel_dirs[] = {
            "arch", "block", "certs", "crypto", "drivers", "fs", "include",
            "init", "io_uring", "ipc", "kernel", "lib", "mm", "net", "rust",
            "samples", "scripts", "security", "sound", "tools", "usr", "virt"
        };
        for (size_t i = 0U;
             i < sizeof(k_kernel_dirs) / sizeof(k_kernel_dirs[0]) && n_in < 40U;
             ++i) {
            if (iscan_dir_in(ctx->root, k_kernel_dirs[i])) {
                in[n_in++] = k_kernel_dirs[i];
            }
        }
        const char *out[] = {".fastci-kernel-build"};
        return iscan_add_suggested_job(
            ctx, "linux-kernel-build",
            "make O=.fastci-kernel-build defconfig && "
            "make O=.fastci-kernel-build -j$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)",
            NULL, in, n_in, out, 1U, NULL, 0U, "c", NULL, 0U, NULL,
            "Linux kernel detected (Makefile VERSION/PATCHLEVEL/SUBLEVEL); "
            "out-of-tree build in .fastci-kernel-build with generated defconfig; "
            "kernel source directories are hashed and the whole out-of-tree build "
            "directory is restored on cache hits; adjust defconfig/O= for other "
            "architectures and consider fastci compiler wrappers for per-TU caching");
    }
    const char *in[64];
    size_t n_in = 0U;
    size_t in_cap = sizeof(in) / sizeof(in[0]);
    const char *sd[2];
    size_t n_sd = 0U;
    bool has_glob = false;
    in[n_in++] = marker;
    if (iscan_dir_in(ctx->root, "include")) {
        in[n_in++] = "include";
        sd[n_sd++] = "include";
    }
    if (iscan_dir_in(ctx->root, "src")) {
        in[n_in++] = "src";
        sd[n_sd++] = "src";
    }
    if (iscan_files_have_ext(ctx, ".mk")) {
        if (!iscan_add_ext_glob(ctx, in, &n_in, in_cap, &has_glob, ".mk")) return false;
    }
    if (!iscan_add_c_cpp_inputs(ctx, in, &n_in, in_cap, &has_glob)) return false;
    if (has_glob && !iscan_input_list_add(in, &n_in, in_cap, "!**/build/**")) {
        return false;
    }
    if (!iscan_add_suggested_job(ctx, "make-build", "make", NULL,
                                 in, n_in, NULL, 0U, NULL, 0U, "c", sd, n_sd,
                                 NULL,
                                 "Makefile default target; Makefile, make includes and "
                                 "C/C++ source globs are hashed (build directories excluded); "
                                 "no outputs are declared, so hits replay logs only; add "
                                 "outputs to restore artifacts and wrap CC/CXX with fastci "
                                 "for per-TU compiler caching")) {
        return false;
    }
    char *text = iscan_read_text(ctx->root, marker, 2U * 1024U * 1024U);
    const char *test_target = NULL;
    if (text != NULL) {
        if (iscan_makefile_target(text, "test")) {
            test_target = "test";
        } else if (iscan_makefile_target(text, "check")) {
            test_target = "check";
        }
    }
    free(text);
    if (test_target != NULL) {
        char cmd[64];
        (void)snprintf(cmd, sizeof(cmd), "make %s", test_target);
        char reason[256];
        (void)snprintf(reason, sizeof(reason),
                       "make target '%s' found in %s, but generated test step declares no "
                       "inputs/outputs so FastCi marks it uncacheable; add inputs/outputs "
                       "for deterministic test results to enable caching",
                       test_target, marker);
        if (!iscan_add_suggested_job(ctx, "make-test", cmd, "make-build",
                                     NULL, 0U, NULL, 0U, NULL, 0U, NULL, NULL, 0U,
                                     reason, NULL)) {
            return false;
        }
    }
    return true;
}

static bool iscan_detect_meson(iscan_ctx_t *ctx) {
    if (!iscan_root_file(ctx->files, "meson.build")) return true;
    ctx->have_meson = true;
    fci_init_report_t *r = ctx->r;
    if (!iscan_add_ecosystem(r, "meson") || !iscan_add_file(r, "meson.build")) return false;
    const char *in[64];
    size_t n_in = 0U;
    size_t in_cap = sizeof(in) / sizeof(in[0]);
    const char *sd[2];
    size_t n_sd = 0U;
    const char *out[] = {"build"};
    bool nested_meson = iscan_files_have_nested_name(ctx, "meson.build");
    bool has_glob = false;
    if (nested_meson) {
        if (!iscan_add_nested_name_glob(ctx, in, &n_in, in_cap, &has_glob,
                                        "meson.build")) {
            return false;
        }
    } else {
        in[n_in++] = "meson.build";
    }
    if (iscan_file_exists_in(ctx->root, "meson_options.txt")) {
        in[n_in++] = "meson_options.txt";
    }
    if (iscan_dir_in(ctx->root, "include")) {
        in[n_in++] = "include";
        sd[n_sd++] = "include";
    }
    if (iscan_dir_in(ctx->root, "src")) {
        in[n_in++] = "src";
        sd[n_sd++] = "src";
    }
    if (!iscan_add_c_cpp_inputs(ctx, in, &n_in, in_cap, &has_glob)) return false;
    if (has_glob && !iscan_input_list_add(in, &n_in, in_cap, "!**/build/**")) {
        return false;
    }
    return iscan_add_build_test_pair(
        ctx, "meson-build", "meson setup build && meson compile -C build",
        "meson-test", "meson test -C build --print-errorlogs",
        in, n_in, out, 1U, "c", sd, n_sd,
        "Meson project detected; Meson build files and C/C++ source globs are hashed "
        "(build directories excluded); configure/wrap compilers with fastci for per-TU "
        "compiler caching",
        "no inputs, outputs, or scan_deps declared for the Meson test step; FastCi marks "
        "it uncacheable, so meson test reruns every time");
}

static bool iscan_detect_ninja(iscan_ctx_t *ctx) {
    if (!iscan_root_file(ctx->files, "build.ninja")) return true;
    ctx->have_ninja = true;
    fci_init_report_t *r = ctx->r;
    if (!iscan_add_file(r, "build.ninja")) return false;
    if (!iscan_add_ecosystem(r, "ninja")) return false;
    if (ctx->have_cmake || ctx->have_meson) {
        /* build.ninja is commonly a generated CMake/Meson artifact; avoid
         * suggesting a duplicate build step when the generator is present. */
        return true;
    }
    const char *in[64];
    size_t n_in = 0U;
    size_t in_cap = sizeof(in) / sizeof(in[0]);
    const char *sd[2];
    size_t n_sd = 0U;
    bool has_glob = false;
    in[n_in++] = "build.ninja";
    if (iscan_dir_in(ctx->root, "include")) {
        in[n_in++] = "include";
        sd[n_sd++] = "include";
    }
    if (iscan_dir_in(ctx->root, "src")) {
        in[n_in++] = "src";
        sd[n_sd++] = "src";
    }
    if (!iscan_add_c_cpp_inputs(ctx, in, &n_in, in_cap, &has_glob)) return false;
    if (has_glob && !iscan_input_list_add(in, &n_in, in_cap, "!**/build/**")) {
        return false;
    }
    return iscan_add_suggested_job(ctx, "ninja-build", "ninja", NULL,
                                   in, n_in, NULL, 0U, NULL, 0U, "c", sd, n_sd,
                                   NULL,
                                   "build.ninja detected; build.ninja and C/C++ source "
                                   "globs are hashed (build directories excluded); no outputs "
                                   "are declared so cache hits replay logs only; add outputs "
                                   "to restore artifacts and wrap compilers with fastci");
}

static bool iscan_detect_cargo(iscan_ctx_t *ctx) {
    if (!iscan_root_file(ctx->files, "Cargo.toml")) return true;
    fci_init_report_t *r = ctx->r;
    if (!iscan_add_ecosystem(r, "cargo") || !iscan_add_file(r, "Cargo.toml")) return false;
    char *text = iscan_read_text(ctx->root, "Cargo.toml", 2U * 1024U * 1024U);
    if (text != NULL) {
        const char *p = text;
        while (*p != '\0') {
            const char *eol = strchr(p, '\n');
            const char *end = (eol != NULL) ? eol : p + strlen(p);
            const char *q = p;
            while (q < end && (*q == ' ' || *q == '\t')) q++;
            if ((size_t)(end - q) >= 11U && memcmp(q, "[workspace]", 11U) == 0) {
                ctx->cargo_workspace = true;
                break;
            }
            if (eol == NULL) break;
            p = eol + 1;
        }
        free(text);
    }
    const char *in[24];
    size_t n_in = 0U;
    const char *sd[1];
    size_t n_sd = 0U;
    const char *out[] = {"target/release"};
    in[n_in++] = "**/Cargo.toml";
    if (iscan_file_exists_in(ctx->root, "Cargo.lock")) {
        in[n_in++] = "Cargo.lock";
    }
    if (iscan_file_exists_in(ctx->root, "rust-toolchain.toml") ||
        iscan_file_exists_in(ctx->root, "rust-toolchain")) {
        in[n_in++] = iscan_file_exists_in(ctx->root, "rust-toolchain.toml")
                         ? "rust-toolchain.toml"
                         : "rust-toolchain";
    }
    if (iscan_file_exists_in(ctx->root, ".cargo/config.toml")) {
        in[n_in++] = ".cargo/config.toml";
    }
    if (iscan_files_have_ext(ctx, ".rs")) {
        bool dummy_glob = false;
        if (!iscan_add_ext_glob(ctx, in, &n_in, sizeof(in) / sizeof(in[0]), &dummy_glob,
                                ".rs")) {
            return false;
        }
        in[n_in++] = "!**/target/**";
    }
    if (iscan_files_have_dir_segment(ctx, "src")) {
        /* include_str!/include_bytes! and build scripts may embed assets in
         * any crate's src tree; keep those files in the cache key too. */
        bool dummy_glob = false;
        if (!iscan_add_dir_segment_glob(ctx, in, &n_in, sizeof(in) / sizeof(in[0]),
                                        &dummy_glob, "src")) {
            return false;
        }
    }
    if (iscan_dir_in(ctx->root, "src")) {
        sd[n_sd++] = "src";
    }
    char note[320];
    if (ctx->cargo_workspace) {
        (void)snprintf(note, sizeof(note),
                       "Cargo workspace detected ([workspace] in Cargo.toml); all Rust "
                       "sources and nested Cargo.toml files are hashed; configure "
                       "RUSTC_WRAPPER=fastci for per-crate compiler caching");
    } else {
        (void)snprintf(note, sizeof(note),
                       "Cargo project detected; all Rust sources and nested Cargo.toml "
                       "files are hashed; configure RUSTC_WRAPPER=fastci for per-crate "
                       "compiler caching");
    }
    if (!iscan_add_build_test_pair(
            ctx, "rust-build", "cargo build --release", "rust-test", "cargo test --release",
            in, n_in, out, 1U, "rust", sd, n_sd, note,
            "no inputs, outputs, or scan_deps declared for the test step; FastCi manifest "
            "parser marks it uncacheable, so cargo test reruns every time")) {
        return false;
    }
    if (!iscan_report_set_job_env(ctx->r, "rust-build", "RUSTC_WRAPPER", "fastci")) {
        return false;
    }
    return iscan_report_set_job_env(ctx->r, "rust-test", "RUSTC_WRAPPER", "fastci");
}

static bool iscan_go_embed_add_pattern(iscan_ctx_t *ctx, const char **in, size_t *n_in,
                                       size_t cap, const char *go_path,
                                       const char *pat, size_t plen) {
    while (plen > 0U && (pat[plen - 1U] == '\r' || pat[plen - 1U] == '\n')) plen--;
    if (plen > 4U && memcmp(pat, "all:", 4U) == 0) {
        pat += 4U;
        plen -= 4U;
    }
    if (plen == 0U || plen > 512U) return true;
    if (pat[0] == '/' || pat[0] == '\\') return true;
    if (plen >= 2U && pat[1] == ':') return true;
    char   clean[512];
    size_t c = 0U;
    size_t i = 0U;
    while (i < plen) {
        while (i < plen && (pat[i] == '/' || pat[i] == '\\')) i++;
        size_t seg0 = i;
        while (i < plen && pat[i] != '/' && pat[i] != '\\') i++;
        size_t seglen = i - seg0;
        if (seglen == 0U) continue;
        if (seglen == 1U && pat[seg0] == '.') continue;
        if (seglen == 2U && pat[seg0] == '.' && pat[seg0 + 1U] == '.') return true;
        if (c + seglen + 2U > sizeof(clean)) return true;
        if (c > 0U) clean[c++] = '/';
        memcpy(clean + c, pat + seg0, seglen);
        c += seglen;
    }
    if (c == 0U) return true;
    clean[c] = '\0';

    char   gdir[FCI_MAX_PATH];
    size_t gl    = strlen(go_path);
    size_t slash = SIZE_MAX;
    for (size_t k = 0U; k < gl; ++k) {
        if (go_path[k] == '/' || go_path[k] == '\\') slash = k;
    }
    if (slash == SIZE_MAX) {
        gdir[0] = '\0';
    } else {
        if (slash >= sizeof(gdir)) return true;
        memcpy(gdir, go_path, slash);
        gdir[slash] = '\0';
    }
    char full[FCI_MAX_PATH];
    int  n;
    if (gdir[0] != '\0') {
        n = snprintf(full, sizeof(full), "%s/%s", gdir, clean);
    } else {
        n = snprintf(full, sizeof(full), "%s", clean);
    }
    if (n <= 0 || (size_t)n >= sizeof(full)) return true;
    if (iscan_str_array_contains(in, *n_in, full)) return true;
    if (*n_in + 2U >= cap) return true;
    const char *interned = iscan_ctx_pattern(ctx, full);
    if (interned == NULL) return false;
    in[(*n_in)++] = interned;
    return true;
}

static bool iscan_go_embed_scan_file(iscan_ctx_t *ctx, const char **in, size_t *n_in,
                                     size_t cap, const char *go_path, const char *text) {
    const char *p = text;
    while (*p != '\0') {
        const char *eol  = strchr(p, '\n');
        size_t      llen = (eol != NULL) ? (size_t)(eol - p) : strlen(p);
        if (llen >= 10U && memcmp(p, "//go:embed", 10U) == 0 &&
            (llen == 10U || p[10] == ' ' || p[10] == '\t')) {
            const char *q   = p + 10U;
            const char *end = p + llen;
            while (q < end) {
                while (q < end && (*q == ' ' || *q == '\t' || *q == '\r')) q++;
                if (q >= end) break;
                char   tok[512];
                size_t tl = 0U;
                if (*q == '"' || *q == '`') {
                    char quote  = *q++;
                    bool closed = false;
                    while (q < end) {
                        if (quote == '"' && *q == '\\' && q + 1U < end) {
                            q++;
                            char ec = *q++;
                            if (tl + 1U < sizeof(tok)) tok[tl++] = ec;
                            continue;
                        }
                        if (*q == quote) {
                            closed = true;
                            break;
                        }
                        if (tl + 1U < sizeof(tok)) tok[tl++] = *q;
                        q++;
                    }
                    if (!closed) {
                        q = end;
                        break;
                    }
                    q++;
                } else {
                    const char *start = q;
                    while (q < end && *q != ' ' && *q != '\t' && *q != '\r') q++;
                    tl = (size_t)(q - start);
                    if (tl >= sizeof(tok)) tl = sizeof(tok) - 1U;
                    memcpy(tok, start, tl);
                }
                tok[tl] = '\0';
                if (!iscan_go_embed_add_pattern(ctx, in, n_in, cap, go_path, tok, tl)) {
                    return false;
                }
            }
        }
        if (eol == NULL) break;
        p = eol + 1;
    }
    return true;
}

static bool iscan_detect_go(iscan_ctx_t *ctx) {
    if (!iscan_root_file(ctx->files, "go.mod")) return true;
    fci_init_report_t *r = ctx->r;
    if (!iscan_add_ecosystem(r, "go") || !iscan_add_file(r, "go.mod")) return false;
    const char *in[128];
    size_t n_in = 0U;
    in[n_in++] = "go.mod";
    if (iscan_file_exists_in(ctx->root, "go.sum")) in[n_in++] = "go.sum";
    if (iscan_file_exists_in(ctx->root, "go.work")) in[n_in++] = "go.work";
    if (iscan_files_have_ext(ctx, ".go")) {
        bool dummy_glob = false;
        if (!iscan_add_ext_glob(ctx, in, &n_in, sizeof(in) / sizeof(in[0]), &dummy_glob,
                                ".go")) {
            return false;
        }
        /* //go:embed can pull arbitrary workspace files into the binary. */
        for (size_t i = 0U; i < ctx->files->count; ++i) {
            const char *path = ctx->files->paths[i];
            if (!iscan_ends_with_ci(path, ".go")) continue;
            char *text = iscan_read_text(ctx->root, path, 2U * 1024U * 1024U);
            if (text == NULL) continue;
            bool ok = iscan_go_embed_scan_file(ctx, in, &n_in, sizeof(in) / sizeof(in[0]),
                                               path, text);
            free(text);
            if (!ok) return false;
        }
    }
    const char *sd[] = {"."};
    if (!iscan_add_suggested_job(ctx, "go-build", "go build ./...", NULL,
                                 in, n_in, NULL, 0U, NULL, 0U, "go", sd, 1U,
                                 NULL,
                                 "go.mod detected; all Go sources and //go:embed assets "
                                 "are hashed; `go build ./...` writes compiled packages into "
                                 "GOCACHE rather than the workspace, so add explicit "
                                 "binary outputs only if you need artifact restore")) {
        return false;
    }
    return iscan_add_suggested_job(ctx, "go-test", "go test ./...", "go-build",
                                   NULL, 0U, NULL, 0U, NULL, 0U, NULL, NULL, 0U,
                                   "no inputs, outputs, or scan_deps declared for the test "
                                   "step; FastCi manifest parser marks it uncacheable, so "
                                   "go test reruns every time", NULL);
}

static bool iscan_detect_zig(iscan_ctx_t *ctx) {
    if (!iscan_root_file(ctx->files, "build.zig")) return true;
    fci_init_report_t *r = ctx->r;
    if (!iscan_add_ecosystem(r, "zig") || !iscan_add_file(r, "build.zig")) return false;
    const char *in[16];
    size_t n_in = 0U;
    const char *sd[1];
    size_t n_sd = 0U;
    const char *out[] = {"zig-out"};
    in[n_in++] = "build.zig";
    if (iscan_file_exists_in(ctx->root, "build.zig.zon")) {
        in[n_in++] = "build.zig.zon";
    }
    if (iscan_files_have_ext(ctx, ".zig")) {
        bool dummy_glob = false;
        if (!iscan_add_ext_glob(ctx, in, &n_in, sizeof(in) / sizeof(in[0]), &dummy_glob,
                                ".zig")) {
            return false;
        }
        in[n_in++] = "!zig-out";
        in[n_in++] = "!.zig-cache";
    }
    if (iscan_files_have_dir_segment(ctx, "src")) {
        bool dummy_glob = false;
        if (!iscan_add_dir_segment_glob(ctx, in, &n_in, sizeof(in) / sizeof(in[0]),
                                        &dummy_glob, "src")) {
            return false;
        }
    }
    if (iscan_dir_in(ctx->root, "src")) {
        sd[n_sd++] = "src";
    }
    return iscan_add_build_test_pair(
        ctx, "zig-build", "zig build -Doptimize=ReleaseFast",
        "zig-test", "zig build test",
        in, n_in, out, 1U, "zig", sd, n_sd,
        "build.zig detected; all Zig sources are hashed and zig-out is cached; "
        "wrap Zig compiler invocations with fastci for per-TU compiler caching where supported",
        "no inputs, outputs, or scan_deps declared for the test step; FastCi manifest "
        "parser marks it uncacheable, so zig build test reruns every time");
}

static bool iscan_detect_python(iscan_ctx_t *ctx) {
    static const char *const k_markers[] = {
        "pyproject.toml", "setup.py", "requirements.txt"
    };
    const char *in[64];
    size_t n_in = 0U;
    size_t in_cap = sizeof(in) / sizeof(in[0]);
    bool detected = false;
    for (size_t i = 0U; i < sizeof(k_markers) / sizeof(k_markers[0]); ++i) {
        if (iscan_root_file(ctx->files, k_markers[i])) {
            if (!iscan_add_file(ctx->r, k_markers[i])) return false;
            detected = true;
            in[n_in++] = k_markers[i];
        }
    }
    if (!detected) return true;
    fci_init_report_t *r = ctx->r;
    if (!iscan_add_ecosystem(r, "python")) return false;
    static const char *const k_configs[] = {"pytest.ini", "setup.cfg", "tox.ini"};
    for (size_t i = 0U; i < sizeof(k_configs) / sizeof(k_configs[0]); ++i) {
        if (iscan_file_exists_in(ctx->root, k_configs[i]) &&
            !iscan_input_list_add(in, &n_in, in_cap, k_configs[i])) {
            return false;
        }
    }
    bool has_globs = false;
    if (iscan_files_have_ext(ctx, ".py")) {
        if (!iscan_add_ext_glob(ctx, in, &n_in, in_cap, &has_globs, ".py")) return false;
    }
    if (iscan_files_have_ext(ctx, ".pyi")) {
        if (!iscan_add_ext_glob(ctx, in, &n_in, in_cap, &has_globs, ".pyi")) return false;
    }
    static const char *const k_py_dirs[] = {"src", "tests"};
    for (size_t i = 0U; i < sizeof(k_py_dirs) / sizeof(k_py_dirs[0]); ++i) {
        if (!iscan_files_have_dir_segment(ctx, k_py_dirs[i])) continue;
        if (!iscan_add_dir_segment_glob(ctx, in, &n_in, in_cap, &has_globs,
                                        k_py_dirs[i])) {
            return false;
        }
    }
    if (has_globs) {
        static const char *const k_excludes[] = {
            "!**/__pycache__/**", "!**/.venv/**", "!**/venv/**",
            "!**/.tox/**", "!**/.pytest_cache/**", "!**/.mypy_cache/**",
            "!**/.ruff_cache/**"
        };
        for (size_t i = 0U; i < sizeof(k_excludes) / sizeof(k_excludes[0]); ++i) {
            if (!iscan_input_list_add(in, &n_in, in_cap, k_excludes[i])) return false;
        }
    }
    const char *sd[] = {"."};
    return iscan_add_suggested_job(ctx, "python-test", "pytest -q", NULL,
                                   in, n_in, NULL, 0U, NULL, 0U, "python", sd, 1U,
                                   NULL,
                                   "Python project detected; all Python sources and pytest "
                                   "config are hashed with virtualenvs and caches excluded; "
                                   "pytest runs opaque Python code, so add scan_deps for import "
                                   "dependency tracking");
}

/* Append an interned generated input/output path if missing. Capacity overflow
 * is a non-fatal skip so very large monorepos still produce a valid manifest. */
static bool iscan_ctx_add_string(iscan_ctx_t *ctx, const char **list, size_t *count,
                                 size_t cap, const char *s) {
    if (s == NULL || s[0] == '\0') return true;
    if (iscan_str_array_contains(list, *count, s)) return true;
    if (*count >= cap) return true;
    const char *interned = iscan_ctx_pattern(ctx, s);
    if (interned == NULL) return false;
    list[(*count)++] = interned;
    return true;
}

static bool iscan_detect_maven(iscan_ctx_t *ctx) {
    if (!iscan_root_file(ctx->files, "pom.xml")) return true;
    fci_init_report_t *r = ctx->r;
    if (!iscan_add_ecosystem(r, "maven") || !iscan_add_file(r, "pom.xml")) return false;
    const char *in[256];
    size_t n_in = 0U;
    size_t in_cap = sizeof(in) / sizeof(in[0]) - 24U;
    const char *out[FCI_MAX_OUTPUTS];
    size_t n_out = 0U;
    for (size_t i = 0U; i < ctx->files->count; ++i) {
        const char *path = ctx->files->paths[i];
        if (!iscan_basename_is(path, "pom.xml")) continue;
        if (!iscan_ctx_add_string(ctx, in, &n_in, in_cap, path)) return false;
        const char *slash = NULL;
        for (const char *p = path; *p != '\0'; ++p) {
            if (*p == '/' || *p == '\\') slash = p;
        }
        char   dir[FCI_MAX_PATH];
        size_t dlen = 0U;
        if (slash != NULL) {
            dlen = (size_t)(slash - path);
            if (dlen >= sizeof(dir)) continue;
            memcpy(dir, path, dlen);
        }
        dir[dlen] = '\0';
        char rel[FCI_MAX_PATH + 32];
        if (dir[0] == '\0') {
            if (iscan_dir_in(ctx->root, "src")) {
                if (!iscan_ctx_add_string(ctx, in, &n_in, in_cap, "src")) return false;
            }
            (void)snprintf(rel, sizeof(rel), "target");
        } else {
            (void)snprintf(rel, sizeof(rel), "%s/src", dir);
            if (iscan_dir_in(ctx->root, rel)) {
                if (!iscan_ctx_add_string(ctx, in, &n_in, in_cap, rel)) return false;
            }
            (void)snprintf(rel, sizeof(rel), "%s/target", dir);
        }
        if (!iscan_ctx_add_string(ctx, out, &n_out, FCI_MAX_OUTPUTS, rel)) return false;
    }
    if (n_in == 0U) in[n_in++] = "pom.xml";
    if (iscan_dir_in(ctx->root, ".mvn")) {
        if (!iscan_ctx_add_string(ctx, in, &n_in, in_cap, ".mvn")) return false;
    }
    bool has_glob = false;
    if (n_in + 8U < sizeof(in) / sizeof(in[0]) &&
        !iscan_add_nested_name_glob(ctx, in, &n_in, sizeof(in) / sizeof(in[0]),
                                    &has_glob, "pom.xml")) {
        return false;
    }
    if (n_in + 8U < sizeof(in) / sizeof(in[0]) && iscan_files_have_ext(ctx, ".java")) {
        if (!iscan_add_ext_glob(ctx, in, &n_in, sizeof(in) / sizeof(in[0]),
                                &has_glob, ".java")) return false;
    }
    if (n_in + 8U < sizeof(in) / sizeof(in[0]) && iscan_files_have_ext(ctx, ".kt")) {
        if (!iscan_add_ext_glob(ctx, in, &n_in, sizeof(in) / sizeof(in[0]),
                                &has_glob, ".kt")) return false;
    }
    if (has_glob && n_in + 2U < sizeof(in) / sizeof(in[0])) {
        in[n_in++] = "!**/target/**";
    }
    if (!iscan_add_suggested_job(ctx, "java-build", "mvn -B -T 1C test-compile", NULL,
                                 in, n_in, out, n_out, NULL, 0U, "java", NULL, 0U,
                                 NULL,
                                 "pom.xml detected; all Maven module descriptors and source "
                                 "trees are hashed and each module target directory is "
                                 "cached; Maven downloads plugins/dependencies from external "
                                 "repositories, so pin plugin versions for reproducibility")) {
        return false;
    }
    return iscan_add_suggested_job(ctx, "java-test", "mvn -B -T 1C test", "java-build",
                                   NULL, 0U, NULL, 0U, NULL, 0U, NULL, NULL, 0U,
                                   "no inputs, outputs, or scan_deps declared for the test "
                                   "step; FastCi manifest parser marks it uncacheable, so "
                                   "mvn test reruns every time", NULL);
}

static bool iscan_detect_gradle(iscan_ctx_t *ctx) {
    static const char *const k_markers[] = {
        "build.gradle.kts", "build.gradle", "settings.gradle.kts", "settings.gradle"
    };
    bool detected = false;
    for (size_t i = 0U; i < sizeof(k_markers) / sizeof(k_markers[0]); ++i) {
        if (iscan_root_file(ctx->files, k_markers[i])) {
            if (!iscan_add_file(ctx->r, k_markers[i])) return false;
            detected = true;
        }
    }
    if (!detected) return true;
    fci_init_report_t *r = ctx->r;
    if (!iscan_add_ecosystem(r, "gradle")) return false;
    const char *in[256];
    size_t n_in = 0U;
    size_t in_cap = sizeof(in) / sizeof(in[0]) - 32U;
    const char *out[FCI_MAX_OUTPUTS];
    size_t n_out = 0U;
    for (size_t i = 0U; i < ctx->files->count; ++i) {
        const char *path = ctx->files->paths[i];
        bool is_build = iscan_basename_is(path, "build.gradle") ||
                        iscan_basename_is(path, "build.gradle.kts");
        bool is_settings = iscan_basename_is(path, "settings.gradle") ||
                           iscan_basename_is(path, "settings.gradle.kts");
        if (!is_build && !is_settings) continue;
        if (!iscan_ctx_add_string(ctx, in, &n_in, in_cap, path)) return false;
        if (!is_build) continue;
        const char *slash = NULL;
        for (const char *p = path; *p != '\0'; ++p) {
            if (*p == '/' || *p == '\\') slash = p;
        }
        char   dir[FCI_MAX_PATH];
        size_t dlen = 0U;
        if (slash != NULL) {
            dlen = (size_t)(slash - path);
            if (dlen >= sizeof(dir)) continue;
            memcpy(dir, path, dlen);
        }
        dir[dlen] = '\0';
        char rel[FCI_MAX_PATH + 32];
        if (dir[0] == '\0') {
            if (iscan_dir_in(ctx->root, "src")) {
                if (!iscan_ctx_add_string(ctx, in, &n_in, in_cap, "src")) return false;
            }
            (void)snprintf(rel, sizeof(rel), "build");
        } else {
            (void)snprintf(rel, sizeof(rel), "%s/src", dir);
            if (iscan_dir_in(ctx->root, rel)) {
                if (!iscan_ctx_add_string(ctx, in, &n_in, in_cap, rel)) return false;
            }
            (void)snprintf(rel, sizeof(rel), "%s/build", dir);
        }
        if (!iscan_ctx_add_string(ctx, out, &n_out, FCI_MAX_OUTPUTS, rel)) return false;
    }
    if (iscan_file_exists_in(ctx->root, "gradle.properties")) {
        if (!iscan_ctx_add_string(ctx, in, &n_in, in_cap, "gradle.properties")) {
            return false;
        }
    }
    bool has_glob = false;
    if (n_in + 8U < sizeof(in) / sizeof(in[0])) {
        static const char *const k_desc_globs[] = {
            "build.gradle", "build.gradle.kts", "settings.gradle", "settings.gradle.kts"
        };
        for (size_t i = 0U; i < sizeof(k_desc_globs) / sizeof(k_desc_globs[0]); ++i) {
            if (!iscan_add_nested_name_glob(ctx, in, &n_in, sizeof(in) / sizeof(in[0]),
                                            &has_glob, k_desc_globs[i])) {
                return false;
            }
        }
    }
    if (n_in + 8U < sizeof(in) / sizeof(in[0]) && iscan_files_have_ext(ctx, ".java")) {
        if (!iscan_add_ext_glob(ctx, in, &n_in, sizeof(in) / sizeof(in[0]),
                                &has_glob, ".java")) return false;
    }
    if (n_in + 8U < sizeof(in) / sizeof(in[0]) && iscan_files_have_ext(ctx, ".kt")) {
        if (!iscan_add_ext_glob(ctx, in, &n_in, sizeof(in) / sizeof(in[0]),
                                &has_glob, ".kt")) return false;
    }
    /* Version catalogs (gradle/libs.versions.toml) and *.properties files
     * change resolved dependency/build behavior without touching build.gradle. */
    if (n_in + 8U < sizeof(in) / sizeof(in[0]) && iscan_files_have_ext(ctx, ".toml")) {
        if (!iscan_add_ext_glob(ctx, in, &n_in, sizeof(in) / sizeof(in[0]),
                                &has_glob, ".toml")) return false;
    }
    if (n_in + 8U < sizeof(in) / sizeof(in[0]) && iscan_files_have_ext(ctx, ".properties")) {
        if (!iscan_add_ext_glob(ctx, in, &n_in, sizeof(in) / sizeof(in[0]),
                                &has_glob, ".properties")) return false;
    }
    if (has_glob && n_in + 2U < sizeof(in) / sizeof(in[0])) {
        in[n_in++] = "!**/build/**";
        in[n_in++] = "!**/.gradle/**";
    }
    if (n_out == 0U) out[n_out++] = "build";
    return iscan_add_suggested_job(ctx, "gradle-test", "gradle test --parallel", NULL,
                                   in, n_in, out, n_out, NULL, 0U, "java", NULL, 0U,
                                   NULL,
                                   "Gradle build files detected; project source trees and "
                                   "markers are hashed and build directories are cached; "
                                   "Gradle may access external repositories, so pin plugin "
                                   "and dependency versions for reproducible test reports");
}

static bool iscan_detect_dotnet(iscan_ctx_t *ctx) {
    const char *in[128];
    size_t n_in = 0U;
    const char *out[64];
    size_t n_out = 0U;
    char out_buf[64][FCI_MAX_PATH];
    size_t found = 0U;
    for (size_t i = 0U; i < ctx->files->count; ++i) {
        const char *p = ctx->files->paths[i];
        bool is_sln = iscan_ends_with_ci(p, ".sln");
        bool is_proj = iscan_ends_with_ci(p, ".csproj") ||
                       iscan_ends_with_ci(p, ".fsproj") ||
                       iscan_ends_with_ci(p, ".vbproj");
        if (!is_sln && !is_proj) continue;
        if (!iscan_add_file(ctx->r, p)) return false;
        found++;
        if (n_in < 64U && !iscan_str_array_contains(in, n_in, p)) {
            in[n_in++] = p;
        }
        if (!is_proj) continue;
        const char *slash = NULL;
        for (const char *q = p; *q != '\0'; ++q) {
            if (*q == '/' || *q == '\\') slash = q;
        }
        char dir[FCI_MAX_PATH - 16];
        size_t dlen = 0U;
        if (slash != NULL) {
            dlen = (size_t)(slash - p);
            if (dlen >= sizeof(dir)) continue;
            memcpy(dir, p, dlen);
        }
        dir[dlen] = '\0';
        for (size_t kind = 0U; kind < 2U && n_out < 64U; ++kind) {
            char candidate[FCI_MAX_PATH];
            if (dir[0] == '\0') {
                (void)snprintf(candidate, sizeof(candidate), "%s",
                               kind == 0U ? "bin" : "obj");
            } else {
                (void)snprintf(candidate, sizeof(candidate), "%s/%s", dir,
                               kind == 0U ? "bin" : "obj");
            }
            if (!iscan_str_array_contains(out, n_out, candidate)) {
                (void)snprintf(out_buf[n_out], sizeof(out_buf[n_out]), "%s", candidate);
                out[n_out] = out_buf[n_out];
                n_out++;
            }
        }
    }
    if (found == 0U) return true;
    fci_init_report_t *r = ctx->r;
    if (!iscan_add_ecosystem(r, "dotnet")) return false;
    bool has_glob = false;
    static const char *const k_exts[] = {
        ".cs", ".fs", ".vb", ".razor", ".xaml"
    };
    for (size_t i = 0U; i < sizeof(k_exts) / sizeof(k_exts[0]) && n_in + 8U < 128U; ++i) {
        if (!iscan_files_have_ext(ctx, k_exts[i])) continue;
        if (!iscan_add_ext_glob(ctx, in, &n_in, 128U, &has_glob, k_exts[i])) return false;
    }
    static const char *const k_support_exts[] = {
        ".props", ".targets", ".resx", ".json", ".config", ".xml", ".cshtml"
    };
    for (size_t i = 0U; i < sizeof(k_support_exts) / sizeof(k_support_exts[0]) &&
                       n_in + 8U < 128U;
         ++i) {
        if (!iscan_add_ext_glob(ctx, in, &n_in, 128U, &has_glob, k_support_exts[i])) {
            return false;
        }
    }
    if (n_in + 8U < 128U) {
        if (!iscan_add_dir_segment_glob(ctx, in, &n_in, 128U, &has_glob, "wwwroot")) {
            return false;
        }
    }
    if (has_glob && n_in + 2U < 128U) {
        in[n_in++] = "!**/bin/**";
        in[n_in++] = "!**/obj/**";
    }
    if (!iscan_add_suggested_job(ctx, "dotnet-build", "dotnet build -c Release --nologo",
                                 NULL, in, n_in, out, n_out, NULL, 0U, "csharp", NULL, 0U,
                                 NULL,
                                 ".NET project/solution files detected; project files and "
                                 "source globs are hashed (bin/obj excluded) and every "
                                 "project bin/obj directory is cached")) {
        return false;
    }
    return iscan_add_suggested_job(ctx, "dotnet-test",
                                   "dotnet test -c Release --no-build --nologo",
                                   "dotnet-build", NULL, 0U, NULL, 0U, NULL, 0U, NULL,
                                   NULL, 0U,
                                   "no inputs, outputs, or scan_deps declared for the test "
                                   "step; FastCi marks it uncacheable, so dotnet test "
                                   "reruns every time", NULL);
}

static bool iscan_detect_swift(iscan_ctx_t *ctx) {
    if (!iscan_root_file(ctx->files, "Package.swift")) return true;
    fci_init_report_t *r = ctx->r;
    if (!iscan_add_ecosystem(r, "swift") || !iscan_add_file(r, "Package.swift")) return false;
    const char *in[4];
    size_t n_in = 0U;
    in[n_in++] = "Package.swift";
    if (iscan_file_exists_in(ctx->root, "Package.resolved")) {
        in[n_in++] = "Package.resolved";
    }
    if (iscan_dir_in(ctx->root, "Sources")) in[n_in++] = "Sources";
    if (iscan_dir_in(ctx->root, "Tests")) in[n_in++] = "Tests";
    const char *out[] = {".build"};
    if (!iscan_add_suggested_job(ctx, "swift-build", "swift build -c release", NULL,
                                 in, n_in, out, 1U, NULL, 0U, "swift", NULL, 0U,
                                 NULL,
                                 "Package.swift detected; Package.swift, Package.resolved, "
                                 "Sources and Tests are hashed and the .build output directory "
                                 "is cached; wrap swiftc/swift build with fastci for per-TU "
                                 "compiler caching")) {
        return false;
    }
    return iscan_add_suggested_job(ctx, "swift-test", "swift test", "swift-build",
                                   NULL, 0U, NULL, 0U, NULL, 0U, NULL, NULL, 0U,
                                   "no inputs, outputs, or scan_deps declared for the test "
                                   "step; FastCi manifest parser marks it uncacheable, so "
                                   "swift test reruns every time", NULL);
}

static bool iscan_detect_xcode(iscan_ctx_t *ctx) {
    bool found = false;
    for (size_t i = 0U; i < ctx->files->count; ++i) {
        const char *p = ctx->files->paths[i];
        if (strcmp(p, "project.pbxproj") == 0 ||
            iscan_ends_with_ci(p, "/project.pbxproj") ||
            strcmp(p, "contents.xcworkspacedata") == 0 ||
            iscan_ends_with_ci(p, "/contents.xcworkspacedata")) {
            if (!iscan_add_file(ctx->r, p)) return false;
            found = true;
        }
    }
    if (!found) return true;
    fci_init_report_t *r = ctx->r;
    if (!iscan_add_ecosystem(r, "xcode")) return false;
    return iscan_add_suggested_job(
        ctx, "xcode-build", "xcodebuild -configuration Release build", NULL,
        NULL, 0U, NULL, 0U, NULL, 0U, NULL, NULL, 0U,
        "Xcode project detected; xcodebuild drives opaque build phases and script phases "
        "with derived data outside declared inputs, so FastCi cannot safely cache the "
        "whole step; wrap swiftc/swift build invocations with fastci or declare explicit "
        "manifest inputs/outputs", NULL);
}

static bool iscan_generate_suggestions(iscan_ctx_t *ctx) {
    /* Detection order is fixed for deterministic output. */
    if (!iscan_detect_cmake(ctx)) return false;
    if (!iscan_detect_make(ctx)) return false;
    if (!iscan_detect_meson(ctx)) return false;
    if (!iscan_detect_ninja(ctx)) return false;
    if (!iscan_detect_cargo(ctx)) return false;
    if (!iscan_detect_go(ctx)) return false;
    if (!iscan_detect_zig(ctx)) return false;
    if (!iscan_detect_python(ctx)) return false;
    if (!iscan_detect_package_scripts(ctx)) return false;
    if (!iscan_detect_maven(ctx)) return false;
    if (!iscan_detect_gradle(ctx)) return false;
    if (!iscan_detect_dotnet(ctx)) return false;
    if (!iscan_detect_swift(ctx)) return false;
    if (!iscan_detect_xcode(ctx)) return false;

    fci_str_list_sort(&ctx->r->files);

    if (ctx->r->manifest_job_count == 0U) {
        const char *reason =
            "no known build system detected; fastci init generates a placeholder 'hello' "
            "job that declares no inputs/outputs and is not cacheable";
        if (!iscan_add_suggested_job(ctx, "hello", "echo FastCi ready", NULL,
                                     NULL, 0U, NULL, 0U, NULL, 0U, NULL, NULL, 0U,
                                     reason, NULL)) {
            return false;
        }
    }
    return true;
}

/* ---- existing manifest analysis ---- */

typedef struct {
    bool  cacheable;
    bool  action_unavailable;
    char *reason;
} iscan_job_analysis_t;

static char *iscan_join_argv(const fci_job_t *job) {
    if (job->cmd_count > 0U && job->cmd != NULL) {
        size_t total = 1U;
        for (size_t i = 0U; i < job->cmd_count; ++i) {
            total += strlen(job->cmd[i]) + 1U;
        }
        char *out = (char *)malloc(total);
        if (out == NULL) return NULL;
        size_t pos = 0U;
        for (size_t i = 0U; i < job->cmd_count; ++i) {
            const char *a = job->cmd[i];
            size_t al = strlen(a);
            if (pos > 0U && pos + 1U < total) out[pos++] = ' ';
            if (pos + al >= total) break;
            memcpy(out + pos, a, al);
            pos += al;
        }
        out[pos] = '\0';
        return out;
    }
    return iscan_strdup(job->shell_cmd != NULL ? job->shell_cmd : "");
}

static const char *iscan_tool_basename_low(const char *cmd, char *buf, size_t cap) {
    if (cmd == NULL || cap == 0U) return "";
    const char *base = cmd;
    for (const char *p = cmd; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    size_t n = strlen(base);
    if (n > 4U && n >= 4U && (iscan_ends_with_ci(base, ".exe"))) n -= 4U;
    if (n >= cap) n = cap - 1U;
    for (size_t i = 0U; i < n; ++i) {
        unsigned char c = (unsigned char)base[i];
        buf[i] = (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : (char)c;
    }
    buf[n] = '\0';
    return buf;
}

static void iscan_job_first_tool(const fci_job_t *job, char *buf, size_t cap) {
    buf[0] = '\0';
    if (job->cmd_count > 0U && job->cmd != NULL && job->cmd[0] != NULL) {
        const char *tok = job->cmd[0];
        /* If direct command wraps another tool (fastci wrap gcc...), skip wrapper. */
        char low[64];
        if (strcmp(iscan_tool_basename_low(tok, low, sizeof(low)), "fastci") == 0 &&
            job->cmd_count > 1U) {
            tok = job->cmd[1];
            if (job->cmd_count > 2U && strcmp(tok, "wrap") == 0) tok = job->cmd[2];
        }
        (void)iscan_tool_basename_low(tok, buf, cap);
        return;
    }
    const char *s = job->shell_cmd;
    if (s == NULL) return;
    while (*s == ' ' || *s == '\t') s++;
    size_t i = 0U;
    while (i + 1U < cap && s[i] != '\0' && s[i] != ' ' && s[i] != '\t' &&
           s[i] != '"' && s[i] != '\'') {
        unsigned char c = (unsigned char)s[i];
        buf[i] = (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : (char)c;
        i++;
    }
    buf[i] = '\0';
}

static const char *iscan_compiler_cache_note(const char *tool) {
    static const char *const k_tools[] = {
        "gcc", "g++", "cc", "c++", "clang", "clang++", "cl", "clang-cl", "zig",
        "nasm", "ml", "ml64", "rustc", "swiftc", "esbuild"
    };
    if (tool == NULL || tool[0] == '\0') return NULL;
    for (size_t i = 0U; i < sizeof(k_tools) / sizeof(k_tools[0]); ++i) {
        if (strcmp(tool, k_tools[i]) == 0) {
            return "direct compiler invocation is supported by FastCi's compiler cache "
                   "(fastci wrap / launcher)";
        }
    }
    if (strncmp(tool, "gcc-", 4U) == 0 || strncmp(tool, "g++-", 4U) == 0 ||
        (strncmp(tool, "clang-", 6U) == 0 && strcmp(tool, "clang-cl") != 0)) {
        return "direct compiler invocation is supported by FastCi's compiler cache "
               "(fastci wrap / launcher)";
    }
    return NULL;
}

static char *iscan_build_manifest_reason(const fci_job_t *job, const char *scan_note,
                                         const char *tool_note) {
    size_t in_count = job->inputs_count + job->critical_inputs_count;
    bool has_out = job->outputs_count > 0U;
    bool has_in  = in_count > 0U;
    char *base = NULL;
    if (has_in && has_out) {
        base = iscan_fmt("declares cacheable inputs (%zu) and outputs (%zu); FastCi "
                         "caches declared outputs keyed by hashed inputs, command, "
                         "environment, and upstream action keys", in_count,
                         job->outputs_count);
    } else if (has_in) {
        base = iscan_fmt("declares cacheable inputs (%zu) but no outputs: cache hits "
                         "replay captured stdout/stderr only, not workspace artifacts; "
                         "add outputs to restore artifacts", in_count);
    } else if (has_out) {
        base = iscan_fmt("declares outputs (%zu) only; the cache key covers command, "
                         "environment, and upstream keys but no source inputs; add "
                         "inputs for correct invalidation", job->outputs_count);
    } else if (job->scan_c_deps_count > 0U) {
        base = iscan_fmt("declares scan_deps (%zu) so the cache key tracks a static "
                         "dependency graph, but no outputs are declared: hits replay "
                         "logs only", job->scan_c_deps_count);
    } else {
        base = iscan_strdup("job is marked cacheable without declared inputs/outputs/"
                            "scan_deps; key covers command, environment, and upstream "
                            "action keys only");
    }
    if (base == NULL) return NULL;
    const char *parts[2];
    size_t nparts = 0U;
    if (scan_note != NULL && scan_note[0] != '\0') parts[nparts++] = scan_note;
    if (tool_note != NULL && tool_note[0] != '\0') parts[nparts++] = tool_note;
    if (nparts == 0U) return base;
    char *full = iscan_fmt("%s; %s%s", base, parts[0],
                           nparts > 1U ? "; " : "");
    if (full == NULL) {
        free(base);
        return NULL;
    }
    if (nparts == 1U) {
        free(base);
        return full;
    }
    char *full2 = iscan_fmt("%s%s", full, parts[1]);
    free(base);
    free(full);
    return full2;
}

static void iscan_analyze_scan_deps(const fci_pipeline_t *p, const fci_job_t *job,
                                    bool *out_unavailable, char **out_reason,
                                    char **out_ok_note) {
    *out_unavailable = false;
    *out_reason = NULL;
    *out_ok_note = NULL;
    if (job->scan_c_deps_count == 0U) return;

    char scan_base[FCI_MAX_PATH];
    if (job->cwd != NULL && job->cwd[0] != '\0') {
        if (fci_path_join(scan_base, sizeof(scan_base), p->workspace_root, job->cwd) != FCI_OK) {
            *out_unavailable = true;
            *out_reason = iscan_strdup("job cwd path is too long for dependency scanning; "
                                       "FastCi marks the action key uncacheable");
            return;
        }
    } else {
        (void)snprintf(scan_base, sizeof(scan_base), "%s", p->workspace_root);
    }

    fci_dep_scan_c_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.use_env_includes = true;
    copts.relative_base    = scan_base;

    fci_dep_scan_result_t dres;
    memset(&dres, 0, sizeof(dres));
    fci_err_t derr;
    fci_err_clear(&derr);
    fci_status_t st = fci_dep_scan_ex(job->scan_deps_lang, p->workspace_root,
                                      job->scan_c_deps, job->scan_c_deps_count,
                                      job->include_dirs, job->include_dirs_count,
                                      &copts, NULL, false, &dres, &derr);
    if (st == FCI_ERR_LIMIT) {
        *out_unavailable = true;
        *out_reason = iscan_strdup("dependency scan hit FastCi resource limits; the "
                                   "scheduler marks the job's action key uncacheable");
        fci_dep_scan_result_free(&dres);
        return;
    }
    if (st != FCI_OK) {
        *out_unavailable = true;
        *out_reason = iscan_fmt("dependency scan failed for scan_deps (%s); FastCi "
                                "cannot compute a cache key for this job",
                                derr.msg[0] != '\0' ? derr.msg : "unknown error");
        fci_dep_scan_result_free(&dres);
        return;
    }
    if (dres.has_time_macros) {
        *out_unavailable = true;
        *out_reason = iscan_strdup("dependency scan found __DATE__/__TIME__/__TIMESTAMP__ "
                                   "macros; output is non-deterministic so FastCi marks "
                                   "the job uncacheable");
    } else if (dres.has_computed_include) {
        *out_unavailable = true;
        *out_reason = iscan_strdup("dependency scan found computed #include/import "
                                   "operands; FastCi marks the job uncacheable to avoid "
                                   "stale cache hits");
    } else if (dres.rust_env_opaque) {
        *out_unavailable = true;
        *out_reason = iscan_strdup("dependency scan found a computed env!/include! "
                                   "operand; FastCi marks the job uncacheable");
    } else if (dres.has_opaque_dep) {
        *out_unavailable = true;
        *out_reason = iscan_strdup("dependency scan found an opaque dependency form; "
                                   "FastCi marks the job uncacheable");
    } else if (dres.unresolved_asm_include) {
        *out_unavailable = true;
        *out_reason = iscan_strdup("dependency scan found an unresolved assembly include; "
                                   "FastCi marks the job uncacheable");
    } else if (dres.has_asm_file_directive) {
        *out_unavailable = true;
        *out_reason = iscan_strdup("source contains inline .incbin/.include directives; "
                                   "FastCi marks the job uncacheable");
    } else if (dres.has_import_directive) {
        *out_unavailable = true;
        *out_reason = iscan_strdup("source uses MSVC #import (side outputs are not "
                                   "modeled); FastCi marks the job uncacheable");
    } else {
        *out_ok_note = iscan_strdup("scan_deps dependency graph is statically analyzable "
                                    "(no time macros, opaque deps, computed includes, or "
                                    "unresolved includes)");
    }
    fci_dep_scan_result_free(&dres);
}

static fci_status_t iscan_analyze_manifest(const char *workspace_root,
                                           const char *manifest_full,
                                           const char *manifest_display,
                                           fci_init_report_t *r,
                                           char **out_cache_dir,
                                           fci_err_t *err) {
    fci_pipeline_t p;
    memset(&p, 0, sizeof(p));
    fci_status_t st = fci_manifest_load(manifest_full, workspace_root, &p, err);
    if (st != FCI_OK) {
        return st;
    }
    if (out_cache_dir != NULL) {
        *out_cache_dir = (p.cache_dir != NULL && p.cache_dir[0] != '\0')
                             ? iscan_strdup(p.cache_dir)
                             : NULL;
    }
    size_t njobs = p.job_count;
    iscan_job_analysis_t *ana = NULL;
    if (njobs > 0U) {
        ana = (iscan_job_analysis_t *)calloc(njobs, sizeof(*ana));
        if (ana == NULL) {
            fci_pipeline_destroy(&p);
            return fci_err_set(err, FCI_ERR_NOMEM, "out of memory analyzing manifest jobs");
        }
    }

    /* Process in topological order so action-key propagation matches scheduler. */
    for (size_t oi = 0U; oi < njobs; ++oi) {
        uint32_t idx = (p.topo_order != NULL) ? p.topo_order[oi] : (uint32_t)oi;
        if ((size_t)idx >= njobs) continue;
        const fci_job_t *job = &p.jobs[idx];
        bool unavailable = false;
        char *unavail_reason = NULL;
        char *scan_ok_note = NULL;

        /* Dependencies are hashed before scan_deps/outputs/inputs in compute_action_key;
         * a dependency without an action key propagates uncacheability downstream. */
        for (size_t d = 0U; d < job->dep_count && !unavailable; ++d) {
            uint32_t dep = job->dep_indices[d];
            if ((size_t)dep < njobs && ana[dep].action_unavailable) {
                unavailable = true;
                unavail_reason = iscan_fmt(
                    "upstream dependency '%s' has no usable action key (%s); FastCi "
                    "cannot cache downstream jobs of an uncacheable action",
                    p.jobs[dep].id != NULL ? p.jobs[dep].id : "?",
                    ana[dep].reason != NULL ? ana[dep].reason : "uncacheable dependency");
            }
        }
        if (!unavailable) {
            bool scan_unavail = false;
            char *scan_reason = NULL;
            char *scan_ok = NULL;
            iscan_analyze_scan_deps(&p, job, &scan_unavail, &scan_reason, &scan_ok);
            if (scan_unavail) {
                unavailable = true;
                unavail_reason = scan_reason;
                scan_reason = NULL;
            } else {
                scan_ok_note = scan_ok;
            }
            free(scan_reason);
        }

        ana[idx].action_unavailable = unavailable;
        if (unavailable) {
            ana[idx].cacheable = false;
            ana[idx].reason = unavail_reason;
        } else if (!job->cacheable) {
            bool annotations = job->inputs_count > 0U || job->critical_inputs_count > 0U ||
                               job->outputs_count > 0U || job->scan_c_deps_count > 0U;
            if (annotations) {
                ana[idx].reason = iscan_strdup(
                    "explicit \"cache\": false in manifest disables caching for this job");
            } else {
                ana[idx].reason = iscan_strdup(
                    "no inputs, outputs, critical_inputs, or scan_deps declared; FastCi "
                    "manifest parser marks jobs without cacheable inputs/outputs as "
                    "uncacheable");
            }
            ana[idx].cacheable = false;
            free(scan_ok_note);
        } else {
            ana[idx].cacheable = true;
            char tool[64];
            iscan_job_first_tool(job, tool, sizeof(tool));
            const char *tool_note = iscan_compiler_cache_note(tool);
            ana[idx].reason = iscan_build_manifest_reason(job, scan_ok_note, tool_note);
            free(scan_ok_note);
            if (ana[idx].reason == NULL) {
                free(unavail_reason);
                for (size_t k = 0U; k < njobs; ++k) free(ana[k].reason);
                free(ana);
                fci_pipeline_destroy(&p);
                return fci_err_set(err, FCI_ERR_NOMEM, "out of memory building step reasons");
            }
        }
    }

    r->steps = (fci_init_step_t *)calloc(njobs > 0U ? njobs : 1U, sizeof(*r->steps));
    if (r->steps == NULL) {
        for (size_t k = 0U; k < njobs; ++k) free(ana[k].reason);
        free(ana);
        fci_pipeline_destroy(&p);
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory building manifest steps");
    }
    r->step_count = 0U;
    r->cacheable_steps = 0U;
    r->uncacheable_steps = 0U;
    for (size_t i = 0U; i < njobs; ++i) {
        const fci_job_t *job = &p.jobs[i];
        fci_init_step_t *step = &r->steps[r->step_count];
        memset(step, 0, sizeof(*step));
        step->id = iscan_strdup(job->id != NULL ? job->id : "");
        step->command = iscan_join_argv(job);
        step->source = iscan_strdup("manifest");
        step->cacheable = ana[i].cacheable;
        step->reason = ana[i].reason != NULL ? ana[i].reason : iscan_strdup("");
        ana[i].reason = NULL;
        step->inputs_count = job->inputs_count + job->critical_inputs_count;
        step->outputs_count = job->outputs_count;
        step->has_scan_deps = job->scan_c_deps_count > 0U;
        if (step->id == NULL || step->command == NULL || step->source == NULL ||
            step->reason == NULL) {
            for (size_t k = 0U; k < njobs; ++k) free(ana[k].reason);
            free(ana);
            fci_pipeline_destroy(&p);
            return fci_err_set(err, FCI_ERR_NOMEM, "out of memory building manifest steps");
        }
        if (step->cacheable) r->cacheable_steps++;
        else r->uncacheable_steps++;
        r->step_count++;
    }
    free(ana);
    fci_pipeline_destroy(&p);

    free(r->manifest_path);
    r->manifest_path = iscan_strdup(manifest_display != NULL ? manifest_display : "");
    if (r->manifest_path == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory recording manifest path");
    }
    r->manifest_present = true;
    return FCI_OK;
}

static bool iscan_fill_steps_from_generated(iscan_ctx_t *ctx) {
    fci_init_report_t *r = ctx->r;
    size_t n = r->manifest_job_count;
    r->steps = (fci_init_step_t *)calloc(n > 0U ? n : 1U, sizeof(*r->steps));
    if (r->steps == NULL) return false;
    r->step_count = 0U;
    r->cacheable_steps = 0U;
    r->uncacheable_steps = 0U;
    for (size_t i = 0U; i < n; ++i) {
        const fci_init_job_t *j = &r->manifest_jobs[i];
        fci_init_step_t *st = &r->steps[r->step_count];
        memset(st, 0, sizeof(*st));
        st->id        = iscan_strdup(j->id != NULL ? j->id : "");
        st->command   = iscan_strdup(j->shell != NULL ? j->shell : "");
        st->source    = iscan_strdup("suggested");
        st->cacheable = iscan_job_cacheable(j);
        const char *reason = (i < ctx->job_reason_count) ? ctx->job_reasons[i] : "";
        st->reason    = iscan_strdup(reason != NULL ? reason : "");
        st->inputs_count = j->input_count;
        st->outputs_count = j->output_count;
        st->has_scan_deps = j->scan_dep_count > 0U;
        if (st->id == NULL || st->command == NULL || st->source == NULL ||
            st->reason == NULL) {
            return false;
        }
        if (st->cacheable) r->cacheable_steps++;
        else r->uncacheable_steps++;
        r->step_count++;
    }
    return true;
}

/* ---- public scan entry point ---- */

fci_status_t fci_init_scan(const char *workspace_root,
                           const char *manifest_path,
                           bool analyze_existing_manifest,
                           fci_init_report_t *out,
                           fci_err_t *err) {
    if (out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid init scan arguments");
    }
    memset(out, 0, sizeof(*out));
    if (workspace_root == NULL || workspace_root[0] == '\0') {
        return fci_err_set(err, FCI_ERR_INVAL, "workspace root is empty");
    }
    out->workspace_root = iscan_strdup(workspace_root);
    if (out->workspace_root == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory");
    }
    fci_stat_t rst;
    if (fci_stat(workspace_root, &rst) != FCI_OK || !rst.exists) {
        iscan_report_clear(out);
        return fci_err_set(err, FCI_ERR_NOTFOUND, "workspace root not found: %s",
                           workspace_root);
    }
    if (!rst.is_dir) {
        iscan_report_clear(out);
        return fci_err_set(err, FCI_ERR_INVAL, "workspace root is not a directory: %s",
                           workspace_root);
    }
    if (!iscan_root_readable(workspace_root)) {
        iscan_report_clear(out);
        return fci_err_set(err, FCI_ERR_IO, "workspace root is not readable: %s",
                           workspace_root);
    }

    char manifest_full[FCI_MAX_PATH];
    const char *manifest_display = NULL;
    if (manifest_path != NULL && manifest_path[0] != '\0') {
        fci_stat_t mst;
        fci_err_clear(err);
        if (fci_stat(manifest_path, &mst) != FCI_OK || !mst.exists) {
            /* Allow an explicit manifest path relative to the workspace root. */
            char joined[FCI_MAX_PATH];
            if (fci_path_join(joined, sizeof(joined), workspace_root, manifest_path) == FCI_OK &&
                fci_stat(joined, &mst) == FCI_OK && mst.exists) {
                (void)snprintf(manifest_full, sizeof(manifest_full), "%s", joined);
                manifest_display = manifest_path;
            } else {
                iscan_report_clear(out);
                return fci_err_set(err, FCI_ERR_NOTFOUND, "manifest not found: %s",
                                   manifest_path);
            }
        } else {
            (void)snprintf(manifest_full, sizeof(manifest_full), "%s", manifest_path);
            manifest_display = manifest_path;
        }
        if (mst.is_dir) {
            iscan_report_clear(out);
            return fci_err_set(err, FCI_ERR_INVAL, "manifest path is not a file: %s",
                               manifest_path);
        }
    } else if (analyze_existing_manifest) {
        char cand[FCI_MAX_PATH];
        if (fci_path_join(cand, sizeof(cand), workspace_root, "fastci.json") != FCI_OK) {
            iscan_report_clear(out);
            return fci_err_set(err, FCI_ERR_LIMIT, "workspace path too long");
        }
        fci_stat_t mst;
        if (fci_stat(cand, &mst) == FCI_OK && mst.exists && !mst.is_dir) {
            (void)snprintf(manifest_full, sizeof(manifest_full), "%s", cand);
            manifest_display = "fastci.json";
        }
    }
    bool load_manifest = (manifest_display != NULL);

    fci_str_list_t files;
    memset(&files, 0, sizeof(files));
    fci_status_t st = fci_walk_files(workspace_root, true, &files, err);
    if (st != FCI_OK) {
        fci_str_list_free(&files);
        iscan_report_clear(out);
        return st;
    }
    fci_str_list_sort(&files);

    iscan_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.root = workspace_root;
    ctx.r = out;
    ctx.files = &files;

    if (!iscan_generate_suggestions(&ctx)) {
        iscan_ctx_cleanup(&ctx);
        fci_str_list_free(&files);
        iscan_report_clear(out);
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory generating init suggestions");
    }
    iscan_count_workspace(workspace_root, &files, out);
    fci_str_list_free(&files);

    if (load_manifest) {
        char *cache_dir = NULL;
        st = iscan_analyze_manifest(workspace_root, manifest_full, manifest_display,
                                    out, &cache_dir, err);
        if (st != FCI_OK) {
            iscan_ctx_cleanup(&ctx);
            free(cache_dir);
            iscan_report_clear(out);
            return st;
        }
        iscan_read_existing_stats(workspace_root, cache_dir, out);
        free(cache_dir);
    } else {
        if (!iscan_fill_steps_from_generated(&ctx)) {
            iscan_ctx_cleanup(&ctx);
            iscan_report_clear(out);
            return fci_err_set(err, FCI_ERR_NOMEM, "out of memory materializing init steps");
        }
        iscan_read_existing_stats(workspace_root, NULL, out);
    }
    iscan_ctx_cleanup(&ctx);

    if (!iscan_compute_estimate(out)) {
        iscan_report_clear(out);
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory computing init estimate");
    }
    return FCI_OK;
}

/* ---- JSON serialization ---- */

static bool iscan_json_set_checked(JsonValue *obj, JsonArena *ja, const char *key,
                                   JsonValue *val) {
    return val != NULL && json_obj_setz(obj, ja, key, val) == JSON_OK;
}

static JsonValue *iscan_str_array_json(JsonArena *ja, const fci_str_list_t *list) {
    JsonValue *arr = json_make_array(ja);
    if (arr == NULL) return NULL;
    for (size_t i = 0U; i < list->count; ++i) {
        JsonValue *s = json_make_stringz(ja, list->paths[i]);
        if (s == NULL || json_arr_push(arr, ja, s) != JSON_OK) return NULL;
    }
    return arr;
}

fci_status_t fci_init_report_to_json(const fci_init_report_t *report,
                                     char **out_json, size_t *out_len,
                                     fci_err_t *err) {
    if (report == NULL || out_json == NULL || out_len == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid init report JSON arguments");
    }
    *out_json = NULL;
    *out_len = 0U;
    JsonArena *ja = json_arena_create(NULL, 32U * 1024U);
    if (ja == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory serializing init report");
    }
    JsonValue *root = json_make_object(ja);
    if (root == NULL) {
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory serializing init report");
    }
    bool ok = true;
    ok = ok && iscan_json_set_checked(root, ja, "version", json_make_stringz(ja, "1"));
    ok = ok && iscan_json_set_checked(
                   root, ja, "workspace",
                   json_make_stringz(ja, report->workspace_root != NULL
                                            ? report->workspace_root : ""));

    JsonValue *manifest = json_make_object(ja);
    ok = ok && manifest != NULL;
    if (ok) {
        ok = ok && iscan_json_set_checked(manifest, ja, "present",
                                           json_make_bool(ja, report->manifest_present));
        ok = ok && iscan_json_set_checked(
                       manifest, ja, "path",
                       report->manifest_present && report->manifest_path != NULL
                           ? json_make_stringz(ja, report->manifest_path)
                           : json_make_null(ja));
        ok = ok && iscan_json_set_checked(root, ja, "manifest", manifest);
    }

    JsonValue *detected = json_make_object(ja);
    ok = ok && detected != NULL;
    if (ok) {
        JsonValue *ecos = iscan_str_array_json(ja, &report->ecosystems);
        JsonValue *files = iscan_str_array_json(ja, &report->files);
        ok = ok && ecos != NULL && files != NULL;
        ok = ok && iscan_json_set_checked(detected, ja, "ecosystems", ecos);
        ok = ok && iscan_json_set_checked(detected, ja, "files", files);
        ok = ok && iscan_json_set_checked(root, ja, "detected", detected);
    }

    JsonValue *stats = json_make_object(ja);
    ok = ok && stats != NULL;
    if (ok) {
        ok = ok && iscan_json_set_checked(stats, ja, "source_files",
                                           json_make_int(ja, (int64_t)report->source_files));
        ok = ok && iscan_json_set_checked(stats, ja, "source_bytes",
                                           json_make_int(ja, (int64_t)report->source_bytes));
        ok = ok && iscan_json_set_checked(stats, ja, "workspace_files",
                                           json_make_int(ja, (int64_t)report->workspace_files));
        ok = ok && iscan_json_set_checked(stats, ja, "workspace_bytes",
                                           json_make_int(ja, (int64_t)report->workspace_bytes));
        ok = ok && iscan_json_set_checked(stats, ja, "build_files",
                                           json_make_int(ja, (int64_t)report->build_files));
        JsonValue *ex = json_make_object(ja);
        ok = ok && ex != NULL;
        if (ok) {
            ok = ok && iscan_json_set_checked(
                           ex, ja, "available",
                           json_make_bool(ja, report->existing_stats_available));
            ok = ok && iscan_json_set_checked(ex, ja, "calls",
                                               json_make_int(ja, (int64_t)report->stats_calls));
            ok = ok && iscan_json_set_checked(ex, ja, "hits",
                                               json_make_int(ja, (int64_t)report->stats_hits));
            ok = ok && iscan_json_set_checked(ex, ja, "misses",
                                               json_make_int(ja, (int64_t)report->stats_misses));
            ok = ok && iscan_json_set_checked(
                           ex, ja, "uncacheable",
                           json_make_int(ja, (int64_t)report->stats_uncacheable));
            ok = ok && iscan_json_set_checked(
                           ex, ja, "miss_compile_ms",
                           json_make_int(ja, (int64_t)report->stats_miss_compile_ms));
            ok = ok && iscan_json_set_checked(
                           ex, ja, "uncacheable_compile_ms",
                           json_make_int(ja, (int64_t)report->stats_uncacheable_compile_ms));
            ok = ok && iscan_json_set_checked(stats, ja, "existing_fastci_stats", ex);
        }
        ok = ok && iscan_json_set_checked(root, ja, "stats", stats);
    }

    JsonValue *steps = json_make_array(ja);
    ok = ok && steps != NULL;
    if (ok) {
        for (size_t i = 0U; i < report->step_count; ++i) {
            const fci_init_step_t *st = &report->steps[i];
            JsonValue *so = json_make_object(ja);
            if (so == NULL) {
                ok = false;
                break;
            }
            ok = ok && iscan_json_set_checked(
                           so, ja, "id",
                           json_make_stringz(ja, st->id != NULL ? st->id : ""));
            ok = ok && iscan_json_set_checked(
                           so, ja, "source",
                           json_make_stringz(ja, st->source != NULL ? st->source : ""));
            ok = ok && iscan_json_set_checked(
                           so, ja, "command",
                           json_make_stringz(ja, st->command != NULL ? st->command : ""));
            ok = ok && iscan_json_set_checked(so, ja, "cacheable",
                                               json_make_bool(ja, st->cacheable));
            ok = ok && iscan_json_set_checked(
                           so, ja, "reason",
                           json_make_stringz(ja, st->reason != NULL ? st->reason : ""));
            ok = ok && iscan_json_set_checked(
                           so, ja, "inputs",
                           json_make_int(ja, (int64_t)st->inputs_count));
            ok = ok && iscan_json_set_checked(
                           so, ja, "outputs",
                           json_make_int(ja, (int64_t)st->outputs_count));
            ok = ok && iscan_json_set_checked(so, ja, "scan_deps",
                                               json_make_bool(ja, st->has_scan_deps));
            if (!ok || json_arr_push(steps, ja, so) != JSON_OK) {
                ok = false;
                break;
            }
        }
    }
    if (ok) {
        ok = ok && iscan_json_set_checked(root, ja, "steps", steps);
    }
    ok = ok && iscan_json_set_checked(root, ja, "cacheable_steps",
                                       json_make_int(ja, (int64_t)report->cacheable_steps));
    ok = ok && iscan_json_set_checked(root, ja, "uncacheable_steps",
                                       json_make_int(ja, (int64_t)report->uncacheable_steps));

    JsonValue *estimate = json_make_object(ja);
    ok = ok && estimate != NULL;
    if (ok) {
        ok = ok && iscan_json_set_checked(estimate, ja, "method",
                                           json_make_stringz(ja, "heuristic-v1"));
        ok = ok && iscan_json_set_checked(estimate, ja, "saved_ms_low",
                                           json_make_int(ja, (int64_t)report->saved_ms_low));
        ok = ok && iscan_json_set_checked(estimate, ja, "saved_ms_high",
                                           json_make_int(ja, (int64_t)report->saved_ms_high));
        ok = ok && iscan_json_set_checked(
                       estimate, ja, "confidence",
                       json_make_stringz(ja, report->confidence != NULL
                                                ? report->confidence : "low"));
        ok = ok && iscan_json_set_checked(
                       estimate, ja, "basis",
                       json_make_stringz(ja, report->basis != NULL ? report->basis : ""));
        ok = ok && iscan_json_set_checked(root, ja, "estimate", estimate);
    }

    if (!ok) {
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_NOMEM, "failed to build init report JSON");
    }

    JsonWriteOpts wopts;
    memset(&wopts, 0, sizeof(wopts));
    wopts.pretty      = true;
    wopts.indent      = 2U;
    wopts.trailing_nl = true;
    char  *arena_text = NULL;
    size_t arena_len = 0U;
    if (json_write_arena(root, ja, &arena_text, &arena_len, &wopts) != JSON_OK ||
        arena_text == NULL) {
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_IO, "failed to serialize init report JSON");
    }
    char *copy = (char *)malloc(arena_len + 1U);
    if (copy == NULL) {
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory serializing init report");
    }
    memcpy(copy, arena_text, arena_len);
    copy[arena_len] = '\0';
    json_arena_destroy(ja);
    *out_json = copy;
    *out_len  = arena_len;
    return FCI_OK;
}

static JsonValue *iscan_json_str_array_from(char *const *items, size_t count,
                                            JsonArena *ja) {
    JsonValue *arr = json_make_array(ja);
    if (arr == NULL) return NULL;
    for (size_t i = 0U; i < count; ++i) {
        JsonValue *s = json_make_stringz(ja, items[i] != NULL ? items[i] : "");
        if (s == NULL || json_arr_push(arr, ja, s) != JSON_OK) return NULL;
    }
    return arr;
}

fci_status_t fci_init_manifest_json(const fci_init_report_t *report,
                                    char **out_json, size_t *out_len,
                                    fci_err_t *err) {
    if (report == NULL || out_json == NULL || out_len == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid init manifest JSON arguments");
    }
    *out_json = NULL;
    *out_len = 0U;
    JsonArena *ja = json_arena_create(NULL, 32U * 1024U);
    if (ja == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory serializing manifest");
    }
    JsonValue *root = json_make_object(ja);
    bool ok = root != NULL;
    ok = ok && iscan_json_set_checked(root, ja, "version", json_make_stringz(ja, "1"));
    ok = ok && iscan_json_set_checked(root, ja, "name",
                                       json_make_stringz(ja, "fastci-pipeline"));
    /* cache_dir is intentionally omitted so the default (.fastci/cache) can be
     * overridden by FASTCI_CACHE_DIR / --cache-dir on CI runners while the
     * hybrid compiler launcher shares the same CAS root. */
    JsonValue *jobs = json_make_array(ja);
    ok = ok && jobs != NULL;
    if (ok) {
        size_t count = report->manifest_job_count;
        if (count == 0U) {
            JsonValue *j = json_make_object(ja);
            ok = ok && j != NULL;
            if (ok) {
                ok = ok && iscan_json_set_checked(j, ja, "id",
                                                   json_make_stringz(ja, "hello"));
                ok = ok && iscan_json_set_checked(
                               j, ja, "shell", json_make_stringz(ja, "echo FastCi ready"));
                ok = ok && json_arr_push(jobs, ja, j) == JSON_OK;
            }
        }
        for (size_t i = 0U; ok && i < count; ++i) {
            const fci_init_job_t *job = &report->manifest_jobs[i];
            JsonValue *jo = json_make_object(ja);
            if (jo == NULL) {
                ok = false;
                break;
            }
            ok = ok && iscan_json_set_checked(
                           jo, ja, "id",
                           json_make_stringz(ja, job->id != NULL ? job->id : ""));
            ok = ok && iscan_json_set_checked(
                           jo, ja, "shell",
                           json_make_stringz(ja, job->shell != NULL ? job->shell : ""));
            if (ok && job->needs != NULL && job->needs[0] != '\0') {
                JsonValue *deps = json_make_array(ja);
                ok = ok && deps != NULL;
                if (ok) {
                    ok = ok && json_arr_push(deps, ja,
                                             json_make_stringz(ja, job->needs)) == JSON_OK;
                    ok = ok && iscan_json_set_checked(jo, ja, "needs", deps);
                }
            }
            if (ok && job->input_count > 0U) {
                JsonValue *arr = iscan_json_str_array_from(job->inputs, job->input_count, ja);
                ok = ok && arr != NULL;
                ok = ok && iscan_json_set_checked(jo, ja, "inputs", arr);
            }
            if (ok && job->output_count > 0U) {
                JsonValue *arr = iscan_json_str_array_from(job->outputs, job->output_count, ja);
                ok = ok && arr != NULL;
                ok = ok && iscan_json_set_checked(jo, ja, "outputs", arr);
            }
            if (ok && job->scan_dep_count > 0U) {
                JsonValue *arr = iscan_json_str_array_from(job->scan_deps,
                                                           job->scan_dep_count, ja);
                ok = ok && arr != NULL;
                ok = ok && iscan_json_set_checked(jo, ja, "scan_deps", arr);
            }
            if (ok && job->lang != NULL && job->lang[0] != '\0') {
                ok = ok && iscan_json_set_checked(jo, ja, "lang",
                                                   json_make_stringz(ja, job->lang));
            }
            if (ok && job->search_dir_count > 0U) {
                JsonValue *arr = iscan_json_str_array_from(job->search_dirs,
                                                           job->search_dir_count, ja);
                ok = ok && arr != NULL;
                ok = ok && iscan_json_set_checked(jo, ja, "search_dirs", arr);
            }
            if (ok && job->env_count > 0U) {
                JsonValue *eo = json_make_object(ja);
                ok = ok && eo != NULL;
                for (size_t e = 0U; ok && e < job->env_count; ++e) {
                    ok = ok && iscan_json_set_checked(
                                   eo, ja, job->env_keys[e],
                                   json_make_stringz(ja, job->env_vals[e]));
                }
                ok = ok && iscan_json_set_checked(jo, ja, "env", eo);
            }
            if (!ok || json_arr_push(jobs, ja, jo) != JSON_OK) {
                ok = false;
                break;
            }
        }
        ok = ok && iscan_json_set_checked(root, ja, "jobs", jobs);
    }
    if (!ok) {
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_NOMEM, "failed to build manifest JSON");
    }
    JsonWriteOpts wopts;
    memset(&wopts, 0, sizeof(wopts));
    wopts.pretty      = true;
    wopts.indent      = 2U;
    wopts.trailing_nl = true;
    char  *arena_text = NULL;
    size_t arena_len = 0U;
    if (json_write_arena(root, ja, &arena_text, &arena_len, &wopts) != JSON_OK ||
        arena_text == NULL) {
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_IO, "failed to serialize manifest JSON");
    }
    char *copy = (char *)malloc(arena_len + 1U);
    if (copy == NULL) {
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory serializing manifest");
    }
    memcpy(copy, arena_text, arena_len);
    copy[arena_len] = '\0';
    json_arena_destroy(ja);
    *out_json = copy;
    *out_len  = arena_len;
    return FCI_OK;
}

/* ---- human output ---- */

static void iscan_print_ms_range(FILE *out, uint64_t low_ms, uint64_t high_ms) {
    uint64_t lo_s = low_ms / 1000ULL;
    uint64_t lo_t = (low_ms % 1000ULL) / 100ULL;
    uint64_t hi_s = high_ms / 1000ULL;
    uint64_t hi_t = (high_ms % 1000ULL) / 100ULL;
    fprintf(out, "%llu.%llu-%llu.%llu s",
            (unsigned long long)lo_s, (unsigned long long)lo_t,
            (unsigned long long)hi_s, (unsigned long long)hi_t);
}

void fci_init_report_print_human(FILE *out, const fci_init_report_t *report) {
    if (out == NULL || report == NULL) return;
    fprintf(out, "Detected ecosystems:");
    if (report->ecosystems.count == 0U) {
        fprintf(out, " none\n");
    } else {
        for (size_t i = 0U; i < report->ecosystems.count; ++i) {
            fprintf(out, "%s%s", i == 0U ? " " : ", ", report->ecosystems.paths[i]);
        }
        fprintf(out, "\n");
    }
    fprintf(out, "Detected project files (%zu):\n", report->files.count);
    if (report->files.count == 0U) {
        fprintf(out, "  (none)\n");
    } else {
        for (size_t i = 0U; i < report->files.count; ++i) {
            fprintf(out, "  - %s\n", report->files.paths[i]);
        }
    }
    fprintf(out, "Suggested steps (%zu cacheable, %zu uncacheable):\n",
            report->cacheable_steps, report->uncacheable_steps);
    if (report->step_count == 0U) {
        fprintf(out, "  (none)\n");
    } else {
        for (size_t i = 0U; i < report->step_count; ++i) {
            const fci_init_step_t *st = &report->steps[i];
            fprintf(out, "  [%s] %s\n",
                    st->cacheable ? "cacheable" : "uncacheable",
                    st->id != NULL ? st->id : "");
            fprintf(out, "    command: %s\n",
                    st->command != NULL ? st->command : "");
            fprintf(out, "    reason: %s\n",
                    st->reason != NULL ? st->reason : "");
        }
    }
    fprintf(out, "Impact estimate (heuristic, not a benchmark):\n");
    fprintf(out, "  estimated per-run time saved: ");
    iscan_print_ms_range(out, report->saved_ms_low, report->saved_ms_high);
    fprintf(out, "\n");
    fprintf(out, "  confidence: %s\n",
            report->confidence != NULL ? report->confidence : "low");
    fprintf(out, "  basis: %s\n", report->basis != NULL ? report->basis : "");
}
