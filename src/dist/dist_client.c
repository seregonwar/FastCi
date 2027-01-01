/* FastCi - distributed compilation client.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#if !defined(_WIN32) && !defined(_WIN64)
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif
#endif

#include "fastci/dist_client.h"
#include "fastci/cas.h"
#include "fastci/dep_scan.h"
#include "fastci/dist_archive.h"
#include "fastci/dist_http.h"
#include "fastci/dist_worker.h"
#include "fastci/hash.h"
#include "fastci/os.h"
#include "fastci/remote_cas.h"

#include "fastci/ccache.h"
#include "json_pal.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    DC_MAX_INPUT_BYTES = 64U * 1024U * 1024U,
    DC_MAX_OBJECT_BYTES = 256U * 1024U * 1024U,
    DC_PP_TIMEOUT_MS = 30000U,
    DC_DEFAULT_TOTAL_MS = 30000U,
    DC_DEFAULT_JOB_MS = 120000U,
    DC_DEFAULT_HTTP_MS = 5000U
};

static bool dc_starts(const char *s, const char *pfx) {
    if (s == NULL || pfx == NULL) return false;
    while (*pfx != '\0') {
        if (*s != *pfx) return false;
        ++s;
        ++pfx;
    }
    return true;
}

static void dc_base_lower(const char *path, char out[64]) {
    out[0] = '\0';
    if (path == NULL) return;
    const char *base = path;
    for (const char *p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    size_t n = strlen(base);
    if (n >= 64U) n = 63U;
    for (size_t i = 0U; i < n; ++i) {
        out[i] = (char)tolower((unsigned char)base[i]);
    }
    out[n] = '\0';
    if (n > 4U && strcmp(out + n - 4U, ".exe") == 0) {
        out[n - 4U] = '\0';
    }
}

static bool dc_is_cpp_driver(const char *path) {
    if (path == NULL) return false;
    const char *base = path;
    for (const char *p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    return strstr(base, "++") != NULL || dc_starts(base, "clang++") ||
           dc_starts(base, "g++") || dc_starts(base, "c++");
}

static bool dc_is_msvc_driver(const char *path) {
    if (path == NULL || path[0] == '\0') return false;
    char low[64];
    dc_base_lower(path, low);
    return strcmp(low, "cl") == 0 || strcmp(low, "clang-cl") == 0 ||
           strcmp(low, "fake_cl") == 0;
}

static bool dc_is_rustc_driver(const char *path) {
    if (path == NULL || path[0] == '\0') return false;
    char low[64];
    dc_base_lower(path, low);
    return strcmp(low, "rustc") == 0 || dc_starts(low, "fake_rustc");
}

static bool dc_lang_valid(const char *lang) {
    return lang != NULL &&
           (strcmp(lang, "c") == 0 || strcmp(lang, "c++") == 0 ||
            strcmp(lang, "msvc-c") == 0 || strcmp(lang, "msvc-c++") == 0 ||
            strcmp(lang, "rust") == 0);
}

static bool dc_lang_is_msvc(const char *lang) {
    return lang != NULL &&
           (strcmp(lang, "msvc-c") == 0 || strcmp(lang, "msvc-c++") == 0);
}

static bool dc_lang_is_rust(const char *lang) {
    return lang != NULL && strcmp(lang, "rust") == 0;
}

const char *fci_dist_client_lang(const char *compiler, const char *src_file) {
    bool is_rustc = dc_is_rustc_driver(compiler);
    bool is_msvc  = dc_is_msvc_driver(compiler);
    if (src_file != NULL) {
        size_t n = strlen(src_file);
        if (n >= 3U && strcmp(src_file + n - 3U, ".rs") == 0) {
            return "rust";
        }
        if (is_rustc) return NULL;
        if (n >= 4U && (strcmp(src_file + n - 4U, ".cpp") == 0 ||
                        strcmp(src_file + n - 4U, ".cxx") == 0 ||
                        strcmp(src_file + n - 4U, ".c++") == 0)) {
            return is_msvc ? "msvc-c++" : "c++";
        }
        // lgtm[cpp/user-controlled-bypass] -- language selection, not authentication
        if (n >= 3U && (strcmp(src_file + n - 3U, ".cc") == 0 ||
                        strcmp(src_file + n - 3U, ".CC") == 0 ||
                        strcmp(src_file + n - 3U, ".cp") == 0 ||
                        strcmp(src_file + n - 3U, ".ii") == 0)) {
            return is_msvc ? "msvc-c++" : "c++";
        }
        if (n >= 2U && strcmp(src_file + n - 2U, ".C") == 0) {
            return is_msvc ? "msvc-c++" : "c++";
        }
        if (n >= 2U && (strcmp(src_file + n - 2U, ".c") == 0 ||
                        strcmp(src_file + n - 2U, ".i") == 0)) {
            if (is_msvc) return "msvc-c";
            return dc_is_cpp_driver(compiler) ? "c++" : "c";
        }
        return NULL; /* Objective-C/C++, CUDA, headers, ... fall back locally */
    }
    if (is_rustc) return "rust";
    if (is_msvc) return "msvc-c";
    return dc_is_cpp_driver(compiler) ? "c++" : "c";
}

static bool dc_preproc_skip(const char *a, bool *skip_next) {
    *skip_next = false;
    if (strcmp(a, "-c") == 0 || strcmp(a, "-S") == 0 || strcmp(a, "-E") == 0 ||
        strcmp(a, "-M") == 0 || strcmp(a, "-MM") == 0 ||
        strcmp(a, "-MD") == 0 || strcmp(a, "-MMD") == 0 ||
        strcmp(a, "-MG") == 0 || strcmp(a, "-MP") == 0) {
        return true;
    }
    if (strcmp(a, "-o") == 0 || strcmp(a, "-MF") == 0 || strcmp(a, "-MT") == 0 ||
        strcmp(a, "-MQ") == 0 || strcmp(a, "-MJ") == 0) {
        *skip_next = true;
        return true;
    }
    if ((dc_starts(a, "-o") && a[2] != '\0') ||
        (dc_starts(a, "-MF") && a[3] != '\0') ||
        (dc_starts(a, "-MT") && a[3] != '\0') ||
        (dc_starts(a, "-MQ") && a[3] != '\0') ||
        (dc_starts(a, "-MJ") && a[3] != '\0') ||
        (dc_starts(a, "-Fo") && a[3] != '\0') ||
        dc_starts(a, "/Fo") || strcmp(a, "/c") == 0) {
        return true;
    }
    return false;
}

static bool dc_opt_takes_value(const char *a) {
    static const char *const with_value[] = {
        "-I", "-isystem", "-iquote", "-idirafter", "-include", "-imacros",
        "-D", "-U", "-x", "-MF", "-MT", "-MQ", "-MJ", "-o", "--sysroot",
        "-isysroot", "-F", "-iframework"
    };
    for (size_t i = 0U; i < sizeof(with_value) / sizeof(with_value[0]); ++i) {
        if (strcmp(a, with_value[i]) == 0) return true;
    }
    return false;
}

static bool dc_preproc_argv(const char *compiler, const char *const *argv,
                            size_t argc, const char *src_file,
                            const char ***out, size_t *out_count) {
    const char **pp = (const char **)calloc(argc + 8U, sizeof(const char *));
    if (pp == NULL) return false;
    size_t n = 0U;
    pp[n++] = compiler;
    for (size_t i = 1U; i < argc; ++i) {
        const char *a = argv[i];
        bool skip_next = false;
        if (dc_preproc_skip(a, &skip_next)) {
            if (skip_next && i + 1U < argc) i++;
            continue;
        }
        if (dc_opt_takes_value(a)) {
            pp[n++] = a;
            if (i + 1U < argc) pp[n++] = argv[++i];
            continue;
        }
        if (src_file != NULL && strcmp(a, src_file) == 0) continue;
        pp[n++] = a;
    }
    /* Keep preprocessor linemarkers (# <line> "<file>" [flags]) so remote
     * compilation preserves accurate diagnostics, __LINE__/__FILE__, and
     * system-header warning suppression. */
    pp[n++] = "-E";
    pp[n++] = src_file;
    pp[n]   = NULL;
    *out       = pp;
    *out_count = n;
    return true;
}

static bool dc_forward_skip(const char *a, bool *skip_next) {
    *skip_next = false;
    if (dc_opt_takes_value(a)) {
        *skip_next = true;
        return true;
    }
    static const char *const prefixes[] = {
        "-I", "-D", "-U", "-isystem", "-iquote", "-idirafter", "-include",
        "-imacros", "-MF", "-MT", "-MQ", "-MJ", "-o", "--sysroot=", "-isysroot",
        "-Wp,", "-F", "-iframework", "-x"
    };
    for (size_t i = 0U; i < sizeof(prefixes) / sizeof(prefixes[0]); ++i) {
        if (dc_starts(a, prefixes[i]) && a[strlen(prefixes[i])] != '\0') {
            return true;
        }
    }
    if (strcmp(a, "-c") == 0 || strcmp(a, "-S") == 0 || strcmp(a, "-E") == 0 ||
        strcmp(a, "-MD") == 0 || strcmp(a, "-MMD") == 0 || strcmp(a, "-MG") == 0 ||
        strcmp(a, "-MP") == 0) {
        return true;
    }
    if (a[0] == '-' && a[1] == 'M' &&
        (a[2] == '\0' || (a[2] >= 'A' && a[2] <= 'Z'))) {
        return true;
    }
    return false;
}

static bool dc_msvc_preproc_argv(const char *compiler, const char *lang,
                                 const char *const *argv, size_t argc,
                                 const char *src_file,
                                 const char ***out, size_t *out_count) {
    const char **pp = (const char **)calloc(argc + 10U, sizeof(const char *));
    if (pp == NULL) return false;
    size_t n = 0U;
    pp[n++] = compiler;
    pp[n++] = "/nologo";
    for (size_t i = 1U; i < argc; ++i) {
        const char *a = argv[i];
        if (strcmp(a, "/c") == 0 || strcmp(a, "-c") == 0 ||
            strcmp(a, "/E") == 0 || strcmp(a, "-E") == 0 ||
            strcmp(a, "/P") == 0 || strcmp(a, "-P") == 0 ||
            strcmp(a, "/TC") == 0 || strcmp(a, "-TC") == 0 ||
            strcmp(a, "/TP") == 0 || strcmp(a, "-TP") == 0 ||
            strcmp(a, "/nologo") == 0 || strcmp(a, "-nologo") == 0) {
            continue;
        }
        if (strcmp(a, "/Fo") == 0 || strcmp(a, "-Fo") == 0 ||
            strcmp(a, "/Tc") == 0 || strcmp(a, "-Tc") == 0 ||
            strcmp(a, "/Tp") == 0 || strcmp(a, "-Tp") == 0) {
            if (i + 1U < argc) i++;
            continue;
        }
        if (dc_starts(a, "/Fo") || dc_starts(a, "-Fo") ||
            dc_starts(a, "/Tc") || dc_starts(a, "-Tc") ||
            dc_starts(a, "/Tp") || dc_starts(a, "-Tp")) {
            continue;
        }
        if (strcmp(a, "/I") == 0 || strcmp(a, "-I") == 0 ||
            strcmp(a, "/D") == 0 || strcmp(a, "-D") == 0 ||
            strcmp(a, "/U") == 0 || strcmp(a, "-U") == 0) {
            pp[n++] = a;
            if (i + 1U < argc) pp[n++] = argv[++i];
            continue;
        }
        if (src_file != NULL && strcmp(a, src_file) == 0) continue;
        pp[n++] = a;
    }
    pp[n++] = "/E";
    pp[n++] = (lang != NULL && strcmp(lang, "msvc-c++") == 0) ? "/TP" : "/TC";
    pp[n++] = src_file;
    pp[n]   = NULL;
    *out       = pp;
    *out_count = n;
    return true;
}

static bool dc_push_tok(char storage[][FCI_DIST_ARG_CAP],
                        const char *args_out[], size_t args_cap,
                        size_t *count, const char *tok) {
    if (*count >= args_cap || tok == NULL) return false;
    size_t tlen = strlen(tok);
    if (tlen == 0U || tlen >= (size_t)FCI_DIST_ARG_CAP) return false;
    memcpy(storage[*count], tok, tlen + 1U);
    args_out[*count] = storage[*count];
    (*count)++;
    return true;
}

static bool dc_norm_inc_dir(const char *raw, char out[FCI_DIST_ARG_CAP - 4U]) {
    if (raw == NULL || raw[0] == '\0') return false;
    char tmp[FCI_DIST_ARG_CAP];
    size_t n = strlen(raw);
    if (n >= sizeof(tmp)) return false;
    for (size_t i = 0U; i <= n; ++i) {
        tmp[i] = (raw[i] == '\\') ? '/' : raw[i];
    }
    const char *p = tmp;
    while (p[0] == '.' && p[1] == '/') p += 2;
    size_t plen = strlen(p);
    while (plen > 1U && p[plen - 1U] == '/') plen--;
    if (plen == 0U || (plen == 1U && p[0] == '.')) {
        out[0] = '.';
        out[1] = '\0';
        return true;
    }
    char sub[FCI_DIST_ARG_CAP];
    if (plen >= sizeof(sub)) return false;
    memcpy(sub, p, plen);
    sub[plen] = '\0';
    return fci_dist_archive_canonical_path(sub, out, FCI_DIST_ARG_CAP - 4U);
}

bool fci_dist_client_forward_args_for_lang(const char *lang, bool archive_mode,
                                           const char *const *argv, size_t argc,
                                           const char *src_file, const char *obj_file,
                                           char storage[][FCI_DIST_ARG_CAP],
                                           const char *args_out[], size_t args_cap,
                                           size_t *argc_out) {
    if (lang == NULL || argv == NULL || argc == 0U ||
        storage == NULL || args_out == NULL || argc_out == NULL) {
        return false;
    }
    const char *imode = archive_mode ? "archive" : "preproc";
    size_t n = 0U;

    if (dc_lang_is_rust(lang)) {
        if (!archive_mode) return false;
        static const char *const k_rs_eq[] = {
            "--edition", "--crate-type", "--crate-name", "--emit",
            "--cap-lints", "--target", "--cfg"
        };
        for (size_t i = 1U; i < argc; ++i) {
            const char *a = argv[i];
            if ((src_file != NULL && strcmp(a, src_file) == 0) ||
                (obj_file != NULL && strcmp(a, obj_file) == 0)) {
                continue;
            }
            if (strcmp(a, "-o") == 0) {
                if (i + 1U >= argc) return false;
                i++;
                continue;
            }
            if (dc_starts(a, "-o") && a[2] != '\0') continue;

            char combined[FCI_DIST_ARG_CAP];
            const char *tok = a;
            bool matched_two = false;
            for (size_t k = 0U; k < sizeof(k_rs_eq) / sizeof(k_rs_eq[0]); ++k) {
                if (strcmp(a, k_rs_eq[k]) == 0) {
                    if (i + 1U >= argc) return false;
                    int wn = snprintf(combined, sizeof(combined), "%s=%s", a, argv[++i]);
                    if (wn <= 0 || (size_t)wn >= sizeof(combined)) return false;
                    tok = combined;
                    matched_two = true;
                    break;
                }
            }
            if (!matched_two &&
                (strcmp(a, "-C") == 0 || strcmp(a, "-A") == 0 ||
                 strcmp(a, "-W") == 0 || strcmp(a, "-D") == 0 ||
                 strcmp(a, "-F") == 0)) {
                if (i + 1U >= argc) return false;
                int wn = snprintf(combined, sizeof(combined), "%s%s", a, argv[++i]);
                if (wn <= 0 || (size_t)wn >= sizeof(combined)) return false;
                tok = combined;
            }
            if (!fci_dist_worker_arg_safe_ex("rust", "archive", tok)) return false;
            if (!dc_push_tok(storage, args_out, args_cap, &n, tok)) return false;
        }
        *argc_out = n;
        return true;
    }

    if (dc_lang_is_msvc(lang)) {
        for (size_t i = 1U; i < argc; ++i) {
            const char *a = argv[i];
            if ((src_file != NULL && strcmp(a, src_file) == 0) ||
                (obj_file != NULL && strcmp(a, obj_file) == 0)) {
                continue;
            }
            if (strcmp(a, "/c") == 0 || strcmp(a, "-c") == 0 ||
                strcmp(a, "/TC") == 0 || strcmp(a, "-TC") == 0 ||
                strcmp(a, "/TP") == 0 || strcmp(a, "-TP") == 0 ||
                strcmp(a, "/nologo") == 0 || strcmp(a, "-nologo") == 0) {
                continue;
            }
            if (strcmp(a, "/Fo") == 0 || strcmp(a, "-Fo") == 0 ||
                strcmp(a, "/Tc") == 0 || strcmp(a, "-Tc") == 0 ||
                strcmp(a, "/Tp") == 0 || strcmp(a, "-Tp") == 0) {
                if (i + 1U >= argc) return false;
                i++;
                continue;
            }
            if (dc_starts(a, "/Fo") || dc_starts(a, "-Fo") ||
                dc_starts(a, "/Tc") || dc_starts(a, "-Tc") ||
                dc_starts(a, "/Tp") || dc_starts(a, "-Tp")) {
                continue;
            }
            if (strcmp(a, "/I") == 0 || strcmp(a, "-I") == 0 ||
                dc_starts(a, "/I") || dc_starts(a, "-I")) {
                const char *val = (a[2] != '\0') ? (a + 2) : NULL;
                if (val == NULL) {
                    if (i + 1U >= argc) return false;
                    val = argv[++i];
                }
                if (!archive_mode) continue;
                char norm[FCI_DIST_ARG_CAP - 4U];
                if (!dc_norm_inc_dir(val, norm)) return false;
                char combined[FCI_DIST_ARG_CAP];
                int wn = snprintf(combined, sizeof(combined), "/I%s", norm);
                if (wn <= 0 || (size_t)wn >= sizeof(combined) ||
                    !fci_dist_worker_arg_safe_ex(lang, imode, combined) ||
                    !dc_push_tok(storage, args_out, args_cap, &n, combined)) {
                    return false;
                }
                continue;
            }
            if (strcmp(a, "/D") == 0 || strcmp(a, "-D") == 0 ||
                strcmp(a, "/U") == 0 || strcmp(a, "-U") == 0 ||
                dc_starts(a, "/D") || dc_starts(a, "-D") ||
                dc_starts(a, "/U") || dc_starts(a, "-U")) {
                char flag = a[1];
                const char *val = (a[2] != '\0') ? (a + 2) : NULL;
                if (val == NULL) {
                    if (i + 1U >= argc) return false;
                    val = argv[++i];
                }
                if (!archive_mode) continue;
                char combined[FCI_DIST_ARG_CAP];
                int wn = snprintf(combined, sizeof(combined), "/%c%s", flag, val);
                if (wn <= 0 || (size_t)wn >= sizeof(combined) ||
                    !fci_dist_worker_arg_safe_ex(lang, imode, combined) ||
                    !dc_push_tok(storage, args_out, args_cap, &n, combined)) {
                    return false;
                }
                continue;
            }
            if (!fci_dist_worker_arg_safe_ex(lang, imode, a)) return false;
            if (!dc_push_tok(storage, args_out, args_cap, &n, a)) return false;
        }
        *argc_out = n;
        return true;
    }

    /* GCC / Clang C or C++. */
    if (strcmp(lang, "c") != 0 && strcmp(lang, "c++") != 0) return false;
    for (size_t i = 1U; i < argc; ++i) {
        const char *a = argv[i];
        if ((src_file != NULL && strcmp(a, src_file) == 0) ||
            (obj_file != NULL && strcmp(a, obj_file) == 0)) {
            continue;
        }
        if (archive_mode) {
            if (strcmp(a, "-I") == 0 || (dc_starts(a, "-I") && a[2] != '\0')) {
                const char *val = (a[2] != '\0') ? (a + 2) : NULL;
                if (val == NULL) {
                    if (i + 1U >= argc) return false;
                    val = argv[++i];
                }
                char norm[FCI_DIST_ARG_CAP - 4U];
                if (!dc_norm_inc_dir(val, norm)) return false;
                char combined[FCI_DIST_ARG_CAP];
                int wn = snprintf(combined, sizeof(combined), "-I%s", norm);
                if (wn <= 0 || (size_t)wn >= sizeof(combined) ||
                    !fci_dist_worker_arg_safe_ex(lang, imode, combined) ||
                    !dc_push_tok(storage, args_out, args_cap, &n, combined)) {
                    return false;
                }
                continue;
            }
            if (strcmp(a, "-D") == 0 || strcmp(a, "-U") == 0 ||
                (dc_starts(a, "-D") && a[2] != '\0') ||
                (dc_starts(a, "-U") && a[2] != '\0')) {
                char flag = a[1];
                const char *val = (a[2] != '\0') ? (a + 2) : NULL;
                if (val == NULL) {
                    if (i + 1U >= argc) return false;
                    val = argv[++i];
                }
                char combined[FCI_DIST_ARG_CAP];
                int wn = snprintf(combined, sizeof(combined), "-%c%s", flag, val);
                if (wn <= 0 || (size_t)wn >= sizeof(combined) ||
                    !fci_dist_worker_arg_safe_ex(lang, imode, combined) ||
                    !dc_push_tok(storage, args_out, args_cap, &n, combined)) {
                    return false;
                }
                continue;
            }
            /* Archive mode cannot pack external sysroot / forced headers. */
            if (strcmp(a, "-isystem") == 0 || dc_starts(a, "-isystem") ||
                strcmp(a, "-iquote") == 0 || dc_starts(a, "-iquote") ||
                strcmp(a, "-idirafter") == 0 || dc_starts(a, "-idirafter") ||
                strcmp(a, "-include") == 0 || dc_starts(a, "-include") ||
                strcmp(a, "-imacros") == 0 || dc_starts(a, "-imacros") ||
                strcmp(a, "--sysroot") == 0 || dc_starts(a, "--sysroot=") ||
                strcmp(a, "-isysroot") == 0 || dc_starts(a, "-isysroot") ||
                strcmp(a, "-F") == 0 || strcmp(a, "-iframework") == 0) {
                return false;
            }
        }
        bool skip_next = false;
        if (dc_forward_skip(a, &skip_next)) {
            if (skip_next) {
                if (i + 1U >= argc) return false;
                i++;
            }
            continue;
        }
        if (a[0] != '-') return false;
        if (dc_starts(a, "-g") && !dc_starts(a, "-g0")) return false;
        if (dc_starts(a, "-flto") || dc_starts(a, "-fuse-linker-plugin")) return false;
        if (!fci_dist_worker_arg_safe_ex(lang, imode, a)) return false;
        if (!dc_push_tok(storage, args_out, args_cap, &n, a)) return false;
    }
    *argc_out = n;
    return true;
}

bool fci_dist_client_forward_args(const char *const *argv, size_t argc,
                                  const char *src_file, const char *obj_file,
                                  const char *args_out[], size_t args_cap,
                                  size_t *argc_out) {
    if (argv == NULL || argc == 0U || args_out == NULL || argc_out == NULL) {
        return false;
    }
    size_t n = 0U;
    for (size_t i = 1U; i < argc; ++i) {
        const char *a = argv[i];
        if ((src_file != NULL && strcmp(a, src_file) == 0) ||
            (obj_file != NULL && strcmp(a, obj_file) == 0)) {
            continue;
        }
        bool skip_next = false;
        if (dc_forward_skip(a, &skip_next)) {
            if (skip_next) {
                if (i + 1U >= argc) return false;
                i++;
            }
            continue;
        }
        if (a[0] != '-') return false;
        if (dc_starts(a, "-g") && !dc_starts(a, "-g0")) return false;
        if (dc_starts(a, "-flto") || dc_starts(a, "-fuse-linker-plugin")) return false;
        if (!fci_dist_worker_arg_safe(a)) return false;
        if (n >= args_cap) return false;
        args_out[n++] = a;
    }
    *argc_out = n;
    return true;
}

static bool dc_parse_submit_id(const char *body, uint64_t *id_out) {
    if (body == NULL || id_out == NULL) return false;
    JsonArena *ja = json_arena_create(NULL, 2048U);
    if (ja == NULL) return false;
    JsonError je = JSON_OK;
    JsonValue *root = json_parse(ja, body, strlen(body), &je);
    JsonValue *v = NULL;
    int64_t id = 0;
    bool ok = root != NULL && json_is_object(root) &&
              json_obj_get(root, "job_id", &v) == JSON_OK && json_is_integer(v) &&
              json_get_int(v, &id) == JSON_OK && id > 0;
    if (ok) *id_out = (uint64_t)id;
    json_arena_destroy(ja);
    return ok;
}

static bool dc_parse_view(const char *body, const char *expected_request_key,
                          char *state, size_t state_cap,
                          char *object_key, size_t key_cap,
                          char *stderr_key, size_t stderr_cap) {
    if (body == NULL || state == NULL || object_key == NULL) return false;
    state[0] = '\0';
    object_key[0] = '\0';
    if (stderr_key != NULL && stderr_cap > 0U) stderr_key[0] = '\0';
    JsonArena *ja = json_arena_create(NULL, 4096U);
    if (ja == NULL) return false;
    JsonError je = JSON_OK;
    JsonValue *root = json_parse(ja, body, strlen(body), &je);
    if (root == NULL || !json_is_object(root)) {
        json_arena_destroy(ja);
        return false;
    }
    JsonValue *v = NULL;
    bool ok = json_obj_get(root, "state", &v) == JSON_OK && json_is_string(v);
    const char *s = NULL;
    uint32_t n = 0U;
    if (ok && json_get_string(v, &s, &n) == JSON_OK && s != NULL && n > 0U &&
        (size_t)n < state_cap && memchr(s, '\0', (size_t)n) == NULL) {
        memcpy(state, s, n);
        state[n] = '\0';
    } else {
        ok = false;
    }
    if (ok && json_obj_get(root, "object_key", &v) == JSON_OK && json_is_string(v) &&
        json_get_string(v, &s, &n) == JSON_OK && s != NULL && n > 0U &&
        (size_t)n < key_cap && memchr(s, '\0', (size_t)n) == NULL) {
        memcpy(object_key, s, n);
        object_key[n] = '\0';
    }
    if (ok && stderr_key != NULL && stderr_cap > 0U &&
        json_obj_get(root, "stderr_key", &v) == JSON_OK && json_is_string(v) &&
        json_get_string(v, &s, &n) == JSON_OK && s != NULL && n > 0U &&
        (size_t)n < stderr_cap && memchr(s, '\0', (size_t)n) == NULL) {
        memcpy(stderr_key, s, n);
        stderr_key[n] = '\0';
    }
    if (ok && expected_request_key != NULL) {
        const char *rk = NULL;
        uint32_t    rn = 0U;
        ok = json_obj_get(root, "request_key", &v) == JSON_OK && json_is_string(v) &&
             json_get_string(v, &rk, &rn) == JSON_OK && rk != NULL && rn == 64U &&
             memchr(rk, '\0', (size_t)rn) == NULL &&
             strlen(expected_request_key) == 64U &&
             memcmp(rk, expected_request_key, 64U) == 0;
    }
    json_arena_destroy(ja);
    return ok;
}

static bool dc_http_call(const fci_dist_http_client_t *client, const char *method,
                         const char *path, const char *body, int *status_out,
                         char **body_out) {
    fci_err_t err;
    fci_err_clear(&err);
    size_t len = 0U;
    int    status = 0;
    fci_status_t st = fci_dist_http_client_call(client, method, path, body,
                                                body != NULL ? strlen(body) : 0U,
                                                &status, body_out, &len, &err);
    if (st != FCI_OK) return false;
    if (status_out != NULL) *status_out = status;
    return true;
}

static bool dc_has_workers(const fci_dist_http_client_t *client) {
    int   status = 0;
    char *body = NULL;
    if (!dc_http_call(client, "GET", "/healthz", NULL, &status, &body)) {
        return false; /* scheduler unreachable: fall back fast without preprocessing */
    }
    bool ok = false;
    if (status == 200 && body != NULL) {
        JsonArena *ja = json_arena_create(NULL, 1024U);
        if (ja != NULL) {
            JsonError je = JSON_OK;
            JsonValue *root = json_parse(ja, body, strlen(body), &je);
            JsonValue *v = NULL;
            int64_t workers = 0;
            if (root != NULL && json_is_object(root) &&
                json_obj_get(root, "workers", &v) == JSON_OK &&
                json_is_integer(v) && json_get_int(v, &workers) == JSON_OK) {
                ok = workers > 0;
            }
            json_arena_destroy(ja);
        }
    }
    free(body);
    return ok;
}

static bool dc_upload(const fci_dist_client_opts_t *opts, const uint8_t *data,
                      size_t len, char hex_out[FCI_DIST_KEY_CAP],
                      fci_cas_t *cas, fci_remote_cas_t **remote_out,
                      fci_err_t *err) {
    fci_digest_t dig;
    fci_blake3_hash(data, len, &dig);
    fci_digest_to_hex(&dig, hex_out);
    if (fci_cas_put_blob_mem(cas, &dig, data, len, err) != FCI_OK) return false;
    fci_remote_cas_opts_t ropts;
    memset(&ropts, 0, sizeof(ropts));
    ropts.url          = opts->cas_url;
    ropts.bearer_token = opts->cas_token;
    ropts.timeout_ms   = (opts->http_timeout_ms > 0U) ? opts->http_timeout_ms
                                                      : DC_DEFAULT_HTTP_MS;
    fci_remote_cas_t *remote = fci_remote_cas_open(&ropts, err);
    if (remote == NULL) return false;
    if (fci_remote_cas_push_blob_checked(remote, cas, &dig) != FCI_OK) {
        fci_remote_cas_close(remote);
        return false;
    }
    *remote_out = remote;
    return true;
}

static bool dc_is_abs_norm(const char *p) {
    if (p == NULL || p[0] == '\0') return false;
    if (p[0] == '/') return true;
    if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) &&
        p[1] == ':' && p[2] == '/') {
        return true;
    }
    return false;
}

static bool dc_norm_slashes(const char *in, char *out, size_t cap) {
    if (in == NULL || out == NULL || cap < 2U) return false;
    size_t n = strlen(in);
    if (n == 0U || n >= cap) return false;
    for (size_t i = 0U; i <= n; ++i) {
        out[i] = (in[i] == '\\') ? '/' : in[i];
    }
    return true;
}

static bool dc_prefix_eq(const char *a, const char *b, size_t n) {
#if defined(_WIN32)
    for (size_t i = 0U; i < n; ++i) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) {
            return false;
        }
    }
    return true;
#else
    return memcmp(a, b, n) == 0;
#endif
}

/* Resolve `path` against `base_dir` (or cwd when NULL) and lexically collapse
 * '.', '..' and duplicate separators. Output uses forward slashes. */
static bool dc_abs_norm(const char *base_dir, const char *path,
                        char *out, size_t out_cap) {
    if (path == NULL || path[0] == '\0' || out == NULL || out_cap < 2U) return false;
    char pnorm[FCI_MAX_PATH];
    if (!dc_norm_slashes(path, pnorm, sizeof(pnorm))) return false;
    char full[FCI_MAX_PATH + 8U];
    if (dc_is_abs_norm(pnorm)) {
        int n = snprintf(full, sizeof(full), "%s", pnorm);
        if (n <= 0 || (size_t)n >= sizeof(full)) return false;
    } else {
        char base[FCI_MAX_PATH];
        if (base_dir != NULL && base_dir[0] != '\0') {
            if (!dc_norm_slashes(base_dir, base, sizeof(base))) return false;
        } else if (fci_getcwd(base, sizeof(base), NULL) != FCI_OK) {
            return false;
        } else {
            for (char *q = base; *q != '\0'; ++q) {
                if (*q == '\\') *q = '/';
            }
        }
        size_t blen = strlen(base);
        while (blen > 1U && base[blen - 1U] == '/') blen--;
        base[blen] = '\0';
        int n = snprintf(full, sizeof(full), "%s/%s", base, pnorm);
        if (n <= 0 || (size_t)n >= sizeof(full)) return false;
    }
    char   prefix[8];
    size_t prefix_len = 0U;
    if (full[0] == '/') {
        prefix[0] = '/';
        prefix[1] = '\0';
        prefix_len = 1U;
    } else if (((full[0] >= 'A' && full[0] <= 'Z') ||
                (full[0] >= 'a' && full[0] <= 'z')) &&
               full[1] == ':' && (full[2] == '/' || full[2] == '\0')) {
        prefix[0] = full[0];
        prefix[1] = ':';
        prefix[2] = '/';
        prefix[3] = '\0';
        prefix_len = 3U;
    } else {
        return false;
    }
    char   segs[192][128];
    size_t seglens[192];
    size_t nseg = 0U;
    const char *p = full + (prefix_len == 1U ? 1U : 3U);
    while (*p != '\0') {
        while (*p == '/') p++;
        const char *start = p;
        while (*p != '\0' && *p != '/') p++;
        size_t len = (size_t)(p - start);
        if (len == 0U || (len == 1U && start[0] == '.')) continue;
        if (len == 2U && start[0] == '.' && start[1] == '.') {
            if (nseg == 0U) return false;
            nseg--;
            continue;
        }
        if (nseg >= sizeof(seglens) / sizeof(seglens[0]) ||
            len >= sizeof(segs[0])) {
            return false;
        }
        memcpy(segs[nseg], start, len);
        segs[nseg][len] = '\0';
        seglens[nseg] = len;
        nseg++;
    }
    size_t out_len = 0U;
    if (out_len + prefix_len + 1U > out_cap) return false;
    memcpy(out, prefix, prefix_len);
    out_len = prefix_len;
    for (size_t i = 0U; i < nseg; ++i) {
        if (out_len + seglens[i] + 2U > out_cap) return false;
        memcpy(out + out_len, segs[i], seglens[i]);
        out_len += seglens[i];
        if (i + 1U < nseg) {
            out[out_len++] = '/';
        }
    }
    out[out_len] = '\0';
    return true;
}

static bool dc_rel_path(const char *root_dir, const char *path,
                        char *out, size_t out_cap) {
    char rnorm[FCI_MAX_PATH];
    char pnorm[FCI_MAX_PATH];
    if (!dc_norm_slashes(root_dir, rnorm, sizeof(rnorm)) ||
        !dc_norm_slashes(path, pnorm, sizeof(pnorm))) {
        return false;
    }
    size_t rlen = strlen(rnorm);
    while (rlen > 1U && rnorm[rlen - 1U] == '/') {
        rnorm[--rlen] = '\0';
    }
    const char *rel = NULL;
    size_t plen = strlen(pnorm);
    if (plen > rlen && dc_prefix_eq(pnorm, rnorm, rlen) && pnorm[rlen] == '/') {
        rel = pnorm + rlen + 1U;
    } else if (dc_is_abs_norm(pnorm)) {
        return false;
    } else {
        rel = pnorm;
    }
    while (rel[0] == '.' && rel[1] == '/') rel += 2;
    return fci_dist_archive_canonical_path(rel, out, out_cap);
}

static fci_status_t dc_pack_archive(const char *lang, const char *root_dir,
                                    const char *cwd, const char *src_file,
                                    const char *const *forward, size_t forward_count,
                                    char entry_rel[FCI_DIST_ENTRY_CAP],
                                    uint8_t **data_out, size_t *len_out,
                                    fci_err_t *err) {
    char abs_src[FCI_MAX_PATH];
    if (!dc_abs_norm(cwd, src_file, abs_src, sizeof(abs_src))) {
        return fci_err_set(err, FCI_ERR_UNSUP,
                           "dist client: invalid source path");
    }
    if (!dc_rel_path(root_dir, abs_src, entry_rel, FCI_DIST_ENTRY_CAP)) {
        /* Existing archive contract also accepts source names relative to the
         * archive root; use that only when the compiler-cwd file does not exist. */
        if (fci_is_regular_file(abs_src) ||
            !dc_rel_path(root_dir, src_file, entry_rel, FCI_DIST_ENTRY_CAP)) {
            return fci_err_set(err, FCI_ERR_UNSUP,
                               "dist client: source outside archive root");
        }
    }
    const char *search_dirs[64];
    char        search_store[64][FCI_MAX_PATH];
    size_t      search_count = 0U;
    for (size_t i = 0U; i < forward_count && search_count < 64U; ++i) {
        const char *a = forward[i];
        if (a == NULL) continue;
        if ((dc_starts(a, "-I") || dc_starts(a, "/I")) && a[2] != '\0') {
            /* Prefer the compiler-cwd resolution (what a local compile uses).
             * Fall back to archive-root-relative paths for project-relative
             * command lines when the cwd directory does not exist. */
            char abs_dir[FCI_MAX_PATH];
            char root_dir_abs[FCI_MAX_PATH];
            const char *chosen = NULL;
            if (dc_abs_norm(cwd, a + 2, abs_dir, sizeof(abs_dir)) &&
                fci_is_dir(abs_dir)) {
                chosen = abs_dir;
            } else if (dc_abs_norm(root_dir, a + 2, root_dir_abs,
                                   sizeof(root_dir_abs)) &&
                       fci_is_dir(root_dir_abs)) {
                chosen = root_dir_abs;
            } else if (dc_abs_norm(cwd, a + 2, abs_dir, sizeof(abs_dir))) {
                chosen = abs_dir; /* nonexistent: let dep scan fail closed */
            } else {
                return fci_err_set(err, FCI_ERR_UNSUP,
                                   "dist client: invalid include directory");
            }
            int sn = snprintf(search_store[search_count], sizeof(search_store[0]),
                              "%s", chosen);
            if (sn <= 0 || (size_t)sn >= sizeof(search_store[0])) {
                return fci_err_set(err, FCI_ERR_UNSUP,
                                   "dist client: include directory too long");
            }
            search_dirs[search_count] = search_store[search_count];
            search_count++;
        }
    }

    fci_dep_scan_c_opts_t c_opts;
    memset(&c_opts, 0, sizeof(c_opts));
    c_opts.no_std_inc       = true;
    c_opts.no_std_inc_pp    = true;
    c_opts.use_env_includes = false;
    c_opts.use_msvc_env     = false;
    c_opts.msvc_includer_dirs = dc_lang_is_msvc(lang);
    c_opts.relative_base    = root_dir;
    c_opts.force_cpp        = (strcmp(lang, "c++") == 0 ||
                               strcmp(lang, "msvc-c++") == 0);

    fci_lang_t dlang = dc_lang_is_rust(lang) ? FCI_LANG_RUST : FCI_LANG_C;
    const char *entry_ptr = entry_rel;
    fci_dep_scan_result_t scan;
    memset(&scan, 0, sizeof(scan));
    fci_status_t dst = fci_dep_scan_ex(dlang, root_dir, &entry_ptr, 1U,
                                       search_dirs, search_count, &c_opts,
                                       NULL, true, &scan, err);
    if (dst != FCI_OK) {
        fci_dep_scan_result_free(&scan);
        return dst;
    }
    if (scan.has_computed_include || scan.has_import_directive ||
        scan.has_asm_file_directive || scan.has_time_macros ||
        scan.has_opaque_dep || scan.rust_env_opaque ||
        scan.rust_env_names.count > 0U) {
        fci_dep_scan_result_free(&scan);
        return fci_err_set(err, FCI_ERR_UNSUP,
                           "dist client: unsupported directive for archive mode");
    }

    size_t cap = scan.resolved_files.count + 2U;
    char (*rel_bufs)[FCI_DIST_ARCHIVE_PATH_MAX] =
        (char (*)[FCI_DIST_ARCHIVE_PATH_MAX])calloc(cap, sizeof(*rel_bufs));
    const char **rel_ptrs = (const char **)calloc(cap, sizeof(const char *));
    if (rel_bufs == NULL || rel_ptrs == NULL) {
        free(rel_bufs);
        free(rel_ptrs);
        fci_dep_scan_result_free(&scan);
        return fci_err_set(err, FCI_ERR_NOMEM, "dist client: OOM archive list");
    }

    size_t rel_count = 0U;
    bool   have_entry = false;
    for (size_t i = 0U; i < scan.resolved_files.count; ++i) {
        const char *fpath = scan.resolved_files.paths[i];
        size_t flen = strlen(fpath);
        /* Skip host precompiled headers (.gch/.pch) and directories (GCC .gch
         * directories); remote workers compile cleanly from the source headers. */
        if (flen >= 4U && (strcmp(fpath + flen - 4U, ".gch") == 0 ||
                           strcmp(fpath + flen - 4U, ".pch") == 0)) {
            continue;
        }
        char rp[FCI_DIST_ARCHIVE_PATH_MAX];
        if (!dc_rel_path(root_dir, fpath, rp, sizeof(rp))) {
            free(rel_bufs);
            free(rel_ptrs);
            fci_dep_scan_result_free(&scan);
            return fci_err_set(err, FCI_ERR_UNSUP,
                               "dist client: dependency outside archive root");
        }
        char abs_p[FCI_MAX_PATH];
        if (fci_path_join(abs_p, sizeof(abs_p), root_dir, rp) != FCI_OK ||
            !fci_is_regular_file(abs_p)) {
            continue;
        }
        bool dup = false;
        for (size_t j = 0U; j < rel_count; ++j) {
            if (strcmp(rel_bufs[j], rp) == 0) {
                dup = true;
                break;
            }
        }
        if (dup) continue;
        memcpy(rel_bufs[rel_count], rp, strlen(rp) + 1U);
        rel_ptrs[rel_count] = rel_bufs[rel_count];
        if (strcmp(rp, entry_rel) == 0) have_entry = true;
        rel_count++;
    }
    if (!have_entry) {
        memcpy(rel_bufs[rel_count], entry_rel, strlen(entry_rel) + 1U);
        rel_ptrs[rel_count] = rel_bufs[rel_count];
        rel_count++;
    }
    fci_dep_scan_result_free(&scan);

    fci_status_t pst = fci_dist_archive_pack_files(root_dir, rel_ptrs, rel_count,
                                                   DC_MAX_INPUT_BYTES,
                                                   data_out, len_out, err);
    free(rel_bufs);
    free(rel_ptrs);
    return pst;
}

fci_status_t fci_dist_client_compile(const fci_dist_client_opts_t *opts,
                                     const fci_dist_client_req_t *req,
                                     fci_err_t *err) {
    if (opts == NULL || req == NULL || opts->scheduler_url == NULL ||
        opts->scheduler_token == NULL || opts->cas_url == NULL ||
        opts->work_root == NULL || req->argv == NULL || req->argc == 0U ||
        req->src_file == NULL || req->obj_file == NULL || req->lang == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist client: invalid request");
    }
    if (req->stderr_out != NULL) *req->stderr_out = NULL;
    if (req->stderr_len_out != NULL) *req->stderr_len_out = 0U;
    if (!dc_lang_valid(req->lang)) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist client: unsupported language");
    }
    uint32_t total_ms = (opts->timeout_ms > 0U) ? opts->timeout_ms
                                                : DC_DEFAULT_TOTAL_MS;
    uint32_t http_ms = (opts->http_timeout_ms > 0U) ? opts->http_timeout_ms
                                                     : DC_DEFAULT_HTTP_MS;
    if (opts->timeout_ms > 0U && http_ms > total_ms) http_ms = total_ms;
    fci_dist_http_client_t sched;
    fci_err_clear(err);
    if (fci_dist_http_client_init(&sched, opts->scheduler_url,
                                  opts->scheduler_token, http_ms, err) != FCI_OK) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist client: scheduler URL");
    }
    if (!dc_has_workers(&sched)) {
        return fci_err_set(err, FCI_ERR_NOTFOUND, "dist client: no workers registered");
    }

    const char *lang = req->lang;
    if (dc_lang_is_msvc(lang)) {
        for (size_t i = 1U; i < req->argc; ++i) {
            const char *a = req->argv[i];
            if (strcmp(a, "/TC") == 0 || strcmp(a, "-TC") == 0) {
                lang = "msvc-c";
            } else if (strcmp(a, "/TP") == 0 || strcmp(a, "-TP") == 0) {
                lang = "msvc-c++";
            } else if (strcmp(a, "/Tc") == 0 || strcmp(a, "-Tc") == 0) {
                lang = "msvc-c";
                if (i + 1U < req->argc) i++;
            } else if (strcmp(a, "/Tp") == 0 || strcmp(a, "-Tp") == 0) {
                lang = "msvc-c++";
                if (i + 1U < req->argc) i++;
            } else if (dc_starts(a, "/Tc") || dc_starts(a, "-Tc")) {
                lang = "msvc-c";
            } else if (dc_starts(a, "/Tp") || dc_starts(a, "-Tp")) {
                lang = "msvc-c++";
            }
        }
    } else if (!dc_lang_is_rust(lang)) {
        for (size_t i = 1U; i < req->argc; ++i) {
            const char *a = req->argv[i];
            if (strcmp(a, "-x") == 0) {
                if (i + 1U >= req->argc) {
                    return fci_err_set(err, FCI_ERR_UNSUP,
                                       "dist client: missing -x language");
                }
                const char *v = req->argv[++i];
                if (strcmp(v, "c") == 0 || strcmp(v, "c++") == 0) {
                    lang = (strcmp(v, "c++") == 0) ? "c++" : "c";
                } else {
                    return fci_err_set(err, FCI_ERR_UNSUP,
                                       "dist client: unsupported -x language");
                }
                continue;
            }
            if (dc_starts(a, "-x") && a[2] != '\0') {
                const char *v = a + 2;
                if (strcmp(v, "c") == 0 || strcmp(v, "c++") == 0) {
                    lang = (strcmp(v, "c++") == 0) ? "c++" : "c";
                } else {
                    return fci_err_set(err, FCI_ERR_UNSUP,
                                       "dist client: unsupported -x language");
                }
                continue;
            }
            if (dc_opt_takes_value(a) && i + 1U < req->argc) {
                i++;
            }
        }
    }

    const bool  archive_mode = dc_lang_is_rust(lang) || opts->use_archive;
    const char *input_mode   = archive_mode ? "archive" : "preproc";
    const char *compiler     = req->argv[0];
    char (*fwd_storage)[FCI_DIST_ARG_CAP] =
        (char (*)[FCI_DIST_ARG_CAP])calloc(FCI_DIST_MAX_ARGS, sizeof(*fwd_storage));
    if (fwd_storage == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "dist client: OOM forward args");
    }
    const char *forward[FCI_DIST_MAX_ARGS];
    size_t      forward_count = 0U;
    if (!fci_dist_client_forward_args_for_lang(lang, archive_mode, req->argv,
                                               req->argc, req->src_file,
                                               req->obj_file, fwd_storage,
                                               forward, FCI_DIST_MAX_ARGS,
                                               &forward_count)) {
        free(fwd_storage);
        return fci_err_set(err, FCI_ERR_UNSUP, "dist client: unsupported flags");
    }

    uint8_t *input_data = NULL;
    size_t   input_len  = 0U;
    char     entry_path[FCI_DIST_ENTRY_CAP];
    entry_path[0] = '\0';

    if (archive_mode) {
        char cwd_buf[FCI_MAX_PATH];
        char root_buf[FCI_MAX_PATH];
        if (fci_getcwd(cwd_buf, sizeof(cwd_buf), err) != FCI_OK) {
            free(fwd_storage);
            return fci_err_set(err, FCI_ERR_IO, "dist client: getcwd failed");
        }
        const char *root_dir = req->archive_root;
        if (root_dir == NULL || root_dir[0] == '\0') {
            root_dir = cwd_buf;
        } else if (!dc_abs_norm(cwd_buf, root_dir, root_buf, sizeof(root_buf))) {
            free(fwd_storage);
            return fci_err_set(err, FCI_ERR_UNSUP,
                               "dist client: invalid archive root");
        } else {
            root_dir = root_buf;
        }
        fci_status_t ast = dc_pack_archive(lang, root_dir, cwd_buf, req->src_file,
                                           forward, forward_count, entry_path,
                                           &input_data, &input_len, err);
        if (ast != FCI_OK) {
            free(fwd_storage);
            return ast;
        }
    } else {
        const char **pp = NULL;
        size_t       pp_count = 0U;
        bool pp_ok = dc_lang_is_msvc(lang)
                         ? dc_msvc_preproc_argv(compiler, lang, req->argv, req->argc,
                                                req->src_file, &pp, &pp_count)
                         : dc_preproc_argv(compiler, req->argv, req->argc,
                                           req->src_file, &pp, &pp_count);
        if (!pp_ok) {
            free(fwd_storage);
            return fci_err_set(err, FCI_ERR_NOMEM,
                               "dist client: OOM preprocess argv");
        }
        fci_proc_spec_t pspec;
        memset(&pspec, 0, sizeof(pspec));
        pspec.argv             = pp;
        pspec.argc             = pp_count;
        pspec.timeout_ms       = DC_PP_TIMEOUT_MS;
        pspec.max_output_bytes = DC_MAX_INPUT_BYTES;
        fci_proc_result_t pres;
        memset(&pres, 0, sizeof(pres));
        fci_status_t pst = fci_proc_run(&pspec, &pres, NULL);
        free(pp);
        if (pst != FCI_OK || pres.timed_out || pres.exit_code != 0 ||
            pres.stdout_buf == NULL || pres.stdout_len == 0U ||
            pres.output_truncated || pres.stdout_len > DC_MAX_INPUT_BYTES) {
            fci_proc_result_free(&pres);
            free(fwd_storage);
            return fci_err_set(err, FCI_ERR_IO, "dist client: preprocessing failed");
        }
        input_data      = (uint8_t *)pres.stdout_buf;
        input_len       = pres.stdout_len;
        pres.stdout_buf = NULL;
        pres.stdout_len = 0U;
        fci_proc_result_free(&pres);
    }

    char cas_root[FCI_MAX_PATH];
    size_t work_len = strlen(opts->work_root);
    if (work_len == 0U || work_len >= sizeof(cas_root)) {
        free(input_data);
        free(fwd_storage);
        return fci_err_set(err, FCI_ERR_LIMIT, "dist client: work path too long");
    }
    memcpy(cas_root, opts->work_root, work_len + 1U);
    fci_err_t lerr;
    fci_err_clear(&lerr);
    if (fci_mkdir_p(opts->work_root, &lerr) != FCI_OK) {
        free(input_data);
        free(fwd_storage);
        return fci_err_set(err, FCI_ERR_IO, "dist client: work root");
    }
    fci_cas_t cas;
    if (fci_cas_open(&cas, cas_root, 1U, &lerr) != FCI_OK) {
        free(input_data);
        free(fwd_storage);
        return fci_err_set(err, FCI_ERR_IO, "dist client: local CAS");
    }
    char input_hex[FCI_DIST_KEY_CAP];
    fci_remote_cas_t *remote = NULL;
    if (!dc_upload(opts, input_data, input_len, input_hex, &cas, &remote, err)) {
        free(input_data);
        free(fwd_storage);
        if (remote != NULL) fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_IO, "dist client: CAS upload failed");
    }
    free(input_data);
    input_data = NULL;

    fci_dist_caps_t caps;
    memset(&caps, 0, sizeof(caps));
    (void)snprintf(caps.os, sizeof(caps.os), "%s",
                   opts->os != NULL ? opts->os : fci_os_host_name());
    (void)snprintf(caps.arch, sizeof(caps.arch), "%s",
                   opts->arch != NULL ? opts->arch : fci_os_arch_name());
    if (opts->compiler_id != NULL) {
        (void)snprintf(caps.compiler_id, sizeof(caps.compiler_id), "%s",
                       opts->compiler_id);
    } else if (fci_dist_toolchain_id(compiler, opts->toolchain_tag,
                                     opts->include_binary_hash,
                                     caps.compiler_id, err) != FCI_OK) {
        free(fwd_storage);
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_IO, "dist client: compiler identity failed");
    }
    if (!fci_is_hex64(caps.compiler_id)) {
        free(fwd_storage);
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_INVAL, "dist client: invalid compiler_id");
    }
    if (opts->target_triple != NULL && opts->target_triple[0] != '\0') {
        (void)snprintf(caps.target_triple, sizeof(caps.target_triple), "%s",
                       opts->target_triple);
    }
    if (opts->sysroot_hash != NULL && opts->sysroot_hash[0] != '\0') {
        (void)snprintf(caps.sysroot_hash, sizeof(caps.sysroot_hash), "%s",
                       opts->sysroot_hash);
    }

    char request_key[FCI_DIST_KEY_CAP];
    fci_dist_request_key_v3(&caps, lang, input_mode,
                            archive_mode ? entry_path : NULL,
                            input_hex, forward, forward_count, request_key);
    if (request_key[0] == '\0') {
        free(fwd_storage);
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_INVAL, "dist client: request key failed");
    }

    uint32_t job_ms = (opts->job_timeout_ms > 0U) ? opts->job_timeout_ms
                                                   : DC_DEFAULT_JOB_MS;
    if (job_ms > total_ms) job_ms = total_ms;
    if ((uint64_t)job_ms > (uint64_t)FCI_DIST_MAX_JOB_TTL_MS) {
        job_ms = (uint32_t)FCI_DIST_MAX_JOB_TTL_MS;
    }

    JsonArena *ja = json_arena_create(NULL, 8192U);
    if (ja == NULL) {
        free(fwd_storage);
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_NOMEM, "dist client: OOM request");
    }
    JsonValue *root = json_make_object(ja);
    JsonValue *args = json_make_array(ja);
    bool built = root != NULL && args != NULL;
    if (built) {
        built = json_obj_setz(root, ja, "request_key",
                              json_make_stringz(ja, request_key)) == JSON_OK &&
                json_obj_setz(root, ja, "input_key",
                              json_make_stringz(ja, input_hex)) == JSON_OK &&
                json_obj_setz(root, ja, "lang",
                              json_make_stringz(ja, lang)) == JSON_OK &&
                json_obj_setz(root, ja, "os", json_make_stringz(ja, caps.os)) == JSON_OK &&
                json_obj_setz(root, ja, "arch",
                              json_make_stringz(ja, caps.arch)) == JSON_OK &&
                json_obj_setz(root, ja, "compiler_id",
                              json_make_stringz(ja, caps.compiler_id)) == JSON_OK &&
                json_obj_setz(root, ja, "timeout_ms",
                              json_make_int(ja, (int64_t)job_ms)) == JSON_OK;
    }
    if (built && caps.target_triple[0] != '\0') {
        built = json_obj_setz(root, ja, "target_triple",
                              json_make_stringz(ja, caps.target_triple)) == JSON_OK;
    }
    if (built && caps.sysroot_hash[0] != '\0') {
        built = json_obj_setz(root, ja, "sysroot_hash",
                              json_make_stringz(ja, caps.sysroot_hash)) == JSON_OK;
    }
    if (built && archive_mode) {
        built = json_obj_setz(root, ja, "input_mode",
                              json_make_stringz(ja, "archive")) == JSON_OK &&
                json_obj_setz(root, ja, "entry_path",
                              json_make_stringz(ja, entry_path)) == JSON_OK;
    }
    for (size_t i = 0U; built && i < forward_count; ++i) {
        built = json_arr_push(args, ja, json_make_stringz(ja, forward[i])) == JSON_OK;
    }
    if (built) built = json_obj_setz(root, ja, "args", args) == JSON_OK;
    free(fwd_storage);
    fwd_storage = NULL;
    char  *json_body = NULL;
    size_t json_len = 0U;
    if (!built || json_write_arena(root, ja, &json_body, &json_len, NULL) != JSON_OK ||
        json_body == NULL) {
        json_arena_destroy(ja);
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_NOMEM, "dist client: serialize request");
    }
    char *submit_body = (char *)malloc(json_len + 1U);
    if (submit_body == NULL) {
        json_arena_destroy(ja);
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_NOMEM, "dist client: OOM submit");
    }
    memcpy(submit_body, json_body, json_len);
    submit_body[json_len] = '\0';
    json_arena_destroy(ja);

    int    status = 0;
    char  *resp = NULL;
    uint64_t job_id = 0U;
    bool submitted = dc_http_call(&sched, "POST", "/dist/jobs", submit_body,
                                  &status, &resp) && status == 200 &&
                     dc_parse_submit_id(resp, &job_id);
    free(resp);
    free(submit_body);
    if (!submitted) {
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_IO, "dist client: submit failed");
    }

    uint64_t start_ns = fci_now_ns();
    uint64_t budget_ns = (uint64_t)total_ms * 1000000ULL;
    char     object_key[FCI_DIST_KEY_CAP];
    char     stderr_key[FCI_DIST_KEY_CAP];
    stderr_key[0] = '\0';
    bool     done = false;
    for (;;) {
        uint64_t now_ns = fci_now_ns();
        if (now_ns - start_ns >= budget_ns) {
            fci_remote_cas_close(remote);
            return fci_err_set(err, FCI_ERR_TIMEOUT, "dist client: result timeout");
        }
        uint64_t rem_ns  = budget_ns - (now_ns - start_ns);
        uint32_t wait_ms = (rem_ns >= 250000000ULL) ? 250U : (uint32_t)(rem_ns / 1000000ULL);
        char path[256];
        if (wait_ms > 0U) {
            (void)snprintf(path, sizeof(path),
                           "/dist/jobs/%llu?wait_ms=%u&request_key=%s",
                           (unsigned long long)job_id, (unsigned)wait_ms,
                           request_key);
        } else {
            (void)snprintf(path, sizeof(path), "/dist/jobs/%llu?request_key=%s",
                           (unsigned long long)job_id, request_key);
        }
        resp = NULL;
        uint64_t req_t0 = fci_now_ns();
        bool call_ok = dc_http_call(&sched, "GET", path, NULL, &status, &resp);
        if (call_ok) {
            if (status == 404 || status == 401 || status == 403 || status == 409) {
                free(resp);
                fci_remote_cas_close(remote);
                return fci_err_set(err, FCI_ERR_IO,
                                   "dist client: job lost, unauthorized or identity mismatch");
            }
            char state[16];
            if (status == 200 && dc_parse_view(resp, request_key, state, sizeof(state),
                                               object_key, sizeof(object_key),
                                               stderr_key, sizeof(stderr_key))) {
                if (strcmp(state, "done") == 0) {
                    free(resp);
                    done = true;
                    break;
                }
                if (strcmp(state, "failed") == 0 || strcmp(state, "expired") == 0) {
                    free(resp);
                    fci_remote_cas_close(remote);
                    return fci_err_set(err, FCI_ERR_JOB_FAILED,
                                       "dist client: worker job failed");
                }
            }
        }
        free(resp);
        /* If the server held the long-poll request, loop immediately; otherwise
         * back off briefly to avoid busy-spinning on transient errors or
         * non-long-polling servers. */
        uint64_t elapsed_ms = (fci_now_ns() - req_t0) / 1000000ULL;
        if (!call_ok || elapsed_ms < 15ULL) {
            fci_sleep_ms(25U);
        }
    }
    if (!done || !fci_is_hex64(object_key)) {
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_IO, "dist client: invalid result");
    }

    fci_digest_t obj_dig;
    if (!fci_digest_from_hex(object_key, &obj_dig)) {
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_IO, "dist client: invalid object key");
    }
    bool hit = false;
    fci_err_clear(err);
    if (fci_remote_cas_fetch_blob(remote, &cas, &obj_dig, &hit) != FCI_OK || !hit) {
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_IO, "dist client: object fetch failed");
    }
    uint8_t *obj_data = NULL;
    size_t   obj_len = 0U;
    if (fci_cas_read_blob(&cas, &obj_dig, DC_MAX_OBJECT_BYTES, &obj_data, &obj_len,
                          &hit, err) != FCI_OK || !hit) {
        free(obj_data);
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_IO, "dist client: object restore failed");
    }
    fci_digest_t got;
    fci_blake3_hash(obj_data, obj_len, &got);
    if (!fci_digest_eq(&got, &obj_dig) || obj_len == 0U ||
        obj_len > DC_MAX_OBJECT_BYTES) {
        free(obj_data);
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_CORRUPT, "dist client: object verification failed");
    }
    if (req->cache_key != NULL) {
        (void)fci_cas_put_blob_mem(&cas, req->cache_key, obj_data, obj_len, NULL);
    }
    if (fci_write_file_atomic(req->obj_file, obj_data, obj_len, 0644U, err) != FCI_OK) {
        free(obj_data);
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_IO, "dist client: object install failed");
    }
    free(obj_data);

    /* Optionally retrieve remote compiler diagnostics (stderr warnings) on success. */
    if (stderr_key[0] != '\0' && fci_is_hex64(stderr_key) &&
        req->stderr_out != NULL && req->stderr_len_out != NULL) {
        fci_digest_t err_dig;
        if (fci_digest_from_hex(stderr_key, &err_dig)) {
            bool ehit = false;
            if (fci_remote_cas_fetch_blob(remote, &cas, &err_dig, &ehit) == FCI_OK && ehit) {
                uint8_t *edata = NULL;
                size_t   elen  = 0U;
                if (fci_cas_read_blob(&cas, &err_dig, 1024U * 1024U, &edata, &elen,
                                      &ehit, NULL) == FCI_OK && ehit && edata != NULL) {
                    fci_digest_t egot;
                    fci_blake3_hash(edata, elen, &egot);
                    if (fci_digest_eq(&egot, &err_dig)) {
                        *req->stderr_out     = edata;
                        *req->stderr_len_out = elen;
                        edata = NULL;
                    }
                    free(edata);
                }
            }
        }
    }

    fci_remote_cas_close(remote);
    if (opts->verbose) {
        fprintf(stderr, "[fastci dist] installed %s (%zu bytes)\n", req->obj_file,
                obj_len);
    }
    return FCI_OK;
}
