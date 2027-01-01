/* FastCi - Test module: ccache. */
#include "test_support.h"

/* ---- 8. Compiler cache wrapper (`fastci cc`) end-to-end test (GCC-compatible hosts) ---- */
void test_ccache_wrapper(void) {
#if defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "gcc";
#else
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') {
        cc = "cc";
    }
#endif
    /* Probe compiler availability before running test */
    const char *probe_argv[2] = {cc, "--version"};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = probe_argv;
    pspec.argc = 2U;
    fci_proc_result_t pres;
    if (fci_proc_run(&pspec, &pres, NULL) != FCI_OK || pres.exit_code != 0) {
        fci_proc_result_free(&pres);
        return; /* no system compiler in PATH */
    }
    fci_proc_result_free(&pres);

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], hdr[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH], inc[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_cc_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(inc,  sizeof(inc),  root, "inc"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr,  sizeof(hdr),  root, "inc/v.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src,  sizeof(src),  root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj,  sizeof(obj),  root, "unit.o"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *h1 = "#define V 10\n";
    const char *s1 = "#include \"v.h\"\nint fci_t_fn(void) { return V; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, h1, strlen(h1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, s1, strlen(s1), 0644U, &err), FCI_OK);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;

    const char *cc_argv[7] = {cc, "-O2", "-I", inc, "-c", src, "-o"};
    const char *full_argv[8] = {cc_argv[0], cc_argv[1], cc_argv[2], cc_argv[3],
                                cc_argv[4], cc_argv[5], cc_argv[6], obj};

    fci_ccache_stats_t st1, st2, st3;
    /* Cold compile -> MISS */
    EXPECT_EQ_U64(fci_ccache_exec(&copts, full_argv, 8U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable);
    EXPECT_TRUE(!st1.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));

    /* Remove .o and re-run -> HIT restores .o without running compiler */
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(obj));
    EXPECT_EQ_U64(fci_ccache_exec(&copts, full_argv, 8U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));

    /* Edit included header -> cache invalidates -> MISS */
    const char *h2 = "#define V 20\n";
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, h2, strlen(h2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, full_argv, 8U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(!st3.cache_hit);

    /* -v output names the compiler's install paths (CMake parses it for the implicit include
     * directories): it is never cached, so a repeat still runs the compiler. */
    const char *v_argv[9] = {cc, "-v", "-O2", "-I", inc, "-c", src, "-o", obj};
    fci_ccache_stats_t sv1, sv2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, v_argv, 9U, &sv1, &err), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, v_argv, 9U, &sv2, &err), FCI_OK);
    EXPECT_EQ_U64(sv2.exit_code, 0);
    EXPECT_TRUE(!sv1.cacheable && !sv2.cacheable && !sv2.cache_hit);

    (void)fci_remove_tree(root, NULL);
}
/* gcc/clang and cl write the object to the cwd using the source basename
 * when -o is omitted. That common invocation must be cached, not treated as
 * an uncacheable pass-through. */
void test_implicit_object_output_cached(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], work[FCI_MAX_PATH], src_dir[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_impobj_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(work, sizeof(work), root, "work"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src_dir, sizeof(src_dir), work, "src"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), src_dir, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(src_dir, NULL), FCI_OK);

    char obj[FCI_MAX_PATH];
#if defined(_MSC_VER)
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), work, "unit.obj"), FCI_OK);
#else
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), work, "unit.o"), FCI_OK);
#endif

    fci_err_t err;
    fci_err_clear(&err);
    const char *s1 = "int fci_implicit_obj(void) { return 7; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, s1, strlen(s1), 0644U, &err), FCI_OK);

    fci_env_kv_t env[1];
    env[0].key = "FASTCI_CACHE_DIR";
    env[0].val = cache;
    const char *argv[5] = {FASTCI_TEST_BIN, "cc", FASTCI_TEST_CC, "-c", "src/unit.c"};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 5U;
    spec.cwd              = work;
    spec.env              = env;
    spec.env_count        = 1U;
    spec.timeout_ms       = 180000U;
    spec.max_output_bytes = 256U * 1024U;

    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64(res.exit_code, 0);
    fci_proc_result_free(&res);
    EXPECT_TRUE(fci_file_exists(obj));

    uint8_t *obj1 = NULL;
    size_t   obj1_len = 0U;
    EXPECT_EQ_U64(fci_read_file(obj, 16U * 1024U * 1024U, &obj1, &obj1_len, &err), FCI_OK);
    EXPECT_TRUE(obj1 != NULL && obj1_len > 0U);

    fci_ccache_summary_t before, after;
    memset(&before, 0, sizeof(before));
    EXPECT_EQ_U64(fci_ccache_summary(cache, &before, &err), FCI_OK);
    EXPECT_EQ_U64(before.misses, 1U);
    EXPECT_EQ_U64(before.hits, 0U);

    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64(res.exit_code, 0);
    fci_proc_result_free(&res);
    EXPECT_TRUE(fci_file_exists(obj));
    memset(&after, 0, sizeof(after));
    EXPECT_EQ_U64(fci_ccache_summary(cache, &after, &err), FCI_OK);
    EXPECT_EQ_U64(after.hits, 1U);

    uint8_t *obj2 = NULL;
    size_t   obj2_len = 0U;
    EXPECT_EQ_U64(fci_read_file(obj, 16U * 1024U * 1024U, &obj2, &obj2_len, &err), FCI_OK);
    EXPECT_EQ_U64(obj2_len, obj1_len);
    EXPECT_TRUE(obj2 != NULL && memcmp(obj1, obj2, obj1_len) == 0);
    free(obj1);
    free(obj2);

    /* A content change must miss and produce a different object. */
    const char *s2 = "int fci_implicit_obj(void) { return 8; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, s2, strlen(s2), 0644U, &err), FCI_OK);
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64(res.exit_code, 0);
    fci_proc_result_free(&res);
    memset(&after, 0, sizeof(after));
    EXPECT_EQ_U64(fci_ccache_summary(cache, &after, &err), FCI_OK);
    EXPECT_EQ_U64(after.misses, 2U);
    EXPECT_EQ_U64(after.hits, 1U);

    (void)fci_remove_tree(root, NULL);
}
/* -MD/-MMD without -MF derives <object>.d from the output path. This is a
 * common Makefile spelling; it must be cached and the depfile restored. */
void test_implicit_depfile_cached(void) {
#if !defined(_MSC_VER)
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], work[FCI_MAX_PATH];
    char src_dir[FCI_MAX_PATH], src[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char out_dir[FCI_MAX_PATH], obj[FCI_MAX_PATH], dep[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_impdep_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(work, sizeof(work), root, "work"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src_dir, sizeof(src_dir), work, "src"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), src_dir, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_dir, sizeof(out_dir), work, "out"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), out_dir, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep, sizeof(dep), out_dir, "unit.d"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(src_dir, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(out_dir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int fci_implicit_dep(void) { return 11; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    fci_env_kv_t env[1];
    env[0].key = "FASTCI_CACHE_DIR";
    env[0].val = cache;
    const char *argv[8] = {FASTCI_TEST_BIN, "cc", FASTCI_TEST_CC,
                           "-MMD", "-c", "src/unit.c", "-o", "out/unit.o"};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 8U;
    spec.cwd              = work;
    spec.env              = env;
    spec.env_count        = 1U;
    spec.timeout_ms       = 180000U;
    spec.max_output_bytes = 256U * 1024U;

    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64(res.exit_code, 0);
    fci_proc_result_free(&res);
    EXPECT_TRUE(fci_file_exists(obj));
    EXPECT_TRUE(fci_file_exists(dep));
    uint8_t *dep1 = NULL;
    size_t   dep1_len = 0U;
    EXPECT_EQ_U64(fci_read_file(dep, 1024U * 1024U, &dep1, &dep1_len, &err), FCI_OK);
    EXPECT_TRUE(dep1 != NULL && dep1_len > 0U);

    fci_ccache_summary_t sum;
    memset(&sum, 0, sizeof(sum));
    EXPECT_EQ_U64(fci_ccache_summary(cache, &sum, &err), FCI_OK);
    EXPECT_EQ_U64(sum.misses, 1U);

    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(dep), FCI_OK);
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64(res.exit_code, 0);
    fci_proc_result_free(&res);
    EXPECT_TRUE(fci_file_exists(obj));
    EXPECT_TRUE(fci_file_exists(dep));
    memset(&sum, 0, sizeof(sum));
    EXPECT_EQ_U64(fci_ccache_summary(cache, &sum, &err), FCI_OK);
    EXPECT_EQ_U64(sum.hits, 1U);
    uint8_t *dep2 = NULL;
    size_t   dep2_len = 0U;
    EXPECT_EQ_U64(fci_read_file(dep, 1024U * 1024U, &dep2, &dep2_len, &err), FCI_OK);
    EXPECT_EQ_U64(dep2_len, dep1_len);
    EXPECT_TRUE(dep1 != NULL && dep2 != NULL && memcmp(dep1, dep2, dep1_len) == 0);
    free(dep1);
    free(dep2);

    /* Without -o the object and depfile default to the cwd basename. */
    const char *argv2[6] = {FASTCI_TEST_BIN, "cc", FASTCI_TEST_CC,
                            "-MMD", "-c", "src/unit.c"};
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv2;
    spec.argc             = 6U;
    spec.cwd              = work;
    spec.env              = env;
    spec.env_count        = 1U;
    spec.timeout_ms       = 180000U;
    spec.max_output_bytes = 256U * 1024U;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64(res.exit_code, 0);
    fci_proc_result_free(&res);
    char obj2p[FCI_MAX_PATH], dep2p[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(obj2p, sizeof(obj2p), work, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep2p, sizeof(dep2p), work, "unit.d"), FCI_OK);
    EXPECT_TRUE(fci_file_exists(obj2p));
    EXPECT_TRUE(fci_file_exists(dep2p));

    (void)fci_remove_tree(root, NULL);
#endif
}
void test_compiler_parity(void) {
#if !defined(FCI_OS_WINDOWS) && defined(FASTCI_TEST_BIN)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    parity_run_t pr;
    if (!parity_exec(".", probe, 2U, &pr) || pr.exit_code != 0) {
        parity_free(&pr);
        return; /* no system compiler */
    }
    parity_free(&pr);

    char root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), "/tmp/.fastci_t_parity_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    char warn_c[FCI_MAX_PATH], bad_c[FCI_MAX_PATH], time_c[FCI_MAX_PATH];
    char o_direct[FCI_MAX_PATH], o_fc[FCI_MAX_PATH], d_direct[FCI_MAX_PATH], d_fc[FCI_MAX_PATH];
    char d_miss[FCI_MAX_PATH], o_miss[FCI_MAX_PATH], o_time[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(warn_c, sizeof(warn_c), root, "warn.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(bad_c, sizeof(bad_c), root, "bad.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(time_c, sizeof(time_c), root, "stamp.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(o_direct, sizeof(o_direct), root, "direct/w.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(d_direct, sizeof(d_direct), root, "direct/w.d"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(o_fc, sizeof(o_fc), root, "fc/w.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(d_fc, sizeof(d_fc), root, "fc/w.d"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(o_miss, sizeof(o_miss), root, "fc/w.miss.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(d_miss, sizeof(d_miss), root, "fc/w.miss.d"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(o_time, sizeof(o_time), root, "fc/stamp.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cache, NULL), FCI_OK);
    char dir_direct[FCI_MAX_PATH], dir_fc[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(dir_direct, sizeof(dir_direct), root, "direct"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dir_fc, sizeof(dir_fc), root, "fc"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(dir_direct, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(dir_fc, NULL), FCI_OK);

    const char *warn_src  = "int f(void) { int unused; return 0; }\n";
    const char *bad_src   = "int g(void) { return missing_symbol; }\n";
    const char *stamp_src = "const char *when(void) { return __DATE__ \" \" __TIME__; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(warn_c, warn_src, strlen(warn_src), 0644U, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(bad_c, bad_src, strlen(bad_src), 0644U, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(time_c, stamp_src, strlen(stamp_src), 0644U, NULL), FCI_OK);

    /* 1. Warnings, object and depfile: direct == miss == hit. The depfile names its target,
     *    so the direct and FastCi runs write to the same names in separate directories. */
    const char *direct_argv[9] = {cc, "-Wall", "-MD", "-MF", d_direct, "-c", warn_c, "-o", o_direct};
    const char *fc_argv[10]    = {FASTCI_TEST_BIN, cc, "-Wall", "-MD", "-MF", d_fc, "-c", warn_c, "-o", o_fc};
    parity_run_t rd, rm, rh;
    EXPECT_TRUE(parity_exec(cache, direct_argv, 9U, &rd));
    EXPECT_TRUE(parity_exec(cache, fc_argv, 10U, &rm));
    EXPECT_EQ_U64(fci_copy_file(o_fc, o_miss, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_copy_file(d_fc, d_miss, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(o_fc), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(d_fc), FCI_OK);
    EXPECT_TRUE(parity_exec(cache, fc_argv, 10U, &rh));
    EXPECT_EQ_U64(rd.exit_code, 0);
    EXPECT_EQ_U64(rm.exit_code, 0);
    EXPECT_EQ_U64(rh.exit_code, 0);
    EXPECT_TRUE(rd.err_len > 0U);                                       /* the warning exists */
    EXPECT_TRUE(same_bytes(rd.errb, rd.err_len, rm.errb, rm.err_len));   /* miss shows it */
    EXPECT_TRUE(same_bytes(rd.errb, rd.err_len, rh.errb, rh.err_len));   /* hit replays it */
    EXPECT_TRUE(same_bytes(rd.out, rd.out_len, rh.out, rh.out_len));
    EXPECT_TRUE(same_file(o_miss, o_fc));                               /* hit == miss object */
    EXPECT_TRUE(same_file(d_miss, d_fc));                               /* hit == miss depfile */
    parity_free(&rd);
    parity_free(&rm);
    parity_free(&rh);

    /* 2. A failing compile: same exit code and diagnostics, twice (failures are never stored). */
    const char *bad_direct[5] = {cc, "-c", bad_c, "-o", o_direct};
    const char *bad_fc[6]     = {FASTCI_TEST_BIN, cc, "-c", bad_c, "-o", o_fc};
    parity_run_t bd, b1, b2;
    EXPECT_TRUE(parity_exec(cache, bad_direct, 5U, &bd));
    EXPECT_TRUE(parity_exec(cache, bad_fc, 6U, &b1));
    EXPECT_TRUE(parity_exec(cache, bad_fc, 6U, &b2));
    EXPECT_TRUE(bd.exit_code != 0);
    EXPECT_EQ_U64(b1.exit_code, bd.exit_code);
    EXPECT_EQ_U64(b2.exit_code, bd.exit_code);
    EXPECT_TRUE(same_bytes(bd.errb, bd.err_len, b1.errb, b1.err_len));
    EXPECT_TRUE(same_bytes(bd.errb, bd.err_len, b2.errb, b2.err_len));
    parity_free(&bd);
    parity_free(&b1);
    parity_free(&b2);

    /* 3. -E output passes through unchanged. */
    const char *pp_direct[3] = {cc, "-E", warn_c};
    const char *pp_fc[4]     = {FASTCI_TEST_BIN, cc, "-E", warn_c};
    parity_run_t pd, pf;
    EXPECT_TRUE(parity_exec(cache, pp_direct, 3U, &pd));
    EXPECT_TRUE(parity_exec(cache, pp_fc, 4U, &pf));
    EXPECT_TRUE(pd.out_len > 0U && same_bytes(pd.out, pd.out_len, pf.out, pf.out_len));
    parity_free(&pd);
    parity_free(&pf);

    /* 4. __DATE__/__TIME__ sources are never cached; stats name the reason. */
    const char *stamp_fc[6] = {FASTCI_TEST_BIN, cc, "-c", time_c, "-o", o_time};
    parity_run_t s1, s2;
    EXPECT_TRUE(parity_exec(cache, stamp_fc, 6U, &s1));
    EXPECT_TRUE(parity_exec(cache, stamp_fc, 6U, &s2));
    EXPECT_EQ_U64(s2.exit_code, 0);
    parity_free(&s1);
    parity_free(&s2);

    fci_ccache_summary_t sum;
    EXPECT_EQ_U64(fci_ccache_summary(cache, &sum, NULL), FCI_OK);
    EXPECT_EQ_U64(sum.hits, 1U);    /* only the warning compile's second run */
    EXPECT_EQ_U64(sum.misses, 1U);
    EXPECT_EQ_U64(sum.failed, 2U);
    bool time_reason = false;
    for (size_t i = 0; i < sum.top_reason_count; ++i) {
        if (strstr(sum.top_reasons[i], "__DATE__") != NULL && sum.top_reason_counts[i] == 2U) {
            time_reason = true;
        }
    }
    EXPECT_TRUE(time_reason);
    EXPECT_EQ_U64(fci_ccache_stats_zero(cache, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_summary(cache, &sum, NULL), FCI_OK);
    EXPECT_EQ_U64(sum.calls, 0U);

    /* 5. Computed includes (Lua's `#if defined(LUA_USER_H) / #include LUA_USER_H`):
     *    compiler-exact dependency discovery hashes the header that actually
     *    took effect for the inert, -D and #define variants, so all three are
     *    cached safely (including extra.h in the key) instead of bailing. */
    char lib_h[FCI_MAX_PATH], extra_h[FCI_MAX_PATH], user_c[FCI_MAX_PATH], def_c[FCI_MAX_PATH];
    char o_user[FCI_MAX_PATH], o_def[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(lib_h, sizeof(lib_h), root, "lib.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(extra_h, sizeof(extra_h), root, "extra.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(user_c, sizeof(user_c), root, "user.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(def_c, sizeof(def_c), root, "def.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(o_user, sizeof(o_user), root, "fc/user.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(o_def, sizeof(o_def), root, "fc/def.o"), FCI_OK);
    const char *lib_src   = "#if defined(LIB_USER_H)\n#include LIB_USER_H\n#endif\nint lib_x;\n";
    const char *extra_src = "int extra_y;\n";
    const char *user_src  = "#include \"lib.h\"\nint user(void) { return 1; }\n";
    const char *def_src   = "#define LIB_USER_H \"extra.h\"\n#include \"lib.h\"\nint def(void) { return extra_y; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(lib_h, lib_src, strlen(lib_src), 0644U, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(extra_h, extra_src, strlen(extra_src), 0644U, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(user_c, user_src, strlen(user_src), 0644U, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(def_c, def_src, strlen(def_src), 0644U, NULL), FCI_OK);
    const char *inert_fc[6]   = {FASTCI_TEST_BIN, cc, "-c", user_c, "-o", o_user};
    const char *dflag_fc[7]   = {FASTCI_TEST_BIN, cc, "-DLIB_USER_H=\"extra.h\"", "-c", user_c, "-o", o_user};
    const char *defined_fc[6] = {FASTCI_TEST_BIN, cc, "-c", def_c, "-o", o_def};
    parity_run_t c1;
    for (int pass = 0; pass < 2; ++pass) {
        EXPECT_TRUE(parity_exec(cache, inert_fc, 6U, &c1));
        EXPECT_EQ_U64(c1.exit_code, 0);
        parity_free(&c1);
        EXPECT_TRUE(parity_exec(cache, dflag_fc, 7U, &c1));
        EXPECT_EQ_U64(c1.exit_code, 0);
        parity_free(&c1);
        EXPECT_TRUE(parity_exec(cache, defined_fc, 6U, &c1));
        EXPECT_EQ_U64(c1.exit_code, 0);
        parity_free(&c1);
    }
    EXPECT_EQ_U64(fci_ccache_summary(cache, &sum, NULL), FCI_OK);
    /* With compiler-exact -MD/-MF dep discovery, computed `#include LIB_USER_H`
     * is safely cached alongside the inert include: 3 cold misses, 3 warm hits. */
    EXPECT_EQ_U64(sum.misses, 3U);
    EXPECT_EQ_U64(sum.hits, 3U);
    EXPECT_EQ_U64(sum.uncacheable, 0U);

    /* Mutating extra.h must invalidate dflag_fc and defined_fc while inert_fc hits. */
    const char *extra_src2 = "int extra_y = 7;\n";
    EXPECT_EQ_U64(fci_write_file_atomic(extra_h, extra_src2, strlen(extra_src2), 0644U, NULL), FCI_OK);
    EXPECT_TRUE(parity_exec(cache, inert_fc, 6U, &c1));
    EXPECT_EQ_U64(c1.exit_code, 0);
    parity_free(&c1);
    EXPECT_TRUE(parity_exec(cache, dflag_fc, 7U, &c1));
    EXPECT_EQ_U64(c1.exit_code, 0);
    parity_free(&c1);
    EXPECT_TRUE(parity_exec(cache, defined_fc, 6U, &c1));
    EXPECT_EQ_U64(c1.exit_code, 0);
    parity_free(&c1);
    EXPECT_EQ_U64(fci_ccache_summary(cache, &sum, NULL), FCI_OK);
    EXPECT_EQ_U64(sum.misses, 5U);
    EXPECT_EQ_U64(sum.hits, 4U);
    EXPECT_EQ_U64(sum.uncacheable, 0U);

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8d. Time macros in headers must disable the object cache (POSIX) ---- */
void test_time_macro_header_not_cached(void) {
#if !defined(FCI_OS_WINDOWS) && defined(FASTCI_TEST_BIN)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    parity_run_t pr;
    if (!parity_exec(".", probe, 2U, &pr) || pr.exit_code != 0) {
        parity_free(&pr);
        return;
    }
    parity_free(&pr);

    char root[FCI_MAX_PATH], cache[FCI_MAX_PATH], hdr[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), "/tmp/.fastci_t_timehdr_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr, sizeof(hdr), root, "stamp.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cache, NULL), FCI_OK);
    const char *h = "#define BUILD_STAMP __DATE__ \" \" __TIME__\n";
    const char *s = "#include \"stamp.h\"\nconst char *stamp(void) { return BUILD_STAMP; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, h, strlen(h), 0644U, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, s, strlen(s), 0644U, NULL), FCI_OK);

    const char *argv[6] = {FASTCI_TEST_BIN, cc, "-c", src, "-o", obj};
    parity_run_t r;
    EXPECT_TRUE(parity_exec(cache, argv, 6U, &r));
    EXPECT_EQ_U64(r.exit_code, 0);
    parity_free(&r);
    EXPECT_TRUE(parity_exec(cache, argv, 6U, &r));
    EXPECT_EQ_U64(r.exit_code, 0);
    parity_free(&r);

    fci_ccache_summary_t sum;
    EXPECT_EQ_U64(fci_ccache_summary(cache, &sum, NULL), FCI_OK);
    EXPECT_EQ_U64(sum.calls, 2U);
    EXPECT_EQ_U64(sum.hits, 0U);
    EXPECT_EQ_U64(sum.uncacheable, 2U);
    bool reason = false;
    for (size_t i = 0; i < sum.top_reason_count; ++i) {
        if (strstr(sum.top_reasons[i], "__DATE__") != NULL &&
            sum.top_reason_counts[i] == 2U) {
            reason = true;
        }
    }
    EXPECT_TRUE(reason);
    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8e. Time macros from -D must disable the object cache (POSIX) ---- */
void test_time_macro_from_define_not_cached(void) {
#if !defined(FCI_OS_WINDOWS) && defined(FASTCI_TEST_BIN)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    parity_run_t pr;
    if (!parity_exec(".", probe, 2U, &pr) || pr.exit_code != 0) {
        parity_free(&pr);
        return;
    }
    parity_free(&pr);

    char root[FCI_MAX_PATH], cache[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), "/tmp/.fastci_t_timedef_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cache, NULL), FCI_OK);
    const char *s = "const char *stamp(void) { return VAL; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, s, strlen(s), 0644U, NULL), FCI_OK);

    const char *argv[7] = {FASTCI_TEST_BIN, cc, "-DVAL=__DATE__", "-c", src, "-o", obj};
    parity_run_t r;
    EXPECT_TRUE(parity_exec(cache, argv, 7U, &r));
    EXPECT_EQ_U64(r.exit_code, 0);
    parity_free(&r);
    EXPECT_TRUE(parity_exec(cache, argv, 7U, &r));
    EXPECT_EQ_U64(r.exit_code, 0);
    parity_free(&r);

    fci_ccache_summary_t sum;
    EXPECT_EQ_U64(fci_ccache_summary(cache, &sum, NULL), FCI_OK);
    EXPECT_EQ_U64(sum.calls, 2U);
    EXPECT_EQ_U64(sum.hits, 0U);
    EXPECT_EQ_U64(sum.uncacheable, 2U);
    bool reason = false;
    for (size_t i = 0; i < sum.top_reason_count; ++i) {
        if (strstr(sum.top_reasons[i], "__DATE__") != NULL &&
            sum.top_reason_counts[i] == 2U) {
            reason = true;
        }
    }
    EXPECT_TRUE(reason);
    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8c. Optional preprocessed fallback for computed includes (POSIX) ---- */
void test_preprocessed_computed_include_cache(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') {
        cc = "cc";
    }
    const char *probe_argv[2] = {cc, "--version"};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = probe_argv;
    pspec.argc = 2U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    if (fci_proc_run(&pspec, &pres, NULL) != FCI_OK || pres.exit_code != 0) {
        fci_proc_result_free(&pres);
        return;
    }
    fci_proc_result_free(&pres);

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], hdr[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_pp_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr, sizeof(hdr), root, "v.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *h1 = "#define VAL 7\n";
    const char *s1 = "#define HDR \"v.h\"\n#include HDR\nint fci_pp(void) { return VAL; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, h1, strlen(h1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, s1, strlen(s1), 0644U, &err), FCI_OK);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;

    EXPECT_EQ_U64(setenv("FASTCI_PP_CACHE", "1", 1), 0);
    const char *argv[7] = {cc, "-I", root, "-c", src, "-o", obj};
    fci_ccache_stats_t st1, st2, st3;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));

    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cache_hit && fci_file_exists(obj));

    const char *h2 = "#define VAL 8\n";
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, h2, strlen(h2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(!st3.cache_hit);
    EXPECT_EQ_U64(unsetenv("FASTCI_PP_CACHE"), 0);

    (void)fci_remove_tree(root, NULL);
#endif
}
/* Regression coverage for compiler-cache key inputs: -MMD system headers,
 * -x dialect include paths, joined -Xlinker= static selection and zig cc
 * probe subcommands. */
void test_ccache_compiler_key_gaps(void) {
#if !defined(_MSC_VER)
    const char *cc = FASTCI_TEST_CC;
    const char *probe_argv[2] = {cc, "--version"};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = probe_argv;
    pspec.argc = 2U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    if (fci_proc_run(&pspec, &pres, NULL) != FCI_OK || pres.exit_code != 0) {
        fci_proc_result_free(&pres);
        return;
    }
    fci_proc_result_free(&pres);

    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_ccgap_%llu",
                   (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);

    /* A) -MMD omits system headers; a compiler-owned-looking -isystem dir must
     * still be probed so editing its header invalidates the cache. */
    {
        char cache[FCI_MAX_PATH], inc[FCI_MAX_PATH], hdr[FCI_MAX_PATH];
        char src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache_mmd"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(inc, sizeof(inc), root, "lib/gcc/probeinc"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(hdr, sizeof(hdr), inc, "priv_probe.h"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "mmd.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "mmd.o"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(inc, &err), FCI_OK);
        const char *h1 = "#define PRIV_PROBE 1\n";
        EXPECT_EQ_U64(fci_write_file_atomic(hdr, h1, strlen(h1), 0644U, &err), FCI_OK);
        const char *src_t =
            "#include <priv_probe.h>\nint mmd_probe_fn(void) { return PRIV_PROBE; }\n";
        EXPECT_EQ_U64(fci_write_file_atomic(src, src_t, strlen(src_t), 0644U, &err),
                      FCI_OK);
        fci_ccache_opts_t copts;
        memset(&copts, 0, sizeof(copts));
        copts.cache_dir = cache;
        const char *argv[8] = {cc, "-isystem", inc, "-MMD", "-c", src, "-o", obj};
        fci_ccache_stats_t s1, s2, s3;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 8U, &s1, &err), FCI_OK);
        EXPECT_EQ_U64(s1.exit_code, 0);
        EXPECT_TRUE(s1.cacheable && !s1.cache_hit);
        EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 8U, &s2, &err), FCI_OK);
        EXPECT_TRUE(s2.cache_hit);
        const char *h2 = "#define PRIV_PROBE 2 /* longer */\n";
        EXPECT_EQ_U64(fci_write_file_atomic(hdr, h2, strlen(h2), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 8U, &s3, &err), FCI_OK);
        EXPECT_EQ_U64(s3.exit_code, 0);
        EXPECT_TRUE(!s3.cache_hit);
    }

    /* B) -x c++ must select and watch CPLUS_INCLUDE_PATH directories. */
    {
        char work[FCI_MAX_PATH], inc_a[FCI_MAX_PATH], inc_b[FCI_MAX_PATH];
        char hdr_b[FCI_MAX_PATH], hdr_a[FCI_MAX_PATH], src[FCI_MAX_PATH];
        char cache[FCI_MAX_PATH], env_inc[FCI_MAX_PATH * 2U];
        EXPECT_EQ_U64(fci_path_join(work, sizeof(work), root, "cxxwork"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(inc_a, sizeof(inc_a), work, "incA"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(inc_b, sizeof(inc_b), work, "incB"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(hdr_b, sizeof(hdr_b), inc_b, "choice_probe.h"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(hdr_a, sizeof(hdr_a), inc_a, "choice_probe.h"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(src, sizeof(src), work, "unit.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache_cxx"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(inc_a, &err), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(inc_b, &err), FCI_OK);
        const char *h1 = "#define CHOICE_PROBE 1\n";
        EXPECT_EQ_U64(fci_write_file_atomic(hdr_b, h1, strlen(h1), 0644U, &err), FCI_OK);
        const char *src_t =
            "#include <choice_probe.h>\nint choice_probe_fn(void) { return CHOICE_PROBE; }\n";
        EXPECT_EQ_U64(fci_write_file_atomic(src, src_t, strlen(src_t), 0644U, &err),
                      FCI_OK);
#if defined(FCI_OS_WINDOWS)
        (void)snprintf(env_inc, sizeof(env_inc), "cxxwork/incA;cxxwork/incB");
#else
        (void)snprintf(env_inc, sizeof(env_inc), "cxxwork/incA:cxxwork/incB");
#endif
        const char *argv[10] = {FASTCI_TEST_BIN, "cc", cc, "-x", "c++",
                                "-MD", "-c", "cxxwork/unit.c", "-o", "cxxwork/unit.o"};
        fci_env_kv_t env[2] = {
            {"FASTCI_CACHE_DIR", "cache_cxx"},
            {"CPLUS_INCLUDE_PATH", env_inc}
        };
        fci_proc_spec_t spec;
        fci_proc_result_t res;
        memset(&spec, 0, sizeof(spec));
        spec.argv             = argv;
        spec.argc             = 10U;
        spec.cwd              = root;
        spec.env              = env;
        spec.env_count        = 2U;
        spec.timeout_ms       = 120000U;
        spec.max_output_bytes = 256U * 1024U;
        memset(&res, 0, sizeof(res));
        EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
        EXPECT_EQ_U64(res.exit_code, 0);
        fci_proc_result_free(&res);
        /* A shadowing header added to the earlier CPLUS_INCLUDE_PATH dir must
         * invalidate the manifest; the source and chosen header are unchanged. */
        const char *h2 = "#define CHOICE_PROBE 2\n";
        EXPECT_EQ_U64(fci_write_file_atomic(hdr_a, h2, strlen(h2), 0644U, &err), FCI_OK);
        memset(&res, 0, sizeof(res));
        EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
        EXPECT_EQ_U64(res.exit_code, 0);
        fci_proc_result_free(&res);
        fci_ccache_summary_t sum;
        memset(&sum, 0, sizeof(sum));
        EXPECT_EQ_U64(fci_ccache_summary(cache, &sum, &err), FCI_OK);
        EXPECT_EQ_U64(sum.hits, 0U);
        EXPECT_EQ_U64(sum.misses, 2U);
    }

#if !defined(FCI_OS_WINDOWS) && !defined(FCI_OS_MACOS)
    /* C) --static linker selection must hash every library candidate,
     * including the static archive the linker now selects. Fil-C needs its
     * runtime libraries, so the -nostdlib link is skipped there. */
    {
        const char *ar = fci_getenv("AR");
        if (ar == NULL || ar[0] == '\0') ar = "ar";
        const char *probe_ar[2] = {ar, "--version"};
        memset(&pres, 0, sizeof(pres));
        bool have_ar = (fci_proc_run(&(fci_proc_spec_t){
            .argv = probe_ar, .argc = 2U}, &pres, NULL) == FCI_OK &&
            pres.exit_code == 0);
        fci_proc_result_free(&pres);
        if (have_ar && !FCI_IS_FILC) {
            char work[FCI_MAX_PATH], libdir[FCI_MAX_PATH], dep_src[FCI_MAX_PATH];
            char dep_obj[FCI_MAX_PATH], dep_pic[FCI_MAX_PATH], lib_so[FCI_MAX_PATH];
            char lib_a[FCI_MAX_PATH], main_src[FCI_MAX_PATH], main_obj[FCI_MAX_PATH];
            char app[FCI_MAX_PATH], cache[FCI_MAX_PATH];
            EXPECT_EQ_U64(fci_path_join(work, sizeof(work), root, "staticlink"), FCI_OK);
            EXPECT_EQ_U64(fci_path_join(libdir, sizeof(libdir), work, "lib"), FCI_OK);
            EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), work, "dep.c"), FCI_OK);
            EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), work, "dep.o"), FCI_OK);
            EXPECT_EQ_U64(fci_path_join(dep_pic, sizeof(dep_pic), work, "dep_pic.o"), FCI_OK);
            EXPECT_EQ_U64(fci_path_join(lib_so, sizeof(lib_so), libdir, "libdep.so"), FCI_OK);
            EXPECT_EQ_U64(fci_path_join(lib_a, sizeof(lib_a), libdir, "libdep.a"), FCI_OK);
            EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), work, "main.c"), FCI_OK);
            EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), work, "main.o"), FCI_OK);
            EXPECT_EQ_U64(fci_path_join(app, sizeof(app), work, "app"), FCI_OK);
            EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), work, "cache"), FCI_OK);
            EXPECT_EQ_U64(fci_mkdir_p(libdir, &err), FCI_OK);
            const char *dep1 = "int dep(void) { return 1; }\n";
            const char *main_t = "int dep(void); int main(void) { return dep(); }\n";
            EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err),
                          FCI_OK);
            EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_t, strlen(main_t), 0644U,
                                                &err), FCI_OK);
            const char *cc_pic[7] = {cc, "-fPIC", "-c", dep_src, "-o", dep_pic, NULL};
            const char *mk_so[7] = {cc, "-shared", dep_pic, "-o", lib_so, NULL, NULL};
            const char *cc_dep[5] = {cc, "-c", dep_src, "-o", dep_obj};
            const char *cc_main[5] = {cc, "-c", main_src, "-o", main_obj};
            if (link_test_run(cc_pic, 6U) && link_test_run(mk_so, 5U) &&
                link_test_run(cc_dep, 5U) && link_test_run(cc_main, 5U)) {
                const char *ar_a[5] = {ar, "rcs", lib_a, dep_obj};
                EXPECT_TRUE(link_test_run(ar_a, 4U));
                fci_ccache_opts_t copts;
                memset(&copts, 0, sizeof(copts));
                copts.cache_dir = cache;
                const char *link_argv[10] = {
                    cc, main_obj, "-nostdlib", "-Wl,-e,main", "-L", libdir,
                    "-Wl,--static", "-ldep", "-o", app
                };
                fci_ccache_stats_t s1, s2;
                EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 10U, &s1, &err), FCI_OK);
                EXPECT_EQ_U64(s1.exit_code, 0);
                EXPECT_TRUE(s1.cacheable && !s1.cache_hit);
                EXPECT_TRUE(fci_file_exists(app));
                const char *dep2 = "int dep(void) { return 2; }\n";
                EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep2, strlen(dep2), 0644U,
                                                    &err), FCI_OK);
                EXPECT_TRUE(link_test_run(cc_dep, 5U));
                EXPECT_TRUE(link_test_run(ar_a, 4U));
                EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
                EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 10U, &s2, &err), FCI_OK);
                EXPECT_EQ_U64(s2.exit_code, 0);
                EXPECT_TRUE(!s2.cache_hit);
                EXPECT_TRUE(fci_file_exists(app));
            }
        }
    }
#endif

#if !defined(FCI_OS_WINDOWS)
    /* D) `zig cc` probes must preserve the `cc` subcommand; otherwise the
     * implicit include-directory probe fails and the cache lacks its dirs. */
    {
        char zbin[FCI_MAX_PATH], fake_zig[FCI_MAX_PATH], zinc[FCI_MAX_PATH];
        char zsrc[FCI_MAX_PATH], zobj[FCI_MAX_PATH], zcache[FCI_MAX_PATH];
        char zscript[8192];
        EXPECT_EQ_U64(fci_path_join(zbin, sizeof(zbin), root, "zbin"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(fake_zig, sizeof(fake_zig), zbin, "zig"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(zinc, sizeof(zinc), root, "zinc"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(zsrc, sizeof(zsrc), root, "zigsrc/main.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(zobj, sizeof(zobj), root, "zigsrc/main.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(zcache, sizeof(zcache), root, "cache_zig"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(zbin, &err), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(zinc, &err), FCI_OK);
        char zname[FCI_MAX_PATH], zdir[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(zname, sizeof(zname), root, "zigsrc"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(zdir, sizeof(zdir), root, "zigsrc"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(zdir, &err), FCI_OK);
        (void)snprintf(zscript, sizeof(zscript),
            "#!/bin/sh\n"
            "if [ \"$1\" = \"--version\" ] || [ \"$1\" = \"version\" ] || [ \"$1\" = \"-vV\" ]; then\n"
            "  echo 'zig 0.13.0-mock'; exit 0\n"
            "fi\n"
            "if [ \"$1\" = \"cc\" ]; then\n"
            "  shift\n"
            "  out=''; mf=''; src=''; prev=''\n"
            "  for a in \"$@\"; do\n"
            "    if [ \"$a\" = \"-E\" ]; then\n"
            "      echo '#include <...> search starts here:' >&2\n"
            "      echo '  %s' >&2\n"
            "      echo 'End of search list.' >&2\n"
            "      exit 0\n"
            "    fi\n"
            "    if [ \"$a\" = \"-print-search-dirs\" ]; then\n"
            "      echo 'programs: =/nonexistent'\n"
            "      echo 'libraries: =/nonexistent'\n"
            "      exit 0\n"
            "    fi\n"
            "    if [ \"$prev\" = \"-o\" ]; then out=\"$a\"; fi\n"
            "    if [ \"$prev\" = \"-MF\" ]; then mf=\"$a\"; fi\n"
            "    if [ \"$prev\" = \"-c\" ]; then src=\"$a\"; fi\n"
            "    prev=\"$a\"\n"
            "  done\n"
            "  if [ -n \"$out\" ]; then printf 'ZIGOBJ' > \"$out\"; fi\n"
            "  if [ -n \"$mf\" ]; then printf '%%s: %%s\\n' \"$out\" \"$src\" > \"$mf\"; fi\n"
            "  exit 0\n"
            "fi\n"
            "exit 9\n", zinc);
        EXPECT_EQ_U64(fci_write_file_atomic(fake_zig, zscript, strlen(zscript), 0755U,
                                            &err), FCI_OK);
        const char *zsrc_t = "int zig_probe_fn(void) { return 1; }\n";
        EXPECT_EQ_U64(fci_write_file_atomic(zsrc, zsrc_t, strlen(zsrc_t), 0644U, &err),
                      FCI_OK);
        fci_ccache_opts_t zopts;
        memset(&zopts, 0, sizeof(zopts));
        zopts.cache_dir = zcache;
        const char *zargv[6] = {fake_zig, "cc", "-c", zsrc, "-o", zobj};
        fci_ccache_stats_t z1, z2;
        EXPECT_EQ_U64(fci_ccache_exec(&zopts, zargv, 6U, &z1, &err), FCI_OK);
        EXPECT_EQ_U64(z1.exit_code, 0);
        EXPECT_TRUE(z1.cacheable && !z1.cache_hit);
        char zidir[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(zidir, sizeof(zidir), zcache, "incdirs"), FCI_OK);
        EXPECT_TRUE(fci_is_dir(zidir));
        if (fci_is_dir(zidir)) {
            fci_str_list_t il;
            memset(&il, 0, sizeof(il));
            EXPECT_EQ_U64(fci_walk_files(zidir, false, &il, &err), FCI_OK);
            EXPECT_TRUE(il.count >= 1U);
            fci_str_list_free(&il);
        }
        EXPECT_EQ_U64(fci_remove_file(zobj), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&zopts, zargv, 6U, &z2, &err), FCI_OK);
        EXPECT_TRUE(z2.cache_hit && fci_file_exists(zobj));
    }
#endif

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8h. Compiler specs files are inputs: a content change must not hit ---- */
void test_specs_file_change_not_cached(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], specs[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], direct[FCI_MAX_PATH], specs_arg[FCI_MAX_PATH + 16U];
    (void)snprintf(root, sizeof(root), ".fastci_t_specs_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(specs, sizeof(specs), root, "toolchain.specs"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);
    (void)snprintf(specs_arg, sizeof(specs_arg), "-specs=%s", specs);

    const char *src_text = "int fci_specs(void) { return VAL; }\n";
    const char *spec_one = "*cc1_options:\n+ -DVAL=1\n";
    const char *spec_two = "*cc1_options:\n+ -DVAL=2\n";
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(specs, spec_one, strlen(spec_one), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err), FCI_OK);

    /* Compilers without GCC specs support skip the regression instead of failing. */
    const char *probe_cc[7] = {cc, specs_arg, "-O2", "-c", src, "-o", direct};
    if (!link_test_run(probe_cc, 7U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *argv[7] = {cc, specs_arg, "-O2", "-c", src, "-o", obj};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(!st1.cacheable && !st1.cache_hit && fci_file_exists(obj));
    EXPECT_TRUE(strstr(st1.reason, "-specs") != NULL);

    /* Same command line, different specs content: the object must be rebuilt. */
    EXPECT_EQ_U64(fci_write_file_atomic(specs, spec_two, strlen(spec_two), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit && fci_file_exists(obj));

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8i. PGO profile data is an input: -fprofile-use= must not hit ---- */
void test_profile_use_flag_not_cached(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], profdir[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], direct[FCI_MAX_PATH], prof_arg[FCI_MAX_PATH + 24U];
    (void)snprintf(root, sizeof(root), ".fastci_t_pgo_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(profdir, sizeof(profdir), root, "prof"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(profdir, NULL), FCI_OK);
    (void)snprintf(prof_arg, sizeof(prof_arg), "-fprofile-use=%s", profdir);

    const char *src_text = "int fci_pgo(int x) { return x > 0 ? x * 3 : x - 7; }\n";
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err), FCI_OK);

    /* Compilers that reject an empty profile directory skip the regression. */
    const char *probe_cc[7] = {cc, prof_arg, "-O2", "-c", src, "-o", direct};
    if (!link_test_run(probe_cc, 7U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *argv[7] = {cc, prof_arg, "-O2", "-c", src, "-o", obj};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(!st1.cacheable && !st1.cache_hit && fci_file_exists(obj));
    EXPECT_TRUE(strstr(st1.reason, "-fprofile-use") != NULL);

    /* The profile contents are not in the key, so a second identical call must
     * still compile directly instead of returning a cached object. */
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit && fci_file_exists(obj));

    /* Older profile flag without an =value: it reads .gcda/.gcno implicitly. */
    const char *bp_argv[7] = {cc, "-fbranch-probabilities", "-O2", "-c", src, "-o", obj};
    if (link_test_run(bp_argv, 7U)) {
        fci_ccache_stats_t st3;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, bp_argv, 7U, &st3, &err), FCI_OK);
        EXPECT_TRUE(!st3.cacheable);
        EXPECT_TRUE(strstr(st3.reason, "-fbranch-probabilities") != NULL);
    }

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8i2. GCC -wrapper delegates codegen to an unmodeled program ---- */
void test_wrapper_flag_not_cached(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_wrapper_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int fci_wrapper(void) { return 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *argv[7] = {cc, "-wrapper", "/bin/false,", "-c", src, "-o", obj};
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st, &err), FCI_OK);
    EXPECT_TRUE(!st.cacheable && !st.cache_hit);
    EXPECT_TRUE(strstr(st.reason, "-wrapper") != NULL);

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8i2b. Default cc1 identity is hashed even without -B ---- */
void test_default_cc1_identity_not_stale(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char real_cc1[FCI_MAX_PATH];
    const char *cc1_probe[2] = {cc, "-print-prog-name=cc1"};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = cc1_probe;
    pspec.argc = 2U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    if (fci_proc_run(&pspec, &pres, NULL) != FCI_OK || pres.exit_code != 0 ||
        pres.stdout_len == 0U || pres.stdout_buf == NULL) {
        fci_proc_result_free(&pres);
        return;
    }
    size_t rlen = 0U;
    while (rlen < pres.stdout_len && rlen + 1U < sizeof(real_cc1) &&
           pres.stdout_buf[rlen] != '\n' && pres.stdout_buf[rlen] != '\r') {
        real_cc1[rlen] = pres.stdout_buf[rlen];
        rlen++;
    }
    real_cc1[rlen] = '\0';
    fci_proc_result_free(&pres);
    if (rlen == 0U || !fci_file_exists(real_cc1)) {
        return;
    }

    char root[FCI_MAX_PATH], fakedir[FCI_MAX_PATH], fakecc1[FCI_MAX_PATH], wrapper[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], exe[FCI_MAX_PATH], direct[FCI_MAX_PATH];
    char text[FCI_MAX_PATH + 128U];
    (void)snprintf(root, sizeof(root), ".fastci_t_cc1id_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(fakedir, sizeof(fakedir), root, "fake"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fakecc1, sizeof(fakecc1), root, "fake/cc1"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(wrapper, sizeof(wrapper), root, "fakecc"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(fakedir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *src_text = "int main(void) { return VAL; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err), FCI_OK);

    int  wn = snprintf(text, sizeof(text),
                       "#!/bin/sh\n"
                       "if [ \"$1\" = \"-print-prog-name=cc1\" ]; then printf '%%s\\n' \"$FAKE_CC1\"; exit 0; fi\n"
                       "exec cc -B\"$FAKE_DIR\"/ \"$@\"\n");
    EXPECT_TRUE(wn > 0 && (size_t)wn < sizeof(text));
    EXPECT_EQ_U64(fci_write_file_atomic(wrapper, text, strlen(text), 0755U, &err), FCI_OK);

    int fn = snprintf(text, sizeof(text),
                      "#!/bin/sh\nexec %s \"$@\" -DVAL=1\n", real_cc1);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(text));
    EXPECT_EQ_U64(fci_write_file_atomic(fakecc1, text, strlen(text), 0755U, &err), FCI_OK);

    EXPECT_EQ_U64(setenv("FAKE_CC1", fakecc1, 1), 0);
    EXPECT_EQ_U64(setenv("FAKE_DIR", fakedir, 1), 0);

    const char *probe_cc[5] = {wrapper, "-c", src, "-o", direct};
    if (!link_test_run(probe_cc, 5U)) {
        (void)unsetenv("FAKE_CC1");
        (void)unsetenv("FAKE_DIR");
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    char cdir[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    copts.cache_dir = cdir;
    const char *argv[5] = {wrapper, "-c", src, "-o", obj};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable);

    const char *link_argv[4] = {cc, obj, "-o", exe};
    EXPECT_TRUE(link_test_run(link_argv, 4U));
    {
        const char *run_argv[1] = {exe};
        memset(&pspec, 0, sizeof(pspec));
        pspec.argv = run_argv;
        pspec.argc = 1U;
        memset(&pres, 0, sizeof(pres));
        EXPECT_TRUE(fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 1);
        fci_proc_result_free(&pres);
    }

    (void)snprintf(text, sizeof(text),
                   "#!/bin/sh\nexec %s \"$@\" -DVAL=2\n", real_cc1);
    EXPECT_EQ_U64(fci_write_file_atomic(fakecc1, text, strlen(text), 0755U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit && fci_file_exists(obj));
    EXPECT_TRUE(link_test_run(link_argv, 4U));
    {
        const char *run_argv[1] = {exe};
        memset(&pspec, 0, sizeof(pspec));
        pspec.argv = run_argv;
        pspec.argc = 1U;
        memset(&pres, 0, sizeof(pres));
        EXPECT_TRUE(fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 2);
        fci_proc_result_free(&pres);
    }

    (void)unsetenv("FAKE_CC1");
    (void)unsetenv("FAKE_DIR");
    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8i3. -Xclang file/plugin flags are unmodeled inputs ---- */
void test_xclang_file_flag_not_cached(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_xclang_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int fci_xclang(void) { return 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *argv[9] = {cc, "-Xclang", "-load", "-Xclang", "/nonexistent/fci_plugin.so",
                           "-c", src, "-o", obj};
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 9U, &st, &err), FCI_OK);
    EXPECT_TRUE(!st.cacheable && !st.cache_hit);
    EXPECT_TRUE(strstr(st.reason, "-Xclang") != NULL);

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8i4. -iprefix/-iwithprefix include dirs are unmodeled ---- */
void test_prefix_include_flags_not_cached(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], incdir[FCI_MAX_PATH], hdr[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], prefix[FCI_MAX_PATH + 4U];
    (void)snprintf(root, sizeof(root), ".fastci_t_iprefix_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(incdir, sizeof(incdir), root, "prefix/include"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr, sizeof(hdr), root, "prefix/include/gen.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(incdir, NULL), FCI_OK);
    size_t plen = strlen(root);
    EXPECT_TRUE(plen + 9U < sizeof(prefix));
    (void)snprintf(prefix, sizeof(prefix), "%s/prefix/", root);

    fci_err_t err;
    fci_err_clear(&err);
    const char *hdr_text = "#define GEN 11\n";
    const char *src_text = "#include <gen.h>\nint main(void) { return GEN; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, hdr_text, strlen(hdr_text), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err), FCI_OK);

    const char *argv[9] = {cc, "-iprefix", prefix, "-iwithprefix", "include",
                           "-c", src, "-o", obj};
    if (!link_test_run(argv, 9U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 9U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(!st.cacheable && !st.cache_hit);
    EXPECT_TRUE(strstr(st.reason, "-iprefix") != NULL);

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8i5. Clang -cxx-isystem include dirs are unmodeled ---- */
void test_cxx_isystem_not_cached(void) {
    const char *cxx = fci_getenv("CXX");
    if (cxx == NULL || cxx[0] == '\0') cxx = "clang++";
    const char *probe[2] = {cxx, "--version"};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = probe;
    pspec.argc = 2U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    if (fci_proc_run(&pspec, &pres, NULL) != FCI_OK || pres.exit_code != 0) {
        fci_proc_result_free(&pres);
        return;
    }
    fci_proc_result_free(&pres);

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], incdir[FCI_MAX_PATH], hdr[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_cxxisys_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(incdir, sizeof(incdir), root, "inc"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr, sizeof(hdr), root, "inc/gen.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.cpp"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(incdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *hdr_text = "#define GEN 11\n";
    const char *src_text = "#include <gen.h>\nint main(void) { return GEN; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, hdr_text, strlen(hdr_text), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err), FCI_OK);

    const char *argv[7] = {cxx, "-cxx-isystem", incdir, "-c", src, "-o", obj};
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = argv;
    pspec.argc = 7U;
    memset(&pres, 0, sizeof(pres));
    bool probe_ok = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
    fci_proc_result_free(&pres);
    if (!probe_ok) {
        (void)fci_remove_tree(root, NULL);
        return;
    }
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(!st.cacheable && !st.cache_hit);
    EXPECT_TRUE(strstr(st.reason, "-cxx-isystem") != NULL);

    (void)fci_remove_tree(root, NULL);
}
/* ---- 8l. -Wp,-include reaches the preprocessor outside argv parsing ---- */
void test_wp_include_not_cached(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], hdr[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], direct[FCI_MAX_PATH], wp_arg[FCI_MAX_PATH + 24U];
    (void)snprintf(root, sizeof(root), ".fastci_t_wpinc_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr, sizeof(hdr), root, "forced.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);
    (void)snprintf(wp_arg, sizeof(wp_arg), "-Wp,-include,%s", hdr);

    fci_err_t err;
    fci_err_clear(&err);
    const char *hdr_one = "#define FV 1\n";
    const char *hdr_two = "#define FV 2\n";
    const char *src_text = "int fci_wp(void) { return FV; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, hdr_one, strlen(hdr_one), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err), FCI_OK);

    const char *probe_cc[7] = {cc, wp_arg, "-O2", "-c", src, "-o", direct};
    if (!link_test_run(probe_cc, 7U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *argv[7] = {cc, wp_arg, "-O2", "-c", src, "-o", obj};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(!st1.cacheable && !st1.cache_hit && fci_file_exists(obj));
    EXPECT_TRUE(strstr(st1.reason, "-Wp,") != NULL);

    EXPECT_EQ_U64(fci_write_file_atomic(hdr, hdr_two, strlen(hdr_two), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit && fci_file_exists(obj));

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8m. Preprocessed assembly (.S) must scan its #include graph ---- */
void test_preprocessed_asm_include_not_stale(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], inc[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], direct[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_asmS_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(inc, sizeof(inc), root, "inc.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.S"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *inc_one = "#define AV 1\n";
    const char *inc_two = "#define AV 2\n";
    const char *asm_text = "#include \"inc.h\"\n.text\n.globl fci_asmS\nfci_asmS:\n mov $AV, %eax\n ret\n";
    EXPECT_EQ_U64(fci_write_file_atomic(inc, inc_one, strlen(inc_one), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, asm_text, strlen(asm_text), 0644U, &err), FCI_OK);

    const char *probe_cc[5] = {cc, "-c", src, "-o", direct};
    if (!link_test_run(probe_cc, 5U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *argv[5] = {cc, "-c", src, "-o", obj};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);

    EXPECT_EQ_U64(fci_write_file_atomic(inc, inc_two, strlen(inc_two), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit && fci_file_exists(obj));
    EXPECT_TRUE(link_test_run(probe_cc, 5U));
    fci_digest_t d1, d2;
    EXPECT_EQ_U64(fci_blake3_file(obj, &d1, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_blake3_file(direct, &d2, NULL, &err), FCI_OK);
    EXPECT_TRUE(fci_digest_eq(&d1, &d2));

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8o. __has_include probes the file system during preprocessing ---- */
void test_has_include_not_stale(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], opt[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], direct[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_hasinc_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(opt, sizeof(opt), root, "opt.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *src_text =
        "#if __has_include(\"opt.h\")\n"
        "#define V 1\n"
        "#else\n"
        "#define V 2\n"
        "#endif\n"
        "int fci_hasinc(void) { return V; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err), FCI_OK);

    const char *probe_cc[6] = {cc, "-O2", "-c", src, "-o", direct};
    if (!link_test_run(probe_cc, 6U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *argv[6] = {cc, "-O2", "-c", src, "-o", obj};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);

    /* Creating the probed header changes the preprocessor result. */
    EXPECT_EQ_U64(fci_write_file_atomic(opt, "#define OPT 1\n", 14U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit && fci_file_exists(obj));
    EXPECT_TRUE(link_test_run(probe_cc, 6U));
    fci_digest_t d1, d2;
    EXPECT_EQ_U64(fci_blake3_file(obj, &d1, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_blake3_file(direct, &d2, NULL, &err), FCI_OK);
    EXPECT_TRUE(fci_digest_eq(&d1, &d2));

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8p. C23 #embed bytes are a real input ---- */
void test_embed_file_not_stale(void) {
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = probe;
    pspec.argc = 2U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    if (fci_proc_run(&pspec, &pres, NULL) != FCI_OK || pres.exit_code != 0) {
        fci_proc_result_free(&pres);
        return;
    }
    fci_proc_result_free(&pres);

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], data[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], direct[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_embed_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(data, sizeof(data), root, "data.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(data, "ABCD", 4U, 0644U, &err), FCI_OK);
    const char *src_text =
        "const unsigned char fci_embed_blob[] = {\n"
        "#embed \"data.bin\"\n"
        "};\n"
        "int fci_embed(void) { return fci_embed_blob[0]; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err), FCI_OK);

    /* Compilers without #embed support skip the regression. */
    const char *probe_cc[6] = {cc, "-std=c23", "-c", src, "-o", direct};
    fci_proc_spec_t cspec;
    memset(&cspec, 0, sizeof(cspec));
    cspec.argv = probe_cc;
    cspec.argc = 6U;
    fci_proc_result_t cres;
    memset(&cres, 0, sizeof(cres));
    if (fci_proc_run(&cspec, &cres, NULL) != FCI_OK || cres.exit_code != 0) {
        fci_proc_result_free(&cres);
        (void)fci_remove_tree(root, NULL);
        return;
    }
    fci_proc_result_free(&cres);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *argv[6] = {cc, "-std=c23", "-c", src, "-o", obj};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);

    EXPECT_EQ_U64(fci_write_file_atomic(data, "WXYZ", 4U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit && fci_file_exists(obj));

    /* COFF embeds a build timestamp, so compare the embedded bytes, not the
     * whole object (ELF/Mach-O would be byte-identical). */
    uint8_t *obuf = NULL;
    size_t   olen = 0U;
    EXPECT_EQ_U64(fci_read_file(obj, 1024U * 1024U, &obuf, &olen, &err), FCI_OK);
    bool has_new = false;
    bool has_old = false;
    if (obuf != NULL) {
        for (size_t i = 0U; i + 4U <= olen; ++i) {
            if (memcmp(obuf + i, "WXYZ", 4U) == 0) has_new = true;
            if (memcmp(obuf + i, "ABCD", 4U) == 0) has_old = true;
        }
    }
    free(obuf);
    EXPECT_TRUE(has_new && !has_old);

    (void)fci_remove_tree(root, NULL);
}
/* ---- 8q. Headers in the driver's implicit include path are inputs ---- */
void test_implicit_system_include_not_stale(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], incdir[FCI_MAX_PATH], inc[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], direct[FCI_MAX_PATH], sysroot[FCI_MAX_PATH];
    char sysroot_opt[FCI_MAX_PATH + 16U];
    (void)snprintf(root, sizeof(root), ".fastci_t_sysinc_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sysroot, sizeof(sysroot), root, "sysroot"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(incdir, sizeof(incdir), root, "sysroot/usr/include"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(inc, sizeof(inc), root, "sysroot/usr/include/fci_sys.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(incdir, NULL), FCI_OK);
    (void)snprintf(sysroot_opt, sizeof(sysroot_opt), "--sysroot=%s", sysroot);

    fci_err_t err;
    fci_err_clear(&err);
    const char *h1 = "#define SHV 1\n";
    const char *h2 = "#define SHV 2\n";
    const char *src_text = "#include <fci_sys.h>\nint fci_sys(void) { return SHV; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(inc, h1, strlen(h1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err), FCI_OK);

    /* The header is reachable only through the driver default search path. */
    const char *probe6[7] = {cc, sysroot_opt, "-O2", "-c", src, "-o", direct};
    if (!link_test_run(probe6, 7U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *argv[7] = {cc, sysroot_opt, "-O2", "-c", src, "-o", obj};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);

    EXPECT_EQ_U64(fci_write_file_atomic(inc, h2, strlen(h2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit && fci_file_exists(obj));
    EXPECT_TRUE(link_test_run(probe6, 7U));
    fci_digest_t d1, d2;
    EXPECT_EQ_U64(fci_blake3_file(obj, &d1, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_blake3_file(direct, &d2, NULL, &err), FCI_OK);
    EXPECT_TRUE(fci_digest_eq(&d1, &d2));

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8s. The main source path spelling feeds __FILE__ ---- */
void test_source_path_spelling_not_stale(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], dotted[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], direct[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_filepath_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);
    int dn = snprintf(dotted, sizeof(dotted), "./%s", src);
    EXPECT_TRUE(dn > 0 && (size_t)dn < sizeof(dotted));

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "const char *fci_path(void) { return __FILE__; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *argv[5] = {cc, "-c", src, "-o", obj};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);

    /* Same file, different spelling: __FILE__ changes, so this must rebuild. */
    const char *argv_dot[5] = {cc, "-c", dotted, "-o", obj};
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_dot, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit && fci_file_exists(obj));

    const char *probe_cc[5] = {cc, "-c", dotted, "-o", direct};
    EXPECT_TRUE(link_test_run(probe_cc, 5U));
    fci_digest_t d1, d2;
    EXPECT_EQ_U64(fci_blake3_file(obj, &d1, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_blake3_file(direct, &d2, NULL, &err), FCI_OK);
    EXPECT_TRUE(fci_digest_eq(&d1, &d2));

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8t. -g embeds the working directory (DW_AT_comp_dir) ---- */
void test_debug_info_cwd_not_stale(void) {
#if !defined(FCI_OS_WINDOWS) && defined(FASTCI_TEST_BIN)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char base[FCI_MAX_PATH], root[FCI_MAX_PATH], dir_a[FCI_MAX_PATH], dir_b[FCI_MAX_PATH];
    char cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH], direct[FCI_MAX_PATH];
    char leaf[96];
    EXPECT_EQ_U64(fci_getcwd(base, sizeof(base), NULL), FCI_OK);
    (void)snprintf(leaf, sizeof(leaf), ".fastci_t_dbgcwd_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), base, leaf), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dir_a, sizeof(dir_a), root, "a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dir_b, sizeof(dir_b), root, "b"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(dir_a, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(dir_b, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int fci_dbg(void) { return 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    const char *argv_full[11] = {FASTCI_TEST_BIN, "wrap", "--cache-dir", cdir, "--",
                                 cc, "-g", "-c", src, "-o", obj};

    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv = argv_full;
    spec.argc = 11U;
    spec.cwd  = dir_a;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_TRUE(fci_proc_run(&spec, &res, NULL) == FCI_OK && res.exit_code == 0);
    fci_proc_result_free(&res);

    memset(&spec, 0, sizeof(spec));
    spec.argv = argv_full;
    spec.argc = 11U;
    spec.cwd  = dir_b;
    memset(&res, 0, sizeof(res));
    EXPECT_TRUE(fci_proc_run(&spec, &res, NULL) == FCI_OK && res.exit_code == 0);
    fci_proc_result_free(&res);

    /* Direct compile from b: debug comp_dir must match the second run. */
    const char *probe_cc[8] = {cc, "-g", "-c", src, "-o", direct};
    memset(&spec, 0, sizeof(spec));
    spec.argv = probe_cc;
    spec.argc = 6U;
    spec.cwd  = dir_b;
    memset(&res, 0, sizeof(res));
    EXPECT_TRUE(fci_proc_run(&spec, &res, NULL) == FCI_OK && res.exit_code == 0);
    fci_proc_result_free(&res);

    fci_digest_t d1, d2;
    EXPECT_EQ_U64(fci_blake3_file(obj, &d1, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_blake3_file(direct, &d2, NULL, &err), FCI_OK);
    EXPECT_TRUE(fci_digest_eq(&d1, &d2));

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8u. Assembler listing options create a side output ---- */
void test_asm_listing_not_cached(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    char listing[FCI_MAX_PATH], listing_arg[FCI_MAX_PATH + 16U];
    (void)snprintf(root, sizeof(root), ".fastci_t_asm_listing_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(listing, sizeof(listing), root, "listing.lst"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);
    (void)snprintf(listing_arg, sizeof(listing_arg), "-Wa,-a=%s", listing);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int fci_listing(void) { return 3; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    const char *probe_cc[6] = {cc, listing_arg, "-c", src, "-o", obj};
    if (!link_test_run(probe_cc, 6U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }
    EXPECT_EQ_U64(fci_remove_file(listing), FCI_OK);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, probe_cc, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(!st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(fci_file_exists(listing));
    EXPECT_TRUE(strstr(st1.reason, "-Wa") != NULL);

    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(listing), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, probe_cc, 6U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit && fci_file_exists(obj));
    EXPECT_TRUE(fci_file_exists(listing));

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8v. C++ modules write gcm.cache, which a HIT cannot recreate ---- */
void test_cpp_modules_not_cached(void) {
#if defined(FASTCI_TEST_BIN)
    const char *cxx = fci_getenv("CXX");
    if (cxx == NULL || cxx[0] == '\0') cxx = "g++";
    const char *probe[2] = {cxx, "--version"};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = probe;
    pspec.argc = 2U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    if (fci_proc_run(&pspec, &pres, NULL) != FCI_OK || pres.exit_code != 0) {
        fci_proc_result_free(&pres);
        return;
    }
    fci_proc_result_free(&pres);

    char base[FCI_MAX_PATH], root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], direct[FCI_MAX_PATH], gcm[FCI_MAX_PATH], leaf[96];
    EXPECT_EQ_U64(fci_getcwd(base, sizeof(base), NULL), FCI_OK);
    (void)snprintf(leaf, sizeof(leaf), ".fastci_t_modules_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), base, leaf), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "hdr.cpp"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "hdr.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(gcm, sizeof(gcm), root, "gcm.cache/fci_test_mod.gcm"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "export module fci_test_mod;\nexport int fci_mod(void) { return 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    /* Compilers without GCC-style modules skip the regression. */
    const char *probe_cc[7] = {cxx, "-std=c++20", "-fmodules-ts", "-c", src, "-o", direct};
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv       = probe_cc;
    pspec.argc       = 7U;
    pspec.cwd        = root;
    pspec.timeout_ms = 120000U;
    memset(&pres, 0, sizeof(pres));
    if (fci_proc_run(&pspec, &pres, NULL) != FCI_OK || pres.exit_code != 0) {
        fci_proc_result_free(&pres);
        (void)fci_remove_tree(root, NULL);
        return;
    }
    fci_proc_result_free(&pres);

    const char *fci_full[12] = {FASTCI_TEST_BIN, "wrap", "--cache-dir", cdir, "--",
                                cxx, "-std=c++20", "-fmodules-ts", "-c", src, "-o", obj};
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv       = fci_full;
    pspec.argc       = 12U;
    pspec.cwd        = root;
    pspec.timeout_ms = 120000U;
    memset(&pres, 0, sizeof(pres));
    EXPECT_TRUE(fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
    fci_proc_result_free(&pres);
    EXPECT_TRUE(fci_file_exists(obj));
    EXPECT_TRUE(fci_file_exists(gcm));

    fci_ccache_summary_t sum;
    EXPECT_EQ_U64(fci_ccache_summary(cdir, &sum, &err), FCI_OK);
    EXPECT_EQ_U64(sum.calls, 1U);
    EXPECT_EQ_U64(sum.uncacheable, 1U);
    EXPECT_EQ_U64(sum.hits, 0U);

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8w. -B toolchain tools (as/ld/cc1) are real compiler inputs ---- */
void test_toolchain_prefix_not_stale(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], bindir[FCI_MAX_PATH], wrapper[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], direct1[FCI_MAX_PATH], direct2[FCI_MAX_PATH];
    char bopt[FCI_MAX_PATH + 8U];
    (void)snprintf(root, sizeof(root), ".fastci_t_btools_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(bindir, sizeof(bindir), root, "toolbin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(wrapper, sizeof(wrapper), root, "toolbin/as"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.s"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct1, sizeof(direct1), root, "direct1.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct2, sizeof(direct2), root, "direct2.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(bindir, NULL), FCI_OK);
    (void)snprintf(bopt, sizeof(bopt), "-B%s/", bindir);

    fci_err_t err;
    fci_err_clear(&err);
    const char *asm_text = ".text\n.globl fci_btool\nfci_btool:\n mov $1, %eax\n ret\n";
    const char *wrap1 = "#!/bin/sh\nexec as \"$@\" --defsym fciwrap=1\n";
    const char *wrap2 = "#!/bin/sh\nexec as \"$@\" --defsym fciwrap=2\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, asm_text, strlen(asm_text), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(wrapper, wrap1, strlen(wrap1), 0755U, &err), FCI_OK);

    const char *cc1[6] = {cc, bopt, "-c", src, "-o", direct1};
    if (!link_test_run(cc1, 6U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }
    EXPECT_EQ_U64(fci_write_file_atomic(wrapper, wrap2, strlen(wrap2), 0755U, &err), FCI_OK);
    const char *cc2[6] = {cc, bopt, "-c", src, "-o", direct2};
    EXPECT_TRUE(link_test_run(cc2, 6U));
    fci_digest_t d1, d2;
    EXPECT_EQ_U64(fci_blake3_file(direct1, &d1, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_blake3_file(direct2, &d2, NULL, &err), FCI_OK);
    if (fci_digest_eq(&d1, &d2)) {
        /* The driver ignored the -B assembler (e.g. integrated as): skip. */
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    EXPECT_EQ_U64(fci_write_file_atomic(wrapper, wrap1, strlen(wrap1), 0755U, &err), FCI_OK);
    const char *argv[6] = {cc, bopt, "-c", src, "-o", obj};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);

    EXPECT_EQ_U64(fci_write_file_atomic(wrapper, wrap2, strlen(wrap2), 0755U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit && fci_file_exists(obj));
    EXPECT_EQ_U64(fci_blake3_file(obj, &d1, NULL, &err), FCI_OK);
    EXPECT_TRUE(fci_digest_eq(&d1, &d2));

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8ad. GCC implicit header.gch (PCH) is part of the compile key ---- */
void test_implicit_gch_not_stale(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], foo[FCI_MAX_PATH], gch[FCI_MAX_PATH];
    char orig[FCI_MAX_PATH], alt[FCI_MAX_PATH], altgch[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], app[FCI_MAX_PATH], direct[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_gch_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(foo, sizeof(foo), root, "foo.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(gch, sizeof(gch), root, "foo.h.gch"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(orig, sizeof(orig), root, "orig.gch"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(alt, sizeof(alt), root, "alt.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(altgch, sizeof(altgch), root, "alt.h.gch"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *foo_text = "#define VAL 1\n";
    const char *alt_text = "#define VAL 2\n";
    const char *src_text = "#include \"foo.h\"\nint main(void) { return VAL; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(foo, foo_text, strlen(foo_text), 0644U, &err),
                  FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(alt, alt_text, strlen(alt_text), 0644U, &err),
                  FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err),
                  FCI_OK);

    const char *pch1[6] = {cc, "-x", "c-header", foo, "-o", gch};
    if (!link_test_run(pch1, 6U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }
    EXPECT_EQ_U64(fci_copy_file(gch, orig, &err), FCI_OK);
    const char *pch2[6] = {cc, "-x", "c-header", alt, "-o", altgch};
    if (!link_test_run(pch2, 6U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    /* Only run the cache assertion if this compiler really consumes the
     * implicit PCH when the header is unchanged. */
    EXPECT_EQ_U64(fci_copy_file(altgch, gch, &err), FCI_OK);
    const char *direct_cc[4] = {cc, src, "-o", direct};
    int dcode = 0;
    const char *run_direct[1] = {direct};
    if (!link_test_run(direct_cc, 4U) ||
        !link_test_exit(run_direct, 1U, &dcode) || dcode != 2) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    EXPECT_EQ_U64(fci_copy_file(orig, gch, &err), FCI_OK);
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *compile[5] = {cc, "-c", src, "-o", obj};
    const char *link[4]     = {cc, obj, "-o", app};
    const char *run_app[1]  = {app};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, compile, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(link_test_run(link, 4U));
    EXPECT_TRUE(link_test_exit(run_app, 1U, &dcode) && dcode == 1);

    /* Same header bytes and mtime, different PCH content -> must miss. */
    EXPECT_EQ_U64(fci_copy_file(altgch, gch, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, compile, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit);
    EXPECT_TRUE(link_test_run(link, 4U));
    EXPECT_TRUE(link_test_exit(run_app, 1U, &dcode) && dcode == 2);

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8y. Apple framework include layouts resolve in the dep scanner ---- */
void test_framework_include_resolution(void) {
    char root[FCI_MAX_PATH], fwdir[FCI_MAX_PATH], hdr[FCI_MAX_PATH], src[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_fw_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(fwdir, sizeof(fwdir), root,
                               "Frameworks/Foo.framework/Headers"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr, sizeof(hdr), fwdir, "Foo.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(fwdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *h1 = "#define FW 1\n";
    const char *h2 = "#define FW 2\n";
    const char *src_text = "#include <Foo/Foo.h>\nint main(void) { return FW; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, h1, strlen(h1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err), FCI_OK);

    const char *ent[1] = {"main.c"};
    const char *inc[1] = {"Frameworks"};
    fci_dep_scan_result_t r1, r2;
    memset(&r1, 0, sizeof(r1));
    memset(&r2, 0, sizeof(r2));
    EXPECT_EQ_U64(fci_dep_scan_c(root, ent, 1U, inc, 1U, false, &r1, &err), FCI_OK);
    EXPECT_EQ_U64(r1.files_scanned, 2U);
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, h2, strlen(h2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan_c(root, ent, 1U, inc, 1U, false, &r2, &err), FCI_OK);
    EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
    fci_dep_scan_result_free(&r1);
    fci_dep_scan_result_free(&r2);

    (void)fci_remove_tree(root, NULL);
}
/* ---- 8z. FastCi caches -F framework headers and invalidates them ---- */
void test_framework_include_cache(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    char root[FCI_MAX_PATH], fwdir[FCI_MAX_PATH], hdr[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], exe[FCI_MAX_PATH], direct[FCI_MAX_PATH], direct2[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_fwc_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(fwdir, sizeof(fwdir), root,
                               "Frameworks/Foo.framework/Headers"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr, sizeof(hdr), fwdir, "Foo.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "unit"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct2, sizeof(direct2), root, "direct2.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(fwdir, NULL), FCI_OK);

    char fwopt[FCI_MAX_PATH * 2U];
    (void)snprintf(fwopt, sizeof(fwopt), "-F%s/Frameworks", root);

    fci_err_t err;
    fci_err_clear(&err);
    const char *h1 = "#define FW 1\n";
    const char *h2 = "#define FW 2\n";
    const char *src_text = "#include <Foo/Foo.h>\nint main(void) { return FW; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, h1, strlen(h1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err), FCI_OK);

    const char *probe[6] = {cc, fwopt, "-c", src, "-o", direct};
    if (!link_test_run(probe, 6U)) {
        if (strcmp(cc, "clang") == 0) {
            (void)fci_remove_tree(root, NULL);
            return;
        }
        cc = "clang";
        const char *probe_clang[6] = {cc, fwopt, "-c", src, "-o", direct};
        if (!link_test_run(probe_clang, 6U)) {
            (void)fci_remove_tree(root, NULL);
            return;
        }
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    /* cache dir under the sandbox */
    char cdir[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    copts.cache_dir = cdir;

    const char *argv[6] = {cc, fwopt, "-c", src, "-o", obj};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);

    const char *link_argv[4] = {cc, obj, "-o", exe};
    EXPECT_TRUE(link_test_run(link_argv, 4U));
    {
        const char *run_argv[1] = {exe};
        fci_proc_spec_t spec;
        memset(&spec, 0, sizeof(spec));
        spec.argv = run_argv;
        spec.argc = 1U;
        fci_proc_result_t res;
        memset(&res, 0, sizeof(res));
        EXPECT_TRUE(fci_proc_run(&spec, &res, NULL) == FCI_OK && res.exit_code == 1);
        fci_proc_result_free(&res);
    }

    EXPECT_EQ_U64(fci_write_file_atomic(hdr, h2, strlen(h2), 0644U, &err), FCI_OK);
    const char *probe2[6] = {cc, fwopt, "-c", src, "-o", direct2};
    EXPECT_TRUE(link_test_run(probe2, 6U));
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit && fci_file_exists(obj));
    EXPECT_TRUE(link_test_run(link_argv, 4U));
    {
        const char *run_argv[1] = {exe};
        fci_proc_spec_t spec;
        memset(&spec, 0, sizeof(spec));
        spec.argv = run_argv;
        spec.argc = 1U;
        fci_proc_result_t res;
        memset(&res, 0, sizeof(res));
        EXPECT_TRUE(fci_proc_run(&spec, &res, NULL) == FCI_OK && res.exit_code == 2);
        fci_proc_result_free(&res);
    }

    (void)fci_remove_tree(root, NULL);
#endif
}
void test_compile_cache_cross_process_gc(void) {
    int  failed_before = g_failed;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_ccgc_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

#if defined(FCI_OS_WINDOWS)
    char cache_prefix[FCI_MAX_PATH];
    char long_rel[96];
    (void)snprintf(long_rel, sizeof(long_rel), ".fastci_t_ccgc_cache_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cache_prefix, sizeof(cache_prefix), cwd, long_rel), FCI_OK);
    (void)snprintf(cache, sizeof(cache), "%s", cache_prefix);
    size_t off = strlen(cache);
    for (unsigned k = 0U; k < 3U; ++k) {
        char part[81];
        memset(part, (int)('m' + k), 80U);
        part[80] = '\0';
        int n = snprintf(cache + off, sizeof(cache) - off, "/%s", part);
        EXPECT_TRUE(n > 0 && off + (size_t)n < sizeof(cache));
        off += (size_t)n;
    }
    EXPECT_TRUE(off > 260U);
    EXPECT_EQ_U64(fci_mkdir_p(cache, NULL), FCI_OK);
#else
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cache, NULL), FCI_OK);
#endif

    enum { WORKERS = 4 };
    static char s_wdir[WORKERS][FCI_MAX_PATH];
    static char s_src[WORKERS][FCI_MAX_PATH];
    static char s_obj[WORKERS][FCI_MAX_PATH];
    static char s_exe[WORKERS][FCI_MAX_PATH];
    cc_stress_worker_t args[WORKERS];
    memset(args, 0, sizeof(args));

    fci_err_t err;
    fci_err_clear(&err);
    for (unsigned i = 0U; i < WORKERS; ++i) {
        char wrel[32];
        (void)snprintf(wrel, sizeof(wrel), "w%u", i);
        EXPECT_EQ_U64(fci_path_join(s_wdir[i], FCI_MAX_PATH, root, wrel), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(s_wdir[i], NULL), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(s_src[i], FCI_MAX_PATH, s_wdir[i], "unit.c"), FCI_OK);
#if defined(_MSC_VER)
        EXPECT_EQ_U64(fci_path_join(s_obj[i], FCI_MAX_PATH, s_wdir[i], "unit.obj"), FCI_OK);
#else
        EXPECT_EQ_U64(fci_path_join(s_obj[i], FCI_MAX_PATH, s_wdir[i], "unit.o"), FCI_OK);
#endif
#if defined(FCI_OS_WINDOWS)
        EXPECT_EQ_U64(fci_path_join(s_exe[i], FCI_MAX_PATH, s_wdir[i], "unit.exe"), FCI_OK);
#else
        EXPECT_EQ_U64(fci_path_join(s_exe[i], FCI_MAX_PATH, s_wdir[i], "unit.bin"), FCI_OK);
#endif
        char text[128];
        int  n = snprintf(text, sizeof(text), "int main(void) { return %d; }\n", 10 + (int)i);
        EXPECT_TRUE(n > 0 && (size_t)n < sizeof(text));
        EXPECT_EQ_U64(fci_write_file_atomic(s_src[i], text, (size_t)n, 0644U, &err), FCI_OK);

        args[i].cache_dir = cache;
        args[i].src       = s_src[i];
        args[i].obj       = s_obj[i];
        args[i].exe       = s_exe[i];
        args[i].expect    = 10 + (int)i;
    }

    /* Phase 1 seeds the cache; phase 2 deletes the objects and must hit. */
    EXPECT_TRUE(cc_stress_batch(cache, args, WORKERS, "4096", 1U));
    EXPECT_TRUE(cc_stress_batch(cache, args, WORKERS, "4096", 1U));

    fci_ccache_summary_t sum;
    memset(&sum, 0, sizeof(sum));
    EXPECT_EQ_U64(fci_ccache_summary(cache, &sum, &err), FCI_OK);
    EXPECT_TRUE(sum.hits >= WORKERS);
    EXPECT_EQ_U64(sum.failed, 0U);

    /* Phase 3: same source size+mtime, different return value. A statcache that
     * trusts mtime/size would restore the old object and the program would
     * return 10+i instead of 20+i. */
    for (unsigned i = 0U; i < WORKERS; ++i) {
        char text[128];
        int  n = snprintf(text, sizeof(text), "int main(void) { return %d; }\n", 10 + (int)i);
        EXPECT_TRUE(n > 0 && (size_t)n < sizeof(text));
        char *pos = strstr(text, "return ");
        EXPECT_TRUE(pos != NULL);
        if (pos == NULL) continue;
        size_t mut_off = (size_t)(pos - text) + 7U;
        EXPECT_TRUE(mut_off < (size_t)n && text[mut_off] >= '1' && text[mut_off] <= '3');
        fci_stat_t st;
        EXPECT_EQ_U64(fci_stat(s_src[i], &st), FCI_OK);
        EXPECT_TRUE(test_overwrite_preserve_mtime(s_src[i], mut_off, (uint8_t)'2', st.mtime_ns));
        args[i].expect = 20 + (int)i;
    }

    /* Aggressive GC forces evictions while workers restore/compile; correctness
     * must hold whether each compile is a hit or a miss. */
    EXPECT_TRUE(cc_stress_batch(cache, args, WORKERS, "0", 1U));
    EXPECT_TRUE(cc_stress_batch(cache, args, WORKERS, "0", 2U));

    if (g_failed != failed_before) {
        const char *keep = getenv("FASTCI_TEST_KEEP");
        if (keep != NULL && keep[0] != '\0') {
            fprintf(stderr, "KEEP compile-cache stress workspace: %s (cache %s)\n", root, cache);
            return;
        }
    }
    (void)fci_remove_tree(root, NULL);
#if defined(FCI_OS_WINDOWS)
    (void)fci_remove_tree(cache_prefix, NULL);
#endif
}
/* A compile hit must never be reported when an output blob is missing or
 * unreadable: the wrapper has to recompile. Delete only the non-empty output
 * blob (metadata/log blobs are zero bytes) and prove the next call rebuilds. */
void test_compile_cache_missing_blob(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], exe[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_ccblob_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
#if defined(_MSC_VER)
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
#else
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
#endif
#if defined(FCI_OS_WINDOWS)
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "unit.exe"), FCI_OK);
#else
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "unit.bin"), FCI_OK);
#endif

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int main(void) { return 30; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    cc_stress_worker_t w;
    memset(&w, 0, sizeof(w));
    w.cache_dir = cache;
    w.src       = src;
    w.obj       = obj;
    w.exe       = exe;
    w.expect    = 30;
    cc_stress_worker(&w);
    EXPECT_TRUE(w.ok);

    char blobs[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(blobs, sizeof(blobs), cache, "blobs"), FCI_OK);
    fci_str_list_t files;
    memset(&files, 0, sizeof(files));
    EXPECT_EQ_U64(fci_walk_files(blobs, true, &files, &err), FCI_OK);
    unsigned removed = 0U;
    for (size_t i = 0U; i < files.count; ++i) {
        char full[FCI_MAX_PATH];
        if (fci_path_join(full, sizeof(full), blobs, files.paths[i]) != FCI_OK) {
            continue;
        }
        fci_stat_t st;
        if (fci_stat(full, &st) == FCI_OK && st.exists && !st.is_dir && st.size > 0U &&
            fci_remove_file(full) == FCI_OK) {
            removed++;
        }
    }
    fci_str_list_free(&files);
    EXPECT_TRUE(removed >= 1U);

    /* The metadata blob is still present; the output blob is not. This must be
     * a miss (recompile), never a hit that leaves the object missing. */
    cc_stress_worker(&w);
    EXPECT_TRUE(w.ok);
    EXPECT_TRUE(fci_file_exists(obj));

    (void)fci_remove_tree(root, NULL);
}
/* ---- 12. Multi-language compiler wrapper (simulated rustc / RUSTC_WRAPPER & esbuild) ---- */
void test_multilang_wrap_cache(void) {
#if !defined(FCI_OS_WINDOWS)
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], out_dir[FCI_MAX_PATH];
    char fake_rustc[FCI_MAX_PATH], rs_src[FCI_MAX_PATH], ext_rlib[FCI_MAX_PATH];
    char out_rlib[FCI_MAX_PATH], out_dep[FCI_MAX_PATH], deps_arg[FCI_MAX_PATH + 16U];
    char native_lib[FCI_MAX_PATH];
    char fake_esb[FCI_MAX_PATH], ts_entry[FCI_MAX_PATH], ts_dep[FCI_MAX_PATH], js_out[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_wrap_%llu", (unsigned long long)fci_now_ns());

    EXPECT_EQ_U64(fci_path_join(cdir,       sizeof(cdir),       root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_dir,    sizeof(out_dir),    root, "out"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fake_rustc, sizeof(fake_rustc), root, "bin/rustc"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rs_src,     sizeof(rs_src),     root, "src/lib.rs"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ext_rlib,   sizeof(ext_rlib),   root, "deps/libfoo.rlib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_rlib,   sizeof(out_rlib),   root, "out/libdemo.rlib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_dep,    sizeof(out_dep),    root, "out/demo.d"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(native_lib, sizeof(native_lib), out_dir, "libnative.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fake_esb,   sizeof(fake_esb),   root, "bin/esbuild"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ts_entry,   sizeof(ts_entry),   root, "web/app.ts"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ts_dep,     sizeof(ts_dep),     root, "web/dep.ts"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(js_out,     sizeof(js_out),     root, "out/bundle.js"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(out_dir, &err), FCI_OK);

    const char *rustc_sh =
        "#!/bin/sh\n"
        "if [ \"$1\" = \"--version\" ] || [ \"$1\" = \"-vV\" ]; then echo 'rustc 1.85.0-mock'; exit 0; fi\n"
        "odir=''\ncrate=''\n"
        "while [ $# -gt 0 ]; do\n"
        "  case \"$1\" in\n"
        "    --out-dir) odir=\"$2\"; shift 2 ;;\n"
        "    --crate-name) crate=\"$2\"; shift 2 ;;\n"
        "    *) shift ;;\n"
        "  esac\n"
        "done\n"
        "printf 'RLIB-%s' \"$crate\" > \"$odir/lib${crate}.rlib\"\n"
        "printf '%s.rlib: lib.rs\\n' \"$crate\" > \"$odir/${crate}.d\"\n";

    const char *esb_sh =
        "#!/bin/sh\n"
        "if [ \"$1\" = \"--version\" ]; then echo '0.25.0-mock'; exit 0; fi\n"
        "for a in \"$@\"; do\n"
        "  case \"$a\" in\n"
        "    --outfile=*) printf 'BUNDLE-OK' > \"${a#--outfile=}\" ;;\n"
        "  esac\n"
        "done\n";

    EXPECT_EQ_U64(fci_write_file_atomic(fake_rustc, rustc_sh, strlen(rustc_sh), 0755U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(fake_esb,   esb_sh,   strlen(esb_sh),   0755U, &err), FCI_OK);
    const char *rs_text =
        "const E: &str = env!(\"FASTCI_RUST_ENV_PROBE\");\n"
        "pub fn demo() -> i32 { 42 }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(rs_src, rs_text, strlen(rs_text), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(ext_rlib, "EXT-V1", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(native_lib, "NATIVE-V1", 9U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(ts_entry, "import { x } from './dep';\nconsole.log(x);\n", 43U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(ts_dep,   "export const x = 1;\n", 20U, 0644U, &err), FCI_OK);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;

    test_env_slot_t env_saved[4] = {
        {"FASTCI_RUST_ENV_PROBE", false, NULL},
        {"MACOSX_DEPLOYMENT_TARGET", false, NULL},
        {"SOURCE_DATE_EPOCH", false, NULL},
        {"RUST_TARGET_PATH", false, NULL}
    };
    test_env_save_all(env_saved, 4U);
    test_env_set_var("FASTCI_RUST_ENV_PROBE", "one");

    /* Rust Cargo RUSTC_WRAPPER style invocation. Cargo always passes
     * `-L dependency=<deps>`, even for a crate with no external crates. */
    char ext_arg[FCI_MAX_PATH + 16U];
    (void)snprintf(ext_arg, sizeof(ext_arg), "foo=%s", ext_rlib);
    (void)snprintf(deps_arg, sizeof(deps_arg), "dependency=%s", out_dir);
    const char *r_argv[14] = {
        fake_rustc, "--crate-name", "demo", "--crate-type", "rlib",
        "--emit=dep-info,link", "--out-dir", out_dir, "--extern", ext_arg,
        "-L", deps_arg, "-O", rs_src
    };

    fci_ccache_stats_t r1, r2, r3, r4, r5, r6;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, r_argv, 14U, &r1, &err), FCI_OK);
    EXPECT_EQ_U64(r1.exit_code, 0);
    EXPECT_TRUE(r1.cacheable && !r1.cache_hit);
    EXPECT_STREQ(r1.tool_kind, "rustc");
    EXPECT_TRUE(fci_file_exists(out_rlib) && fci_file_exists(out_dep));

    /* Delete both outputs -> warm HIT must restore both .rlib and .d */
    EXPECT_EQ_U64(fci_remove_file(out_rlib), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(out_dep), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, r_argv, 14U, &r2, &err), FCI_OK);
    EXPECT_EQ_U64(r2.exit_code, 0);
    EXPECT_TRUE(r2.cache_hit);
    EXPECT_TRUE(fci_file_exists(out_rlib) && fci_file_exists(out_dep));

    /* A native archive found through -L dependency= is a codegen input even
     * when no --extern names it (Rust #[link] attributes). */
    EXPECT_EQ_U64(fci_write_file_atomic(native_lib, "NATIVE-V2", 9U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, r_argv, 14U, &r3, &err), FCI_OK);
    EXPECT_EQ_U64(r3.exit_code, 0);
    EXPECT_TRUE(!r3.cache_hit);

    /* Mutating --extern dependency crate MUST invalidate Rust cache */
    EXPECT_EQ_U64(fci_write_file_atomic(ext_rlib, "EXT-V2-CHANGED", 14U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, r_argv, 14U, &r4, &err), FCI_OK);
    EXPECT_EQ_U64(r4.exit_code, 0);
    EXPECT_TRUE(!r4.cache_hit);

    /* Same inputs -> hit; changing a compile-time env! operand must miss. */
    EXPECT_EQ_U64(fci_ccache_exec(&copts, r_argv, 14U, &r5, &err), FCI_OK);
    EXPECT_TRUE(r5.cache_hit);
    test_env_set_var("FASTCI_RUST_ENV_PROBE", "two");
    EXPECT_EQ_U64(fci_ccache_exec(&copts, r_argv, 14U, &r6, &err), FCI_OK);
    EXPECT_TRUE(!r6.cache_hit);

    /* Custom --sysroot contents and --target JSON file must be in the key. */
    char sysroot_dir[FCI_MAX_PATH], sysroot_lib[FCI_MAX_PATH], sysroot_std[FCI_MAX_PATH];
    char target_json[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(sysroot_dir, sizeof(sysroot_dir), root, "sysroot"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sysroot_lib, sizeof(sysroot_lib), sysroot_dir,
                                "lib/rustlib/x86_64-mock/lib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sysroot_std, sizeof(sysroot_std), sysroot_lib,
                                "libstd-mock.rlib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(target_json, sizeof(target_json), root, "target.json"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(sysroot_lib, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(sysroot_std, "STD-V1", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(target_json, "{\"llvm-target\":\"mock-v1\"}",
                                        25U, 0644U, &err), FCI_OK);
    const char *r_sys_argv[17] = {
        fake_rustc, "--crate-name", "demo", "--crate-type", "rlib",
        "--emit=dep-info,link", "--out-dir", out_dir, "--extern", ext_arg,
        "-L", deps_arg, "--sysroot", sysroot_dir, "--target", target_json, rs_src
    };
    fci_ccache_stats_t r7, r8, r9, r10, r11, r12;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, r_sys_argv, 17U, &r7, &err), FCI_OK);
    EXPECT_EQ_U64(r7.exit_code, 0);
    EXPECT_TRUE(r7.cacheable && !r7.cache_hit);
    EXPECT_EQ_U64(fci_remove_file(out_rlib), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(out_dep), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, r_sys_argv, 17U, &r8, &err), FCI_OK);
    EXPECT_TRUE(r8.cache_hit);
    /* Mutating a std rlib under the custom sysroot must invalidate. */
    EXPECT_EQ_U64(fci_write_file_atomic(sysroot_std, "STD-V2-LONGER", 13U, 0644U, &err),
                  FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, r_sys_argv, 17U, &r9, &err), FCI_OK);
    EXPECT_EQ_U64(r9.exit_code, 0);
    EXPECT_TRUE(!r9.cache_hit);
    /* Editing the custom target-spec JSON must invalidate. */
    const char *target_v2 = "{\"llvm-target\":\"mock-v2-longer\"}";
    EXPECT_EQ_U64(fci_write_file_atomic(target_json, target_v2, strlen(target_v2), 0644U,
                                        &err), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, r_sys_argv, 17U, &r10, &err), FCI_OK);
    EXPECT_EQ_U64(r10.exit_code, 0);
    EXPECT_TRUE(!r10.cache_hit);
    /* Codegen/deployment env participates in the rustc key too. */
    test_env_set_var("MACOSX_DEPLOYMENT_TARGET", "13.0");
    EXPECT_EQ_U64(fci_ccache_exec(&copts, r_sys_argv, 17U, &r11, &err), FCI_OK);
    EXPECT_EQ_U64(r11.exit_code, 0);
    EXPECT_TRUE(!r11.cache_hit);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, r_sys_argv, 17U, &r12, &err), FCI_OK);
    EXPECT_TRUE(r12.cache_hit);

    /* RUST_TARGET_PATH resolution: a target JSON found there is hashed, and a
     * single-path search with no matching JSON must not crash or fail. */
    char target_dir[FCI_MAX_PATH], tgt_env_json[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(target_dir, sizeof(target_dir), root, "targets"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(tgt_env_json, sizeof(tgt_env_json), target_dir,
                                "custom-target.json"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(target_dir, &err), FCI_OK);
    static const char k_tgt_v1[] = "{\"llvm-target\":\"env-v1\"}";
    static const char k_tgt_v2[] = "{\"llvm-target\":\"env-v2-longer\"}";
    EXPECT_EQ_U64(fci_write_file_atomic(tgt_env_json, k_tgt_v1, sizeof(k_tgt_v1) - 1U,
                                        0644U, &err), FCI_OK);
    test_env_set_var("RUST_TARGET_PATH", target_dir);
    const char *r_tgt_argv[17] = {
        fake_rustc, "--crate-name", "demo", "--crate-type", "rlib",
        "--emit=dep-info,link", "--out-dir", out_dir, "--extern", ext_arg,
        "-L", deps_arg, "--sysroot", sysroot_dir, "--target", "custom-target", rs_src
    };
    fci_ccache_stats_t r13, r14, r15, r16;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, r_tgt_argv, 17U, &r13, &err), FCI_OK);
    EXPECT_TRUE(r13.exit_code == 0 && r13.cacheable && !r13.cache_hit);
    EXPECT_EQ_U64(fci_remove_file(out_rlib), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, r_tgt_argv, 17U, &r14, &err), FCI_OK);
    EXPECT_TRUE(r14.cache_hit);
    EXPECT_EQ_U64(fci_write_file_atomic(tgt_env_json, k_tgt_v2, sizeof(k_tgt_v2) - 1U,
                                        0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, r_tgt_argv, 17U, &r15, &err), FCI_OK);
    EXPECT_TRUE(!r15.cache_hit);
    const char *r_missing_argv[17] = {
        fake_rustc, "--crate-name", "demo", "--crate-type", "rlib",
        "--emit=dep-info,link", "--out-dir", out_dir, "--extern", ext_arg,
        "-L", deps_arg, "--sysroot", sysroot_dir, "--target", "missing-target", rs_src
    };
    EXPECT_EQ_U64(fci_ccache_exec(&copts, r_missing_argv, 17U, &r16, &err), FCI_OK);
    EXPECT_TRUE(r16.exit_code == 0 && r16.cacheable);
    test_env_restore_all(env_saved, 4U);

    /* esbuild single-outfile caching + TS transitive dependency invalidation */
    char of_arg[FCI_MAX_PATH + 16U];
    (void)snprintf(of_arg, sizeof(of_arg), "--outfile=%s", js_out);
    const char *e_argv[4] = {fake_esb, ts_entry, "--bundle", of_arg};
    fci_ccache_stats_t e1, e2, e3, e4, e5, e6;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, e_argv, 4U, &e1, &err), FCI_OK);
    EXPECT_EQ_U64(e1.exit_code, 0);
    EXPECT_TRUE(e1.cacheable && !e1.cache_hit);
    EXPECT_STREQ(e1.tool_kind, "esbuild");
    EXPECT_TRUE(fci_file_exists(js_out));

    EXPECT_EQ_U64(fci_remove_file(js_out), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, e_argv, 4U, &e2, &err), FCI_OK);
    EXPECT_EQ_U64(e2.exit_code, 0);
    EXPECT_TRUE(e2.cache_hit && fci_file_exists(js_out));

    EXPECT_EQ_U64(fci_write_file_atomic(ts_dep, "export const x = 999;\n", 22U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, e_argv, 4U, &e3, &err), FCI_OK);
    EXPECT_EQ_U64(e3.exit_code, 0);
    EXPECT_TRUE(!e3.cache_hit);

    /* Simple-language keys include codegen env (SOURCE_DATE_EPOCH, ...). */
    test_env_set_var("SOURCE_DATE_EPOCH", "1700000000");
    EXPECT_EQ_U64(fci_ccache_exec(&copts, e_argv, 4U, &e4, &err), FCI_OK);
    EXPECT_EQ_U64(e4.exit_code, 0);
    EXPECT_TRUE(!e4.cache_hit);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, e_argv, 4U, &e5, &err), FCI_OK);
    EXPECT_TRUE(e5.cache_hit);
    test_env_set_var("SOURCE_DATE_EPOCH", "1700000001");
    EXPECT_EQ_U64(fci_ccache_exec(&copts, e_argv, 4U, &e6, &err), FCI_OK);
    EXPECT_EQ_U64(e6.exit_code, 0);
    EXPECT_TRUE(!e6.cache_hit);

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 16. Compiler wrapper @file.rsp expansion + cached toolchain version fingerprint ---- */
void test_ccache_rsp_and_toolchain_fingerprint(void) {
#if !defined(FCI_OS_WINDOWS)
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], rsp_outer[FCI_MAX_PATH], rsp_inner[FCI_MAX_PATH];
    char tc_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rsp_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir,      sizeof(cdir),      root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src,       sizeof(src),       root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj,       sizeof(obj),       root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rsp_outer, sizeof(rsp_outer), root, "outer.rsp"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rsp_inner, sizeof(rsp_inner), root, "inner.rsp"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(tc_dir,    sizeof(tc_dir),    cdir, "toolchains"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *c_body = "#ifndef VAL\n#define VAL 1\n#endif\nint fci_rsp_fn(void) { return VAL; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, c_body, strlen(c_body), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(rsp_inner, "-DVAL=7\n", 8U, 0644U, &err), FCI_OK);

    char outer_body[FCI_MAX_PATH * 3U];
    int  on = snprintf(outer_body, sizeof(outer_body), "-c -O1 @%s \"%s\" -o \"%s\"\n",
                       rsp_inner, src, obj);
    EXPECT_TRUE(on > 0 && (size_t)on < sizeof(outer_body));
    EXPECT_EQ_U64(fci_write_file_atomic(rsp_outer, outer_body, (size_t)on, 0644U, &err), FCI_OK);

    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') {
        cc = "cc";
    }
    char at_outer[FCI_MAX_PATH + 4U];
    (void)snprintf(at_outer, sizeof(at_outer), "@%s", rsp_outer);
    const char *argv_rsp[2] = {cc, at_outer};

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;

    /* Run 1: cold compile via nested @outer.rsp -> @inner.rsp */
    fci_ccache_stats_t s1, s2, s3;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_rsp, 2U, &s1, &err), FCI_OK);
    EXPECT_EQ_U64(s1.exit_code, 0);
    EXPECT_TRUE(s1.cacheable && !s1.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));
    EXPECT_TRUE(fci_is_dir(tc_dir));

    /* Run 2: remove .o -> warm cache HIT from @file.rsp */
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_rsp, 2U, &s2, &err), FCI_OK);
    EXPECT_EQ_U64(s2.exit_code, 0);
    EXPECT_TRUE(s2.cache_hit && fci_file_exists(obj));

    /* Run 3: mutate flag inside nested @inner.rsp -> MUST invalidate and MISS */
    EXPECT_EQ_U64(fci_write_file_atomic(rsp_inner, "-DVAL=99\n", 9U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_rsp, 2U, &s3, &err), FCI_OK);
    EXPECT_EQ_U64(s3.exit_code, 0);
    EXPECT_TRUE(!s3.cache_hit);

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 16b. Compiler sub-tool identity must follow PATH (as/ld lookup) ---- */
void test_ccache_toolset_path_identity(void) {
#if !defined(FCI_OS_WINDOWS)
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    char compiler[FCI_MAX_PATH], as1[FCI_MAX_PATH], as2[FCI_MAX_PATH];
    char path1[FCI_MAX_PATH * 2U], path2[FCI_MAX_PATH * 2U];
    (void)snprintf(root, sizeof(root), ".fastci_t_toolset_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir,     sizeof(cdir),     root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(compiler, sizeof(compiler), root, "bin/fakecc"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(as1,      sizeof(as1),      root, "tools1/as"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(as2,      sizeof(as2),      root, "tools2/as"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src,      sizeof(src),      root, "src/unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj,      sizeof(obj),      root, "unit.o"), FCI_OK);
    {
        char t1dir[FCI_MAX_PATH], t2dir[FCI_MAX_PATH];
        if (fci_path_join(t1dir, sizeof(t1dir), root, "tools1") == FCI_OK &&
            fci_path_join(t2dir, sizeof(t2dir), root, "tools2") == FCI_OK) {
            (void)snprintf(path1, sizeof(path1), "%s:/usr/bin:/bin", t1dir);
            (void)snprintf(path2, sizeof(path2), "%s:/usr/bin:/bin", t2dir);
        } else {
            path1[0] = '\0';
            path2[0] = '\0';
        }
    }

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);

    /* Fake driver: the compile result depends on whichever `as` PATH resolves;
     * -print-search-dirs names no tool directory so cc_tool_resolve() must use
     * PATH for as/ld, as it does for a real GCC install. */
    static const char k_cc_script[] =
        "#!/bin/sh\n"
        "for a in \"$@\"; do\n"
        "  case \"$a\" in\n"
        "    --version) printf 'fakecc 1.0\\n'; exit 0 ;;\n"
        "    -dumpmachine) printf 'x86_64-fake\\n'; exit 0 ;;\n"
        "    -print-search-dirs) printf 'install: /nonexistent/\\n"
        "programs: =/nonexistent/\\nlibraries: =/nonexistent/\\n'; exit 0 ;;\n"
        "  esac\n"
        "done\n"
        "is_e=0; is_v=0\n"
        "for a in \"$@\"; do\n"
        "  case \"$a\" in -E) is_e=1 ;; -v) is_v=1 ;; esac\n"
        "done\n"
        "if [ \"$is_e\" = 1 ] && [ \"$is_v\" = 1 ]; then\n"
        "  printf '#include <...> search starts here:\\n /tmp/fake-inc\\n"
        "End of search list.\\n' >&2\n"
        "  exit 0\n"
        "fi\n"
        "out=''; mf=''; src=''; prev=''\n"
        "for a in \"$@\"; do\n"
        "  if [ \"$prev\" = o ]; then out=\"$a\"; prev=''; continue; fi\n"
        "  if [ \"$prev\" = mf ]; then mf=\"$a\"; prev=''; continue; fi\n"
        "  case \"$a\" in\n"
        "    -o) prev=o ;;\n"
        "    -MF) prev=mf ;;\n"
        "    -*) ;;\n"
        "    *.c) src=\"$a\" ;;\n"
        "  esac\n"
        "done\n"
        "if [ -n \"$out\" ]; then\n"
        "  tag=$(as)\n"
        "  printf 'OBJ-%s\\n' \"$tag\" > \"$out\"\n"
        "fi\n"
        "if [ -n \"$mf\" ]; then\n"
        "  printf '%s: %s\\n' \"$out\" \"$src\" > \"$mf\"\n"
        "fi\n"
        "exit 0\n";
    static const char k_as1[] = "#!/bin/sh\nprintf 'AS_ONE'\n";
    static const char k_as2[] = "#!/bin/sh\nprintf 'AS_TWO'\n";
    static const char k_src[] = "int fci_toolset_fn(void) { return 1; }\n";

    EXPECT_EQ_U64(fci_write_file_atomic(compiler, k_cc_script, strlen(k_cc_script),
                                        0755U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(as1, k_as1, strlen(k_as1), 0755U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(as2, k_as2, strlen(k_as2), 0755U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, k_src, strlen(k_src), 0644U, &err), FCI_OK);

    const char *argv[5] = {compiler, "-c", src, "-o", obj};
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;

    test_env_slot_t saved[1];
    saved[0].name = "PATH";
    test_env_save_all(saved, 1U);

    fci_ccache_stats_t s1, s2, s3;
    memset(&s1, 0, sizeof(s1));
    memset(&s2, 0, sizeof(s2));
    memset(&s3, 0, sizeof(s3));
    fci_err_t e1, e2, e3;
    fci_err_clear(&e1);
    fci_err_clear(&e2);
    fci_err_clear(&e3);
    char o1[64], o2[64], o3[64];
    memset(o1, 0, sizeof(o1));
    memset(o2, 0, sizeof(o2));
    memset(o3, 0, sizeof(o3));

    test_env_set_var("PATH", path1);
    fci_status_t st1 = fci_ccache_exec(&copts, argv, 5U, &s1, &e1);
    {
        uint8_t *data = NULL;
        size_t   len  = 0U;
        if (fci_read_file(obj, sizeof(o1) - 1U, &data, &len, NULL) == FCI_OK && data != NULL &&
            len < sizeof(o1)) {
            memcpy(o1, data, len);
        }
        free(data);
    }
    (void)fci_remove_file(obj);

    test_env_set_var("PATH", path2);
    fci_status_t st2 = fci_ccache_exec(&copts, argv, 5U, &s2, &e2);
    {
        uint8_t *data = NULL;
        size_t   len  = 0U;
        if (fci_read_file(obj, sizeof(o2) - 1U, &data, &len, NULL) == FCI_OK && data != NULL &&
            len < sizeof(o2)) {
            memcpy(o2, data, len);
        }
        free(data);
    }
    (void)fci_remove_file(obj);

    /* Same PATH on the next invocation must hit the rebuilt entry. */
    fci_status_t st3 = fci_ccache_exec(&copts, argv, 5U, &s3, &e3);
    {
        uint8_t *data = NULL;
        size_t   len  = 0U;
        if (fci_read_file(obj, sizeof(o3) - 1U, &data, &len, NULL) == FCI_OK && data != NULL &&
            len < sizeof(o3)) {
            memcpy(o3, data, len);
        }
        free(data);
    }
    test_env_restore_all(saved, 1U);

    EXPECT_EQ_U64(st1, FCI_OK);
    EXPECT_TRUE(s1.exit_code == 0 && s1.cacheable && !s1.cache_hit);
    EXPECT_STREQ(o1, "OBJ-AS_ONE\n");
    EXPECT_EQ_U64(st2, FCI_OK);
    EXPECT_TRUE(s2.exit_code == 0 && s2.cacheable && !s2.cache_hit);
    EXPECT_STREQ(o2, "OBJ-AS_TWO\n");
    EXPECT_EQ_U64(st3, FCI_OK);
    EXPECT_TRUE(s3.exit_code == 0 && s3.cacheable && s3.cache_hit);
    EXPECT_STREQ(o3, "OBJ-AS_TWO\n");

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ccache 4.14.4: MSVC /showIncludes is localized (VSLANG), so matching only
 * "Note: including file:" silently drops every header from the key and returns
 * a stale object after a header change. The parser must recognize the path
 * independently of the localized text and strip injected lines from stdout. */
void test_ccache_msvc_show_includes_localized(void) {
#if defined(FASTCI_FAKE_CC)
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char fake_cl[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH], extra[FCI_MAX_PATH];
    char extra_rel[FCI_MAX_PATH];
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvcloc_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
#if defined(FCI_OS_WINDOWS)
    EXPECT_EQ_U64(fci_path_join(fake_cl, sizeof(fake_cl), root, "cl.exe"), FCI_OK);
#else
    EXPECT_EQ_U64(fci_path_join(fake_cl, sizeof(fake_cl), root, "cl"), FCI_OK);
#endif
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(extra, sizeof(extra), root, "localized.h"), FCI_OK);
    (void)snprintf(extra_rel, sizeof(extra_rel), "%s/localized.h", rel);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);
    EXPECT_EQ_U64(fci_copy_file(FASTCI_FAKE_CC, fake_cl, &err), FCI_OK);

    const char *body = "int fci_localized(void) { return 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, body, strlen(body), 0644U, &err), FCI_OK);
    const char *localized_body = "#define LOCALIZED 1\n";
    EXPECT_EQ_U64(fci_write_file_atomic(extra, localized_body,
                                        strlen(localized_body), 0644U, &err), FCI_OK);

    test_env_slot_t saved[3];
    saved[0].name = "FASTCI_FAKE_SHOW_INCLUDES";
    saved[1].name = "FASTCI_FAKE_INCLUDE_PATH";
    saved[2].name = "FASTCI_MSVC_DEP_PREFIX";
    test_env_save_all(saved, 3U);
    test_env_set_var("FASTCI_FAKE_SHOW_INCLUDES", "1");
    /* Relative path after localized words: exercises the token fallback. */
    test_env_set_var("FASTCI_FAKE_INCLUDE_PATH", extra_rel);
    test_env_set_var("FASTCI_MSVC_DEP_PREFIX", "Prefisso localizzato: file incluso:");

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    const char *argv[5] = {fake_cl, "/nologo", "/c", src, fo};

    fci_ccache_stats_t s1, s2, s3;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &s1, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)s1.exit_code, 0U);
    EXPECT_TRUE(s1.cacheable && !s1.cache_hit);

    const char *changed = "#define LOCALIZED 2\n";
    EXPECT_EQ_U64(fci_write_file_atomic(extra, changed, strlen(changed), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &s2, &err), FCI_OK);
    EXPECT_TRUE(!s2.cache_hit);

    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &s3, &err), FCI_OK);
    EXPECT_TRUE(s3.cache_hit);

    test_env_restore_all(saved, 3U);
    (void)fci_remove_tree(root, NULL);
#endif
}
/* ccache 4.14.1/4.14.4 and the Clang/ICC file-input fixes: options that read
 * unmodeled files or smuggle driver flags must compile directly, never cache. */
void test_ccache_unmodeled_file_flags_not_cached(void) {
#if defined(FASTCI_FAKE_CC)
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], fake_cl[FCI_MAX_PATH];
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_unmodeled_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
#if defined(FCI_OS_WINDOWS)
    EXPECT_EQ_U64(fci_path_join(fake_cl, sizeof(fake_cl), root, "cl.exe"), FCI_OK);
#else
    EXPECT_EQ_U64(fci_path_join(fake_cl, sizeof(fake_cl), root, "cl"), FCI_OK);
#endif
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);
    EXPECT_EQ_U64(fci_copy_file(FASTCI_FAKE_CC, fake_cl, &err), FCI_OK);
    const char *body = "int fci_unmodeled(void) { return 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, body, strlen(body), 0644U, &err), FCI_OK);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st;
    const char *gcc_flags[] = {
        "-frandomize-layout-seed-file=seed.txt",
        "-ivfsoverlay=overlay.yaml",
        "-fcs-profile-generate",
        "-fsanitize-blacklist=blacklist.txt",
        "-fplugin=plugin.so",
        "-fpass-plugin=plugin.so",
        "-specs=specs.txt",
        "-fprofile-use=profdir",
        "-fprofile-arcs",
        "-fprofile-generate",
        "-fno-integrated-as",
        "-no-integrated-as"
    };
    for (size_t i = 0U; i < sizeof(gcc_flags) / sizeof(gcc_flags[0]); ++i) {
        const char *argv[6] = {FASTCI_FAKE_CC, gcc_flags[i], "-c", src, "-o", obj};
        EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st, &err), FCI_OK);
        EXPECT_EQ_U64((uint64_t)st.exit_code, 0U);
        EXPECT_TRUE(!st.cacheable && !st.cache_hit);
        EXPECT_TRUE(strstr(st.reason, gcc_flags[i]) != NULL);
    }

    /* ccache 3.2.7: a missing value for a value-taking option must not shift
     * the arguments used for the key. */
    const char *missing_argv[6] = {FASTCI_FAKE_CC, "-c", src, "-o", obj, "-I"};
    EXPECT_EQ_U64(fci_ccache_exec(&copts, missing_argv, 6U, &st, &err), FCI_OK);
    EXPECT_TRUE(!st.cacheable && !st.cache_hit);
    EXPECT_TRUE(strstr(st.reason, "-I") != NULL);

    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    const char *msvc_flags[] = {
        "/clang:-fno-integrated-cc1",
        "/dynamicdeopt",
        "/FA",
        "/Faout.asm",
        "/Ycprecomp.h",
        "/Yuprecomp.h",
        "/sourceDependencies out.json",
        "/analyze",
        "/doc"
    };
    for (size_t i = 0U; i < sizeof(msvc_flags) / sizeof(msvc_flags[0]); ++i) {
        const char *argv[6] = {fake_cl, "/nologo", "/c", src, fo, msvc_flags[i]};
        EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st, &err), FCI_OK);
        EXPECT_EQ_U64((uint64_t)st.exit_code, 0U);
        EXPECT_TRUE(!st.cacheable && !st.cache_hit);
        EXPECT_TRUE(strstr(st.reason, msvc_flags[i]) != NULL);
    }

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ccache 4.2: a dependency modified while the compiler is running must not be
 * stored under its new bytes, because the object may have used the old ones.
 * A future mtime is a deterministic stand-in for the same race. */
void test_ccache_input_modified_during_compile_not_cached(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], hdr[FCI_MAX_PATH], obj[FCI_MAX_PATH], fo[FCI_MAX_PATH + 8U];
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_toonew_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr, sizeof(hdr), root, "h.h"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);
    const char *htext = "#define FCI_TOO_NEW 1\n";
    const char *stext = "#include \"h.h\"\nint fci_too_new(void) { return FCI_TOO_NEW; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, htext, strlen(htext), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, stext, strlen(stext), 0644U, &err), FCI_OK);

    fci_stat_t hs;
    EXPECT_EQ_U64(fci_stat(hdr, &hs), FCI_OK);
    int64_t future_ns = (fci_wall_time_ms() + 3600LL * 1000LL) * 1000000LL;
    uint8_t same = 0U;
    {
        uint8_t *hb = NULL;
        size_t   hl = 0U;
        EXPECT_EQ_U64(fci_read_file(hdr, 1024U, &hb, &hl, &err), FCI_OK);
        EXPECT_TRUE(hb != NULL && hl > 0U);
        same = hb[0];
        free(hb);
    }
    EXPECT_TRUE(test_overwrite_preserve_mtime(hdr, 0U, same, future_ns));

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st1, st2;
    (void)fo;
#if defined(_MSC_VER)
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    int fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    const char *argv[5] = {FASTCI_TEST_CC, "/nologo", "/c", src, fo};
#else
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    const char *argv[5] = {FASTCI_TEST_CC, "-c", src, "-o", obj};
#endif
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)st1.exit_code, 0U);
    EXPECT_TRUE(!st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(strstr(st1.reason, "modified during compile") != NULL);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st2, &err), FCI_OK);
    EXPECT_TRUE(!st2.cache_hit);

    (void)fci_remove_tree(root, NULL);
}
/* WSL /mnt timestamps come from the Windows host and can be seconds ahead of
 * the Linux wall clock after a VM suspend. A source/header created just before
 * the compiler runs must not be reported as "modified during compile" only
 * because of that skew;
 * the guard still rejects genuinely future-dated inputs (previous test). */
void test_ccache_clock_skew_not_false_positive(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], hdr[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_skew_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr, sizeof(hdr), root, "h.h"), FCI_OK);
#if defined(_MSC_VER)
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
#else
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
#endif

    const char *htext = "#define FCI_SKEW 7\n";
    const char *stext = "#include \"h.h\"\nint fci_skew(void) { return FCI_SKEW; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, htext, strlen(htext), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, stext, strlen(stext), 0644U, &err), FCI_OK);

    /* Both files look ~1 s in the future, as if the host filesystem clock is
     * ahead of the process wall clock. */
    int64_t future_ns = (fci_wall_time_ms() + 10000LL) * 1000000LL;
    uint8_t *hb = NULL, *sb = NULL;
    size_t   hl = 0U, sl = 0U;
    EXPECT_EQ_U64(fci_read_file(hdr, 1024U, &hb, &hl, &err), FCI_OK);
    EXPECT_EQ_U64(fci_read_file(src, 1024U, &sb, &sl, &err), FCI_OK);
    EXPECT_TRUE(hb != NULL && hl > 0U && sb != NULL && sl > 0U);
    uint8_t h0 = hb[0], s0 = sb[0];
    free(hb);
    free(sb);
    EXPECT_TRUE(test_overwrite_preserve_mtime(hdr, 0U, h0, future_ns));
    EXPECT_TRUE(test_overwrite_preserve_mtime(src, 0U, s0, future_ns));

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st1, st2;
#if defined(_MSC_VER)
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    const char *argv[5] = {FASTCI_TEST_CC, "/nologo", "/c", src, fo};
#else
    const char *argv[5] = {FASTCI_TEST_CC, "-c", src, "-o", obj};
#endif
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)st1.exit_code, 0U);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st2, &err), FCI_OK);
    EXPECT_TRUE(st2.cache_hit);

    (void)fci_remove_tree(root, NULL);
}
/* Locale/diagnostic environment is part of the key because cached stderr and
 * MSVC /showIncludes are replayed. Changing LANG must miss, restoring it must
 * hit the original entry. */
void test_locale_env_cache_key(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_locale_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
#if defined(_MSC_VER)
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
#else
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
#endif
    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int fci_locale(void) { return 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    test_env_slot_t slot[2];
    slot[0].name = "LANG";
    slot[1].name = "LC_ALL";
    test_env_save_all(slot, 2U);
    test_env_set_var("LANG", "C");
    test_env_set_var("LC_ALL", "C");

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st;
#if defined(_MSC_VER)
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    const char *argv[5] = {FASTCI_TEST_CC, "/O2", "/c", src, fo};
    size_t argc = 5U;
#else
    const char *argv[6] = {FASTCI_TEST_CC, "-O2", "-c", src, "-o", obj};
    size_t argc = 6U;
#endif
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, argc, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(st.cacheable);
    EXPECT_TRUE(!st.cache_hit);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, argc, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);

    test_env_set_var("LANG", "it_IT.UTF-8");
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, argc, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(!st.cache_hit);

    test_env_set_var("LANG", "C");
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, argc, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);

    test_env_restore_all(slot, 2U);
    (void)fci_remove_tree(root, NULL);
}
/* Clang reads implicit flags from <driver>.cfg under these directories; their
 * contents are not in the key, so such builds must not be cached blindly. */
void test_clang_config_env_not_cached(void) {
    const char *probe[2] = {"clang", "--version"};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv             = probe;
    pspec.argc             = 2U;
    pspec.timeout_ms       = 30000U;
    pspec.max_output_bytes = 64U * 1024U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    bool have_clang = fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0;
    fci_proc_result_free(&pres);
    if (!have_clang) {
        return;
    }

    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], confdir[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_clangcfg_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(confdir, sizeof(confdir), root, "clangcfg"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(confdir, NULL), FCI_OK);
    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int fci_clang_cfg(void) { return 2; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    test_env_slot_t slot[2];
    slot[0].name = "CLANG_CONFIG_FILE_SYSTEM_DIR";
    slot[1].name = "CLANG_CONFIG_FILE_USER_DIR";
    test_env_save_all(slot, 2U);
    test_env_set_var("CLANG_CONFIG_FILE_SYSTEM_DIR", confdir);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    const char *argv[6] = {"clang", "-O2", "-c", src, "-o", obj};
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(!st.cacheable);
    EXPECT_TRUE(!st.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st, &err), FCI_OK);
    EXPECT_TRUE(!st.cacheable && !st.cache_hit);

    test_env_restore_all(slot, 2U);
    (void)fci_remove_tree(root, NULL);
}
/* Platform/toolchain env vars that change code generation must invalidate the
 * key even when the compiler's probed include dirs stay the same. */
void test_deployment_target_env_cache_key(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_deploy_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
#if defined(_MSC_VER)
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
#else
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
#endif
    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int fci_deploy(void) { return 3; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    test_env_slot_t slot[1];
    slot[0].name = "MACOSX_DEPLOYMENT_TARGET";
    test_env_save_all(slot, 1U);
    test_env_set_var("MACOSX_DEPLOYMENT_TARGET", "10.15");

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st;
#if defined(_MSC_VER)
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    const char *argv[5] = {FASTCI_TEST_CC, "/O2", "/c", src, fo};
    size_t argc = 5U;
#else
    const char *argv[6] = {FASTCI_TEST_CC, "-O2", "-c", src, "-o", obj};
    size_t argc = 6U;
#endif
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, argc, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cacheable && !st.cache_hit);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, argc, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);

    test_env_set_var("MACOSX_DEPLOYMENT_TARGET", "11.0");
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, argc, &st, &err), FCI_OK);
    EXPECT_TRUE(!st.cache_hit);

    test_env_set_var("MACOSX_DEPLOYMENT_TARGET", "10.15");
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, argc, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);

    test_env_restore_all(slot, 1U);
    (void)fci_remove_tree(root, NULL);
}
/* ---- 22b. DEPENDENCIES_OUTPUT / SUNPRO_DEPENDENCIES write dep files ---- */
void test_dependencies_output_not_cached(void) {
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = probe;
    pspec.argc = 2U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    if (fci_proc_run(&pspec, &pres, NULL) != FCI_OK || pres.exit_code != 0) {
        fci_proc_result_free(&pres);
        return;
    }
    fci_proc_result_free(&pres);

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH], dep[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_depenv_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep, sizeof(dep), root, "unit.d"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int fci_depenv(void) { return 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    test_env_slot_t saved[1] = {{"DEPENDENCIES_OUTPUT", false, NULL}};
    test_env_save_all(saved, 1U);
    test_env_set_var("DEPENDENCIES_OUTPUT", dep);

    const char *argv[5] = {cc, "-c", src, "-o", obj};
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = argv;
    pspec.argc = 5U;
    memset(&pres, 0, sizeof(pres));
    bool probe_ok = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0 &&
                     fci_file_exists(dep));
    fci_proc_result_free(&pres);
    if (!probe_ok) {
        test_env_restore_all(saved, 1U);
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(!st.cacheable && !st.cache_hit);
    EXPECT_TRUE(strstr(st.reason, "DEPENDENCIES_OUTPUT") != NULL);
    EXPECT_TRUE(fci_file_exists(dep));

    test_env_restore_all(saved, 1U);
    (void)fci_remove_tree(root, NULL);
}
void test_rust_cache_cross_process_gc(void) {
    const char *rustc = rust_test_toolchain();
    if (rustc == NULL) {
        return;
    }
    int  failed_before = g_failed;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_rust_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    enum { WORKERS = 3 };
    static char s_wdir[WORKERS][FCI_MAX_PATH];
    static char s_src[WORKERS][FCI_MAX_PATH];
    static char s_exe[WORKERS][FCI_MAX_PATH];
    rust_stress_worker_t args[WORKERS];
    memset(args, 0, sizeof(args));

    fci_err_t err;
    fci_err_clear(&err);
    for (unsigned i = 0U; i < WORKERS; ++i) {
        char wrel[32];
        (void)snprintf(wrel, sizeof(wrel), "w%u", i);
        EXPECT_EQ_U64(fci_path_join(s_wdir[i], FCI_MAX_PATH, root, wrel), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(s_wdir[i], NULL), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(s_src[i], FCI_MAX_PATH, s_wdir[i], "main.rs"), FCI_OK);
#if defined(FCI_OS_WINDOWS)
        EXPECT_EQ_U64(fci_path_join(s_exe[i], FCI_MAX_PATH, s_wdir[i], "main.exe"), FCI_OK);
#else
        EXPECT_EQ_U64(fci_path_join(s_exe[i], FCI_MAX_PATH, s_wdir[i], "main.bin"), FCI_OK);
#endif
        char text[128];
        int  n = snprintf(text, sizeof(text), "fn main() { std::process::exit(%d); }\n",
                          40 + (int)i);
        EXPECT_TRUE(n > 0 && (size_t)n < sizeof(text));
        EXPECT_EQ_U64(fci_write_file_atomic(s_src[i], text, (size_t)n, 0644U, &err), FCI_OK);
        args[i].rustc     = rustc;
        args[i].cache_dir = cache;
        args[i].src       = s_src[i];
        args[i].exe       = s_exe[i];
        args[i].expect    = 40 + (int)i;
    }

    EXPECT_TRUE(rust_stress_batch(cache, args, WORKERS, "4096", 1U));
    EXPECT_TRUE(rust_stress_batch(cache, args, WORKERS, "4096", 1U));
    fci_ccache_summary_t sum;
    memset(&sum, 0, sizeof(sum));
    EXPECT_EQ_U64(fci_ccache_summary(cache, &sum, &err), FCI_OK);
    EXPECT_TRUE(sum.hits >= WORKERS);

    for (unsigned i = 0U; i < WORKERS; ++i) {
        char text[128];
        int  n = snprintf(text, sizeof(text), "fn main() { std::process::exit(%d); }\n",
                          50 + (int)i);
        EXPECT_TRUE(n > 0 && (size_t)n < sizeof(text));
        EXPECT_EQ_U64(fci_write_file_atomic(s_src[i], text, (size_t)n, 0644U, &err), FCI_OK);
        args[i].expect = 50 + (int)i;
    }
    EXPECT_TRUE(rust_stress_batch(cache, args, WORKERS, "0", 1U));
    EXPECT_TRUE(rust_stress_batch(cache, args, WORKERS, "0", 1U));

    if (g_failed != failed_before) {
        const char *keep = getenv("FASTCI_TEST_KEEP");
        if (keep != NULL && keep[0] != '\0') {
            fprintf(stderr, "KEEP rust stress workspace: %s (cache %s)\n", root, cache);
            return;
        }
    }
    (void)fci_remove_tree(root, NULL);
}
/* Deleting the cached rustc output must force a recompile, never a hit that
 * leaves the executable absent (same invariant as the C compiler cache). */
void test_rust_cache_missing_blob(void) {
    const char *rustc = rust_test_toolchain();
    if (rustc == NULL) {
        return;
    }
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], exe[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_rustmb_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "main.rs"), FCI_OK);
#if defined(FCI_OS_WINDOWS)
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "main.exe"), FCI_OK);
#else
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "main.bin"), FCI_OK);
#endif

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "fn main() { std::process::exit(60); }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    const char *cargv[10] = {FASTCI_TEST_BIN, "wrap", "--cache-dir", cache, "--",
                             rustc, src, "-o", exe, NULL};
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_TRUE(cc_stress_spawn(cargv, 9U, NULL, &res, &err) && res.exit_code == 0);
    fci_proc_result_free(&res);
    const char *rargv[1] = {exe};
    memset(&res, 0, sizeof(res));
    EXPECT_TRUE(cc_stress_spawn(rargv, 1U, NULL, &res, &err) && res.exit_code == 60);
    fci_proc_result_free(&res);

    char blobs[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(blobs, sizeof(blobs), cache, "blobs"), FCI_OK);
    fci_str_list_t files;
    memset(&files, 0, sizeof(files));
    EXPECT_EQ_U64(fci_walk_files(blobs, true, &files, &err), FCI_OK);
    unsigned removed = 0U;
    for (size_t i = 0U; i < files.count; ++i) {
        char full[FCI_MAX_PATH];
        if (fci_path_join(full, sizeof(full), blobs, files.paths[i]) != FCI_OK) {
            continue;
        }
        fci_stat_t st;
        if (fci_stat(full, &st) == FCI_OK && st.exists && !st.is_dir && st.size > 0U &&
            fci_remove_file(full) == FCI_OK) {
            removed++;
        }
    }
    fci_str_list_free(&files);
    EXPECT_TRUE(removed >= 1U);

    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    memset(&res, 0, sizeof(res));
    EXPECT_TRUE(cc_stress_spawn(cargv, 9U, NULL, &res, &err) && res.exit_code == 0);
    fci_proc_result_free(&res);
    EXPECT_TRUE(fci_file_exists(exe));
    memset(&res, 0, sizeof(res));
    EXPECT_TRUE(cc_stress_spawn(rargv, 1U, NULL, &res, &err) && res.exit_code == 60);
    fci_proc_result_free(&res);

    (void)fci_remove_tree(root, NULL);
}
/* Cargo invokes rustc with its own flag set. RUSTC_WRAPPER=fastci must cache
 * that invocation; a touch (same content) must hit, a content change must miss
 * and produce the new exit code. */
void test_cargo_wrapper_cache_hits(void) {
    const char *rustc = rust_test_toolchain();
    const char *cargo = cargo_test_toolchain();
    if (rustc == NULL || cargo == NULL) {
        return;
    }
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], crate_dir[FCI_MAX_PATH];
    char manifest[FCI_MAX_PATH], src[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char target[FCI_MAX_PATH], exe[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_cargo_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(crate_dir, sizeof(crate_dir), root, "crate"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(manifest, sizeof(manifest), crate_dir, "Cargo.toml"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), crate_dir, "src/main.rs"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(target, sizeof(target), root, "target"), FCI_OK);
#if defined(FCI_OS_WINDOWS)
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), target, "release/fci_cargo_probe.exe"), FCI_OK);
#else
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), target, "release/fci_cargo_probe"), FCI_OK);
#endif
    EXPECT_EQ_U64(fci_mkdir_p(crate_dir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *toml =
        "[package]\nname = \"fci_cargo_probe\"\nversion = \"0.0.0\"\nedition = \"2021\"\n";
    EXPECT_EQ_U64(fci_write_file_atomic(manifest, toml, strlen(toml), 0644U, &err), FCI_OK);
    const char *text42 = "fn main() { std::process::exit(42); }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text42, strlen(text42), 0644U, &err), FCI_OK);

    fci_env_kv_t env[5] = {
        {"RUSTC", rustc},
        {"RUSTC_WRAPPER", FASTCI_TEST_BIN},
        {"FASTCI_CACHE_DIR", cache},
        {"CARGO_TARGET_DIR", target},
        {"CARGO_NET_OFFLINE", "true"}
    };
    EXPECT_TRUE(cargo_build(cargo, crate_dir, manifest, env, 5U, &err));
    EXPECT_TRUE(fci_file_exists(exe));
    EXPECT_TRUE(cargo_run_exe(exe, 42));

    /* Same content, new mtime: cargo reruns rustc, the content key hits. */
    fci_ccache_summary_t before;
    memset(&before, 0, sizeof(before));
    EXPECT_EQ_U64(fci_ccache_summary(cache, &before, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, text42, strlen(text42), 0644U, &err), FCI_OK);
    EXPECT_TRUE(cargo_build(cargo, crate_dir, manifest, env, 5U, &err));
    EXPECT_TRUE(cargo_run_exe(exe, 42));
    fci_ccache_summary_t after;
    memset(&after, 0, sizeof(after));
    EXPECT_EQ_U64(fci_ccache_summary(cache, &after, &err), FCI_OK);
    EXPECT_TRUE(after.hits > before.hits);

    /* Content change: must miss and produce the new exit code. */
    const char *text43 = "fn main() { std::process::exit(43); }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text43, strlen(text43), 0644U, &err), FCI_OK);
    EXPECT_TRUE(cargo_build(cargo, crate_dir, manifest, env, 5U, &err));
    EXPECT_TRUE(cargo_run_exe(exe, 43));

    (void)fci_remove_tree(root, NULL);
}
void test_rust_cargo_env_not_stale(void) {
#if defined(FASTCI_TEST_BIN)
    const char *rustc = fci_getenv("RUSTC");
    if (rustc == NULL || rustc[0] == '\0') rustc = "rustc";
    const char *probe[2] = {rustc, "--version"};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = probe;
    pspec.argc = 2U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    if (fci_proc_run(&pspec, &pres, NULL) != FCI_OK || pres.exit_code != 0) {
        fci_proc_result_free(&pres);
        return;
    }
    fci_proc_result_free(&pres);

    char base[FCI_MAX_PATH], root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], outdir[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], exe[FCI_MAX_PATH], leaf[96];
    (void)fci_getcwd(base, sizeof(base), NULL);
    (void)snprintf(leaf, sizeof(leaf), ".fastci_t_rustenv_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), base, leaf), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(outdir, sizeof(outdir), root, "out"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "main.rs"), FCI_OK);
#if defined(FCI_OS_WINDOWS)
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), outdir, "fci_rust_env.exe"), FCI_OK);
#else
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), outdir, "fci_rust_env"), FCI_OK);
#endif
    EXPECT_EQ_U64(fci_mkdir_p(outdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text =
        "fn main() { println!(\"{}:{}\", env!(\"CARGO_PKG_DESCRIPTION\"), "
        "env\n!(\"FASTCI_RUST_ENV_PROBE\")); }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    test_env_slot_t saved[2] = {{"CARGO_PKG_DESCRIPTION", false, NULL},
                                {"FASTCI_RUST_ENV_PROBE", false, NULL}};
    test_env_save_all(saved, 2U);

    const char *argv[17] = {FASTCI_TEST_BIN, "wrap", "--cache-dir", cdir, "--",
                            rustc, "--crate-name", "fci_rust_env", "--crate-type", "bin",
                            "--edition", "2021", "-C", "debuginfo=0", "--out-dir", outdir, src};
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv       = argv;
    pspec.argc       = 17U;
    pspec.cwd        = root;
    pspec.timeout_ms = 120000U;
    test_env_set_var("CARGO_PKG_DESCRIPTION", "one");
    test_env_set_var("FASTCI_RUST_ENV_PROBE", "alpha");
    memset(&pres, 0, sizeof(pres));
    bool first_ok = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
    fci_proc_result_free(&pres);
    if (!first_ok) {
        test_env_restore_all(saved, 2U);
        (void)fci_remove_tree(root, NULL);
        return;
    }

    const char *run_argv[1] = {exe};
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = run_argv;
    pspec.argc = 1U;
    pspec.cwd  = root;
    memset(&pres, 0, sizeof(pres));
    bool ran1 = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0 &&
                 pres.stdout_buf != NULL && strstr(pres.stdout_buf, "one:alpha") != NULL);
    fci_proc_result_free(&pres);
    EXPECT_TRUE(ran1);

    /* Custom env! operand changed, Cargo package metadata unchanged. */
    test_env_set_var("FASTCI_RUST_ENV_PROBE", "beta");
    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv       = argv;
    pspec.argc       = 17U;
    pspec.cwd        = root;
    pspec.timeout_ms = 120000U;
    memset(&pres, 0, sizeof(pres));
    bool second_ok = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
    fci_proc_result_free(&pres);
    EXPECT_TRUE(second_ok);

    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = run_argv;
    pspec.argc = 1U;
    pspec.cwd  = root;
    memset(&pres, 0, sizeof(pres));
    bool ran2 = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0 &&
                 pres.stdout_buf != NULL && strstr(pres.stdout_buf, "one:beta") != NULL);
    fci_proc_result_free(&pres);
    EXPECT_TRUE(ran2);

    /* Cargo package env changed, custom env unchanged. */
    test_env_set_var("CARGO_PKG_DESCRIPTION", "two");
    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv       = argv;
    pspec.argc       = 17U;
    pspec.cwd        = root;
    pspec.timeout_ms = 120000U;
    memset(&pres, 0, sizeof(pres));
    bool third_ok = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
    fci_proc_result_free(&pres);
    EXPECT_TRUE(third_ok);

    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = run_argv;
    pspec.argc = 1U;
    pspec.cwd  = root;
    memset(&pres, 0, sizeof(pres));
    bool ran3 = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0 &&
                 pres.stdout_buf != NULL && strstr(pres.stdout_buf, "two:beta") != NULL);
    fci_proc_result_free(&pres);
    EXPECT_TRUE(ran3);

    fci_ccache_summary_t sum;
    EXPECT_EQ_U64(fci_ccache_summary(cdir, &sum, &err), FCI_OK);
    EXPECT_EQ_U64(sum.hits, 0U);

    test_env_restore_all(saved, 2U);
    (void)fci_remove_tree(root, NULL);
#endif
}
void test_env_include_paths_depscan_and_ccache(void) {
    test_env_slot_t saved[7] = {
        {"CPATH",                 false, NULL},
        {"C_INCLUDE_PATH",        false, NULL},
        {"CPLUS_INCLUDE_PATH",    false, NULL},
        {"OBJC_INCLUDE_PATH",     false, NULL},
        {"OBJCPLUS_INCLUDE_PATH", false, NULL},
        {"INCLUDE",               false, NULL},
        {"EXTERNAL_INCLUDE",      false, NULL}
    };
    test_env_save_all(saved, 7U);

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH];
    char inc_a[FCI_MAX_PATH], inc_b[FCI_MAX_PATH];
    char hdr_a[FCI_MAX_PATH], hdr_b[FCI_MAX_PATH];
    char src_c[FCI_MAX_PATH], src_cpp[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], exe[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_envinc_%llu", (unsigned long long)fci_now_ns());

    bool ok = true;
    fci_err_t err;
    fci_err_clear(&err);

    if (fci_path_join(cdir,    sizeof(cdir),    root, "cas") != FCI_OK ||
        fci_path_join(inc_a,   sizeof(inc_a),   root, "include-a") != FCI_OK ||
        fci_path_join(inc_b,   sizeof(inc_b),   root, "include-b") != FCI_OK ||
        fci_path_join(hdr_a,   sizeof(hdr_a),   inc_a, "config.h") != FCI_OK ||
        fci_path_join(hdr_b,   sizeof(hdr_b),   inc_b, "config.h") != FCI_OK ||
        fci_path_join(src_c,   sizeof(src_c),   root, "main.c") != FCI_OK ||
        fci_path_join(src_cpp, sizeof(src_cpp), root, "main.cpp") != FCI_OK ||
        fci_path_join(obj,     sizeof(obj),     root, "main.o") != FCI_OK ||
        fci_path_join(exe,     sizeof(exe),     root, "prog") != FCI_OK) {
        ok = false;
    }

    const char *ha1  = "#define CONFIG_VAL 10\n";
    const char *hb1  = "#define CONFIG_VAL 20\n";
    const char *src1 = "#include <config.h>\nint main(void) { return CONFIG_VAL; }\n";
    const char *cpp1 = "#include <config.h>\nint main() { return CONFIG_VAL; }\n";

    if (ok &&
        (fci_write_file_atomic(hdr_a,   ha1,  strlen(ha1),  0644U, &err) != FCI_OK ||
         fci_write_file_atomic(hdr_b,   hb1,  strlen(hb1),  0644U, &err) != FCI_OK ||
         fci_write_file_atomic(src_c,   src1, strlen(src1), 0644U, &err) != FCI_OK ||
         fci_write_file_atomic(src_cpp, cpp1, strlen(cpp1), 0644U, &err) != FCI_OK)) {
        ok = false;
    }

    /* Part A: direct dep_scan resolution of CPATH / C_INCLUDE_PATH / CPLUS_INCLUDE_PATH / INCLUDE */
    if (ok) {
        for (size_t i = 0; i < 5U; ++i) test_env_set_var(saved[i].name, NULL);

        const char *c_ent[1]   = {"main.c"};
        const char *cpp_ent[1] = {"main.cpp"};
        fci_dep_scan_result_t ra, rb, rc, rcpp, rm1, rm2;
        memset(&ra,   0, sizeof(ra));
        memset(&rb,   0, sizeof(rb));
        memset(&rc,   0, sizeof(rc));
        memset(&rcpp, 0, sizeof(rcpp));
        memset(&rm1,  0, sizeof(rm1));
        memset(&rm2,  0, sizeof(rm2));

        test_env_set_var("CPATH", inc_a);
        if (fci_dep_scan_c(root, c_ent, 1U, NULL, 0U, false, &ra, &err) != FCI_OK ||
            ra.files_scanned != 2U || ra.unresolved_system_includes != 0U) {
            ok = false;
        }
        test_env_set_var("CPATH", inc_b);
        if (fci_dep_scan_c(root, c_ent, 1U, NULL, 0U, false, &rb, &err) != FCI_OK ||
            rb.files_scanned != 2U || rb.unresolved_system_includes != 0U ||
            fci_digest_eq(&ra.combined_digest, &rb.combined_digest)) {
            ok = false;
        }
        test_env_set_var("CPATH", NULL);

        test_env_set_var("C_INCLUDE_PATH", inc_a);
        if (fci_dep_scan_c(root, c_ent, 1U, NULL, 0U, false, &rc, &err) != FCI_OK ||
            rc.files_scanned != 2U || !fci_digest_eq(&ra.combined_digest, &rc.combined_digest)) {
            ok = false;
        }
        test_env_set_var("C_INCLUDE_PATH", NULL);

        test_env_set_var("CPLUS_INCLUDE_PATH", inc_b);
        if (fci_dep_scan_c(root, cpp_ent, 1U, NULL, 0U, false, &rcpp, &err) != FCI_OK ||
            rcpp.files_scanned != 2U || rcpp.unresolved_system_includes != 0U) {
            ok = false;
        }
        test_env_set_var("CPLUS_INCLUDE_PATH", NULL);

        /* MSVC INCLUDE mode via fci_dep_scan_ex (verified on every platform) */
        fci_dep_scan_c_opts_t mopts;
        memset(&mopts, 0, sizeof(mopts));
        mopts.use_msvc_env = true;
        test_env_set_var("INCLUDE", inc_a);
        if (fci_dep_scan_ex(FCI_LANG_C, root, c_ent, 1U, NULL, 0U, &mopts, NULL, false, &rm1, &err) != FCI_OK ||
            rm1.files_scanned != 2U || rm1.unresolved_system_includes != 0U) {
            ok = false;
        }
        test_env_set_var("INCLUDE", inc_b);
        if (fci_dep_scan_ex(FCI_LANG_C, root, c_ent, 1U, NULL, 0U, &mopts, NULL, false, &rm2, &err) != FCI_OK ||
            rm2.files_scanned != 2U || fci_digest_eq(&rm1.combined_digest, &rm2.combined_digest)) {
            ok = false;
        }

        fci_dep_scan_result_free(&ra);
        fci_dep_scan_result_free(&rb);
        fci_dep_scan_result_free(&rc);
        fci_dep_scan_result_free(&rcpp);
        fci_dep_scan_result_free(&rm1);
        fci_dep_scan_result_free(&rm2);
    }

    /* Part B: End-to-end ccache compilation + linking + execution with env include paths */
    if (ok) {
        test_env_restore_all(saved, 7U);
        test_env_save_all(saved, 7U);
        for (size_t i = 0; i < 5U; ++i) test_env_set_var(saved[i].name, NULL);

        fci_ccache_opts_t copts;
        memset(&copts, 0, sizeof(copts));
        copts.cache_dir = cdir;

#if !defined(FCI_OS_WINDOWS)
        const char *cc = fci_getenv("CC");
        if (cc == NULL || cc[0] == '\0') cc = "cc";
        const char *probe_argv[2] = {cc, "--version"};
        fci_proc_spec_t pspec;
        memset(&pspec, 0, sizeof(pspec));
        pspec.argv = probe_argv;
        pspec.argc = 2U;
        fci_proc_result_t pres;
        bool has_cc = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
        fci_proc_result_free(&pres);

        if (has_cc) {
            const char *cc_argv[5]   = {cc, "-c", src_c, "-o", obj};
            const char *link_argv[4] = {cc, obj, "-o", exe};
            const char *run_argv[1]  = {exe};
            fci_ccache_stats_t s1, s2, s3, s4, s5, s6;

            /* 1. Cold build with CPATH=inc_a -> exit code 10 */
            test_env_set_var("CPATH", inc_a);
            if (fci_ccache_exec(&copts, cc_argv, 5U, &s1, &err) != FCI_OK ||
                !s1.cacheable || s1.cache_hit || s1.exit_code != 0) {
                ok = false;
            }
            if (ok) {
                fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls));
                ls.argv = link_argv; ls.argc = 4U;
                fci_proc_result_t lr;
                if (fci_proc_run(&ls, &lr, NULL) != FCI_OK || lr.exit_code != 0) ok = false;
                fci_proc_result_free(&lr);
            }
            if (ok) {
                fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs));
                rs.argv = run_argv; rs.argc = 1U;
                fci_proc_result_t rr;
                if (fci_proc_run(&rs, &rr, NULL) != FCI_OK || rr.exit_code != 10) ok = false;
                fci_proc_result_free(&rr);
            }

            /* 2. Warm build with same CPATH=inc_a -> cache HIT, still returns 10 */
            if (ok) {
                (void)fci_remove_file(obj);
                if (fci_ccache_exec(&copts, cc_argv, 5U, &s2, &err) != FCI_OK ||
                    !s2.cache_hit || s2.exit_code != 0) {
                    ok = false;
                }
            }

            /* 3. Switch CPATH=inc_b (same argv!) -> MUST cache MISS and return 20! */
            if (ok) {
                test_env_set_var("CPATH", inc_b);
                if (fci_ccache_exec(&copts, cc_argv, 5U, &s3, &err) != FCI_OK ||
                    s3.cache_hit || s3.exit_code != 0) {
                    ok = false;
                }
            }
            if (ok) {
                fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls));
                ls.argv = link_argv; ls.argc = 4U;
                fci_proc_result_t lr;
                if (fci_proc_run(&ls, &lr, NULL) != FCI_OK || lr.exit_code != 0) ok = false;
                fci_proc_result_free(&lr);
            }
            if (ok) {
                fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs));
                rs.argv = run_argv; rs.argc = 1U;
                fci_proc_result_t rr;
                if (fci_proc_run(&rs, &rr, NULL) != FCI_OK || rr.exit_code != 20) ok = false;
                fci_proc_result_free(&rr);
            }

            /* 4. Mutate header inside inc_b in-place -> MUST cache MISS and return 30! */
            if (ok) {
                const char *hb2 = "#define CONFIG_VAL 30\n";
                if (fci_write_file_atomic(hdr_b, hb2, strlen(hb2), 0644U, &err) != FCI_OK ||
                    fci_ccache_exec(&copts, cc_argv, 5U, &s4, &err) != FCI_OK ||
                    s4.cache_hit || s4.exit_code != 0) {
                    ok = false;
                }
            }
            if (ok) {
                fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls));
                ls.argv = link_argv; ls.argc = 4U;
                fci_proc_result_t lr;
                if (fci_proc_run(&ls, &lr, NULL) != FCI_OK || lr.exit_code != 0) ok = false;
                fci_proc_result_free(&lr);
            }
            if (ok) {
                fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs));
                rs.argv = run_argv; rs.argc = 1U;
                fci_proc_result_t rr;
                if (fci_proc_run(&rs, &rr, NULL) != FCI_OK || rr.exit_code != 30) ok = false;
                fci_proc_result_free(&rr);
            }

            /* 5. C_INCLUDE_PATH switching inc_a (10) -> inc_b (30) */
            if (ok) {
                test_env_set_var("CPATH", NULL);
                test_env_set_var("C_INCLUDE_PATH", inc_a);
                if (fci_ccache_exec(&copts, cc_argv, 5U, &s5, &err) != FCI_OK ||
                    s5.cache_hit || s5.exit_code != 0) {
                    ok = false;
                }
            }
            if (ok) {
                test_env_set_var("C_INCLUDE_PATH", inc_b);
                if (fci_ccache_exec(&copts, cc_argv, 5U, &s6, &err) != FCI_OK ||
                    s6.cache_hit || s6.exit_code != 0) {
                    ok = false;
                }
            }
            if (ok) {
                fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls));
                ls.argv = link_argv; ls.argc = 4U;
                fci_proc_result_t lr;
                if (fci_proc_run(&ls, &lr, NULL) != FCI_OK || lr.exit_code != 0) ok = false;
                fci_proc_result_free(&lr);
            }
            if (ok) {
                fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs));
                rs.argv = run_argv; rs.argc = 1U;
                fci_proc_result_t rr;
                if (fci_proc_run(&rs, &rr, NULL) != FCI_OK || rr.exit_code != 30) ok = false;
                fci_proc_result_free(&rr);
            }
        }
#else
        /* Windows MSVC cl.exe end-to-end test with INCLUDE env var */
        const char *probe_argv[1] = {"cl"};
        fci_proc_spec_t pspec;
        memset(&pspec, 0, sizeof(pspec));
        pspec.argv = probe_argv;
        pspec.argc = 1U;
        fci_proc_result_t pres;
        bool has_cl = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK &&
                       (pres.stdout_len > 0U || pres.stderr_len > 0U));
        fci_proc_result_free(&pres);

        if (has_cl) {
            char win_obj[FCI_MAX_PATH], win_exe[FCI_MAX_PATH];
            char fo_arg[FCI_MAX_PATH + 8U], fe_arg[FCI_MAX_PATH + 8U];
            char inc_val_a[8192], inc_val_b[8192];
            const char *orig_inc = (saved[5].was_set && saved[5].orig_val != NULL)
                                   ? saved[5].orig_val : "";

            if (fci_path_join(win_obj, sizeof(win_obj), root, "main.obj") != FCI_OK ||
                fci_path_join(win_exe, sizeof(win_exe), root, "prog.exe") != FCI_OK) {
                ok = false;
            }
            (void)snprintf(fo_arg, sizeof(fo_arg), "/Fo:%s", win_obj);
            (void)snprintf(fe_arg, sizeof(fe_arg), "/Fe:%s", win_exe);
            (void)snprintf(inc_val_a, sizeof(inc_val_a), "%s;%s", inc_a, orig_inc);
            (void)snprintf(inc_val_b, sizeof(inc_val_b), "%s;%s", inc_b, orig_inc);

            const char *cl_argv[5]   = {"cl", "/nologo", "/c", src_c, fo_arg};
            const char *link_argv[4] = {"cl", "/nologo", win_obj, fe_arg};
            const char *run_argv[1]  = {win_exe};
            fci_ccache_stats_t s1, s2, s3, s4;

            if (ok) {
                test_env_set_var("INCLUDE", inc_val_a);
                if (fci_ccache_exec(&copts, cl_argv, 5U, &s1, &err) != FCI_OK ||
                    !s1.cacheable || s1.cache_hit || s1.exit_code != 0) {
                    ok = false;
                }
            }
            if (ok) {
                fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls));
                ls.argv = link_argv; ls.argc = 4U;
                fci_proc_result_t lr;
                if (fci_proc_run(&ls, &lr, NULL) != FCI_OK || lr.exit_code != 0) ok = false;
                fci_proc_result_free(&lr);
            }
            if (ok) {
                fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs));
                rs.argv = run_argv; rs.argc = 1U;
                fci_proc_result_t rr;
                if (fci_proc_run(&rs, &rr, NULL) != FCI_OK || rr.exit_code != 10) ok = false;
                fci_proc_result_free(&rr);
            }

            if (ok) {
                (void)fci_remove_file(win_obj);
                if (fci_ccache_exec(&copts, cl_argv, 5U, &s2, &err) != FCI_OK ||
                    !s2.cache_hit || s2.exit_code != 0) {
                    ok = false;
                }
            }

            if (ok) {
                test_env_set_var("INCLUDE", inc_val_b);
                if (fci_ccache_exec(&copts, cl_argv, 5U, &s3, &err) != FCI_OK ||
                    s3.cache_hit || s3.exit_code != 0) {
                    ok = false;
                }
            }
            if (ok) {
                fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls));
                ls.argv = link_argv; ls.argc = 4U;
                fci_proc_result_t lr;
                if (fci_proc_run(&ls, &lr, NULL) != FCI_OK || lr.exit_code != 0) ok = false;
                fci_proc_result_free(&lr);
            }
            if (ok) {
                fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs));
                rs.argv = run_argv; rs.argc = 1U;
                fci_proc_result_t rr;
                if (fci_proc_run(&rs, &rr, NULL) != FCI_OK || rr.exit_code != 20) ok = false;
                fci_proc_result_free(&rr);
            }

            if (ok) {
                const char *hb2 = "#define CONFIG_VAL 30\n";
                if (fci_write_file_atomic(hdr_b, hb2, strlen(hb2), 0644U, &err) != FCI_OK ||
                    fci_ccache_exec(&copts, cl_argv, 5U, &s4, &err) != FCI_OK ||
                    s4.cache_hit || s4.exit_code != 0) {
                    ok = false;
                }
            }
            if (ok) {
                fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls));
                ls.argv = link_argv; ls.argc = 4U;
                fci_proc_result_t lr;
                if (fci_proc_run(&ls, &lr, NULL) != FCI_OK || lr.exit_code != 0) ok = false;
                fci_proc_result_free(&lr);
            }
            if (ok) {
                fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs));
                rs.argv = run_argv; rs.argc = 1U;
                fci_proc_result_t rr;
                if (fci_proc_run(&rs, &rr, NULL) != FCI_OK || rr.exit_code != 30) ok = false;
                fci_proc_result_free(&rr);
            }
        }
#endif
    }

    test_env_restore_all(saved, 7U);
    (void)fci_remove_tree(root, NULL);
    EXPECT_TRUE(ok);
}
/* ---- 24. Long (>= 512 bytes) C/C++ #include paths in dep_scan & ccache (#4) ---- */
void test_long_include_paths_depscan_and_ccache(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_longinc_%llu", (unsigned long long)fci_now_ns());

    fci_err_t err;
    fci_err_clear(&err);

    /* Part A (all platforms, including Windows): > 600-byte #include path normalizing to sub/deep.h */
    char sub_dir[FCI_MAX_PATH], sub_hdr[FCI_MAX_PATH], norm_src[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(sub_dir,  sizeof(sub_dir),  root, "sub"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sub_hdr,  sizeof(sub_hdr),  sub_dir, "deep.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(norm_src, sizeof(norm_src), root, "norm_main.c"), FCI_OK);

    const char *h1 = "#define DEEP_VAL 41\n";
    const char *h2 = "#define DEEP_VAL 42\n";
    EXPECT_EQ_U64(fci_write_file_atomic(sub_hdr, h1, strlen(h1), 0644U, &err), FCI_OK);

    /* Build a > 600-byte include specifier ("sub/../sub/../...sub/deep.h") */
    char norm_inc[1024];
    size_t npos = 0;
    for (size_t i = 0; i < 90U && npos + 8U < sizeof(norm_inc); ++i) {
        memcpy(norm_inc + npos, "sub/../", 7U);
        npos += 7U;
    }
    memcpy(norm_inc + npos, "sub/deep.h", 11U);
    npos += 10U;
    EXPECT_TRUE(npos > 512U);

    char src_buf[1280];
    int  sn = snprintf(src_buf, sizeof(src_buf),
                       "#include \"%s\"\nint f(void) { return DEEP_VAL; }\n", norm_inc);
    EXPECT_TRUE(sn > 0 && (size_t)sn < sizeof(src_buf));
    EXPECT_EQ_U64(fci_write_file_atomic(norm_src, src_buf, (size_t)sn, 0644U, &err), FCI_OK);

    const char *norm_ent[1] = {"norm_main.c"};
    fci_dep_scan_result_t r1, r2;
    memset(&r1, 0, sizeof(r1));
    memset(&r2, 0, sizeof(r2));
    EXPECT_EQ_U64(fci_dep_scan_c(root, norm_ent, 1U, NULL, 0U, false, &r1, &err), FCI_OK);
    EXPECT_EQ_U64(r1.files_scanned, 2U);

    EXPECT_EQ_U64(fci_write_file_atomic(sub_hdr, h2, strlen(h2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan_c(root, norm_ent, 1U, NULL, 0U, false, &r2, &err), FCI_OK);
    EXPECT_EQ_U64(r2.files_scanned, 2U);
    EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
    fci_dep_scan_result_free(&r1);
    fci_dep_scan_result_free(&r2);

    /* Part A2 (all platforms): > 600-byte ASM .include directive resolves and hashes */
    char asm_src[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(asm_src, sizeof(asm_src), root, "norm_asm.S"), FCI_OK);
    sn = snprintf(src_buf, sizeof(src_buf), ".include \"%s\"\n.globl f_asm\n", norm_inc);
    EXPECT_TRUE(sn > 0 && (size_t)sn < sizeof(src_buf));
    EXPECT_EQ_U64(fci_write_file_atomic(asm_src, src_buf, (size_t)sn, 0644U, &err), FCI_OK);
    const char *asm_ent[1] = {"norm_asm.S"};
    fci_dep_scan_result_t ra;
    memset(&ra, 0, sizeof(ra));
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_ASM, root, asm_ent, 1U, NULL, 0U, NULL, false, &ra, &err), FCI_OK);
    EXPECT_EQ_U64(ra.files_scanned, 2U);
    fci_dep_scan_result_free(&ra);

    /* Part B (all platforms): unrepresentable > FCI_MAX_PATH include MUST return FCI_ERR_LIMIT */
    char ovf_src[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(ovf_src, sizeof(ovf_src), root, "ovf_main.c"), FCI_OK);
    size_t ovf_cap = 5120U;
    char  *ovf_buf = (char *)malloc(ovf_cap);
    EXPECT_TRUE(ovf_buf != NULL);
    if (ovf_buf != NULL) {
        size_t opos = 0;
        memcpy(ovf_buf + opos, "#include \"", 10U);
        opos += 10U;
        for (unsigned i = 0; i < 750U && opos + 16U < ovf_cap - 32U; ++i) {
            int wn = snprintf(ovf_buf + opos, ovf_cap - opos, "d%04u/", i);
            if (wn > 0) opos += (size_t)wn;
        }
        memcpy(ovf_buf + opos, "deep.h\"\n", 9U);
        opos += 8U;
        EXPECT_TRUE(opos > FCI_MAX_PATH);
        EXPECT_EQ_U64(fci_write_file_atomic(ovf_src, ovf_buf, opos, 0644U, &err), FCI_OK);
        free(ovf_buf);

        const char *ovf_ent[1] = {"ovf_main.c"};
        fci_dep_scan_result_t rovf;
        memset(&rovf, 0, sizeof(rovf));
        EXPECT_EQ_U64(fci_dep_scan_c(root, ovf_ent, 1U, NULL, 0U, false, &rovf, &err), FCI_ERR_LIMIT);
        fci_dep_scan_result_free(&rovf);
    }

#if !defined(FCI_OS_WINDOWS)
    /* Part C (POSIX): genuinely nested filesystem path > 511 bytes + real ccache invalidation */
    char rel_deep[1024];
    size_t dpos = 0;
    for (unsigned i = 0; i < 12U; ++i) {
        int wn = snprintf(rel_deep + dpos, sizeof(rel_deep) - dpos,
                          "nested_segment_%02u_aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa/", i);
        EXPECT_TRUE(wn > 0);
        dpos += (size_t)wn;
    }
    int wn_tail = snprintf(rel_deep + dpos, sizeof(rel_deep) - dpos, "deep_target.h");
    EXPECT_TRUE(wn_tail > 0);
    dpos += (size_t)wn_tail;
    EXPECT_TRUE(dpos > 512U);

    char deep_hdr_path[FCI_MAX_PATH], deep_src_path[FCI_MAX_PATH];
    char cdir[FCI_MAX_PATH], obj[FCI_MAX_PATH], exe[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(deep_hdr_path, sizeof(deep_hdr_path), root, rel_deep), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(deep_src_path, sizeof(deep_src_path), root, "deep_main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cdir,          sizeof(cdir),          root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj,           sizeof(obj),           root, "deep_main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe,           sizeof(exe),           root, "deep_prog"), FCI_OK);

    EXPECT_EQ_U64(fci_write_file_atomic(deep_hdr_path, h1, strlen(h1), 0644U, &err), FCI_OK);
    sn = snprintf(src_buf, sizeof(src_buf),
                  "#include \"%s\"\nint main(void) { return DEEP_VAL; }\n", rel_deep);
    EXPECT_TRUE(sn > 0 && (size_t)sn < sizeof(src_buf));
    EXPECT_EQ_U64(fci_write_file_atomic(deep_src_path, src_buf, (size_t)sn, 0644U, &err), FCI_OK);

    const char *deep_ent[1] = {"deep_main.c"};
    fci_dep_scan_result_t rd1, rd2;
    memset(&rd1, 0, sizeof(rd1));
    memset(&rd2, 0, sizeof(rd2));
    EXPECT_EQ_U64(fci_dep_scan_c(root, deep_ent, 1U, NULL, 0U, false, &rd1, &err), FCI_OK);
    EXPECT_EQ_U64(rd1.files_scanned, 2U);
    EXPECT_EQ_U64(rd1.unresolved_system_includes, 0U);

    /* Also verify angle-bracket <...> include > 511 bytes via -I search dir */
    char deep_ang_src[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(deep_ang_src, sizeof(deep_ang_src), root, "deep_ang.c"), FCI_OK);
    sn = snprintf(src_buf, sizeof(src_buf),
                  "#include <%s>\nint g(void) { return DEEP_VAL; }\n", rel_deep);
    EXPECT_TRUE(sn > 0 && (size_t)sn < sizeof(src_buf));
    EXPECT_EQ_U64(fci_write_file_atomic(deep_ang_src, src_buf, (size_t)sn, 0644U, &err), FCI_OK);
    const char *ang_ent[1]  = {"deep_ang.c"};
    const char *ang_dirs[1] = {root};
    fci_dep_scan_result_t rang;
    memset(&rang, 0, sizeof(rang));
    EXPECT_EQ_U64(fci_dep_scan_c(root, ang_ent, 1U, ang_dirs, 1U, false, &rang, &err), FCI_OK);
    EXPECT_EQ_U64(rang.files_scanned, 2U);
    EXPECT_EQ_U64(rang.unresolved_system_includes, 0U);
    fci_dep_scan_result_free(&rang);

    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe_argv[2] = {cc, "--version"};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = probe_argv;
    pspec.argc = 2U;
    fci_proc_result_t pres;
    bool has_cc = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
    fci_proc_result_free(&pres);

    if (has_cc) {
        fci_ccache_opts_t copts;
        memset(&copts, 0, sizeof(copts));
        copts.cache_dir = cdir;

        const char *cc_argv[5]   = {cc, "-c", deep_src_path, "-o", obj};
        const char *link_argv[4] = {cc, obj, "-o", exe};
        const char *run_argv[1]  = {exe};
        fci_ccache_stats_t s1, s2, s3;

        /* Cold build -> exit code 41 */
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cc_argv, 5U, &s1, &err), FCI_OK);
        EXPECT_TRUE(s1.cacheable && !s1.cache_hit && s1.exit_code == 0);
        {
            fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls));
            ls.argv = link_argv; ls.argc = 4U;
            fci_proc_result_t lr;
            EXPECT_EQ_U64(fci_proc_run(&ls, &lr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)lr.exit_code, 0U);
            fci_proc_result_free(&lr);

            fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs));
            rs.argv = run_argv; rs.argc = 1U;
            fci_proc_result_t rr;
            EXPECT_EQ_U64(fci_proc_run(&rs, &rr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)rr.exit_code, 41U);
            fci_proc_result_free(&rr);
        }

        /* Warm build -> cache HIT */
        (void)fci_remove_file(obj);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cc_argv, 5U, &s2, &err), FCI_OK);
        EXPECT_TRUE(s2.cache_hit && s2.exit_code == 0);

        /* Mutate > 511-byte nested header -> MUST invalidate digest and cache MISS -> 42 */
        EXPECT_EQ_U64(fci_write_file_atomic(deep_hdr_path, h2, strlen(h2), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_dep_scan_c(root, deep_ent, 1U, NULL, 0U, false, &rd2, &err), FCI_OK);
        EXPECT_EQ_U64(rd2.files_scanned, 2U);
        EXPECT_TRUE(!fci_digest_eq(&rd1.combined_digest, &rd2.combined_digest));

        EXPECT_EQ_U64(fci_ccache_exec(&copts, cc_argv, 5U, &s3, &err), FCI_OK);
        EXPECT_TRUE(!s3.cache_hit && s3.exit_code == 0);
        {
            fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls));
            ls.argv = link_argv; ls.argc = 4U;
            fci_proc_result_t lr;
            EXPECT_EQ_U64(fci_proc_run(&ls, &lr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)lr.exit_code, 0U);
            fci_proc_result_free(&lr);

            fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs));
            rs.argv = run_argv; rs.argc = 1U;
            fci_proc_result_t rr;
            EXPECT_EQ_U64(fci_proc_run(&rs, &rr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)rr.exit_code, 42U);
            fci_proc_result_free(&rr);
        }
    }
    fci_dep_scan_result_free(&rd1);
    fci_dep_scan_result_free(&rd2);
#endif

    (void)fci_remove_tree(root, NULL);
}
/* -I pointing at a Clang header map (.hmap file): the scanner cannot model it. */
void test_ccache_header_map_not_cached(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], hmap[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_hmap_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hmap, sizeof(hmap), root, "proj.hmap"), FCI_OK);
#if defined(_MSC_VER)
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
#else
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
#endif
    test_write_rel(root, "unit.c", "int fci_hmap(void) { return 1; }\n");
    test_write_rel(root, "proj.hmap", "pamh");
    fci_err_t err;
    fci_err_clear(&err);
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st;
#if defined(_MSC_VER)
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    const char *argv[6] = {FASTCI_TEST_CC, "/I", hmap, "/c", src, fo};
    size_t argc = 6U;
#else
    const char *argv[7] = {FASTCI_TEST_CC, "-I", hmap, "-c", src, "-o", obj};
    size_t argc = 7U;
#endif
    (void)fci_ccache_exec(&copts, argv, argc, &st, &err);
    EXPECT_TRUE(!st.cacheable);
    (void)fci_remove_tree(root, NULL);
}
#if (defined(_MSC_VER))
/* End to end with cl.exe: the bug report repro. b.h changes, the object must too. */
void test_ccache_msvc_includer_dir_header_change(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvcinc_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "src/main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "main.obj"), FCI_OK);
    test_write_rel(root, "src/main.c", "#include \"sub/a.h\"\nint fci_v(void){ return VALUE; }\n");
    test_write_rel(root, "src/sub/a.h", "#include \"b.h\"\n");
    test_write_rel(root, "src/b.h", "#define VALUE 1\n");

    fci_err_t err;
    fci_err_clear(&err);
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st;
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    const char *argv[5] = {FASTCI_TEST_CC, "/nologo", "/c", src, fo};
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0U);
    EXPECT_TRUE(st.cacheable && !st.cache_hit);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);

    test_write_rel(root, "src/b.h", "#define VALUE 22\n");
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
    EXPECT_TRUE(!st.cache_hit);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);
    (void)fci_remove_tree(root, NULL);
}
#endif

#if (defined(_MSC_VER))
/* clang-cl's /showIncludes does not list #embed files: a changed blob (same size)
 * must still be a miss. Skipped when clang-cl is not on PATH. */
void test_ccache_clang_cl_embed_change(void) {
    const char *probe[2] = {"clang-cl", "--version"};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv             = probe;
    pspec.argc             = 2U;
    pspec.timeout_ms       = 30000U;
    pspec.max_output_bytes = 65536U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    bool have = fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0;
    fci_proc_result_free(&pres);
    if (!have) {
        printf("  [SKIP] clang-cl not found\n");
        return;
    }
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_ccembed_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "e.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "e.obj"), FCI_OK);
    test_write_rel(root, "e.c", "const char fci_blob[] = {\n#embed \"blob.bin\"\n};\n");
    test_write_rel(root, "blob.bin", "abc");

    fci_err_t err;
    fci_err_clear(&err);
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st;
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    const char *argv[7] = {"clang-cl", "/nologo", "/Brepro", "-Wno-c23-extensions", "/c", src, fo};
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0U);
    EXPECT_TRUE(st.cacheable && !st.cache_hit);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);

    test_write_rel(root, "blob.bin", "xyz");
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st, &err), FCI_OK);
    EXPECT_TRUE(!st.cache_hit);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);
    (void)fci_remove_tree(root, NULL);
}
#endif

/* A file added next to the source invalidates the direct-mode manifest. When it
 * does not change the compile, the preprocess-only probe must still give a hit;
 * when it does (a __has_include target appears) it must be a miss, and going back
 * to the earlier tree must hit again. */
void test_ccache_dir_change_probe_reuse(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], opt[FCI_MAX_PATH], unrel[FCI_MAX_PATH];
    char qsrc[FCI_MAX_PATH], qobj[FCI_MAX_PATH], rsrc[FCI_MAX_PATH], robj[FCI_MAX_PATH];
    char opt2[FCI_MAX_PATH], asrc[FCI_MAX_PATH], aobj[FCI_MAX_PATH], opt3[FCI_MAX_PATH];
    char artmp[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_probe_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "p.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(opt, sizeof(opt), root, "opt.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(unrel, sizeof(unrel), root, "unrelated.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(qsrc, sizeof(qsrc), root, "q.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rsrc, sizeof(rsrc), root, "r.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(opt2, sizeof(opt2), root, "opt2.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(asrc, sizeof(asrc), root, "s.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(opt3, sizeof(opt3), root, "opt3.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(artmp, sizeof(artmp), root, "stAbC123"), FCI_OK);
    test_write_rel(root, "p.c", "#include \"a.h\"\nint fci_probe(void) { return A; }\n");
    test_write_rel(root, "a.h", "#define A 1\n");
    /* q.c tests for opt.h without including it: the dependency list never names
     * opt.h, so creating it must not be served from a key built on that list. */
    test_write_rel(root, "q.c",
                   "#if defined(__has_include)\n#if __has_include(\"opt.h\")\n#define V 1\n"
                   "#else\n#define V 2\n#endif\n#else\n#define V 2\n#endif\n"
                   "int fci_probe_q(void) { return V; }\n");
    /* r.c names the probed file through a macro: FastCi cannot tell which file
     * is probed, so the include-path probe must not serve it. */
    test_write_rel(root, "r.c",
                   "#define OPT2 \"opt2.h\"\n"
                   "#if defined(__has_include)\n#if __has_include(OPT2)\n#define W 1\n"
                   "#else\n#define W 2\n#endif\n#else\n#define W 2\n#endif\n"
                   "int fci_probe_r(void) { return W; }\n");
    /* s.c probes through an alias the way glibc's <sys/cdefs.h> defines
     * __glibc_has_include, with the builtin also named in a comment: the
     * operand is still readable, so the probe may serve it. */
    test_write_rel(root, "alias.h",
                   "/* Not function-like, so that __has_include can inhibit expansion. */\n"
                   "#ifdef __has_include\n# define my_has_include __has_include\n"
                   "#else\n# define my_has_include(header) 0\n#endif\n");
    test_write_rel(root, "s.c",
                   "#include \"alias.h\"\n"
                   "#if my_has_include(\"opt3.h\")\n#define X 1\n#else\n#define X 2\n#endif\n"
                   "int fci_probe_s(void) { return X; }\n");

    fci_err_t err;
    fci_err_clear(&err);
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st;
#if defined(_MSC_VER)
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "p.obj"), FCI_OK);
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    const char *argv[6] = {FASTCI_TEST_CC, "/nologo", "/std:clatest", "/c", src, fo};
    size_t argc = 6U;
    EXPECT_EQ_U64(fci_path_join(qobj, sizeof(qobj), root, "q.obj"), FCI_OK);
    char qfo[FCI_MAX_PATH + 8U];
    fn = snprintf(qfo, sizeof(qfo), "/Fo%s", qobj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(qfo));
    const char *qargv[6] = {FASTCI_TEST_CC, "/nologo", "/std:clatest", "/c", qsrc, qfo};
    EXPECT_EQ_U64(fci_path_join(robj, sizeof(robj), root, "r.obj"), FCI_OK);
    char rfo[FCI_MAX_PATH + 8U];
    fn = snprintf(rfo, sizeof(rfo), "/Fo%s", robj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(rfo));
    const char *rargv[6] = {FASTCI_TEST_CC, "/nologo", "/std:clatest", "/c", rsrc, rfo};
    EXPECT_EQ_U64(fci_path_join(aobj, sizeof(aobj), root, "s.obj"), FCI_OK);
    char afo[FCI_MAX_PATH + 8U];
    fn = snprintf(afo, sizeof(afo), "/Fo%s", aobj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(afo));
    const char *aargv[6] = {FASTCI_TEST_CC, "/nologo", "/std:clatest", "/c", asrc, afo};
#else
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "p.o"), FCI_OK);
    const char *argv[6] = {FASTCI_TEST_CC, "-O1", "-c", src, "-o", obj};
    size_t argc = 6U;
    EXPECT_EQ_U64(fci_path_join(qobj, sizeof(qobj), root, "q.o"), FCI_OK);
    const char *qargv[6] = {FASTCI_TEST_CC, "-O1", "-c", qsrc, "-o", qobj};
    EXPECT_EQ_U64(fci_path_join(robj, sizeof(robj), root, "r.o"), FCI_OK);
    const char *rargv[6] = {FASTCI_TEST_CC, "-O1", "-c", rsrc, "-o", robj};
    EXPECT_EQ_U64(fci_path_join(aobj, sizeof(aobj), root, "s.o"), FCI_OK);
    const char *aargv[6] = {FASTCI_TEST_CC, "-O1", "-c", asrc, "-o", aobj};
#endif
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, argc, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0U);
    EXPECT_TRUE(st.cacheable && !st.cache_hit);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, qargv, argc, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0U);
    EXPECT_TRUE(st.cacheable && !st.cache_hit);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, rargv, argc, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0U);
    EXPECT_TRUE(!st.cache_hit);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, aargv, argc, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0U);
    EXPECT_TRUE(st.cacheable && !st.cache_hit);

    /* A binutils temp file (ar/ranlib write "stXXXXXX" with mode 0600 next to
     * the archive) appearing in a watched directory is not a header: the
     * manifest stays valid. */
    test_write_rel(root, "stAbC123", "!<arch>\n");
#if !defined(FCI_OS_WINDOWS)
    EXPECT_TRUE(chmod(artmp, 0600) == 0);
#endif
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, argc, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);
    EXPECT_EQ_U64(fci_remove_file(artmp), FCI_OK);

    /* Unrelated header added in a watched directory: same object, must hit. */
    test_write_rel(root, "unrelated.h", "#define U 1\n");
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, argc, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);

    /* Back to the first tree: the earlier object is reused. */
    EXPECT_EQ_U64(fci_remove_file(unrel), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, argc, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);

    /* __has_include target created but not included: the object changes, must miss. */
    test_write_rel(root, "opt.h", "#define OPT 40\n");
    EXPECT_EQ_U64(fci_ccache_exec(&copts, qargv, argc, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0U);
    EXPECT_TRUE(!st.cache_hit);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, qargv, argc, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);

    /* Deleted again: the first object is served through the existence
     * fingerprint, without compiling. */
    EXPECT_EQ_U64(fci_remove_file(opt), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, qargv, argc, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);

    /* Alias probe: served by the include-path probe after an unrelated change,
     * a miss once its target exists, and served again once it is gone. */
    test_write_rel(root, "unrelated2.h", "#define U2 1\n");
    EXPECT_EQ_U64(fci_ccache_exec(&copts, aargv, argc, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);
    test_write_rel(root, "opt3.h", "#define OPT3 1\n");
    EXPECT_EQ_U64(fci_ccache_exec(&copts, aargv, argc, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0U);
    EXPECT_TRUE(!st.cache_hit);
    EXPECT_EQ_U64(fci_remove_file(opt3), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, aargv, argc, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);

    /* Probe through a macro operand: creating the file must not be served. */
    test_write_rel(root, "opt2.h", "#define OPT2_PRESENT 1\n");
    EXPECT_EQ_U64(fci_ccache_exec(&copts, rargv, argc, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0U);
    EXPECT_TRUE(!st.cache_hit);
    EXPECT_EQ_U64(fci_remove_file(opt2), FCI_OK);
    (void)fci_remove_tree(root, NULL);
}
/* An in-place source edit leaves the watched directory mtime unchanged, so
 * the manifest falls into the Tier-2 stale-file rehash. After that lookup
 * misses, Path A3 must NOT spawn a preprocess-only probe just to rediscover
 * the same includes before compiling: one compiler invocation for the edit.
 * Reverting the source content still hits the original object from Tier 2. */
void test_ccache_source_edit_skips_extra_probe(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH], tools[FCI_MAX_PATH];
    char cache[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH], hdr[FCI_MAX_PATH];
    char wrap[FCI_MAX_PATH], log[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_incprobe_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(tools, sizeof(tools), root, "tools"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), ws, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr, sizeof(hdr), ws, "h.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), ws, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(wrap, sizeof(wrap), tools, "ccwrap"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(log, sizeof(log), tools, "log.txt"), FCI_OK);
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(ws, &err), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(tools, &err), FCI_OK);
    const char *script =
        "#!/bin/sh\n"
        "printf '%s\\n' \"$*\" >> \"$FASTCI_TEST_WRAP_LOG\"\n"
        "exec \"$FASTCI_TEST_REAL_CC\" \"$@\"\n";
    EXPECT_EQ_U64(fci_write_file_atomic(wrap, script, strlen(script), 0755U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(log, "", 0U, 0644U, &err), FCI_OK);
    const char *hdr_src  = "#define HVAL 1\n";
    const char *orig_src = "#include \"h.h\"\nint fci_incprobe(void) { return HVAL; }\n";
    const char *mut_src  = "#include \"h.h\"\nint fci_incprobe(void) { return 2; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, hdr_src, strlen(hdr_src), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, orig_src, strlen(orig_src), 0644U, &err), FCI_OK);

    EXPECT_EQ_U64(setenv("FASTCI_TEST_REAL_CC", cc, 1), 0);
    EXPECT_EQ_U64(setenv("FASTCI_TEST_WRAP_LOG", log, 1), 0);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    const char *argv[6] = {wrap, "-O0", "-c", src, "-o", obj};
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.exit_code == 0 && st.cacheable && !st.cache_hit);
    fci_digest_t d_orig, d_mut;
    EXPECT_EQ_U64(fci_blake3_file(obj, &d_orig, NULL, &err), FCI_OK);

    /* In-place edit (no directory mtime change) -> Tier-2 miss -> one compile. */
    EXPECT_EQ_U64(fci_write_file_atomic(log, "", 0U, 0644U, &err), FCI_OK);
    {
        FILE *fp = fopen(src, "wb");
        EXPECT_TRUE(fp != NULL);
        if (fp != NULL) {
            (void)fwrite(mut_src, 1U, strlen(mut_src), fp);
            (void)fclose(fp);
        }
    }
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.exit_code == 0 && st.cacheable && !st.cache_hit);
    EXPECT_EQ_U64(fci_blake3_file(obj, &d_mut, NULL, &err), FCI_OK);
    EXPECT_TRUE(!fci_digest_eq(&d_orig, &d_mut));
    {
        uint8_t *ldata = NULL;
        size_t   llen  = 0U;
        EXPECT_EQ_U64(fci_read_file(log, 1024U * 1024U, &ldata, &llen, NULL), FCI_OK);
        size_t invocations = 0U;
        if (ldata != NULL) {
            char  *text = (char *)ldata;
            char  *p    = text;
            while (*p != '\0') {
                char *nl = strchr(p, '\n');
                if (nl != NULL) *nl = '\0';
                if (strstr(p, "unit.c") != NULL) invocations++;
                if (nl == NULL) break;
                p = nl + 1;
            }
        }
        free(ldata);
        EXPECT_EQ_U64((uint64_t)invocations, 1U);
    }

    /* Restoring the original content hits the first object with no compile. */
    EXPECT_EQ_U64(fci_write_file_atomic(log, "", 0U, 0644U, &err), FCI_OK);
    {
        FILE *fp = fopen(src, "wb");
        EXPECT_TRUE(fp != NULL);
        if (fp != NULL) {
            (void)fwrite(orig_src, 1U, strlen(orig_src), fp);
            (void)fclose(fp);
        }
    }
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.exit_code == 0 && st.cacheable && st.cache_hit);
    fci_digest_t d_back;
    EXPECT_EQ_U64(fci_blake3_file(obj, &d_back, NULL, &err), FCI_OK);
    EXPECT_TRUE(fci_digest_eq(&d_orig, &d_back));
    {
        uint8_t *ldata = NULL;
        size_t   llen  = 0U;
        (void)fci_read_file(log, 1024U * 1024U, &ldata, &llen, NULL);
        bool ran = (ldata != NULL && strstr((const char *)ldata, "unit.c") != NULL);
        EXPECT_TRUE(!ran);
        free(ldata);
    }

    (void)unsetenv("FASTCI_TEST_REAL_CC");
    (void)unsetenv("FASTCI_TEST_WRAP_LOG");
    (void)fci_remove_tree(root, NULL);
#endif
}
#if !(defined(_MSC_VER))
/* -frecord-gcc-switches stores -o in the object: x.o built into a.dir and b.dir
 * must not share a cache entry. Without the flag they still do. */
void test_ccache_record_command_line_output_key(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], oa[FCI_MAX_PATH], ob[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_reccmd_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "x.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(oa, sizeof(oa), root, "a.dir/x.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ob, sizeof(ob), root, "b.dir/x.o"), FCI_OK);
    test_write_rel(root, "x.c", "int fci_rec(void) { return 7; }\n");
    test_write_rel(root, "a.dir/.keep", "");
    test_write_rel(root, "b.dir/.keep", "");
    fci_err_t err;
    fci_err_clear(&err);
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st;

    const char *pa[6] = {FASTCI_TEST_CC, "-O2", "-c", src, "-o", oa};
    const char *pb[6] = {FASTCI_TEST_CC, "-O2", "-c", src, "-o", ob};
    EXPECT_EQ_U64(fci_ccache_exec(&copts, pa, 6U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cacheable && !st.cache_hit);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, pb, 6U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);

    const char *ra[7] = {FASTCI_TEST_CC, "-O2", "-frecord-gcc-switches", "-c", src, "-o", oa};
    const char *rb[7] = {FASTCI_TEST_CC, "-O2", "-frecord-gcc-switches", "-c", src, "-o", ob};
    EXPECT_EQ_U64(fci_ccache_exec(&copts, ra, 7U, &st, &err), FCI_OK);
    if (st.exit_code == 0) {
        EXPECT_TRUE(!st.cache_hit);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, rb, 7U, &st, &err), FCI_OK);
        EXPECT_TRUE(!st.cache_hit);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, ra, 7U, &st, &err), FCI_OK);
        EXPECT_TRUE(st.cache_hit);
    }
    (void)fci_remove_tree(root, NULL);
}
#endif

/* Clang -MJ produces a side file that must be restored on a cache hit. */
void test_ccache_mj_side_output(void) {
    const char *probe_argv[2] = {"clang", "--version"};
    fci_proc_spec_t probe;
    memset(&probe, 0, sizeof(probe));
    probe.argv = probe_argv;
    probe.argc = 2U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    if (fci_proc_run(&probe, &pres, NULL) != FCI_OK || pres.exit_code != 0) {
        fci_proc_result_free(&pres);
        return; /* clang is not available in this environment */
    }
    fci_proc_result_free(&pres);

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], mj[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_mj_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src,  sizeof(src),  root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj,  sizeof(obj),  root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(mj,   sizeof(mj),   root, "unit.json"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);
    const char *body = "int fci_mj_unit(void) { return 7; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, body, strlen(body), 0644U, &err), FCI_OK);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;

    const char *cargv[7] = {"clang", "-c", src, "-o", obj, "-MJ", mj};
    fci_ccache_stats_t s1, s2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, cargv, 7U, &s1, &err), FCI_OK);
    EXPECT_EQ_U64(s1.exit_code, 0);
    EXPECT_TRUE(s1.cacheable);
    EXPECT_TRUE(!s1.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj) && fci_file_exists(mj));

    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(mj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, cargv, 7U, &s2, &err), FCI_OK);
    EXPECT_EQ_U64(s2.exit_code, 0);
    EXPECT_TRUE(s2.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj) && fci_file_exists(mj));

    /* Compile-time coverage flags (--coverage / -ftest-coverage) emit .gcno side outputs
     * and must safely bypass caching instead of dropping the side file on cache hits. */
    const char *cov_argv[6] = {"clang", "--coverage", "-c", src, "-o", obj};
    fci_ccache_stats_t s_cov;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, cov_argv, 6U, &s_cov, &err), FCI_OK);
    EXPECT_EQ_U64(s_cov.exit_code, 0);
    EXPECT_TRUE(!s_cov.cacheable && !s_cov.cache_hit);

    (void)fci_remove_tree(root, NULL);
}
void test_line_continued_include_depscan_and_ccache(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH];
    char sub_dir[FCI_MAX_PATH], hdr[FCI_MAX_PATH], ign_hdr[FCI_MAX_PATH];
    char src_lf[FCI_MAX_PATH], src_crlf[FCI_MAX_PATH], src_bigmac[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_linecont_%llu", (unsigned long long)fci_now_ns());

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_path_join(cdir,       sizeof(cdir),       root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sub_dir,    sizeof(sub_dir),    root, "sub"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr,        sizeof(hdr),        sub_dir, "val.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ign_hdr,    sizeof(ign_hdr),    sub_dir, "ignored.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src_lf,     sizeof(src_lf),     root, "main_lf.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src_crlf,   sizeof(src_crlf),   root, "main_crlf.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src_bigmac, sizeof(src_bigmac), root, "main_bigmac.c"), FCI_OK);

    const char *hv1 = "#define CONT_VAL 11\n";
    const char *hv2 = "#define CONT_VAL 22\n";
    const char *ig  = "#define IGNORED 1\n";
    EXPECT_EQ_U64(fci_write_file_atomic(hdr,     hv1, strlen(hv1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(ign_hdr, ig,  strlen(ig),  0644U, &err), FCI_OK);

    /* LF line continuation + spliced // comment that must NOT include ignored.h */
    const char *lf_code =
        "// comment \\\n"
        "#include \"sub/ignored.h\"\n"
        "#include \\\n"
        "\"sub/val.h\"\n"
        "int main(void) { return CONT_VAL; }\n";
    /* CRLF multi-break line continuation across #, keyword, and path */
    const char *crlf_code =
        "#\\\r\n"
        "inc\\\r\n"
        "lude /* inline */ \\\r\n"
        "\"sub/\\\r\n"
        "val.h\"\r\n"
        "int main(void) { return CONT_VAL; }\r\n";

    EXPECT_EQ_U64(fci_write_file_atomic(src_lf,   lf_code,   strlen(lf_code),   0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src_crlf, crlf_code, strlen(crlf_code), 0644U, &err), FCI_OK);

    /* Large (> 10 KiB) backslash-continued #define must NOT trigger FCI_ERR_LIMIT */
    size_t big_cap = 16384U;
    char  *big_buf = (char *)malloc(big_cap);
    EXPECT_TRUE(big_buf != NULL);
    if (big_buf != NULL) {
        size_t pos = 0;
        pos += (size_t)snprintf(big_buf + pos, big_cap - pos, "#define BIG_MACRO \\\n");
        for (unsigned i = 0; i < 200U && pos + 80U < big_cap; ++i) {
            pos += (size_t)snprintf(big_buf + pos, big_cap - pos,
                                    "  /* row %03u */ 0x12345678U + 0x9ABCDEF0U + \\\n", i);
        }
        pos += (size_t)snprintf(big_buf + pos, big_cap - pos,
                                "  0U\n#include \\\n\"sub/val.h\"\nint f(void){return CONT_VAL;}\n");
        EXPECT_EQ_U64(fci_write_file_atomic(src_bigmac, big_buf, pos, 0644U, &err), FCI_OK);
        free(big_buf);
    }

    const char *e_lf[1]   = {"main_lf.c"};
    const char *e_crlf[1] = {"main_crlf.c"};
    const char *e_big[1]  = {"main_bigmac.c"};
    fci_dep_scan_result_t r_lf1, r_lf2, r_cr1, r_cr2, r_big;
    memset(&r_lf1, 0, sizeof(r_lf1));
    memset(&r_lf2, 0, sizeof(r_lf2));
    memset(&r_cr1, 0, sizeof(r_cr1));
    memset(&r_cr2, 0, sizeof(r_cr2));
    memset(&r_big, 0, sizeof(r_big));

    EXPECT_EQ_U64(fci_dep_scan_c(root, e_lf,   1U, NULL, 0U, false, &r_lf1, &err), FCI_OK);
    EXPECT_EQ_U64(r_lf1.files_scanned, 2U); /* main_lf.c + sub/val.h (NOT ignored.h) */
    EXPECT_EQ_U64(fci_dep_scan_c(root, e_crlf, 1U, NULL, 0U, false, &r_cr1, &err), FCI_OK);
    EXPECT_EQ_U64(r_cr1.files_scanned, 2U);
    EXPECT_EQ_U64(fci_dep_scan_c(root, e_big,  1U, NULL, 0U, false, &r_big, &err), FCI_OK);
    EXPECT_EQ_U64(r_big.files_scanned, 2U);

    EXPECT_EQ_U64(fci_write_file_atomic(hdr, hv2, strlen(hv2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan_c(root, e_lf,   1U, NULL, 0U, false, &r_lf2, &err), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan_c(root, e_crlf, 1U, NULL, 0U, false, &r_cr2, &err), FCI_OK);
    EXPECT_TRUE(!fci_digest_eq(&r_lf1.combined_digest, &r_lf2.combined_digest));
    EXPECT_TRUE(!fci_digest_eq(&r_cr1.combined_digest, &r_cr2.combined_digest));

    fci_dep_scan_result_free(&r_lf1);
    fci_dep_scan_result_free(&r_lf2);
    fci_dep_scan_result_free(&r_cr1);
    fci_dep_scan_result_free(&r_cr2);
    fci_dep_scan_result_free(&r_big);

    /* End-to-end ccache test: compile, warm hit, mutate continued header -> miss & new value */
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, hv1, strlen(hv1), 0644U, &err), FCI_OK);
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;

#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe_argv[2] = {cc, "--version"};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = probe_argv; pspec.argc = 2U;
    fci_proc_result_t pres;
    bool has_cc = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
    fci_proc_result_free(&pres);
    if (has_cc) {
        char obj[FCI_MAX_PATH], exe[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "cont.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "cont_bin"), FCI_OK);
        const char *cc_argv[5]   = {cc, "-c", src_crlf, "-o", obj};
        const char *link_argv[4] = {cc, obj, "-o", exe};
        const char *run_argv[1]  = {exe};
        fci_ccache_stats_t s1, s2, s3;

        EXPECT_EQ_U64(fci_ccache_exec(&copts, cc_argv, 5U, &s1, &err), FCI_OK);
        EXPECT_TRUE(s1.cacheable && !s1.cache_hit && s1.exit_code == 0);
        {
            fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls)); ls.argv = link_argv; ls.argc = 4U;
            fci_proc_result_t lr; EXPECT_EQ_U64(fci_proc_run(&ls, &lr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)lr.exit_code, 0U); fci_proc_result_free(&lr);
            fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs)); rs.argv = run_argv; rs.argc = 1U;
            fci_proc_result_t rr; EXPECT_EQ_U64(fci_proc_run(&rs, &rr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)rr.exit_code, 11U); fci_proc_result_free(&rr);
        }
        (void)fci_remove_file(obj);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cc_argv, 5U, &s2, &err), FCI_OK);
        EXPECT_TRUE(s2.cache_hit && s2.exit_code == 0);

        EXPECT_EQ_U64(fci_write_file_atomic(hdr, hv2, strlen(hv2), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cc_argv, 5U, &s3, &err), FCI_OK);
        EXPECT_TRUE(!s3.cache_hit && s3.exit_code == 0);
        {
            fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls)); ls.argv = link_argv; ls.argc = 4U;
            fci_proc_result_t lr; EXPECT_EQ_U64(fci_proc_run(&ls, &lr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)lr.exit_code, 0U); fci_proc_result_free(&lr);
            fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs)); rs.argv = run_argv; rs.argc = 1U;
            fci_proc_result_t rr; EXPECT_EQ_U64(fci_proc_run(&rs, &rr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)rr.exit_code, 22U); fci_proc_result_free(&rr);
        }
    }
#else
    const char *probe_argv[1] = {"cl"};
    fci_proc_spec_t pspec; memset(&pspec, 0, sizeof(pspec));
    pspec.argv = probe_argv; pspec.argc = 1U;
    fci_proc_result_t pres;
    bool has_cl = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK &&
                   (pres.stdout_len > 0U || pres.stderr_len > 0U));
    fci_proc_result_free(&pres);
    if (has_cl) {
        char obj[FCI_MAX_PATH], exe[FCI_MAX_PATH];
        char fo_arg[FCI_MAX_PATH + 8U], fe_arg[FCI_MAX_PATH + 8U];
        EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "cont.obj"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "cont.exe"), FCI_OK);
        (void)snprintf(fo_arg, sizeof(fo_arg), "/Fo:%s", obj);
        (void)snprintf(fe_arg, sizeof(fe_arg), "/Fe:%s", exe);
        const char *cl_argv[5]   = {"cl", "/nologo", "/c", src_crlf, fo_arg};
        const char *link_argv[4] = {"cl", "/nologo", obj, fe_arg};
        const char *run_argv[1]  = {exe};
        fci_ccache_stats_t s1, s2, s3;

        EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 5U, &s1, &err), FCI_OK);
        EXPECT_TRUE(s1.cacheable && !s1.cache_hit && s1.exit_code == 0);
        {
            fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls)); ls.argv = link_argv; ls.argc = 4U;
            fci_proc_result_t lr; EXPECT_EQ_U64(fci_proc_run(&ls, &lr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)lr.exit_code, 0U); fci_proc_result_free(&lr);
            fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs)); rs.argv = run_argv; rs.argc = 1U;
            fci_proc_result_t rr; EXPECT_EQ_U64(fci_proc_run(&rs, &rr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)rr.exit_code, 11U); fci_proc_result_free(&rr);
        }
        (void)fci_remove_file(obj);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 5U, &s2, &err), FCI_OK);
        EXPECT_TRUE(s2.cache_hit && s2.exit_code == 0);

        EXPECT_EQ_U64(fci_write_file_atomic(hdr, hv2, strlen(hv2), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 5U, &s3, &err), FCI_OK);
        EXPECT_TRUE(!s3.cache_hit && s3.exit_code == 0);
        {
            fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls)); ls.argv = link_argv; ls.argc = 4U;
            fci_proc_result_t lr; EXPECT_EQ_U64(fci_proc_run(&ls, &lr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)lr.exit_code, 0U); fci_proc_result_free(&lr);
            fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs)); rs.argv = run_argv; rs.argc = 1U;
            fci_proc_result_t rr; EXPECT_EQ_U64(fci_proc_run(&rs, &rr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)rr.exit_code, 22U); fci_proc_result_free(&rr);
        }
    }
#endif

    (void)fci_remove_tree(root, NULL);
}
void test_ccache_audit_regressions(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_cc121_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);

    /* 1. fci_cas_has_blob reports existence accurately */
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 1U, &err), FCI_OK);
    fci_digest_t bk;
    fci_blake3("preflight-blob-key", 18U, &bk);
    EXPECT_TRUE(!fci_cas_has_blob(&cas, &bk));
    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas, &bk, "ok", 2U, &err), FCI_OK);
    EXPECT_TRUE(fci_cas_has_blob(&cas, &bk));

    /* 2. `fastci cc -- -c x.c` MUST fail with exit code 2 (explicit `--` requires a compiler) */
#if defined(FASTCI_TEST_BIN)
    {
        const char *argv[5] = {FASTCI_TEST_BIN, "cc", "--", "-c", "x.c"};
        fci_proc_spec_t spec;
        memset(&spec, 0, sizeof(spec));
        spec.argv       = argv;
        spec.argc       = 5U;
        spec.timeout_ms = 30000U;
        fci_proc_result_t res;
        memset(&res, 0, sizeof(res));
        EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
        EXPECT_EQ_U64((uint64_t)res.exit_code, 2U);
        fci_proc_result_free(&res);
    }
#endif

    /* 3. Joined -xc, -Wl,-L / -Wl,-l link flags, and -Wp,-DMACRO handling */
#if !defined(_MSC_VER)
    {
        char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], exe[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "u.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "u.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "u.out"), FCI_OK);
        const char *code = "int main(void) { return 0; }\n";
        EXPECT_EQ_U64(fci_write_file_atomic(src, code, strlen(code), 0644U, &err), FCI_OK);

        fci_ccache_opts_t copts;
        memset(&copts, 0, sizeof(copts));
        copts.cache_dir = cdir;
        fci_ccache_stats_t st;

        /* Joined -xc MUST bypass cache rather than colliding with C++ mode;
         * only the separate `-x c` spelling is modeled. */
        const char *argv_xc[6] = {FASTCI_TEST_CC, "-xc", "-c", src, "-o", obj};
        EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_xc, 6U, &st, &err), FCI_OK);
        EXPECT_EQ_U64((uint64_t)st.exit_code, 0U);
        EXPECT_TRUE(!st.cacheable && !st.cache_hit);

        /* Linker -Wl,-L<dir> MUST bypass link cache */
        char wl_flag[FCI_MAX_PATH + 8U];
        (void)snprintf(wl_flag, sizeof(wl_flag), "-Wl,-L%s", root);
        const char *argv_wl[5] = {FASTCI_TEST_CC, obj, wl_flag, "-o", exe};
        EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_wl, 5U, &st, &err), FCI_OK);
        EXPECT_EQ_U64((uint64_t)st.exit_code, 0U);
        EXPECT_TRUE(!st.cacheable && !st.cache_hit);
    }
#endif

    (void)fci_remove_tree(root, NULL);
}
void test_compiler_exact_deps_kbuild_and_cow(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_pass3_%llu",
                   (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);

    /* 1. fci_copy_file_cow + fci_file_lock_acquire/release */
    {
        char src[FCI_MAX_PATH], dst[FCI_MAX_PATH], lkp[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "src.bin"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(dst, sizeof(dst), root, "dst.bin"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(lkp, sizeof(lkp), root, "probe.lock"), FCI_OK);
        const char payload[] = "fastci-pass3-cow-and-lock-payload-0123456789abcdef";
        EXPECT_EQ_U64(fci_write_file_atomic(src, payload, sizeof(payload) - 1U, 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_copy_file_cow(src, dst, &err), FCI_OK);
        fci_digest_t d1, d2;
        EXPECT_EQ_U64(fci_blake3_file(src, &d1, NULL, &err), FCI_OK);
        EXPECT_EQ_U64(fci_blake3_file(dst, &d2, NULL, &err), FCI_OK);
        EXPECT_TRUE(fci_digest_eq(&d1, &d2));

        fci_file_lock_t lk;
        EXPECT_TRUE(fci_file_lock_acquire(lkp, &lk));
        fci_file_lock_release(&lk);
    }

    /* 2. statcache user-flag persistence across reopen */
    {
        char cdir[FCI_MAX_PATH], fpath[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "sc"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(fpath, sizeof(fpath), root, "hdr.h"), FCI_OK);
        const char hdr[] = "#define X 1\n";
        EXPECT_EQ_U64(fci_write_file_atomic(fpath, hdr, sizeof(hdr) - 1U, 0644U, &err), FCI_OK);

        fci_statcache_t *sc = fci_statcache_open(cdir);
        EXPECT_TRUE(sc != NULL);
        fci_digest_t d;
        bool hit = false;
        EXPECT_EQ_U64(fci_statcache_hash_file(sc, fpath, &d, NULL, &hit, &err), FCI_OK);
        fci_statcache_set_user_flags(sc, fpath, 0x00030000U);
        EXPECT_EQ_U64(fci_statcache_flush(sc, &err), FCI_OK);
        fci_statcache_close(sc);

        sc = fci_statcache_open(cdir);
        EXPECT_TRUE(sc != NULL);
        fci_statcache_record_t rec;
        EXPECT_TRUE(fci_statcache_get_record(sc, fpath, &rec));
        EXPECT_EQ_U64(rec.flags & FCI_SC_USER_FLAG_MASK, 0x00030000U);
        fci_statcache_close(sc);
    }

#if !defined(FCI_OS_WINDOWS)
    /* 3. Linux Kbuild -Wp,-MMD,<depfile> + non-compiler -isystem invalidation */
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') {
        cc = "cc";
    }
    {
        const char *probe_argv[2] = {cc, "--version"};
        fci_proc_spec_t pspec;
        memset(&pspec, 0, sizeof(pspec));
        pspec.argv = probe_argv;
        pspec.argc = 2U;
        fci_proc_result_t pres;
        if (fci_proc_run(&pspec, &pres, NULL) != FCI_OK || pres.exit_code != 0) {
            cc = NULL;
        }
        fci_proc_result_free(&pres);
    }
    if (cc != NULL) {
        char cdir[FCI_MAX_PATH], isys[FCI_MAX_PATH], missing_inc[FCI_MAX_PATH], sys_h[FCI_MAX_PATH];
        char src_c[FCI_MAX_PATH], obj[FCI_MAX_PATH], depf[FCI_MAX_PATH];
        char wp_arg[FCI_MAX_PATH + 16U];
        EXPECT_EQ_U64(fci_path_join(cdir,        sizeof(cdir),        root, "cache"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(isys,        sizeof(isys),        root, "kinc"),  FCI_OK);
        EXPECT_EQ_U64(fci_path_join(missing_inc, sizeof(missing_inc), root, "nonexistent_inc"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(sys_h,       sizeof(sys_h),       isys, "kcfg.h"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(src_c,       sizeof(src_c),       root, "kmod.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(obj,         sizeof(obj),         root, "kmod.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(depf,        sizeof(depf),        root, ".kmod.o.d"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(isys, &err), FCI_OK);

        const char *h1 = "#define KVAL 11\n";
        const char *h2 = "#define KVAL 29\n";
        const char *sc_txt = "#include <kcfg.h>\nint kfn(void) { return KVAL; }\n";
        EXPECT_EQ_U64(fci_write_file_atomic(sys_h, h1, strlen(h1), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(src_c, sc_txt, strlen(sc_txt), 0644U, &err), FCI_OK);
        (void)snprintf(wp_arg, sizeof(wp_arg), "-Wp,-MMD,%s", depf);

        fci_ccache_opts_t copts;
        memset(&copts, 0, sizeof(copts));
        copts.cache_dir = cdir;

        /* Include a non-existent -I dir (as in out-of-tree Linux Kbuild O=...)
         * to verify cc_is_header_map does not misclassify missing dirs as .hmap. */
        const char *k_argv[10] = {cc, wp_arg, "-I", missing_inc, "-isystem", isys, "-c", src_c, "-o", obj};
        fci_ccache_stats_t s1, s2, s3;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, k_argv, 10U, &s1, &err), FCI_OK);
        EXPECT_TRUE(s1.cacheable && !s1.cache_hit && s1.exit_code == 0);
        EXPECT_TRUE(fci_file_exists(obj) && fci_file_exists(depf));

        (void)fci_remove_file(obj);
        (void)fci_remove_file(depf);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, k_argv, 10U, &s2, &err), FCI_OK);
        EXPECT_TRUE(s2.cacheable && s2.cache_hit && s2.exit_code == 0);
        EXPECT_TRUE(fci_file_exists(obj) && fci_file_exists(depf));

        /* Mutating a header inside non-compiler -isystem MUST invalidate -Wp,-MMD cache */
        EXPECT_EQ_U64(fci_write_file_atomic(sys_h, h2, strlen(h2), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, k_argv, 10U, &s3, &err), FCI_OK);
        EXPECT_TRUE(s3.cacheable && !s3.cache_hit && s3.exit_code == 0);
    }
#endif

    (void)fci_remove_tree(root, NULL);
}
/* ---- ccache E2E: hook-only unsupported source language + fail closed ---- */
void test_hooks_ccache_e2e(void) {
#if defined(FASTCI_FAKE_HOOK) && defined(FASTCI_FAKE_CC)
    char cwd[FCI_MAX_PATH];
    char root[FCI_MAX_PATH];
    char cfg[FCI_MAX_PATH];
    char src[FCI_MAX_PATH];
    char dep[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH];
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), &err), FCI_OK);
    (void)snprintf(root, sizeof(root), ".fastci_t_hookcc_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);
    char rel_src[FCI_MAX_PATH], rel_dep[FCI_MAX_PATH], rel_obj[FCI_MAX_PATH];
    char rel_cfg[FCI_MAX_PATH], rel_cache[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(rel_src, sizeof(rel_src), root, "unit.foo"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rel_dep, sizeof(rel_dep), root, "dep.foo"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rel_obj, sizeof(rel_obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rel_cfg, sizeof(rel_cfg), root, "hooks.json"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rel_cache, sizeof(rel_cache), root, "ccache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), cwd, rel_src), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep, sizeof(dep), cwd, rel_dep), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), cwd, rel_obj), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cfg, sizeof(cfg), cwd, rel_cfg), FCI_OK);
    const char *unit_v1 = "unit-v1\n";
    const char *dep_v1  = "dep-v1\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, unit_v1, strlen(unit_v1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(dep, dep_v1, strlen(dep_v1), 0644U, &err), FCI_OK);

    char args_valid[2048];
    int an = snprintf(args_valid, sizeof(args_valid),
        ",\"--mode\",\"valid\",\"--dep\",\"%s\",\"--dep\",\"%s\",\"--digest\",\"k=v1\"",
        rel_src, rel_dep);
    EXPECT_TRUE(an > 0 && (size_t)an < sizeof(args_valid));
    char cfg_json[4096];
    int cn = test_hook_config_build(cfg_json, sizeof(cfg_json), args_valid,
                                    ",\"timeout_ms\":3000,\"languages\":[\"foo\"]");
    EXPECT_TRUE(cn > 0 && (size_t)cn < sizeof(cfg_json));
    EXPECT_EQ_U64(fci_write_file_atomic(cfg, cfg_json, (size_t)cn, 0644U, &err), FCI_OK);

    test_env_slot_t saved[3];
    saved[0].name = "FASTCI_HOOKS_FILE";
    saved[1].name = "FASTCI_DEP_HOOK";
    saved[2].name = "FASTCI_CC_DISABLE";
    test_env_save_all(saved, 3U);
    test_env_set_var("FASTCI_HOOKS_FILE", rel_cfg);
    test_env_set_var("FASTCI_DEP_HOOK", NULL);
    test_env_set_var("FASTCI_CC_DISABLE", NULL);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = rel_cache;
    const char *argv[5] = {FASTCI_FAKE_CC, "-c", rel_src, "-o", rel_obj};
    fci_ccache_stats_t st;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cacheable && !st.cache_hit && st.exit_code == 0);
    EXPECT_TRUE(strcmp(st.tool_kind, "hook") == 0);
    EXPECT_TRUE(fci_file_exists(obj));
    uint8_t *data = NULL;
    size_t   len  = 0U;
    EXPECT_EQ_U64(fci_read_file(obj, 1024U, &data, &len, &err), FCI_OK);
    EXPECT_TRUE(data != NULL && strstr((const char *)data, "FAKEOBJ") != NULL);
    EXPECT_TRUE(data != NULL && strstr((const char *)data, unit_v1) != NULL);
    free(data);
    data = NULL;

    /* Warm cache hit restores output. */
    (void)fci_remove_file(obj);
    memset(&st, 0, sizeof(st));
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cacheable && st.cache_hit && fci_file_exists(obj));

    /* Side outputs requested by the wrapped tool (depfiles here) are cached
     * and restored together with the primary output. */
    {
        char rel_depf[FCI_MAX_PATH], depf[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(rel_depf, sizeof(rel_depf), root, "unit.d"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(depf, sizeof(depf), cwd, rel_depf), FCI_OK);
        const char *argv_dep[8] = {FASTCI_FAKE_CC, "-c", rel_src, "-o", rel_obj,
                                   "-MMD", "-MF", rel_depf};
        memset(&st, 0, sizeof(st));
        EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_dep, 8U, &st, &err), FCI_OK);
        EXPECT_TRUE(st.cacheable && !st.cache_hit && st.exit_code == 0);
        EXPECT_TRUE(strcmp(st.tool_kind, "hook") == 0);
        EXPECT_TRUE(fci_file_exists(obj));
        EXPECT_TRUE(fci_file_exists(depf));
        uint8_t *dep_before = NULL;
        size_t   dep_before_len = 0U;
        EXPECT_EQ_U64(fci_read_file(depf, 4096U, &dep_before, &dep_before_len, &err),
                      FCI_OK);
        EXPECT_TRUE(dep_before != NULL && dep_before_len > 0U);
        (void)fci_remove_file(obj);
        (void)fci_remove_file(depf);
        memset(&st, 0, sizeof(st));
        EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_dep, 8U, &st, &err), FCI_OK);
        EXPECT_TRUE(st.cacheable && st.cache_hit);
        EXPECT_TRUE(fci_file_exists(obj));
        EXPECT_TRUE(fci_file_exists(depf));
        uint8_t *dep_after = NULL;
        size_t   dep_after_len = 0U;
        EXPECT_EQ_U64(fci_read_file(depf, 4096U, &dep_after, &dep_after_len, &err),
                      FCI_OK);
        EXPECT_EQ_U64(dep_after_len, dep_before_len);
        EXPECT_TRUE(dep_before != NULL && dep_after != NULL &&
                    memcmp(dep_before, dep_after, dep_before_len) == 0);
        free(dep_before);
        free(dep_after);
        /* Restore the plain invocation for the remaining cache checks. */
        memset(&st, 0, sizeof(st));
        EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
        EXPECT_TRUE(st.cacheable && st.cache_hit && fci_file_exists(obj));
    }

    /* Hook-reported dependency change invalidates. */
    const char *dep_v2 = "dep-v2-changed\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep, dep_v2, strlen(dep_v2), 0644U, &err), FCI_OK);
    memset(&st, 0, sizeof(st));
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cacheable && !st.cache_hit);
    memset(&st, 0, sizeof(st));
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cacheable && st.cache_hit);

    /* Source change invalidates even if hook omitted it (we hash source always). */
    const char *unit_v2 = "unit-v2-changed\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, unit_v2, strlen(unit_v2), 0644U, &err), FCI_OK);
    memset(&st, 0, sizeof(st));
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cacheable && !st.cache_hit);

    /* Hook command/digest config edit invalidates. */
    char args_v2[2048];
    int an2 = snprintf(args_v2, sizeof(args_v2),
        ",\"--mode\",\"valid\",\"--dep\",\"%s\",\"--dep\",\"%s\",\"--digest\",\"k=v2\"",
        rel_src, rel_dep);
    EXPECT_TRUE(an2 > 0 && (size_t)an2 < sizeof(args_v2));
    cn = test_hook_config_build(cfg_json, sizeof(cfg_json), args_v2,
                                ",\"timeout_ms\":3000,\"languages\":[\"foo\"]");
    EXPECT_TRUE(cn > 0 && (size_t)cn < sizeof(cfg_json));
    EXPECT_EQ_U64(fci_write_file_atomic(cfg, cfg_json, (size_t)cn, 0644U, &err), FCI_OK);
    memset(&st, 0, sizeof(st));
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cacheable && !st.cache_hit);

    /* Fail-closed verdicts/errors: compiler still runs, never cache-hit. */
    struct {
        const char *args;
        const char *fields;
        const char *expect;
    } fail_cases[] = {
        {",\"--mode\",\"fail\"", ",\"languages\":[\"foo\"]", "dep hook"},
        {",\"--mode\",\"valid\",\"--dep\",\"%s\",\"--cacheable\",\"0\",\"--reason\",\"verdict reason\"",
         ",\"languages\":[\"foo\"]", "dep hook"},
        {",\"--mode\",\"hang\"", ",\"timeout_ms\":150,\"languages\":[\"foo\"]", "timed out"}
    };
    for (size_t ci = 0U; ci < sizeof(fail_cases) / sizeof(fail_cases[0]); ++ci) {
        char fargs[2048];
        if (strstr(fail_cases[ci].args, "%s") != NULL) {
            int n = snprintf(fargs, sizeof(fargs), fail_cases[ci].args, rel_dep);
            EXPECT_TRUE(n > 0 && (size_t)n < sizeof(fargs));
        } else {
            (void)snprintf(fargs, sizeof(fargs), "%s", fail_cases[ci].args);
        }
        cn = test_hook_config_build(cfg_json, sizeof(cfg_json), fargs,
                                    fail_cases[ci].fields);
        EXPECT_TRUE(cn > 0 && (size_t)cn < sizeof(cfg_json));
        EXPECT_EQ_U64(fci_write_file_atomic(cfg, cfg_json, (size_t)cn, 0644U, &err), FCI_OK);
        for (int pass = 0; pass < 2; ++pass) {
            memset(&st, 0, sizeof(st));
            fci_err_clear(&err);
            EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
            EXPECT_TRUE(st.exit_code == 0);
            EXPECT_TRUE(!st.cacheable && !st.cache_hit);
            EXPECT_TRUE(strstr(st.reason, fail_cases[ci].expect) != NULL);
            EXPECT_TRUE(fci_file_exists(obj));
        }
    }

    /* Missing dependency path + missing hook name/config fail closed. */
    {
        char ghost_args[2048];
        int gn = snprintf(ghost_args, sizeof(ghost_args),
            ",\"--mode\",\"valid\",\"--dep\",\"%s\",\"--dep\",\"%s/ghost.foo\"",
            rel_src, root);
        EXPECT_TRUE(gn > 0 && (size_t)gn < sizeof(ghost_args));
        cn = test_hook_config_build(cfg_json, sizeof(cfg_json), ghost_args,
                                    ",\"languages\":[\"foo\"]");
        EXPECT_TRUE(cn > 0 && (size_t)cn < sizeof(cfg_json));
        EXPECT_EQ_U64(fci_write_file_atomic(cfg, cfg_json, (size_t)cn, 0644U, &err), FCI_OK);
        memset(&st, 0, sizeof(st));
        EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
        EXPECT_TRUE(!st.cacheable && !st.cache_hit);
        EXPECT_TRUE(strstr(st.reason, "dep hook") != NULL);
    }
    test_env_set_var("FASTCI_DEP_HOOK", "missing-hook-name");
    memset(&st, 0, sizeof(st));
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
    EXPECT_TRUE(!st.cacheable && !st.cache_hit);
    EXPECT_TRUE(strstr(st.reason, "dep hook") != NULL);
    test_env_set_var("FASTCI_DEP_HOOK", NULL);

    /* Missing config file fails closed while leaving compiler execution intact. */
    test_env_set_var("FASTCI_HOOKS_FILE", "no_such_hooks_config_file.json");
    memset(&st, 0, sizeof(st));
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.exit_code == 0);
    EXPECT_TRUE(!st.cacheable && !st.cache_hit);
    EXPECT_TRUE(strstr(st.reason, "dep hook") != NULL);

    /* Unconfigured -> preserve existing behavior (unknown source is not cached). */
    test_env_set_var("FASTCI_HOOKS_FILE", NULL);
    test_env_set_var("FASTCI_DEP_HOOK", NULL);
    memset(&st, 0, sizeof(st));
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.exit_code == 0);
    EXPECT_TRUE(!st.cacheable && !st.cache_hit);
    EXPECT_TRUE(strstr(st.reason, "no recognised source file") != NULL);

    test_env_restore_all(saved, 3U);
    (void)fci_remove_tree(root, NULL);
#endif
}
