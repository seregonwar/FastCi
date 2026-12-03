/* FastCi - Distributed compilation worker.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/dist_worker.h"
#include "fastci/cas.h"
#include "fastci/hash.h"
#include "fastci/os.h"
#include "fastci/remote_cas.h"

#include "json_pal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(FCI_OS_WINDOWS)
#  include <direct.h>
#else
#  include <unistd.h>
#endif

enum {
    DW_MAX_SLOTS          = 32U,
    DW_DEFAULT_SLOTS      = 1U,
    DW_DEFAULT_POLL_MS    = 250U,
    DW_DEFAULT_HTTP_MS    = 10000U,
    DW_HEARTBEAT_MS       = 2000U,
    DW_MAX_INPUT_BYTES    = 64U * 1024U * 1024U,
    DW_MAX_OBJECT_BYTES   = 256U * 1024U * 1024U,
    DW_VERSION_MAX        = 64U * 1024U,
    DW_LOG_MAX            = 256U * 1024U
};

typedef struct {
    uint64_t id;
    char     input_key[FCI_DIST_KEY_CAP];
    char     lang[FCI_DIST_LANG_CAP];
    char   **args;
    size_t   argc;
    uint32_t timeout_ms;
} dw_job_t;

typedef struct {
    const fci_dist_worker_opts_t *opts;
    char                          worker_id[FCI_DIST_WORKER_ID_CAP];
    char                          os[FCI_DIST_PLATFORM_CAP];
    char                          arch[FCI_DIST_PLATFORM_CAP];
    char                          compiler_id[FCI_DIST_COMPILER_ID_CAP];
    char                          work_root[FCI_MAX_PATH];
    fci_dist_http_client_t        sched;
    fci_remote_cas_t             *remote;
    fci_cas_t                     cas;
    fci_mutex_t                  *reg_mu;
    bool                          registered;
    uint32_t                      slots;
    uint64_t                      max_input;
    uint64_t                      max_object;
    uint32_t                      poll_ms;
} dw_ctx_t;

static bool dw_is_hex64(const char *s) {
    if (s == NULL || strlen(s) != 64U) return false;
    for (size_t i = 0U; i < 64U; ++i) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

static bool dw_id_ok(const char *s) {
    if (s == NULL) return false;
    size_t n = strlen(s);
    if (n == 0U || n >= (size_t)FCI_DIST_WORKER_ID_CAP) return false;
    for (size_t i = 0U; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (!(isalnum(c) || c == '-' || c == '_' || c == '.')) return false;
    }
    return true;
}

static bool dw_platform_ok(const char *s) {
    if (s == NULL) return false;
    size_t n = strlen(s);
    if (n == 0U || n >= (size_t)FCI_DIST_PLATFORM_CAP) return false;
    for (size_t i = 0U; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (!(isalnum(c) || c == '-' || c == '_' || c == '+' || c == '.')) return false;
    }
    return true;
}

static bool dw_lang_ok(const char *s) {
    return s != NULL && (strcmp(s, "c") == 0 || strcmp(s, "c++") == 0);
}

static bool dw_str_in_list(const char *s, const char *const *list, size_t count) {
    for (size_t i = 0U; i < count; ++i) {
        if (strcmp(s, list[i]) == 0) return true;
    }
    return false;
}

static bool dw_chars_ok(const char *s, const char *extra) {
    if (s == NULL || s[0] == '\0') return false;
    if (strstr(s, "..") != NULL) return false;
    for (const char *p = s; *p != '\0'; ++p) {
        unsigned char c = (unsigned char)*p;
        if (isalnum(c)) continue;
        if (extra != NULL && strchr(extra, (int)c) != NULL) continue;
        return false;
    }
    return true;
}

static bool dw_digits_ok(const char *s, bool allow_comma) {
    if (s == NULL || s[0] == '\0') return false;
    for (const char *p = s; *p != '\0'; ++p) {
        if (*p >= '0' && *p <= '9') continue;
        if (allow_comma && *p == ',') continue;
        return false;
    }
    return true;
}

bool fci_dist_worker_arg_safe(const char *arg) {
    if (arg == NULL) return false;
    size_t n = strlen(arg);
    if (n < 2U || n >= (size_t)FCI_DIST_ARG_CAP || arg[0] != '-') return false;
    for (size_t i = 0U; i < n; ++i) {
        unsigned char c = (unsigned char)arg[i];
        if (c <= 0x20U || c >= 0x7FU) return false;
        if (c == '/' || c == '\\' || c == '@' || c == '\'' || c == '"' ||
            c == '`' || c == '$' || c == ';' || c == '|' || c == '&' ||
            c == '<' || c == '>' || c == '*' || c == '?') {
            return false;
        }
        if (c == ':' && !(strncmp(arg, "-std=iso9899:", 13U) == 0 && i == 12U)) {
            return false;
        }
    }

    /* 1. Optimization levels, debug-off, and safe single-token toggles. */
    static const char *const k_exact[] = {
        "-O", "-O0", "-O1", "-O2", "-O3", "-Os", "-Oz", "-Og", "-Ofast",
        "-g0", "-w", "-ansi", "-pedantic", "-pedantic-errors",
        "-pthread", "-pthreads", "-Qunused-arguments",
        "-nostdinc", "-nostdinc++"
    };
    if (dw_str_in_list(arg, k_exact, sizeof(k_exact) / sizeof(k_exact[0]))) {
        return true;
    }

    /* 2. Language standard (-std=<name>). */
    if (strncmp(arg, "-std=", 5U) == 0) {
        const char *val = arg + 5U;
        if (strncmp(val, "iso9899:", 8U) == 0) {
            return dw_digits_ok(val + 8U, false);
        }
        return dw_chars_ok(val, "+_.-");
    }

    /* 3. Diagnostic warning flags (-W<name>, excluding -Wa/-Wl/-Wp and -Winvalid-pch). */
    if (arg[1] == 'W' && n >= 3U) {
        if (strcmp(arg, "-Wa") == 0 || strcmp(arg, "-Wl") == 0 ||
            strcmp(arg, "-Wp") == 0 || strcmp(arg, "-Winvalid-pch") == 0) {
            return false;
        }
        return dw_chars_ok(arg + 2U, "_=-");
    }

    /* 4. Target-tuning / ISA / ABI flags (-m*, strictly excluding -mllvm). */
    if (arg[1] == 'm') {
        static const char *const k_m_exact[] = {
            "-m32", "-m64", "-mx32", "-mthumb", "-marm",
            "-mred-zone", "-mno-red-zone",
            "-msoft-float", "-mhard-float",
            "-momit-leaf-frame-pointer", "-mno-omit-leaf-frame-pointer",
            "-mgeneral-regs-only", "-mpush-args", "-maccumulate-outgoing-args",
            "-mstackrealign", "-moutline-atomics", "-mno-outline-atomics",
            "-mretpoline", "-mindirect-branch-register",
            "-malign-double", "-m128bit-long-double", "-m96bit-long-double",
            "-mlong-double-64", "-mlong-double-80", "-mlong-double-128",
            "-mfix-cortex-a53-835769", "-mfix-cortex-a53-843419"
        };
        if (dw_str_in_list(arg, k_m_exact, sizeof(k_m_exact) / sizeof(k_m_exact[0]))) {
            return true;
        }

        const char *isa = (strncmp(arg, "-mno-", 5U) == 0) ? (arg + 5U) : (arg + 2U);
        static const char *const k_m_isa[] = {
            "mmx", "3dnow", "sse", "sse2", "sse3", "ssse3", "sse4", "sse4a",
            "sse4.1", "sse4.2", "avx", "avx2", "avx512f", "avx512cd",
            "avx512bw", "avx512dq", "avx512vl", "avx512ifma", "avx512vbmi",
            "avx512vbmi2", "avx512vnni", "avx512bitalg", "avx512vpopcntdq",
            "avx512bf16", "avx512fp16", "avxvnni", "fma", "fma4", "bmi", "bmi2",
            "lzcnt", "popcnt", "tbm", "aes", "vaes", "pclmul", "vpclmulqdq",
            "sha", "gfni", "crc32", "rdseed", "rdrnd", "adx", "f16c", "movbe",
            "xsave", "xsaveopt", "xsavec", "xsaves", "clflushopt", "clwb",
            "fsgsbase", "prfchw", "sahf", "cx16", "abm", "neon", "crypto",
            "fp16", "sve", "sve2", "lse", "dotprod", "bf16", "i8mm", "crc",
            "altivec", "vsx"
        };
        if (dw_str_in_list(isa, k_m_isa, sizeof(k_m_isa) / sizeof(k_m_isa[0]))) {
            return true;
        }

        static const char *const k_m_kv[] = {
            "-march=", "-mtune=", "-mcpu=", "-mfpu=", "-mabi=", "-mfloat-abi=",
            "-mcmodel=", "-mfpmath=", "-mstack-alignment=",
            "-mpreferred-stack-boundary=", "-mincoming-stack-boundary=",
            "-mtls-model=", "-mbranch-protection=", "-mfunction-return=",
            "-mindirect-branch=", "-msign-return-address=",
            "-mprefer-vector-width=", "-mmacosx-version-min=",
            "-mios-version-min="
        };
        for (size_t i = 0U; i < sizeof(k_m_kv) / sizeof(k_m_kv[0]); ++i) {
            size_t plen = strlen(k_m_kv[i]);
            if (strncmp(arg, k_m_kv[i], plen) == 0) {
                return dw_chars_ok(arg + plen, "._+,-");
            }
        }
        return false;
    }

    /* 5. Pure codegen / optimization / sanitizer / ABI flags (-f* / -fno-*). */
    if (arg[1] == 'f') {
        const char *fname = (strncmp(arg, "-fno-", 5U) == 0) ? (arg + 5U) : (arg + 2U);
        static const char *const k_f_bool[] = {
            "PIC", "pic", "PIE", "pie", "common",
            "data-sections", "function-sections",
            "merge-all-constants", "merge-constants",
            "plt", "semantic-interposition", "unique-section-names",
            "zero-initialized-in-bss", "direct-access-external-data",
            "emulated-tls", "jump-tables",
            "strict-aliasing", "strict-overflow", "wrapv", "trapv",
            "omit-frame-pointer", "optimize-sibling-calls",
            "inline", "inline-functions", "inline-small-functions",
            "unroll-loops", "unroll-all-loops",
            "tree-vectorize", "vectorize", "slp-vectorize", "loop-vectorize",
            "fast-math", "unsafe-math-optimizations", "finite-math-only",
            "math-errno", "trapping-math", "signed-zeros",
            "associative-math", "reciprocal-math", "rounding-math",
            "expensive-optimizations", "gcse", "ipa-cp", "ipa-sra",
            "peephole2", "reorder-blocks", "reorder-functions",
            "schedule-insns", "schedule-insns2", "thread-jumps",
            "tree-pre", "tree-vrp", "devirtualize", "devirtualize-speculatively",
            "keep-inline-functions", "keep-static-consts",
            "ident", "asynchronous-unwind-tables", "unwind-tables",
            "exceptions", "rtti", "threadsafe-statics", "sized-deallocation",
            "aligned-new", "coroutines", "concepts", "operator-names",
            "short-enums", "short-wchar", "packed-struct",
            "signed-char", "unsigned-char", "signed-bitfields", "unsigned-bitfields",
            "builtin", "asm", "gnu-keywords", "gnu89-inline",
            "ms-extensions", "blocks", "objc-arc", "objc-exceptions",
            "delete-null-pointer-checks", "isolate-erroneous-paths-dereference",
            "strict-vtable-pointers", "assume-sane-operator-new",
            "elide-constructors", "use-cxa-atexit", "extern-tls-init",
            "openmp", "openmp-simd", "split-stack",
            "stack-protector", "stack-protector-strong", "stack-protector-all",
            "stack-protector-explicit", "stack-clash-protection",
            "cf-protection", "strict-flex-arrays",
            "ret-thunk", "indirect-branch-cs-prefix",
            "sanitize-recover", "sanitize-trap",
            "sanitize-address-use-after-scope", "sanitize-memory-track-origins",
            "sanitize-undefined-trap-on-error",
            "address-sanitizer", "thread-sanitizer",
            "color-diagnostics", "diagnostics-color", "caret-diagnostics",
            "show-column", "diagnostics-show-option", "diagnostics-show-caret",
            "standalone-debug", "debug-types-section", "record-gcc-switches",
            "visibility-inlines-hidden",
            "dist-fail", "dist-hang"
        };
        if (dw_str_in_list(fname, k_f_bool, sizeof(k_f_bool) / sizeof(k_f_bool[0]))) {
            return true;
        }

        if (strncmp(fname, "builtin-", 8U) == 0) {
            return dw_chars_ok(fname + 8U, "_");
        }

        if (strncmp(arg, "-fvisibility=", 13U) == 0) {
            static const char *const k_vis[] = { "default", "hidden", "internal", "protected" };
            return dw_str_in_list(arg + 13U, k_vis, sizeof(k_vis) / sizeof(k_vis[0]));
        }
        if (strncmp(arg, "-fsanitize=", 11U) == 0 ||
            strncmp(arg, "-fno-sanitize=", 14U) == 0 ||
            strncmp(arg, "-fsanitize-recover=", 19U) == 0 ||
            strncmp(arg, "-fno-sanitize-recover=", 22U) == 0 ||
            strncmp(arg, "-fsanitize-trap=", 16U) == 0 ||
            strncmp(arg, "-fno-sanitize-trap=", 19U) == 0) {
            const char *eq = strchr(arg, '=');
            return eq != NULL && dw_chars_ok(eq + 1U, "_,-");
        }
        if (strncmp(arg, "-fdiagnostics-color=", 20U) == 0) {
            static const char *const k_col[] = { "always", "never", "auto" };
            return dw_str_in_list(arg + 20U, k_col, sizeof(k_col) / sizeof(k_col[0]));
        }
        if (strncmp(arg, "-fdiagnostics-format=", 21U) == 0) {
            static const char *const k_fmt[] = { "clang", "msvc", "vi", "text" };
            return dw_str_in_list(arg + 21U, k_fmt, sizeof(k_fmt) / sizeof(k_fmt[0]));
        }
        if (strncmp(arg, "-ffp-contract=", 14U) == 0) {
            static const char *const k_fpc[] = { "off", "on", "fast" };
            return dw_str_in_list(arg + 14U, k_fpc, sizeof(k_fpc) / sizeof(k_fpc[0]));
        }
        if (strncmp(arg, "-ffp-model=", 11U) == 0) {
            static const char *const k_fpm[] = { "precise", "strict", "fast" };
            return dw_str_in_list(arg + 11U, k_fpm, sizeof(k_fpm) / sizeof(k_fpm[0]));
        }
        if (strncmp(arg, "-fexcess-precision=", 19U) == 0) {
            static const char *const k_ep[] = { "fast", "standard", "16" };
            return dw_str_in_list(arg + 19U, k_ep, sizeof(k_ep) / sizeof(k_ep[0]));
        }
        if (strncmp(arg, "-fcf-protection=", 16U) == 0) {
            static const char *const k_cfp[] = { "full", "branch", "return", "none", "check" };
            return dw_str_in_list(arg + 16U, k_cfp, sizeof(k_cfp) / sizeof(k_cfp[0]));
        }
        if (strncmp(arg, "-ftrivial-auto-var-init=", 24U) == 0) {
            static const char *const k_tav[] = { "uninitialized", "pattern", "zero" };
            return dw_str_in_list(arg + 24U, k_tav, sizeof(k_tav) / sizeof(k_tav[0]));
        }
        if (strncmp(arg, "-fzero-call-used-regs=", 22U) == 0) {
            return dw_chars_ok(arg + 22U, "-");
        }
        if (strncmp(arg, "-fstrict-flex-arrays=", 21U) == 0) {
            static const char *const k_sfa[] = { "0", "1", "2", "3" };
            return dw_str_in_list(arg + 21U, k_sfa, sizeof(k_sfa) / sizeof(k_sfa[0]));
        }
        if (strncmp(arg, "-ftls-model=", 12U) == 0) {
            static const char *const k_tls[] = {
                "global-dynamic", "local-dynamic", "initial-exec", "local-exec"
            };
            return dw_str_in_list(arg + 12U, k_tls, sizeof(k_tls) / sizeof(k_tls[0]));
        }
        if (strncmp(arg, "-fveclib=", 9U) == 0) {
            static const char *const k_vl[] = {
                "Accelerate", "libmvec", "MASSV", "SVML", "SLEEF",
                "Darwin_libsystem_m", "ArmPL", "none"
            };
            return dw_str_in_list(arg + 9U, k_vl, sizeof(k_vl) / sizeof(k_vl[0]));
        }
        static const char *const k_f_align[] = {
            "-falign-functions=", "-falign-loops=", "-falign-jumps=", "-falign-labels="
        };
        for (size_t i = 0U; i < sizeof(k_f_align) / sizeof(k_f_align[0]); ++i) {
            size_t plen = strlen(k_f_align[i]);
            if (strncmp(arg, k_f_align[i], plen) == 0) {
                return dw_digits_ok(arg + plen, true);
            }
        }
        static const char *const k_f_num[] = {
            "-fpack-struct=", "-fconstexpr-depth=", "-fconstexpr-steps=",
            "-ftemplate-depth=", "-ftemplate-backtrace-limit=",
            "-ferror-limit=", "-fmax-errors=", "-fbracket-depth=",
            "-fmessage-length=", "-fmacro-backtrace-limit="
        };
        for (size_t i = 0U; i < sizeof(k_f_num) / sizeof(k_f_num[0]); ++i) {
            size_t plen = strlen(k_f_num[i]);
            if (strncmp(arg, k_f_num[i], plen) == 0) {
                return dw_digits_ok(arg + plen, false);
            }
        }
        if (strncmp(arg, "-finput-charset=", 16U) == 0 ||
            strncmp(arg, "-fexec-charset=", 15U) == 0) {
            const char *eq = strchr(arg, '=');
            return eq != NULL && dw_chars_ok(eq + 1U, "._-");
        }
        return false;
    }

    return false;
}

/* ============================================================================
 * Defense-in-depth Preprocessed Input Scanner (blocks .incbin/.include/#embed)
 * ============================================================================ */

typedef struct {
    const uint8_t *buf;
    size_t         len;
    size_t         pos;
} dw_scan_t;

static void dw_skip_splices(dw_scan_t *sc) {
    while (sc->pos < sc->len && sc->buf[sc->pos] == '\\') {
        if (sc->pos + 1U < sc->len && sc->buf[sc->pos + 1U] == '\n') {
            sc->pos += 2U;
        } else if (sc->pos + 2U < sc->len && sc->buf[sc->pos + 1U] == '\r' &&
                   sc->buf[sc->pos + 2U] == '\n') {
            sc->pos += 3U;
        } else {
            break;
        }
    }
}

static int dw_peek(dw_scan_t *sc) {
    dw_skip_splices(sc);
    if (sc->pos >= sc->len) return -1;
    return (int)sc->buf[sc->pos];
}

static int dw_peek_at(const dw_scan_t *sc, size_t offset) {
    dw_scan_t tmp = *sc;
    for (size_t k = 0U; k <= offset; ++k) {
        dw_skip_splices(&tmp);
        if (tmp.pos >= tmp.len) return -1;
        int ch = (int)tmp.buf[tmp.pos];
        if (k == offset) return ch;
        tmp.pos++;
    }
    return -1;
}

static int dw_next(dw_scan_t *sc) {
    dw_skip_splices(sc);
    if (sc->pos >= sc->len) return -1;
    return (int)sc->buf[sc->pos++];
}

static bool dw_is_ident_start(int ch) {
    return ch >= 0 && (isalpha((unsigned char)ch) || ch == '_' || ch == '$');
}

static bool dw_is_ident_cont(int ch) {
    return ch >= 0 && (isalnum((unsigned char)ch) || ch == '_' || ch == '$');
}

static int dw_hex_val(int ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
    if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
    return -1;
}

typedef struct {
    uint8_t *data;
    size_t   len;
    size_t   cap;
    bool     oom;
} dw_buf_t;

static void dw_buf_push(dw_buf_t *b, uint8_t ch) {
    if (b->oom) return;
    if (b->len + 1U > b->cap) {
        size_t ncap = b->cap == 0U ? 256U : b->cap * 2U;
        uint8_t *nd = (uint8_t *)realloc(b->data, ncap);
        if (nd == NULL) {
            b->oom = true;
            return;
        }
        b->data = nd;
        b->cap  = ncap;
    }
    b->data[b->len++] = ch;
}

static bool dw_asm_template_has_forbidden_dir(const uint8_t *data, size_t len) {
    static const char *const k_bad[] = { "incbin", "include", "macro", "altmacro" };
    for (size_t i = 0U; i < len; ++i) {
        if (data[i] != '.') continue;
        if (i > 0U && (isalnum(data[i - 1U]) || data[i - 1U] == '_')) continue;
        for (size_t k = 0U; k < sizeof(k_bad) / sizeof(k_bad[0]); ++k) {
            size_t dlen = strlen(k_bad[k]);
            if (i + 1U + dlen > len) continue;
            bool match = true;
            for (size_t j = 0U; j < dlen; ++j) {
                unsigned char a = data[i + 1U + j];
                if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + 32U);
                if (a != (unsigned char)k_bad[k][j]) {
                    match = false;
                    break;
                }
            }
            if (match) {
                size_t after = i + 1U + dlen;
                if (after >= len || !(isalnum(data[after]) || data[after] == '_')) {
                    return true;
                }
            }
        }
    }
    return false;
}

static bool dw_skip_ws_and_comments(dw_scan_t *sc, bool stop_at_nl) {
    for (;;) {
        int ch = dw_peek(sc);
        if (ch < 0) return true;
        if (ch == ' ' || ch == '\t' || ch == '\v' || ch == '\f' || ch == '\r') {
            (void)dw_next(sc);
            continue;
        }
        if (ch == '\n') {
            if (stop_at_nl) return true;
            (void)dw_next(sc);
            continue;
        }
        if (ch == '/') {
            int ch2 = dw_peek_at(sc, 1U);
            if (ch2 == '/') {
                (void)dw_next(sc);
                (void)dw_next(sc);
                while ((ch = dw_peek(sc)) >= 0 && ch != '\n') (void)dw_next(sc);
                continue;
            }
            if (ch2 == '*') {
                (void)dw_next(sc);
                (void)dw_next(sc);
                for (;;) {
                    ch = dw_next(sc);
                    if (ch < 0) return false;
                    if (ch == '*' && dw_peek(sc) == '/') {
                        (void)dw_next(sc);
                        break;
                    }
                }
                continue;
            }
        }
        return true;
    }
}

/* Detects whether current position begins a C/C++ string literal (including
 * L/u/U/u8/R prefixes) and consumes the prefix up to the opening quote `"`. */
static bool dw_match_str_prefix(dw_scan_t *sc, bool *is_raw_out) {
    *is_raw_out = false;
    int c0 = dw_peek(sc);
    if (c0 == '"') return true;
    if (c0 == 'R' && dw_peek_at(sc, 1U) == '"') {
        (void)dw_next(sc);
        *is_raw_out = true;
        return true;
    }
    if (c0 == 'L' || c0 == 'U') {
        int c1 = dw_peek_at(sc, 1U);
        if (c1 == '"') {
            (void)dw_next(sc);
            return true;
        }
        if (c1 == 'R' && dw_peek_at(sc, 2U) == '"') {
            (void)dw_next(sc);
            (void)dw_next(sc);
            *is_raw_out = true;
            return true;
        }
    }
    if (c0 == 'u') {
        int c1 = dw_peek_at(sc, 1U);
        if (c1 == '"') {
            (void)dw_next(sc);
            return true;
        }
        if (c1 == 'R' && dw_peek_at(sc, 2U) == '"') {
            (void)dw_next(sc);
            (void)dw_next(sc);
            *is_raw_out = true;
            return true;
        }
        if (c1 == '8') {
            int c2 = dw_peek_at(sc, 2U);
            if (c2 == '"') {
                (void)dw_next(sc);
                (void)dw_next(sc);
                return true;
            }
            if (c2 == 'R' && dw_peek_at(sc, 3U) == '"') {
                (void)dw_next(sc);
                (void)dw_next(sc);
                (void)dw_next(sc);
                *is_raw_out = true;
                return true;
            }
        }
    }
    return false;
}

static bool dw_decode_string_literal(dw_scan_t *sc, bool is_raw, dw_buf_t *out) {
    if (dw_next(sc) != '"') return false;
    if (is_raw) {
        /* Raw string literal: R"delim(content)delim" (no line splicing inside raw strings). */
        char   delim[32];
        size_t dlen = 0U;
        while (sc->pos < sc->len && sc->buf[sc->pos] != '(') {
            uint8_t ch = sc->buf[sc->pos++];
            if (dlen + 1U >= sizeof(delim) || ch == ' ' || ch == '\\' ||
                ch == ')' || ch == '\n' || ch == '\r' || ch == '\t') {
                return false;
            }
            delim[dlen++] = (char)ch;
        }
        if (sc->pos >= sc->len || sc->buf[sc->pos] != '(') return false;
        sc->pos++; /* consume '(' */
        while (sc->pos < sc->len) {
            if (sc->buf[sc->pos] == ')' &&
                sc->pos + 1U + dlen < sc->len &&
                memcmp(sc->buf + sc->pos + 1U, delim, dlen) == 0 &&
                sc->buf[sc->pos + 1U + dlen] == '"') {
                sc->pos += 2U + dlen;
                return out == NULL || !out->oom;
            }
            if (out != NULL) dw_buf_push(out, sc->buf[sc->pos]);
            sc->pos++;
        }
        return false;
    }

    for (;;) {
        int ch = dw_next(sc);
        if (ch < 0 || ch == '\n') return false;
        if (ch == '"') return out == NULL || !out->oom;
        if (ch != '\\') {
            if (out != NULL) dw_buf_push(out, (uint8_t)ch);
            continue;
        }
        int esc = dw_next(sc);
        if (esc < 0) return false;
        uint8_t decoded = 0U;
        if (esc == 'n') decoded = '\n';
        else if (esc == 'r') decoded = '\r';
        else if (esc == 't') decoded = '\t';
        else if (esc == 'a') decoded = '\a';
        else if (esc == 'b') decoded = '\b';
        else if (esc == 'f') decoded = '\f';
        else if (esc == 'v') decoded = '\v';
        else if (esc == '\\' || esc == '\'' || esc == '"' || esc == '?') decoded = (uint8_t)esc;
        else if (esc == 'x') {
            unsigned val = 0U;
            int      hv  = dw_hex_val(dw_peek(sc));
            if (hv < 0) return false;
            while ((hv = dw_hex_val(dw_peek(sc))) >= 0) {
                (void)dw_next(sc);
                val = ((val << 4U) | (unsigned)hv) & 0xFFU;
            }
            decoded = (uint8_t)val;
        } else if (esc >= '0' && esc <= '7') {
            unsigned val = (unsigned)(esc - '0');
            for (int k = 0; k < 2; ++k) {
                int o = dw_peek(sc);
                if (o >= '0' && o <= '7') {
                    (void)dw_next(sc);
                    val = ((val << 3U) | (unsigned)(o - '0')) & 0xFFU;
                } else {
                    break;
                }
            }
            decoded = (uint8_t)val;
        } else if (esc == 'u' || esc == 'U') {
            int      ndig = (esc == 'u') ? 4 : 8;
            uint32_t cp   = 0U;
            for (int k = 0; k < ndig; ++k) {
                int hv = dw_hex_val(dw_next(sc));
                if (hv < 0) return false;
                cp = (cp << 4U) | (uint32_t)hv;
            }
            decoded = (cp <= 0x7FU) ? (uint8_t)cp : (uint8_t)'?';
        } else {
            decoded = (uint8_t)esc;
        }
        if (out != NULL) dw_buf_push(out, decoded);
    }
}

static bool dw_skip_char_literal(dw_scan_t *sc) {
    if (dw_next(sc) != '\'') return false;
    for (;;) {
        int ch = dw_next(sc);
        if (ch < 0 || ch == '\n') return false;
        if (ch == '\'') return true;
        if (ch == '\\') {
            if (dw_next(sc) < 0) return false;
        }
    }
}

static size_t dw_read_ident(dw_scan_t *sc, char *out, size_t cap) {
    size_t n = 0U;
    while (dw_is_ident_cont(dw_peek(sc))) {
        int ch = dw_next(sc);
        if (n + 1U < cap) out[n] = (char)ch;
        n++;
    }
    if (cap > 0U) out[n < cap ? n : cap - 1U] = '\0';
    return n;
}

bool fci_dist_worker_input_safe(const uint8_t *buf, size_t len) {
    if (buf == NULL) return len == 0U;
    dw_scan_t sc = { buf, len, 0U };
    bool at_line_start = true;

    for (;;) {
        int ch = dw_peek(&sc);
        if (ch < 0) return true;

        if (ch == ' ' || ch == '\t' || ch == '\v' || ch == '\f' || ch == '\r') {
            (void)dw_next(&sc);
            continue;
        }
        if (ch == '\n') {
            (void)dw_next(&sc);
            at_line_start = true;
            continue;
        }
        if (ch == '/') {
            int ch2 = dw_peek_at(&sc, 1U);
            if (ch2 == '/' || ch2 == '*') {
                if (!dw_skip_ws_and_comments(&sc, true)) return false;
                continue;
            }
        }

        /* Preprocessor directives in preprocessed output: allow linemarkers
         * (`# 123 "file"`) and `#pragma`/`#line`/`#ident`, reject file inclusion. */
        if (at_line_start && ch == '#') {
            (void)dw_next(&sc);
            if (!dw_skip_ws_and_comments(&sc, true)) return false;
            int dch = dw_peek(&sc);
            if (dw_is_ident_start(dch)) {
                char dir[32];
                size_t dlen = dw_read_ident(&sc, dir, sizeof(dir));
                if (dlen < sizeof(dir) &&
                    (strcmp(dir, "include") == 0 ||
                     strcmp(dir, "include_next") == 0 ||
                     strcmp(dir, "import") == 0 ||
                     strcmp(dir, "embed") == 0)) {
                    return false;
                }
            }
            while ((ch = dw_peek(&sc)) >= 0 && ch != '\n') (void)dw_next(&sc);
            continue;
        }
        at_line_start = false;

        /* Skip C/C++ pp-numbers (including C++14/C23 digit separators like 1'000). */
        if (isdigit((unsigned char)ch) ||
            (ch == '.' && dw_peek_at(&sc, 1U) >= 0 && isdigit((unsigned char)dw_peek_at(&sc, 1U)))) {
            (void)dw_next(&sc);
            for (;;) {
                int nc = dw_peek(&sc);
                if (nc < 0) break;
                if (nc == '\'') {
                    int after = dw_peek_at(&sc, 1U);
                    if (after >= 0 && (isalnum((unsigned char)after) || after == '_')) {
                        (void)dw_next(&sc);
                        (void)dw_next(&sc);
                        continue;
                    }
                    break;
                }
                if (nc == 'e' || nc == 'E' || nc == 'p' || nc == 'P') {
                    (void)dw_next(&sc);
                    int sign = dw_peek(&sc);
                    if (sign == '+' || sign == '-') (void)dw_next(&sc);
                    continue;
                }
                if (isalnum((unsigned char)nc) || nc == '_' || nc == '.') {
                    (void)dw_next(&sc);
                    continue;
                }
                break;
            }
            continue;
        }

        if (ch == '\'') {
            if (!dw_skip_char_literal(&sc)) return false;
            continue;
        }
        bool is_raw = false;
        if (dw_match_str_prefix(&sc, &is_raw)) {
            if (!dw_decode_string_literal(&sc, is_raw, NULL)) return false;
            continue;
        }

        if (dw_is_ident_start(ch)) {
            char   ident[32];
            size_t ilen = dw_read_ident(&sc, ident, sizeof(ident));
            if (ilen < sizeof(ident) &&
                (strcmp(ident, "asm") == 0 ||
                 strcmp(ident, "__asm") == 0 ||
                 strcmp(ident, "__asm__") == 0)) {
                /* Skip optional qualifiers (volatile, inline, goto) and comments. */
                for (;;) {
                    if (!dw_skip_ws_and_comments(&sc, false)) return false;
                    if (!dw_is_ident_start(dw_peek(&sc))) break;
                    dw_scan_t saved = sc;
                    char      qual[32];
                    size_t    qlen = dw_read_ident(&sc, qual, sizeof(qual));
                    if (qlen < sizeof(qual) &&
                        (strcmp(qual, "volatile") == 0 ||
                         strcmp(qual, "__volatile") == 0 ||
                         strcmp(qual, "__volatile__") == 0 ||
                         strcmp(qual, "inline") == 0 ||
                         strcmp(qual, "__inline") == 0 ||
                         strcmp(qual, "__inline__") == 0 ||
                         strcmp(qual, "goto") == 0)) {
                        continue;
                    }
                    sc = saved;
                    break;
                }

                int next_ch = dw_peek(&sc);
                if (next_ch == '{') {
                    /* MS-style __asm { ... }: reject any forbidden directive inside block. */
                    (void)dw_next(&sc);
                    dw_buf_t blk = { NULL, 0U, 0U, false };
                    int depth = 1;
                    while (depth > 0) {
                        int bc = dw_next(&sc);
                        if (bc < 0) { free(blk.data); return false; }
                        if (bc == '{') depth++;
                        else if (bc == '}') {
                            depth--;
                            if (depth == 0) break;
                        }
                        dw_buf_push(&blk, (uint8_t)bc);
                    }
                    bool bad = blk.oom || dw_asm_template_has_forbidden_dir(blk.data, blk.len);
                    free(blk.data);
                    if (bad) return false;
                    continue;
                }
                if (next_ch == '(') {
                    (void)dw_next(&sc); /* consume '(' */
                    dw_buf_t tpl = { NULL, 0U, 0U, false };
                    size_t   str_cnt = 0U;
                    for (;;) {
                        if (!dw_skip_ws_and_comments(&sc, false)) {
                            free(tpl.data);
                            return false;
                        }
                        int tc = dw_peek(&sc);
                        if (tc == ')' || tc == ':') break;
                        bool raw_s = false;
                        if (!dw_match_str_prefix(&sc, &raw_s)) {
                            /* Non-string-literal template (e.g. C++26 computed asm(expr)). */
                            free(tpl.data);
                            return false;
                        }
                        if (!dw_decode_string_literal(&sc, raw_s, &tpl)) {
                            free(tpl.data);
                            return false;
                        }
                        str_cnt++;
                    }
                    bool bad = (str_cnt == 0U) || tpl.oom ||
                               dw_asm_template_has_forbidden_dir(tpl.data, tpl.len);
                    free(tpl.data);
                    if (bad) return false;

                    /* Skip the remainder of asm(...), respecting parens/strings/comments. */
                    int depth = 1;
                    while (depth > 0) {
                        if (!dw_skip_ws_and_comments(&sc, false)) return false;
                        int rc = dw_peek(&sc);
                        if (rc < 0) return false;
                        if (rc == '\'') {
                            if (!dw_skip_char_literal(&sc)) return false;
                            continue;
                        }
                        bool raw_r = false;
                        if (dw_match_str_prefix(&sc, &raw_r)) {
                            if (!dw_decode_string_literal(&sc, raw_r, NULL)) return false;
                            continue;
                        }
                        (void)dw_next(&sc);
                        if (rc == '(') depth++;
                        else if (rc == ')') depth--;
                    }
                    continue;
                }
            }
            continue;
        }

        (void)dw_next(&sc);
    }
}

static size_t dw_build_clean_env(const char *tmp_dir, fci_env_kv_t *out, size_t cap) {
    static const char *const k_pass[] = {
        "PATH", "HOME", "USERPROFILE",
        "SYSTEMROOT", "SystemRoot", "WINDIR", "COMSPEC", "PATHEXT",
        "LANG", "LC_ALL", "LC_CTYPE", "TZ",
        "LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH",
        "SDKROOT", "DEVELOPER_DIR"
    };
    size_t n = 0U;
    for (size_t i = 0U; i < sizeof(k_pass) / sizeof(k_pass[0]) && n < cap; ++i) {
        const char *v = fci_getenv(k_pass[i]);
        if (v == NULL || v[0] == '\0') continue;
        bool dup = false;
        for (size_t j = 0U; j < n; ++j) {
#if defined(FCI_OS_WINDOWS)
            if (_stricmp(out[j].key, k_pass[i]) == 0) { dup = true; break; }
#else
            if (strcmp(out[j].key, k_pass[i]) == 0) { dup = true; break; }
#endif
        }
        if (!dup) {
            out[n].key = k_pass[i];
            out[n].val = v;
            n++;
        }
    }
    if (tmp_dir != NULL && tmp_dir[0] != '\0') {
        static const char *const k_tmp[] = { "TMPDIR", "TEMP", "TMP" };
        for (size_t i = 0U; i < sizeof(k_tmp) / sizeof(k_tmp[0]) && n < cap; ++i) {
            out[n].key = k_tmp[i];
            out[n].val = tmp_dir;
            n++;
        }
    }
    return n;
}

static bool dw_str_field(const JsonValue *obj, const char *key, char *out,
                         size_t cap) {
    JsonValue *v = NULL;
    if (json_obj_get(obj, key, &v) != JSON_OK || !json_is_string(v)) return false;
    const char *s = NULL;
    uint32_t    n = 0U;
    if (json_get_string(v, &s, &n) != JSON_OK || s == NULL ||
        n == 0U || (size_t)n >= cap) {
        return false;
    }
    for (uint32_t i = 0U; i < n; ++i) {
        if (s[i] == '\0') return false;
    }
    memcpy(out, s, (size_t)n);
    out[n] = '\0';
    return true;
}

static void dw_job_free(dw_job_t *job) {
    if (job == NULL) return;
    if (job->args != NULL) {
        for (size_t i = 0U; i < job->argc; ++i) free(job->args[i]);
        free(job->args);
    }
    job->args = NULL;
    job->argc = 0U;
}

static bool dw_parse_job(const char *body, size_t len, dw_job_t *job) {
    memset(job, 0, sizeof(*job));
    if (body == NULL || len == 0U || len > (size_t)DW_MAX_INPUT_BYTES) return false;
    JsonArena *ja = json_arena_create(NULL, 8192U);
    if (ja == NULL) return false;
    JsonError je = JSON_OK;
    JsonValue *root = json_parse(ja, body, len, &je);
    if (root == NULL || je != JSON_OK || !json_is_object(root)) {
        json_arena_destroy(ja);
        return false;
    }

    JsonValue *v = NULL;
    int64_t id = 0;
    if (json_obj_get(root, "id", &v) != JSON_OK || !json_is_integer(v) ||
        json_get_int(v, &id) != JSON_OK || id <= 0) {
        json_arena_destroy(ja);
        return false;
    }
    /* Capture job id before validating remaining fields so a malformed job
     * payload can still be reported back to the scheduler immediately. */
    job->id = (uint64_t)id;

    int64_t timeout = 0;
    bool ok = json_obj_get(root, "timeout_ms", &v) == JSON_OK && json_is_integer(v) &&
              json_get_int(v, &timeout) == JSON_OK && timeout > 0 &&
              (uint64_t)timeout <= FCI_DIST_MAX_JOB_TTL_MS &&
              dw_str_field(root, "input_key", job->input_key, sizeof(job->input_key)) &&
              dw_str_field(root, "lang", job->lang, sizeof(job->lang)) &&
              dw_is_hex64(job->input_key) && dw_lang_ok(job->lang);
    if (!ok) {
        json_arena_destroy(ja);
        return false;
    }
    job->timeout_ms = (uint32_t)timeout;

    if (json_obj_get(root, "args", &v) == JSON_OK) {
        if (!json_is_array(v)) {
            json_arena_destroy(ja);
            return false;
        }
        uint32_t n = 0U;
        if (json_get_arr_len(v, &n) != JSON_OK || n > (uint32_t)FCI_DIST_MAX_ARGS) {
            json_arena_destroy(ja);
            return false;
        }
        if (n > 0U) {
            job->args = (char **)calloc(n, sizeof(char *));
            if (job->args == NULL) {
                json_arena_destroy(ja);
                return false;
            }
        }
        for (uint32_t i = 0U; i < n; ++i) {
            JsonValue *item = NULL;
            const char *s = NULL;
            uint32_t    slen = 0U;
            if (json_arr_get(v, i, &item) != JSON_OK || !json_is_string(item) ||
                json_get_string(item, &s, &slen) != JSON_OK || s == NULL ||
                slen == 0U || slen >= (uint32_t)FCI_DIST_ARG_CAP) {
                json_arena_destroy(ja);
                dw_job_free(job);
                return false;
            }
            for (uint32_t k = 0U; k < slen; ++k) {
                if (s[k] == '\0') {
                    json_arena_destroy(ja);
                    dw_job_free(job);
                    return false;
                }
            }
            char *copy = (char *)malloc((size_t)slen + 1U);
            if (copy == NULL) {
                json_arena_destroy(ja);
                dw_job_free(job);
                return false;
            }
            memcpy(copy, s, (size_t)slen);
            copy[slen] = '\0';
            if (!fci_dist_worker_arg_safe(copy)) {
                free(copy);
                json_arena_destroy(ja);
                dw_job_free(job);
                return false;
            }
            job->args[i] = copy;
            job->argc++;
        }
    }
    json_arena_destroy(ja);
    return true;
}

static bool dw_http_call(dw_ctx_t *ctx, const char *method, const char *path,
                         const char *body, int *status_out) {
    fci_err_t err;
    fci_err_clear(&err);
    char  *resp = NULL;
    size_t rlen = 0U;
    int    status = 0;
    fci_status_t st = fci_dist_http_client_call(&ctx->sched, method, path, body,
                                                body != NULL ? strlen(body) : 0U,
                                                &status, &resp, &rlen, &err);
    free(resp);
    if (st != FCI_OK) return false;
    if (status_out != NULL) *status_out = status;
    return true;
}

static bool dw_register(dw_ctx_t *ctx) {
    char body[512];
    (void)snprintf(body, sizeof(body),
                   "{\"worker_id\":\"%s\",\"os\":\"%s\",\"arch\":\"%s\","
                   "\"compiler_id\":\"%s\",\"slots\":%u}",
                   ctx->worker_id, ctx->os, ctx->arch, ctx->compiler_id,
                   (unsigned)ctx->slots);
    int status = 0;
    bool ok = dw_http_call(ctx, "POST", "/dist/register", body, &status) &&
              status == 200;
    fci_mutex_lock(ctx->reg_mu);
    ctx->registered = ok;
    fci_mutex_unlock(ctx->reg_mu);
    return ok;
}

static bool dw_ensure_registered(dw_ctx_t *ctx) {
    fci_mutex_lock(ctx->reg_mu);
    bool reg = ctx->registered;
    fci_mutex_unlock(ctx->reg_mu);
    return reg || dw_register(ctx);
}

static void dw_report(dw_ctx_t *ctx, uint64_t job_id, bool success,
                      const char *object_key, int exit_code, const char *reason) {
    char path[64];
    char body[512];
    (void)snprintf(path, sizeof(path), "/dist/jobs/%llu/result",
                   (unsigned long long)job_id);
    if (success) {
        (void)snprintf(body, sizeof(body),
                       "{\"worker_id\":\"%s\",\"object_key\":\"%s\",\"exit_code\":%d}",
                       ctx->worker_id, object_key, exit_code);
    } else {
        char clean[FCI_DIST_ERROR_CAP];
        size_t n = 0U;
        while (reason != NULL && reason[n] != '\0' && n + 1U < sizeof(clean)) {
            unsigned char c = (unsigned char)reason[n];
            if (c < 0x20U || c == 0x7FU || c == '"' || c == '\\') c = (unsigned char)' ';
            memcpy(&clean[n], &c, 1U);
            n++;
        }
        clean[n] = '\0';
        (void)snprintf(body, sizeof(body),
                       "{\"worker_id\":\"%s\",\"error\":\"%s\"}",
                       ctx->worker_id, clean);
    }
    int status = 0;
    (void)dw_http_call(ctx, "POST", path, body, &status);
}

static void dw_heartbeat_main(void *arg) {
    dw_ctx_t *ctx = (dw_ctx_t *)arg;
    for (;;) {
        uint32_t rem = (uint32_t)DW_HEARTBEAT_MS;
        while (rem > 0U) {
            if (fci_dist_http_ctl_stopping(ctx->opts->ctl)) return;
            uint32_t step = (rem > 25U) ? 25U : rem;
            fci_sleep_ms(step);
            rem -= step;
        }
        if (fci_dist_http_ctl_stopping(ctx->opts->ctl)) return;
        char body[128];
        (void)snprintf(body, sizeof(body), "{\"worker_id\":\"%s\"}", ctx->worker_id);
        int status = 0;
        if (!dw_http_call(ctx, "POST", "/dist/heartbeat", body, &status) ||
            status == 404) {
            (void)dw_register(ctx);
        }
    }
}

static bool dw_fetch_input(dw_ctx_t *ctx, const dw_job_t *job, const char *path) {
    fci_digest_t digest;
    if (!fci_digest_from_hex(job->input_key, &digest)) return false;
    fci_err_t err;
    fci_err_clear(&err);
    bool hit = false;
    if (fci_remote_cas_fetch_blob(ctx->remote, &ctx->cas, &digest, &hit) != FCI_OK ||
        !hit) {
        return false;
    }
    if (fci_cas_get_blob(&ctx->cas, &digest, path, &hit, &err) != FCI_OK || !hit) {
        return false;
    }
    fci_digest_t got;
    uint64_t    bytes = 0U;
    if (fci_blake3_file(path, &got, &bytes, &err) != FCI_OK ||
        !fci_digest_eq(&got, &digest) || bytes > ctx->max_input) {
        return false;
    }
    return true;
}

static bool dw_build_argv(const dw_ctx_t *ctx, const dw_job_t *job,
                          const char *in_path, const char *out_path,
                          const char *argv[], size_t cap, size_t *argc_out) {
    size_t need = job->argc + 7U; /* compiler + args + -x lang -c in -o out */
    if (argv == NULL || argc_out == NULL || need > cap) return false;
    size_t k = 0U;
    argv[k++] = ctx->opts->compiler_path;
    for (size_t i = 0U; i < job->argc; ++i) argv[k++] = job->args[i];
    argv[k++] = "-x";
    argv[k++] = strcmp(job->lang, "c++") == 0 ? "c++-cpp-output" : "cpp-output";
    argv[k++] = "-c";
    argv[k++] = in_path;
    argv[k++] = "-o";
    argv[k++] = out_path;
    argv[k]   = NULL;
    *argc_out = k;
    return true;
}

static void dw_execute(dw_ctx_t *ctx, dw_job_t *job) {
    char job_dir[FCI_MAX_PATH];
    char job_tmp[FCI_MAX_PATH];
    char in_path[FCI_MAX_PATH];
    char out_path[FCI_MAX_PATH];
    int  n = snprintf(job_dir, sizeof(job_dir), "%s/jobs/%llu", ctx->work_root,
                      (unsigned long long)job->id);
    if (n <= 0 || (size_t)n >= sizeof(job_dir)) {
        dw_report(ctx, job->id, false, NULL, 0, "job path too long");
        return;
    }
    (void)fci_remove_tree(job_dir, NULL);
    fci_err_t err;
    fci_err_clear(&err);
    if (fci_mkdir_p(job_dir, &err) != FCI_OK) {
        dw_report(ctx, job->id, false, NULL, 0, "job directory failed");
        return;
    }
    if (fci_path_join(job_tmp, sizeof(job_tmp), job_dir, "tmp") != FCI_OK ||
        fci_path_join(in_path, sizeof(in_path), job_dir, "input.i") != FCI_OK ||
        fci_path_join(out_path, sizeof(out_path), job_dir, "output.o") != FCI_OK ||
        fci_mkdir_p(job_tmp, &err) != FCI_OK) {
        dw_report(ctx, job->id, false, NULL, 0, "job path too long");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }

    if (!dw_fetch_input(ctx, job, in_path)) {
        dw_report(ctx, job->id, false, NULL, 0, "input blob unavailable");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }

    uint8_t *in_buf = NULL;
    size_t   in_len = 0U;
    if (fci_read_file(in_path, (size_t)ctx->max_input, &in_buf, &in_len, &err) != FCI_OK ||
        !fci_dist_worker_input_safe(in_buf, in_len)) {
        free(in_buf);
        dw_report(ctx, job->id, false, NULL, 0, "input contains disallowed directive");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    free(in_buf);

    const char *argv[FCI_DIST_MAX_ARGS + 8U];
    size_t      argv_count = 0U;
    if (!dw_build_argv(ctx, job, in_path, out_path, argv,
                       sizeof(argv) / sizeof(argv[0]), &argv_count)) {
        dw_report(ctx, job->id, false, NULL, 0, "cannot build compiler argv");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }

    fci_env_kv_t clean_env[24];
    memset(clean_env, 0, sizeof(clean_env));
    size_t       clean_env_n = dw_build_clean_env(job_tmp, clean_env,
                                                  sizeof(clean_env) / sizeof(clean_env[0]));

    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = argv_count;
    spec.cwd              = job_dir;
    spec.env              = clean_env;
    spec.env_count        = clean_env_n;
    spec.clear_env        = true;
    /* Leave headroom so a killed compiler can still report before the
     * scheduler's end-to-end deadline expires. */
    spec.timeout_ms       = job->timeout_ms > 1000U ? job->timeout_ms - 500U
                                                    : job->timeout_ms;
    spec.max_output_bytes = DW_LOG_MAX;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_status_t st = fci_proc_run(&spec, &res, &err);

    if (st != FCI_OK) {
        dw_report(ctx, job->id, false, NULL, 0, "compiler spawn failed");
        fci_proc_result_free(&res);
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    if (res.timed_out) {
        dw_report(ctx, job->id, false, NULL, 0, "compiler timed out");
        fci_proc_result_free(&res);
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    if (res.exit_code != 0) {
        char reason[64];
        (void)snprintf(reason, sizeof(reason), "compiler exited %d", res.exit_code);
        if (!ctx->opts->quiet && res.stderr_buf != NULL) {
            (void)fprintf(stderr, "fastci dist-worker: job %llu: %s\n%s",
                          (unsigned long long)job->id, reason, res.stderr_buf);
        }
        dw_report(ctx, job->id, false, NULL, res.exit_code, reason);
        fci_proc_result_free(&res);
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    fci_proc_result_free(&res);

    fci_stat_t fst;
    if (!fci_is_regular_file(out_path) ||
        fci_stat(out_path, &fst) != FCI_OK || !fst.exists || fst.is_dir ||
        fst.size == 0U || fst.size > ctx->max_object) {
        dw_report(ctx, job->id, false, NULL, 0, "invalid compiler output");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    fci_digest_t obj_dig;
    uint64_t     obj_bytes = 0U;
    if (fci_blake3_file(out_path, &obj_dig, &obj_bytes, &err) != FCI_OK ||
        obj_bytes == 0U || obj_bytes > ctx->max_object) {
        dw_report(ctx, job->id, false, NULL, 0, "cannot hash compiler output");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    char obj_hex[FCI_DIST_KEY_CAP];
    fci_digest_to_hex(&obj_dig, obj_hex);
    if (fci_cas_put_blob(&ctx->cas, &obj_dig, out_path, &err) != FCI_OK) {
        dw_report(ctx, job->id, false, NULL, 0, "cannot store object in CAS");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    if (fci_remote_cas_push_blob_checked(ctx->remote, &ctx->cas, &obj_dig) != FCI_OK) {
        dw_report(ctx, job->id, false, NULL, 0, "object upload failed");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    dw_report(ctx, job->id, true, obj_hex, 0, NULL);
    (void)fci_remove_tree(job_dir, NULL);
}

static void dw_worker_main(void *arg) {
    dw_ctx_t *ctx = (dw_ctx_t *)arg;
    for (;;) {
        if (fci_dist_http_ctl_stopping(ctx->opts->ctl)) return;
        if (!dw_ensure_registered(ctx)) {
            fci_sleep_ms(ctx->poll_ms);
            continue;
        }
        char path[128];
        (void)snprintf(path, sizeof(path), "/dist/jobs/next?worker_id=%s",
                       ctx->worker_id);
        fci_err_t err;
        fci_err_clear(&err);
        char  *body = NULL;
        size_t blen = 0U;
        int    status = 0;
        fci_status_t st = fci_dist_http_client_call(&ctx->sched, "GET", path, NULL,
                                                    0U, &status, &body, &blen, &err);
        if (st != FCI_OK) {
            free(body);
            fci_sleep_ms(ctx->poll_ms);
            continue;
        }
        if (status == 204) {
            free(body);
            fci_sleep_ms(ctx->poll_ms);
            continue;
        }
        if (status == 404) {
            free(body);
            fci_mutex_lock(ctx->reg_mu);
            ctx->registered = false;
            fci_mutex_unlock(ctx->reg_mu);
            (void)dw_register(ctx);
            continue;
        }
        if (status != 200 || body == NULL) {
            free(body);
            fci_sleep_ms(ctx->poll_ms);
            continue;
        }
        dw_job_t job;
        bool parsed = dw_parse_job(body, blen, &job);
        free(body);
        if (!parsed) {
            if (job.id != 0U) {
                dw_report(ctx, job.id, false, NULL, 0, "invalid job payload");
            }
            dw_job_free(&job);
            continue;
        }
        dw_execute(ctx, &job);
        dw_job_free(&job);
    }
}

fci_status_t fci_dist_compiler_id(const char *compiler_path,
                                  char out[FCI_DIST_COMPILER_ID_CAP],
                                  fci_err_t *err) {
    if (out == NULL) return fci_err_set(err, FCI_ERR_INVAL, "invalid compiler id output");
    out[0] = '\0';
    if (compiler_path == NULL || compiler_path[0] == '\0') {
        return fci_err_set(err, FCI_ERR_INVAL, "compiler path required");
    }
    const char *base = compiler_path;
    for (const char *p = compiler_path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    const char *argv[2] = {compiler_path, "--version"};
    const fci_env_kv_t env[2] = {{"LC_ALL", "C"}, {"LANG", "C"}};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 2U;
    spec.env              = env;
    spec.env_count        = 2U;
    spec.timeout_ms       = 10000U;
    spec.max_output_bytes = DW_VERSION_MAX;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_status_t st = fci_proc_run(&spec, &res, err);
    if (st != FCI_OK) {
        fci_proc_result_free(&res);
        return st;
    }
    if (res.timed_out || res.exit_code != 0) {
        char msg[128];
        (void)snprintf(msg, sizeof(msg),
                       "compiler --version failed (exit=%d timeout=%d out=%zu)",
                       res.exit_code, res.timed_out ? 1 : 0, res.stdout_len);
        fci_proc_result_free(&res);
        return fci_err_set(err, FCI_ERR_SPAWN, "%s", msg);
    }
    const char *version = (res.stdout_buf != NULL && res.stdout_len > 0U)
                              ? res.stdout_buf
                              : res.stderr_buf;
    size_t version_len = (res.stdout_buf != NULL && res.stdout_len > 0U)
                             ? res.stdout_len
                             : res.stderr_len;
    if (version == NULL || version_len == 0U) {
        fci_proc_result_free(&res);
        return fci_err_set(err, FCI_ERR_SPAWN, "compiler produced no version output");
    }
    fci_blake3_t h;
    fci_blake3_init(&h);
    const char *tag = "fastci-dist-compiler-v1";
    fci_blake3_update(&h, tag, strlen(tag));
    uint8_t le[8];
    fci_store_le64(le, (uint64_t)strlen(base));
    fci_blake3_update(&h, le, 8U);
    fci_blake3_update(&h, base, strlen(base));
    size_t norm_len = 0U;
    for (size_t i = 0U; i < version_len; ++i) {
        if (version[i] != '\r') norm_len++;
    }
    fci_store_le64(le, (uint64_t)norm_len);
    fci_blake3_update(&h, le, 8U);
    for (size_t i = 0U; i < version_len; ++i) {
        char c = version[i];
        if (c == '\r') continue;
        fci_blake3_update(&h, &c, 1U);
    }
    fci_digest_t dig;
    fci_blake3_final(&h, &dig);
    fci_digest_to_hex(&dig, out);
    fci_proc_result_free(&res);
    return FCI_OK;
}

fci_status_t fci_dist_worker_run(const fci_dist_worker_opts_t *opts, fci_err_t *err) {
    if (opts == NULL || opts->scheduler_url == NULL || opts->scheduler_token == NULL ||
        opts->cas_url == NULL || opts->compiler_path == NULL ||
        opts->compiler_id == NULL || opts->work_root == NULL || opts->ctl == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist worker: missing required option");
    }
    if (!dw_id_ok(opts->worker_id) || !dw_is_hex64(opts->compiler_id)) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist worker: invalid id/compiler_id");
    }
    size_t work_len = strlen(opts->work_root);
    if (work_len == 0U || work_len >= (size_t)FCI_MAX_PATH) {
        return fci_err_set(err, FCI_ERR_LIMIT, "dist worker: invalid work_root");
    }
    if ((strchr(opts->compiler_path, '/') != NULL ||
         strchr(opts->compiler_path, '\\') != NULL) &&
        !fci_is_regular_file(opts->compiler_path)) {
        return fci_err_set(err, FCI_ERR_NOTFOUND, "dist worker: compiler not found");
    }
    const char *os   = opts->os != NULL ? opts->os : fci_os_host_name();
    const char *arch = opts->arch != NULL ? opts->arch : fci_os_arch_name();
    if (!dw_platform_ok(os) || !dw_platform_ok(arch)) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist worker: invalid platform");
    }
    uint32_t slots = (opts->slots == 0U) ? DW_DEFAULT_SLOTS : opts->slots;
    if (slots > DW_MAX_SLOTS) {
        return fci_err_set(err, FCI_ERR_LIMIT, "dist worker: too many slots");
    }

    dw_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.opts      = opts;
    ctx.slots     = slots;
    ctx.poll_ms   = (opts->poll_interval_ms > 0U) ? opts->poll_interval_ms
                                                   : DW_DEFAULT_POLL_MS;
    ctx.max_input = (opts->max_input_bytes > 0U) ? opts->max_input_bytes
                                                  : (uint64_t)DW_MAX_INPUT_BYTES;
    ctx.max_object = (opts->max_object_bytes > 0U) ? opts->max_object_bytes
                                                    : (uint64_t)DW_MAX_OBJECT_BYTES;
    (void)snprintf(ctx.worker_id, sizeof(ctx.worker_id), "%s", opts->worker_id);
    (void)snprintf(ctx.os, sizeof(ctx.os), "%s", os);
    (void)snprintf(ctx.arch, sizeof(ctx.arch), "%s", arch);
    (void)snprintf(ctx.compiler_id, sizeof(ctx.compiler_id), "%s", opts->compiler_id);
    (void)snprintf(ctx.work_root, sizeof(ctx.work_root), "%s", opts->work_root);
    ctx.reg_mu = fci_mutex_create();
    if (ctx.reg_mu == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "dist worker: OOM registration mutex");
    }
    if (fci_mkdir_p(ctx.work_root, err) != FCI_OK) {
        fci_mutex_destroy(ctx.reg_mu);
        return err != NULL && err->code != FCI_OK
                   ? err->code
                   : fci_err_set(err, FCI_ERR_IO, "dist worker: work root failed");
    }

    uint32_t http_ms = (opts->http_timeout_ms > 0U) ? opts->http_timeout_ms
                                                     : DW_DEFAULT_HTTP_MS;
    fci_dist_http_client_t sched;
    fci_err_clear(err);
    if (fci_dist_http_client_init(&sched, opts->scheduler_url, opts->scheduler_token,
                                  http_ms, err) != FCI_OK) {
        fci_mutex_destroy(ctx.reg_mu);
        return err != NULL && err->code != FCI_OK
                   ? err->code
                   : fci_err_set(err, FCI_ERR_INVAL, "dist worker: scheduler URL");
    }
    ctx.sched = sched;

    char cas_root[FCI_MAX_PATH];
    if (fci_path_join(cas_root, sizeof(cas_root), ctx.work_root, "cas") != FCI_OK ||
        fci_cas_open(&ctx.cas, cas_root, 1U, err) != FCI_OK) {
        fci_mutex_destroy(ctx.reg_mu);
        return err != NULL && err->code != FCI_OK
                   ? err->code
                   : fci_err_set(err, FCI_ERR_IO, "dist worker: CAS open failed");
    }
    fci_remote_cas_opts_t ropts;
    memset(&ropts, 0, sizeof(ropts));
    ropts.url          = opts->cas_url;
    ropts.bearer_token = opts->cas_token;
    ropts.timeout_ms   = http_ms;
    ctx.remote = fci_remote_cas_open(&ropts, err);
    if (ctx.remote == NULL) {
        fci_mutex_destroy(ctx.reg_mu);
        return err != NULL && err->code != FCI_OK
                   ? err->code
                   : fci_err_set(err, FCI_ERR_IO, "dist worker: remote CAS open failed");
    }
    if (!dw_register(&ctx)) {
        fci_remote_cas_close(ctx.remote);
        fci_mutex_destroy(ctx.reg_mu);
        return fci_err_set(err, FCI_ERR_IO, "dist worker: registration failed");
    }

    fci_thread_t *heartbeat = fci_thread_create(dw_heartbeat_main, &ctx);
    if (heartbeat == NULL) {
        fci_remote_cas_close(ctx.remote);
        fci_mutex_destroy(ctx.reg_mu);
        return fci_err_set(err, FCI_ERR_SPAWN, "dist worker: cannot start heartbeat");
    }
    fci_thread_t *threads[DW_MAX_SLOTS];
    memset(threads, 0, sizeof(threads));
    uint32_t started = 0U;
    for (uint32_t i = 0U; i < slots; ++i) {
        threads[i] = fci_thread_create(dw_worker_main, &ctx);
        if (threads[i] == NULL) break;
        started++;
    }
    if (started == 0U) {
        fci_dist_http_ctl_stop(opts->ctl);
        fci_thread_join(heartbeat);
        fci_remote_cas_close(ctx.remote);
        fci_mutex_destroy(ctx.reg_mu);
        return fci_err_set(err, FCI_ERR_SPAWN, "dist worker: cannot start slots");
    }
    if (!opts->quiet) {
        (void)fprintf(stderr,
                      "FastCi dist-worker '%s' registered: %s/%s compiler=%s slots=%u\n",
                      ctx.worker_id, ctx.os, ctx.arch, ctx.compiler_id,
                      (unsigned)started);
    }
    for (uint32_t i = 0U; i < started; ++i) {
        fci_thread_join(threads[i]);
    }
    fci_thread_join(heartbeat);
    fci_remote_cas_close(ctx.remote);
    fci_mutex_destroy(ctx.reg_mu);
    return FCI_OK;
}
