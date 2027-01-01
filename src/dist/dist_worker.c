/* FastCi - Distributed compilation worker.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "fastci/dist_worker.h"
#include "fastci/cas.h"
#include "fastci/dist_archive.h"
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
    char     request_key[FCI_DIST_KEY_CAP];
    char     input_key[FCI_DIST_KEY_CAP];
    char     lang[FCI_DIST_LANG_CAP];
    char     input_mode[FCI_DIST_INPUT_MODE_CAP];
    char     entry_path[FCI_DIST_ENTRY_CAP];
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
    char                          target_triple[FCI_DIST_TRIPLE_CAP];
    char                          sysroot_hash[FCI_DIST_KEY_CAP];
    char                          compiler_exec[FCI_MAX_PATH];
    char                          work_root[FCI_MAX_PATH];
    char                          bwrap_path[FCI_MAX_PATH];
    fci_dist_http_client_t        sched;
    fci_remote_cas_t             *remote;
    fci_cas_t                     cas;
    fci_mutex_t                  *reg_mu;
    uint64_t                      run_seq;
    bool                          registered;
    bool                          use_bwrap;
    uint32_t                      slots;
    uint64_t                      max_input;
    uint64_t                      max_object;
    uint32_t                      poll_ms;
} dw_ctx_t;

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

static bool dw_triple_ok(const char *s) {
    if (s == NULL || s[0] == '\0') return true;
    size_t n = strlen(s);
    if (n >= (size_t)FCI_DIST_TRIPLE_CAP) return false;
    for (size_t i = 0U; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (!(isalnum(c) || c == '-' || c == '_' || c == '.')) return false;
    }
    return !fci_path_has_parent_ref(s);
}

static bool dw_lang_ok(const char *s) {
    return s != NULL &&
           (strcmp(s, "c") == 0 || strcmp(s, "c++") == 0 ||
            strcmp(s, "msvc-c") == 0 || strcmp(s, "msvc-c++") == 0 ||
            strcmp(s, "rust") == 0);
}

static bool dw_is_msvc_lang(const char *lang) {
    return lang != NULL &&
           (strcmp(lang, "msvc-c") == 0 || strcmp(lang, "msvc-c++") == 0);
}

static bool dw_is_rust_lang(const char *lang) {
    return lang != NULL && strcmp(lang, "rust") == 0;
}

static bool dw_ident_ok(const char *s) {
    if (s == NULL || s[0] == '\0') return false;
    unsigned char c0 = (unsigned char)s[0];
    if (!(isalpha(c0) || c0 == '_')) return false;
    for (const char *p = s + 1; *p != '\0'; ++p) {
        unsigned char c = (unsigned char)*p;
        if (!(isalnum(c) || c == '_')) return false;
    }
    return true;
}

static bool dw_macro_token_forbidden(const char *tok, size_t len) {
    static const char *const k_bad[] = {
        "asm", "__asm", "__asm__", "_Pragma", "__pragma", "pragma",
        "__has_include", "__has_include_next", "__has_embed",
        "include", "include_next", "embed", "import",
        "incbin", "macro", "altmacro"
    };
    for (size_t i = 0U; i < sizeof(k_bad) / sizeof(k_bad[0]); ++i) {
        if (strlen(k_bad[i]) == len && memcmp(tok, k_bad[i], len) == 0) return true;
    }
    return false;
}

static bool dw_macro_value_ok(const char *val) {
    if (val == NULL) return false;
    for (const char *p = val; *p != '\0';) {
        unsigned char c = (unsigned char)*p;
        if (isalpha(c) || c == '_') {
            const char *start = p;
            while (isalnum((unsigned char)*p) || *p == '_') p++;
            if (dw_macro_token_forbidden(start, (size_t)(p - start))) return false;
        } else if (isdigit(c) || c == '.' || c == '+' || c == '-') {
            p++;
        } else {
            return false;
        }
    }
    return true;
}

static bool dw_macro_def_ok(const char *s) {
    if (s == NULL || s[0] == '\0') return false;
    const char *eq = strchr(s, '=');
    if (eq == NULL) return dw_ident_ok(s);
    size_t nlen = (size_t)(eq - s);
    if (nlen == 0U || nlen >= 128U) return false;
    char name[128];
    memcpy(name, s, nlen);
    name[nlen] = '\0';
    if (!dw_ident_ok(name)) return false;
    if (dw_macro_token_forbidden(name, nlen)) return false;
    const char *val = eq + 1;
    if (val[0] == '\0') return true;
    return dw_macro_value_ok(val);
}

static bool dw_str_in_list(const char *s, const char *const *list, size_t count) {
    for (size_t i = 0U; i < count; ++i) {
        if (strcmp(s, list[i]) == 0) return true;
    }
    return false;
}

static bool dw_chars_ok(const char *s, const char *extra) {
    if (s == NULL || s[0] == '\0') return false;
    if (fci_path_has_parent_ref(s)) return false;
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
        if (strncmp(arg, "-finput-charset=", 16U) == 0) {
            /* Restrict input charset strictly to ASCII/UTF-8 so alternate encodings
             * (e.g. EBCDIC) cannot bypass the ASCII source scanner. */
            static const char *const k_in_cs[] = {
                "UTF-8", "utf-8", "UTF8", "utf8", "ASCII", "ascii", "US-ASCII", "us-ascii"
            };
            return dw_str_in_list(arg + 16U, k_in_cs, sizeof(k_in_cs) / sizeof(k_in_cs[0]));
        }
        if (strncmp(arg, "-fexec-charset=", 15U) == 0) {
            return dw_chars_ok(arg + 15U, "._-");
        }
        return false;
    }

    return false;
}

static bool dw_arg_safe_msvc(const char *arg, bool archive_mode) {
    if (arg == NULL) return false;
    size_t n = strlen(arg);
    if (n < 2U || n >= (size_t)FCI_DIST_ARG_CAP) return false;
    if (arg[0] != '/' && arg[0] != '-') return false;

    const char *body = arg + 1;
    if (archive_mode && body[0] == 'I' && body[1] != '\0') {
        return strcmp(body + 1, ".") == 0 || fci_dist_archive_path_safe(body + 1);
    }
    for (size_t i = 1U; i < n; ++i) {
        unsigned char c = (unsigned char)arg[i];
        if (c <= 0x20U || c >= 0x7FU) return false;
        if (c == '/' || c == '\\' || c == '@' || c == '\'' || c == '"' ||
            c == '`' || c == '$' || c == ';' || c == '|' || c == '&' ||
            c == '<' || c == '>' || c == '*' || c == '?') {
            return false;
        }
    }
    if (archive_mode) {
        if (body[0] == 'D' && dw_macro_def_ok(body + 1)) return true;
        if (body[0] == 'U' && dw_ident_ok(body + 1)) return true;
    }

    static const char *const k_msvc_exact[] = {
        "O1", "O2", "Od", "Ox", "Ot", "Os", "Oy", "Oy-", "Oi", "Oi-",
        "Ob0", "Ob1", "Ob2", "Ob3",
        "W0", "W1", "W2", "W3", "W4", "Wall", "WX", "WX-", "w",
        "MD", "MDd", "MT", "MTd", "LD", "LDd",
        "EHsc", "EHa", "EHs", "EHc", "EHs-", "EHc-", "GX", "GX-",
        "GS", "GS-", "GR", "GR-", "GF", "GF-", "Gy", "Gy-", "Gw", "Gw-",
        "GT", "GA", "Gd", "Gr", "Gz", "Gv",
        "nologo", "utf-8", "permissive-", "permissive", "bigobj", "J", "TC", "TP",
        "fp:precise", "fp:fast", "fp:strict", "fp:except", "fp:except-",
        "Qspectre", "Qpar", "guard:cf", "guard:cf-", "sdl", "sdl-",
        "volatile:iso", "volatile:ms",
        "diagnostics:classic", "diagnostics:column", "diagnostics:caret",
        "fdist-fail", "fdist-hang"
    };
    if (dw_str_in_list(body, k_msvc_exact, sizeof(k_msvc_exact) / sizeof(k_msvc_exact[0]))) {
        return true;
    }
    if (strncmp(body, "std:", 4U) == 0) {
        return dw_chars_ok(body + 4U, "+_.-");
    }
    if (strncmp(body, "arch:", 5U) == 0) {
        return dw_chars_ok(body + 5U, "._-");
    }
    if (strncmp(body, "Zc:", 3U) == 0) {
        /* Reject /Zc:trigraphs which enables Phase-1 trigraph smuggling. */
        if (strcmp(body + 3U, "trigraphs") == 0) return false;
        return dw_chars_ok(body + 3U, "_-");
    }
    if (strncmp(body, "favor:", 6U) == 0) {
        static const char *const k_fav[] = { "blend", "ATOM", "AMD64", "INTEL64" };
        return dw_str_in_list(body + 6U, k_fav, sizeof(k_fav) / sizeof(k_fav[0]));
    }
    if ((strncmp(body, "wd", 2U) == 0 || strncmp(body, "we", 2U) == 0 ||
         strncmp(body, "wo", 2U) == 0 || strncmp(body, "w1", 2U) == 0 ||
         strncmp(body, "w2", 2U) == 0 || strncmp(body, "w3", 2U) == 0 ||
         strncmp(body, "w4", 2U) == 0) &&
        dw_digits_ok(body + 2U, false)) {
        return true;
    }
    return false;
}

static bool dw_arg_safe_rust(const char *arg) {
    if (arg == NULL) return false;
    size_t n = strlen(arg);
    if (n < 2U || n >= (size_t)FCI_DIST_ARG_CAP || arg[0] != '-') return false;
    for (size_t i = 0U; i < n; ++i) {
        unsigned char c = (unsigned char)arg[i];
        if (c <= 0x20U || c >= 0x7FU) return false;
        if (c == '/' || c == '\\' || c == '@' || c == '\'' || c == '"' ||
            c == '`' || c == '$' || c == ';' || c == '|' || c == '&' ||
            c == '<' || c == '>' || c == '*' || c == '?' || c == ':') {
            return false;
        }
    }
    static const char *const k_rs_exact[] = {
        "-O", "-g0", "-fdist-fail", "-fdist-hang"
    };
    if (dw_str_in_list(arg, k_rs_exact, sizeof(k_rs_exact) / sizeof(k_rs_exact[0]))) {
        return true;
    }
    if (strncmp(arg, "--edition=", 10U) == 0) {
        static const char *const k_ed[] = { "2015", "2018", "2021", "2024" };
        return dw_str_in_list(arg + 10U, k_ed, sizeof(k_ed) / sizeof(k_ed[0]));
    }
    if (strncmp(arg, "--crate-type=", 13U) == 0) {
        /* Only non-linking library crate types are safe for distributed compile:
         * bin/cdylib/dylib/staticlib may invoke a host linker or archiver. */
        static const char *const k_ct[] = { "lib", "rlib" };
        return dw_str_in_list(arg + 13U, k_ct, sizeof(k_ct) / sizeof(k_ct[0]));
    }
    if (strncmp(arg, "--crate-name=", 13U) == 0) {
        return dw_ident_ok(arg + 13U);
    }
    if (strncmp(arg, "--cap-lints=", 12U) == 0) {
        static const char *const k_cl[] = { "allow", "warn", "deny", "forbid" };
        return dw_str_in_list(arg + 12U, k_cl, sizeof(k_cl) / sizeof(k_cl[0]));
    }
    if (strncmp(arg, "--target=", 9U) == 0) {
        /* Disallow '.' so custom target spec JSON files (e.g. evil.json with
         * "linker": "/bin/sh") can never be loaded from the archive cwd. */
        return dw_chars_ok(arg + 9U, "_-");
    }
    if (strncmp(arg, "--cfg=", 6U) == 0) {
        return dw_ident_ok(arg + 6U);
    }
    if (strncmp(arg, "--emit=", 7U) == 0) {
        /* Disallow "link" which invokes the host linker. */
        const char *p = arg + 7U;
        if (*p == '\0') return false;
        while (*p != '\0') {
            const char *comma = strchr(p, ',');
            size_t tlen = (comma != NULL) ? (size_t)(comma - p) : strlen(p);
            if (tlen == 0U || tlen >= 16U) return false;
            char tok[16];
            memcpy(tok, p, tlen);
            tok[tlen] = '\0';
            if (strcmp(tok, "obj") != 0 && strcmp(tok, "metadata") != 0) {
                return false;
            }
            if (comma == NULL) break;
            p = comma + 1;
            if (*p == '\0') return false;
        }
        return true;
    }
    if ((arg[1] == 'A' || arg[1] == 'W' || arg[1] == 'D' || arg[1] == 'F') &&
        arg[2] != '\0') {
        return dw_chars_ok(arg + 2U, "_-");
    }
    if (strncmp(arg, "-Copt-level=", 12U) == 0) {
        static const char *const k_ol[] = { "0", "1", "2", "3", "s", "z" };
        return dw_str_in_list(arg + 12U, k_ol, sizeof(k_ol) / sizeof(k_ol[0]));
    }
    if (strncmp(arg, "-Ccodegen-units=", 16U) == 0) {
        return dw_digits_ok(arg + 16U, false);
    }
    if (strncmp(arg, "-Cpanic=", 8U) == 0) {
        return strcmp(arg + 8U, "unwind") == 0 || strcmp(arg + 8U, "abort") == 0;
    }
    if (strncmp(arg, "-Coverflow-checks=", 18U) == 0 ||
        strncmp(arg, "-Cdebug-assertions=", 19U) == 0 ||
        strncmp(arg, "-Cforce-frame-pointers=", 23U) == 0) {
        const char *eq = strchr(arg, '=');
        static const char *const k_bool[] = {
            "yes", "no", "on", "off", "y", "n", "true", "false"
        };
        return eq != NULL && dw_str_in_list(eq + 1U, k_bool, sizeof(k_bool) / sizeof(k_bool[0]));
    }
    if (strncmp(arg, "-Cembed-bitcode=", 16U) == 0) {
        return strcmp(arg + 16U, "yes") == 0 || strcmp(arg + 16U, "no") == 0;
    }
    if (strncmp(arg, "-Cdebuginfo=", 12U) == 0) {
        return strcmp(arg + 12U, "0") == 0 || strcmp(arg + 12U, "none") == 0;
    }
    if (strncmp(arg, "-Cstrip=", 8U) == 0) {
        static const char *const k_st[] = { "none", "debuginfo", "symbols" };
        return dw_str_in_list(arg + 8U, k_st, sizeof(k_st) / sizeof(k_st[0]));
    }
    if (strncmp(arg, "-Crelocation-model=", 19U) == 0) {
        static const char *const k_rm[] = {
            "static", "pic", "pie", "dynamic-no-pic", "ropi", "rwpi", "ropi-rwpi", "default"
        };
        return dw_str_in_list(arg + 19U, k_rm, sizeof(k_rm) / sizeof(k_rm[0]));
    }
    if (strncmp(arg, "-Ctarget-cpu=", 13U) == 0) {
        return dw_chars_ok(arg + 13U, "._-");
    }
    if (strncmp(arg, "-Ctarget-feature=", 17U) == 0) {
        return dw_chars_ok(arg + 17U, "+-._,");
    }
    return false;
}

bool fci_dist_worker_arg_safe_ex(const char *lang, const char *input_mode,
                                 const char *arg) {
    if (lang == NULL || arg == NULL) return false;
    bool archive_mode = (input_mode != NULL && strcmp(input_mode, "archive") == 0);
    if (input_mode != NULL && !archive_mode && strcmp(input_mode, "preproc") != 0) {
        return false;
    }
    if (strcmp(lang, "c") == 0 || strcmp(lang, "c++") == 0) {
        if (archive_mode) {
            if (strncmp(arg, "-I", 2U) == 0 && arg[2] != '\0') {
                return strcmp(arg + 2U, ".") == 0 || fci_dist_archive_path_safe(arg + 2U);
            }
            if (strncmp(arg, "-D", 2U) == 0) return dw_macro_def_ok(arg + 2U);
            if (strncmp(arg, "-U", 2U) == 0) return dw_ident_ok(arg + 2U);
        }
        return fci_dist_worker_arg_safe(arg);
    }
    if (dw_is_msvc_lang(lang)) {
        return dw_arg_safe_msvc(arg, archive_mode);
    }
    if (dw_is_rust_lang(lang)) {
        return dw_arg_safe_rust(arg);
    }
    return false;
}

bool fci_dist_worker_arg_safe_for_lang(const char *lang, const char *arg) {
    return fci_dist_worker_arg_safe_ex(lang, "preproc", arg);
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
    for (;;) {
        size_t p = sc->pos;
        if (p < sc->len && sc->buf[p] == '\\') {
            p += 1U;
        } else {
            /* Do not treat `??/` as a line splice: Clang/GCC default modes do
             * not translate trigraphs, so doing so desyncs the scanner from the
             * compiler. Trigraph sequences are rejected up front instead. */
            break;
        }
        /* GCC/Clang accept trailing horizontal spaces/tabs before the newline. */
        while (p < sc->len && (sc->buf[p] == ' ' || sc->buf[p] == '\t')) {
            p++;
        }
        if (p < sc->len && sc->buf[p] == '\n') {
            sc->pos = p + 1U;
        } else if (p + 1U < sc->len && sc->buf[p] == '\r' && sc->buf[p + 1U] == '\n') {
            sc->pos = p + 2U;
        } else if (p < sc->len && sc->buf[p] == '\r') {
            sc->pos = p + 1U;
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
        } else if (esc == 'N') {
            /* C23 `\N{NAME}` named UCN: reject instead of mis-decoding into
             * literal text that could hide an inline-asm directive. */
            if (dw_peek(sc) == '{') return false;
            decoded = (uint8_t)'N';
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

static bool dw_archive_include_target_safe(dw_scan_t *sc) {
    if (!dw_skip_ws_and_comments(sc, true)) return false;
    int open = dw_peek(sc);
    if (open != '"' && open != '<') return false;
    int close = (open == '"') ? '"' : '>';
    (void)dw_next(sc);
    char target[FCI_DIST_ARCHIVE_PATH_MAX];
    size_t n = 0U;
    for (;;) {
        int ch = dw_next(sc);
        if (ch < 0 || ch == '\n' || ch == '\r') return false;
        if (ch == close) break;
        if (n + 1U >= sizeof(target)) return false;
        target[n++] = (char)ch;
    }
    target[n] = '\0';
    if (n == 0U) return false;
    if (open == '"') {
        return fci_dist_archive_path_safe(target);
    }
    /* System header <...>: reject leading slash, backslash, drive letter, or '..'. */
    if (target[0] == '/' || target[0] == '\\' || fci_path_has_parent_ref(target)) {
        return false;
    }
    for (size_t i = 0U; i < n; ++i) {
        unsigned char c = (unsigned char)target[i];
        if (c == '\\' || c == ':' || c <= 0x20U || c >= 0x7FU) return false;
        if (!(isalnum(c) || c == '_' || c == '.' || c == '-' || c == '+' || c == '/')) {
            return false;
        }
    }
    return true;
}

static bool dw_pragma_text_forbidden(const uint8_t *data, size_t len) {
    size_t i = 0U;
    while (i < len) {
        unsigned char c = data[i];
        if (isalpha(c) || c == '_') {
            size_t start = i;
            while (i < len && (isalnum(data[i]) || data[i] == '_')) i++;
            size_t ilen = i - start;
            if ((ilen == 13U && memcmp(data + start, "include_alias", 13U) == 0) ||
                (ilen == 7U  && memcmp(data + start, "comment", 7U) == 0) ||
                (ilen == 6U  && memcmp(data + start, "import", 6U) == 0)) {
                return true;
            }
            continue;
        }
        i++;
    }
    return false;
}

static bool dw_scan_c_source(const uint8_t *buf, size_t len, bool archive_mode) {
    if (buf == NULL) return len == 0U;
    for (size_t i = 0U; i < len; ++i) {
        if (buf[i] == 0U) return false;
    }
    dw_scan_t sc = { buf, len, 0U };
    /* Skip optional UTF-8 BOM. */
    if (len >= 3U && buf[0] == 0xEFU && buf[1] == 0xBBU && buf[2] == 0xBFU) {
        sc.pos = 3U;
    }
    bool at_line_start = true;

    for (;;) {
        int ch = dw_peek(&sc);
        if (ch < 0) return true;

        if (ch == ' ' || ch == '\t' || ch == '\v' || ch == '\f') {
            (void)dw_next(&sc);
            continue;
        }
        if (ch == '\n' || ch == '\r') {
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
        /* Reject token pasting (##, %:%: or trigraph-spelled digraphs) and
         * trigraph '#' so preprocessing cannot synthesize asm/_Pragma/include
         * tokens or hide them from the literal scanners. */
        if (ch == '#' && dw_peek_at(&sc, 1U) == '#') return false;
        if (ch == '%' && dw_peek_at(&sc, 1U) == ':' &&
            dw_peek_at(&sc, 2U) == '%' && dw_peek_at(&sc, 3U) == ':') return false;
        if (ch == '?' && dw_peek_at(&sc, 1U) == '?' &&
            dw_peek_at(&sc, 2U) == '=') return false;

        /* Preprocessor directives: recognize '#', digraph '%:', and trigraph '??='. */
        bool is_hash = false;
        if (at_line_start) {
            if (ch == '#') {
                (void)dw_next(&sc);
                is_hash = true;
            } else if (ch == '%' && dw_peek_at(&sc, 1U) == ':') {
                (void)dw_next(&sc);
                (void)dw_next(&sc);
                is_hash = true;
            } else if (ch == '?' && dw_peek_at(&sc, 1U) == '?' &&
                       dw_peek_at(&sc, 2U) == '=') {
                (void)dw_next(&sc);
                (void)dw_next(&sc);
                (void)dw_next(&sc);
                is_hash = true;
            }
        }
        if (is_hash) {
            if (!dw_skip_ws_and_comments(&sc, true)) return false;
            int dch = dw_peek(&sc);
            if (dw_is_ident_start(dch)) {
                char dir[32];
                size_t dlen = dw_read_ident(&sc, dir, sizeof(dir));
                if (dlen < sizeof(dir)) {
                    if (strcmp(dir, "include_next") == 0 ||
                        strcmp(dir, "import") == 0 ||
                        strcmp(dir, "embed") == 0) {
                        return false;
                    }
                    if (strcmp(dir, "include") == 0) {
                        if (!archive_mode || !dw_archive_include_target_safe(&sc)) {
                            return false;
                        }
                    } else if (strcmp(dir, "pragma") == 0) {
                        dw_buf_t pbuf = { NULL, 0U, 0U, false };
                        while ((ch = dw_peek(&sc)) >= 0 && ch != '\n' && ch != '\r') {
                            dw_buf_push(&pbuf, (uint8_t)dw_next(&sc));
                        }
                        bool bad = pbuf.oom || dw_pragma_text_forbidden(pbuf.data, pbuf.len);
                        free(pbuf.data);
                        if (bad) return false;
                        continue;
                    } else if (strcmp(dir, "define") == 0) {
                        /* Scan macro replacement tokens instead of skipping the line so
                         * macro-aliased `__asm__` or forbidden directives cannot slip by. */
                        at_line_start = false;
                        continue;
                    } else if (strcmp(dir, "if") == 0 || strcmp(dir, "elif") == 0) {
                        /* Scan condition tokens so __has_include / __has_embed are checked. */
                        at_line_start = false;
                        continue;
                    }
                }
            }
            while ((ch = dw_peek(&sc)) >= 0 && ch != '\n' && ch != '\r') (void)dw_next(&sc);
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
                (strcmp(ident, "__has_include_next") == 0 ||
                 strcmp(ident, "__has_embed") == 0)) {
                return false;
            }
            if (ilen < sizeof(ident) && strcmp(ident, "__has_include") == 0) {
                if (!archive_mode) return false;
                if (!dw_skip_ws_and_comments(&sc, false) || dw_next(&sc) != '(') {
                    return false;
                }
                if (!dw_archive_include_target_safe(&sc)) return false;
                if (!dw_skip_ws_and_comments(&sc, false) || dw_next(&sc) != ')') {
                    return false;
                }
                continue;
            }
            if (ilen < sizeof(ident) &&
                (strcmp(ident, "_Pragma") == 0 || strcmp(ident, "__pragma") == 0)) {
                if (!dw_skip_ws_and_comments(&sc, false) || dw_peek(&sc) != '(') {
                    return false;
                }
                (void)dw_next(&sc);
                dw_buf_t pbuf = { NULL, 0U, 0U, false };
                if (strcmp(ident, "_Pragma") == 0) {
                    if (!dw_skip_ws_and_comments(&sc, false)) {
                        free(pbuf.data);
                        return false;
                    }
                    bool pr_raw = false;
                    if (!dw_match_str_prefix(&sc, &pr_raw) ||
                        !dw_decode_string_literal(&sc, pr_raw, &pbuf) ||
                        !dw_skip_ws_and_comments(&sc, false) ||
                        dw_next(&sc) != ')') {
                        free(pbuf.data);
                        return false;
                    }
                } else {
                    int depth = 1;
                    while (depth > 0) {
                        int pc = dw_next(&sc);
                        if (pc < 0) { free(pbuf.data); return false; }
                        if (pc == '(') depth++;
                        else if (pc == ')') {
                            depth--;
                            if (depth == 0) break;
                        }
                        dw_buf_push(&pbuf, (uint8_t)pc);
                    }
                }
                bool bad = pbuf.oom || dw_pragma_text_forbidden(pbuf.data, pbuf.len);
                free(pbuf.data);
                if (bad) return false;
                continue;
            }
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
                /* Reject any bare asm/__asm/__asm__ identifier, including
                 * macro-forwarded forms such as `ID(__asm__)("...")` and
                 * `#define A __asm__`; legitimate GNU asm is followed by a
                 * qualifier, `(` or `{` (handled above). */
                return false;
            }
            continue;
        }

        (void)dw_next(&sc);
    }
}

bool fci_dist_worker_input_safe(const uint8_t *buf, size_t len) {
    if (buf != NULL) {
        for (size_t i = 0U; i + 2U < len; ++i) {
            if (buf[i] == '?' && buf[i + 1U] == '?' && buf[i + 2U] == '/') {
                /* Trigraph line splice: Clang/GCC translation differs by mode;
                 * fail closed rather than risk a scanner/compiler desync. */
                return false;
            }
        }
    }
    return dw_scan_c_source(buf, len, false);
}

static bool dw_rs_skip_ws_comments(const uint8_t *buf, size_t len, size_t *pos) {
    while (*pos < len) {
        uint8_t c = buf[*pos];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f') {
            (*pos)++;
            continue;
        }
        if (c == '/' && *pos + 1U < len && buf[*pos + 1U] == '/') {
            *pos += 2U;
            while (*pos < len && buf[*pos] != '\n') (*pos)++;
            continue;
        }
        if (c == '/' && *pos + 1U < len && buf[*pos + 1U] == '*') {
            *pos += 2U;
            int depth = 1;
            while (*pos < len && depth > 0) {
                if (buf[*pos] == '/' && *pos + 1U < len && buf[*pos + 1U] == '*') {
                    depth++;
                    *pos += 2U;
                } else if (buf[*pos] == '*' && *pos + 1U < len && buf[*pos + 1U] == '/') {
                    depth--;
                    *pos += 2U;
                } else {
                    (*pos)++;
                }
            }
            if (depth != 0) return false;
            continue;
        }
        break;
    }
    return true;
}

static bool dw_rs_decode_raw_string(const uint8_t *buf, size_t len, size_t *pos,
                                    dw_buf_t *out) {
    /* Current *pos points at first '#' or '"' after 'r' (or 'br'/'cr'). */
    size_t hashes = 0U;
    while (*pos < len && buf[*pos] == '#') {
        hashes++;
        (*pos)++;
    }
    if (*pos >= len || buf[*pos] != '"') return false;
    (*pos)++;
    while (*pos < len) {
        if (buf[*pos] == '"') {
            size_t end_pos = *pos + 1U;
            size_t matched = 0U;
            while (matched < hashes && end_pos < len && buf[end_pos] == '#') {
                matched++;
                end_pos++;
            }
            if (matched == hashes) {
                *pos = end_pos;
                return out == NULL || !out->oom;
            }
        }
        if (out != NULL) dw_buf_push(out, buf[*pos]);
        (*pos)++;
    }
    return false;
}

static bool dw_rs_decode_string(const uint8_t *buf, size_t len, size_t *pos,
                                dw_buf_t *out) {
    if (*pos >= len || buf[*pos] != '"') return false;
    (*pos)++;
    while (*pos < len) {
        uint8_t c = buf[(*pos)++];
        if (c == '"') return out == NULL || !out->oom;
        if (c != '\\') {
            if (out != NULL) dw_buf_push(out, c);
            continue;
        }
        if (*pos >= len) return false;
        uint8_t esc = buf[(*pos)++];
        if (esc == '\n' || (esc == '\r' && *pos < len && buf[*pos] == '\n')) {
            if (esc == '\r') (*pos)++;
            while (*pos < len && (buf[*pos] == ' ' || buf[*pos] == '\t' ||
                                  buf[*pos] == '\n' || buf[*pos] == '\r')) {
                (*pos)++;
            }
            continue;
        }
        uint8_t dec = esc;
        if (esc == 'n') dec = '\n';
        else if (esc == 'r') dec = '\r';
        else if (esc == 't') dec = '\t';
        else if (esc == '0') dec = '\0';
        else if (esc == 'x') {
            if (*pos + 2U > len) return false;
            int h1 = dw_hex_val((int)buf[*pos]);
            int h2 = dw_hex_val((int)buf[*pos + 1U]);
            if (h1 < 0 || h2 < 0) return false;
            *pos += 2U;
            dec = (uint8_t)((h1 << 4) | h2);
        } else if (esc == 'u' && *pos < len && buf[*pos] == '{') {
            (*pos)++;
            uint32_t cp = 0U;
            size_t digs = 0U;
            while (*pos < len && buf[*pos] != '}') {
                uint8_t ch = buf[(*pos)++];
                if (ch == '_') continue;
                int hv = dw_hex_val((int)ch);
                if (hv < 0) return false;
                cp = (cp << 4U) | (uint32_t)hv;
                digs++;
            }
            if (*pos >= len || buf[*pos] != '}' || digs == 0U) return false;
            (*pos)++;
            dec = (cp <= 0x7FU) ? (uint8_t)cp : (uint8_t)'?';
        }
        if (out != NULL) dw_buf_push(out, dec);
    }
    return false;
}

/* Skip any Rust string/raw-string/char literal at *pos. Returns:
 *   1 if a literal was consumed (decoded into `out` when non-NULL),
 *   0 if *pos does not start a literal,
 *  -1 on malformed literal / OOM. */
static int dw_rs_consume_literal(const uint8_t *buf, size_t len, size_t *pos,
                                 dw_buf_t *out) {
    uint8_t c = buf[*pos];
    if (c == '"') {
        return dw_rs_decode_string(buf, len, pos, out) ? 1 : -1;
    }
    if ((c == 'b' || c == 'c') && *pos + 1U < len && buf[*pos + 1U] == '"') {
        (*pos)++;
        return dw_rs_decode_string(buf, len, pos, out) ? 1 : -1;
    }
    if ((c == 'b' || c == 'c') && *pos + 2U < len && buf[*pos + 1U] == 'r' &&
        (buf[*pos + 2U] == '#' || buf[*pos + 2U] == '"')) {
        *pos += 2U;
        return dw_rs_decode_raw_string(buf, len, pos, out) ? 1 : -1;
    }
    if (c == 'r' && *pos + 1U < len && (buf[*pos + 1U] == '#' || buf[*pos + 1U] == '"')) {
        size_t probe = *pos + 1U;
        while (probe < len && buf[probe] == '#') probe++;
        if (probe < len && buf[probe] == '"') {
            (*pos)++;
            return dw_rs_decode_raw_string(buf, len, pos, out) ? 1 : -1;
        }
    }
    if (c == '\'') {
        if (*pos + 2U < len && buf[*pos + 1U] == '\\') {
            *pos += 2U;
            while (*pos < len && buf[*pos] != '\'' && buf[*pos] != '\n') {
                if (buf[*pos] == '\\' && *pos + 1U < len) *pos += 2U;
                else (*pos)++;
            }
            if (*pos < len && buf[*pos] == '\'') (*pos)++;
            return 1;
        }
        if (*pos + 2U < len && buf[*pos + 2U] == '\'') {
            *pos += 3U;
            return 1;
        }
        return 0;
    }
    return 0;
}

static bool dw_scan_rust_source(const uint8_t *buf, size_t len) {
    if (buf == NULL) return len == 0U;
    for (size_t i = 0U; i < len; ++i) {
        if (buf[i] == 0U) return false;
    }
    size_t pos = 0U;
    if (len >= 3U && buf[0] == 0xEFU && buf[1] == 0xBBU && buf[2] == 0xBFU) {
        pos = 3U;
    }
    bool in_use          = false;
    bool prev_was_colon2 = false;
    while (pos < len) {
        if (!dw_rs_skip_ws_comments(buf, len, &pos)) return false;
        if (pos >= len) break;
        uint8_t c = buf[pos];

        /* Reject `path =` anywhere inside #[...] or #![...] attributes, including
         * nested wrappers such as #[cfg_attr(all(), path = "/etc/passwd")]. */
        if (c == '#') {
            pos++;
            if (pos < len && buf[pos] == '!') pos++;
            if (!dw_rs_skip_ws_comments(buf, len, &pos)) return false;
            if (pos < len && buf[pos] == '[') {
                pos++;
                int depth = 1;
                while (pos < len && depth > 0) {
                    if (!dw_rs_skip_ws_comments(buf, len, &pos)) return false;
                    if (pos >= len) return false;
                    int lit = dw_rs_consume_literal(buf, len, &pos, NULL);
                    if (lit < 0) return false;
                    if (lit > 0) continue;
                    uint8_t ac = buf[pos];
                    if (ac == '[') { depth++; pos++; continue; }
                    if (ac == ']') { depth--; pos++; continue; }
                    if (isalpha(ac) || ac == '_') {
                        size_t s = pos;
                        while (pos < len && (isalnum(buf[pos]) || buf[pos] == '_')) pos++;
                        size_t alen = pos - s;
                        if (alen == 4U && memcmp(buf + s, "path", 4U) == 0) {
                            size_t probe = pos;
                            if (!dw_rs_skip_ws_comments(buf, len, &probe)) return false;
                            if (probe < len && buf[probe] == '=') return false;
                        }
                        if ((alen == 4U && memcmp(buf + s, "link", 4U) == 0) ||
                            (alen == 10U && memcmp(buf + s, "proc_macro", 10U) == 0) ||
                            (alen == 17U && memcmp(buf + s, "proc_macro_derive", 17U) == 0) ||
                            (alen == 20U && memcmp(buf + s, "proc_macro_attribute", 20U) == 0)) {
                            return false;
                        }
                        /* Compile-time file/env macros are just as dangerous
                         * inside attribute token streams (`#[doc = include_str!(...)]`). */
                        if ((alen == 11U && memcmp(buf + s, "include_str", 11U) == 0) ||
                            (alen == 13U && memcmp(buf + s, "include_bytes", 13U) == 0) ||
                            (alen == 11U && memcmp(buf + s, "global_asm", 11U) == 0) ||
                            (alen == 9U && memcmp(buf + s, "naked_asm", 9U) == 0)) {
                            return false;
                        }
                        if ((alen == 3U && memcmp(buf + s, "env", 3U) == 0) ||
                            (alen == 10U && memcmp(buf + s, "option_env", 10U) == 0) ||
                            (alen == 7U && memcmp(buf + s, "include", 7U) == 0)) {
                            size_t probe = pos;
                            if (!dw_rs_skip_ws_comments(buf, len, &probe)) return false;
                            if (probe < len && buf[probe] == '!') return false;
                        }
                        continue;
                    }
                    pos++;
                }
                if (depth != 0) return false;
            }
            prev_was_colon2 = false;
            continue;
        }

        /* Reject dynamic macro-name invocation `$ident!` (macro_rules! bypass). */
        if (c == '$') {
            pos++;
            if (pos < len && (isalpha(buf[pos]) || buf[pos] == '_')) {
                while (pos < len && (isalnum(buf[pos]) || buf[pos] == '_')) pos++;
                size_t probe = pos;
                if (!dw_rs_skip_ws_comments(buf, len, &probe)) return false;
                if (probe < len && buf[probe] == '!') return false;
            }
            prev_was_colon2 = false;
            continue;
        }

        int lit = dw_rs_consume_literal(buf, len, &pos, NULL);
        if (lit < 0) return false;
        if (lit > 0) {
            prev_was_colon2 = false;
            continue;
        }

        if (c == ':' && pos + 1U < len && buf[pos + 1U] == ':') {
            pos += 2U;
            prev_was_colon2 = true;
            continue;
        }
        if (c == ';') {
            in_use          = false;
            prev_was_colon2 = false;
            pos++;
            continue;
        }

        if (isalpha(c) || c == '_') {
            size_t start = pos;
            while (pos < len && (isalnum(buf[pos]) || buf[pos] == '_')) pos++;
            size_t ilen = pos - start;
            if (ilen < 32U) {
                char ident[32];
                memcpy(ident, buf + start, ilen);
                ident[ilen] = '\0';

                /* Always reject file-inclusion / global-asm identifiers anywhere outside
                 * strings/comments so `use ... as` and `macro_rules!` cannot alias them. */
                if (strcmp(ident, "include_str") == 0 ||
                    strcmp(ident, "include_bytes") == 0 ||
                    strcmp(ident, "global_asm") == 0 ||
                    strcmp(ident, "naked_asm") == 0) {
                    return false;
                }
                if (strcmp(ident, "use") == 0) {
                    in_use          = true;
                    prev_was_colon2 = false;
                    continue;
                }

                size_t after = pos;
                if (!dw_rs_skip_ws_comments(buf, len, &after)) return false;

                /* Compile-time environment reads would execute against the worker's
                 * sanitized environment instead of the client's. Runtime std::env
                 * access remains allowed because it runs later on the user's machine. */
                if ((strcmp(ident, "env") == 0 || strcmp(ident, "option_env") == 0) &&
                    after < len && buf[after] == '!') {
                    return false;
                }

                /* Reject `include` when invoked as macro, path-qualified, imported, or aliased. */
                if (strcmp(ident, "include") == 0) {
                    if ((after < len && buf[after] == '!') ||
                        prev_was_colon2 || in_use ||
                        (after + 2U <= len && memcmp(buf + after, "as", 2U) == 0 &&
                         (after + 2U == len || !(isalnum(buf[after + 2U]) || buf[after + 2U] == '_')))) {
                        return false;
                    }
                }

                /* Reject aliasing `asm` via `use ...::asm as alias;`. */
                if (strcmp(ident, "asm") == 0 &&
                    after + 2U <= len && memcmp(buf + after, "as", 2U) == 0 &&
                    (after + 2U == len || !(isalnum(buf[after + 2U]) || buf[after + 2U] == '_'))) {
                    return false;
                }

                if (after < len && buf[after] == '!' && strcmp(ident, "asm") == 0) {
                    size_t p = after + 1U;
                    if (!dw_rs_skip_ws_comments(buf, len, &p)) return false;
                    if (p >= len) return false;
                    uint8_t open = buf[p];
                    uint8_t close = (open == '(') ? ')' :
                                    (open == '{') ? '}' :
                                    (open == '[') ? ']' : 0U;
                    if (close == 0U) return false;
                    p++;
                    int depth = 1;
                    dw_buf_t decoded = { NULL, 0U, 0U, false };
                    while (p < len && depth > 0) {
                        if (!dw_rs_skip_ws_comments(buf, len, &p)) {
                            free(decoded.data);
                            return false;
                        }
                        if (p >= len) {
                            free(decoded.data);
                            return false;
                        }
                        int rlit = dw_rs_consume_literal(buf, len, &p, &decoded);
                        if (rlit < 0) {
                            free(decoded.data);
                            return false;
                        }
                        if (rlit > 0) {
                            dw_buf_push(&decoded, (uint8_t)'\n');
                            continue;
                        }
                        uint8_t ac = buf[p++];
                        /* Reject nested macro calls (e.g. concat!(".inc", "bin ...")) inside asm!. */
                        if (ac == '!') {
                            free(decoded.data);
                            return false;
                        }
                        if (ac == open) depth++;
                        else if (ac == close) depth--;
                    }
                    bool bad = (depth != 0) || decoded.oom ||
                               dw_asm_template_has_forbidden_dir(decoded.data, decoded.len);
                    free(decoded.data);
                    if (bad) return false;
                    pos             = p;
                    prev_was_colon2 = false;
                    continue;
                }
            }
            prev_was_colon2 = false;
            continue;
        }

        prev_was_colon2 = false;
        pos++;
    }
    return true;
}

bool fci_dist_worker_archive_source_safe(const uint8_t *buf, size_t len,
                                         bool is_rust) {
    return is_rust ? dw_scan_rust_source(buf, len)
                   : dw_scan_c_source(buf, len, true);
}

static size_t dw_build_clean_env(const char *tmp_dir, bool use_bwrap,
                                 fci_env_kv_t *out, size_t cap) {
    static const char *const k_pass[] = {
        "PATH", "HOME", "USERPROFILE",
        "SYSTEMROOT", "SystemRoot", "WINDIR", "COMSPEC", "PATHEXT",
        "LANG", "LC_ALL", "LC_CTYPE", "TZ",
        "LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH",
        "SDKROOT", "DEVELOPER_DIR",
        "INCLUDE", "RUSTUP_HOME", "CARGO_HOME"
    };
    size_t n = 0U;
    for (size_t i = 0U; i < sizeof(k_pass) / sizeof(k_pass[0]) && n < cap; ++i) {
        if (use_bwrap && (strcmp(k_pass[i], "HOME") == 0 ||
                          strcmp(k_pass[i], "USERPROFILE") == 0)) {
            continue;
        }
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
        if (use_bwrap && n < cap) {
            out[n].key = "HOME";
            out[n].val = tmp_dir;
            n++;
        }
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
    (void)snprintf(job->input_mode, sizeof(job->input_mode), "preproc");
    job->entry_path[0] = '\0';

    bool ok = json_obj_get(root, "timeout_ms", &v) == JSON_OK && json_is_integer(v) &&
              json_get_int(v, &timeout) == JSON_OK && timeout > 0 &&
              (uint64_t)timeout <= FCI_DIST_MAX_JOB_TTL_MS &&
              dw_str_field(root, "request_key", job->request_key, sizeof(job->request_key)) &&
              dw_str_field(root, "input_key", job->input_key, sizeof(job->input_key)) &&
              dw_str_field(root, "lang", job->lang, sizeof(job->lang)) &&
              fci_is_hex64(job->request_key) && fci_is_hex64(job->input_key) &&
              dw_lang_ok(job->lang);
    if (ok && json_obj_get(root, "input_mode", &v) == JSON_OK) {
        ok = dw_str_field(root, "input_mode", job->input_mode, sizeof(job->input_mode));
    }
    if (ok && json_obj_get(root, "entry_path", &v) == JSON_OK && json_is_string(v)) {
        const char *es = NULL;
        uint32_t    en = 0U;
        if (json_get_string(v, &es, &en) != JSON_OK || (size_t)en >= sizeof(job->entry_path)) {
            ok = false;
        } else if (en > 0U) {
            if (es == NULL || memchr(es, '\0', (size_t)en) != NULL) {
                ok = false;
            } else {
                memcpy(job->entry_path, es, (size_t)en);
                job->entry_path[en] = '\0';
            }
        }
    }
    if (ok && strcmp(job->input_mode, "archive") == 0) {
        ok = fci_dist_archive_path_safe(job->entry_path);
    } else if (ok && strcmp(job->input_mode, "preproc") == 0) {
        ok = (job->entry_path[0] == '\0' && !dw_is_rust_lang(job->lang));
    } else {
        ok = false;
    }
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
            if (!fci_dist_worker_arg_safe_ex(job->lang, job->input_mode, copy)) {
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
    char body[768];
    int  pos = snprintf(body, sizeof(body),
                        "{\"worker_id\":\"%s\",\"os\":\"%s\",\"arch\":\"%s\","
                        "\"compiler_id\":\"%s\",\"slots\":%u",
                        ctx->worker_id, ctx->os, ctx->arch, ctx->compiler_id,
                        (unsigned)ctx->slots);
    if (pos <= 0 || (size_t)pos >= sizeof(body)) return false;
    if (ctx->target_triple[0] != '\0') {
        int n = snprintf(body + pos, sizeof(body) - (size_t)pos,
                         ",\"target_triple\":\"%s\"", ctx->target_triple);
        if (n <= 0 || (size_t)n >= sizeof(body) - (size_t)pos) return false;
        pos += n;
    }
    if (ctx->sysroot_hash[0] != '\0') {
        int n = snprintf(body + pos, sizeof(body) - (size_t)pos,
                         ",\"sysroot_hash\":\"%s\"", ctx->sysroot_hash);
        if (n <= 0 || (size_t)n >= sizeof(body) - (size_t)pos) return false;
        pos += n;
    }
    if ((size_t)pos + 2U > sizeof(body)) return false;
    body[pos++] = '}';
    body[pos]   = '\0';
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

static void dw_report(dw_ctx_t *ctx, const dw_job_t *job, bool success,
                      const char *object_key, const char *stderr_key,
                      int exit_code, const char *reason) {
    uint64_t job_id = job->id;
    char path[64];
    char body[768];
    (void)snprintf(path, sizeof(path), "/dist/jobs/%llu/result",
                   (unsigned long long)job_id);
    if (success) {
        if (stderr_key != NULL && stderr_key[0] != '\0') {
            (void)snprintf(body, sizeof(body),
                           "{\"worker_id\":\"%s\",\"request_key\":\"%s\","
                           "\"object_key\":\"%s\","
                           "\"stderr_key\":\"%s\",\"exit_code\":%d}",
                           ctx->worker_id, job->request_key, object_key, stderr_key,
                           exit_code);
        } else {
            (void)snprintf(body, sizeof(body),
                           "{\"worker_id\":\"%s\",\"request_key\":\"%s\","
                           "\"object_key\":\"%s\",\"exit_code\":%d}",
                           ctx->worker_id, job->request_key, object_key, exit_code);
        }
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
                       "{\"worker_id\":\"%s\",\"request_key\":\"%s\",\"error\":\"%s\"}",
                       ctx->worker_id, job->request_key, clean);
    }
    static const uint32_t k_backoff_ms[3] = { 100U, 250U, 500U };
    for (unsigned attempt = 0U; attempt < 4U; ++attempt) {
        int status = 0;
        if (dw_http_call(ctx, "POST", path, body, &status) &&
            (status < 500 || status == 0)) {
            return;
        }
        if (attempt < 3U && !fci_dist_http_ctl_stopping(ctx->opts->ctl)) {
            fci_sleep_ms(k_backoff_ms[attempt]);
        } else {
            break;
        }
    }
    if (!ctx->opts->quiet) {
        (void)fprintf(stderr, "fastci dist-worker: failed to report result for job %llu\n",
                      (unsigned long long)job_id);
    }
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
    if (fci_remote_cas_fetch_blob_bounded(ctx->remote, &ctx->cas, &digest,
                                          ctx->max_input, &hit) != FCI_OK ||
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

typedef struct {
    bool        is_rust;
    const char *canon_entry;
    bool        found_entry;
} dw_archive_scan_t;

static bool dw_archive_entry_check(const char *rel_path, const uint8_t *data,
                                   size_t len, void *ctx) {
    dw_archive_scan_t *st = (dw_archive_scan_t *)ctx;
    if (st->is_rust) {
        /* Restrict Rust archives strictly to .rs files so custom target JSON
         * specs or arbitrary auxiliary files cannot be smuggled into src_dir. */
        size_t plen = strlen(rel_path);
        if (plen < 4U || strcmp(rel_path + plen - 3U, ".rs") != 0) {
            return false;
        }
    }
    if (st->canon_entry != NULL && strcmp(rel_path, st->canon_entry) == 0) {
        st->found_entry = true;
    }
    return fci_dist_worker_archive_source_safe(data, len, st->is_rust);
}

#if defined(__linux__)
typedef struct {
    char dirs[20][FCI_MAX_PATH];
    size_t count;
} dw_bwrap_scratch_t;

static bool dw_bwrap_push(const char *argv[], size_t cap, size_t *argc,
                          const char *a) {
    if (*argc + 1U >= cap) return false;
    argv[(*argc)++] = a;
    return true;
}

static bool dw_bwrap_push_ro(const char *argv[], size_t cap, size_t *argc,
                             const char *path) {
    if (path == NULL || path[0] != '/') return true;
    if (!fci_file_exists(path) && !fci_is_dir(path)) return true;
    return dw_bwrap_push(argv, cap, argc, "--ro-bind") &&
           dw_bwrap_push(argv, cap, argc, path) &&
           dw_bwrap_push(argv, cap, argc, path);
}

static bool dw_bwrap_push_system_mounts(const char *argv[], size_t cap,
                                        size_t *argc) {
    /* Mount only minimal read-only system toolchain/loader paths — never '/'
     * so /etc/passwd, /home, /root, /var, and sibling work_root/jobs are hidden. */
    static const char *const k_ro_paths[] = {
        "/usr", "/lib", "/lib64", "/lib32", "/bin", "/sbin",
        "/opt", "/nix",
        "/etc/alternatives", "/etc/ld.so.cache",
        "/etc/ld.so.conf", "/etc/ld.so.conf.d"
    };
    for (size_t i = 0U; i < sizeof(k_ro_paths) / sizeof(k_ro_paths[0]); ++i) {
        if (!dw_bwrap_push_ro(argv, cap, argc, k_ro_paths[i])) return false;
    }
    return dw_bwrap_push(argv, cap, argc, "--dev") &&
           dw_bwrap_push(argv, cap, argc, "/dev") &&
           dw_bwrap_push(argv, cap, argc, "--proc") &&
           dw_bwrap_push(argv, cap, argc, "/proc") &&
           dw_bwrap_push(argv, cap, argc, "--tmpfs") &&
           dw_bwrap_push(argv, cap, argc, "/tmp");
}

static bool dw_bwrap_path_covered(const char *p) {
    static const char *const k_cov[] = {
        "/usr/", "/lib/", "/lib64/", "/lib32/", "/bin/", "/sbin/", "/opt/", "/nix/"
    };
    for (size_t i = 0U; i < sizeof(k_cov) / sizeof(k_cov[0]); ++i) {
        if (strncmp(p, k_cov[i], strlen(k_cov[i])) == 0) return true;
    }
    return false;
}

static bool dw_bwrap_push_toolchain_extras(const char *compiler_exec,
                                           dw_bwrap_scratch_t *sc,
                                           const char *argv[], size_t cap,
                                           size_t *argc) {
    if (compiler_exec != NULL && compiler_exec[0] == '/' &&
        !dw_bwrap_path_covered(compiler_exec)) {
        if (!dw_bwrap_push_ro(argv, cap, argc, compiler_exec)) return false;
        /* If compiler lives under <prefix>/bin/<tool>, also bind sibling lib/lib64/include. */
        const char *slash = strrchr(compiler_exec, '/');
        if (slash != NULL && slash > compiler_exec + 4) {
            size_t dlen = (size_t)(slash - compiler_exec);
            if (dlen >= 4U && memcmp(compiler_exec + dlen - 4U, "/bin", 4U) == 0 &&
                dlen > 4U) {
                size_t plen = dlen - 4U;
                static const char *const k_sub[] = { "lib", "lib64", "include", "libexec" };
                for (size_t i = 0U; i < sizeof(k_sub) / sizeof(k_sub[0]) && sc->count < 20U; ++i) {
                    int n = snprintf(sc->dirs[sc->count], FCI_MAX_PATH, "%.*s/%s",
                                     (int)plen, compiler_exec, k_sub[i]);
                    if (n > 0 && (size_t)n < FCI_MAX_PATH &&
                        fci_is_dir(sc->dirs[sc->count])) {
                        if (!dw_bwrap_push_ro(argv, cap, argc, sc->dirs[sc->count])) {
                            return false;
                        }
                        sc->count++;
                    }
                }
            }
        }
    }
    static const char *const k_env_dirs[] = { "RUSTUP_HOME", "CARGO_HOME" };
    for (size_t i = 0U; i < sizeof(k_env_dirs) / sizeof(k_env_dirs[0]); ++i) {
        const char *v = fci_getenv(k_env_dirs[i]);
        if (v != NULL && v[0] == '/' && !dw_bwrap_path_covered(v) && fci_is_dir(v)) {
            if (!dw_bwrap_push_ro(argv, cap, argc, v)) return false;
        }
    }
    const char *ldp = fci_getenv("LD_LIBRARY_PATH");
    if (ldp != NULL && ldp[0] != '\0') {
        const char *p = ldp;
        while (*p != '\0' && sc->count < 20U) {
            const char *col = strchr(p, ':');
            size_t slen = (col != NULL) ? (size_t)(col - p) : strlen(p);
            if (slen > 0U && slen < FCI_MAX_PATH && p[0] == '/') {
                memcpy(sc->dirs[sc->count], p, slen);
                sc->dirs[sc->count][slen] = '\0';
                if (!dw_bwrap_path_covered(sc->dirs[sc->count]) &&
                    fci_is_dir(sc->dirs[sc->count])) {
                    if (!dw_bwrap_push_ro(argv, cap, argc, sc->dirs[sc->count])) {
                        return false;
                    }
                    sc->count++;
                }
            }
            if (col == NULL) break;
            p = col + 1;
        }
    }
    return true;
}
#endif

bool fci_dist_worker_bwrap_available(const char *bwrap_path) {
#if defined(__linux__)
    const char *bin = (bwrap_path != NULL && bwrap_path[0] != '\0') ? bwrap_path : "bwrap";
    const char *argv[96];
    size_t argc = 0U;
    if (!dw_bwrap_push(argv, 96U, &argc, bin) ||
        !dw_bwrap_push_system_mounts(argv, 96U, &argc) ||
        !dw_bwrap_push(argv, 96U, &argc, "--unshare-pid") ||
        !dw_bwrap_push(argv, 96U, &argc, "--unshare-ipc") ||
        !dw_bwrap_push(argv, 96U, &argc, "--unshare-uts") ||
        !dw_bwrap_push(argv, 96U, &argc, "--unshare-net") ||
        !dw_bwrap_push(argv, 96U, &argc, "--die-with-parent") ||
        !dw_bwrap_push(argv, 96U, &argc, "--new-session") ||
        !dw_bwrap_push(argv, 96U, &argc, "--") ||
        !dw_bwrap_push(argv, 96U, &argc, "/bin/true")) {
        return false;
    }
    argv[argc] = NULL;
    fci_env_kv_t env[4];
    memset(env, 0, sizeof(env));
    size_t env_n = 0U;
    const char *path_val = fci_getenv("PATH");
    if (path_val != NULL && path_val[0] != '\0') {
        env[env_n].key = "PATH";
        env[env_n].val = path_val;
        env_n++;
    }
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = argc;
    spec.env              = env;
    spec.env_count        = env_n;
    spec.clear_env        = true;
    spec.timeout_ms       = 5000U;
    spec.max_output_bytes = 4096U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_status_t st = fci_proc_run(&spec, &res, NULL);
    bool ok = (st == FCI_OK && !res.timed_out && res.exit_code == 0);
    fci_proc_result_free(&res);
    return ok;
#else
    (void)bwrap_path;
    return false;
#endif
}

static bool dw_build_argv(const dw_ctx_t *ctx, const dw_job_t *job,
                          bool archive_mode,
                          const char *in_arg, const char *out_path,
                          char msvc_in_buf[FCI_MAX_PATH + 4U],
                          char msvc_out_buf[FCI_MAX_PATH + 4U],
                          const char *argv[], size_t cap, size_t *argc_out) {
    if (argv == NULL || argc_out == NULL) return false;
    size_t k = 0U;
    const char *compiler = (ctx->compiler_exec[0] != '\0')
                               ? ctx->compiler_exec
                               : ctx->opts->compiler_path;

    if (dw_is_rust_lang(job->lang)) {
        if (!archive_mode || job->argc + 5U > cap) return false;
        /* Require an explicit non-linking crate-type or --emit flag so rustc
         * cannot silently default to --crate-type=bin and invoke a linker. */
        bool has_nonlink = false;
        for (size_t i = 0U; i < job->argc; ++i) {
            if (strncmp(job->args[i], "--crate-type=", 13U) == 0 ||
                strncmp(job->args[i], "--emit=", 7U) == 0) {
                has_nonlink = true;
                break;
            }
        }
        if (!has_nonlink) return false;
        argv[k++] = compiler;
        for (size_t i = 0U; i < job->argc; ++i) argv[k++] = job->args[i];
        argv[k++] = in_arg;
        argv[k++] = "-o";
        argv[k++] = out_path;
        argv[k]   = NULL;
        *argc_out = k;
        return true;
    }

    if (dw_is_msvc_lang(job->lang)) {
        if (job->argc + 7U > cap) return false;
        const char *tc = (strcmp(job->lang, "msvc-c++") == 0) ? "/Tp" : "/Tc";
        int ni = snprintf(msvc_in_buf, FCI_MAX_PATH + 4U, "%s%s", tc, in_arg);
        int no = snprintf(msvc_out_buf, FCI_MAX_PATH + 4U, "/Fo%s", out_path);
        if (ni <= 0 || (size_t)ni >= FCI_MAX_PATH + 4U ||
            no <= 0 || (size_t)no >= FCI_MAX_PATH + 4U) {
            return false;
        }
        argv[k++] = compiler;
        argv[k++] = "/nologo";
        for (size_t i = 0U; i < job->argc; ++i) argv[k++] = job->args[i];
        if (archive_mode) argv[k++] = "/I.";
        argv[k++] = "/c";
        argv[k++] = msvc_in_buf;
        argv[k++] = msvc_out_buf;
        argv[k]   = NULL;
        *argc_out = k;
        return true;
    }

    /* GCC / Clang C or C++. */
    if (job->argc + 9U > cap) return false;
    argv[k++] = compiler;
    for (size_t i = 0U; i < job->argc; ++i) argv[k++] = job->args[i];
    if (archive_mode) {
        argv[k++] = "-I.";
        argv[k++] = "-x";
        argv[k++] = (strcmp(job->lang, "c++") == 0) ? "c++" : "c";
    } else {
        argv[k++] = "-x";
        argv[k++] = (strcmp(job->lang, "c++") == 0) ? "c++-cpp-output" : "cpp-output";
    }
    argv[k++] = "-c";
    argv[k++] = in_arg;
    argv[k++] = "-o";
    argv[k++] = out_path;
    argv[k]   = NULL;
    *argc_out = k;
    return true;
}

static void dw_execute(dw_ctx_t *ctx, dw_job_t *job) {
    char job_dir[FCI_MAX_PATH];
    char job_tmp[FCI_MAX_PATH];
    char src_dir[FCI_MAX_PATH];
    char in_path[FCI_MAX_PATH];
    char out_path[FCI_MAX_PATH];
    bool archive_mode = (strcmp(job->input_mode, "archive") == 0);
    fci_mutex_lock(ctx->reg_mu);
    uint64_t seq = ++ctx->run_seq;
    fci_mutex_unlock(ctx->reg_mu);
    int n = snprintf(job_dir, sizeof(job_dir), "%s/jobs/%llu_%llu", ctx->work_root,
                     (unsigned long long)job->id, (unsigned long long)seq);
    if (n <= 0 || (size_t)n >= sizeof(job_dir)) {
        dw_report(ctx, job, false, NULL, NULL, 0, "job path too long");
        return;
    }
    (void)fci_remove_tree(job_dir, NULL);
    fci_err_t err;
    fci_err_clear(&err);
    if (fci_mkdir_p(job_dir, &err) != FCI_OK) {
        dw_report(ctx, job, false, NULL, NULL, 0, "job directory failed");
        return;
    }
    const char *in_name = archive_mode ? "input.fcia" : "input.i";
    if (fci_path_join(job_tmp, sizeof(job_tmp), job_dir, "tmp") != FCI_OK ||
        fci_path_join(src_dir, sizeof(src_dir), job_dir, "src") != FCI_OK ||
        fci_path_join(in_path, sizeof(in_path), job_dir, in_name) != FCI_OK ||
        fci_path_join(out_path, sizeof(out_path), job_dir, "output.o") != FCI_OK ||
        fci_mkdir_p(job_tmp, &err) != FCI_OK) {
        dw_report(ctx, job, false, NULL, NULL, 0, "job path too long");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }

    if (!dw_fetch_input(ctx, job, in_path)) {
        dw_report(ctx, job, false, NULL, NULL, 0, "input blob unavailable");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }

    char canon_entry[FCI_DIST_ARCHIVE_PATH_MAX];
    canon_entry[0] = '\0';

    uint8_t *in_buf = NULL;
    size_t   in_len = 0U;
    if (fci_read_file(in_path, (size_t)ctx->max_input, &in_buf, &in_len, &err) != FCI_OK) {
        free(in_buf);
        dw_report(ctx, job, false, NULL, NULL, 0, "cannot read job input");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }

    if (archive_mode) {
        if (!fci_dist_archive_canonical_path(job->entry_path, canon_entry,
                                             sizeof(canon_entry))) {

            free(in_buf);
            dw_report(ctx, job, false, NULL, NULL, 0, "unsafe archive entry path");
            (void)fci_remove_tree(job_dir, NULL);
            return;
        }
        dw_archive_scan_t scan_ctx;
        scan_ctx.is_rust     = dw_is_rust_lang(job->lang);
        scan_ctx.canon_entry = canon_entry;
        scan_ctx.found_entry = false;
        if (fci_dist_archive_visit(in_buf, in_len, ctx->max_input,
                                   dw_archive_entry_check, &scan_ctx, &err) != FCI_OK ||
            !scan_ctx.found_entry) {
            free(in_buf);
            dw_report(ctx, job, false, NULL, NULL, 0,
                      "archive rejected or entry missing");
            (void)fci_remove_tree(job_dir, NULL);
            return;
        }
        if (fci_dist_archive_unpack(in_buf, in_len, src_dir, ctx->max_input,
                                    NULL, &err) != FCI_OK) {
            free(in_buf);
            dw_report(ctx, job, false, NULL, NULL, 0, "archive unpack failed");
            (void)fci_remove_tree(job_dir, NULL);
            return;
        }
    } else {
        if (!fci_dist_worker_input_safe(in_buf, in_len)) {
            free(in_buf);
            dw_report(ctx, job, false, NULL, NULL, 0, "input contains disallowed directive");
            (void)fci_remove_tree(job_dir, NULL);
            return;
        }
    }
    free(in_buf);

    /* An archive entry named "-foo.c" (or "-include", "-o", ...) would be parsed
     * as a compiler option when placed directly on the command line; prefix
     * leading-dash entry paths with "./" so they stay file operands. */
    char        entry_arg_buf[FCI_DIST_ARCHIVE_PATH_MAX + 4U];
    const char *entry_arg = canon_entry;
    if (archive_mode && canon_entry[0] == '-') {
        int an = snprintf(entry_arg_buf, sizeof(entry_arg_buf), "./%s", canon_entry);
        if (an <= 0 || (size_t)an >= sizeof(entry_arg_buf)) {
            dw_report(ctx, job, false, NULL, NULL, 0, "archive entry path too long");
            (void)fci_remove_tree(job_dir, NULL);
            return;
        }
        entry_arg = entry_arg_buf;
    }
    const char *exec_in  = archive_mode ? entry_arg : (ctx->use_bwrap ? "/work/input.i" : in_path);
    const char *exec_out = ctx->use_bwrap ? "/work/output.o" : out_path;
    const char *exec_cwd = archive_mode ? src_dir : job_dir;
    const char *env_tmp  = ctx->use_bwrap ? "/work/tmp" : job_tmp;

    char msvc_in_buf[FCI_MAX_PATH + 4U];
    char msvc_out_buf[FCI_MAX_PATH + 4U];
    const char *cc_argv[FCI_DIST_MAX_ARGS + 12U];
    size_t      cc_argc = 0U;
    if (!dw_build_argv(ctx, job, archive_mode, exec_in, exec_out,
                       msvc_in_buf, msvc_out_buf, cc_argv,
                       sizeof(cc_argv) / sizeof(cc_argv[0]), &cc_argc)) {
        dw_report(ctx, job, false, NULL, NULL, 0, "cannot build compiler argv");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }

    const char *final_argv[FCI_DIST_MAX_ARGS + 160U];
    size_t      final_argc = 0U;
#if defined(__linux__)
    dw_bwrap_scratch_t bwrap_sc;
    memset(&bwrap_sc, 0, sizeof(bwrap_sc));
    if (ctx->use_bwrap) {
        size_t fcap = sizeof(final_argv) / sizeof(final_argv[0]);
        bool bok = dw_bwrap_push(final_argv, fcap, &final_argc, ctx->bwrap_path) &&
                   dw_bwrap_push_system_mounts(final_argv, fcap, &final_argc) &&
                   dw_bwrap_push_toolchain_extras(ctx->compiler_exec, &bwrap_sc,
                                                  final_argv, fcap, &final_argc) &&
                   dw_bwrap_push(final_argv, fcap, &final_argc, "--bind") &&
                   dw_bwrap_push(final_argv, fcap, &final_argc, job_dir) &&
                   dw_bwrap_push(final_argv, fcap, &final_argc, "/work") &&
                   dw_bwrap_push(final_argv, fcap, &final_argc, "--chdir") &&
                   dw_bwrap_push(final_argv, fcap, &final_argc,
                                 archive_mode ? "/work/src" : "/work") &&
                   dw_bwrap_push(final_argv, fcap, &final_argc, "--unshare-pid") &&
                   dw_bwrap_push(final_argv, fcap, &final_argc, "--unshare-ipc") &&
                   dw_bwrap_push(final_argv, fcap, &final_argc, "--unshare-uts") &&
                   dw_bwrap_push(final_argv, fcap, &final_argc, "--unshare-net") &&
                   dw_bwrap_push(final_argv, fcap, &final_argc, "--die-with-parent") &&
                   dw_bwrap_push(final_argv, fcap, &final_argc, "--new-session") &&
                   dw_bwrap_push(final_argv, fcap, &final_argc, "--");
        for (size_t i = 0U; bok && i < cc_argc; ++i) {
            bok = dw_bwrap_push(final_argv, fcap, &final_argc, cc_argv[i]);
        }
        if (!bok) {
            dw_report(ctx, job, false, NULL, NULL, 0, "bwrap argv overflow");
            (void)fci_remove_tree(job_dir, NULL);
            return;
        }
        final_argv[final_argc] = NULL;
    } else
#endif
    {
        for (size_t i = 0U; i < cc_argc; ++i) {
            final_argv[final_argc++] = cc_argv[i];
        }
        final_argv[final_argc] = NULL;
    }

    fci_env_kv_t clean_env[28];
    memset(clean_env, 0, sizeof(clean_env));
    size_t clean_env_n = dw_build_clean_env(env_tmp, ctx->use_bwrap, clean_env,
                                            sizeof(clean_env) / sizeof(clean_env[0]));

    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = final_argv;
    spec.argc             = final_argc;
    spec.cwd              = ctx->use_bwrap ? NULL : exec_cwd;
    spec.env              = clean_env;
    spec.env_count        = clean_env_n;
    spec.clear_env        = true;
    /* Leave headroom so a killed compiler can still report before the
     * scheduler's end-to-end deadline expires. */
    spec.timeout_ms       = job->timeout_ms > 1000U ? job->timeout_ms - 500U
                                                    : job->timeout_ms;
    spec.max_output_bytes = DW_LOG_MAX;

    if (ctx->opts->sandbox_mode != FCI_DIST_SANDBOX_OFF) {
        spec.sandbox.enable          = true;
        spec.sandbox.disable_core    = true;
        spec.sandbox.no_new_privs    = !ctx->use_bwrap;
        spec.sandbox.max_fsize_bytes = (ctx->max_object > 0U && ctx->max_object <= (UINT64_MAX / 2U))
                                           ? (ctx->max_object * 2U)
                                           : (512ULL * 1024ULL * 1024ULL);
        spec.sandbox.max_cpu_sec     = (uint32_t)((spec.timeout_ms / 1000U) * 4U + 30U);
        spec.sandbox.max_open_files  = 1024U;
        spec.sandbox.max_mem_bytes   = ctx->opts->sandbox_mem_bytes;
        spec.sandbox.max_procs       = (ctx->opts->sandbox_max_procs > 0U)
                                           ? ctx->opts->sandbox_max_procs
                                           : 64U;
    }

    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_status_t st = fci_proc_run(&spec, &res, &err);

    if (st != FCI_OK) {
        dw_report(ctx, job, false, NULL, NULL, 0, "compiler spawn failed");
        fci_proc_result_free(&res);
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    if (res.timed_out) {
        dw_report(ctx, job, false, NULL, NULL, 0, "compiler timed out");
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
        dw_report(ctx, job, false, NULL, NULL, res.exit_code, reason);
        fci_proc_result_free(&res);
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }

    /* Preserve compiler warnings emitted on stderr for successful builds. */
    char stderr_hex[FCI_DIST_KEY_CAP];
    stderr_hex[0] = '\0';
    if (res.stderr_buf != NULL && res.stderr_len > 0U) {
        fci_digest_t err_dig;
        fci_blake3_hash(res.stderr_buf, res.stderr_len, &err_dig);
        if (fci_cas_put_blob_mem(&ctx->cas, &err_dig,
                                 (const uint8_t *)res.stderr_buf, res.stderr_len,
                                 &err) == FCI_OK &&
            fci_remote_cas_push_blob_checked(ctx->remote, &ctx->cas, &err_dig) == FCI_OK) {
            fci_digest_to_hex(&err_dig, stderr_hex);
        }
    }
    fci_proc_result_free(&res);

    /* Reject symlinks on output.o so a sandboxed job cannot redirect host upload. */
    fci_stat_t fst;
    if (fci_stat(out_path, &fst) != FCI_OK || !fst.exists || fst.is_dir ||
        fst.is_symlink || !fci_is_regular_file(out_path) ||
        fst.size == 0U || fst.size > ctx->max_object) {
        dw_report(ctx, job, false, NULL, NULL, 0, "invalid compiler output");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    fci_digest_t obj_dig;
    uint64_t     obj_bytes = 0U;
    if (fci_blake3_file(out_path, &obj_dig, &obj_bytes, &err) != FCI_OK ||
        obj_bytes == 0U || obj_bytes > ctx->max_object) {
        dw_report(ctx, job, false, NULL, NULL, 0, "cannot hash compiler output");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    char obj_hex[FCI_DIST_KEY_CAP];
    fci_digest_to_hex(&obj_dig, obj_hex);
    if (fci_cas_put_blob(&ctx->cas, &obj_dig, out_path, &err) != FCI_OK) {
        dw_report(ctx, job, false, NULL, NULL, 0, "cannot store object in CAS");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    if (fci_remote_cas_push_blob_checked(ctx->remote, &ctx->cas, &obj_dig) != FCI_OK) {
        dw_report(ctx, job, false, NULL, NULL, 0, "object upload failed");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    dw_report(ctx, job, true, obj_hex, stderr_hex[0] != '\0' ? stderr_hex : NULL, 0, NULL);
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
        uint32_t wait_ms = (ctx->poll_ms > 500U) ? 500U : ctx->poll_ms;
        char path[160];
        if (wait_ms > 0U) {
            (void)snprintf(path, sizeof(path), "/dist/jobs/next?worker_id=%s&wait_ms=%u",
                           ctx->worker_id, (unsigned)wait_ms);
        } else {
            (void)snprintf(path, sizeof(path), "/dist/jobs/next?worker_id=%s",
                           ctx->worker_id);
        }
        fci_err_t err;
        fci_err_clear(&err);
        char    *body   = NULL;
        size_t   blen   = 0U;
        int      status = 0;
        uint64_t req_t0 = fci_now_ns();
        fci_status_t st = fci_dist_http_client_call(&ctx->sched, "GET", path, NULL,
                                                    0U, &status, &body, &blen, &err);
        if (st != FCI_OK) {
            free(body);
            fci_sleep_ms(ctx->poll_ms);
            continue;
        }
        if (status == 204) {
            free(body);
            uint64_t elapsed_ms = (fci_now_ns() - req_t0) / 1000000ULL;
            if (elapsed_ms < (uint64_t)ctx->poll_ms) {
                fci_sleep_ms((uint32_t)((uint64_t)ctx->poll_ms - elapsed_ms));
            }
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
                dw_report(ctx, &job, false, NULL, NULL, 0, "invalid job payload");
            }
            dw_job_free(&job);
            continue;
        }
        dw_execute(ctx, &job);
        dw_job_free(&job);
    }
}

static bool dw_ieq(const char *a, const char *b) {
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static bool dw_is_rustc_base(const char *base) {
    return strncmp(base, "rustc", 5U) == 0 ||
           strncmp(base, "fake_rustc", 10U) == 0;
}

static bool dw_is_msvc_cl_base(const char *base) {
    return dw_ieq(base, "cl") || dw_ieq(base, "cl.exe") ||
           dw_ieq(base, "fake_cl") || dw_ieq(base, "fake_cl.exe");
}

static bool dw_run_version_probe(const char *compiler_path, const char *flag,
                                 fci_proc_result_t *res, fci_err_t *err) {
    const char *argv[3];
    size_t      argc = 0U;
    argv[argc++] = compiler_path;
    if (flag != NULL) argv[argc++] = flag;
    argv[argc] = NULL;
    const fci_env_kv_t env[2] = {{"LC_ALL", "C"}, {"LANG", "C"}};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = argc;
    spec.env              = env;
    spec.env_count        = 2U;
    spec.timeout_ms       = 10000U;
    spec.max_output_bytes = DW_VERSION_MAX;
    memset(res, 0, sizeof(*res));
    if (fci_proc_run(&spec, res, err) != FCI_OK) {
        fci_proc_result_free(res);
        return false;
    }
    if (res->timed_out || res->exit_code != 0) {
        return false;
    }
    return (res->stdout_buf != NULL && res->stdout_len > 0U) ||
           (res->stderr_buf != NULL && res->stderr_len > 0U);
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

    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ok = false;
    if (dw_is_rustc_base(base)) {
        ok = dw_run_version_probe(compiler_path, "-vV", &res, err);
        if (!ok) {
            fci_proc_result_free(&res);
            ok = dw_run_version_probe(compiler_path, "--version", &res, err);
        }
    } else if (dw_is_msvc_cl_base(base)) {
        /* MSVC cl.exe prints its compiler banner to stderr with zero arguments
         * (some wrappers/test fakes accept --version). Try zero-arg banner
         * after --version fails, or vice versa cleanly. */
        ok = dw_run_version_probe(compiler_path, "--version", &res, err);
        if (!ok) {
            fci_proc_result_free(&res);
            ok = dw_run_version_probe(compiler_path, NULL, &res, err);
        }
    } else {
        ok = dw_run_version_probe(compiler_path, "--version", &res, err);
    }

    if (!ok) {
        char msg[128];
        (void)snprintf(msg, sizeof(msg),
                       "compiler version probe failed (exit=%d timeout=%d out=%zu)",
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

fci_status_t fci_dist_toolchain_id(const char *compiler_path,
                                   const char *toolchain_tag,
                                   bool include_binary_hash,
                                   char out[FCI_DIST_COMPILER_ID_CAP],
                                   fci_err_t *err) {
    if (out == NULL) return fci_err_set(err, FCI_ERR_INVAL, "invalid toolchain id output");
    out[0] = '\0';
    char base_id[FCI_DIST_COMPILER_ID_CAP];
    fci_status_t st = fci_dist_compiler_id(compiler_path, base_id, err);
    if (st != FCI_OK) return st;

    bool has_tag = (toolchain_tag != NULL && toolchain_tag[0] != '\0');
    if (!has_tag && !include_binary_hash) {
        memcpy(out, base_id, sizeof(base_id));
        return FCI_OK;
    }
    if (has_tag) {
        size_t tlen = strlen(toolchain_tag);
        if (tlen >= 128U) {
            return fci_err_set(err, FCI_ERR_LIMIT, "toolchain_tag too long");
        }
        for (size_t i = 0U; i < tlen; ++i) {
            unsigned char c = (unsigned char)toolchain_tag[i];
            if (c < 0x20U || c >= 0x7FU) {
                return fci_err_set(err, FCI_ERR_INVAL, "invalid toolchain_tag byte");
            }
        }
    }

    char bin_hex[FCI_DIST_KEY_CAP];
    bin_hex[0] = '\0';
    if (include_binary_hash) {
        if (!fci_is_regular_file(compiler_path)) {
            return fci_err_set(err, FCI_ERR_NOTFOUND,
                               "toolchain binary hash requires direct compiler path");
        }
        fci_digest_t bin_dig;
        uint64_t     bin_bytes = 0U;
        st = fci_blake3_file(compiler_path, &bin_dig, &bin_bytes, err);
        if (st != FCI_OK) return st;
        fci_digest_to_hex(&bin_dig, bin_hex);
    }

    fci_blake3_t h;
    fci_blake3_init(&h);
    const char *dom = "fastci-dist-toolchain-v2";
    fci_blake3_update(&h, dom, strlen(dom));
    uint8_t le[8];
    const char *parts[3] = {
        base_id,
        has_tag ? toolchain_tag : "",
        bin_hex
    };
    for (size_t i = 0U; i < 3U; ++i) {
        size_t plen = strlen(parts[i]);
        fci_store_le64(le, (uint64_t)plen);
        fci_blake3_update(&h, le, 8U);
        fci_blake3_update(&h, parts[i], plen);
    }
    fci_digest_t dig;
    fci_blake3_final(&h, &dig);
    fci_digest_to_hex(&dig, out);
    return FCI_OK;
}

static bool dw_path_is_abs(const char *p) {
    if (p == NULL || p[0] == '\0') return false;
    if (p[0] == '/' || p[0] == '\\') return true;
    return isalpha((unsigned char)p[0]) && p[1] == ':' &&
           (p[2] == '/' || p[2] == '\\');
}

fci_status_t fci_dist_worker_run(const fci_dist_worker_opts_t *opts, fci_err_t *err) {
    if (opts == NULL || opts->scheduler_url == NULL || opts->scheduler_token == NULL ||
        opts->cas_url == NULL || opts->compiler_path == NULL ||
        opts->compiler_id == NULL || opts->work_root == NULL || opts->ctl == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist worker: missing required option");
    }
    if (!dw_id_ok(opts->worker_id) || !fci_is_hex64(opts->compiler_id)) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist worker: invalid id/compiler_id");
    }
    if (opts->target_triple != NULL && opts->target_triple[0] != '\0' &&
        !dw_triple_ok(opts->target_triple)) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist worker: invalid target_triple");
    }
    if (opts->sysroot_hash != NULL && opts->sysroot_hash[0] != '\0' &&
        !fci_is_hex64(opts->sysroot_hash)) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist worker: invalid sysroot_hash");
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
    if (opts->target_triple != NULL && opts->target_triple[0] != '\0') {
        (void)snprintf(ctx.target_triple, sizeof(ctx.target_triple), "%s",
                       opts->target_triple);
    }
    if (opts->sysroot_hash != NULL && opts->sysroot_hash[0] != '\0') {
        (void)snprintf(ctx.sysroot_hash, sizeof(ctx.sysroot_hash), "%s",
                       opts->sysroot_hash);
    }

    /* Always resolve relative work_root against cwd so child processes launched
     * with cwd = job_dir / src_dir receive valid absolute input/output/tmp paths. */
    if (!dw_path_is_abs(opts->work_root)) {
        char cwd[FCI_MAX_PATH];
        if (fci_getcwd(cwd, sizeof(cwd), err) != FCI_OK ||
            fci_path_join(ctx.work_root, sizeof(ctx.work_root),
                          cwd, opts->work_root) != FCI_OK) {
            return fci_err_set(err, FCI_ERR_LIMIT, "dist worker: cannot resolve work_root");
        }
    } else {
        (void)snprintf(ctx.work_root, sizeof(ctx.work_root), "%s", opts->work_root);
    }
    (void)snprintf(ctx.bwrap_path, sizeof(ctx.bwrap_path), "%s",
                   (opts->bwrap_path != NULL && opts->bwrap_path[0] != '\0')
                       ? opts->bwrap_path : "bwrap");

    /* Resolve relative compiler paths containing a separator against cwd so
     * sandboxed executions (which chdir to the job directory) still find it. */
    if ((strchr(opts->compiler_path, '/') != NULL ||
         strchr(opts->compiler_path, '\\') != NULL) &&
        !dw_path_is_abs(opts->compiler_path)) {
        char cwd[FCI_MAX_PATH];
        if (fci_getcwd(cwd, sizeof(cwd), NULL) == FCI_OK &&
            fci_path_join(ctx.compiler_exec, sizeof(ctx.compiler_exec),
                          cwd, opts->compiler_path) == FCI_OK) {
            /* resolved */
        } else {
            (void)snprintf(ctx.compiler_exec, sizeof(ctx.compiler_exec), "%s",
                           opts->compiler_path);
        }
    } else {
        (void)snprintf(ctx.compiler_exec, sizeof(ctx.compiler_exec), "%s",
                       opts->compiler_path);
    }

    if (opts->sandbox_mode == FCI_DIST_SANDBOX_BWRAP) {
        if (!fci_dist_worker_bwrap_available(ctx.bwrap_path)) {
            return fci_err_set(err, FCI_ERR_UNSUP,
                               "dist worker: bubblewrap sandbox unavailable");
        }
        ctx.use_bwrap = true;
    } else if (opts->sandbox_mode == FCI_DIST_SANDBOX_AUTO) {
        ctx.use_bwrap = fci_dist_worker_bwrap_available(ctx.bwrap_path);
    } else {
        ctx.use_bwrap = false;
    }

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
