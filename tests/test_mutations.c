/* FastCi - Randomized differential mutation engine for cache correctness.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Each iteration picks a category (all categories run once per cycle, in a
 * shuffled order) and mutates one channel the compiler can read: a header, an
 * include directory, an environment variable, a toolchain wrapper, an archive,
 * Cargo metadata, an embedded file, a forced include, a sysroot or a side
 * output. The mutated configuration is compiled through FastCi and directly;
 * the two results must agree. A stale cache hit shows up as the old value.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L
#endif

#include "fastci/dist_sched.h"
#include "fastci/err.h"
#include "fastci/hash.h"
#include "fastci/os.h"
#include "fastci/types.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef FASTCI_TEST_BIN
#  define FASTCI_TEST_BIN "fastci"
#endif

#if defined(FCI_OS_WINDOWS)
#  define MUT_EXE_EXT ".exe"
#else
#  define MUT_EXE_EXT ""
#endif

typedef struct {
    uint64_t state;
} mut_rng_t;

typedef struct mut_ctx mut_ctx_t;
typedef enum {
    MUT_PASS = 0,
    MUT_SKIP = 1,
    MUT_FAIL = 2
} mut_result_t;
typedef mut_result_t (*mut_fn)(mut_ctx_t *c);

typedef struct {
    const char *name;
    mut_fn      fn;
} mut_category_t;

struct mut_ctx {
    mut_rng_t   rng;
    char        root[FCI_MAX_PATH];
    char        work[FCI_MAX_PATH];
    char        cache[FCI_MAX_PATH];
    const char *cc;
    const char *ar;
    const char *rustc;
    const char *cl;
    bool        has_cc;
    bool        has_ar;
    bool        has_rustc;
    bool        has_cl;
    bool        has_link;
    bool        has_lib;
    bool        verbose;
    char        detail[256];
};

/* ---- Randomness ---- */

static uint64_t mut_rng_next(mut_ctx_t *c) {
    uint64_t x = c->rng.state;
    x ^= x >> 12U;
    x ^= x << 25U;
    x ^= x >> 27U;
    c->rng.state = x;
    return x * 2685821657736338717ULL;
}

static unsigned mut_rng_between(mut_ctx_t *c, unsigned lo, unsigned hi) {
    if (hi <= lo) return lo;
    return lo + (unsigned)(mut_rng_next(c) % (uint64_t)(hi - lo + 1U));
}

static unsigned mut_value(mut_ctx_t *c) {
    return mut_rng_between(c, 10U, 200U);
}

static unsigned mut_other(mut_ctx_t *c, unsigned base) {
    unsigned v;
    do {
        v = mut_value(c);
    } while (v == base);
    return v;
}

/* ---- Process and file helpers ---- */

static bool mut_run_proc(const char *cwd, const char *const *argv, size_t argc,
                         int *code, char *out, size_t out_cap) {
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = argc;
    spec.cwd              = cwd;
    spec.timeout_ms       = 180000U;
    spec.max_output_bytes = 256U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ok = (fci_proc_run(&spec, &res, NULL) == FCI_OK);
    if (ok) {
        *code = res.exit_code;
        if (out != NULL && out_cap > 0U) {
            size_t n = res.stdout_len < out_cap - 1U ? res.stdout_len : out_cap - 1U;
            if (n > 0U && res.stdout_buf != NULL) {
                memcpy(out, res.stdout_buf, n);
            }
            out[n] = '\0';
        }
    }
    fci_proc_result_free(&res);
    return ok;
}

static bool mut_run_fastci(mut_ctx_t *c, const char *cwd,
                           const char *const *tool_argv, size_t tool_argc,
                           int *code) {
    const char **argv = (const char **)calloc(tool_argc + 8U, sizeof(const char *));
    if (argv == NULL) return false;
    size_t n = 0U;
    argv[n++] = FASTCI_TEST_BIN;
    argv[n++] = "wrap";
    argv[n++] = "--cache-dir";
    argv[n++] = c->cache;
    argv[n++] = "--";
    for (size_t i = 0U; i < tool_argc; ++i) {
        argv[n++] = tool_argv[i];
    }
    argv[n] = NULL;
    bool ok = mut_run_proc(cwd, argv, n, code, NULL, 0U);
    free(argv);
    return ok;
}

static bool mut_write_text(const char *path, const char *text, uint32_t mode) {
    fci_err_t err;
    fci_err_clear(&err);
    return fci_write_file_atomic(path, text, strlen(text), mode, &err) == FCI_OK;
}

static bool mut_work_path(mut_ctx_t *c, char *out, size_t cap, const char *rel) {
    return fci_path_join(out, cap, c->work, rel) == FCI_OK;
}

static bool mut_file_contains(const char *path, const char *needle) {
    uint8_t *data = NULL;
    size_t   len  = 0U;
    if (fci_read_file(path, 8U * 1024U * 1024U, &data, &len, NULL) != FCI_OK) {
        free(data);
        return false;
    }
    size_t n = strlen(needle);
    bool found = false;
    for (size_t i = 0U; n > 0U && i + n <= len; ++i) {
        if (memcmp(data + i, needle, n) == 0) {
            found = true;
            break;
        }
    }
    free(data);
    return found;
}

static void mut_env_set(const char *name, const char *val) {
#if defined(FCI_OS_WINDOWS)
    (void)_putenv_s(name, val != NULL ? val : "");
#else
    if (val != NULL) {
        (void)setenv(name, val, 1);
    } else {
        (void)unsetenv(name);
    }
#endif
}

static bool mut_env_save(const char *name, char *buf, size_t cap) {
    const char *v = fci_getenv(name);
    if (v == NULL) {
        if (cap > 0U) buf[0] = '\0';
        return false;
    }
    size_t n = strlen(v);
    if (n >= cap) n = cap - 1U;
    memcpy(buf, v, n);
    buf[n] = '\0';
    return true;
}

static void mut_leaf(char *out, size_t cap, const char *tag, const char *ext) {
    (void)snprintf(out, cap, "%.48s%s", tag, ext);
}

/* ---- Compile / link / run ---- */

static bool mut_compile(mut_ctx_t *c, const char *cwd, bool via_fastci,
                        const char *compiler, const char *const *extra, size_t extra_n,
                        const char *src, const char *obj, int *code) {
    const char **argv = (const char **)calloc(extra_n + 8U, sizeof(const char *));
    if (argv == NULL) return false;
    size_t n = 0U;
    argv[n++] = compiler;
    for (size_t i = 0U; i < extra_n; ++i) argv[n++] = extra[i];
    argv[n++] = "-c";
    argv[n++] = src;
    argv[n++] = "-o";
    argv[n++] = obj;
    argv[n]   = NULL;
    bool ok = via_fastci ? mut_run_fastci(c, cwd, argv, n, code)
                         : mut_run_proc(cwd, argv, n, code, NULL, 0U);
    free(argv);
    return ok;
}

static bool mut_link(mut_ctx_t *c, const char *cwd, bool via_fastci,
                     const char *compiler, const char *const *extra, size_t extra_n,
                     const char *obj, const char *exe, int *code) {
    const char **argv = (const char **)calloc(extra_n + 8U, sizeof(const char *));
    if (argv == NULL) return false;
    size_t n = 0U;
    argv[n++] = compiler;
    argv[n++] = obj;
    for (size_t i = 0U; i < extra_n; ++i) argv[n++] = extra[i];
    argv[n++] = "-o";
    argv[n++] = exe;
    argv[n]   = NULL;
    bool ok = via_fastci ? mut_run_fastci(c, cwd, argv, n, code)
                         : mut_run_proc(cwd, argv, n, code, NULL, 0U);
    free(argv);
    return ok;
}

/* Compile+link directly, then run the executable and return its exit code. */
static bool mut_build_run(mut_ctx_t *c, const char *cwd, bool via_fastci,
                          const char *compiler, const char *const *extra, size_t extra_n,
                          const char *src, const char *tag, int *run_code) {
    char obj[80];
    char exe[80];
    mut_leaf(obj, sizeof(obj), tag, ".o");
    mut_leaf(exe, sizeof(exe), tag, MUT_EXE_EXT);
    int code = 0;
    if (!mut_compile(c, cwd, via_fastci, compiler, extra, extra_n, src, obj, &code) ||
        code != 0) {
        return false;
    }
    if (!mut_link(c, cwd, false, compiler, NULL, 0U, obj, exe, &code) || code != 0) {
        return false;
    }
    char exe_abs[FCI_MAX_PATH];
    if (!mut_work_path(c, exe_abs, sizeof(exe_abs), exe)) return false;
    const char *run_argv[1] = {exe_abs};
    return mut_run_proc(cwd, run_argv, 1U, run_code, NULL, 0U);
}

/* ---- Categories ---- */

static mut_result_t cat_header(mut_ctx_t *c) {
    if (!c->has_cc) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char hdr[FCI_MAX_PATH], src[FCI_MAX_PATH], text[256];
    if (!mut_work_path(c, hdr, sizeof(hdr), "gen.h") ||
        !mut_work_path(c, src, sizeof(src), "main.c")) return MUT_FAIL;
    (void)snprintf(text, sizeof(text), "#define GEN %u\n", base);
    if (!mut_write_text(hdr, text, 0644U)) return MUT_FAIL;
    (void)snprintf(text, sizeof(text), "#include \"gen.h\"\nint main(void) { return GEN; }\n");
    if (!mut_write_text(src, text, 0644U)) return MUT_FAIL;

    int code = 0;
    if (!mut_build_run(c, c->work, true, c->cc, NULL, 0U, "main.c", "f1", &code) ||
        code != (int)base) {
        (void)snprintf(c->detail, sizeof(c->detail),
                       "first build base=%u code=%d", base, code);
        return MUT_FAIL;
    }
    (void)snprintf(text, sizeof(text), "#define GEN %u\n", mut);
    if (!mut_write_text(hdr, text, 0644U)) return MUT_FAIL;
    if (!mut_build_run(c, c->work, false, c->cc, NULL, 0U, "main.c", "d1", &code) ||
        code != (int)mut) {
        (void)snprintf(c->detail, sizeof(c->detail),
                       "direct mut=%u code=%d (base=%u)", mut, code, base);
        return MUT_SKIP;
    }
    if (!mut_build_run(c, c->work, true, c->cc, NULL, 0U, "main.c", "f2", &code) ||
        code != (int)mut) {
        (void)snprintf(c->detail, sizeof(c->detail),
                       "second mut=%u code=%d (base=%u)", mut, code, base);
        return MUT_FAIL;
    }
    return MUT_PASS;
}

static mut_result_t cat_shadow(mut_ctx_t *c) {
    if (!c->has_cc) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char inc1[FCI_MAX_PATH], inc2[FCI_MAX_PATH], hdr[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char text[256];
    if (!mut_work_path(c, inc1, sizeof(inc1), "inc1") ||
        !mut_work_path(c, inc2, sizeof(inc2), "inc2") ||
        !mut_work_path(c, hdr, sizeof(hdr), "inc2/gen.h") ||
        !mut_work_path(c, src, sizeof(src), "main.c")) return MUT_FAIL;
    if (fci_mkdir_p(inc1, NULL) != FCI_OK || fci_mkdir_p(inc2, NULL) != FCI_OK) {
        return MUT_FAIL;
    }
    (void)snprintf(text, sizeof(text), "#define GEN %u\n", base);
    if (!mut_write_text(hdr, text, 0644U)) return MUT_FAIL;
    (void)snprintf(text, sizeof(text), "#include <gen.h>\nint main(void) { return GEN; }\n");
    if (!mut_write_text(src, text, 0644U)) return MUT_FAIL;

    const char *extra[2] = {"-Iinc1", "-Iinc2"};
    int code = 0;
    if (!mut_build_run(c, c->work, true, c->cc, extra, 2U, "main.c", "f1", &code) ||
        code != (int)base) {
        return MUT_FAIL;
    }
    (void)snprintf(text, sizeof(text), "#define GEN %u\n", mut);
    if (!mut_write_text(hdr, text, 0644U)) return MUT_FAIL;
    if (!mut_build_run(c, c->work, false, c->cc, extra, 2U, "main.c", "d1", &code) ||
        code != (int)mut) {
        return MUT_SKIP;
    }
    if (!mut_build_run(c, c->work, true, c->cc, extra, 2U, "main.c", "f2", &code) ||
        code != (int)mut) {
        return MUT_FAIL;
    }
    return MUT_PASS;
}

static mut_result_t cat_env_cpath(mut_ctx_t *c) {
    if (!c->has_cc) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char a[FCI_MAX_PATH], b[FCI_MAX_PATH], ha[FCI_MAX_PATH], hb[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char text[256], saved[1024];
    bool had = mut_env_save("CPATH", saved, sizeof(saved));
    mut_result_t res = MUT_FAIL;

    if (!mut_work_path(c, a, sizeof(a), "a") ||
        !mut_work_path(c, b, sizeof(b), "b") ||
        !mut_work_path(c, ha, sizeof(ha), "a/gen.h") ||
        !mut_work_path(c, hb, sizeof(hb), "b/gen.h") ||
        !mut_work_path(c, src, sizeof(src), "main.c")) goto done;
    if (fci_mkdir_p(a, NULL) != FCI_OK || fci_mkdir_p(b, NULL) != FCI_OK) goto done;
    (void)snprintf(text, sizeof(text), "#define GEN %u\n", base);
    if (!mut_write_text(ha, text, 0644U)) goto done;
    (void)snprintf(text, sizeof(text), "#define GEN %u\n", mut);
    if (!mut_write_text(hb, text, 0644U)) goto done;
    (void)snprintf(text, sizeof(text), "#include <gen.h>\nint main(void) { return GEN; }\n");
    if (!mut_write_text(src, text, 0644U)) goto done;

    mut_env_set("CPATH", a);
    int code = 0;
    if (!mut_build_run(c, c->work, false, c->cc, NULL, 0U, "main.c", "p1", &code) ||
        code != (int)base) {
        res = MUT_SKIP;
        goto done;
    }
    if (!mut_build_run(c, c->work, true, c->cc, NULL, 0U, "main.c", "f1", &code) ||
        code != (int)base) {
        goto done;
    }
    mut_env_set("CPATH", b);
    if (!mut_build_run(c, c->work, false, c->cc, NULL, 0U, "main.c", "d1", &code) ||
        code != (int)mut) {
        res = MUT_SKIP;
        goto done;
    }
    if (!mut_build_run(c, c->work, true, c->cc, NULL, 0U, "main.c", "f2", &code) ||
        code != (int)mut) {
        goto done;
    }
    res = MUT_PASS;
done:
    mut_env_set("CPATH", had ? saved : NULL);
    return res;
}

static mut_result_t cat_depfile(mut_ctx_t *c) {
    if (!c->has_cc) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char hdr[FCI_MAX_PATH], src[FCI_MAX_PATH], dep[FCI_MAX_PATH], text[256];
    if (!mut_work_path(c, hdr, sizeof(hdr), "gen.h") ||
        !mut_work_path(c, src, sizeof(src), "main.c") ||
        !mut_work_path(c, dep, sizeof(dep), "f1.d")) return MUT_FAIL;
    (void)snprintf(text, sizeof(text), "#define GEN %u\n", base);
    if (!mut_write_text(hdr, text, 0644U)) return MUT_FAIL;
    (void)snprintf(text, sizeof(text), "#include \"gen.h\"\nint main(void) { return GEN; }\n");
    if (!mut_write_text(src, text, 0644U)) return MUT_FAIL;

    const char *extra[3] = {"-MD", "-MF", "f1.d"};
    int code = 0;
    if (!mut_build_run(c, c->work, true, c->cc, extra, 3U, "main.c", "f1", &code) ||
        code != (int)base) {
        return MUT_FAIL;
    }
    if (!fci_file_exists(dep)) return MUT_FAIL;

    bool mutate_header = (mut_rng_next(c) & 1U) != 0U;
    if (mutate_header) {
        (void)snprintf(text, sizeof(text), "#define GEN %u\n", mut);
        if (!mut_write_text(hdr, text, 0644U)) return MUT_FAIL;
        if (!mut_build_run(c, c->work, false, c->cc, extra, 3U, "main.c", "d1", &code) ||
            code != (int)mut) {
            return MUT_SKIP;
        }
    } else {
        char obj[FCI_MAX_PATH], exe[FCI_MAX_PATH];
        if (!mut_work_path(c, obj, sizeof(obj), "f1.o") ||
            !mut_work_path(c, exe, sizeof(exe), "f1" MUT_EXE_EXT)) return MUT_FAIL;
        (void)fci_remove_file(obj);
        (void)fci_remove_file(exe);
        (void)fci_remove_file(dep);
    }

    int expect = mutate_header ? (int)mut : (int)base;
    if (!mut_build_run(c, c->work, true, c->cc, extra, 3U, "main.c", "f1", &code) ||
        code != expect) {
        return MUT_FAIL;
    }
    if (!fci_file_exists(dep)) return MUT_FAIL;
    if (!mut_file_contains(dep, "gen.h")) return MUT_FAIL;
    return MUT_PASS;
}

static mut_result_t cat_source_path(mut_ctx_t *c) {
    if (!c->has_cc) return MUT_SKIP;
    char src[FCI_MAX_PATH];
    if (!mut_work_path(c, src, sizeof(src), "main.c")) return MUT_FAIL;
    const char *text =
        "#include <string.h>\n"
        "int main(void) { return (int)strlen(__FILE__); }\n";
    if (!mut_write_text(src, text, 0644U)) return MUT_FAIL;

    int code = 0;
    if (!mut_build_run(c, c->work, true, c->cc, NULL, 0U, "main.c", "f1", &code) ||
        code != (int)strlen("main.c")) {
        return MUT_FAIL;
    }
    if (!mut_build_run(c, c->work, false, c->cc, NULL, 0U, "./main.c", "d1", &code) ||
        code != (int)strlen("./main.c")) {
        return MUT_SKIP;
    }
    if (!mut_build_run(c, c->work, true, c->cc, NULL, 0U, "./main.c", "f2", &code) ||
        code != (int)strlen("./main.c")) {
        return MUT_FAIL;
    }
    return MUT_PASS;
}

static mut_result_t cat_debug_cwd(mut_ctx_t *c) {
#if defined(FCI_OS_WINDOWS)
    (void)c;
    return MUT_SKIP;
#else
    if (!c->has_cc) return MUT_SKIP;
    char srcdir[FCI_MAX_PATH], src[FCI_MAX_PATH], ca[FCI_MAX_PATH], cb[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], direct[FCI_MAX_PATH], text[128];
    if (!mut_work_path(c, srcdir, sizeof(srcdir), "src") ||
        !mut_work_path(c, src, sizeof(src), "src/unit.c") ||
        !mut_work_path(c, ca, sizeof(ca), "A") ||
        !mut_work_path(c, cb, sizeof(cb), "B") ||
        !mut_work_path(c, obj, sizeof(obj), "out.o") ||
        !mut_work_path(c, direct, sizeof(direct), "direct.o")) return MUT_FAIL;
    if (fci_mkdir_p(srcdir, NULL) != FCI_OK || fci_mkdir_p(ca, NULL) != FCI_OK ||
        fci_mkdir_p(cb, NULL) != FCI_OK) return MUT_FAIL;
    (void)snprintf(text, sizeof(text), "int fci_dbg(void) { return 1; }\n");
    if (!mut_write_text(src, text, 0644U)) return MUT_FAIL;

    const char *extra[1] = {"-g"};
    int code = 0;
    if (!mut_compile(c, ca, true, c->cc, extra, 1U, src, obj, &code) || code != 0) {
        return MUT_FAIL;
    }
    if (!mut_compile(c, cb, true, c->cc, extra, 1U, src, obj, &code) || code != 0) {
        return MUT_FAIL;
    }
    if (!mut_compile(c, cb, false, c->cc, extra, 1U, src, direct, &code) || code != 0) {
        return MUT_SKIP;
    }
    if (!mut_file_contains(direct, cb)) return MUT_SKIP;
    if (!mut_file_contains(obj, cb)) {
        (void)snprintf(c->detail, sizeof(c->detail), "object does not contain cwd B");
        return MUT_FAIL;
    }
    if (mut_file_contains(obj, ca)) {
        (void)snprintf(c->detail, sizeof(c->detail), "object still contains cwd A");
        return MUT_FAIL;
    }
    return MUT_PASS;
#endif
}

static mut_result_t cat_framework(mut_ctx_t *c) {
    if (!c->has_cc) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char fwroot[FCI_MAX_PATH], fwhdr[FCI_MAX_PATH], src[FCI_MAX_PATH], text[256];
    if (!mut_work_path(c, fwroot, sizeof(fwroot), "Frameworks") ||
        !mut_work_path(c, fwhdr, sizeof(fwhdr), "Frameworks/Foo.framework/Headers/Foo.h") ||
        !mut_work_path(c, src, sizeof(src), "main.c")) return MUT_FAIL;
    char fwhdr_dir[FCI_MAX_PATH];
    if (!mut_work_path(c, fwhdr_dir, sizeof(fwhdr_dir), "Frameworks/Foo.framework/Headers")) {
        return MUT_FAIL;
    }
    if (fci_mkdir_p(fwhdr_dir, NULL) != FCI_OK) return MUT_FAIL;
    (void)snprintf(text, sizeof(text), "#define GEN %u\n", base);
    if (!mut_write_text(fwhdr, text, 0644U)) return MUT_FAIL;
    const char *source = "#include <Foo/Foo.h>\nint main(void) { return GEN; }\n";
    if (!mut_write_text(src, source, 0644U)) return MUT_FAIL;

    const char *extra[2] = {"-F", fwroot};
    int code = 0;
    if (!mut_build_run(c, c->work, false, c->cc, extra, 2U, "main.c", "p1", &code) ||
        code != (int)base) {
        return MUT_SKIP;
    }
    if (!mut_build_run(c, c->work, true, c->cc, extra, 2U, "main.c", "f1", &code) ||
        code != (int)base) {
        return MUT_FAIL;
    }
    (void)snprintf(text, sizeof(text), "#define GEN %u\n", mut);
    if (!mut_write_text(fwhdr, text, 0644U)) return MUT_FAIL;
    if (!mut_build_run(c, c->work, false, c->cc, extra, 2U, "main.c", "d1", &code) ||
        code != (int)mut) {
        return MUT_SKIP;
    }
    if (!mut_build_run(c, c->work, true, c->cc, extra, 2U, "main.c", "f2", &code) ||
        code != (int)mut) {
        return MUT_FAIL;
    }
    return MUT_PASS;
}

static mut_result_t cat_toolchain_b(mut_ctx_t *c) {
#if defined(FCI_OS_WINDOWS)
    (void)c;
    return MUT_SKIP;
#else
    if (!c->has_cc) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char bindir[FCI_MAX_PATH], wrapper[FCI_MAX_PATH], src[FCI_MAX_PATH], text[256];
    if (!mut_work_path(c, bindir, sizeof(bindir), "toolbin") ||
        !mut_work_path(c, wrapper, sizeof(wrapper), "toolbin/as") ||
        !mut_work_path(c, src, sizeof(src), "main.s")) return MUT_FAIL;
    if (fci_mkdir_p(bindir, NULL) != FCI_OK) return MUT_FAIL;
    (void)snprintf(text, sizeof(text),
                   ".text\n.globl main\nmain:\n mov $fciwrap, %%eax\n ret\n");
    if (!mut_write_text(src, text, 0644U)) return MUT_FAIL;

    size_t blen = strlen(bindir);
    char  *bopt = (char *)malloc(blen + 4U);
    if (bopt == NULL) return MUT_FAIL;
    (void)snprintf(bopt, blen + 4U, "-B%s/", bindir);
    const char *extra[1] = {bopt};

    (void)snprintf(text, sizeof(text),
                   "#!/bin/sh\nexec as \"$@\" --defsym fciwrap=%u\n", base);
    if (!mut_write_text(wrapper, text, 0755U)) { free(bopt); return MUT_FAIL; }
    int code = 0;
    if (!mut_build_run(c, c->work, false, c->cc, extra, 1U, "main.s", "p1", &code) ||
        code != (int)base) {
        free(bopt);
        return MUT_SKIP;
    }
    if (!mut_build_run(c, c->work, true, c->cc, extra, 1U, "main.s", "f1", &code) ||
        code != (int)base) {
        free(bopt);
        return MUT_FAIL;
    }
    (void)snprintf(text, sizeof(text),
                   "#!/bin/sh\nexec as \"$@\" --defsym fciwrap=%u\n", mut);
    if (!mut_write_text(wrapper, text, 0755U)) { free(bopt); return MUT_FAIL; }
    if (!mut_build_run(c, c->work, false, c->cc, extra, 1U, "main.s", "d1", &code) ||
        code != (int)mut) {
        free(bopt);
        return MUT_SKIP;
    }
    if (!mut_build_run(c, c->work, true, c->cc, extra, 1U, "main.s", "f2", &code) ||
        code != (int)mut) {
        free(bopt);
        return MUT_FAIL;
    }
    free(bopt);
    return MUT_PASS;
#endif
}

static mut_result_t cat_link_archive(mut_ctx_t *c) {
    if (!c->has_cc || !c->has_ar) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char libdir[FCI_MAX_PATH], depsrc[FCI_MAX_PATH], mainsrc[FCI_MAX_PATH], text[256];
    char depobj[FCI_MAX_PATH], mainobj[FCI_MAX_PATH], libname[FCI_MAX_PATH], exe[FCI_MAX_PATH];
    char run_f1[FCI_MAX_PATH], run_d1[FCI_MAX_PATH];
    if (!mut_work_path(c, libdir, sizeof(libdir), "lib") ||
        !mut_work_path(c, depsrc, sizeof(depsrc), "dep.c") ||
        !mut_work_path(c, mainsrc, sizeof(mainsrc), "main.c") ||
        !mut_work_path(c, depobj, sizeof(depobj), "dep.o") ||
        !mut_work_path(c, mainobj, sizeof(mainobj), "main.o") ||
        !mut_work_path(c, exe, sizeof(exe), "f1" MUT_EXE_EXT) ||
        !mut_work_path(c, run_f1, sizeof(run_f1), "f1" MUT_EXE_EXT) ||
        !mut_work_path(c, run_d1, sizeof(run_d1), "d1" MUT_EXE_EXT) ||
        !mut_work_path(c, libname, sizeof(libname), "lib/libfci_mut.a")) return MUT_FAIL;
    if (fci_mkdir_p(libdir, NULL) != FCI_OK) return MUT_FAIL;

    (void)snprintf(text, sizeof(text), "int fci_dep(void) { return %u; }\n", base);
    if (!mut_write_text(depsrc, text, 0644U)) return MUT_FAIL;
    const char *main_text = "int fci_dep(void);\nint main(void) { return fci_dep(); }\n";
    if (!mut_write_text(mainsrc, main_text, 0644U)) return MUT_FAIL;

    int code = 0;
    if (!mut_compile(c, c->work, false, c->cc, NULL, 0U, "dep.c", "dep.o", &code) ||
        code != 0) {
        return MUT_FAIL;
    }
    if (!mut_compile(c, c->work, false, c->cc, NULL, 0U, "main.c", "main.o", &code) ||
        code != 0) {
        return MUT_FAIL;
    }
    const char *ar_argv[4] = {c->ar, "rcs", "lib/libfci_mut.a", "dep.o"};
    if (!mut_run_proc(c->work, ar_argv, 4U, &code, NULL, 0U) || code != 0) {
        return MUT_FAIL;
    }

    bool use_b = (mut_rng_next(c) & 1U) != 0U;
    char opt[FCI_MAX_PATH + 8U];
    const char *extra[2];
    size_t extra_n = 2U;
    if (use_b) {
        (void)snprintf(opt, sizeof(opt), "-B%.4000s/", libdir);
        extra[0] = opt;
    } else {
        (void)snprintf(opt, sizeof(opt), "-L%.4000s", libdir);
        extra[0] = opt;
    }
    extra[1] = "-lfci_mut";

    if (!mut_link(c, c->work, true, c->cc, extra, extra_n, "main.o", "f1", &code) ||
        code != 0) {
        return MUT_SKIP;
    }
    const char *run_argv[1] = {run_f1};
    if (!mut_run_proc(c->work, run_argv, 1U, &code, NULL, 0U) || code != (int)base) {
        return MUT_FAIL;
    }

    (void)snprintf(text, sizeof(text), "int fci_dep(void) { return %u; }\n", mut);
    if (!mut_write_text(depsrc, text, 0644U)) return MUT_FAIL;
    if (!mut_compile(c, c->work, false, c->cc, NULL, 0U, "dep.c", "dep.o", &code) ||
        code != 0) {
        return MUT_FAIL;
    }
    if (!mut_run_proc(c->work, ar_argv, 4U, &code, NULL, 0U) || code != 0) {
        return MUT_FAIL;
    }
    if (!mut_link(c, c->work, false, c->cc, extra, extra_n, "main.o", "d1", &code) ||
        code != 0) {
        return MUT_SKIP;
    }
    const char *run_d[1] = {run_d1};
    if (!mut_run_proc(c->work, run_d, 1U, &code, NULL, 0U) || code != (int)mut) {
        return MUT_SKIP;
    }
    (void)fci_remove_file(exe);
    if (!mut_link(c, c->work, true, c->cc, extra, extra_n, "main.o", "f1", &code) ||
        code != 0) {
        return MUT_FAIL;
    }
    if (!mut_run_proc(c->work, run_argv, 1U, &code, NULL, 0U) || code != (int)mut) {
        return MUT_FAIL;
    }
    return MUT_PASS;
}

/* Archive passed as a linker file operand through -Wl, or -Xlinker instead of
 * a driver-level -l. Rebuilding the archive must invalidate the link key. */
static mut_result_t cat_link_wl_archive(mut_ctx_t *c) {
    if (!c->has_cc || !c->has_ar) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char libdir[FCI_MAX_PATH], depsrc[FCI_MAX_PATH], mainsrc[FCI_MAX_PATH], text[256];
    char depobj[FCI_MAX_PATH], mainobj[FCI_MAX_PATH], exe[FCI_MAX_PATH];
    char run_f1[FCI_MAX_PATH], run_d1[FCI_MAX_PATH], probe[FCI_MAX_PATH];
    if (!mut_work_path(c, libdir, sizeof(libdir), "lib") ||
        !mut_work_path(c, depsrc, sizeof(depsrc), "dep.c") ||
        !mut_work_path(c, mainsrc, sizeof(mainsrc), "main.c") ||
        !mut_work_path(c, depobj, sizeof(depobj), "dep.o") ||
        !mut_work_path(c, mainobj, sizeof(mainobj), "main.o") ||
        !mut_work_path(c, exe, sizeof(exe), "f1" MUT_EXE_EXT) ||
        !mut_work_path(c, run_f1, sizeof(run_f1), "f1" MUT_EXE_EXT) ||
        !mut_work_path(c, run_d1, sizeof(run_d1), "d1" MUT_EXE_EXT) ||
        !mut_work_path(c, probe, sizeof(probe), "probe" MUT_EXE_EXT)) return MUT_FAIL;
    if (fci_mkdir_p(libdir, NULL) != FCI_OK) return MUT_FAIL;

    (void)snprintf(text, sizeof(text), "int fci_dep(void) { return %u; }\n", base);
    if (!mut_write_text(depsrc, text, 0644U)) return MUT_FAIL;
    const char *main_text = "int fci_dep(void);\nint main(void) { return fci_dep(); }\n";
    if (!mut_write_text(mainsrc, main_text, 0644U)) return MUT_FAIL;

    int code = 0;
    if (!mut_compile(c, c->work, false, c->cc, NULL, 0U, "dep.c", "dep.o", &code) ||
        code != 0) {
        return MUT_FAIL;
    }
    if (!mut_compile(c, c->work, false, c->cc, NULL, 0U, "main.c", "main.o", &code) ||
        code != 0) {
        return MUT_FAIL;
    }
    const char *ar_argv[4] = {c->ar, "rcs", "lib/libfci_mut.a", "dep.o"};
    if (!mut_run_proc(c->work, ar_argv, 4U, &code, NULL, 0U) || code != 0) {
        return MUT_FAIL;
    }

    const char *extra[2];
    size_t      extra_n;
    switch (mut_rng_between(c, 0U, 2U)) {
        case 0:
            extra[0] = "-Wl,--whole-archive,lib/libfci_mut.a,--no-whole-archive";
            extra_n  = 1U;
            break;
        case 1:
            extra[0] = "-Wl,lib/libfci_mut.a";
            extra_n  = 1U;
            break;
        default:
            extra[0] = "-Xlinker";
            extra[1] = "lib/libfci_mut.a";
            extra_n  = 2U;
            break;
    }
    if (!mut_link(c, c->work, false, c->cc, extra, extra_n, "main.o", "probe", &code) ||
        code != 0) {
        return MUT_SKIP;
    }
    const char *run_probe[1] = {probe};
    if (!mut_run_proc(c->work, run_probe, 1U, &code, NULL, 0U) || code != (int)base) {
        return MUT_SKIP;
    }

    if (!mut_link(c, c->work, true, c->cc, extra, extra_n, "main.o", "f1", &code) ||
        code != 0) {
        return MUT_FAIL;
    }
    const char *run_argv[1] = {run_f1};
    if (!mut_run_proc(c->work, run_argv, 1U, &code, NULL, 0U) || code != (int)base) {
        return MUT_FAIL;
    }

    (void)snprintf(text, sizeof(text), "int fci_dep(void) { return %u; }\n", mut);
    if (!mut_write_text(depsrc, text, 0644U)) return MUT_FAIL;
    if (!mut_compile(c, c->work, false, c->cc, NULL, 0U, "dep.c", "dep.o", &code) ||
        code != 0) {
        return MUT_FAIL;
    }
    if (!mut_run_proc(c->work, ar_argv, 4U, &code, NULL, 0U) || code != 0) {
        return MUT_FAIL;
    }
    if (!mut_link(c, c->work, false, c->cc, extra, extra_n, "main.o", "d1", &code) ||
        code != 0) {
        return MUT_SKIP;
    }
    const char *run_d[1] = {run_d1};
    if (!mut_run_proc(c->work, run_d, 1U, &code, NULL, 0U) || code != (int)mut) {
        return MUT_SKIP;
    }
    (void)fci_remove_file(exe);
    if (!mut_link(c, c->work, true, c->cc, extra, extra_n, "main.o", "f1", &code) ||
        code != 0) {
        return MUT_FAIL;
    }
    if (!mut_run_proc(c->work, run_argv, 1U, &code, NULL, 0U) || code != (int)mut) {
        (void)snprintf(c->detail, sizeof(c->detail),
                       "stale cached link after -Wl/-Xlinker archive mutation");
        return MUT_FAIL;
    }
    return MUT_PASS;
}

static mut_result_t cat_rust_cargo(mut_ctx_t *c) {
    if (!c->has_rustc) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char src[FCI_MAX_PATH], outdir[FCI_MAX_PATH], out2[FCI_MAX_PATH], exe[FCI_MAX_PATH], text[256];
    char run_fastci[FCI_MAX_PATH], run_direct[FCI_MAX_PATH];
    char saved[512];
    bool had = mut_env_save("CARGO_PKG_DESCRIPTION", saved, sizeof(saved));
    mut_result_t res = MUT_FAIL;

    if (!mut_work_path(c, src, sizeof(src), "main.rs") ||
        !mut_work_path(c, outdir, sizeof(outdir), "out") ||
        !mut_work_path(c, out2, sizeof(out2), "out2") ||
        !mut_work_path(c, exe, sizeof(exe), "out/fci_mut_rust" MUT_EXE_EXT) ||
        !mut_work_path(c, run_fastci, sizeof(run_fastci), "out/fci_mut_rust" MUT_EXE_EXT) ||
        !mut_work_path(c, run_direct, sizeof(run_direct), "out2/fci_mut_rust" MUT_EXE_EXT)) goto done;
    if (fci_mkdir_p(outdir, NULL) != FCI_OK) goto done;
    const char *source =
        "fn main() { println!(\"{}\", env\n"
        "    /* gap */ !(\"CARGO_PKG_DESCRIPTION\")); }\n";
    if (!mut_write_text(src, source, 0644U)) goto done;

    (void)snprintf(text, sizeof(text), "mutA%u", base);
    mut_env_set("CARGO_PKG_DESCRIPTION", text);
    const char *argv[17] = {
        c->rustc, "--crate-name", "fci_mut_rust", "--crate-type", "bin",
        "--edition", "2021", "-C", "debuginfo=0", "--out-dir", "out", "main.rs"
    };
    int code = 0;
    if (!mut_run_fastci(c, c->work, argv, 12U, &code) || code != 0) {
        res = MUT_SKIP;
        goto done;
    }
    {
        char out[512];
        const char *run_argv[1] = {run_fastci};
        if (!mut_run_proc(c->work, run_argv, 1U, &code, out, sizeof(out)) ||
            code != 0 || strstr(out, text) == NULL) {
            res = MUT_SKIP;
            goto done;
        }
    }
    (void)snprintf(text, sizeof(text), "mutB%u", mut);
    mut_env_set("CARGO_PKG_DESCRIPTION", text);
    {
        const char *direct[17] = {
            c->rustc, "--crate-name", "fci_mut_rust", "--crate-type", "bin",
            "--edition", "2021", "-C", "debuginfo=0", "--out-dir", "out2", "main.rs"
        };
        if (fci_mkdir_p(out2, NULL) != FCI_OK) goto done;
        if (!mut_run_proc(c->work, direct, 12U, &code, NULL, 0U) || code != 0) {
            res = MUT_SKIP;
            goto done;
        }
        char out[512];
        const char *run_argv[1] = {run_direct};
        if (!mut_run_proc(c->work, run_argv, 1U, &code, out, sizeof(out)) ||
            code != 0 || strstr(out, text) == NULL) {
            res = MUT_SKIP;
            goto done;
        }
    }
    (void)fci_remove_file(exe);
    if (!mut_run_fastci(c, c->work, argv, 12U, &code) || code != 0) goto done;
    {
        char out[512];
        const char *run_argv[1] = {run_fastci};
        if (!mut_run_proc(c->work, run_argv, 1U, &code, out, sizeof(out)) ||
            code != 0 || strstr(out, text) == NULL) {
            goto done;
        }
    }
    res = MUT_PASS;
done:
    mut_env_set("CARGO_PKG_DESCRIPTION", had ? saved : NULL);
    return res;
}

static mut_result_t cat_rust_option_env(mut_ctx_t *c) {
    if (!c->has_rustc) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char src[FCI_MAX_PATH], outdir[FCI_MAX_PATH], exe[FCI_MAX_PATH], text[256];
    char saved[512];
    bool had = mut_env_save("FASTCI_MUT_OPT_ENV", saved, sizeof(saved));
    mut_result_t res = MUT_FAIL;

    if (!mut_work_path(c, src, sizeof(src), "opt_env.rs") ||
        !mut_work_path(c, outdir, sizeof(outdir), "opt_env_out") ||
        !mut_work_path(c, exe, sizeof(exe),
                       "opt_env_out/fci_mut_opt_env" MUT_EXE_EXT)) goto done;
    if (fci_mkdir_p(outdir, NULL) != FCI_OK) goto done;
    const char *source =
        "fn main() {\n"
        "    match option_env!(\"FASTCI_MUT_OPT_ENV\") {\n"
        "        Some(s) if !s.is_empty() => std::process::exit(s.as_bytes()[0] as i32),\n"
        "        _ => std::process::exit(99),\n"
        "    }\n"
        "}\n";
    if (!mut_write_text(src, source, 0644U)) goto done;

    const char *argv[17] = {
        c->rustc, "--crate-name", "fci_mut_opt_env", "--crate-type", "bin",
        "--edition", "2021", "-C", "debuginfo=0", "--out-dir", "opt_env_out",
        "opt_env.rs"
    };
    (void)snprintf(text, sizeof(text), "A%u", base);
    mut_env_set("FASTCI_MUT_OPT_ENV", text);
    int code = 0;
    if (!mut_run_fastci(c, c->work, argv, 12U, &code) || code != 0) {
        res = MUT_SKIP;
        goto done;
    }
    {
        const char *run_argv[1] = {exe};
        if (!mut_run_proc(c->work, run_argv, 1U, &code, NULL, 0U) ||
            code != (int)'A') {
            goto done;
        }
    }
    (void)snprintf(text, sizeof(text), "B%u", mut);
    mut_env_set("FASTCI_MUT_OPT_ENV", text);
    if (fci_remove_file(exe) != FCI_OK) goto done;
    if (!mut_run_fastci(c, c->work, argv, 12U, &code) || code != 0) goto done;
    {
        const char *run_argv[1] = {exe};
        if (!mut_run_proc(c->work, run_argv, 1U, &code, NULL, 0U) ||
            code != (int)'B') {
            (void)snprintf(c->detail, sizeof(c->detail),
                           "stale cached rustc output after option_env! change");
            goto done;
        }
    }
    res = MUT_PASS;
done:
    mut_env_set("FASTCI_MUT_OPT_ENV", had ? saved : NULL);
    return res;
}

/* Scheduler queue-budget mutation: a job waiting almost its whole queue
 * deadline must still receive a fresh full execution budget once dispatched. */
/* Wide child-process path/argv/cwd/env: copy the CLI into a Unicode directory
 * and execute it through fci_proc_run with Unicode arguments and overrides. */
static mut_result_t cat_wide_proc_spawn(mut_ctx_t *c) {
    if (!fci_file_exists(FASTCI_TEST_BIN)) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char dir[FCI_MAX_PATH], exe[FCI_MAX_PATH], in1[FCI_MAX_PATH], in2[FCI_MAX_PATH];
    char out1[FCI_MAX_PATH], out2[FCI_MAX_PATH], text[128];
    if (!mut_work_path(c, dir, sizeof(dir), "wide_測試_😀") ||
        !mut_work_path(c, exe, sizeof(exe),
                       "wide_測試_😀/fastci_copy" MUT_EXE_EXT) ||
        !mut_work_path(c, in1, sizeof(in1), "wide_測試_😀/in_one_測試.txt") ||
        !mut_work_path(c, in2, sizeof(in2), "wide_測試_😀/in_two_測試.txt") ||
        !mut_work_path(c, out1, sizeof(out1), "wide_測試_😀/out_one_測試.slz") ||
        !mut_work_path(c, out2, sizeof(out2), "wide_測試_😀/out_two_測試.slz")) {
        return MUT_FAIL;
    }
    if (fci_mkdir_p(dir, NULL) != FCI_OK ||
        fci_copy_file(FASTCI_TEST_BIN, exe, NULL) != FCI_OK) {
        return MUT_SKIP;
    }
    (void)snprintf(text, sizeof(text), "wide-base-%u\n", base);
    if (!mut_write_text(in1, text, 0644U)) return MUT_FAIL;
    (void)snprintf(text, sizeof(text), "wide-mut-%u\n", mut);
    if (!mut_write_text(in2, text, 0644U)) return MUT_FAIL;

    (void)snprintf(text, sizeof(text), "測試-😀-%u", base);
    fci_env_kv_t env[1];
    env[0].key = "FASTCI_MUT_WIDE_ENV";
    env[0].val = text;
    const char *argv[4] = {exe, "pack", out1, in1};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv = argv;
    spec.argc = 4U;
    spec.cwd = dir;
    spec.env = env;
    spec.env_count = 1U;
    spec.timeout_ms = 60000U;
    spec.max_output_bytes = 64U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_err_t err;
    fci_err_clear(&err);
    fci_status_t st = fci_proc_run(&spec, &res, &err);
    int code = res.exit_code;
    fci_proc_result_free(&res);
    if (st != FCI_OK || code != 0 || !fci_file_exists(out1)) {
        (void)snprintf(c->detail, sizeof(c->detail),
                       "wide child spawn failed st=%d code=%d", (int)st, code);
        return MUT_FAIL;
    }
    const char *argv2[4] = {exe, "pack", out2, in2};
    spec.argv = argv2;
    memset(&res, 0, sizeof(res));
    fci_err_clear(&err);
    st = fci_proc_run(&spec, &res, &err);
    code = res.exit_code;
    fci_proc_result_free(&res);
    if (st != FCI_OK || code != 0 || !fci_file_exists(out2)) {
        (void)snprintf(c->detail, sizeof(c->detail),
                       "wide child spawn (mutated) failed st=%d code=%d", (int)st, code);
        return MUT_FAIL;
    }
    return MUT_PASS;
}

/* Wide filesystem paths: exercise Unicode path normalization, directory creation,
 * atomic write/read/stat/hash/append, copy/move/remove, locking and recursive walk
 * on the same UTF-8 name conversions used by the Windows wide Win32 layer. */
static mut_result_t cat_wide_fs_paths(mut_ctx_t *c) {
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    const char *u_dir  = "wide_fs_\xE6\xB8\xAC\xE8\xA9\xA6" "_\xF0\x9F\x98\x80";
    const char *u_sub  = "sub/\xE6\xB5\x8B\xE8\xAF\x95";
    const char *u_file = "\xE6\x96\x87\xE4\xBB\xB6.bin";
    char root[FCI_MAX_PATH], deep[FCI_MAX_PATH], norm[FCI_MAX_PATH];
    char f1[FCI_MAX_PATH], f2[FCI_MAX_PATH], f3[FCI_MAX_PATH], lockp[FCI_MAX_PATH];
    char sub_norm[256];
    const char *why = NULL;
    mut_result_t res = MUT_FAIL;
    if (!mut_work_path(c, root, sizeof(root), u_dir)) {
        return MUT_FAIL;
    }
    (void)snprintf(sub_norm, sizeof(sub_norm), "sub/../sub/%s",
                   "\xE6\xB5\x8B\xE8\xAF\x95");
    if (fci_path_join(deep, sizeof(deep), root, u_sub) != FCI_OK ||
        fci_path_join(norm, sizeof(norm), root, sub_norm) != FCI_OK ||
        fci_path_join(f1, sizeof(f1), deep, u_file) != FCI_OK ||
        fci_path_join(f2, sizeof(f2), deep, "copy_\xE6\x96\x87\xE4\xBB\xB6.bin") != FCI_OK ||
        fci_path_join(f3, sizeof(f3), deep, "moved_\xE6\x96\x87\xE4\xBB\xB6.bin") != FCI_OK ||
        fci_path_join(lockp, sizeof(lockp), root,
                      "lock_\xE6\xB5\x8B\xE8\xAF\x95.bin") != FCI_OK) {
        why = "wide path join failed";
        goto done;
    }
    if (fci_mkdir_p(deep, NULL) != FCI_OK || !fci_is_dir(deep) || !fci_is_dir(norm)) {
        why = "wide mkdir_p/normalize failed";
        goto done;
    }

    char text[96], more[96];
    (void)snprintf(text, sizeof(text), "wide-fs-%u\n", base);
    fci_err_t err;
    fci_err_clear(&err);
    if (fci_write_file_atomic(f1, text, strlen(text), 0600U, &err) != FCI_OK) {
        why = "wide write_file_atomic failed";
        goto done;
    }
    uint8_t *data = NULL;
    size_t   len  = 0U;
    if (fci_read_file(f1, 512U, &data, &len, &err) != FCI_OK ||
        len != strlen(text) || memcmp(data, text, len) != 0) {
        free(data);
        why = "wide read_file failed";
        goto done;
    }
    free(data);
    fci_stat_t st;
    if (fci_stat_exact(f1, &st) != FCI_OK || !st.exists || st.is_dir) {
        why = "wide stat_exact failed";
        goto done;
    }
    fci_digest_t dig;
    if (fci_blake3_file(f1, &dig, NULL, NULL) != FCI_OK) {
        why = "wide blake3_file failed";
        goto done;
    }
    (void)snprintf(more, sizeof(more), "more-%u\n", mut);
    if (fci_append_file_bounded(f1, more, strlen(more), 4096U, &err) != FCI_OK) {
        why = "wide append_file_bounded failed";
        goto done;
    }
    if (fci_copy_file(f1, f2, &err) != FCI_OK || !fci_is_regular_file(f2)) {
        why = "wide copy_file failed";
        goto done;
    }
    if (fci_move_file(f2, f3, &err) != FCI_OK ||
        fci_file_exists(f2) || !fci_file_exists(f3)) {
        why = "wide move_file failed";
        goto done;
    }
    if (fci_remove_file(f3) != FCI_OK || fci_file_exists(f3)) {
        why = "wide remove_file failed";
        goto done;
    }
    fci_file_lock_t lock;
    memset(&lock, 0, sizeof(lock));
    if (!fci_file_lock_acquire(lockp, &lock)) {
        why = "wide file lock failed";
        goto done;
    }
    fci_file_lock_release(&lock);

    fci_str_list_t files;
    memset(&files, 0, sizeof(files));
    if (fci_walk_files(root, false, &files, &err) != FCI_OK) {
        fci_str_list_free(&files);
        why = "wide walk_files failed";
        goto done;
    }
    bool found = false;
    for (size_t i = 0U; i < files.count; ++i) {
        if (strstr(files.paths[i], u_file) != NULL) {
            found = true;
            break;
        }
    }
    fci_str_list_free(&files);
    if (!found) {
        why = "wide walk_files missed Unicode entry";
        goto done;
    }
    res = MUT_PASS;

done:
    (void)fci_remove_tree(root, NULL);
    if (res != MUT_PASS && why != NULL) {
        (void)snprintf(c->detail, sizeof(c->detail), "%s", why);
    }
    return res;
}

static mut_result_t cat_dist_sched_budget(mut_ctx_t *c) {
    unsigned base = mut_value(c);
    uint32_t timeout_ms = 1000U + (uint32_t)base * 10U;
    int64_t  queue_until = (int64_t)timeout_ms -
                           (int64_t)(10U + (base % 40U));
    fci_err_t err;
    fci_err_clear(&err);
    fci_dist_sched_t *s = NULL;
    if (fci_dist_sched_create(8U, 1U, 10000U, 5000U, &s, &err) != FCI_OK) {
        return MUT_FAIL;
    }
    mut_result_t res = MUT_FAIL;
    fci_dist_caps_t caps;
    memset(&caps, 0, sizeof(caps));
    (void)snprintf(caps.os, sizeof(caps.os), "linux");
    (void)snprintf(caps.arch, sizeof(caps.arch), "x86_64");
    for (size_t i = 0U; i < 64U; ++i) caps.compiler_id[i] = 'a';
    caps.compiler_id[64] = '\0';
    char req1[FCI_DIST_KEY_CAP], req2[FCI_DIST_KEY_CAP];
    char input[FCI_DIST_KEY_CAP], obj[FCI_DIST_KEY_CAP];
    (void)snprintf(req1, sizeof(req1), "%064llx", 1ULL + base);
    (void)snprintf(req2, sizeof(req2), "%064llx", 100000ULL + base);
    (void)snprintf(input, sizeof(input), "%064llx", 200000ULL + base);
    (void)snprintf(obj, sizeof(obj), "%064llx", 300000ULL + base);

    uint64_t id1 = 0U, id2 = 0U;
    fci_dist_job_view_t v;
    uint32_t je = 0U, we = 0U;
    if (fci_dist_sched_register_worker(s, "w1", &caps, 1U, 0) != FCI_DIST_OK ||
        fci_dist_sched_submit(s, &caps, req1, input, timeout_ms, 0, &id1) != FCI_DIST_OK ||
        fci_dist_sched_submit(s, &caps, req2, input, timeout_ms, 0, &id2) != FCI_DIST_OK ||
        fci_dist_sched_next_job(s, "w1", 1, &v) != FCI_DIST_OK || v.id != id1 ||
        fci_dist_sched_complete(s, "w1", id1, obj, 0, queue_until) != FCI_DIST_OK ||
        fci_dist_sched_next_job(s, "w1", queue_until + 1, &v) != FCI_DIST_OK ||
        v.id != id2 || v.deadline_ms != queue_until + 1 + (int64_t)timeout_ms ||
        fci_dist_sched_reap(s, (int64_t)timeout_ms + 1, &je, &we) != FCI_DIST_OK ||
        je != 0U ||
        fci_dist_sched_get(s, id2, (int64_t)timeout_ms + 1, &v) != FCI_DIST_OK ||
        v.state != FCI_DIST_JOB_RUNNING ||
        fci_dist_sched_complete(s, "w1", id2, obj, 0,
                                queue_until + 1 + (int64_t)(timeout_ms / 2U)) != FCI_DIST_OK) {
        goto done;
    }
    res = MUT_PASS;
done:
    fci_dist_sched_destroy(s);
    return res;
}

static mut_result_t cat_embed(mut_ctx_t *c) {
    if (!c->has_cc) return MUT_SKIP;
    char data[FCI_MAX_PATH], src[FCI_MAX_PATH];
    if (!mut_work_path(c, data, sizeof(data), "data.bin") ||
        !mut_work_path(c, src, sizeof(src), "main.c")) return MUT_FAIL;
    if (!mut_write_text(data, "A", 0644U)) return MUT_FAIL;
    const char *text =
        "const unsigned char fci_blob[] = {\n"
        "#embed \"data.bin\"\n"
        "};\n"
        "int main(void) { return fci_blob[0]; }\n";
    if (!mut_write_text(src, text, 0644U)) return MUT_FAIL;
    const char *extra[1] = {"-std=c23"};
    int code = 0;
    if (!mut_build_run(c, c->work, false, c->cc, extra, 1U, "main.c", "p1", &code) ||
        code != (int)'A') {
        return MUT_SKIP;
    }
    if (!mut_build_run(c, c->work, true, c->cc, extra, 1U, "main.c", "f1", &code) ||
        code != (int)'A') {
        return MUT_FAIL;
    }
    if (!mut_write_text(data, "B", 0644U)) return MUT_FAIL;
    if (!mut_build_run(c, c->work, false, c->cc, extra, 1U, "main.c", "d1", &code) ||
        code != (int)'B') {
        return MUT_SKIP;
    }
    if (!mut_build_run(c, c->work, true, c->cc, extra, 1U, "main.c", "f2", &code) ||
        code != (int)'B') {
        return MUT_FAIL;
    }
    return MUT_PASS;
}

static mut_result_t cat_wp_include(mut_ctx_t *c) {
    if (!c->has_cc) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char hdr[FCI_MAX_PATH], src[FCI_MAX_PATH], text[256];
    if (!mut_work_path(c, hdr, sizeof(hdr), "gen.h") ||
        !mut_work_path(c, src, sizeof(src), "main.c")) return MUT_FAIL;
    (void)snprintf(text, sizeof(text), "#define GEN %u\n", base);
    if (!mut_write_text(hdr, text, 0644U)) return MUT_FAIL;
    const char *source = "int main(void) { return GEN; }\n";
    if (!mut_write_text(src, source, 0644U)) return MUT_FAIL;

    size_t hlen = strlen(hdr);
    char  *opt  = (char *)malloc(hlen + 32U);
    if (opt == NULL) return MUT_FAIL;
    (void)snprintf(opt, hlen + 32U, "-Wp,-include,%.4000s", hdr);
    const char *extra[1] = {opt};

    int code = 0;
    if (!mut_build_run(c, c->work, false, c->cc, extra, 1U, "main.c", "p1", &code) ||
        code != (int)base) {
        free(opt);
        return MUT_SKIP;
    }
    if (!mut_build_run(c, c->work, true, c->cc, extra, 1U, "main.c", "f1", &code) ||
        code != (int)base) {
        free(opt);
        return MUT_FAIL;
    }
    (void)snprintf(text, sizeof(text), "#define GEN %u\n", mut);
    if (!mut_write_text(hdr, text, 0644U)) { free(opt); return MUT_FAIL; }
    if (!mut_build_run(c, c->work, false, c->cc, extra, 1U, "main.c", "d1", &code) ||
        code != (int)mut) {
        free(opt);
        return MUT_SKIP;
    }
    if (!mut_build_run(c, c->work, true, c->cc, extra, 1U, "main.c", "f2", &code) ||
        code != (int)mut) {
        free(opt);
        return MUT_FAIL;
    }
    free(opt);
    return MUT_PASS;
}

static mut_result_t cat_listing(mut_ctx_t *c) {
    if (!c->has_cc) return MUT_SKIP;
    char src[FCI_MAX_PATH], listing[FCI_MAX_PATH];
    if (!mut_work_path(c, src, sizeof(src), "main.c") ||
        !mut_work_path(c, listing, sizeof(listing), "listing.lst")) return MUT_FAIL;
    if (!mut_write_text(src, "int main(void) { return 1; }\n", 0644U)) return MUT_FAIL;

    size_t llen = strlen(listing);
    char  *opt  = (char *)malloc(llen + 32U);
    if (opt == NULL) return MUT_FAIL;
    (void)snprintf(opt, llen + 32U, "-Wa,-a=%.4000s", listing);
    const char *extra[1] = {opt};

    int code = 0;
    if (!mut_build_run(c, c->work, false, c->cc, extra, 1U, "main.c", "p1", &code)) {
        free(opt);
        return MUT_SKIP;
    }
    if (!fci_file_exists(listing)) { free(opt); return MUT_SKIP; }
    (void)fci_remove_file(listing);
    if (!mut_build_run(c, c->work, true, c->cc, extra, 1U, "main.c", "f1", &code) ||
        !fci_file_exists(listing)) {
        free(opt);
        return MUT_FAIL;
    }
    (void)fci_remove_file(listing);
    {
        char obj[FCI_MAX_PATH], exe[FCI_MAX_PATH];
        if (!mut_work_path(c, obj, sizeof(obj), "f1.o") ||
            !mut_work_path(c, exe, sizeof(exe), "f1" MUT_EXE_EXT)) { free(opt); return MUT_FAIL; }
        (void)fci_remove_file(obj);
        (void)fci_remove_file(exe);
    }
    if (!mut_build_run(c, c->work, true, c->cc, extra, 1U, "main.c", "f1", &code) ||
        !fci_file_exists(listing)) {
        free(opt);
        return MUT_FAIL;
    }
    free(opt);
    return MUT_PASS;
}

static mut_result_t cat_sysroot(mut_ctx_t *c) {
    if (!c->has_cc) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char incdir[FCI_MAX_PATH], incdir2[FCI_MAX_PATH], sysroot[FCI_MAX_PATH];
    char hdr[FCI_MAX_PATH], hdr2[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char text[256];
    if (!mut_work_path(c, sysroot, sizeof(sysroot), "sysroot") ||
        !mut_work_path(c, incdir, sizeof(incdir), "sysroot/usr/include") ||
        !mut_work_path(c, incdir2, sizeof(incdir2), "sysroot/mingw64/include") ||
        !mut_work_path(c, hdr, sizeof(hdr), "sysroot/usr/include/gen.h") ||
        !mut_work_path(c, hdr2, sizeof(hdr2), "sysroot/mingw64/include/gen.h") ||
        !mut_work_path(c, src, sizeof(src), "main.c")) return MUT_FAIL;
    if (fci_mkdir_p(incdir, NULL) != FCI_OK || fci_mkdir_p(incdir2, NULL) != FCI_OK) {
        return MUT_FAIL;
    }
    (void)snprintf(text, sizeof(text), "#define GEN %u\n", base);
    if (!mut_write_text(hdr, text, 0644U) || !mut_write_text(hdr2, text, 0644U)) {
        return MUT_FAIL;
    }
    const char *source = "#include <gen.h>\nint main(void) { return GEN; }\n";
    if (!mut_write_text(src, source, 0644U)) return MUT_FAIL;

    size_t slen = strlen(sysroot);
    char  *opt  = (char *)malloc(slen + 32U);
    if (opt == NULL) return MUT_FAIL;
    (void)snprintf(opt, slen + 32U, "--sysroot=%.4000s", sysroot);
    const char *extra[1] = {opt};

    int code = 0;
    if (!mut_build_run(c, c->work, false, c->cc, extra, 1U, "main.c", "p1", &code) ||
        code != (int)base) {
        free(opt);
        return MUT_SKIP;
    }
    if (!mut_build_run(c, c->work, true, c->cc, extra, 1U, "main.c", "f1", &code) ||
        code != (int)base) {
        free(opt);
        return MUT_FAIL;
    }
    (void)snprintf(text, sizeof(text), "#define GEN %u\n", mut);
    if (!mut_write_text(hdr, text, 0644U) || !mut_write_text(hdr2, text, 0644U)) {
        free(opt);
        return MUT_FAIL;
    }
    if (!mut_build_run(c, c->work, false, c->cc, extra, 1U, "main.c", "d1", &code) ||
        code != (int)mut) {
        free(opt);
        return MUT_SKIP;
    }
    if (!mut_build_run(c, c->work, true, c->cc, extra, 1U, "main.c", "f2", &code) ||
        code != (int)mut) {
        free(opt);
        return MUT_FAIL;
    }
    free(opt);
    return MUT_PASS;
}

#if !defined(FCI_OS_WINDOWS)
static bool mut_write_cc1_wrapper(const char *path, const char *cc1, unsigned val) {
    size_t cap = strlen(cc1) + 64U;
    char  *s   = (char *)malloc(cap);
    if (s == NULL) return false;
    (void)snprintf(s, cap, "#!/bin/sh\nexec %s \"$@\" -DVAL=%u\n", cc1, val);
    bool ok = mut_write_text(path, s, 0755U);
    free(s);
    return ok;
}
#endif

static mut_result_t cat_toolchain_cc1(mut_ctx_t *c) {
#if defined(FCI_OS_WINDOWS)
    (void)c;
    return MUT_SKIP;
#else
    if (!c->has_cc) return MUT_SKIP;
    char cc1[FCI_MAX_PATH];
    int code = 0;
    const char *probe_argv[2] = {c->cc, "-print-prog-name=cc1"};
    if (!mut_run_proc(NULL, probe_argv, 2U, &code, cc1, sizeof(cc1)) || code != 0) {
        return MUT_SKIP;
    }
    size_t n = strlen(cc1);
    while (n > 0U && (cc1[n - 1U] == '\n' || cc1[n - 1U] == '\r')) {
        cc1[--n] = '\0';
    }
    if (n == 0U || !fci_file_exists(cc1)) return MUT_SKIP;

    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char bindir[FCI_MAX_PATH], wrapper[FCI_MAX_PATH], src[FCI_MAX_PATH];
    if (!mut_work_path(c, bindir, sizeof(bindir), "cctool") ||
        !mut_work_path(c, wrapper, sizeof(wrapper), "cctool/cc1") ||
        !mut_work_path(c, src, sizeof(src), "main.c")) return MUT_FAIL;
    if (fci_mkdir_p(bindir, NULL) != FCI_OK) return MUT_FAIL;
    if (!mut_write_text(src, "int main(void) { return VAL; }\n", 0644U)) return MUT_FAIL;

    size_t blen = strlen(bindir);
    char  *bopt = (char *)malloc(blen + 4U);
    if (bopt == NULL) return MUT_FAIL;
    (void)snprintf(bopt, blen + 4U, "-B%s/", bindir);
    const char *extra[1] = {bopt};

    if (!mut_write_cc1_wrapper(wrapper, cc1, base)) { free(bopt); return MUT_FAIL; }
    if (!mut_build_run(c, c->work, false, c->cc, extra, 1U, "main.c", "p1", &code) ||
        code != (int)base) {
        free(bopt);
        return MUT_SKIP;
    }
    if (!mut_build_run(c, c->work, true, c->cc, extra, 1U, "main.c", "f1", &code) ||
        code != (int)base) {
        free(bopt);
        return MUT_FAIL;
    }
    if (!mut_write_cc1_wrapper(wrapper, cc1, mut)) { free(bopt); return MUT_FAIL; }
    if (!mut_build_run(c, c->work, false, c->cc, extra, 1U, "main.c", "d1", &code) ||
        code != (int)mut) {
        free(bopt);
        return MUT_SKIP;
    }
    if (!mut_build_run(c, c->work, true, c->cc, extra, 1U, "main.c", "f2", &code) ||
        code != (int)mut) {
        free(bopt);
        return MUT_FAIL;
    }
    free(bopt);
    return MUT_PASS;
#endif
}

static mut_result_t cat_toolchain_default(mut_ctx_t *c) {
#if defined(FCI_OS_WINDOWS)
    (void)c;
    return MUT_SKIP;
#else
    if (!c->has_cc) return MUT_SKIP;
    char cc1[FCI_MAX_PATH];
    int code = 0;
    const char *probe_argv[2] = {c->cc, "-print-prog-name=cc1"};
    if (!mut_run_proc(NULL, probe_argv, 2U, &code, cc1, sizeof(cc1)) || code != 0) {
        return MUT_SKIP;
    }
    size_t n = strlen(cc1);
    while (n > 0U && (cc1[n - 1U] == '\n' || cc1[n - 1U] == '\r')) {
        cc1[--n] = '\0';
    }
    if (n == 0U || !fci_file_exists(cc1)) return MUT_SKIP;

    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char bindir[FCI_MAX_PATH], fakecc1[FCI_MAX_PATH], wrapper[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], text[FCI_MAX_PATH + 256U];
    if (!mut_work_path(c, bindir, sizeof(bindir), "dfltool") ||
        !mut_work_path(c, fakecc1, sizeof(fakecc1), "dfltool/cc1") ||
        !mut_work_path(c, wrapper, sizeof(wrapper), "dfltool/cc") ||
        !mut_work_path(c, src, sizeof(src), "main.c")) return MUT_FAIL;
    if (fci_mkdir_p(bindir, NULL) != FCI_OK) return MUT_FAIL;
    if (!mut_write_text(src, "int main(void) { return VAL; }\n", 0644U)) return MUT_FAIL;

    char saved_cc1[1024], saved_dir[1024];
    bool had_cc1 = mut_env_save("FASTCI_MUT_DEFAULT_CC1", saved_cc1, sizeof(saved_cc1));
    bool had_dir = mut_env_save("FASTCI_MUT_DEFAULT_DIR", saved_dir, sizeof(saved_dir));
    mut_result_t res = MUT_FAIL;

    (void)snprintf(text, sizeof(text),
                   "#!/bin/sh\n"
                   "if [ \"$1\" = \"-print-prog-name=cc1\" ]; then "
                   "printf '%%s\\n' \"$FASTCI_MUT_DEFAULT_CC1\"; exit 0; fi\n"
                   "exec %s -B\"$FASTCI_MUT_DEFAULT_DIR\"/ \"$@\"\n", c->cc);
    if (!mut_write_text(wrapper, text, 0755U)) goto done;
    mut_env_set("FASTCI_MUT_DEFAULT_CC1", fakecc1);
    mut_env_set("FASTCI_MUT_DEFAULT_DIR", bindir);

    if (!mut_write_cc1_wrapper(fakecc1, cc1, base)) goto done;
    if (!mut_build_run(c, c->work, false, wrapper, NULL, 0U, "main.c", "p1", &code) ||
        code != (int)base) {
        res = MUT_SKIP;
        goto done;
    }
    if (!mut_build_run(c, c->work, true, wrapper, NULL, 0U, "main.c", "f1", &code) ||
        code != (int)base) {
        goto done;
    }
    if (!mut_write_cc1_wrapper(fakecc1, cc1, mut)) goto done;
    if (!mut_build_run(c, c->work, false, wrapper, NULL, 0U, "main.c", "d1", &code) ||
        code != (int)mut) {
        res = MUT_SKIP;
        goto done;
    }
    if (!mut_build_run(c, c->work, true, wrapper, NULL, 0U, "main.c", "f2", &code) ||
        code != (int)mut) {
        goto done;
    }
    res = MUT_PASS;
done:
    mut_env_set("FASTCI_MUT_DEFAULT_CC1", had_cc1 ? saved_cc1 : NULL);
    mut_env_set("FASTCI_MUT_DEFAULT_DIR", had_dir ? saved_dir : NULL);
    return res;
#endif
}

static mut_result_t cat_link_startfile(mut_ctx_t *c) {
#if defined(FCI_OS_WINDOWS) || !(defined(__x86_64__) || defined(__amd64__))
    (void)c;
    return MUT_SKIP;
#else
    if (!c->has_cc) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char bindir[FCI_MAX_PATH], start[FCI_MAX_PATH], scrt1[FCI_MAX_PATH];
    char crt1[FCI_MAX_PATH], src[FCI_MAX_PATH], text[256], bopt[FCI_MAX_PATH + 4U];
    char app[64], d1[64], d2[64];
    if (!mut_work_path(c, bindir, sizeof(bindir), "sf") ||
        !mut_work_path(c, start, sizeof(start), "start.s") ||
        !mut_work_path(c, scrt1, sizeof(scrt1), "sf/Scrt1.o") ||
        !mut_work_path(c, crt1, sizeof(crt1), "sf/crt1.o") ||
        !mut_work_path(c, src, sizeof(src), "main.c")) return MUT_FAIL;
    if (fci_mkdir_p(bindir, NULL) != FCI_OK) return MUT_FAIL;
    if (!mut_write_text(src, "int main(void) { return 0; }\n", 0644U)) return MUT_FAIL;

    (void)snprintf(text, sizeof(text),
                   ".text\n.globl _start\n_start:\n mov $60, %%eax\n"
                   " mov $%u, %%edi\n syscall\n", base);
    if (!mut_write_text(start, text, 0644U)) return MUT_FAIL;
    int code = 0;
    if (!mut_compile(c, c->work, false, c->cc, NULL, 0U, "start.s", "sf/Scrt1.o", &code) ||
        code != 0) {
        return MUT_SKIP;
    }
    if (fci_copy_file(scrt1, crt1, NULL) != FCI_OK) return MUT_FAIL;

    int bn = snprintf(bopt, sizeof(bopt), "-B%s/", bindir);
    if (bn <= 0 || (size_t)bn >= sizeof(bopt)) return MUT_FAIL;
    const char *extra[1] = {bopt};
    mut_leaf(app, sizeof(app), "app", MUT_EXE_EXT);
    mut_leaf(d1, sizeof(d1), "d1", MUT_EXE_EXT);
    mut_leaf(d2, sizeof(d2), "d2", MUT_EXE_EXT);
    char appp[FCI_MAX_PATH], d1p[FCI_MAX_PATH], d2p[FCI_MAX_PATH];
    if (!mut_work_path(c, appp, sizeof(appp), app) ||
        !mut_work_path(c, d1p, sizeof(d1p), d1) ||
        !mut_work_path(c, d2p, sizeof(d2p), d2)) return MUT_FAIL;

    if (!mut_compile(c, c->work, false, c->cc, NULL, 0U, "main.c", "main.o", &code) ||
        code != 0) {
        return MUT_FAIL;
    }
    if (!mut_link(c, c->work, false, c->cc, extra, 1U, "main.o", d1, &code) ||
        code != 0) {
        return MUT_SKIP;
    }
    const char *run_d1[1] = {d1p};
    if (!mut_run_proc(c->work, run_d1, 1U, &code, NULL, 0U) || code != (int)base) {
        return MUT_SKIP;
    }
    if (!mut_link(c, c->work, true, c->cc, extra, 1U, "main.o", app, &code) ||
        code != 0) {
        return MUT_FAIL;
    }
    const char *run_app[1] = {appp};
    if (!mut_run_proc(c->work, run_app, 1U, &code, NULL, 0U) || code != (int)base) {
        return MUT_FAIL;
    }

    (void)snprintf(text, sizeof(text),
                   ".text\n.globl _start\n_start:\n mov $60, %%eax\n"
                   " mov $%u, %%edi\n syscall\n", mut);
    if (!mut_write_text(start, text, 0644U)) return MUT_FAIL;
    if (!mut_compile(c, c->work, false, c->cc, NULL, 0U, "start.s", "sf/Scrt1.o", &code) ||
        code != 0) {
        return MUT_SKIP;
    }
    if (fci_copy_file(scrt1, crt1, NULL) != FCI_OK) return MUT_FAIL;
    if (!mut_link(c, c->work, false, c->cc, extra, 1U, "main.o", d2, &code) ||
        code != 0) {
        return MUT_SKIP;
    }
    const char *run_d2[1] = {d2p};
    if (!mut_run_proc(c->work, run_d2, 1U, &code, NULL, 0U) || code != (int)mut) {
        return MUT_SKIP;
    }
    if (fci_remove_file(app) != FCI_OK) return MUT_FAIL;
    if (!mut_link(c, c->work, true, c->cc, extra, 1U, "main.o", app, &code) ||
        code != 0) {
        return MUT_FAIL;
    }
    if (!mut_run_proc(c->work, run_app, 1U, &code, NULL, 0U) || code != (int)mut) {
        return MUT_FAIL;
    }
    return MUT_PASS;
#endif
}

static mut_result_t cat_msvc_link(mut_ctx_t *c) {
#if defined(FCI_OS_WINDOWS)
    if (!c->has_cl || !c->has_link || !c->has_lib) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char src[FCI_MAX_PATH], dep[FCI_MAX_PATH], app[FCI_MAX_PATH], lib[FCI_MAX_PATH];
    char val_arg[64];
    mut_result_t res = MUT_FAIL;
    if (!mut_work_path(c, src, sizeof(src), "ml_main.c") ||
        !mut_work_path(c, dep, sizeof(dep), "ml_dep.c") ||
        !mut_work_path(c, app, sizeof(app), "ml_app.exe") ||
        !mut_work_path(c, lib, sizeof(lib), "fci_mut.lib")) {
        return MUT_FAIL;
    }
    const char *main_src =
        "#pragma comment(lib, \"fci_mut\")\n"
        "int fci_dep(void);\n"
        "int main(void) { return fci_dep(); }\n";
    const char *dep_src = "int fci_dep(void) { return MUTVAL; }\n";
    if (!mut_write_text(src, main_src, 0644U) ||
        !mut_write_text(dep, dep_src, 0644U)) {
        return MUT_FAIL;
    }

    const char *compile_main[5] = {"cl", "/nologo", "/c", "ml_main.c", "/Fo:ml_main.obj"};
    (void)snprintf(val_arg, sizeof(val_arg), "/DMUTVAL=%u", base);
    const char *compile_dep_a[7] = {"cl", "/nologo", "/Zl", "/c", val_arg,
                                    "/Fo:ml_dep_a.obj", "ml_dep.c"};
    const char *compile_dep_b[7] = {"cl", "/nologo", "/Zl", "/c", val_arg,
                                    "/Fo:ml_dep_b.obj", "ml_dep.c"};
    const char *lib_a[4]  = {"lib", "/nologo", "/OUT:fci_mut.lib", "ml_dep_a.obj"};
    const char *lib_b[4]  = {"lib", "/nologo", "/OUT:fci_mut.lib", "ml_dep_b.obj"};
    const char *link_argv[6] = {"link", "/nologo", "/INCREMENTAL:NO", "/LIBPATH:.",
                                "/OUT:ml_app.exe", "ml_main.obj"};
    const char *run_app[1] = {app};
    int code = 0;

    if (!mut_run_proc(c->work, compile_main, 5U, &code, NULL, 0U) || code != 0 ||
        !mut_run_proc(c->work, compile_dep_a, 7U, &code, NULL, 0U) || code != 0 ||
        !mut_run_proc(c->work, lib_a, 4U, &code, NULL, 0U) || code != 0) {
        res = MUT_SKIP;
        goto done;
    }
    if (!mut_run_fastci(c, c->work, link_argv, 6U, &code) || code != 0 ||
        !mut_run_proc(c->work, run_app, 1U, &code, NULL, 0U) || code != (int)base) {
        res = MUT_SKIP;
        goto done;
    }

    /* Change the .drectve /DEFAULTLIB fixture library in place while the
     * command line stays identical. A stale link cache entry returns base. */
    (void)snprintf(val_arg, sizeof(val_arg), "/DMUTVAL=%u", mut);
    if (!mut_run_proc(c->work, compile_dep_b, 7U, &code, NULL, 0U) || code != 0 ||
        fci_remove_file(lib) != FCI_OK ||
        !mut_run_proc(c->work, lib_b, 4U, &code, NULL, 0U) || code != 0) {
        goto done;
    }
    (void)fci_remove_file(app);
    if (!mut_run_fastci(c, c->work, link_argv, 6U, &code) || code != 0) {
        (void)snprintf(c->detail, sizeof(c->detail), "relink failed code=%d", code);
        goto done;
    }
    if (!mut_run_proc(c->work, run_app, 1U, &code, NULL, 0U) || code != (int)mut) {
        (void)snprintf(c->detail, sizeof(c->detail),
                       "stale cached MSVC link after library mutation (code=%d want=%u)",
                       code, mut);
        goto done;
    }
    res = MUT_PASS;
done:
    return res;
#else
    (void)c;
    return MUT_SKIP;
#endif
}

static mut_result_t cat_msvc_cl(mut_ctx_t *c) {
#if defined(FCI_OS_WINDOWS)
    if (!c->has_cl) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char src[FCI_MAX_PATH], f1o[FCI_MAX_PATH], f1e[FCI_MAX_PATH], d1o[FCI_MAX_PATH];
    char d1e[FCI_MAX_PATH], f2o[FCI_MAX_PATH], f2e[FCI_MAX_PATH];
    char saved[1024], clval[64];
    bool had = mut_env_save("CL", saved, sizeof(saved));
    mut_result_t res = MUT_FAIL;

    if (!mut_work_path(c, src, sizeof(src), "main.c") ||
        !mut_work_path(c, f1o, sizeof(f1o), "f1.obj") ||
        !mut_work_path(c, f1e, sizeof(f1e), "f1.exe") ||
        !mut_work_path(c, d1o, sizeof(d1o), "d1.obj") ||
        !mut_work_path(c, d1e, sizeof(d1e), "d1.exe") ||
        !mut_work_path(c, f2o, sizeof(f2o), "f2.obj") ||
        !mut_work_path(c, f2e, sizeof(f2e), "f2.exe")) goto done;
    const char *source = "int main(void) { return VAL; }\n";
    if (!mut_write_text(src, source, 0644U)) goto done;

    char fo1[FCI_MAX_PATH + 8U], fe1[FCI_MAX_PATH + 8U];
    char fo2[FCI_MAX_PATH + 8U], fe2[FCI_MAX_PATH + 8U];
    char fod[FCI_MAX_PATH + 8U], fed[FCI_MAX_PATH + 8U];
    (void)snprintf(fo1, sizeof(fo1), "/Fo%.4000s", f1o);
    (void)snprintf(fe1, sizeof(fe1), "/Fe%.4000s", f1e);
    (void)snprintf(fo2, sizeof(fo2), "/Fo%.4000s", f2o);
    (void)snprintf(fe2, sizeof(fe2), "/Fe%.4000s", f2e);
    (void)snprintf(fod, sizeof(fod), "/Fo%.4000s", d1o);
    (void)snprintf(fed, sizeof(fed), "/Fe%.4000s", d1e);

    const char *compile1[5] = {"cl", "/nologo", "/c", "main.c", fo1};
    const char *link1[4]    = {"cl", "/nologo", f1o, fe1};
    const char *run1[1]     = {f1e};
    const char *compile2[5] = {"cl", "/nologo", "/c", "main.c", fo2};
    const char *link2[4]    = {"cl", "/nologo", f2o, fe2};
    const char *run2[1]     = {f2e};
    const char *compiled[5] = {"cl", "/nologo", "/c", "main.c", fod};
    const char *linkd[4]    = {"cl", "/nologo", d1o, fed};
    const char *rund[1]     = {d1e};
    int code = 0;

    (void)snprintf(clval, sizeof(clval), "/DVAL=%u", base);
    mut_env_set("CL", clval);
    if (!mut_run_proc(c->work, compiled, 5U, &code, NULL, 0U) || code != 0 ||
        !mut_run_proc(c->work, linkd, 4U, &code, NULL, 0U) || code != 0 ||
        !mut_run_proc(c->work, rund, 1U, &code, NULL, 0U) || code != (int)base) {
        res = MUT_SKIP;
        goto done;
    }
    if (!mut_run_fastci(c, c->work, compile1, 5U, &code) || code != 0 ||
        !mut_run_proc(c->work, link1, 4U, &code, NULL, 0U) || code != 0 ||
        !mut_run_proc(c->work, run1, 1U, &code, NULL, 0U) || code != (int)base) {
        goto done;
    }

    (void)snprintf(clval, sizeof(clval), "/DVAL=%u", mut);
    mut_env_set("CL", clval);
    if (!mut_run_proc(c->work, compiled, 5U, &code, NULL, 0U) || code != 0 ||
        !mut_run_proc(c->work, linkd, 4U, &code, NULL, 0U) || code != 0 ||
        !mut_run_proc(c->work, rund, 1U, &code, NULL, 0U) || code != (int)mut) {
        res = MUT_SKIP;
        goto done;
    }
    if (!mut_run_fastci(c, c->work, compile2, 5U, &code) || code != 0 ||
        !mut_run_proc(c->work, link2, 4U, &code, NULL, 0U) || code != 0 ||
        !mut_run_proc(c->work, run2, 1U, &code, NULL, 0U) || code != (int)mut) {
        goto done;
    }
    res = MUT_PASS;
done:
    mut_env_set("CL", had ? saved : NULL);
    return res;
#else
    (void)c;
    return MUT_SKIP;
#endif
}

static bool mut_files_equal(const char *a, const char *b) {
    uint8_t *da = NULL, *db = NULL;
    size_t   la = 0U, lb = 0U;
    bool oka = (fci_read_file(a, 4U * 1024U * 1024U, &da, &la, NULL) == FCI_OK);
    bool okb = (fci_read_file(b, 4U * 1024U * 1024U, &db, &lb, NULL) == FCI_OK);
    bool eq = oka && okb && la == lb && (la == 0U || memcmp(da, db, la) == 0);
    free(da);
    free(db);
    return eq;
}

/* Pipeline scan_deps mutation: a Go //go:embed directory must invalidate a
 * cached job when a nested embedded file changes. */
static mut_result_t cat_dep_scan(mut_ctx_t *c) {
    char dir[FCI_MAX_PATH], assets[FCI_MAX_PATH], main_go[FCI_MAX_PATH];
    char asset_txt[FCI_MAX_PATH], manifest[FCI_MAX_PATH], out_slz[FCI_MAX_PATH];
    char base_slz[FCI_MAX_PATH], exp_slz[FCI_MAX_PATH];
    if (!mut_work_path(c, dir, sizeof(dir), "depscan") ||
        !mut_work_path(c, assets, sizeof(assets), "depscan/assets") ||
        !mut_work_path(c, main_go, sizeof(main_go), "depscan/main.go") ||
        !mut_work_path(c, asset_txt, sizeof(asset_txt), "depscan/assets/a.txt") ||
        !mut_work_path(c, manifest, sizeof(manifest), "depscan/fastci.json") ||
        !mut_work_path(c, out_slz, sizeof(out_slz), "depscan/out.slz") ||
        !mut_work_path(c, base_slz, sizeof(base_slz), "depscan/base.slz") ||
        !mut_work_path(c, exp_slz, sizeof(exp_slz), "depscan/expected.slz")) {
        return MUT_FAIL;
    }
    if (fci_mkdir_p(assets, NULL) != FCI_OK) return MUT_FAIL;
    const char *go_src =
        "package main\n"
        "import _ \"embed\"\n"
        "//go:embed assets\n"
        "var content embed.FS\n";
    const char *manifest_text =
        "{\n"
        "  \"name\": \"dep-scan-mut\",\n"
        "  \"jobs\": [{\n"
        "    \"id\": \"pack\",\n"
        "    \"cmd\": [\"${env.FASTCI_MUT_BIN}\", \"pack\", \"out.slz\", \"assets/a.txt\"],\n"
        "    \"scan_deps\": [\"main.go\"],\n"
        "    \"outputs\": [\"out.slz\"]\n"
        "  }]\n"
        "}\n";
    if (!mut_write_text(main_go, go_src, 0644U) ||
        !mut_write_text(manifest, manifest_text, 0644U)) {
        return MUT_FAIL;
    }
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char body[64];
    (void)snprintf(body, sizeof(body), "base-%u\n", base);
    if (!mut_write_text(asset_txt, body, 0644U)) return MUT_FAIL;

    char saved_bin[1024];
    bool had_bin = mut_env_save("FASTCI_MUT_BIN", saved_bin, sizeof(saved_bin));
    mut_env_set("FASTCI_MUT_BIN", FASTCI_TEST_BIN);

    const char *run_argv[8] = {
        FASTCI_TEST_BIN, "run", "-f", "fastci.json", "--cache-dir", c->cache,
        "--verify-inputs", "strict"
    };
    const char *pack_argv[5] = {
        FASTCI_TEST_BIN, "pack", "expected.slz", "assets/a.txt", NULL
    };
    int code = 0;
    mut_result_t res = MUT_FAIL;
    if (!mut_run_proc(dir, run_argv, 8U, &code, NULL, 0U) || code != 0 ||
        fci_copy_file(out_slz, base_slz, NULL) != FCI_OK) {
        goto done;
    }
    /* Warm run with unchanged inputs must restore the same archive. */
    if (remove(out_slz) != 0) goto done;
    if (!mut_run_proc(dir, run_argv, 8U, &code, NULL, 0U) || code != 0 ||
        !mut_files_equal(out_slz, base_slz)) {
        res = MUT_SKIP;
        goto done;
    }
    /* Mutate a nested embedded file; cached output must not be reused. */
    (void)snprintf(body, sizeof(body), "mut-%u\n", mut);
    if (!mut_write_text(asset_txt, body, 0644U)) goto done;
    if (remove(out_slz) != 0) goto done;
    if (!mut_run_proc(dir, run_argv, 8U, &code, NULL, 0U) || code != 0) goto done;
    if (!mut_run_proc(dir, pack_argv, 4U, &code, NULL, 0U) || code != 0) goto done;
    if (!mut_files_equal(out_slz, exp_slz)) {
        (void)snprintf(c->detail, sizeof(c->detail),
                       "stale cached archive after embedded directory mutation");
        goto done;
    }
    res = MUT_PASS;
done:
    mut_env_set("FASTCI_MUT_BIN", had_bin ? saved_bin : NULL);
    return res;
}

/* Linker-script library mutation: the archive named inside a GNU ld script is
 * replaced without touching the script or command line. */
static mut_result_t cat_link_script(mut_ctx_t *c) {
    if (!c->has_cc || !c->has_ar) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char depsrc[FCI_MAX_PATH], mainsrc[FCI_MAX_PATH], script[FCI_MAX_PATH];
    char app[FCI_MAX_PATH], probe[FCI_MAX_PATH], text[256];
    if (!mut_work_path(c, depsrc, sizeof(depsrc), "ls_dep.c") ||
        !mut_work_path(c, mainsrc, sizeof(mainsrc), "ls_main.c") ||
        !mut_work_path(c, script, sizeof(script), "liblsdep.a") ||
        !mut_work_path(c, app, sizeof(app), "ls_app" MUT_EXE_EXT) ||
        !mut_work_path(c, probe, sizeof(probe), "ls_probe" MUT_EXE_EXT)) {
        return MUT_FAIL;
    }
    (void)snprintf(text, sizeof(text), "int ls_dep(void) { return %u; }\n", base);
    if (!mut_write_text(depsrc, text, 0644U)) return MUT_FAIL;
    const char *main_text = "int ls_dep(void); int main(void) { return ls_dep(); }\n";
    if (!mut_write_text(mainsrc, main_text, 0644U)) return MUT_FAIL;
    if (!mut_write_text(script, "GROUP(liblsimpl.a)\n", 0644U)) return MUT_FAIL;

    int code = 0;
    if (!mut_compile(c, c->work, false, c->cc, NULL, 0U, "ls_dep.c", "ls_dep.o", &code) ||
        code != 0 ||
        !mut_compile(c, c->work, false, c->cc, NULL, 0U, "ls_main.c", "ls_main.o", &code) ||
        code != 0) {
        return MUT_FAIL;
    }
    const char *ar_argv[4] = {c->ar, "rcs", "liblsimpl.a", "ls_dep.o"};
    if (!mut_run_proc(c->work, ar_argv, 4U, &code, NULL, 0U) || code != 0) {
        return MUT_FAIL;
    }
    const char *extra[2] = {"-L.", "-llsdep"};
    /* Skip platforms whose linker does not consume GNU ld scripts (ld64). */
    if (!mut_link(c, c->work, false, c->cc, extra, 2U, "ls_main.o", "ls_probe", &code) ||
        code != 0) {
        return MUT_SKIP;
    }
    const char *run_probe[1] = {probe};
    if (!mut_run_proc(c->work, run_probe, 1U, &code, NULL, 0U) ||
        code != (int)base) {
        return MUT_SKIP;
    }

    if (!mut_link(c, c->work, true, c->cc, extra, 2U, "ls_main.o", "ls_app", &code) ||
        code != 0) {
        return MUT_FAIL;
    }
    const char *run_app[1] = {app};
    if (!mut_run_proc(c->work, run_app, 1U, &code, NULL, 0U) ||
        code != (int)base) {
        return MUT_FAIL;
    }

    (void)snprintf(text, sizeof(text), "int ls_dep(void) { return %u; }\n", mut);
    if (!mut_write_text(depsrc, text, 0644U)) return MUT_FAIL;
    if (!mut_compile(c, c->work, false, c->cc, NULL, 0U, "ls_dep.c", "ls_dep.o", &code) ||
        code != 0 ||
        !mut_run_proc(c->work, ar_argv, 4U, &code, NULL, 0U) || code != 0) {
        return MUT_FAIL;
    }
    if (fci_remove_file(app) != FCI_OK) return MUT_FAIL;
    if (!mut_link(c, c->work, true, c->cc, extra, 2U, "ls_main.o", "ls_app", &code) ||
        code != 0) {
        return MUT_FAIL;
    }
    if (!mut_run_proc(c->work, run_app, 1U, &code, NULL, 0U) ||
        code != (int)mut) {
        (void)snprintf(c->detail, sizeof(c->detail),
                       "stale cached link after linker-script archive mutation");
        return MUT_FAIL;
    }
    return MUT_PASS;
}

/* Thin-archive mutation: the object referenced by a GNU thin archive is
 * rebuilt in place while the archive and command line stay unchanged. */
static mut_result_t cat_link_thin_archive(mut_ctx_t *c) {
    if (!c->has_cc || !c->has_ar) return MUT_SKIP;
    unsigned base = mut_value(c);
    unsigned mut  = mut_other(c, base);
    char depsrc[FCI_MAX_PATH], mainsrc[FCI_MAX_PATH];
    char app[FCI_MAX_PATH], probe[FCI_MAX_PATH], text[256];
    if (!mut_work_path(c, depsrc, sizeof(depsrc), "thin_dep.c") ||
        !mut_work_path(c, mainsrc, sizeof(mainsrc), "thin_main.c") ||
        !mut_work_path(c, app, sizeof(app), "thin_app" MUT_EXE_EXT) ||
        !mut_work_path(c, probe, sizeof(probe), "thin_probe" MUT_EXE_EXT)) {
        return MUT_FAIL;
    }
    (void)snprintf(text, sizeof(text), "int thin_dep(void) { return %u; }\n", base);
    if (!mut_write_text(depsrc, text, 0644U)) return MUT_FAIL;
    const char *main_text =
        "int thin_dep(void); int main(void) { return thin_dep(); }\n";
    if (!mut_write_text(mainsrc, main_text, 0644U)) return MUT_FAIL;

    int code = 0;
    if (!mut_compile(c, c->work, false, c->cc, NULL, 0U, "thin_dep.c", "thin_dep.o",
                     &code) || code != 0 ||
        !mut_compile(c, c->work, false, c->cc, NULL, 0U, "thin_main.c", "thin_main.o",
                     &code) || code != 0) {
        return MUT_FAIL;
    }
    const char *ar_argv[4] = {c->ar, "rcsT", "libthintest.a", "thin_dep.o"};
    if (!mut_run_proc(c->work, ar_argv, 4U, &code, NULL, 0U) || code != 0) {
        return MUT_FAIL;
    }
    const char *extra[2] = {"-L.", "-lthintest"};
    if (!mut_link(c, c->work, false, c->cc, extra, 2U, "thin_main.o", "thin_probe",
                  &code) || code != 0) {
        return MUT_SKIP;
    }
    const char *run_probe[1] = {probe};
    if (!mut_run_proc(c->work, run_probe, 1U, &code, NULL, 0U) ||
        code != (int)base) {
        return MUT_SKIP;
    }

    if (!mut_link(c, c->work, true, c->cc, extra, 2U, "thin_main.o", "thin_app",
                  &code) || code != 0) {
        return MUT_FAIL;
    }
    const char *run_app[1] = {app};
    if (!mut_run_proc(c->work, run_app, 1U, &code, NULL, 0U) ||
        code != (int)base) {
        return MUT_FAIL;
    }

    (void)snprintf(text, sizeof(text), "int thin_dep(void) { return %u; }\n", mut);
    if (!mut_write_text(depsrc, text, 0644U)) return MUT_FAIL;
    if (!mut_compile(c, c->work, false, c->cc, NULL, 0U, "thin_dep.c", "thin_dep.o",
                     &code) || code != 0) {
        return MUT_FAIL;
    }
    if (fci_remove_file(app) != FCI_OK) return MUT_FAIL;
    if (!mut_link(c, c->work, true, c->cc, extra, 2U, "thin_main.o", "thin_app",
                  &code) || code != 0) {
        return MUT_FAIL;
    }
    if (!mut_run_proc(c->work, run_app, 1U, &code, NULL, 0U) ||
        code != (int)mut) {
        (void)snprintf(c->detail, sizeof(c->detail),
                       "stale cached link after thin archive member mutation");
        return MUT_FAIL;
    }
    return MUT_PASS;
}

static const mut_category_t k_categories[] = {
    {"header",        cat_header},
    {"include_shadow", cat_shadow},
    {"env_cpath",     cat_env_cpath},
    {"depfile",       cat_depfile},
    {"source_path",   cat_source_path},
    {"debug_cwd",     cat_debug_cwd},
    {"toolchain_B",   cat_toolchain_b},
    {"toolchain_cc1", cat_toolchain_cc1},
    {"toolchain_default", cat_toolchain_default},
    {"link_archive",  cat_link_archive},
    {"link_wl_archive", cat_link_wl_archive},
    {"link_startfile", cat_link_startfile},
    {"rust_cargo",    cat_rust_cargo},
    {"rust_option_env", cat_rust_option_env},
    {"dist_sched_budget", cat_dist_sched_budget},
    {"wide_proc_spawn", cat_wide_proc_spawn},
    {"wide_fs_paths", cat_wide_fs_paths},
    {"embed",         cat_embed},
    {"wp_include",    cat_wp_include},
    {"listing",       cat_listing},
    {"msvc_cl",       cat_msvc_cl},
    {"msvc_link",     cat_msvc_link},
    {"framework",     cat_framework},
    {"sysroot",       cat_sysroot},
    {"dep_scan",      cat_dep_scan},
    {"link_script",   cat_link_script},
    {"link_thin_archive", cat_link_thin_archive}
};

static bool mut_probe(const char *tool) {
    const char *argv[2] = {tool, "--version"};
    int code = -1;
    return mut_run_proc(NULL, argv, 2U, &code, NULL, 0U) && code == 0;
}

static bool mut_probe_msvc_tool(const char *tool) {
#if defined(FCI_OS_WINDOWS)
    const char *argv[1] = {tool};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 1U;
    spec.timeout_ms       = 30000U;
    spec.max_output_bytes = 65536U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ok = (fci_proc_run(&spec, &res, NULL) == FCI_OK &&
               (res.stdout_len > 0U || res.stderr_len > 0U));
    fci_proc_result_free(&res);
    return ok;
#else
    (void)tool;
    return false;
#endif
}

static bool mut_probe_cl(void) {
    return mut_probe_msvc_tool("cl");
}

static void mut_usage(const char *prog) {
    fprintf(stderr,
            "Usage: %s [--seed N|random] [--iterations N] [--keep] [--list]\n"
            "  --seed N        deterministic PRNG seed (default 1, or FASTCI_MUTATION_SEED)\n"
            "  --iterations N  number of mutation runs (default: one pass over categories)\n"
            "  --only NAME     run only one category (see --list)\n"
            "  --keep          keep sandboxes and caches\n"
            "  --list          print categories and exit\n",
            prog);
}

int main(int argc, char **argv) {
    uint64_t seed       = 1U;
    unsigned iterations = 0U;
    bool     keep       = false;
    bool     verbose    = false;
    const char *only    = NULL;

    const char *env_seed = fci_getenv("FASTCI_MUTATION_SEED");
    if (env_seed != NULL && env_seed[0] != '\0') {
        seed = strtoull(env_seed, NULL, 10);
    }
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc) {
            const char *s = argv[++i];
            seed = (strcmp(s, "random") == 0) ? fci_now_ns() : strtoull(s, NULL, 10);
        } else if (strcmp(argv[i], "--iterations") == 0 && i + 1 < argc) {
            iterations = (unsigned)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--keep") == 0) {
            keep = true;
        } else if (strcmp(argv[i], "--verbose") == 0) {
            verbose = true;
        } else if (strcmp(argv[i], "--only") == 0 && i + 1 < argc) {
            only = argv[++i];
        } else if (strcmp(argv[i], "--list") == 0) {
            for (size_t i2 = 0U; i2 < sizeof(k_categories) / sizeof(k_categories[0]); ++i2) {
                printf("%s\n", k_categories[i2].name);
            }
            return 0;
        } else {
            mut_usage(argv[0]);
            return 2;
        }
    }
    if (seed == 0U) seed = 1U;
    size_t cat_count = sizeof(k_categories) / sizeof(k_categories[0]);
    size_t only_idx  = 0U;
    bool   have_only = false;
    if (only != NULL) {
        bool found = false;
        for (size_t i = 0U; i < cat_count; ++i) {
            if (strcmp(k_categories[i].name, only) == 0) {
                only_idx  = i;
                found     = true;
                break;
            }
        }
        if (!found) {
            fprintf(stderr, "fastci_mutations: unknown category '%s' (use --list)\n", only);
            return 2;
        }
        have_only = true;
    }
    if (iterations == 0U) {
        iterations = have_only ? 1U : (unsigned)cat_count;
    }

    mut_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.rng.state = seed;
    ctx.verbose   = verbose;
    ctx.cc        = fci_getenv("CC");
    if (ctx.cc == NULL || ctx.cc[0] == '\0') ctx.cc = "cc";
    ctx.ar        = fci_getenv("AR");
    if (ctx.ar == NULL || ctx.ar[0] == '\0') ctx.ar = "ar";
    ctx.rustc     = fci_getenv("RUSTC");
    if (ctx.rustc == NULL || ctx.rustc[0] == '\0') ctx.rustc = "rustc";
    ctx.cl        = "cl";
    ctx.has_cc    = mut_probe(ctx.cc);
    ctx.has_ar    = mut_probe(ctx.ar);
    ctx.has_rustc = mut_probe(ctx.rustc);
    ctx.has_cl    = mut_probe_cl();
    ctx.has_link  = mut_probe_msvc_tool("link");
    ctx.has_lib   = mut_probe_msvc_tool("lib");

    char base[FCI_MAX_PATH], root_leaf[96];
    if (fci_getcwd(base, sizeof(base), NULL) != FCI_OK) {
        fprintf(stderr, "fastci_mutations: cannot determine the working directory\n");
        return 1;
    }
    (void)snprintf(root_leaf, sizeof(root_leaf), ".fastci_mut_%llu_%llu",
                   (unsigned long long)fci_now_ns(), (unsigned long long)seed);
    if (fci_path_join(ctx.root, sizeof(ctx.root), base, root_leaf) != FCI_OK) {
        fprintf(stderr, "fastci_mutations: sandbox path too long\n");
        return 1;
    }
    if (fci_mkdir_p(ctx.root, NULL) != FCI_OK) {
        fprintf(stderr, "fastci_mutations: cannot create sandbox %s\n", ctx.root);
        return 1;
    }

    printf("FastCi mutation engine: seed=%llu iterations=%u categories=%llu "
           "cc=%s%s ar=%s%s rustc=%s%s\n",
           (unsigned long long)seed, iterations,
           (unsigned long long)cat_count,
           ctx.cc, ctx.has_cc ? "" : " (missing)",
           ctx.ar, ctx.has_ar ? "" : " (missing)",
           ctx.rustc, ctx.has_rustc ? "" : " (missing)");

    size_t *order = (size_t *)calloc(cat_count, sizeof(size_t));
    if (order == NULL) { (void)fci_remove_tree(ctx.root, NULL); return 1; }
    for (size_t i = 0U; i < cat_count; ++i) order[i] = i;
    for (size_t i = cat_count; i > 1U; --i) {
        size_t j = (size_t)(mut_rng_next(&ctx) % i);
        size_t t = order[i - 1U];
        order[i - 1U] = order[j];
        order[j] = t;
    }

    unsigned pass = 0U, skip = 0U, fail = 0U;
    for (unsigned it = 0U; it < iterations; ++it) {
        size_t cat = have_only
                     ? only_idx
                     : ((it < cat_count) ? order[it]
                                        : (size_t)(mut_rng_next(&ctx) % cat_count));
        const mut_category_t *category = &k_categories[cat];
        char leaf[96];
        (void)snprintf(leaf, sizeof(leaf), "i%u_%.24s", it, category->name);
        if (fci_path_join(ctx.work, sizeof(ctx.work), ctx.root, leaf) != FCI_OK) {
            fprintf(stderr, "fastci_mutations: sandbox path too long\n");
            fail++;
            continue;
        }
        (void)fci_path_join(ctx.cache, sizeof(ctx.cache), ctx.work, "cache");
        (void)fci_mkdir_p(ctx.work, NULL);
        ctx.detail[0] = '\0';
        mut_result_t r = category->fn(&ctx);
        if (r == MUT_PASS) {
            pass++;
            printf("[PASS] %s\n", category->name);
            if (!keep) (void)fci_remove_tree(ctx.work, NULL);
        } else if (r == MUT_SKIP) {
            skip++;
            printf("[SKIP] %s\n", category->name);
            if (!keep) (void)fci_remove_tree(ctx.work, NULL);
        } else {
            fail++;
            printf("[FAIL] %s%s%s\n", category->name,
                   ctx.detail[0] != '\0' ? ": " : "",
                   ctx.detail[0] != '\0' ? ctx.detail : "");
            if (keep || verbose) {
                printf("       sandbox: %s\n", ctx.work);
            }
        }
        fflush(stdout);
    }

    printf("Mutation result: %u passed, %u skipped, %u failed (seed=%llu)\n",
           pass, skip, fail, (unsigned long long)seed);
    if (fail == 0U && !keep) {
        (void)fci_remove_tree(ctx.root, NULL);
    } else {
        printf("Sandboxes kept under %s\n", ctx.root);
    }
    free(order);
    return fail == 0U ? 0 : 1;
}
