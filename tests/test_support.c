/* FastCi - Shared test harness, helpers and fixtures.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "test_support.h"

int g_passed = 0;
int g_failed = 0;
const char *g_test_filter = NULL;

char g_test_self[FCI_MAX_PATH];
bool test_buf_append(char *buf, size_t cap, size_t *pos, const char *s) {
    size_t len = strlen(s);
    if (len >= cap - *pos) {
        return false;
    }
    memcpy(buf + *pos, s, len);
    *pos += len;
    buf[*pos] = '\0';
    return true;
}
/* Builds a manifest whose matrix has a large string value plus tag_count small
 * values, and a cmd referencing ${matrix.big} ref_count times either inside one
 * argument or across separate arguments. */
char *build_expansion_manifest(size_t big_len, size_t tag_count,
                                      size_t ref_count, bool same_arg,
                                      size_t *out_len) {
    size_t cap = big_len + 65536U;
    char *buf = (char *)malloc(cap);
    if (buf == NULL) {
        return NULL;
    }
    size_t pos = 0U;
    buf[0] = '\0';
    bool ok = test_buf_append(
        buf, cap, &pos,
        "{\"jobs\":[{\"id\":\"m-${matrix.tag}\",\"matrix\":{\"big\":[\"");
    if (ok) {
        if (pos + big_len >= cap) {
            ok = false;
        } else {
            memset(buf + pos, 'A', big_len);
            pos += big_len;
            buf[pos] = '\0';
        }
    }
    ok = ok && test_buf_append(buf, cap, &pos, "\"],\"tag\":[");
    for (size_t i = 0U; ok && i < tag_count; ++i) {
        char tag[32];
        (void)snprintf(tag, sizeof(tag), "%s\"t%zu\"", i ? "," : "", i);
        ok = test_buf_append(buf, cap, &pos, tag);
    }
    ok = ok && test_buf_append(buf, cap, &pos, "]},\"cmd\":[");
    if (same_arg) {
        ok = ok && test_buf_append(buf, cap, &pos, "\"");
        for (size_t i = 0U; ok && i < ref_count; ++i) {
            ok = test_buf_append(buf, cap, &pos, "${matrix.big}");
        }
        ok = ok && test_buf_append(buf, cap, &pos, "\"");
    } else {
        for (size_t i = 0U; ok && i < ref_count; ++i) {
            ok = ok && test_buf_append(buf, cap, &pos,
                                       i ? ",\"${matrix.big}\"" : "\"${matrix.big}\"");
        }
    }
    ok = ok && test_buf_append(buf, cap, &pos, "]}]}");
    if (!ok) {
        free(buf);
        return NULL;
    }
    if (out_len != NULL) {
        *out_len = pos;
    }
    return buf;
}
char *test_dup_text(const char *data, size_t len) {
    char *out = (char *)malloc(len + 1U);
    if (out == NULL) {
        return NULL;
    }
    if (len > 0U) {
        memcpy(out, data, len);
    }
    out[len] = '\0';
    return out;
}
char *test_replace_text(const char *src, const char *needle, const char *repl,
                               size_t *out_len) {
    const char *hit = strstr(src, needle);
    if (hit == NULL) {
        return NULL;
    }
    size_t slen = strlen(src);
    size_t nlen = strlen(needle);
    size_t rlen = strlen(repl);
    size_t plen = (size_t)(hit - src);
    size_t total = slen - nlen + rlen;
    char  *out = (char *)malloc(total + 1U);
    if (out == NULL) {
        return NULL;
    }
    memcpy(out, src, plen);
    memcpy(out + plen, repl, rlen);
    memcpy(out + plen + rlen, hit + nlen, slen - plen - nlen + 1U);
    if (out_len != NULL) {
        *out_len = total;
    }
    return out;
}
bool test_cas_meta_rejected(const fci_cas_t *cas, const fci_digest_t *key,
                                   const char *meta_path, const char *ws,
                                   const char *out_path,
                                   const char *json, size_t json_len) {
    fci_err_t err;
    fci_err_clear(&err);
    if (fci_write_file_atomic(meta_path, json, json_len, 0644U, &err) != FCI_OK) {
        return false;
    }
    if (out_path != NULL) {
        (void)fci_remove_file(out_path);
    }
    fci_cas_restore_t rest;
    memset(&rest, 0, sizeof(rest));
    bool ok = fci_cas_get(cas, key, ws, &rest, &err) == FCI_OK && !rest.hit &&
              (out_path == NULL || !fci_file_exists(out_path)) &&
              rest.stdout_buf == NULL && rest.stderr_buf == NULL &&
              rest.unpacked_files == 0U;
    fci_cas_restore_free(&rest);
    return ok;
}
void cas_same_key_worker(void *arg) {
    cas_same_key_worker_t *w = (cas_same_key_worker_t *)arg;
    fci_err_t err;
    fci_err_clear(&err);
    uint64_t bytes = 0;
    const char *outs[1] = {w->out_rel};
    w->ok = fci_cas_put(w->cas, w->key, "same-key", w->ws, outs, 1U, 0, 1ULL,
                        "", 0U, "", 0U, &bytes, &err) == FCI_OK;
    if (!w->ok) {
        fprintf(stderr, "concurrent cas_put failed: %s\n", err.msg);
    }
}
#if (!defined(FCI_OS_WINDOWS) && defined(FASTCI_TEST_BIN))
bool parity_exec(const char *cache_dir, const char *const *argv, size_t argc, parity_run_t *r) {
    fci_env_kv_t env[2] = {{"FASTCI_CACHE_DIR", cache_dir}, {"LC_ALL", "C"}};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv      = argv;
    spec.argc      = argc;
    spec.env       = env;
    spec.env_count = 2U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    memset(r, 0, sizeof(*r));
    if (fci_proc_run(&spec, &res, NULL) != FCI_OK) {
        fci_proc_result_free(&res);
        return false;
    }
    r->exit_code = res.exit_code;
    r->out       = res.stdout_buf;
    r->out_len   = res.stdout_len;
    r->errb      = res.stderr_buf;
    r->err_len   = res.stderr_len;
    res.stdout_buf = NULL;
    res.stderr_buf = NULL;
    fci_proc_result_free(&res);
    return true;
}
#endif

#if (!defined(FCI_OS_WINDOWS) && defined(FASTCI_TEST_BIN))
void parity_free(parity_run_t *r) {
    free(r->out);
    free(r->errb);
    memset(r, 0, sizeof(*r));
}
#endif

#if (!defined(FCI_OS_WINDOWS) && defined(FASTCI_TEST_BIN))
bool same_bytes(const char *a, size_t al, const char *b, size_t bl) {
    return al == bl && (al == 0U || memcmp(a, b, al) == 0);
}
#endif

#if (!defined(FCI_OS_WINDOWS) && defined(FASTCI_TEST_BIN))
bool same_file(const char *a, const char *b) {
    uint8_t *da = NULL, *db = NULL;
    size_t   la = 0U, lb = 0U;
    bool     ok = fci_read_file(a, 64U << 20, &da, &la, NULL) == FCI_OK &&
                  fci_read_file(b, 64U << 20, &db, &lb, NULL) == FCI_OK &&
                  la == lb && (la == 0U || memcmp(da, db, la) == 0);
    free(da);
    free(db);
    return ok;
}
#endif

/* ---- 8b. Link cache (`CMAKE_<LANG>_LINKER_LAUNCHER`) end-to-end (POSIX) ---- */
bool link_test_run(const char *const *argv, size_t argc) {
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv = argv;
    spec.argc = argc;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_status_t st = fci_proc_run(&spec, &res, NULL);
    bool ok = (st == FCI_OK && res.exit_code == 0);
    fci_proc_result_free(&res);
    return ok;
}
#if (!defined(FCI_OS_WINDOWS))
bool link_test_exit(const char *const *argv, size_t argc, int *code) {
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv = argv;
    spec.argc = argc;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_status_t st = fci_proc_run(&spec, &res, NULL);
    bool ok = (st == FCI_OK && !res.timed_out);
    if (ok && code != NULL) {
        *code = res.exit_code;
    }
    fci_proc_result_free(&res);
    return ok;
}
#endif

#if (defined(FCI_OS_WINDOWS))
bool test_win_proc_at(const char *cwd, const char *const *argv, size_t argc,
                             int *exit_code) {
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv       = argv;
    spec.argc       = argc;
    spec.cwd        = cwd;
    spec.timeout_ms = 120000U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ok = fci_proc_run(&spec, &res, NULL) == FCI_OK && !res.timed_out;
    if (ok && exit_code != NULL) {
        *exit_code = res.exit_code;
    }
    fci_proc_result_free(&res);
    return ok;
}
#endif

#if (defined(FCI_OS_WINDOWS))
bool test_win_proc(const char *const *argv, size_t argc, int *exit_code) {
    return test_win_proc_at(NULL, argv, argc, exit_code);
}
#endif

void atomic_writer_worker(void *arg) {
    atomic_writer_arg_t *a = (atomic_writer_arg_t *)arg;
    const char *argv[4] = {a->self, "--atomic-writer", a->path, a->text};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv       = argv;
    spec.argc       = 4U;
    spec.timeout_ms = 60000U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    a->ok = fci_proc_run(&spec, &res, NULL) == FCI_OK && res.exit_code == 0;
    fci_proc_result_free(&res);
}
bool cache_stress_run(const char *fastci, const char *cache_dir,
                             const char *cwd, const char *const *extra, size_t extra_n,
                             unsigned id, unsigned phase, fci_err_t *err) {
    const char *argv[12];
    size_t n = 0U;
    argv[n++] = fastci;
    argv[n++] = "run";
    argv[n++] = "--cache-dir";
    argv[n++] = cache_dir;
    for (size_t i = 0U; i < extra_n && n + 1U < sizeof(argv) / sizeof(argv[0]); ++i) {
        argv[n++] = extra[i];
    }
    argv[n] = NULL;
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = n;
    spec.cwd              = cwd;
    spec.timeout_ms       = 120000U;
    spec.max_output_bytes = 1024U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ok = fci_proc_run(&spec, &res, err) == FCI_OK && !res.timed_out &&
              res.exit_code == 0;
    if (!ok && res.stderr_buf != NULL && res.stderr_len > 0U) {
        fprintf(stderr, "cache stress child w%u ph%u stderr: %.*s\n", id, phase,
                (int)res.stderr_len, res.stderr_buf);
    }
    fci_proc_result_free(&res);
    return ok;
}
bool cache_stress_verify(const char *path, const uint8_t *expect, size_t expect_len,
                                fci_err_t *err) {
    uint8_t *data = NULL;
    size_t   len  = 0U;
    if (fci_read_file(path, expect_len + 1U, &data, &len, err) != FCI_OK) {
        free(data);
        return false;
    }
    bool ok = (len == expect_len && data != NULL && memcmp(data, expect, len) == 0);
    free(data);
    return ok;
}
void cache_stress_worker(void *arg) {
    cache_stress_worker_t *w = (cache_stress_worker_t *)arg;
    fci_err_t err;
    fci_err_clear(&err);
    const char *manifest[1] = {"fastci.json"};

    if (!cache_stress_run(w->fastci, w->cache_dir, w->workspace, manifest, 1U, w->id, 1U, &err)) {
        return;
    }
    uint8_t *input = NULL;
    size_t   ilen  = 0U;
    if (fci_read_file(w->input, 8192U, &input, &ilen, &err) != FCI_OK || input == NULL) {
        free(input);
        return;
    }
    if (!cache_stress_verify(w->output, input, ilen, &err)) {
        free(input);
        return;
    }

    fci_stat_t ist;
    if (fci_stat(w->input, &ist) != FCI_OK) {
        free(input);
        return;
    }
    uint8_t mut_byte = (uint8_t)(0x40U + w->id);
    if (input[0] == mut_byte) mut_byte++;
    if (!test_overwrite_preserve_mtime(w->input, 0U, mut_byte, ist.mtime_ns)) {
        free(input);
        return;
    }
    free(input);
    input = NULL;
    if (fci_read_file(w->input, 8192U, &input, &ilen, &err) != FCI_OK || input == NULL) {
        free(input);
        return;
    }
    if (fci_remove_file(w->output) != FCI_OK) {
        free(input);
        return;
    }
    if (!cache_stress_run(w->fastci, w->cache_dir, w->workspace, manifest, 1U, w->id, 2U, &err) ||
        !cache_stress_verify(w->output, input, ilen, &err)) {
        free(input);
        return;
    }

    /* Third run: the mutated input is now cached; a concurrent GC may evict it
     * (miss -> re-execute) but the output must never be stale/corrupt. */
    if (fci_remove_file(w->output) != FCI_OK) {
        free(input);
        return;
    }
    if (!cache_stress_run(w->fastci, w->cache_dir, w->workspace, manifest, 1U, w->id, 3U, &err) ||
        !cache_stress_verify(w->output, input, ilen, &err)) {
        free(input);
        return;
    }
    free(input);
    w->ok = true;
}
void cache_stress_gc(void *arg) {
    cache_stress_gc_t *g = (cache_stress_gc_t *)arg;
    fci_err_t err;
    fci_err_clear(&err);
    const char *gc_argv[7] = {g->fastci, "cache", "gc", "--cache-dir", g->cache_dir,
                              "--max-mb", (g->max_mb != NULL) ? g->max_mb : "0"};
    while (*g->stop == 0) {
        fci_proc_spec_t spec;
        memset(&spec, 0, sizeof(spec));
        spec.argv             = gc_argv;
        spec.argc             = 7U;
        spec.timeout_ms       = 60000U;
        spec.max_output_bytes = 1024U * 1024U;
        fci_proc_result_t res;
        memset(&res, 0, sizeof(res));
        if (fci_proc_run(&spec, &res, &err) != FCI_OK || res.timed_out || res.exit_code != 0) {
            if (g->ok) {
                fprintf(stderr, "cache stress gc failed: rc=%d timeout=%d exit=%d stderr=%.*s\n",
                        (int)err.code, res.timed_out ? 1 : 0, res.exit_code,
                        (int)res.stderr_len, res.stderr_buf ? res.stderr_buf : "");
            }
            g->ok = false;
        }
        fci_proc_result_free(&res);
        g->runs++;
        test_sleep_ms(5U);
    }
}
bool cc_stress_spawn(const char *const *argv, size_t argc, const char *cache_dir,
                            fci_proc_result_t *res, fci_err_t *err) {
    fci_env_kv_t env[1];
    size_t      env_n = 0U;
    if (cache_dir != NULL) {
        env[0].key = "FASTCI_CACHE_DIR";
        env[0].val = cache_dir;
        env_n      = 1U;
    }
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = argc;
    spec.env              = (env_n > 0U) ? env : NULL;
    spec.env_count        = env_n;
    spec.timeout_ms       = 120000U;
    spec.max_output_bytes = 1024U * 1024U;
    memset(res, 0, sizeof(*res));
    if (fci_proc_run(&spec, res, err) != FCI_OK) {
        return false;
    }
    return !res->timed_out;
}
void cc_stress_dump_failure(const char *what, const fci_proc_result_t *res) {
    fprintf(stderr, "cc stress %s failed (exit=%d): %.*s\n", what, res->exit_code,
            (int)res->stderr_len, res->stderr_buf != NULL ? res->stderr_buf : "");
}
void cc_stress_worker(void *arg) {
    cc_stress_worker_t *w = (cc_stress_worker_t *)arg;
    w->ok = false;
    fci_err_t err;
    fci_err_clear(&err);
    (void)fci_remove_file(w->obj);
    (void)fci_remove_file(w->exe);

    fci_proc_result_t res;
#if defined(_MSC_VER)
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", w->obj);
    if (fn <= 0 || (size_t)fn >= sizeof(fo)) {
        return;
    }
    const char *cargv[6] = {FASTCI_TEST_BIN, FASTCI_TEST_CC, "/nologo", "/c", w->src, fo};
#else
    const char *cargv[6] = {FASTCI_TEST_BIN, FASTCI_TEST_CC, "-c", w->src, "-o", w->obj};
#endif
    if (!cc_stress_spawn(cargv, 6U, w->cache_dir, &res, &err) || res.exit_code != 0) {
        cc_stress_dump_failure("compile", &res);
        fci_proc_result_free(&res);
        return;
    }
    fci_proc_result_free(&res);
    if (!fci_file_exists(w->obj)) {
        fprintf(stderr, "cc stress: object missing after compile: %s\n", w->obj);
        return;
    }

#if defined(_MSC_VER)
    char fe[FCI_MAX_PATH + 8U];
    fn = snprintf(fe, sizeof(fe), "/Fe:%s", w->exe);
    if (fn <= 0 || (size_t)fn >= sizeof(fe)) {
        return;
    }
    const char *largv[4] = {FASTCI_TEST_CC, "/nologo", w->obj, fe};
#else
    const char *largv[4] = {FASTCI_TEST_CC, w->obj, "-o", w->exe};
#endif
    if (!cc_stress_spawn(largv, 4U, NULL, &res, &err) || res.exit_code != 0) {
        cc_stress_dump_failure("link", &res);
        fci_proc_result_free(&res);
        return;
    }
    fci_proc_result_free(&res);

    const char *rargv[1] = {w->exe};
    if (!cc_stress_spawn(rargv, 1U, NULL, &res, &err)) {
        cc_stress_dump_failure("run", &res);
        fci_proc_result_free(&res);
        return;
    }
    bool ok = (res.exit_code == w->expect);
    if (!ok) {
        fprintf(stderr, "cc stress: %s returned %d, expected %d\n", w->exe,
                res.exit_code, w->expect);
    }
    fci_proc_result_free(&res);
    w->ok = ok;
}
bool cc_stress_batch(const char *cache_dir, cc_stress_worker_t *args, unsigned count,
                            const char *max_mb, unsigned rounds) {
    volatile int      gc_stop = 0;
    cache_stress_gc_t gc;
    memset(&gc, 0, sizeof(gc));
    gc.fastci    = FASTCI_TEST_BIN;
    gc.cache_dir = cache_dir;
    gc.max_mb    = max_mb;
    gc.stop      = &gc_stop;
    gc.ok        = true;

    fci_thread_t *gc_thread = fci_thread_create(cache_stress_gc, &gc);
    if (gc_thread == NULL) {
        return false;
    }
    bool all = true;
    for (unsigned r = 0U; r < rounds; ++r) {
        fci_thread_t *threads[8];
        memset(threads, 0, sizeof(threads));
        for (unsigned i = 0U; i < count; ++i) {
            args[i].ok = false;
            threads[i] = fci_thread_create(cc_stress_worker, &args[i]);
            if (threads[i] == NULL) {
                all = false;
            }
        }
        for (unsigned i = 0U; i < count; ++i) {
            fci_thread_join(threads[i]);
            if (!args[i].ok) {
                all = false;
            }
        }
    }
    gc_stop = 1;
    fci_thread_join(gc_thread);
    return all && gc.ok && gc.runs > 0U;
}
bool link_stress_compile(const char *src, const char *obj, fci_err_t *err) {
    const char *argv[5] = {FASTCI_TEST_CC, "-c", src, "-o", obj};
    fci_proc_result_t res;
    if (!cc_stress_spawn(argv, 5U, NULL, &res, err) || res.exit_code != 0) {
        cc_stress_dump_failure("direct compile", &res);
        fci_proc_result_free(&res);
        return false;
    }
    fci_proc_result_free(&res);
    return true;
}
void link_stress_worker(void *arg) {
    link_stress_worker_t *w = (link_stress_worker_t *)arg;
    w->ok = false;
    fci_err_t err;
    fci_err_clear(&err);
    (void)fci_remove_file(w->exe);

    const char *largv[5] = {FASTCI_TEST_BIN, FASTCI_TEST_CC, w->obj, "-o", w->exe};
    fci_proc_result_t res;
    if (!cc_stress_spawn(largv, 5U, w->cache_dir, &res, &err) || res.exit_code != 0) {
        cc_stress_dump_failure("wrapper link", &res);
        fci_proc_result_free(&res);
        return;
    }
    fci_proc_result_free(&res);
    if (!fci_file_exists(w->exe)) {
        fprintf(stderr, "link stress: executable missing after link: %s\n", w->exe);
        return;
    }

    const char *rargv[1] = {w->exe};
    if (!cc_stress_spawn(rargv, 1U, NULL, &res, &err)) {
        cc_stress_dump_failure("run", &res);
        fci_proc_result_free(&res);
        return;
    }
    bool ok = (res.exit_code == w->expect);
    if (!ok) {
        fprintf(stderr, "link stress: %s returned %d, expected %d\n", w->exe,
                res.exit_code, w->expect);
    }
    fci_proc_result_free(&res);
    w->ok = ok;
}
bool link_stress_batch(const char *cache_dir, link_stress_worker_t *args,
                              unsigned count, const char *max_mb, unsigned rounds) {
    volatile int      gc_stop = 0;
    cache_stress_gc_t gc;
    memset(&gc, 0, sizeof(gc));
    gc.fastci    = FASTCI_TEST_BIN;
    gc.cache_dir = cache_dir;
    gc.max_mb    = max_mb;
    gc.stop      = &gc_stop;
    gc.ok        = true;

    fci_thread_t *gc_thread = fci_thread_create(cache_stress_gc, &gc);
    if (gc_thread == NULL) {
        return false;
    }
    bool all = true;
    for (unsigned r = 0U; r < rounds; ++r) {
        fci_thread_t *threads[8];
        memset(threads, 0, sizeof(threads));
        for (unsigned i = 0U; i < count; ++i) {
            args[i].ok = false;
            threads[i] = fci_thread_create(link_stress_worker, &args[i]);
            if (threads[i] == NULL) {
                all = false;
            }
        }
        for (unsigned i = 0U; i < count; ++i) {
            fci_thread_join(threads[i]);
            if (!args[i].ok) {
                all = false;
            }
        }
    }
    gc_stop = 1;
    fci_thread_join(gc_thread);
    return all && gc.ok && gc.runs > 0U;
}
#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_run(const char *const *argv, size_t argc, int *code) {
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = argc;
    spec.timeout_ms       = 180000U;
    spec.max_output_bytes = 1024U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ok = (fci_proc_run(&spec, &res, NULL) == FCI_OK && !res.timed_out);
    if (!ok) {
        cc_stress_dump_failure("MSVC link test", &res);
    }
    if (ok && code != NULL) *code = res.exit_code;
    fci_proc_result_free(&res);
    return ok;
}
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_tool_available(const char *tool) {
    const char *argv[1] = {tool};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 1U;
    spec.timeout_ms       = 30000U;
    spec.max_output_bytes = 65536U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ok = (fci_proc_run(&spec, &res, NULL) == FCI_OK && !res.timed_out &&
               (res.stdout_len > 0U || res.stderr_len > 0U));
    fci_proc_result_free(&res);
    return ok;
}
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_compile(const char *src, const char *obj) {
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    if (fn <= 0 || (size_t)fn >= sizeof(fo)) return false;
    const char *argv[5] = {FASTCI_TEST_CC, "/nologo", "/c", src, fo};
    int code = -1;
    return msvc_link_test_run(argv, 5U, &code) && code == 0;
}
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_compile_bigobj(const char *src, const char *obj) {
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    if (fn <= 0 || (size_t)fn >= sizeof(fo)) return false;
    const char *argv[6] = {FASTCI_TEST_CC, "/nologo", "/bigobj", "/c", src, fo};
    int code = -1;
    return msvc_link_test_run(argv, 6U, &code) && code == 0;
}
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_lib(const char *lib_path, const char *obj) {
    char outarg[FCI_MAX_PATH + 8U];
    int  fn = snprintf(outarg, sizeof(outarg), "/OUT:%s", lib_path);
    if (fn <= 0 || (size_t)fn >= sizeof(outarg)) return false;
    const char *argv[4] = {"lib", "/nologo", outarg, obj};
    int code = -1;
    return msvc_link_test_run(argv, 4U, &code) && code == 0;
}
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_exit(const char *exe, int expect) {
    const char *argv[1] = {exe};
    int code = -1;
    return msvc_link_test_run(argv, 1U, &code) && code == expect;
}
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_copy(const char *src, const char *dst) {
    fci_err_t err;
    fci_err_clear(&err);
    return fci_copy_file(src, dst, &err) == FCI_OK;
}
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_same_file(const char *a, const char *b) {
    uint8_t *da = NULL, *db = NULL;
    size_t   la = 0U, lb = 0U;
    bool oka = (fci_read_file(a, 64U * 1024U * 1024U, &da, &la, NULL) == FCI_OK);
    bool okb = (fci_read_file(b, 64U * 1024U * 1024U, &db, &lb, NULL) == FCI_OK);
    bool eq = oka && okb && da != NULL && db != NULL && la == lb &&
              (la == 0U || memcmp(da, db, la) == 0);
    free(da);
    free(db);
    return eq;
}
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_filename(char *out, size_t cap, const char *spec,
                                    const char *path) {
    int n = snprintf(out, cap, spec, path);
    return n > 0 && (size_t)n < cap;
}
#endif

#endif

/* ---- 9g. Scheduler statcache: mtime/size-preserving header edit ----
 * Each fastci run is a separate process, so the digest must come back from
 * <cache>/statcache.bin. The header is edited in place (same size) and its
 * mtime restored: only ctime/USN/sample-CRC can tell the content changed.
 * ext4/NTFS store the restored timestamp exactly; WSL DrvFs rounds it, so
 * there the edit is detected by the mtime change instead (still a valid miss). */
int statcache_test_report_field(const char *path, const char *field) {
    uint8_t *data = NULL;
    size_t   len  = 0U;
    if (fci_read_file(path, 1024U * 1024U, &data, &len, NULL) != FCI_OK || data == NULL) {
        free(data);
        return -1;
    }
    char *text = (char *)malloc(len + 1U);
    if (text == NULL) {
        free(data);
        return -1;
    }
    memcpy(text, data, len);
    text[len] = '\0';
    free(data);

    char pat[64];
    int  pn = snprintf(pat, sizeof(pat), "\"%s\"", field);
    int  value = -1;
    if (pn > 0 && (size_t)pn < sizeof(pat)) {
        const char *p = strstr(text, pat);
        if (p != NULL) {
            p += (size_t)pn;
            while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
            if (*p == ':') {
                p++;
                while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
                char *end = NULL;
                long  v   = strtol(p, &end, 10);
                if (end != p && v >= 0 && v <= 1000000L) {
                    value = (int)v;
                }
            }
        }
    }
    free(text);
    return value;
}
bool statcache_test_run(const char *ws, const char *cache, const char *report,
                               fci_err_t *err) {
    const char *argv[9] = {FASTCI_TEST_BIN, "run", "-f", "fastci.json",
                           "--cache-dir", cache, "--report", report, NULL};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 8U;
    spec.cwd              = ws;
    spec.timeout_ms       = 120000U;
    spec.max_output_bytes = 1024U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ok = fci_proc_run(&spec, &res, err) == FCI_OK && !res.timed_out && res.exit_code == 0;
    if (!ok && res.stderr_len > 0U && res.stderr_buf != NULL) {
        fprintf(stderr, "statcache scheduler child: %.*s\n", (int)res.stderr_len, res.stderr_buf);
    }
    fci_proc_result_free(&res);
    return ok;
}
bool statcache_test_out_is(const char *path, const char *expect, size_t expect_len) {
    uint8_t *data = NULL;
    size_t   len  = 0U;
    if (fci_read_file(path, expect_len + 1U, &data, &len, NULL) != FCI_OK || data == NULL) {
        free(data);
        return false;
    }
    bool ok = (len == expect_len && memcmp(data, expect, len) == 0);
    free(data);
    return ok;
}
void test_statcache_crc_seal(uint8_t *buf, size_t len) {
    if (len < 16U) {
        return;
    }
    uint32_t crc = fci_crc32c(buf + 16U, len - 16U);
    fci_store_le32(buf + 12U, crc);
}
bool test_statcache_buffer_rejected(const char *sc_path,
                                           const uint8_t *buf, size_t len,
                                           const char *file_path) {
    fci_err_t err;
    fci_err_clear(&err);
    if (fci_write_file_atomic(sc_path, buf, len, 0600U, &err) != FCI_OK) {
        return false;
    }
    fci_statcache_t *sc = fci_statcache_open(sc_path);
    if (sc == NULL) {
        return false;
    }
    fci_digest_t d;
    bool         hit = true;
    bool ok = fci_statcache_hash_file(sc, file_path, &d, NULL, &hit, &err) == FCI_OK &&
              !hit;
    fci_statcache_close(sc);
    return ok;
}
void statcache_barrier_wait(statcache_barrier_t *b) {
    fci_mutex_lock(b->mu);
    int gen = b->generation;
    if (++b->arrived == b->total) {
        b->arrived = 0;
        b->generation++;
        for (int i = 0; i < b->total; ++i) {
            fci_cond_signal(b->cv);
        }
    } else {
        while (gen == b->generation) {
            fci_cond_wait(b->cv, b->mu);
        }
    }
    fci_mutex_unlock(b->mu);
}
void statcache_flush_thread(void *arg) {
    statcache_flush_thread_arg_t *a = (statcache_flush_thread_arg_t *)arg;
    a->ok = false;
    fci_statcache_t *sc = fci_statcache_open(a->scpath);
    if (sc == NULL) {
        return;
    }
    fci_err_t err;
    fci_err_clear(&err);
    fci_digest_t dig;
    bool hit = true;
    if (fci_statcache_hash_file(sc, a->file, &dig, NULL, &hit, &err) != FCI_OK || hit) {
        fci_statcache_close(sc);
        return;
    }
    statcache_barrier_wait(a->barrier);
    bool ok = fci_statcache_flush(sc, &err) == FCI_OK;
    fci_statcache_close(sc);
    a->ok = ok;
}
void statcache_xproc_thread(void *arg) {
    statcache_xproc_arg_t *a = (statcache_xproc_arg_t *)arg;
    a->ok = false;
    const char *argv[7] = {g_test_self, "--statcache-flush", a->scpath, a->file,
                           a->gate, a->ready, NULL};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 6U;
    spec.timeout_ms       = 30000U;
    spec.max_output_bytes = 256U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ok = fci_proc_run(&spec, &res, NULL) == FCI_OK && !res.timed_out &&
              res.exit_code == 0;
    if (!ok && res.stderr_len > 0U && res.stderr_buf != NULL) {
        fprintf(stderr, "statcache helper failed: %.*s\n", (int)res.stderr_len, res.stderr_buf);
    }
    fci_proc_result_free(&res);
    a->ok = ok;
}
/* ---- Helpers for Phase 3 tests ---- */
void test_sleep_ms(uint32_t ms) {
#if defined(FCI_OS_WINDOWS)
    Sleep((DWORD)ms);
#else
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000U);
    ts.tv_nsec = (long)((ms % 1000U) * 1000000U);
    (void)nanosleep(&ts, NULL);
#endif
}
bool test_overwrite_preserve_mtime(const char *path, size_t offset, uint8_t new_byte,
                                          int64_t orig_mtime_ns) {
    FILE *fp = fopen(path, "rb+");
    if (fp == NULL) {
        return false;
    }
    bool ok = (fseek(fp, (long)offset, SEEK_SET) == 0 &&
               fwrite(&new_byte, 1U, 1U, fp) == 1U &&
               fflush(fp) == 0);
    (void)fclose(fp);
    if (!ok) {
        return false;
    }
#if defined(FCI_OS_WINDOWS)
    HANDLE h = CreateFileA(path, FILE_WRITE_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    uint64_t ft64 = ((uint64_t)orig_mtime_ns / 100ULL) + 116444736000000000ULL;
    FILETIME ft;
    ft.dwLowDateTime  = (DWORD)(ft64 & 0xFFFFFFFFULL);
    ft.dwHighDateTime = (DWORD)(ft64 >> 32U);
    BOOL res = SetFileTime(h, NULL, &ft, &ft);
    CloseHandle(h);
    return res != 0;
#else
    struct timespec ts[2];
    ts[0].tv_sec  = (time_t)(orig_mtime_ns / 1000000000LL);
    ts[0].tv_nsec = (long)(orig_mtime_ns % 1000000000LL);
    ts[1]         = ts[0];
    return utimensat(AT_FDCWD, path, ts, 0) == 0;
#endif
}
void mt_blob_worker(void *arg) {
    mt_blob_arg_t *a   = (mt_blob_arg_t *)arg;
    fci_err_t      err;
    fci_err_clear(&err);
    fci_cas_t cas;
    if (fci_cas_open(&cas, a->cas_dir, 1U, &err) != FCI_OK) {
        a->ok = false;
        return;
    }
    fci_remote_cas_opts_t ro;
    memset(&ro, 0, sizeof(ro));
    ro.url        = a->url;
    ro.timeout_ms = 5000U;
    ro.read_only  = !a->push;
    fci_remote_cas_t *rc = fci_remote_cas_open(&ro, &err);
    if (rc == NULL) {
        a->ok = false;
        return;
    }
    bool ok = true;
    for (unsigned i = 0U; i < 6U && ok; ++i) {
        if (a->push) {
            if (fci_cas_put_blob_mem(&cas, a->key, a->data, a->data_len, &err) != FCI_OK) {
                ok = false;
                break;
            }
            fci_remote_cas_push_blob(rc, &cas, a->key);
        } else {
            bool hit = false;
            if (fci_remote_cas_fetch_blob(rc, &cas, a->key, &hit) != FCI_OK || !hit) {
                ok = false;
                break;
            }
            uint8_t *buf = NULL;
            size_t   len = 0U;
            bool     got = false;
            if (fci_cas_read_blob(&cas, a->key, 4U * 1024U * 1024U, &buf, &len, &got,
                                  &err) != FCI_OK ||
                !got || len != a->data_len || memcmp(buf, a->data, len) != 0) {
                ok = false;
            }
            free(buf);
        }
    }
    fci_remote_cas_close(rc);
    a->ok = ok;
}
#if (defined(FCI_OS_WINDOWS))
unsigned __stdcall test_http_srv_thread(void *arg) {
    test_srv_arg_t *a = (test_srv_arg_t *)arg;
    a->status = fci_remote_cas_serve(&a->opts, NULL);
    return 0U;
}
#endif

#if !(defined(FCI_OS_WINDOWS))
void *test_http_srv_thread(void *arg) {
    test_srv_arg_t *a = (test_srv_arg_t *)arg;
    a->status = fci_remote_cas_serve(&a->opts, NULL);
    return NULL;
}
#endif

void mt_remote_client_fn(void *arg) {
    mt_client_arg_t *a = (mt_client_arg_t *)arg;
    fci_remote_cas_opts_t ro;
    memset(&ro, 0, sizeof(ro));
    ro.url          = a->url;
    ro.bearer_token = a->token;
    ro.timeout_ms   = 5000U;
    fci_remote_cas_t *rc = fci_remote_cas_open(&ro, NULL);
    if (rc == NULL) {
        a->ok = false;
        return;
    }
    /* Push (2 HTTP PUTs) + Fetch twice over the same Keep-Alive socket (4 HTTP GETs) */
    fci_remote_cas_push_action(rc, a->cas_src, &a->key);
    bool hit1 = false, hit2 = false;
    fci_status_t s1 = fci_remote_cas_fetch_action(rc, a->cas_dst, &a->key, &hit1);
    fci_status_t s2 = fci_remote_cas_fetch_action(rc, a->cas_dst, &a->key, &hit2);
    fci_remote_cas_close(rc);
    a->ok = (s1 == FCI_OK && s2 == FCI_OK && hit1 && hit2);
}
void prune_storm_client_fn(void *arg) {
    prune_storm_client_t *c = (prune_storm_client_t *)arg;
    c->ok = false;
    fci_err_t err;
    fci_err_clear(&err);
    fci_remote_cas_opts_t opts;
    memset(&opts, 0, sizeof(opts));
    opts.url        = c->url;
    opts.timeout_ms = 5000U;
    fci_remote_cas_t *rc = fci_remote_cas_open(&opts, &err);
    if (rc == NULL) {
        return;
    }
    const size_t blob_size = 350U * 1024U;
    uint8_t *buf = (uint8_t *)malloc(blob_size);
    if (buf == NULL) {
        fci_remote_cas_close(rc);
        return;
    }

    bool ok = true;
    for (unsigned i = 0U; i < c->iterations && ok; ++i) {
        for (size_t j = 0U; j < blob_size; ++j) {
            buf[j] = (uint8_t)((j * 13U + c->id * 37U + i * 101U) & 0xFFU);
        }
        fci_digest_t key;
        fci_blake3(buf, blob_size, &key);
        if (fci_cas_put_blob_mem(c->src, &key, buf, blob_size, &err) != FCI_OK) {
            ok = false;
            break;
        }

        fci_remote_cas_stats_t before, after;
        fci_remote_cas_stats(rc, &before);
        fci_remote_cas_push_blob(rc, c->src, &key);
        fci_remote_cas_stats(rc, &after);
        if (after.uploads == before.uploads) {
            ok = false; /* the PUT was not confirmed */
            break;
        }

        fci_remote_cas_stats(rc, &before);
        bool hit = false;
        if (fci_remote_cas_fetch_blob(rc, c->dst, &key, &hit) != FCI_OK) {
            ok = false;
            break;
        }
        fci_remote_cas_stats(rc, &after);
        if (!hit) {
            if (after.errors != before.errors) {
                ok = false; /* corrupt/incomplete body, not a clean 404 */
            }
            continue;
        }

        uint8_t *got = NULL;
        size_t   glen = 0U;
        bool     got_hit = false;
        if (fci_cas_read_blob(c->dst, &key, blob_size * 2U, &got, &glen, &got_hit, &err) != FCI_OK ||
            !got_hit || got == NULL || glen != blob_size || memcmp(got, buf, blob_size) != 0) {
            ok = false;
        }
        free(got);
    }

    free(buf);
    fci_remote_cas_close(rc);
    c->ok = ok;
}
void framing_storm_thread(void *arg) {
    framing_storm_arg_t *a = (framing_storm_arg_t *)arg;
    char hex[65];
    memset(hex, 'a', 64U);
    hex[64] = '\0';
    char resp[2048];
    for (unsigned i = 0U; i < 4U; ++i) {
        char req[1024];
        int  n = 0;
        switch (i) {
        case 0:
            n = snprintf(req, sizeof(req),
                         "POST /blobs/%s HTTP/1.1\r\nHost: x\r\n"
                         "Content-Length: 5\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", hex);
            break;
        case 1:
            n = snprintf(req, sizeof(req),
                         "PUT /blobs/%s HTTP/1.1\r\nHost: x\r\n"
                         "Content-Length: 10\r\nContent-Length: 11\r\n\r\n", hex);
            break;
        case 2:
            n = snprintf(req, sizeof(req),
                         "GET /../../etc/passwd HTTP/1.1\r\nHost: x\r\n\r\n");
            break;
        default:
            n = snprintf(req, sizeof(req),
                         "POST /blobs/%s HTTP/1.1\r\nHost: x\r\n"
                         "Content-Length: 100\r\n\r\nshort", hex);
            break;
        }
        if (n <= 0 || (size_t)n >= sizeof(req)) {
            continue;
        }
        size_t rl = 0U;
        (void)test_raw_http_exchange(a->port, req, (size_t)n, resp, sizeof(resp), &rl);
    }
    a->ok = true;
}
void action_storm_thread(void *arg) {
    action_storm_arg_t *a = (action_storm_arg_t *)arg;
    char idbuf[16];
    (void)snprintf(idbuf, sizeof(idbuf), "%u", a->id);
    const char *argv[7] = {g_test_self, "--remote-action-worker", a->url, a->root,
                           idbuf, "3", NULL};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 6U;
    spec.timeout_ms       = 120000U;
    spec.max_output_bytes = 1024U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ok = fci_proc_run(&spec, &res, NULL) == FCI_OK && !res.timed_out &&
              res.exit_code == 0;
    if (!ok && res.stderr_len > 0U && res.stderr_buf != NULL) {
        fprintf(stderr, "action worker %u failed: %.*s\n", a->id,
                (int)res.stderr_len, res.stderr_buf);
    }
    fci_proc_result_free(&res);
    a->ok = ok;
}
/* ---- 22. Remote CAS HTTP/1.1 framing & request smuggling security regression (#2) ---- */
bool test_raw_http_exchange(uint16_t port, const char *req, size_t req_len,
                                   char *resp_out, size_t resp_cap, size_t *resp_len_out) {
    if (resp_cap == 0U) return false;
    resp_out[0] = '\0';
    if (resp_len_out != NULL) *resp_len_out = 0U;

    char port_str[16];
    (void)snprintf(port_str, sizeof(port_str), "%u", (unsigned)port);

    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *res = NULL;
    if (getaddrinfo("127.0.0.1", port_str, &hints, &res) != 0 || res == NULL) {
        return false;
    }

#if defined(FCI_OS_WINDOWS)
    SOCKET s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s == INVALID_SOCKET) {
        freeaddrinfo(res);
        return false;
    }
    DWORD tv = 3000U;
    (void)setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv, (int)sizeof(tv));
    (void)setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tv, (int)sizeof(tv));
    if (connect(s, res->ai_addr, (int)res->ai_addrlen) != 0) {
        closesocket(s);
        freeaddrinfo(res);
        return false;
    }
    freeaddrinfo(res);

    size_t sent = 0;
    while (sent < req_len) {
        int n = send(s, req + sent, (int)(req_len - sent), 0);
        if (n <= 0) {
            closesocket(s);
            return false;
        }
        sent += (size_t)n;
    }

    size_t got = 0;
    while (got + 1U < resp_cap) {
        int n = recv(s, resp_out + got, (int)(resp_cap - 1U - got), 0);
        if (n <= 0) break;
        got += (size_t)n;
    }
    resp_out[got] = '\0';
    closesocket(s);
#else
    int s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s < 0) {
        freeaddrinfo(res);
        return false;
    }
#  if defined(SO_NOSIGPIPE)
    /* The server may reject a malformed request and close the connection while
     * this client is still sending. Without SO_NOSIGPIPE that kills the whole
     * test process with SIGPIPE on macOS/BSD. */
    {
        int one = 1;
        (void)setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, (const char *)&one,
                         (socklen_t)sizeof(one));
    }
#  endif
    struct timeval tv;
    tv.tv_sec  = 3;
    tv.tv_usec = 0;
    (void)setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, (socklen_t)sizeof(tv));
    (void)setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, (socklen_t)sizeof(tv));
    if (connect(s, res->ai_addr, res->ai_addrlen) != 0) {
        (void)close(s);
        freeaddrinfo(res);
        return false;
    }
    freeaddrinfo(res);

    size_t sent = 0;
    int send_flags = 0;
#  if defined(MSG_NOSIGNAL)
    send_flags = MSG_NOSIGNAL;
#  endif
    while (sent < req_len) {
        ssize_t n = send(s, req + sent, req_len - sent, send_flags);
        if (n < 0) {
            if (errno == EINTR) continue;
            (void)close(s);
            return false;
        }
        if (n == 0) {
            (void)close(s);
            return false;
        }
        sent += (size_t)n;
    }

    size_t got = 0;
    while (got + 1U < resp_cap) {
        ssize_t n = recv(s, resp_out + got, resp_cap - 1U - got, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) break;
        got += (size_t)n;
    }
    resp_out[got] = '\0';
    (void)close(s);
#endif
    if (resp_len_out != NULL) *resp_len_out = got;
    return got > 0U;
}
/* ---- 22b. Remote CAS wall-clock deadlines & out-of-band file limits (#212) ---- */
bool test_rc_make_parent_dirs(const char *file_path) {
    char dir[FCI_MAX_PATH];
    size_t n = strlen(file_path);
    if (n >= sizeof(dir)) return false;
    memcpy(dir, file_path, n + 1U);
    char *s1  = strrchr(dir, '/');
    char *s2  = strrchr(dir, '\\');
    char *sep = (s1 > s2) ? s1 : s2;
    if (sep == NULL || sep == dir) return true;
    *sep = '\0';
    return fci_mkdir_p(dir, NULL) == FCI_OK;
}
void test_slowloris_thread(void *arg) {
    test_slowloris_arg_t *a = (test_slowloris_arg_t *)arg;
    char port_str[16];
    (void)snprintf(port_str, sizeof(port_str), "%u", (unsigned)a->port);
    fci_sock_t s = fci_sock_connect_host("127.0.0.1", port_str, 3000U);
    if (s == FCI_INVALID_SOCK) {
        a->ready = 1;
        return;
    }
    fci_sock_set_nodelay(s);
    char init[512];
    int  n = 0;
    if (a->body_mode) {
        char hex[65];
        memset(hex, 'a', 64U);
        hex[64] = '\0';
        n = snprintf(init, sizeof(init),
                     "PUT /cas/%s HTTP/1.1\r\n"
                     "Host: 127.0.0.1\r\n"
                     "Content-Length: 64\r\n"
                     "Connection: close\r\n\r\nx",
                     hex);
    } else {
        n = snprintf(init, sizeof(init),
                     "GET /healthz HTTP/1.1\r\n"
                     "Host: 127.0.0.1\r\n"
                     "X-Slow: ");
    }
    if (n <= 0 || (size_t)n >= sizeof(init) ||
        !fci_sock_send_all(s, (const uint8_t *)init, (size_t)n)) {
        a->ready = 1;
        a->closed = true;
        fci_sock_close(s);
        return;
    }
    uint64_t start = fci_now_ns();
    a->ready = 1;
    uint64_t deadline   = start + 2500ULL * 1000000ULL;
    uint64_t next_send  = start + 25ULL * 1000000ULL;
    char     resp[512];
    size_t   rpos = 0U;
    bool     closed = false;
    while (fci_now_ns() < deadline) {
        uint64_t now = fci_now_ns();
        if (now >= next_send) {
            uint8_t ch = (uint8_t)'a';
            if (!fci_sock_send_all(s, &ch, 1U)) {
                closed = true;
                break;
            }
            next_send = now + 25ULL * 1000000ULL;
        }
        uint64_t wait_until = next_send;
        if (wait_until > deadline) wait_until = deadline;
        uint64_t slice = fci_now_ns() + 20ULL * 1000000ULL;
        if (slice > wait_until) slice = wait_until;
        int w = fci_sock_wait_ready(s, false, slice);
        if (w < 0) {
            closed = true;
            break;
        }
        if (w > 0 && rpos + 1U < sizeof(resp)) {
            int64_t rn = 0;
            fci_net_io_result_t rr = fci_sock_recv_some_deadline(
                s, (uint8_t *)resp + rpos, sizeof(resp) - 1U - rpos,
                fci_now_ns() + 100ULL * 1000000ULL, &rn);
            if (rr == FCI_NET_IO_OK && rn > 0) {
                rpos += (size_t)rn;
                resp[rpos] = '\0';
                if (strstr(resp, "HTTP/1.1 ") != NULL) a->saw_http = true;
                if (strstr(resp, "HTTP/1.1 408") != NULL) {
                    closed = true;
                    break;
                }
            } else if (rr != FCI_NET_IO_TIMEOUT) {
                closed = true;
                break;
            }
        }
    }
    a->elapsed_ms = (fci_now_ns() - start) / 1000000ULL;
    a->closed     = closed;
    fci_sock_close(s);
}
bool test_trickle_listener_open(test_trickle_srv_t *s, uint16_t *port_out) {
    fci_net_init_once();
    fci_sock_t fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd == FCI_INVALID_SOCK) return false;
    int one = 1;
    (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&one,
                     FCI_SOCKLEN_CAST(sizeof(one)));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = 0;
    (void)inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    if (bind(fd, (const struct sockaddr *)&addr, FCI_SOCKLEN_CAST(sizeof(addr))) != 0 ||
        listen(fd, 4) != 0) {
        fci_sock_close(fd);
        return false;
    }
#if defined(FCI_OS_WINDOWS)
    int alen = (int)sizeof(addr);
#else
    socklen_t alen = (socklen_t)sizeof(addr);
#endif
    if (getsockname(fd, (struct sockaddr *)&addr, &alen) != 0) {
        fci_sock_close(fd);
        return false;
    }
    *port_out      = ntohs(addr.sin_port);
    s->listen_sock = fd;
    return true;
}
void test_trickle_srv_thread(void *arg) {
    test_trickle_srv_t *s = (test_trickle_srv_t *)arg;
    fci_sock_t c = accept(s->listen_sock, NULL, NULL);
    if (c == FCI_INVALID_SOCK) return;
    s->accepted = true;
    fci_sock_set_nodelay(c);
    fci_sock_set_timeouts(c, 2000U);
    char hex[65];
    memset(hex, '0', 64U);
    hex[64] = '\0';
    char hdr[320];
    int  hn = snprintf(hdr, sizeof(hdr),
                       "HTTP/1.1 200 OK\r\n"
                       "Server: fastci-trickle-test\r\n"
                       "Content-Type: application/octet-stream\r\n"
                       "Content-Length: 128\r\n"
                       "X-FastCi-Blake3: %s\r\n"
                       "Connection: close\r\n\r\n",
                       hex);
    uint64_t deadline = fci_now_ns() + 1200ULL * 1000000ULL;
    bool     alive    = (hn > 0 && (size_t)hn < sizeof(hdr));
    if (alive && !s->body_mode) {
        for (size_t i = 0U; i < (size_t)hn && alive && fci_now_ns() < deadline; ++i) {
            if (!fci_sock_send_all(c, (const uint8_t *)(hdr + i), 1U)) {
                alive = false;
                break;
            }
            fci_sleep_ms(25U);
        }
    } else if (alive) {
        if (!fci_sock_send_all(c, (const uint8_t *)hdr, (size_t)hn)) {
            alive = false;
        }
        uint8_t b = 0U;
        while (alive && fci_now_ns() < deadline) {
            if (!fci_sock_send_all(c, &b, 1U)) {
                alive = false;
                break;
            }
            fci_sleep_ms(25U);
        }
    }
    (void)alive;
    fci_sock_close(c);
}
/* ---- 22a. Concurrent PUT/GET: headers must match the body version ---- */
bool test_http_ieq_n(const char *a, const char *b, size_t n) {
    for (size_t i = 0U; i < n; ++i) {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}
int test_http_status(const char *resp, size_t len) {
    if (len < 12U || memcmp(resp, "HTTP/1.1 ", 9U) != 0) {
        return -1;
    }
    return atoi(resp + 9);
}
bool test_http_header(const char *hdr, size_t len, const char *name,
                             char *out, size_t cap) {
    out[0] = '\0';
    size_t nlen = strlen(name);
    const char *p = hdr;
    size_t rem = len;
    while (rem > 0U) {
        const char *nl = (const char *)memchr(p, '\n', rem);
        size_t ll = (nl != NULL) ? (size_t)(nl - p) : rem;
        size_t l  = ll;
        if (l > 0U && p[l - 1U] == '\r') l--;
        if (l == 0U) break;
        if (l > nlen && p[nlen] == ':' && test_http_ieq_n(p, name, nlen)) {
            const char *v = p + nlen + 1U;
            const char *end = p + l;
            while (v < end && (*v == ' ' || *v == '\t')) v++;
            while (end > v && (end[-1] == ' ' || end[-1] == '\t')) end--;
            size_t vlen = (size_t)(end - v);
            if (vlen + 1U > cap) return false;
            memcpy(out, v, vlen);
            out[vlen] = '\0';
            return true;
        }
        if (nl == NULL) break;
        rem -= ll + 1U;
        p = nl + 1;
    }
    return false;
}
bool test_http_raw_put(uint16_t port, const char *hexkey,
                              const char *data, size_t len, const char *hash_hex,
                              int *status_out) {
    char hdr[512];
    int  hn = snprintf(hdr, sizeof(hdr),
                       "PUT /cas/%s HTTP/1.1\r\n"
                       "Host: 127.0.0.1\r\n"
                       "Content-Length: %llu\r\n"
                       "X-FastCi-Blake3: %s\r\n"
                       "Connection: close\r\n\r\n",
                       hexkey, (unsigned long long)len, hash_hex);
    if (hn <= 0 || (size_t)hn >= sizeof(hdr)) return false;
    size_t req_len = (size_t)hn + len;
    char  *req = (char *)malloc(req_len);
    if (req == NULL) return false;
    memcpy(req, hdr, (size_t)hn);
    memcpy(req + hn, data, len);
    char   resp[2048];
    size_t rlen = 0;
    bool ok = test_raw_http_exchange(port, req, req_len, resp, sizeof(resp), &rlen);
    free(req);
    if (!ok || status_out == NULL) return ok;
    *status_out = test_http_status(resp, rlen);
    return true;
}
bool test_http_raw_get(uint16_t port, const char *hexkey,
                              char *resp, size_t cap, size_t *rlen) {
    char req[256];
    int  rn = snprintf(req, sizeof(req),
                       "GET /cas/%s HTTP/1.1\r\n"
                       "Host: 127.0.0.1\r\n"
                       "Connection: close\r\n\r\n", hexkey);
    if (rn <= 0 || (size_t)rn >= sizeof(req)) return false;
    return test_raw_http_exchange(port, req, (size_t)rn, resp, cap, rlen);
}
void http_put_worker(void *arg) {
    http_put_arg_t *a = (http_put_arg_t *)arg;
    for (unsigned i = 0U; i < a->iters; ++i) {
        int st = 0;
        if (test_http_raw_put(a->port, a->hexkey, a->data, a->len, a->hash_hex, &st) &&
            st == 201) {
            a->ok++;
        }
    }
}
void http_get_worker(void *arg) {
    http_get_arg_t *a = (http_get_arg_t *)arg;
    const size_t cap = 1024U * 1024U;
    char *resp = (char *)malloc(cap);
    if (resp == NULL) return;
    for (unsigned i = 0U; i < a->iters; ++i) {
        size_t rlen = 0;
        if (!test_http_raw_get(a->port, a->hexkey, resp, cap, &rlen)) {
            a->missed++;
            continue;
        }
        int st = test_http_status(resp, rlen);
        if (st != 200) {
            a->missed++;
            continue;
        }
        const char *sep = strstr(resp, "\r\n\r\n");
        if (sep == NULL) {
            a->mismatch++;
            continue;
        }
        size_t hlen = (size_t)(sep - resp) + 4U;
        if (hlen > rlen) {
            a->mismatch++;
            continue;
        }
        size_t blen = rlen - hlen;
        char   clv[32];
        char   hv[65];
        bool   has_cl = test_http_header(resp, hlen - 4U, "content-length", clv, sizeof(clv));
        bool   has_h  = test_http_header(resp, hlen - 4U, "x-fastci-blake3", hv, sizeof(hv));
        unsigned long long cl = has_cl ? strtoull(clv, NULL, 10) : 0ULL;
        fci_digest_t dig;
        char         body_hex[65];
        fci_blake3(resp + hlen, blen, &dig);
        fci_digest_to_hex(&dig, body_hex);
        if (!has_cl || !has_h || cl != (unsigned long long)blen ||
            strcmp(hv, body_hex) != 0 ||
            (strcmp(body_hex, a->hash_a) != 0 && strcmp(body_hex, a->hash_b) != 0)) {
            a->mismatch++;
            continue;
        }
        a->ok++;
    }
    free(resp);
}
/* ---- 23. Environment include paths in dep_scan & C/C++ ccache regression (#1) ---- */
void test_env_set_var(const char *name, const char *val) {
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
void test_env_save_all(test_env_slot_t *slots, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        const char *cur = fci_getenv(slots[i].name);
        slots[i].was_set  = (cur != NULL);
        slots[i].orig_val = NULL;
        if (cur != NULL) {
            size_t len = strlen(cur);
            slots[i].orig_val = (char *)malloc(len + 1U);
            if (slots[i].orig_val != NULL) {
                memcpy(slots[i].orig_val, cur, len + 1U);
            }
        }
    }
}
void test_env_restore_all(test_env_slot_t *slots, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (slots[i].was_set && slots[i].orig_val != NULL) {
            test_env_set_var(slots[i].name, slots[i].orig_val);
        } else {
            test_env_set_var(slots[i].name, NULL);
        }
        free(slots[i].orig_val);
        slots[i].orig_val = NULL;
    }
}
void rust_stress_worker(void *arg) {
    rust_stress_worker_t *w = (rust_stress_worker_t *)arg;
    w->ok = false;
    fci_err_t err;
    fci_err_clear(&err);
    (void)fci_remove_file(w->exe);

    const char *cargv[10] = {FASTCI_TEST_BIN, "wrap", "--cache-dir", w->cache_dir, "--",
                             w->rustc, w->src, "-o", w->exe, NULL};
    fci_proc_result_t res;
    if (!cc_stress_spawn(cargv, 9U, NULL, &res, &err) || res.exit_code != 0) {
        cc_stress_dump_failure("rustc", &res);
        fci_proc_result_free(&res);
        return;
    }
    fci_proc_result_free(&res);
    if (!fci_file_exists(w->exe)) {
        fprintf(stderr, "rust stress: executable missing after compile: %s\n", w->exe);
        return;
    }
    const char *rargv[1] = {w->exe};
    if (!cc_stress_spawn(rargv, 1U, NULL, &res, &err)) {
        cc_stress_dump_failure("rust run", &res);
        fci_proc_result_free(&res);
        return;
    }
    bool ok = (res.exit_code == w->expect);
    if (!ok) {
        fprintf(stderr, "rust stress: %s returned %d, expected %d\n", w->exe,
                res.exit_code, w->expect);
    }
    fci_proc_result_free(&res);
    w->ok = ok;
}
bool rust_stress_batch(const char *cache_dir, rust_stress_worker_t *args,
                              unsigned count, const char *max_mb, unsigned rounds) {
    volatile int      gc_stop = 0;
    cache_stress_gc_t gc;
    memset(&gc, 0, sizeof(gc));
    gc.fastci    = FASTCI_TEST_BIN;
    gc.cache_dir = cache_dir;
    gc.max_mb    = max_mb;
    gc.stop      = &gc_stop;
    gc.ok        = true;

    fci_thread_t *gc_thread = fci_thread_create(cache_stress_gc, &gc);
    if (gc_thread == NULL) {
        return false;
    }
    bool all = true;
    for (unsigned r = 0U; r < rounds; ++r) {
        fci_thread_t *threads[8];
        memset(threads, 0, sizeof(threads));
        for (unsigned i = 0U; i < count; ++i) {
            args[i].ok = false;
            threads[i] = fci_thread_create(rust_stress_worker, &args[i]);
            if (threads[i] == NULL) {
                all = false;
            }
        }
        for (unsigned i = 0U; i < count; ++i) {
            fci_thread_join(threads[i]);
            if (!args[i].ok) {
                all = false;
            }
        }
    }
    gc_stop = 1;
    fci_thread_join(gc_thread);
    return all && gc.ok && gc.runs > 0U;
}
const char *rust_test_toolchain(void) {
    const char *rustc = fci_getenv("RUSTC");
    if (rustc == NULL || rustc[0] == '\0') {
        rustc = "rustc";
    }
    const char *probe[2] = {rustc, "--version"};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = probe;
    spec.argc             = 2U;
    spec.timeout_ms       = 30000U;
    spec.max_output_bytes = 64U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ok = fci_proc_run(&spec, &res, NULL) == FCI_OK && !res.timed_out &&
              res.exit_code == 0;
    fci_proc_result_free(&res);
    return ok ? rustc : NULL;
}
const char *cargo_test_toolchain(void) {
    const char *cargo = fci_getenv("CARGO");
    if (cargo == NULL || cargo[0] == '\0') {
        cargo = "cargo";
    }
    const char *probe[2] = {cargo, "--version"};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = probe;
    spec.argc             = 2U;
    spec.timeout_ms       = 30000U;
    spec.max_output_bytes = 64U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ok = fci_proc_run(&spec, &res, NULL) == FCI_OK && !res.timed_out &&
              res.exit_code == 0;
    fci_proc_result_free(&res);
    return ok ? cargo : NULL;
}
bool cargo_build(const char *cargo, const char *crate_dir, const char *manifest,
                        const fci_env_kv_t *env, size_t env_n, fci_err_t *err) {
    const char *argv[6] = {cargo, "build", "--release", "--offline", "--manifest-path",
                           manifest};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 6U;
    spec.cwd              = crate_dir;
    spec.env              = env;
    spec.env_count        = env_n;
    spec.timeout_ms       = 180000U;
    spec.max_output_bytes = 1024U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ok = fci_proc_run(&spec, &res, err) == FCI_OK && !res.timed_out &&
              res.exit_code == 0;
    if (!ok && res.stderr_len > 0U && res.stderr_buf != NULL) {
        fprintf(stderr, "cargo build failed: %.*s\n", (int)res.stderr_len, res.stderr_buf);
    }
    fci_proc_result_free(&res);
    return ok;
}
bool cargo_run_exe(const char *exe, int expect) {
    const char *argv[1] = {exe};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv       = argv;
    spec.argc       = 1U;
    spec.timeout_ms = 60000U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ok = fci_proc_run(&spec, &res, NULL) == FCI_OK && !res.timed_out &&
              res.exit_code == expect;
    if (!ok) {
        fprintf(stderr, "cargo probe exe returned %d, expected %d\n", res.exit_code, expect);
    }
    fci_proc_result_free(&res);
    return ok;
}
bool test_res_has_suffix(const fci_dep_scan_result_t *r, const char *suffix) {
    size_t sl = strlen(suffix);
    for (size_t i = 0U; i < r->resolved_files.count; ++i) {
        const char *p  = r->resolved_files.paths[i];
        size_t      pl = strlen(p);
        if (pl >= sl && strcmp(p + pl - sl, suffix) == 0) {
            return true;
        }
    }
    return false;
}
void test_write_rel(const char *root, const char *rel, const char *body) {
    char path[FCI_MAX_PATH], dir[FCI_MAX_PATH];
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_path_join(path, sizeof(path), root, rel), FCI_OK);
    (void)snprintf(dir, sizeof(dir), "%s", path);
    char *sl = strrchr(dir, '/');
    char *bs = strrchr(dir, '\\');
    if (bs != NULL && (sl == NULL || bs > sl)) sl = bs;
    if (sl != NULL) {
        *sl = '\0';
        EXPECT_EQ_U64(fci_mkdir_p(dir, &err), FCI_OK);
    }
    EXPECT_EQ_U64(fci_write_file_atomic(path, body, strlen(body), 0644U, &err), FCI_OK);
}
void test_dep_scan_one(const char *root, const char *entry,
                              fci_dep_scan_result_t *r) {
    const char *entries[1] = {entry};
    fci_dep_scan_c_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    fci_err_t err;
    fci_err_clear(&err);
    memset(r, 0, sizeof(*r));
    EXPECT_EQ_U64(fci_dep_scan_ex(FCI_LANG_C, root, entries, 1U, NULL, 0U,
                                  &copts, NULL, true, r, &err), FCI_OK);
}
#if (!defined(FCI_OS_WINDOWS))
bool posix_read_pid_pgrp(const char *path, long *pid_out, long *pgrp_out) {
    uint8_t *data = NULL;
    size_t   len  = 0U;
    if (fci_read_file(path, 256U, &data, &len, NULL) != FCI_OK || data == NULL || len == 0U) {
        free(data);
        return false;
    }
    char buf[257];
    if (len > 256U) len = 256U;
    memcpy(buf, data, len);
    buf[len] = '\0';
    free(data);
    long p = -1, g = -1;
    if (sscanf(buf, "%ld %ld", &p, &g) != 2) {
        return false;
    }
    *pid_out  = p;
    *pgrp_out = g;
    return true;
}
#endif

#if (defined(FCI_OS_WINDOWS))
void remove_tree_locked_thread(void *arg) {
    remove_tree_locked_arg_t *a = (remove_tree_locked_arg_t *)arg;
    fci_err_t err;
    fci_err_clear(&err);
    a->started = 1;
    a->status  = fci_remove_tree(a->path, &err);
}
#endif

#if (defined(FCI_OS_WINDOWS))
bool test_walk_make_junction(const char *link, const char *target) {
    char l[FCI_MAX_PATH], t[FCI_MAX_PATH];
    int  ln = snprintf(l, sizeof(l), "%s", link);
    int  tn = snprintf(t, sizeof(t), "%s", target);
    if (ln <= 0 || (size_t)ln >= sizeof(l) || tn <= 0 || (size_t)tn >= sizeof(t)) {
        return false;
    }
    for (char *p = l; *p != '\0'; ++p) if (*p == '/') *p = '\\';
    for (char *p = t; *p != '\0'; ++p) if (*p == '/') *p = '\\';
    const char *a[6] = {"cmd", "/c", "mklink", "/J", l, t};
    fci_proc_spec_t ps;
    fci_proc_result_t pr;
    memset(&ps, 0, sizeof(ps));
    memset(&pr, 0, sizeof(pr));
    ps.argv = a;
    ps.argc = 6U;
    ps.timeout_ms = 30000U;
    bool ok = fci_proc_run(&ps, &pr, NULL) == FCI_OK && pr.exit_code == 0;
    fci_proc_result_free(&pr);
    return ok;
}
#endif

#if (defined(FCI_OS_WINDOWS))
bool test_walk_run_icacls(const char *dir, const char *mode, const char *spec) {
    const char *a[5] = {"icacls", dir, mode, spec, NULL};
    fci_proc_spec_t ps;
    fci_proc_result_t pr;
    memset(&ps, 0, sizeof(ps));
    memset(&pr, 0, sizeof(pr));
    ps.argv = a;
    ps.argc = 4U;
    ps.timeout_ms = 30000U;
    ps.max_output_bytes = 4096U;
    bool ok = fci_proc_run(&ps, &pr, NULL) == FCI_OK && pr.exit_code == 0;
    fci_proc_result_free(&pr);
    return ok;
}
#endif

#if (defined(FCI_OS_WINDOWS))
bool test_walk_win_dir_unreadable(const char *dir) {
    char pattern[FCI_MAX_PATH + 8U];
    int  pn = snprintf(pattern, sizeof(pattern), "%s/*", dir);
    if (pn <= 0 || (size_t)pn >= sizeof(pattern)) {
        return false;
    }
    for (char *p = pattern; *p != '\0'; ++p) {
        if (*p == '/') *p = '\\';
    }
    wchar_t wpat[FCI_MAX_PATH + 8U];
    if (MultiByteToWideChar(CP_UTF8, 0, pattern, -1, wpat,
                            (int)(sizeof(wpat) / sizeof(wpat[0]))) <= 0) {
        return false;
    }
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wpat, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return GetLastError() == ERROR_ACCESS_DENIED;
    }
    FindClose(h);
    return false;
}
#endif

/* Make `dir` unenumerable when real permissions are available (POSIX non-root
 * or Windows ACL deny); on POSIX root/DrvFs fall back to a nesting depth > 64
 * so strict walks still fail. */
bool test_walk_lock_dir(const char *dir) {
#if defined(FCI_OS_WINDOWS)
    if (!test_walk_run_icacls(dir, "/deny", "*S-1-1-0:(OI)(CI)(RX)")) {
        return false;
    }
    if (!test_walk_win_dir_unreadable(dir)) {
        (void)test_walk_run_icacls(dir, "/remove:d", "*S-1-1-0");
        return false;
    }
    return true;
#else
    if (geteuid() == 0) {
        return false;
    }
    if (chmod(dir, 0000) != 0) {
        return false;
    }
    if (access(dir, R_OK | X_OK) == 0) {
        /* e.g. WSL DrvFs without metadata: chmod did not actually deny access. */
        (void)chmod(dir, 0755);
        return false;
    }
    return true;
#endif
}
void test_walk_restore_dir(const char *dir, bool locked) {
#if defined(FCI_OS_WINDOWS)
    if (locked) {
        (void)test_walk_run_icacls(dir, "/remove:d", "*S-1-1-0");
    }
#else
    if (locked) {
        (void)chmod(dir, 0755);
    }
#endif
}
bool test_walk_make_deep_tree(const char *dir) {
    char path[FCI_MAX_PATH];
    int  n = snprintf(path, sizeof(path), "%s", dir);
    if (n <= 0 || (size_t)n >= sizeof(path)) {
        return false;
    }
    for (unsigned i = 0U; i < 70U; ++i) {
        size_t len = strlen(path);
        if (len + 3U >= sizeof(path)) {
            return false;
        }
        path[len] = '/';
        path[len + 1U] = 'd';
        path[len + 2U] = '\0';
    }
    /* Create the whole chain in one pass: calling fci_mkdir_p per prefix is
     * quadratic in filesystem round-trips and very slow on DrvFs/network FS. */
    if (fci_mkdir_p(path, NULL) != FCI_OK) {
        return false;
    }
    char leaf[FCI_MAX_PATH];
    if (fci_path_join(leaf, sizeof(leaf), path, "leaf.txt") != FCI_OK) {
        return false;
    }
    fci_err_t err;
    fci_err_clear(&err);
    return fci_write_file_atomic(leaf, "x", 1U, 0644U, &err) == FCI_OK;
}
bool test_walk_make_unwalkable(const char *dir, bool *locked_out) {
    *locked_out = test_walk_lock_dir(dir);
    if (*locked_out) {
        return true;
    }
    return test_walk_make_deep_tree(dir);
}
void sc_mt_buf_worker(void *arg) {
    sc_mt_buf_ctx_t *ctx = (sc_mt_buf_ctx_t *)arg;
    for (unsigned iter = 0U; iter < 160U; ++iter) {
        size_t idx = (size_t)(iter % (unsigned)ctx->file_count);
        fci_digest_t got, exp;
        bool hit = false;
        fci_statcache_hash_buffer_ex(ctx->sc, ctx->paths[idx],
                                     ctx->data[idx], 64U, NULL, &got, &hit);
        fci_blake3(ctx->data[idx], 64U, &exp);
        if (!fci_digest_eq(&got, &exp)) {
            ctx->errors = 1;
            return;
        }
    }
}
/* ---- Issue #223: CAS quarantine + self-healing ---- */
void test_cas_active_paths(const char *cdir, const fci_digest_t *key,
                                  char *obj_path, size_t obj_cap,
                                  char *meta_path, size_t meta_cap) {
    char hex[65];
    fci_digest_to_hex(key, hex);
    (void)snprintf(obj_path, obj_cap, "%s/objects/%.2s/%s.slz", cdir, hex, hex);
    (void)snprintf(meta_path, meta_cap, "%s/meta/%.2s/%s.json", cdir, hex, hex);
}
size_t test_quarantine_file_count(const char *cdir) {
    char qroot[FCI_MAX_PATH];
    if (fci_path_join(qroot, sizeof(qroot), cdir, "quarantine") != FCI_OK ||
        !fci_is_dir(qroot)) {
        return 0U;
    }
    fci_str_list_t files;
    memset(&files, 0, sizeof(files));
    if (fci_walk_files(qroot, false, &files, NULL) != FCI_OK) {
        fci_str_list_free(&files);
        return 0U;
    }
    size_t count = files.count;
    fci_str_list_free(&files);
    return count;
}
bool test_quarantine_file_contains(const char *cdir, const char *suffix,
                                          const char *needle) {
    char qroot[FCI_MAX_PATH];
    if (fci_path_join(qroot, sizeof(qroot), cdir, "quarantine") != FCI_OK ||
        !fci_is_dir(qroot)) {
        return false;
    }
    fci_str_list_t files;
    memset(&files, 0, sizeof(files));
    if (fci_walk_files(qroot, false, &files, NULL) != FCI_OK) {
        fci_str_list_free(&files);
        return false;
    }
    bool   found = false;
    size_t slen  = strlen(suffix);
    for (size_t i = 0U; i < files.count && !found; ++i) {
        const char *rel = files.paths[i];
        size_t      rlen = strlen(rel);
        if (rlen < slen || strcmp(rel + rlen - slen, suffix) != 0) {
            continue;
        }
        char full[FCI_MAX_PATH];
        if (fci_path_join(full, sizeof(full), qroot, rel) != FCI_OK) {
            continue;
        }
        uint8_t *data = NULL;
        size_t   len  = 0U;
        if (fci_read_file(full, 65536U, &data, &len, NULL) == FCI_OK && data != NULL) {
            if (strstr((const char *)data, needle) != NULL) {
                found = true;
            }
            free(data);
        }
    }
    fci_str_list_free(&files);
    return found;
}
size_t test_cas_make_meta_json(char *buf, size_t cap, int schema,
                                      bool has_archive, const char *blake_hex) {
    int n = snprintf(buf, cap,
                     "{\"schema\":%d,\"job_id\":\"q-job\",\"exit_code\":0,"
                     "\"duration_ns\":1,\"timestamp_ms\":1,\"has_archive\":%s,"
                     "\"archive_blake3\":\"%s\",\"archive_bytes\":%d,"
                     "\"logical_bytes\":%d,\"stdout_b64\":\"\",\"stderr_b64\":\"\"}",
                     schema, has_archive ? "true" : "false", blake_hex,
                     has_archive ? 1 : 0, has_archive ? 1 : 0);
    return (n > 0 && (size_t)n < cap) ? (size_t)n : 0U;
}
void test_cas_q_worker(void *arg) {
    test_cas_q_worker_t *w = (test_cas_q_worker_t *)arg;
    fci_err_t err;
    fci_err_clear(&err);
    w->ok = (fci_cas_quarantine_key(w->cas, w->key, w->reason, &err) == FCI_OK);
}
void frag_ping_srv_worker(void *arg) {
    frag_ping_srv_t *s = (frag_ping_srv_t *)arg;
#if defined(FCI_OS_WINDOWS)
    SOCKET c = accept(s->listen_fd, NULL, NULL);
    if (c == INVALID_SOCKET) {
        return;
    }
    char rbuf[512];
    (void)recv(c, rbuf, (int)sizeof(rbuf), 0);
    const char *p1 = "HT";
    const char *p2 = "TP/1.1 200 OK\r\nContent-Length: 2\r\n";
    const char *p3 = "\r\nok";
    (void)send(c, p1, (int)strlen(p1), 0);
    test_sleep_ms(15U);
    (void)send(c, p2, (int)strlen(p2), 0);
    test_sleep_ms(15U);
    (void)send(c, p3, (int)strlen(p3), 0);
    closesocket(c);
#else
    int c = accept(s->listen_fd, NULL, NULL);
    if (c < 0) {
        return;
    }
    char rbuf[512];
    (void)recv(c, rbuf, sizeof(rbuf), 0);
    const char *p1 = "HT";
    const char *p2 = "TP/1.1 200 OK\r\nContent-Length: 2\r\n";
    const char *p3 = "\r\nok";
    (void)send(c, p1, strlen(p1), 0);
    test_sleep_ms(15U);
    (void)send(c, p2, strlen(p2), 0);
    test_sleep_ms(15U);
    (void)send(c, p3, strlen(p3), 0);
    close(c);
#endif
    s->ok = 1;
}
void mt_init_once_worker(void *arg) {
    mt_init_ctx_t *ctx = (mt_init_ctx_t *)arg;
    const fci_cpu_caps_t *caps = fci_cpu_caps();
    if (caps == NULL || caps->logical_cpus == 0U) {
        ctx->bad = 1;
        return;
    }
    static const uint8_t msg[9] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    uint32_t crc = ~fci_c_crc32c(0xFFFFFFFFU, msg, sizeof(msg));
    if (crc != 0xE3069283U) {
        ctx->bad = 1;
    }
}
void test_dep_write_rel(const char *root, const char *rel, const char *body,
                               fci_err_t *err) {
    char path[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(path, sizeof(path), root, rel), FCI_OK);
    char dir[FCI_MAX_PATH];
    (void)snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash != NULL) {
        *slash = '\0';
        EXPECT_EQ_U64(fci_mkdir_p(dir, err), FCI_OK);
    }
    EXPECT_EQ_U64(fci_write_file_atomic(path, body, strlen(body), 0644U, err), FCI_OK);
}
void proc_leak_slow_worker(void *arg) {
    proc_leak_slow_t *a = (proc_leak_slow_t *)arg;
    if (a->delay_ms > 0U) {
        test_sleep_ms(a->delay_ms);
    }
    const char *argv[4] = {a->self_exe, "--proc-wait-file", a->ready_path, a->stop_path};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv       = argv;
    spec.argc       = 4U;
    /* Keep the blocker alive well past every fast-child deadline so a leaked
     * write end cannot be released by this child exiting on its own. */
    spec.timeout_ms = 90000U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_status_t st = fci_proc_run(&spec, &res, NULL);
    a->ok = (st == FCI_OK && !res.timed_out && res.exit_code == 0 &&
             res.stdout_buf != NULL && strstr(res.stdout_buf, "slow") != NULL);
    fci_proc_result_free(&res);
}
void proc_leak_fast_worker(void *arg) {
    proc_leak_fast_t *a = (proc_leak_fast_t *)arg;
    for (unsigned i = 0U; i < a->iters; ++i) {
        char tag[32];
        (void)snprintf(tag, sizeof(tag), "fast_%u_%u", a->tid, i);
        const char *argv[3] = {a->self_exe, "--proc-echo-tag", tag};
        fci_proc_spec_t spec;
        memset(&spec, 0, sizeof(spec));
        spec.argv       = argv;
        spec.argc       = 3U;
        /* Generous headroom: sanitizer/Fil-C process startup can exceed a
         * tight 5 s budget under four-way concurrent spawn pressure. */
        spec.timeout_ms = 20000U;
        fci_proc_result_t res;
        memset(&res, 0, sizeof(res));
        fci_status_t st = fci_proc_run(&spec, &res, NULL);
        bool stdout_match = (res.stdout_buf != NULL && strstr(res.stdout_buf, tag) != NULL);
        if (st == FCI_OK && !res.timed_out && res.exit_code == 0 && stdout_match) {
            a->ok_count++;
        } else {
            a->last_status       = (int)st;
            a->last_exit         = res.exit_code;
            a->last_timeout      = res.timed_out;
            a->last_stdout_match = stdout_match;
        }
        fci_proc_result_free(&res);
    }
}
void ka_read_req_hdrs(
#if defined(FCI_OS_WINDOWS)
    SOCKET c
#else
    int c
#endif
) {
    char   buf[2048];
    size_t got = 0U;
    while (got + 1U < sizeof(buf)) {
#if defined(FCI_OS_WINDOWS)
        int n = recv(c, buf + got, (int)(sizeof(buf) - 1U - got), 0);
#else
        ssize_t n = recv(c, buf + got, sizeof(buf) - 1U - got, 0);
#endif
        if (n <= 0) break;
        got += (size_t)n;
        buf[got] = '\0';
        if (strstr(buf, "\r\n\r\n") != NULL) break;
    }
}
void ka_trailing_srv_worker(void *arg) {
    ka_trailing_srv_t *s = (ka_trailing_srv_t *)arg;
#if defined(FCI_OS_WINDOWS)
    SOCKET c1 = accept(s->listen_fd, NULL, NULL);
    if (c1 == INVALID_SOCKET) return;
#else
    int c1 = accept(s->listen_fd, NULL, NULL);
    if (c1 < 0) return;
#endif
    s->accepted_count = 1U;
    ka_read_req_hdrs(c1);

    /* Reply with Content-Length == strlen(body1) + Connection: keep-alive,
     * followed immediately in the same segment by extraneous trailing bytes. */
    char resp1[512];
    int  r1n = snprintf(resp1, sizeof(resp1),
                        "HTTP/1.1 200 OK\r\n"
                        "Content-Length: %llu\r\n"
                        "Connection: keep-alive\r\n\r\n"
                        "%sTRAILING_DESYNC_BYTES",
                        (unsigned long long)strlen(s->body1), s->body1);
    if (r1n > 0 && (size_t)r1n < sizeof(resp1)) {
#if defined(FCI_OS_WINDOWS)
        (void)send(c1, resp1, r1n, 0);
#else
        (void)send(c1, resp1, (size_t)r1n, 0);
#endif
    }

    /* Keep c1 open while waiting for a fresh connection c2 (proving the client
     * discarded the desynced keep-alive socket instead of reusing c1). */
    bool got_c2 = false;
#if defined(FCI_OS_WINDOWS)
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(s->listen_fd, &rfds);
    struct timeval tv;
    tv.tv_sec  = 3;
    tv.tv_usec = 0;
    if (select(0, &rfds, NULL, NULL, &tv) > 0) {
        SOCKET c2 = accept(s->listen_fd, NULL, NULL);
        if (c2 != INVALID_SOCKET) {
            got_c2 = true;
            ka_read_req_hdrs(c2);
            char resp2[512];
            int  r2n = snprintf(resp2, sizeof(resp2),
                                "HTTP/1.1 200 OK\r\n"
                                "Content-Length: %llu\r\n"
                                "Connection: close\r\n\r\n%s",
                                (unsigned long long)strlen(s->body2), s->body2);
            if (r2n > 0 && (size_t)r2n < sizeof(resp2)) {
                (void)send(c2, resp2, r2n, 0);
            }
            closesocket(c2);
        }
    }
    closesocket(c1);
#else
    struct pollfd pfd;
    pfd.fd      = s->listen_fd;
    pfd.events  = POLLIN;
    pfd.revents = 0;
    if (poll(&pfd, 1, 3000) > 0) {
        int c2 = accept(s->listen_fd, NULL, NULL);
        if (c2 >= 0) {
            got_c2 = true;
            ka_read_req_hdrs(c2);
            char resp2[512];
            int  r2n = snprintf(resp2, sizeof(resp2),
                                "HTTP/1.1 200 OK\r\n"
                                "Content-Length: %llu\r\n"
                                "Connection: close\r\n\r\n%s",
                                (unsigned long long)strlen(s->body2), s->body2);
            if (r2n > 0 && (size_t)r2n < sizeof(resp2)) {
                (void)send(c2, resp2, (size_t)r2n, 0);
            }
            close(c2);
        }
    }
    close(c1);
#endif
    if (got_c2) {
        s->accepted_count = 2U;
    }
}
/* Test-side FCDM v3 structural validator matching the contract in
 * docs/CONTRACTS.md, used only to prove a rejected manifest was rewritten. */
bool test_fcdm_buffer_valid(const uint8_t *data, size_t len) {
    if (data == NULL || len < 88U || memcmp(data, "FCDM", 4U) != 0 ||
        fci_load_le32(data + 4U) != 3U) {
        return false;
    }
    uint32_t dirs  = fci_load_le32(data + 8U);
    uint32_t files = fci_load_le32(data + 12U);
    if (dirs > 1024U || files == 0U || files > 4096U) {
        return false;
    }
    static const uint8_t k_zero_crc[4] = {0U, 0U, 0U, 0U};
    uint32_t crc = fci_crc32c(data, 48U);
    crc = fci_crc32c_update(crc, k_zero_crc, 4U);
    crc = fci_crc32c_update(crc, data + 52U, len - 52U);
    if (crc != fci_load_le32(data + 48U)) {
        return false;
    }
    size_t off = 88U;
    for (uint32_t i = 0U; i < dirs; ++i) {
        if (len - off < 24U) {
            return false;
        }
        uint32_t plen = fci_load_le32(data + off);
        off += 24U;
        if (plen == 0U || plen >= FCI_MAX_PATH || (size_t)plen > len - off ||
            memchr(data + off, '\0', (size_t)plen) != NULL) {
            return false;
        }
        off += (size_t)plen;
    }
    for (uint32_t i = 0U; i < files; ++i) {
        if (len - off < 96U) {
            return false;
        }
        uint32_t plen = fci_load_le32(data + off);
        off += 96U;
        if (plen == 0U || plen >= FCI_MAX_PATH || (size_t)plen > len - off ||
            memchr(data + off, '\0', (size_t)plen) != NULL) {
            return false;
        }
        off += (size_t)plen;
    }
    return off == len;
}
void test_fcdm_fix_crc(uint8_t *data, size_t len) {
    if (data == NULL || len < 56U) {
        return;
    }
    static const uint8_t k_zero_crc[4] = {0U, 0U, 0U, 0U};
    uint32_t crc = fci_crc32c(data, 48U);
    crc = fci_crc32c_update(crc, k_zero_crc, 4U);
    crc = fci_crc32c_update(crc, data + 52U, len - 52U);
    fci_store_le32(data + 48U, crc);
}
bool test_fcdm_reject_case(const fci_ccache_opts_t *copts,
                                  const char *mpath, const char *obj,
                                  const char *const *argv, size_t argc,
                                  const uint8_t *mut, size_t mut_len) {
    fci_err_t err;
    fci_err_clear(&err);
    if (fci_write_file_atomic(mpath, mut, mut_len, 0644U, &err) != FCI_OK) {
        return false;
    }
    (void)fci_remove_file(obj);
    fci_ccache_stats_t st;
    if (fci_ccache_exec(copts, argv, argc, &st, &err) != FCI_OK ||
        st.exit_code != 0 || !st.cache_hit) {
        return false;
    }
    uint8_t *fresh = NULL;
    size_t   fresh_len = 0U;
    if (fci_read_file(mpath, 4U * 1024U * 1024U, &fresh, &fresh_len, &err) != FCI_OK ||
        fresh == NULL) {
        free(fresh);
        return false;
    }
    bool ok = test_fcdm_buffer_valid(fresh, fresh_len);
    free(fresh);
    return ok;
}
/* Corrupting FCDM v3 magic, version, counts, framing or CRC must invalidate
 * the direct-mode manifest and rewrite a valid one; a valid v3 manifest is
 * accepted and hits again. */
bool test_direct_manifest_crc_roundtrip(const fci_ccache_opts_t *copts,
                                               const char *cdir, const char *obj,
                                               const char *const *argv, size_t argc) {
    fci_err_t err;
    fci_err_clear(&err);
    char mdir[FCI_MAX_PATH], mpath[FCI_MAX_PATH];
    if (fci_path_join(mdir, sizeof(mdir), cdir, "manifests") != FCI_OK) return false;
    fci_str_list_t list;
    memset(&list, 0, sizeof(list));
    if (fci_walk_files(mdir, false, &list, &err) != FCI_OK || list.count == 0U) {
        fci_str_list_free(&list);
        return false;
    }
    if (fci_path_join(mpath, sizeof(mpath), mdir, list.paths[0]) != FCI_OK) {
        fci_str_list_free(&list);
        return false;
    }
    fci_str_list_free(&list);

    uint8_t *raw = NULL;
    size_t   raw_len = 0U;
    if (fci_read_file(mpath, 4U * 1024U * 1024U, &raw, &raw_len, &err) != FCI_OK ||
        raw == NULL || raw_len < 88U) {
        free(raw);
        return false;
    }
    /* New manifests carry FCDM v3 with CRC over the full record. */
    if (raw[0] != 'F' || raw[1] != 'C' || raw[2] != 'D' || raw[3] != 'M' ||
        raw[4] != 3U || raw[5] != 0U || raw[6] != 0U || raw[7] != 0U) {
        free(raw);
        return false;
    }
    if (!test_fcdm_buffer_valid(raw, raw_len)) {
        free(raw);
        return false;
    }
    free(raw);

    enum {
        FCDM_CASE_DIGEST_NO_CRC = 0,
        FCDM_CASE_MAGIC,
        FCDM_CASE_VERSION_OLD,
        FCDM_CASE_VERSION_FUTURE,
        FCDM_CASE_DIR_COUNT,
        FCDM_CASE_FILE_ZERO,
        FCDM_CASE_FILE_MAX,
        FCDM_CASE_TRUNCATED,
        FCDM_CASE_TRAILING,
        FCDM_CASE_COUNT
    };
    for (int c = 0; c < (int)FCDM_CASE_COUNT; ++c) {
        uint8_t *cur = NULL;
        size_t   cur_len = 0U;
        if (fci_read_file(mpath, 4U * 1024U * 1024U, &cur, &cur_len, &err) != FCI_OK ||
            cur == NULL || cur_len < 88U) {
            free(cur);
            return false;
        }
        if (c == (int)FCDM_CASE_TRUNCATED) {
            uint8_t *t = (uint8_t *)malloc(cur_len - 1U);
            if (t == NULL) {
                free(cur);
                return false;
            }
            memcpy(t, cur, cur_len - 1U);
            test_fcdm_fix_crc(t, cur_len - 1U);
            bool ok = test_fcdm_reject_case(copts, mpath, obj, argv, argc, t, cur_len - 1U);
            free(t);
            free(cur);
            if (!ok) return false;
            continue;
        }
        if (c == (int)FCDM_CASE_TRAILING) {
            uint8_t *t = (uint8_t *)malloc(cur_len + 1U);
            if (t == NULL) {
                free(cur);
                return false;
            }
            memcpy(t, cur, cur_len);
            t[cur_len] = 0xAAU;
            test_fcdm_fix_crc(t, cur_len + 1U);
            bool ok = test_fcdm_reject_case(copts, mpath, obj, argv, argc, t, cur_len + 1U);
            free(t);
            free(cur);
            if (!ok) return false;
            continue;
        }
        switch (c) {
            case FCDM_CASE_DIGEST_NO_CRC:
                /* Tamper combined_digest without updating the CRC. */
                cur[16] ^= 0xFFU;
                break;
            case FCDM_CASE_MAGIC:
                cur[0] = (uint8_t)'X';
                test_fcdm_fix_crc(cur, cur_len);
                break;
            case FCDM_CASE_VERSION_OLD:
                fci_store_le32(cur + 4U, 2U);
                test_fcdm_fix_crc(cur, cur_len);
                break;
            case FCDM_CASE_VERSION_FUTURE:
                fci_store_le32(cur + 4U, 4U);
                test_fcdm_fix_crc(cur, cur_len);
                break;
            case FCDM_CASE_DIR_COUNT:
                fci_store_le32(cur + 8U, 1025U);
                test_fcdm_fix_crc(cur, cur_len);
                break;
            case FCDM_CASE_FILE_ZERO:
                fci_store_le32(cur + 12U, 0U);
                test_fcdm_fix_crc(cur, cur_len);
                break;
            case FCDM_CASE_FILE_MAX:
                fci_store_le32(cur + 12U, 4097U);
                test_fcdm_fix_crc(cur, cur_len);
                break;
            default:
                break;
        }
        bool ok = test_fcdm_reject_case(copts, mpath, obj, argv, argc, cur, cur_len);
        free(cur);
        if (!ok) return false;
    }

    /* Valid rewritten manifest hits again without recompiling. */
    (void)fci_remove_file(obj);
    fci_ccache_stats_t st;
    if (fci_ccache_exec(copts, argv, argc, &st, &err) != FCI_OK ||
        st.exit_code != 0 || !st.cache_hit) {
        return false;
    }
    return true;
}
void cond_wake_thread(void *arg) {
    cond_wake_arg_t *a = (cond_wake_arg_t *)arg;
    fci_sleep_ms(20U);
    fci_mutex_lock(a->mu);
    a->ready = true;
    fci_cond_signal(a->cv);
    fci_mutex_unlock(a->mu);
}
#if (!defined(FCI_OS_WINDOWS))
void test_file_lock_worker(void *arg) {
    test_file_lock_arg_t *a = (test_file_lock_arg_t *)arg;
    fci_file_lock_t lk;
    memset(&lk, 0, sizeof(lk));
    if (!fci_file_lock_acquire(a->path, &lk)) {
        return;
    }
    fci_mutex_lock(a->mu);
    a->acquired = 1;
    fci_mutex_unlock(a->mu);
    fci_file_lock_release(&lk);
}
#endif

/* ---- Issue #224: native Prometheus & OpenTelemetry-friendly metrics export ---- */
JsonValue *metrics_test_obj(JsonValue *obj, const char *key) {
    JsonValue *v = NULL;
    if (obj == NULL || json_obj_get(obj, key, &v) != JSON_OK) return NULL;
    return v;
}
bool metrics_test_json_string_eq(JsonValue *v, const char *expect) {
    const char *s = NULL;
    uint32_t    slen = 0U;
    if (v == NULL || json_get_string(v, &s, &slen) != JSON_OK) return false;
    size_t elen = strlen(expect);
    return (size_t)slen == elen && memcmp(s, expect, elen) == 0;
}
JsonValue *metrics_test_find_metric(JsonValue *metrics, const char *name) {
    uint32_t count = 0U;
    if (metrics == NULL || json_get_arr_len(metrics, &count) != JSON_OK) return NULL;
    for (uint32_t i = 0U; i < count; ++i) {
        JsonValue *m = NULL;
        if (json_arr_get(metrics, i, &m) != JSON_OK) continue;
        if (metrics_test_json_string_eq(metrics_test_obj(m, "name"), name)) return m;
    }
    return NULL;
}
bool metrics_test_otel_as_int(JsonValue *metric, bool gauge, const char *expect) {
    if (metric == NULL) return false;
    JsonValue *box = metrics_test_obj(metric, gauge ? "gauge" : "sum");
    if (box == NULL) return false;
    /* Exactly one of sum/gauge must be present. */
    if (metrics_test_obj(metric, gauge ? "sum" : "gauge") != NULL) return false;
    JsonValue *dps = metrics_test_obj(box, "dataPoints");
    JsonValue *dp  = NULL;
    if (dps == NULL || json_arr_get(dps, 0U, &dp) != JSON_OK) return false;
    return metrics_test_json_string_eq(metrics_test_obj(dp, "asInt"), expect);
}
bool metrics_test_otel_unit(JsonValue *metric, const char *expect) {
    return metric != NULL && metrics_test_json_string_eq(metrics_test_obj(metric, "unit"), expect);
}
bool metrics_test_otel_attr(JsonValue *attrs, const char *key, const char *expect) {
    uint32_t count = 0U;
    if (attrs == NULL || json_get_arr_len(attrs, &count) != JSON_OK) return false;
    for (uint32_t i = 0U; i < count; ++i) {
        JsonValue *attr = NULL;
        if (json_arr_get(attrs, i, &attr) != JSON_OK) continue;
        if (!metrics_test_json_string_eq(metrics_test_obj(attr, "key"), key)) continue;
        JsonValue *val = metrics_test_obj(attr, "value");
        if (metrics_test_json_string_eq(metrics_test_obj(val, "stringValue"), expect)) {
            return true;
        }
    }
    return false;
}
#if (defined(FASTCI_TEST_BIN))
void metrics_test_prom_escape(const char *s, char *out, size_t cap) {
    if (cap == 0U) return;
    size_t n = 0U;
    out[0] = '\0';
    for (const unsigned char *p = (const unsigned char *)s; p != NULL && *p != '\0'; ++p) {
        const char *rep = NULL;
        char single[2];
        single[0] = (char)*p;
        single[1] = '\0';
        if (*p == '\\') rep = "\\\\";
        else if (*p == '"') rep = "\\\"";
        else if (*p == '\n') rep = "\\n";
        else if (*p < 0x20U || *p == 0x7FU) rep = " ";
        else rep = single;
        size_t rl = strlen(rep);
        if (n + rl >= cap) break;
        memcpy(out + n, rep, rl);
        n += rl;
        out[n] = '\0';
    }
}
#endif

#if (defined(FASTCI_TEST_BIN))
bool metrics_test_prom_line(const char *text, const char *name,
                                   const char *esc_label, const char *esc_reason,
                                   const char *value) {
    char line[4096];
    int  n;
    if (esc_reason != NULL) {
        n = snprintf(line, sizeof(line), "%s{cache_dir=\"%s\",reason=\"%s\"} %s\n",
                     name, esc_label, esc_reason, value);
    } else {
        n = snprintf(line, sizeof(line), "%s{cache_dir=\"%s\"} %s\n",
                     name, esc_label, value);
    }
    return n > 0 && (size_t)n < sizeof(line) && strstr(text, line) != NULL;
}
#endif

#if (defined(FASTCI_TEST_BIN))
bool metrics_test_run_cli(const char *const *argv, size_t argc,
                                 fci_proc_result_t *res, fci_err_t *err) {
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = argc;
    spec.timeout_ms       = 30000U;
    spec.max_output_bytes = 1024U * 1024U;
    memset(res, 0, sizeof(*res));
    return fci_proc_run(&spec, res, err) == FCI_OK && !res->timed_out;
}
#endif

bool test_fcia_visit_cb(const char *rel_path, const uint8_t *data,
                               size_t len, void *ctx) {
    fcia_visit_ctx_t *v = (fcia_visit_ctx_t *)ctx;
    v->count++;
    v->bytes += len;
    if (rel_path != NULL && strcmp(rel_path, "src/a.c") == 0 &&
        len == 7U && data != NULL && memcmp(data, "int a;\n", 7U) == 0) {
        v->saw_a = true;
    }
    return true;
}
bool test_fcia_visit_rejects(const uint8_t *buf, size_t len) {
    fcia_visit_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    fci_err_t err;
    fci_err_clear(&err);
    return fci_dist_archive_visit(buf, len, FCI_DIST_ARCHIVE_MAX_BYTES,
                                  test_fcia_visit_cb, &ctx, &err) != FCI_OK;
}
void init_test_root(char *root, size_t cap, const char *tag) {
    (void)snprintf(root, cap, ".fastci_t_init_%s_%llu", tag,
                   (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);
}
void init_test_write(const char *root, const char *rel, const char *body) {
    char path[FCI_MAX_PATH];
    char dir[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(path, sizeof(path), root, rel), FCI_OK);
    (void)snprintf(dir, sizeof(dir), "%s", path);
    char *ls = strrchr(dir, '/');
    char *bs = strrchr(dir, '\\');
    char *slash = (bs != NULL && (ls == NULL || bs > ls)) ? bs : ls;
    fci_err_t err;
    fci_err_clear(&err);
    if (slash != NULL) {
        *slash = '\0';
        EXPECT_EQ_U64(fci_mkdir_p(dir, &err), FCI_OK);
    }
    EXPECT_EQ_U64(fci_write_file_atomic(path, body, strlen(body), 0644U, &err), FCI_OK);
}
char *init_test_read(const char *path, size_t *len_out) {
    uint8_t *data = NULL;
    size_t   len  = 0U;
    fci_err_t err;
    fci_err_clear(&err);
    if (fci_read_file(path, 8U * 1024U * 1024U, &data, &len, &err) != FCI_OK) {
        free(data);
        return NULL;
    }
    if (len_out != NULL) *len_out = len;
    return (char *)data;
}
JsonValue *init_test_find_step(JsonValue *root, const char *id) {
    JsonValue *steps = NULL;
    if (root == NULL || json_obj_get(root, "steps", &steps) != JSON_OK ||
        !json_is_array(steps)) {
        return NULL;
    }
    uint32_t n = 0U;
    if (json_get_arr_len(steps, &n) != JSON_OK) return NULL;
    for (uint32_t i = 0U; i < n; ++i) {
        JsonValue *item = NULL;
        JsonValue *idv = NULL;
        const char *s = NULL;
        uint32_t    sl = 0U;
        if (json_arr_get(steps, i, &item) != JSON_OK) continue;
        if (json_obj_get(item, "id", &idv) != JSON_OK) continue;
        if (json_get_string(idv, &s, &sl) != JSON_OK) continue;
        if (strlen(id) == (size_t)sl && memcmp(s, id, (size_t)sl) == 0) return item;
    }
    return NULL;
}
int init_test_find_step_index(const fci_init_report_t *r, const char *id) {
    for (size_t i = 0U; i < r->step_count; ++i) {
        if (r->steps[i].id != NULL && strcmp(r->steps[i].id, id) == 0) return (int)i;
    }
    return -1;
}
bool init_test_job_has_item(const char *const *items, size_t count,
                                   const char *needle) {
    for (size_t i = 0U; i < count; ++i) {
        if (items[i] != NULL && strcmp(items[i], needle) == 0) return true;
    }
    return false;
}
/* True when at least one non-exclusion job input matches `rel_path`. */
bool init_test_job_matches_path(const fci_job_t *j, const char *rel_path) {
    for (size_t i = 0U; i < j->inputs_count; ++i) {
        const char *pat = j->inputs[i];
        if (pat == NULL || pat[0] == '!') continue;
        if (strcmp(pat, rel_path) == 0 || fci_glob_match(pat, rel_path)) return true;
    }
    return false;
}
bool init_test_json_bool(JsonValue *obj, const char *key, bool *out) {
    JsonValue *v = NULL;
    if (obj == NULL || json_obj_get(obj, key, &v) != JSON_OK) return false;
    return json_get_bool(v, out) == JSON_OK;
}
int init_test_cli(const char *const *argv, size_t argc,
                         char **out_buf, size_t *out_len,
                         char **err_buf, size_t *err_len) {
    if (out_buf != NULL) *out_buf = NULL;
    if (out_len != NULL) *out_len = 0U;
    if (err_buf != NULL) *err_buf = NULL;
    if (err_len != NULL) *err_len = 0U;
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv      = argv;
    spec.argc      = argc;
    spec.timeout_ms = 60000U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    if (fci_proc_run(&spec, &res, NULL) != FCI_OK) {
        fci_proc_result_free(&res);
        return -999;
    }
    if (out_buf != NULL) {
        size_t n = (res.stdout_buf != NULL) ? res.stdout_len : 0U;
        char *copy = (char *)malloc(n + 1U);
        if (copy == NULL) {
            fci_proc_result_free(&res);
            return -998;
        }
        if (n > 0U) memcpy(copy, res.stdout_buf, n);
        copy[n] = '\0';
        *out_buf = copy;
        if (out_len != NULL) *out_len = n;
    }
    if (err_buf != NULL) {
        size_t n = (res.stderr_buf != NULL) ? res.stderr_len : 0U;
        char *copy = (char *)malloc(n + 1U);
        if (copy == NULL) {
            free(out_buf != NULL ? *out_buf : NULL);
            if (out_buf != NULL) *out_buf = NULL;
            fci_proc_result_free(&res);
            return -998;
        }
        if (n > 0U) memcpy(copy, res.stderr_buf, n);
        copy[n] = '\0';
        *err_buf = copy;
        if (err_len != NULL) *err_len = n;
    }
    int rc = res.exit_code;
    fci_proc_result_free(&res);
    return rc;
}
/* Regression: generated globs must match files whose extension, directory or
 * nested build-file casing differs from the canonical lowercase spelling
 * (for example main.C, App.TSX under Src/, or a lowercase nested
 * cmakelists.txt), because glob matching is case-sensitive. */
bool init_test_job_env_equals(const fci_job_t *j, const char *key,
                                     const char *expected) {
    for (size_t i = 0U; i < j->env_count; ++i) {
        if (j->env[i].key != NULL && strcmp(j->env[i].key, key) == 0) {
            return j->env[i].val != NULL && strcmp(j->env[i].val, expected) == 0;
        }
    }
    return false;
}
bool test_rb_reader_fill(test_rb_reader_t *r) {
    if (r->pos < r->len) return true;
    r->pos = 0U;
    r->len = 0U;
    int64_t n = 0;
    if (fci_sock_recv_some_deadline(r->s, r->buf, sizeof(r->buf), r->deadline_ns, &n) !=
            FCI_NET_IO_OK ||
        n <= 0) {
        return false;
    }
    r->len = (size_t)n;
    return true;
}
bool test_rb_reader_line(test_rb_reader_t *r, char *line, size_t cap, size_t *len_out) {
    if (cap < 2U) return false;
    size_t n = 0U;
    for (;;) {
        if (r->pos == r->len && !test_rb_reader_fill(r)) return false;
        uint8_t ch = r->buf[r->pos++];
        if (ch == '\n') {
            if (n == 0U || line[n - 1U] != '\r') return false;
            n--;
            line[n] = '\0';
            if (len_out != NULL) *len_out = n;
            return true;
        }
        if (n + 1U >= cap) return false;
        line[n++] = (char)ch;
    }
}
bool test_rb_reader_exact(test_rb_reader_t *r, uint8_t *out, size_t n) {
    size_t got = 0U;
    while (got < n) {
        if (r->pos == r->len && !test_rb_reader_fill(r)) return false;
        size_t avail = r->len - r->pos;
        size_t take  = n - got;
        if (take > avail) take = avail;
        memcpy(out + got, r->buf + r->pos, take);
        r->pos += take;
        got    += take;
    }
    return true;
}
bool test_rb_send(fci_sock_t s, const void *data, size_t len) {
    if (len == 0U) return true;
    uint64_t deadline = fci_now_ns() + 3000ULL * 1000000ULL;
    return fci_sock_send_all_deadline(s, (const uint8_t *)data, len, deadline) == FCI_NET_IO_OK;
}
fci_sock_t test_rb_accept(fci_sock_t listen_fd, volatile int *stop_flag) {
    for (;;) {
        if (stop_flag != NULL && *stop_flag) return FCI_INVALID_SOCK;
        uint64_t slice = fci_now_ns() + 50ULL * 1000000ULL;
        int      wr    = fci_sock_wait_ready(listen_fd, false, slice);
        if (wr < 0) return FCI_INVALID_SOCK;
        if (wr == 0) continue;
        struct sockaddr_storage ss;
#if defined(FCI_OS_WINDOWS)
        int slen = (int)sizeof(ss);
#else
        socklen_t slen = (socklen_t)sizeof(ss);
#endif
        fci_sock_t c = accept(listen_fd, (struct sockaddr *)&ss, &slen);
        if (c == FCI_INVALID_SOCK) {
            if (stop_flag != NULL && *stop_flag) return FCI_INVALID_SOCK;
            continue;
        }
        (void)fci_sock_set_nonblock(c, false);
        fci_sock_set_nodelay(c);
        fci_sock_set_timeouts(c, 2000U);
        return c;
    }
}
bool test_rb_listener_open(fci_sock_t *fd_out, uint16_t *port_out) {
    test_trickle_srv_t tmp;
    memset(&tmp, 0, sizeof(tmp));
    if (!test_trickle_listener_open(&tmp, port_out)) return false;
    if (!fci_sock_set_nonblock(tmp.listen_sock, true)) {
        fci_sock_close(tmp.listen_sock);
        return false;
    }
    *fd_out = tmp.listen_sock;
    return true;
}
size_t test_rb_fill_payload(uint8_t *buf, size_t len, uint32_t seed) {
    uint32_t st = (seed == 0U) ? 1U : seed;
    for (size_t i = 0U; i < len; ++i) {
        st ^= st << 13U;
        st ^= st >> 17U;
        st ^= st << 5U;
        buf[i] = (uint8_t)(st & 0xFFU);
    }
    if (len >= 8U) {
        buf[0] = 0U;
        buf[1] = '\r';
        buf[2] = '\n';
        buf[3] = 0xFFU;
        buf[len / 2U] = 0U;
        buf[len - 1U] = '\n';
    }
    return len;
}
void test_rb_redis_log_key(test_rb_redis_t *srv, const char *key, size_t klen) {
    int idx = srv->key_count;
    if (idx < 0 || idx >= 64) return;
    size_t copy = (klen < sizeof(srv->keys[0]) - 1U) ? klen : (sizeof(srv->keys[0]) - 1U);
    memcpy(srv->keys[idx], key, copy);
    srv->keys[idx][copy] = '\0';
    srv->key_count = idx + 1;
}
bool test_rb_redis_prefix_ok(test_rb_redis_t *srv, const char *key, size_t klen) {
    if (srv->expected_prefix[0] == '\0') return true;
    size_t plen = strlen(srv->expected_prefix);
    return klen > plen && memcmp(key, srv->expected_prefix, plen) == 0 && key[plen] == '/';
}
int test_rb_redis_find(test_rb_redis_t *srv, const char *key, size_t klen) {
    for (int i = 0; i < TEST_RB_MAX_KV; ++i) {
        if (srv->kv[i].used && strlen(srv->kv[i].key) == klen &&
            memcmp(srv->kv[i].key, key, klen) == 0) {
            return i;
        }
    }
    return -1;
}
bool test_rb_redis_store(test_rb_redis_t *srv, const char *key, size_t klen,
                                const uint8_t *val, size_t vlen) {
    if (klen == 0U || klen >= sizeof(srv->kv[0].key)) return false;
    int idx = test_rb_redis_find(srv, key, klen);
    if (idx < 0) {
        for (int i = 0; i < TEST_RB_MAX_KV; ++i) {
            if (!srv->kv[i].used) {
                idx = i;
                break;
            }
        }
    }
    if (idx < 0) return false;
    uint8_t *copy = NULL;
    if (vlen > 0U) {
        copy = (uint8_t *)malloc(vlen);
        if (copy == NULL) return false;
        memcpy(copy, val, vlen);
    }
    free(srv->kv[idx].data);
    srv->kv[idx].data = copy;
    srv->kv[idx].len  = vlen;
    memcpy(srv->kv[idx].key, key, klen);
    srv->kv[idx].key[klen] = '\0';
    srv->kv[idx].used = true;
    return true;
}
bool test_rb_redis_del(test_rb_redis_t *srv, const char *key, size_t klen) {
    int idx = test_rb_redis_find(srv, key, klen);
    if (idx < 0) return false;
    free(srv->kv[idx].data);
    srv->kv[idx].data = NULL;
    srv->kv[idx].len  = 0U;
    srv->kv[idx].used = false;
    srv->kv[idx].key[0] = '\0';
    return true;
}
void test_rb_redis_reply_bulk(fci_sock_t s, const uint8_t *data, size_t len) {
    char hdr[64];
    int  n = snprintf(hdr, sizeof(hdr), "$%llu\r\n", (unsigned long long)len);
    if (n <= 0 || (size_t)n >= sizeof(hdr)) return;
    (void)test_rb_send(s, hdr, (size_t)n);
    if (len > 0U) (void)test_rb_send(s, data, len);
    (void)test_rb_send(s, "\r\n", 2U);
}
bool test_rb_redis_read_cmd(test_rb_reader_t *r, char **args, size_t *lens,
                                   int *argc_out) {
    char   line[64];
    size_t llen = 0U;
    if (!test_rb_reader_line(r, line, sizeof(line), &llen)) return false;
    if (llen < 2U || line[0] != '*') return false;
    char *end = NULL;
    unsigned long count = strtoul(line + 1, &end, 10);
    if (end == NULL || *end != '\0' || count < 1UL || count > 4UL) return false;
    for (unsigned long i = 0UL; i < count; ++i) {
        char   hdr[64];
        size_t hl = 0U;
        if (!test_rb_reader_line(r, hdr, sizeof(hdr), &hl) || hl < 2U || hdr[0] != '$') {
            for (unsigned long j = 0UL; j < i; ++j) free(args[j]);
            return false;
        }
        unsigned long long blen = strtoull(hdr + 1, &end, 10);
        if (end == NULL || *end != '\0' || blen > 8ULL * 1024ULL * 1024ULL) {
            for (unsigned long j = 0UL; j < i; ++j) free(args[j]);
            return false;
        }
        char *a = (char *)malloc((size_t)blen + 1U);
        if (a == NULL) {
            for (unsigned long j = 0UL; j < i; ++j) free(args[j]);
            return false;
        }
        if (!test_rb_reader_exact(r, (uint8_t *)a, (size_t)blen)) {
            free(a);
            for (unsigned long j = 0UL; j < i; ++j) free(args[j]);
            return false;
        }
        uint8_t crlf[2];
        if (!test_rb_reader_exact(r, crlf, 2U) || crlf[0] != '\r' || crlf[1] != '\n') {
            free(a);
            for (unsigned long j = 0UL; j < i; ++j) free(args[j]);
            return false;
        }
        a[blen] = '\0';
        args[i] = a;
        lens[i] = (size_t)blen;
    }
    *argc_out = (int)count;
    return true;
}
void test_rb_redis_thread(void *arg) {
    test_rb_redis_t *srv = (test_rb_redis_t *)arg;
    srv->ready = 1;
    while (!srv->stop) {
        fci_sock_t c = test_rb_accept(srv->listen_sock, &srv->stop);
        if (c == FCI_INVALID_SOCK) {
            if (srv->stop) break;
            continue;
        }
        srv->connections++;
        bool authed = !srv->require_auth;
        test_rb_reader_t r;
        memset(&r, 0, sizeof(r));
        r.s = c;
        for (;;) {
            r.deadline_ns = fci_now_ns() + 3000ULL * 1000000ULL;
            char  *args[4] = {NULL, NULL, NULL, NULL};
            size_t lens[4] = {0U, 0U, 0U, 0U};
            int    argc = 0;
            if (!test_rb_redis_read_cmd(&r, args, lens, &argc)) break;
            const char *cmd = args[0];
            bool        close_conn = false;
            if (strcmp(cmd, "AUTH") == 0) {
                const char *user = (argc == 3) ? args[1] : "";
                const char *pass = (argc == 3) ? args[2] : ((argc == 2) ? args[1] : "");
                srv->auths++;
                bool ok = (argc == 2 || argc == 3) &&
                          (srv->require_user[0] == '\0' || strcmp(user, srv->require_user) == 0) &&
                          strcmp(pass, srv->require_pass) == 0;
                if (ok) {
                    authed = true;
                    (void)test_rb_send(c, "+OK\r\n", 5U);
                } else {
                    srv->auth_failures++;
                    (void)test_rb_send(c, "-WRONGPASS invalid username-password pair\r\n",
                                       sizeof("-WRONGPASS invalid username-password pair\r\n") - 1U);
                }
            } else if (!authed) {
                (void)test_rb_send(c, "-NOAUTH Authentication required.\r\n",
                                   sizeof("-NOAUTH Authentication required.\r\n") - 1U);
            } else if (srv->hang_once) {
                srv->hang_once = 0;
                for (int i = 0; i < argc; ++i) free(args[i]);
                fci_sleep_ms(450U);
                break;
            } else if (strcmp(cmd, "PING") == 0) {
                srv->pings++;
                if (srv->error_mode) {
                    srv->server_errors++;
                    (void)test_rb_send(c, "-ERR simulated failure\r\n", 24U);
                } else {
                    (void)test_rb_send(c, "+PONG\r\n", 7U);
                }
            } else if (strcmp(cmd, "GET") == 0 && argc == 2) {
                srv->gets++;
                test_rb_redis_log_key(srv, args[1], lens[1]);
                if (!test_rb_redis_prefix_ok(srv, args[1], lens[1])) srv->bad_prefix++;
                if (srv->error_mode) {
                    srv->server_errors++;
                    (void)test_rb_send(c, "-ERR simulated failure\r\n", 24U);
                } else if (srv->oversize_once) {
                    srv->oversize_once = 0;
                    char hdr[64];
                    int  hn = snprintf(hdr, sizeof(hdr), "$%llu\r\n",
                                       (unsigned long long)srv->oversize_len);
                    if (hn > 0 && (size_t)hn < sizeof(hdr)) {
                        (void)test_rb_send(c, hdr, (size_t)hn);
                    }
                    close_conn = true;
                } else {
                    int idx = test_rb_redis_find(srv, args[1], lens[1]);
                    if (idx < 0) {
                        (void)test_rb_send(c, "$-1\r\n", 5U);
                    } else {
                        test_rb_redis_reply_bulk(c, srv->kv[idx].data, srv->kv[idx].len);
                    }
                }
            } else if (strcmp(cmd, "SET") == 0 && argc == 3) {
                srv->sets++;
                test_rb_redis_log_key(srv, args[1], lens[1]);
                if (!test_rb_redis_prefix_ok(srv, args[1], lens[1])) srv->bad_prefix++;
                if (srv->error_mode) {
                    srv->server_errors++;
                    (void)test_rb_send(c, "-ERR simulated failure\r\n", 24U);
                } else if (!test_rb_redis_store(srv, args[1], lens[1],
                                                (const uint8_t *)args[2], lens[2])) {
                    (void)test_rb_send(c, "-ERR store full\r\n", 17U);
                } else {
                    (void)test_rb_send(c, "+OK\r\n", 5U);
                }
            } else if (strcmp(cmd, "EXISTS") == 0 && argc == 2) {
                srv->exists_cmds++;
                test_rb_redis_log_key(srv, args[1], lens[1]);
                if (!test_rb_redis_prefix_ok(srv, args[1], lens[1])) srv->bad_prefix++;
                if (srv->error_mode) {
                    srv->server_errors++;
                    (void)test_rb_send(c, "-ERR simulated failure\r\n", 24U);
                } else if (test_rb_redis_find(srv, args[1], lens[1]) >= 0) {
                    (void)test_rb_send(c, ":1\r\n", 4U);
                } else {
                    (void)test_rb_send(c, ":0\r\n", 4U);
                }
            } else if (strcmp(cmd, "DEL") == 0 && argc == 2) {
                srv->del_cmds++;
                test_rb_redis_log_key(srv, args[1], lens[1]);
                if (!test_rb_redis_prefix_ok(srv, args[1], lens[1])) srv->bad_prefix++;
                if (srv->error_mode) {
                    srv->server_errors++;
                    (void)test_rb_send(c, "-ERR simulated failure\r\n", 24U);
                } else if (test_rb_redis_del(srv, args[1], lens[1])) {
                    (void)test_rb_send(c, ":1\r\n", 4U);
                } else {
                    (void)test_rb_send(c, ":0\r\n", 4U);
                }
            } else {
                (void)test_rb_send(c, "-ERR unknown command\r\n", 22U);
            }
            for (int i = 0; i < argc; ++i) free(args[i]);
            if (close_conn) break;
        }
        fci_sock_close(c);
    }
    for (int i = 0; i < TEST_RB_MAX_KV; ++i) {
        free(srv->kv[i].data);
        srv->kv[i].data = NULL;
    }
}
/* ---- Mock S3-compatible HTTP gateway ---- */
void test_rb_copy_str(char *dst, size_t cap, const char *src) {
    if (cap == 0U) return;
    size_t n = (src != NULL) ? strlen(src) : 0U;
    if (n >= cap) n = cap - 1U;
    if (n > 0U) memcpy(dst, src, n);
    dst[n] = '\0';
}
int test_rb_s3_log(test_rb_s3_t *srv, const char *method, const char *path,
                          const char *auth, const char *b3, const char *mac) {
    int idx = srv->log_count;
    if (idx < 0 || idx >= 64) return -1;
    test_rb_copy_str(srv->log[idx].method, sizeof(srv->log[idx].method), method);
    test_rb_copy_str(srv->log[idx].path, sizeof(srv->log[idx].path), path);
    test_rb_copy_str(srv->log[idx].auth, sizeof(srv->log[idx].auth), auth);
    test_rb_copy_str(srv->log[idx].blake3, sizeof(srv->log[idx].blake3), b3);
    test_rb_copy_str(srv->log[idx].mac, sizeof(srv->log[idx].mac), mac);
    srv->log[idx].status = 0;
    srv->log_count = idx + 1;
    return idx;
}
void test_rb_s3_set_status(test_rb_s3_t *srv, int idx, int status) {
    if (idx >= 0 && idx < srv->log_count) srv->log[idx].status = status;
}
int test_rb_s3_find(test_rb_s3_t *srv, const char *path) {
    for (int i = 0; i < TEST_RB_MAX_OBJ; ++i) {
        if (srv->objs[i].used && strcmp(srv->objs[i].path, path) == 0) return i;
    }
    return -1;
}
bool test_rb_s3_store(test_rb_s3_t *srv, const char *path, const uint8_t *data,
                             size_t len, const char *b3, const char *mac) {
    if (strlen(path) >= sizeof(srv->objs[0].path)) return false;
    int idx = test_rb_s3_find(srv, path);
    if (idx < 0) {
        for (int i = 0; i < TEST_RB_MAX_OBJ; ++i) {
            if (!srv->objs[i].used) {
                idx = i;
                break;
            }
        }
    }
    if (idx < 0) return false;
    uint8_t *copy = NULL;
    if (len > 0U) {
        copy = (uint8_t *)malloc(len);
        if (copy == NULL) return false;
        memcpy(copy, data, len);
    }
    free(srv->objs[idx].data);
    srv->objs[idx].data = copy;
    srv->objs[idx].len  = len;
    test_rb_copy_str(srv->objs[idx].path, sizeof(srv->objs[idx].path), path);
    test_rb_copy_str(srv->objs[idx].blake3, sizeof(srv->objs[idx].blake3), b3);
    test_rb_copy_str(srv->objs[idx].mac, sizeof(srv->objs[idx].mac), mac);
    srv->objs[idx].used = true;
    return true;
}
bool test_rb_s3_del(test_rb_s3_t *srv, const char *path) {
    int idx = test_rb_s3_find(srv, path);
    if (idx < 0) return false;
    free(srv->objs[idx].data);
    srv->objs[idx].data = NULL;
    srv->objs[idx].len  = 0U;
    srv->objs[idx].used = false;
    srv->objs[idx].path[0] = '\0';
    return true;
}
bool test_rb_s3_is_bucket_path(const char *path) {
    if (path[0] != '/' || path[1] == '\0') return false;
    size_t slashes = 0U;
    for (const char *p = path; *p != '\0'; ++p) {
        if (*p == '/') slashes++;
    }
    return slashes == 1U;
}
void test_rb_s3_respond(fci_sock_t c, int status, const char *reason,
                               const uint8_t *body, size_t len, bool send_body,
                               const char *b3, const char *mac) {
    char   hdr[1024];
    size_t pos = 0U;
    int    w   = snprintf(hdr + pos, sizeof(hdr) - pos,
                          "HTTP/1.1 %d %s\r\nContent-Length: %llu\r\nConnection: close\r\n",
                          status, reason, (unsigned long long)len);
    if (w <= 0 || (size_t)w >= sizeof(hdr) - pos) return;
    pos += (size_t)w;
    if (b3 != NULL && b3[0] != '\0') {
        w = snprintf(hdr + pos, sizeof(hdr) - pos, "X-FastCi-Blake3: %s\r\n", b3);
        if (w <= 0 || (size_t)w >= sizeof(hdr) - pos) return;
        pos += (size_t)w;
    }
    if (mac != NULL && mac[0] != '\0') {
        w = snprintf(hdr + pos, sizeof(hdr) - pos, "X-FastCi-Action-Mac: %s\r\n", mac);
        if (w <= 0 || (size_t)w >= sizeof(hdr) - pos) return;
        pos += (size_t)w;
    }
    w = snprintf(hdr + pos, sizeof(hdr) - pos, "\r\n");
    if (w <= 0 || (size_t)w >= sizeof(hdr)) return;
    pos += (size_t)w;
    (void)test_rb_send(c, hdr, pos);
    if (send_body && len > 0U && body != NULL) (void)test_rb_send(c, body, len);
}
void test_rb_s3_handle(test_rb_s3_t *srv, fci_sock_t c) {
    test_rb_reader_t r;
    memset(&r, 0, sizeof(r));
    r.s           = c;
    r.deadline_ns = fci_now_ns() + 4000ULL * 1000000ULL;

    char   line[1024];
    size_t llen = 0U;
    if (!test_rb_reader_line(&r, line, sizeof(line), &llen)) return;
    char *sp1 = strchr(line, ' ');
    if (sp1 == NULL) return;
    *sp1++ = '\0';
    char *sp2 = strchr(sp1, ' ');
    if (sp2 == NULL) return;
    *sp2 = '\0';
    char method[16], path[512];
    test_rb_copy_str(method, sizeof(method), line);
    test_rb_copy_str(path, sizeof(path), sp1);

    size_t content_length = 0U;
    bool   have_cl = false;
    char   auth[256];
    char   b3[65];
    char   mac[65];
    auth[0] = '\0';
    b3[0]   = '\0';
    mac[0]  = '\0';
    for (;;) {
        char   hline[1024];
        size_t hl = 0U;
        if (!test_rb_reader_line(&r, hline, sizeof(hline), &hl)) return;
        if (hl == 0U) break;
        char *colon = strchr(hline, ':');
        if (colon == NULL) return;
        *colon++ = '\0';
        while (*colon == ' ' || *colon == '\t') colon++;
        char *vend = colon + strlen(colon);
        while (vend > colon && (vend[-1] == ' ' || vend[-1] == '\t')) *--vend = '\0';
        size_t nlen = strlen(hline);
        if (nlen == 14U && test_http_ieq_n(hline, "content-length", 14U)) {
            if (colon[0] == '\0') return;
            uint64_t cl = 0U;
            for (const char *p = colon; *p != '\0'; ++p) {
                unsigned char uc = (unsigned char)*p;
                if (uc < '0' || uc > '9') return;
                cl = cl * 10U + (uint64_t)(uc - (unsigned char)'0');
                if (cl > 16ULL * 1024ULL * 1024ULL) return;
            }
            content_length = (size_t)cl;
            have_cl = true;
        } else if (nlen == 13U && test_http_ieq_n(hline, "authorization", 13U)) {
            test_rb_copy_str(auth, sizeof(auth), colon);
        } else if (nlen == 15U && test_http_ieq_n(hline, "x-fastci-blake3", 15U)) {
            test_rb_copy_str(b3, sizeof(b3), colon);
        } else if (nlen == 19U && test_http_ieq_n(hline, "x-fastci-action-mac", 19U)) {
            test_rb_copy_str(mac, sizeof(mac), colon);
        }
    }
    if (strcmp(method, "PUT") == 0 && !have_cl) {
        (void)test_rb_send(c, "HTTP/1.1 411 Length Required\r\nContent-Length: 0\r\n"
                              "Connection: close\r\n\r\n", 61U);
        return;
    }
    uint8_t *body = NULL;
    size_t   blen = content_length;
    if (blen > 0U) {
        body = (uint8_t *)malloc(blen);
        if (body == NULL) return;
        if (!test_rb_reader_exact(&r, body, blen)) {
            free(body);
            return;
        }
    }

    int idx = test_rb_s3_log(srv, method, path, auth, b3, mac);
    srv->requests++;
    if (srv->require_token[0] != '\0') {
        char expect_auth[200];
        (void)snprintf(expect_auth, sizeof(expect_auth), "Bearer %s", srv->require_token);
        if (strcmp(auth, expect_auth) != 0) {
            srv->auth_failures++;
            test_rb_s3_set_status(srv, idx, 403);
            free(body);
            test_rb_s3_respond(c, 403, "Forbidden", (const uint8_t *)"forbidden", 9U, true,
                               NULL, NULL);
            return;
        }
    }
    if (strcmp(method, "PUT") == 0) srv->puts++;
    else if (strcmp(method, "GET") == 0) srv->gets++;
    else if (strcmp(method, "HEAD") == 0) srv->heads++;
    else if (strcmp(method, "DELETE") == 0) srv->deletes++;

    if (srv->hang_once) {
        srv->hang_once = 0;
        free(body);
        fci_sleep_ms(450U);
        return;
    }
    if (srv->error_status != 0) {
        int es = srv->error_status;
        test_rb_s3_set_status(srv, idx, es);
        free(body);
        test_rb_s3_respond(c, es, "Error", (const uint8_t *)"mock error", 10U, true, NULL, NULL);
        return;
    }
    if (strcmp(method, "GET") == 0) {
        if (srv->oversize_header_once) {
            srv->oversize_header_once = 0;
            test_rb_s3_set_status(srv, idx, 200);
            free(body);
            test_rb_s3_respond(c, 200, "OK", NULL, (size_t)srv->oversize_len, false, NULL, NULL);
            return;
        }
        if (srv->oversize_stream_once) {
            srv->oversize_stream_once = 0;
            test_rb_s3_set_status(srv, idx, 200);
            free(body);
            static const char hdr[] = "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n";
            (void)test_rb_send(c, hdr, sizeof(hdr) - 1U);
            uint8_t *big = (uint8_t *)malloc(1024U);
            if (big != NULL) {
                memset(big, 'X', 1024U);
                (void)test_rb_send(c, big, 1024U);
                free(big);
            }
            return;
        }
        int oi = test_rb_s3_find(srv, path);
        if (oi >= 0) {
            test_rb_s3_set_status(srv, idx, 200);
            test_rb_s3_respond(c, 200, "OK", srv->objs[oi].data, srv->objs[oi].len, true,
                               srv->objs[oi].blake3, srv->objs[oi].mac);
        } else {
            srv->missing++;
            test_rb_s3_set_status(srv, idx, 404);
            test_rb_s3_respond(c, 404, "Not Found", (const uint8_t *)"missing", 7U, true,
                               NULL, NULL);
        }
    } else if (strcmp(method, "PUT") == 0) {
        bool ok = test_rb_s3_store(srv, path, body, blen, b3, mac);
        test_rb_s3_set_status(srv, idx, ok ? 201 : 500);
        test_rb_s3_respond(c, ok ? 201 : 500, ok ? "Created" : "Internal Server Error",
                           NULL, 0U, false, NULL, NULL);
    } else if (strcmp(method, "HEAD") == 0) {
        if (test_rb_s3_is_bucket_path(path)) {
            test_rb_s3_set_status(srv, idx, 200);
            test_rb_s3_respond(c, 200, "OK", NULL, 0U, false, NULL, NULL);
        } else {
            int oi = test_rb_s3_find(srv, path);
            if (oi >= 0) {
                test_rb_s3_set_status(srv, idx, 200);
                test_rb_s3_respond(c, 200, "OK", srv->objs[oi].data, srv->objs[oi].len, false,
                                   srv->objs[oi].blake3, srv->objs[oi].mac);
            } else {
                srv->missing++;
                test_rb_s3_set_status(srv, idx, 404);
                test_rb_s3_respond(c, 404, "Not Found", NULL, 0U, false, NULL, NULL);
            }
        }
    } else if (strcmp(method, "DELETE") == 0) {
        if (test_rb_s3_del(srv, path)) {
            test_rb_s3_set_status(srv, idx, 204);
            test_rb_s3_respond(c, 204, "No Content", NULL, 0U, false, NULL, NULL);
        } else {
            srv->missing++;
            test_rb_s3_set_status(srv, idx, 404);
            test_rb_s3_respond(c, 404, "Not Found", NULL, 0U, false, NULL, NULL);
        }
    } else {
        test_rb_s3_set_status(srv, idx, 405);
        test_rb_s3_respond(c, 405, "Method Not Allowed", NULL, 0U, false, NULL, NULL);
    }
    free(body);
}
void test_rb_s3_thread(void *arg) {
    test_rb_s3_t *srv = (test_rb_s3_t *)arg;
    srv->ready = 1;
    while (!srv->stop) {
        fci_sock_t c = test_rb_accept(srv->listen_sock, &srv->stop);
        if (c == FCI_INVALID_SOCK) {
            if (srv->stop) break;
            continue;
        }
        test_rb_s3_handle(srv, c);
        fci_sock_close(c);
    }
    for (int i = 0; i < TEST_RB_MAX_OBJ; ++i) {
        free(srv->objs[i].data);
        srv->objs[i].data = NULL;
    }
}
/* ---- Registry dispatch and URL/config validation ---- */
bool test_rb_cas_open_fails(const char *url, const char *needle) {
    fci_err_t err;
    fci_err_clear(&err);
    fci_remote_cas_opts_t o;
    memset(&o, 0, sizeof(o));
    o.url        = url;
    o.timeout_ms = 1000U;
    o.read_only  = true;
    fci_remote_cas_t *rc = fci_remote_cas_open(&o, &err);
    if (rc != NULL) {
        fci_remote_cas_close(rc);
        fprintf(stderr, "FAIL: expected URL rejection for %s\n", url ? url : "(null)");
        return false;
    }
    if (err.msg[0] == '\0') {
        fprintf(stderr, "FAIL: empty error for URL %s\n", url ? url : "(null)");
        return false;
    }
    if (needle != NULL && strstr(err.msg, needle) == NULL) {
        fprintf(stderr, "FAIL: URL %s error '%s' lacks '%s'\n", url ? url : "(null)",
                err.msg, needle);
        return false;
    }
    return true;
}
bool test_json_escape(const char *s, char *out, size_t cap) {
    if (out == NULL || cap == 0U) {
        return false;
    }
    size_t pos = 0U;
    if (s == NULL) {
        s = "";
    }
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; ++p) {
        char tmp[8];
        size_t add_len = 0U;
        if (*p == '"' || *p == '\\') {
            tmp[0] = '\\';
            tmp[1] = (char)*p;
            add_len = 2U;
        } else if (*p < 0x20U) {
            int n = snprintf(tmp, sizeof(tmp), "\\u%04x", (unsigned)*p);
            if (n <= 0 || (size_t)n >= sizeof(tmp)) {
                return false;
            }
            add_len = (size_t)n;
        } else {
            tmp[0] = (char)*p;
            add_len = 1U;
        }
        if (pos + add_len + 1U >= cap) {
            return false;
        }
        memcpy(out + pos, tmp, add_len);
        pos += add_len;
    }
    out[pos] = '\0';
    return true;
}
int test_hook_manifest_build_ex(char *buf, size_t cap, const char *hook_exe,
                                       const char *hook_cmd_extra, const char *hook_fields,
                                       bool with_dep_hook, const char *job_fields) {
    char hp[1024];
    char cpp[1024];
    if (!test_json_escape(hook_exe, hp, sizeof(hp)) ||
        !test_json_escape(FASTCI_FAKE_CC, cpp, sizeof(cpp))) {
        return -1;
    }
    return snprintf(buf, cap,
        "{\"name\":\"hook-test\",\"cache_dir\":\".cache\",\"hooks\":{\"scanner\":{"
        "\"command\":[\"%s\"%s]%s}},\"jobs\":[{\"id\":\"j\"%s,"
        "\"cmd\":[\"%s\",\"-c\",\"src.foo\",\"-o\",\"obj.bin\"],"
        "\"outputs\":[\"obj.bin\"]%s}]}",
        hp, hook_cmd_extra != NULL ? hook_cmd_extra : "",
        hook_fields != NULL ? hook_fields : "",
        with_dep_hook ? ",\"dep_hook\":\"scanner\"" : "",
        cpp, job_fields != NULL ? job_fields : "");
}
int test_hook_manifest_build(char *buf, size_t cap, const char *hook_cmd_extra,
                                    const char *hook_fields, bool with_dep_hook,
                                    const char *job_fields) {
    return test_hook_manifest_build_ex(buf, cap, FASTCI_FAKE_HOOK, hook_cmd_extra,
                                       hook_fields, with_dep_hook, job_fields);
}
int test_hook_config_build(char *buf, size_t cap, const char *extra_args,
                                  const char *hook_fields) {
    char hp[1024];
    if (!test_json_escape(FASTCI_FAKE_HOOK, hp, sizeof(hp))) {
        return -1;
    }
    return snprintf(buf, cap,
        "{\"hooks\":{\"foo-hook\":{\"command\":[\"%s\"%s]%s}}}",
        hp, extra_args != NULL ? extra_args : "",
        hook_fields != NULL ? hook_fields : "");
}
void hook_test_thread_fn(void *arg) {
    hook_test_thread_arg_t *a = (hook_test_thread_arg_t *)arg;
    fci_hook_result_t res;
    fci_err_t err;
    fci_err_clear(&err);
    fci_status_t st = fci_hook_run(a->hook, a->req, &res, &err);
    a->ok = (st == FCI_OK && res.cacheable && res.dependency_count == 1U);
    fci_hook_result_free(&res);
}
/* ---- Issue #220: rich local cache report ---- */
void report_test_root(char *out, size_t cap, const char *tag) {
    static unsigned seq = 0U;
    char cwd[FCI_MAX_PATH];
    char rel[128];
    out[0] = '\0';
    if (fci_getcwd(cwd, sizeof(cwd), NULL) != FCI_OK) return;
    (void)snprintf(rel, sizeof(rel), ".fastci_t_%s_%llu_%u", tag,
                   (unsigned long long)fci_now_ns(), (unsigned)(++seq));
    if (fci_path_join(out, cap, cwd, rel) != FCI_OK) out[0] = '\0';
}
void report_test_norm(char *s) {
    for (; s != NULL && *s != '\0'; ++s) {
        if (*s == '\\') *s = '/';
    }
}
bool report_test_write_bytes(const char *path, size_t n, uint8_t fill) {
    size_t cap = (n == 0U) ? 1U : n;
    uint8_t *buf = (uint8_t *)malloc(cap);
    if (buf == NULL) return false;
    memset(buf, (int)fill, n);
    fci_err_t err;
    fci_err_clear(&err);
    bool ok = fci_write_file_atomic(path, buf, n, 0644U, &err) == FCI_OK;
    free(buf);
    return ok;
}
bool report_test_cache_file(const char *cache, const char *rel,
                                   size_t sz, uint8_t fill) {
    char full[FCI_MAX_PATH];
    int n = snprintf(full, sizeof(full), "%s/%s", cache, rel);
    if (n <= 0 || (size_t)n >= sizeof(full)) return false;
    char dir[FCI_MAX_PATH];
    memcpy(dir, full, strlen(full) + 1U);
    char *slash = strrchr(dir, '/');
    char *bs    = strrchr(dir, '\\');
    if (bs != NULL && (slash == NULL || bs > slash)) slash = bs;
    if (slash == NULL) return false;
    *slash = '\0';
    fci_err_t err;
    fci_err_clear(&err);
    if (fci_mkdir_p(dir, &err) != FCI_OK) return false;
    return report_test_write_bytes(full, sz, fill);
}
bool report_test_manifest_path(const char *cache, const char *key,
                                      char *out, size_t cap) {
    if (key == NULL || strlen(key) < 2U) return false;
    int n = snprintf(out, cap, "%s/manifests/%.2s/%s.man", cache, key, key);
    return n > 0 && (size_t)n < cap;
}
bool report_test_write_manifest(const char *cache, const char *key_hex,
                                       const char *const *paths,
                                       const fci_digest_t *digests, size_t n) {
    if (key_hex == NULL || strlen(key_hex) < 2U || paths == NULL ||
        digests == NULL || n == 0U) {
        return false;
    }
    size_t total = 88U;
    for (size_t i = 0U; i < n; ++i) {
        total += 96U + strlen(paths[i]);
    }
    uint8_t *buf = (uint8_t *)calloc(1U, total);
    if (buf == NULL) return false;
    fci_store_le32(buf + 0U, 0x4D444346U); /* FCDM */
    fci_store_le32(buf + 4U, 3U);
    fci_store_le32(buf + 8U, 0U);
    fci_store_le32(buf + 12U, (uint32_t)n);
    memset(buf + 16U, 0x5A, 32U); /* combined digest (not used by near-hit scan) */
    size_t off = 88U;
    for (size_t i = 0U; i < n; ++i) {
        size_t plen = strlen(paths[i]);
        fci_store_le32(buf + off, (uint32_t)plen);
        memcpy(buf + off + 64U, digests[i].bytes, 32U);
        off += 96U;
        memcpy(buf + off, paths[i], plen);
        off += plen;
    }
    static const uint8_t zero_crc[4] = {0U, 0U, 0U, 0U};
    uint32_t crc = fci_crc32c(buf, 48U);
    crc = fci_crc32c_update(crc, zero_crc, sizeof(zero_crc));
    crc = fci_crc32c_update(crc, buf + 52U, total - 52U);
    fci_store_le32(buf + 48U, crc);

    char mpath[FCI_MAX_PATH];
    bool ok = report_test_manifest_path(cache, key_hex, mpath, sizeof(mpath));
    if (ok) {
        char dir[FCI_MAX_PATH];
        memcpy(dir, mpath, strlen(mpath) + 1U);
        char *slash = strrchr(dir, '/');
        char *bs    = strrchr(dir, '\\');
        if (bs != NULL && (slash == NULL || bs > slash)) slash = bs;
        if (slash == NULL) {
            ok = false;
        } else {
            *slash = '\0';
            fci_err_t err;
            fci_err_clear(&err);
            ok = fci_mkdir_p(dir, &err) == FCI_OK &&
                 fci_write_file_atomic(mpath, buf, total, 0644U, &err) == FCI_OK;
        }
    }
    free(buf);
    return ok;
}
void report_test_key(char out[65], char c) {
    memset(out, (int)c, 64U);
    out[64] = '\0';
}
bool report_test_json_u64(JsonValue *v, uint64_t expect) {
    int64_t iv = -1;
    if (v == NULL || json_get_int(v, &iv) != JSON_OK || iv < 0) return false;
    return (uint64_t)iv == expect;
}
bool report_test_json_num(JsonValue *v, double expect, double eps) {
    double dv = 0.0;
    if (v == NULL || json_get_number(v, &dv) != JSON_OK) return false;
    double d = dv - expect;
    if (d < 0.0) d = -d;
    return d <= eps;
}
bool report_test_json_bool(JsonValue *v, bool expect) {
    bool bv = false;
    return v != NULL && json_get_bool(v, &bv) == JSON_OK && bv == expect;
}
bool report_test_parse_json(JsonArena *ja, const char *text, size_t len,
                                   JsonValue **root_out) {
    JsonError jerr = JSON_OK;
    JsonValue *root = json_parse(ja, text, len, &jerr);
    if (root == NULL || jerr != JSON_OK) return false;
    *root_out = root;
    return true;
}
#if (defined(FASTCI_TEST_BIN))
void report_test_cli_error(const char *const *argv, size_t argc,
                                  const char *needle) {
    fci_err_t err;
    fci_err_clear(&err);
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_TRUE(metrics_test_run_cli(argv, argc, &res, &err));
    EXPECT_EQ_U64((uint64_t)res.exit_code, 2U);
    EXPECT_TRUE(res.stdout_len == 0U);
    EXPECT_TRUE(res.stderr_buf != NULL && strstr(res.stderr_buf, needle) != NULL);
    fci_proc_result_free(&res);
}
#endif

