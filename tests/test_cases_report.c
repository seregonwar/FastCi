/* FastCi - Test module: report. */
#include "test_support.h"

/* stats.log is append-only and bounded by FCI_STATS_MAX_BYTES; the summary
 * reads at most that many bytes. Once the file grows past the cap, appends keep
 * growing it and the newest lines are never read. A rollover must reset it
 * before appending. FASTCI_STATS_MAX_BYTES makes the cap testable. */
void test_stats_log_rollover(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], scpath[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_stl_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(scpath, sizeof(scpath), cache, "stats.log"), FCI_OK);
#if defined(FCI_OS_WINDOWS)
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
#else
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
#endif
    EXPECT_EQ_U64(fci_mkdir_p(cache, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int main(void) { return 0; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    uint8_t *old = (uint8_t *)malloc(4096U);
    EXPECT_TRUE(old != NULL);
    if (old == NULL) return;
    memset(old, 'x', 4096U);
    EXPECT_EQ_U64(fci_write_file_atomic(scpath, old, 4096U, 0644U, &err), FCI_OK);
    free(old);

    fci_env_kv_t env[2] = {{"FASTCI_CACHE_DIR", cache},
                           {"FASTCI_STATS_MAX_BYTES", "1024"}};
#if defined(_MSC_VER)
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    const char *argv[10] = {FASTCI_TEST_BIN, "wrap", "--cache-dir", cache, "--",
                            FASTCI_TEST_CC, "/nologo", "/c", src, fo};
    size_t argc = 10U;
#else
    const char *argv[10] = {FASTCI_TEST_BIN, "wrap", "--cache-dir", cache, "--",
                            FASTCI_TEST_CC, "-c", src, "-o", obj};
    size_t argc = 10U;
#endif
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = argc;
    spec.env              = env;
    spec.env_count        = 2U;
    spec.timeout_ms       = 120000U;
    spec.max_output_bytes = 1024U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ran = fci_proc_run(&spec, &res, &err) == FCI_OK && !res.timed_out && res.exit_code == 0;
    if (!ran) {
        cc_stress_dump_failure("stats rollover compile", &res);
    }
    fci_proc_result_free(&res);
    EXPECT_TRUE(ran);

    fci_stat_t sst;
    EXPECT_EQ_U64(fci_stat(scpath, &sst), FCI_OK);
    EXPECT_TRUE(sst.exists);
    EXPECT_TRUE(sst.size > 0U);
    EXPECT_TRUE(sst.size < 1024ULL);

    fci_ccache_summary_t sum;
    memset(&sum, 0, sizeof(sum));
    EXPECT_EQ_U64(fci_ccache_summary(cache, &sum, &err), FCI_OK);
    EXPECT_TRUE(sum.calls >= 1U);

    (void)fci_remove_tree(root, NULL);
}
/* #120 bug #15: CLI JSON control-char escaping and cache gc --max-mb overflow clamp */
void test_cli_json_escape_and_gc_max_mb_overflow(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], ws[FCI_MAX_PATH], outf[FCI_MAX_PATH];
    char slog[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_cli120_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(outf, sizeof(outf), ws, "x.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(slog, sizeof(slog), cdir, "stats.log"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(ws, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(outf, "keep-me-alive", 13U, 0644U, &err), FCI_OK);
    fci_digest_t key;
    fci_blake3("cli120_keep", 11U, &key);
    const char *outs[1] = {"x.bin"};
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "j", ws, outs, 1U, 0, 1ULL, "", 0U, "", 0U, NULL, &err), FCI_OK);

    /* 2^44 MiB overflows uint64_t * 1 MiB to 0 if unchecked; clamping must evict nothing */
    const char *gc_argv[7] = {
        FASTCI_TEST_BIN, "cache", "gc", "--cache-dir", cdir, "--max-mb", "17592186044416"
    };
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv = gc_argv;
    spec.argc = 7U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    fci_proc_result_free(&res);

    fci_cas_stats_t after_gc;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &after_gc, &err), FCI_OK);
    EXPECT_EQ_U64(after_gc.entry_count, 1U);

    /* Control characters in stats.log reason must be JSON-escaped in --json output */
    const char *raw_log = "v1\tdirect\t0\t10\t20\tbad\x01\r\"reason\n";
    EXPECT_EQ_U64(fci_write_file_atomic(slog, raw_log, strlen(raw_log), 0644U, &err), FCI_OK);

    const char *st_argv[6] = {
        FASTCI_TEST_BIN, "cache", "stats", "--cache-dir", cdir, "--json"
    };
    memset(&spec, 0, sizeof(spec));
    spec.argv = st_argv;
    spec.argc = 6U;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    EXPECT_TRUE(res.stdout_buf != NULL && res.stdout_len > 0U);
    EXPECT_TRUE(strstr(res.stdout_buf, "\\u0001\\r\\\"reason") != NULL);
    for (size_t k = 0U; k < res.stdout_len; ++k) {
        unsigned char c = (unsigned char)res.stdout_buf[k];
        if (c == '\n' || c == '\r') {
            continue; /* line ending from printf("\n") on POSIX/Windows */
        }
        EXPECT_TRUE(c >= 0x20U);
    }
    fci_proc_result_free(&res);

    (void)fci_remove_tree(root, NULL);
}
/* ---- 128. Audit regressions: DAG overlapping outputs, Rust dep_scan, remote CAS prune ---- */
void test_audit_regressions_128_core(void) {
    fci_err_t err;
    fci_err_clear(&err);
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_audit128_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);

    /* #8: Overlapping outputs between concurrent jobs rejected; ordered jobs allowed. */
    const char *m_overlap =
        "{\"jobs\":["
        "{\"id\":\"a\",\"cmd\":[\"echo\",\"1\"],\"outputs\":[\"build/out.o\"]},"
        "{\"id\":\"b\",\"cmd\":[\"echo\",\"2\"],\"outputs\":[\"build/out.o\"]}"
        "]}";
    fci_pipeline_t man;
    memset(&man, 0, sizeof(man));
    EXPECT_TRUE(fci_manifest_parse_mem(m_overlap, strlen(m_overlap), root, &man, &err) != FCI_OK);
    fci_pipeline_destroy(&man);

    const char *m_prefix =
        "{\"jobs\":["
        "{\"id\":\"a\",\"cmd\":[\"echo\",\"1\"],\"outputs\":[\"build\"]},"
        "{\"id\":\"b\",\"cmd\":[\"echo\",\"2\"],\"outputs\":[\"build/sub/out.o\"]}"
        "]}";
    memset(&man, 0, sizeof(man));
    EXPECT_TRUE(fci_manifest_parse_mem(m_prefix, strlen(m_prefix), root, &man, &err) != FCI_OK);
    fci_pipeline_destroy(&man);

    const char *m_ordered =
        "{\"jobs\":["
        "{\"id\":\"a\",\"cmd\":[\"echo\",\"1\"],\"outputs\":[\"build/out.o\"]},"
        "{\"id\":\"b\",\"needs\":[\"a\"],\"cmd\":[\"echo\",\"2\"],\"outputs\":[\"build/out.o\"]}"
        "]}";
    memset(&man, 0, sizeof(man));
    EXPECT_EQ_U64(fci_manifest_parse_mem(m_ordered, strlen(m_ordered), root, &man, &err), FCI_OK);
    fci_pipeline_destroy(&man);

    /* #11: Rust dep_scan handles nested block comments, #[path], and non-root foo/bar.rs. */
    char rs_root[FCI_MAX_PATH], rs_sub[FCI_MAX_PATH], rs_baz[FCI_MAX_PATH], rs_cust[FCI_MAX_PATH];
    char rs_foo[FCI_MAX_PATH], rs_bar[FCI_MAX_PATH], rs_baz_mod[FCI_MAX_PATH], rs_real[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(rs_root, sizeof(rs_root), root, "rs"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rs_sub, sizeof(rs_sub), rs_root, "foo"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rs_baz, sizeof(rs_baz), rs_sub, "baz"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rs_cust, sizeof(rs_cust), rs_root, "custom"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(rs_baz, &err), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(rs_cust, &err), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rs_foo, sizeof(rs_foo), rs_root, "foo.rs"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rs_bar, sizeof(rs_bar), rs_sub, "bar.rs"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rs_baz_mod, sizeof(rs_baz_mod), rs_baz, "mod.rs"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rs_real, sizeof(rs_real), rs_cust, "real.rs"), FCI_OK);

    const char *foo_txt =
        "/* outer /* inner mod ghost; */ mod ghost2; */\n"
        "mod bar;\n"
        "mod baz;\n"
        "#[path = \"custom/real.rs\"]\n"
        "mod aliased;\n";
    const char *stub_rs = "pub fn ok() -> i32 { 1 }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(rs_foo, foo_txt, strlen(foo_txt), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(rs_bar, stub_rs, strlen(stub_rs), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(rs_baz_mod, stub_rs, strlen(stub_rs), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(rs_real, stub_rs, strlen(stub_rs), 0644U, &err), FCI_OK);

    const char *entries[1] = { "foo.rs" };
    fci_dep_scan_result_t deps;
    memset(&deps, 0, sizeof(deps));
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, rs_root, entries, 1U, NULL, 0U, NULL,
                               true, &deps, &err), FCI_OK);
    bool saw_bar = false, saw_baz = false, saw_real = false;
    for (size_t i = 0U; i < deps.resolved_files.count; ++i) {
        if (strstr(deps.resolved_files.paths[i], "bar.rs") != NULL)  saw_bar = true;
        if (strstr(deps.resolved_files.paths[i], "mod.rs") != NULL)  saw_baz = true;
        if (strstr(deps.resolved_files.paths[i], "real.rs") != NULL) saw_real = true;
    }
    EXPECT_TRUE(saw_bar && saw_baz && saw_real);
    EXPECT_EQ_U64(deps.files_scanned, 4U);
    EXPECT_EQ_U64(deps.unresolved_system_includes, 0U);
    fci_dep_scan_result_free(&deps);

    (void)fci_remove_tree(root, NULL);
}
void test_perf_hotpath_manifest_statcache_and_simd(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_perf_%llu",
                   (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);

    /* 1. Statcache contiguous path_arena reload, single-open SAMPLE hit/tamper,
     *    and concurrent-writer merge detection. */
    char sc_path[FCI_MAX_PATH], sc_dir[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(sc_path, sizeof(sc_path), root, "statcache.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sc_dir, sizeof(sc_dir), root, "scfiles"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(sc_dir, &err), FCI_OK);

    fci_statcache_t *sc = fci_statcache_open(sc_path);
    EXPECT_TRUE(sc != NULL);
    fci_digest_t expected_digs[24];
    char sc_files[24][FCI_MAX_PATH];
    for (unsigned i = 0U; i < 24U; ++i) {
        char nm[32];
        (void)snprintf(nm, sizeof(nm), "f_%02u.bin", i);
        EXPECT_EQ_U64(fci_path_join(sc_files[i], sizeof(sc_files[i]), sc_dir, nm), FCI_OK);
        size_t flen = (i == 0U) ? 20000U : (64U + (size_t)i * 7U);
        uint8_t *buf = (uint8_t *)malloc(flen);
        EXPECT_TRUE(buf != NULL);
        for (size_t k = 0U; k < flen; ++k) {
            buf[k] = (uint8_t)((k * 31U + i * 17U) & 0xFFU);
        }
        EXPECT_EQ_U64(fci_write_file_atomic(sc_files[i], buf, flen, 0644U, &err), FCI_OK);
        fci_blake3(buf, flen, &expected_digs[i]);
        free(buf);

        fci_digest_t d;
        bool hit = false;
        EXPECT_EQ_U64(fci_statcache_hash_file_ex(sc, sc_files[i], FCI_STATCACHE_SAMPLE,
                                                 &d, NULL, &hit, &err), FCI_OK);
        EXPECT_TRUE(!hit);
        EXPECT_TRUE(memcmp(d.bytes, expected_digs[i].bytes, 32U) == 0);
    }
    EXPECT_EQ_U64(fci_statcache_flush(sc, &err), FCI_OK);
    fci_statcache_close(sc);

    /* Reopen -> loads all 24 entries into contiguous path_arena and verifies via single-open SAMPLE */
    sc = fci_statcache_open(sc_path);
    EXPECT_TRUE(sc != NULL);
    for (unsigned i = 0U; i < 24U; ++i) {
        fci_digest_t d;
        bool hit = false;
        EXPECT_EQ_U64(fci_statcache_hash_file_ex(sc, sc_files[i], FCI_STATCACHE_SAMPLE,
                                                 &d, NULL, &hit, &err), FCI_OK);
        EXPECT_TRUE(hit);
        EXPECT_TRUE(memcmp(d.bytes, expected_digs[i].bytes, 32U) == 0);
    }
    /* Standalone self-contained record verification (used by direct manifest v2) */
    {
        uint8_t                skey[FCI_BLAKE3_OUT_LEN];
        fci_statcache_record_t rec;
        fci_statcache_get_sample_key(sc, skey);
        EXPECT_TRUE(fci_statcache_get_record(sc, sc_files[0], &rec));
        EXPECT_TRUE(fci_statcache_verify_record(sc_files[0], skey, FCI_STATCACHE_SAMPLE, &rec));
        EXPECT_TRUE(fci_statcache_verify_record(sc_files[0], skey, FCI_STATCACHE_STRICT, &rec));

        fci_statcache_record_t bad_mac = rec;
        bad_mac.sample_mac[0] ^= 0xFFU;
        EXPECT_TRUE(!fci_statcache_verify_record(sc_files[0], skey, FCI_STATCACHE_SAMPLE, &bad_mac));

        fci_statcache_record_t bad_dig = rec;
        bad_dig.digest.bytes[0] ^= 0xFFU;
        EXPECT_TRUE(!fci_statcache_verify_record(sc_files[0], skey, FCI_STATCACHE_STRICT, &bad_dig));
    }
    /* Modify a large file (> 4 KiB) in the middle sample window, keeping size identical */
    {
        uint8_t *buf = NULL;
        size_t blen = 0U;
        EXPECT_EQ_U64(fci_read_file(sc_files[0], 65536U, &buf, &blen, &err), FCI_OK);
        EXPECT_EQ_U64(blen, 20000U);
        buf[blen / 2U] ^= 0x5AU;
        EXPECT_EQ_U64(fci_write_file_atomic(sc_files[0], buf, blen, 0644U, &err), FCI_OK);
        fci_digest_t new_exp;
        fci_blake3(buf, blen, &new_exp);
        free(buf);

        fci_digest_t d;
        bool hit = true;
        EXPECT_EQ_U64(fci_statcache_hash_file_ex(sc, sc_files[0], FCI_STATCACHE_SAMPLE,
                                                 &d, NULL, &hit, &err), FCI_OK);
        EXPECT_TRUE(!hit);
        EXPECT_TRUE(memcmp(d.bytes, new_exp.bytes, 32U) == 0);
    }
    EXPECT_EQ_U64(fci_statcache_flush(sc, &err), FCI_OK);
    fci_statcache_close(sc);

    /* Concurrent-writer merge: two open handles add distinct entries and flush sequentially */
    char fa[FCI_MAX_PATH], fb[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(fa, sizeof(fa), sc_dir, "conc_a.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fb, sizeof(fb), sc_dir, "conc_b.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(fa, "alpha-1", 7U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(fb, "beta-2", 6U, 0644U, &err), FCI_OK);

    fci_statcache_t *sc_a = fci_statcache_open(sc_path);
    fci_statcache_t *sc_b = fci_statcache_open(sc_path);
    EXPECT_TRUE(sc_a != NULL && sc_b != NULL);
    {
        fci_digest_t da, db;
        bool ha = false, hb = false;
        EXPECT_EQ_U64(fci_statcache_hash_file(sc_a, fa, &da, NULL, &ha, &err), FCI_OK);
        EXPECT_EQ_U64(fci_statcache_hash_file(sc_b, fb, &db, NULL, &hb, &err), FCI_OK);
        EXPECT_EQ_U64(fci_statcache_flush(sc_a, &err), FCI_OK);
        EXPECT_EQ_U64(fci_statcache_flush(sc_b, &err), FCI_OK);
    }
    fci_statcache_close(sc_a);
    fci_statcache_close(sc_b);

    sc = fci_statcache_open(sc_path);
    EXPECT_TRUE(sc != NULL);
    {
        fci_digest_t da, db;
        bool ha = false, hb = false;
        EXPECT_EQ_U64(fci_statcache_hash_file(sc, fa, &da, NULL, &ha, &err), FCI_OK);
        EXPECT_EQ_U64(fci_statcache_hash_file(sc, fb, &db, NULL, &hb, &err), FCI_OK);
        EXPECT_TRUE(ha && hb);
    }
    fci_statcache_close(sc);

    /* 2. SIMD dep_scan time-macro and asm-file-directive boundary cases */
    char simd_dir[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(simd_dir, sizeof(simd_dir), root, "simd"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(simd_dir, &err), FCI_OK);
    {
        char f_ts[FCI_MAX_PATH], f_asm[FCI_MAX_PATH], f_clean[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(f_ts, sizeof(f_ts), simd_dir, "ts.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(f_asm, sizeof(f_asm), simd_dir, "asmd.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(f_clean, sizeof(f_clean), simd_dir, "clean.c"), FCI_OK);

        const char *ts_src    = "const char *s = ___TIMESTAMP__";
        const char *asm_src   = "__asm__(\".incbin \\\"x.bin\\\"\");";
        const char *clean_src = "int _x = 1; double y = 1.5; int _D = 2; /* .incbi */";
        EXPECT_EQ_U64(fci_write_file_atomic(f_ts, ts_src, strlen(ts_src), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(f_asm, asm_src, strlen(asm_src), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(f_clean, clean_src, strlen(clean_src), 0644U, &err), FCI_OK);

        const char *e1[1] = { "ts.c" };
        const char *e2[1] = { "asmd.c" };
        const char *e3[1] = { "clean.c" };
        fci_dep_scan_result_t r1, r2, r3;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_C, simd_dir, e1, 1U, NULL, 0U, NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_C, simd_dir, e2, 1U, NULL, 0U, NULL, false, &r2, &err), FCI_OK);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_C, simd_dir, e3, 1U, NULL, 0U, NULL, false, &r3, &err), FCI_OK);
        EXPECT_TRUE(r1.has_time_macros);
        EXPECT_TRUE(r2.has_asm_file_directive);
        EXPECT_TRUE(!r3.has_time_macros && !r3.has_asm_file_directive);
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);
        fci_dep_scan_result_free(&r3);
    }

    /* 3. Direct-mode include manifest hit + invalidation on header edit and
     *    same-tick shadow header creation inside a pre-existing empty earlier subdir. */
    char mdir[FCI_MAX_PATH], cdir[FCI_MAX_PATH], inc1[FCI_MAX_PATH], inc1_sub[FCI_MAX_PATH];
    char inc2[FCI_MAX_PATH], inc2_sub[FCI_MAX_PATH], hdr2[FCI_MAX_PATH], hdr1[FCI_MAX_PATH];
    char src[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(mdir, sizeof(mdir), root, "man"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(inc1, sizeof(inc1), mdir, "inc1"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(inc1_sub, sizeof(inc1_sub), inc1, "sub"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(inc2, sizeof(inc2), mdir, "inc2"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(inc2_sub, sizeof(inc2_sub), inc2, "sub"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(inc1_sub, &err), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(inc2_sub, &err), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr1, sizeof(hdr1), inc1_sub, "v.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr2, sizeof(hdr2), inc2_sub, "v.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), mdir, "main.c"), FCI_OK);

    const char *src_txt = "#include \"sub/v.h\"\nint main(void) { return VAL; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(hdr2, "#define VAL 10\n", 15U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_txt, strlen(src_txt), 0644U, &err), FCI_OK);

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
        char i1[FCI_MAX_PATH + 4U], i2[FCI_MAX_PATH + 4U];
        EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), mdir, "main.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), mdir, "main_bin"), FCI_OK);
        (void)snprintf(i1, sizeof(i1), "-I%s", inc1);
        (void)snprintf(i2, sizeof(i2), "-I%s", inc2);
        const char *cc_argv[7]   = {cc, "-c", i1, i2, src, "-o", obj};
        const char *link_argv[4] = {cc, obj, "-o", exe};
        const char *run_argv[1]  = {exe};
        fci_ccache_stats_t s1, s2, s3, s4;

        /* Cold miss -> creates self-contained manifest v2 */
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cc_argv, 7U, &s1, &err), FCI_OK);
        EXPECT_TRUE(s1.cacheable && !s1.cache_hit && s1.exit_code == 0);
        /* Remove statcache.bin -> warm hit MUST still succeed without opening/recreating it */
        char cc_sc_path[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(cc_sc_path, sizeof(cc_sc_path), cdir, "statcache.bin"), FCI_OK);
        (void)fci_remove_file(cc_sc_path);
        (void)fci_remove_file(obj);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cc_argv, 7U, &s2, &err), FCI_OK);
        EXPECT_TRUE(s2.cache_hit && s2.exit_code == 0);
        EXPECT_TRUE(!fci_file_exists(cc_sc_path));
        /* Edit included header -> manifest invalidates, recompiles with VAL=20 */
        EXPECT_EQ_U64(fci_write_file_atomic(hdr2, "#define VAL 20\n", 15U, 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cc_argv, 7U, &s3, &err), FCI_OK);
        EXPECT_TRUE(!s3.cache_hit && s3.exit_code == 0);
        /* Same-tick shadow header in pre-existing empty earlier inc1/sub/v.h -> MUST miss & return 33 */
        EXPECT_EQ_U64(fci_write_file_atomic(hdr1, "#define VAL 33\n", 15U, 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cc_argv, 7U, &s4, &err), FCI_OK);
        EXPECT_TRUE(!s4.cache_hit && s4.exit_code == 0);
        EXPECT_TRUE(test_direct_manifest_crc_roundtrip(&copts, cdir, obj, cc_argv, 7U));
        {
            fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls)); ls.argv = link_argv; ls.argc = 4U;
            fci_proc_result_t lr; EXPECT_EQ_U64(fci_proc_run(&ls, &lr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)lr.exit_code, 0U); fci_proc_result_free(&lr);
            fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs)); rs.argv = run_argv; rs.argc = 1U;
            fci_proc_result_t rr; EXPECT_EQ_U64(fci_proc_run(&rs, &rr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)rr.exit_code, 33U); fci_proc_result_free(&rr);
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
        char i1[FCI_MAX_PATH + 4U], i2[FCI_MAX_PATH + 4U];
        char fo_arg[FCI_MAX_PATH + 8U], fe_arg[FCI_MAX_PATH + 8U];
        EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), mdir, "main.obj"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), mdir, "main.exe"), FCI_OK);
        (void)snprintf(i1, sizeof(i1), "/I%s", inc1);
        (void)snprintf(i2, sizeof(i2), "/I%s", inc2);
        (void)snprintf(fo_arg, sizeof(fo_arg), "/Fo:%s", obj);
        (void)snprintf(fe_arg, sizeof(fe_arg), "/Fe:%s", exe);
        const char *cl_argv[7]   = {"cl", "/nologo", "/c", i1, i2, src, fo_arg};
        const char *link_argv[4] = {"cl", "/nologo", obj, fe_arg};
        const char *run_argv[1]  = {exe};
        fci_ccache_stats_t s1, s2, s3, s4;

        EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 7U, &s1, &err), FCI_OK);
        EXPECT_TRUE(s1.cacheable && !s1.cache_hit && s1.exit_code == 0);
        char cc_sc_path[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(cc_sc_path, sizeof(cc_sc_path), cdir, "statcache.bin"), FCI_OK);
        (void)fci_remove_file(cc_sc_path);
        (void)fci_remove_file(obj);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 7U, &s2, &err), FCI_OK);
        EXPECT_TRUE(s2.cache_hit && s2.exit_code == 0);
        EXPECT_TRUE(!fci_file_exists(cc_sc_path));
        EXPECT_EQ_U64(fci_write_file_atomic(hdr2, "#define VAL 20\n", 15U, 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 7U, &s3, &err), FCI_OK);
        EXPECT_TRUE(!s3.cache_hit && s3.exit_code == 0);
        EXPECT_EQ_U64(fci_write_file_atomic(hdr1, "#define VAL 33\n", 15U, 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 7U, &s4, &err), FCI_OK);
        EXPECT_TRUE(!s4.cache_hit && s4.exit_code == 0);
        EXPECT_TRUE(test_direct_manifest_crc_roundtrip(&copts, cdir, obj, cl_argv, 7U));
        {
            fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls)); ls.argv = link_argv; ls.argc = 4U;
            fci_proc_result_t lr; EXPECT_EQ_U64(fci_proc_run(&ls, &lr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)lr.exit_code, 0U); fci_proc_result_free(&lr);
            fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs)); rs.argv = run_argv; rs.argc = 1U;
            fci_proc_result_t rr; EXPECT_EQ_U64(fci_proc_run(&rs, &rr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)rr.exit_code, 33U); fci_proc_result_free(&rr);
        }
    }
#endif

    /* 4. Zero-extra-stat fci_restore_file_meta() and opt-in FASTCI_HARDLINK=1 */
    {
        char rdir[FCI_MAX_PATH], rsrc[FCI_MAX_PATH], rdst1[FCI_MAX_PATH], rdst2[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(rdir, sizeof(rdir), root, "restore"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(rdir, &err), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(rsrc, sizeof(rsrc), rdir, "blob.bin"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(rdst1, sizeof(rdst1), rdir, "out1.bin"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(rdst2, sizeof(rdst2), rdir, "out2.bin"), FCI_OK);
        const char *payload = "fastci-restore-meta-payload-0123456789";
        EXPECT_EQ_U64(fci_write_file_atomic(rsrc, payload, strlen(payload), 0644U, &err), FCI_OK);

        int64_t mtime_ns = 0;
        EXPECT_EQ_U64(fci_restore_file_meta(rsrc, rdst1, &mtime_ns, &err), FCI_OK);
#if !defined(FCI_OS_WINDOWS)
        EXPECT_TRUE(mtime_ns > 0);
#else
        EXPECT_EQ_U64((uint64_t)mtime_ns, 0U);
#endif
        uint8_t *rbuf = NULL;
        size_t   rlen = 0U;
        EXPECT_EQ_U64(fci_read_file(rdst1, 1024U, &rbuf, &rlen, &err), FCI_OK);
        EXPECT_EQ_U64(rlen, strlen(payload));
        EXPECT_TRUE(memcmp(rbuf, payload, rlen) == 0);
        free(rbuf);

#if defined(FCI_OS_WINDOWS)
        (void)_putenv_s("FASTCI_HARDLINK", "1");
#else
        (void)setenv("FASTCI_HARDLINK", "1", 1);
#endif
        EXPECT_EQ_U64(fci_restore_file_meta(rsrc, rdst2, NULL, &err), FCI_OK);
        /* Repeated restore onto same hardlinked destination must succeed without leaking temp files */
        EXPECT_EQ_U64(fci_restore_file_meta(rsrc, rdst2, NULL, &err), FCI_OK);
#if defined(FCI_OS_WINDOWS)
        (void)_putenv_s("FASTCI_HARDLINK", "");
#else
        (void)unsetenv("FASTCI_HARDLINK");
#endif
        rbuf = NULL;
        rlen = 0U;
        EXPECT_EQ_U64(fci_read_file(rdst2, 1024U, &rbuf, &rlen, &err), FCI_OK);
        EXPECT_EQ_U64(rlen, strlen(payload));
        EXPECT_TRUE(memcmp(rbuf, payload, rlen) == 0);
        free(rbuf);

        fci_str_list_t rfiles;
        memset(&rfiles, 0, sizeof(rfiles));
        EXPECT_EQ_U64(fci_walk_files(rdir, false, &rfiles, &err), FCI_OK);
        EXPECT_EQ_U64(rfiles.count, 3U);
        fci_str_list_free(&rfiles);
    }

    (void)fci_remove_tree(root, NULL);
}
void test_arch_security_hardening_all_five(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_archsec_%llu",
                   (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);

    /* 1a. Official BLAKE3 KEYED_HASH: streaming == one-shot, differs from unkeyed & key-sensitive */
    {
        uint8_t key1[32], key2[32], msg[3072];
        for (size_t i = 0U; i < 32U; ++i) {
            key1[i] = (uint8_t)(0xA0U + i);
            key2[i] = key1[i];
        }
        key2[15] ^= 0x01U;
        for (size_t i = 0U; i < sizeof(msg); ++i) {
            msg[i] = (uint8_t)((i * 73U + 19U) & 0xFFU);
        }

        fci_digest_t k_one_small, k_str_small, unkeyed_small, k2_small;
        fci_blake3_keyed(key1, msg, 123U, &k_one_small);
        fci_blake3(msg, 123U, &unkeyed_small);
        fci_blake3_keyed(key2, msg, 123U, &k2_small);
        fci_blake3_t hs;
        fci_blake3_init_keyed(&hs, key1);
        fci_blake3_update(&hs, msg, 50U);
        fci_blake3_update(&hs, msg + 50U, 73U);
        fci_blake3_final(&hs, &k_str_small);
        EXPECT_TRUE(fci_digest_eq(&k_one_small, &k_str_small));
        EXPECT_TRUE(!fci_digest_eq(&k_one_small, &unkeyed_small));
        EXPECT_TRUE(!fci_digest_eq(&k_one_small, &k2_small));

        /* Multi-chunk (3072 bytes > 1024) streaming == one-shot */
        fci_digest_t k_one_big, k_str_big, unkeyed_big;
        fci_blake3_keyed(key1, msg, sizeof(msg), &k_one_big);
        fci_blake3(msg, sizeof(msg), &unkeyed_big);
        fci_blake3_init_keyed(&hs, key1);
        fci_blake3_update(&hs, msg, 777U);
        fci_blake3_update(&hs, msg + 777U, 1500U);
        fci_blake3_update(&hs, msg + 2277U, sizeof(msg) - 2277U);
        fci_blake3_final(&hs, &k_str_big);
        EXPECT_TRUE(fci_digest_eq(&k_one_big, &k_str_big));
        EXPECT_TRUE(!fci_digest_eq(&k_one_big, &unkeyed_big));

        /* OS CSPRNG entropy helper */
        uint8_t r1[32], r2[32];
        fci_random_bytes(r1, sizeof(r1));
        fci_random_bytes(r2, sizeof(r2));
        EXPECT_TRUE(memcmp(r1, r2, sizeof(r1)) != 0);
    }

    /* 1b. Statcache v5 keyed BLAKE3 sample MAC: <= 4 KiB full coverage + > 4 KiB 4-way SIMD persistence */
    {
        char sc_path[FCI_MAX_PATH], f3k[FCI_MAX_PATH], f24k[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(sc_path, sizeof(sc_path), root, "sc_v5.bin"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(f3k,     sizeof(f3k),     root, "file_3k.bin"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(f24k,    sizeof(f24k),    root, "file_24k.bin"), FCI_OK);

        const size_t n3  = 3584U;
        const size_t n24 = 24U * 1024U;
        uint8_t *b3  = (uint8_t *)malloc(n3);
        uint8_t *b24 = (uint8_t *)malloc(n24);
        EXPECT_TRUE(b3 != NULL && b24 != NULL);
        for (size_t i = 0U; i < n3; ++i)  b3[i]  = (uint8_t)((i * 13U + 5U) & 0xFFU);
        for (size_t i = 0U; i < n24; ++i) b24[i] = (uint8_t)((i * 29U + 11U) & 0xFFU);
        EXPECT_EQ_U64(fci_write_file_atomic(f3k, b3, n3, 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(f24k, b24, n24, 0644U, &err), FCI_OK);
        fci_stat_t st3_orig, st24_orig;
        EXPECT_EQ_U64(fci_stat(f3k,  &st3_orig),  FCI_OK);
        EXPECT_EQ_U64(fci_stat(f24k, &st24_orig), FCI_OK);
        fci_digest_t exp3, exp24;
        fci_blake3(b3, n3, &exp3);
        fci_blake3(b24, n24, &exp24);

        fci_statcache_t *sc = fci_statcache_open(sc_path);
        EXPECT_TRUE(sc != NULL);
        fci_digest_t d3, d24;
        bool h3 = true, h24 = true;
        EXPECT_EQ_U64(fci_statcache_hash_file_ex(sc, f3k,  FCI_STATCACHE_SAMPLE, &d3,  NULL, &h3,  &err), FCI_OK);
        EXPECT_EQ_U64(fci_statcache_hash_file_ex(sc, f24k, FCI_STATCACHE_SAMPLE, &d24, NULL, &h24, &err), FCI_OK);
        EXPECT_TRUE(!h3 && !h24);
        EXPECT_TRUE(fci_digest_eq(&d3, &exp3) && fci_digest_eq(&d24, &exp24));
        EXPECT_EQ_U64(fci_statcache_flush(sc, &err), FCI_OK);
        fci_statcache_close(sc);

        /* Reopen v5 cache: persisted secret key reproduces exact sample_mac hits */
        sc = fci_statcache_open(sc_path);
        EXPECT_TRUE(sc != NULL);
        h3 = false; h24 = false;
        EXPECT_EQ_U64(fci_statcache_hash_file_ex(sc, f3k,  FCI_STATCACHE_SAMPLE, &d3,  NULL, &h3,  &err), FCI_OK);
        EXPECT_EQ_U64(fci_statcache_hash_file_ex(sc, f24k, FCI_STATCACHE_SAMPLE, &d24, NULL, &h24, &err), FCI_OK);
        EXPECT_TRUE(h3 && h24);

        /* In-place 1-byte mutation preserving exact size+mtime in <= 4 KiB file -> caught */
        b3[1500] ^= 0xFFU;
        EXPECT_TRUE(test_overwrite_preserve_mtime(f3k, 1500U, b3[1500], st3_orig.mtime_ns));
        fci_digest_t exp3_new;
        fci_blake3(b3, n3, &exp3_new);
        h3 = true;
        EXPECT_EQ_U64(fci_statcache_hash_file_ex(sc, f3k, FCI_STATCACHE_SAMPLE, &d3, NULL, &h3, &err), FCI_OK);
        EXPECT_TRUE(!h3);
        EXPECT_TRUE(fci_digest_eq(&d3, &exp3_new));

        /* In-place 1-byte mutation preserving exact size+mtime in tail of 24 KiB file -> caught */
        b24[n24 - 100U] ^= 0xA5U;
        EXPECT_TRUE(test_overwrite_preserve_mtime(f24k, n24 - 100U, b24[n24 - 100U], st24_orig.mtime_ns));
        fci_digest_t exp24_new;
        fci_blake3(b24, n24, &exp24_new);
        h24 = true;
        EXPECT_EQ_U64(fci_statcache_hash_file_ex(sc, f24k, FCI_STATCACHE_SAMPLE, &d24, NULL, &h24, &err), FCI_OK);
        EXPECT_TRUE(!h24);
        EXPECT_TRUE(fci_digest_eq(&d24, &exp24_new));

        fci_statcache_close(sc);
        free(b3);
        free(b24);
    }

    /* 2. Local trust model: non-blocking regular-file-only fci_read_file_meta rejects FIFO */
#if !defined(FCI_OS_WINDOWS)
    {
        char fifo_path[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(fifo_path, sizeof(fifo_path), root, "trap.fifo"), FCI_OK);
        if (mkfifo(fifo_path, 0600) == 0) {
            uint8_t   *fdata = NULL;
            size_t     flen  = 0U;
            fci_stat_t fmeta;
            fci_err_clear(&err);
            fci_status_t st = fci_read_file_meta(fifo_path, 4096U, &fdata, &flen, &fmeta, &err);
            EXPECT_TRUE(st != FCI_OK);
            EXPECT_TRUE(fdata == NULL);
            (void)unlink(fifo_path);
        }
    }
#endif

    /* 3. Cache key soundness + FASTCI_RSP_WORKSPACE_ONLY in ccache */
    {
        char cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH], rsp[FCI_MAX_PATH];
        char cwd[FCI_MAX_PATH], abs_rsp[FCI_MAX_PATH], at_rsp[FCI_MAX_PATH + 2U];
        EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cc_hard"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(src,  sizeof(src),  root, "unit.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(rsp,  sizeof(rsp),  root, "flags.rsp"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(abs_rsp, sizeof(abs_rsp), cwd, rsp), FCI_OK);
        (void)snprintf(at_rsp, sizeof(at_rsp), "@%s", abs_rsp);
        const char *utxt = "int fci_archsec_unit(void) { return 7; }\n";
        EXPECT_EQ_U64(fci_write_file_atomic(src, utxt, strlen(utxt), 0644U, &err), FCI_OK);

        fci_ccache_opts_t copts;
        memset(&copts, 0, sizeof(copts));
        copts.cache_dir = cdir;

        test_env_slot_t env_slots[4];
        env_slots[0].name = "SOURCE_DATE_EPOCH";
        env_slots[1].name = "FASTCI_RSP_WORKSPACE_ONLY";
        env_slots[2].name = "DYLD_INSERT_LIBRARIES";
        env_slots[3].name = "LD_PRELOAD";
        test_env_save_all(env_slots, 4U);
        test_env_set_var("SOURCE_DATE_EPOCH", NULL);
        test_env_set_var("FASTCI_RSP_WORKSPACE_ONLY", NULL);
        test_env_set_var("DYLD_INSERT_LIBRARIES", NULL);
        test_env_set_var("LD_PRELOAD", NULL);

#if !defined(FCI_OS_WINDOWS)
        const char *cc = fci_getenv("CC");
        if (cc == NULL || cc[0] == '\0') cc = "cc";
        const char *probe[2] = {cc, "--version"};
        fci_proc_spec_t pspec;
        memset(&pspec, 0, sizeof(pspec));
        pspec.argv = probe; pspec.argc = 2U;
        fci_proc_result_t pres;
        bool has_cc = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
        fci_proc_result_free(&pres);
        if (has_cc) {
            EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
            EXPECT_EQ_U64(fci_write_file_atomic(rsp, "-O1\n", 4U, 0644U, &err), FCI_OK);
            const char *argv_base[5] = {cc, "-c", src, "-o", obj};
            fci_ccache_stats_t s1, s2, s3;

            /* 3a. SOURCE_DATE_EPOCH changes cache key */
            test_env_set_var("SOURCE_DATE_EPOCH", "1700000000");
            EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_base, 5U, &s1, &err), FCI_OK);
            EXPECT_TRUE(s1.cacheable && !s1.cache_hit && s1.exit_code == 0);

            test_env_set_var("SOURCE_DATE_EPOCH", "1700000001");
            EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_base, 5U, &s2, &err), FCI_OK);
            EXPECT_TRUE(s2.cacheable && !s2.cache_hit && s2.exit_code == 0);

            test_env_set_var("SOURCE_DATE_EPOCH", "1700000000");
            (void)fci_remove_file(obj);
            EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_base, 5U, &s3, &err), FCI_OK);
            EXPECT_TRUE(s3.cache_hit && s3.exit_code == 0);
            test_env_set_var("SOURCE_DATE_EPOCH", NULL);

            /* 3b. Dynamic linker preload env forces uncacheable pass-through.
             * Use the non-native preload var so the host loader ignores it while
             * FastCi's cross-platform preload guard triggers cleanly. */
#  if defined(__APPLE__)
            const char *safe_preload_var = "LD_PRELOAD";
#  else
            const char *safe_preload_var = "DYLD_INSERT_LIBRARIES";
#  endif
            test_env_set_var(safe_preload_var, "/nonexistent/preload.so");
            fci_ccache_stats_t sp;
            EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_base, 5U, &sp, &err), FCI_OK);
            EXPECT_TRUE(!sp.cacheable && !sp.cache_hit && sp.exit_code == 0);
            test_env_set_var(safe_preload_var, NULL);

            /* 3c. FASTCI_RSP_WORKSPACE_ONLY=1 blocks absolute @file.rsp expansion */
            const char *argv_rsp[6] = {cc, "-c", at_rsp, src, "-o", obj};
            test_env_set_var("FASTCI_RSP_WORKSPACE_ONLY", "1");
            fci_ccache_stats_t sr1, sr2;
            EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_rsp, 6U, &sr1, &err), FCI_OK);
            EXPECT_TRUE(!sr1.cacheable && !sr1.cache_hit && sr1.exit_code == 0);

            test_env_set_var("FASTCI_RSP_WORKSPACE_ONLY", NULL);
            EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_rsp, 6U, &sr2, &err), FCI_OK);
            EXPECT_TRUE(sr2.cacheable && sr2.exit_code == 0);
        }
#else
        const char *probe[1] = {"cl"};
        fci_proc_spec_t pspec;
        memset(&pspec, 0, sizeof(pspec));
        pspec.argv = probe; pspec.argc = 1U;
        fci_proc_result_t pres;
        bool has_cl = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK &&
                       (pres.stdout_len > 0U || pres.stderr_len > 0U));
        fci_proc_result_free(&pres);
        if (has_cl) {
            char fo_arg[FCI_MAX_PATH + 8U];
            EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
            (void)snprintf(fo_arg, sizeof(fo_arg), "/Fo:%s", obj);
            EXPECT_EQ_U64(fci_write_file_atomic(rsp, "/O1\n", 4U, 0644U, &err), FCI_OK);
            const char *argv_base[5] = {"cl", "/nologo", "/c", src, fo_arg};
            fci_ccache_stats_t s1, s2, s3;

            test_env_set_var("SOURCE_DATE_EPOCH", "1700000000");
            EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_base, 5U, &s1, &err), FCI_OK);
            EXPECT_TRUE(s1.cacheable && !s1.cache_hit && s1.exit_code == 0);

            test_env_set_var("SOURCE_DATE_EPOCH", "1700000001");
            EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_base, 5U, &s2, &err), FCI_OK);
            EXPECT_TRUE(s2.cacheable && !s2.cache_hit && s2.exit_code == 0);

            test_env_set_var("SOURCE_DATE_EPOCH", "1700000000");
            (void)fci_remove_file(obj);
            EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_base, 5U, &s3, &err), FCI_OK);
            EXPECT_TRUE(s3.cache_hit && s3.exit_code == 0);
            test_env_set_var("SOURCE_DATE_EPOCH", NULL);

            test_env_set_var("LD_PRELOAD", "/nonexistent/preload.so");
            fci_ccache_stats_t sp;
            EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_base, 5U, &sp, &err), FCI_OK);
            EXPECT_TRUE(!sp.cacheable && !sp.cache_hit && sp.exit_code == 0);
            test_env_set_var("LD_PRELOAD", NULL);

            const char *argv_rsp[6] = {"cl", "/nologo", "/c", at_rsp, src, fo_arg};
            test_env_set_var("FASTCI_RSP_WORKSPACE_ONLY", "1");
            fci_ccache_stats_t sr1, sr2;
            EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_rsp, 6U, &sr1, &err), FCI_OK);
            EXPECT_TRUE(!sr1.cacheable && !sr1.cache_hit && sr1.exit_code == 0);

            test_env_set_var("FASTCI_RSP_WORKSPACE_ONLY", NULL);
            EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_rsp, 6U, &sr2, &err), FCI_OK);
            EXPECT_TRUE(sr2.cacheable && sr2.exit_code == 0);
        }
#endif
        test_env_restore_all(env_slots, 4U);
    }

    /* 5a. Remote CAS file:// backend keyed-BLAKE3 action manifest MAC */
    {
        char fdir[FCI_MAX_PATH], cas1_d[FCI_MAX_PATH], cas2_d[FCI_MAX_PATH];
        char ws1[FCI_MAX_PATH], ws2[FCI_MAX_PATH], out1[FCI_MAX_PATH], out2[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(fdir,   sizeof(fdir),   root, "file_rem"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(cas1_d, sizeof(cas1_d), root, "fcas1"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(cas2_d, sizeof(cas2_d), root, "fcas2"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(ws1,    sizeof(ws1),    root, "fws1"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(ws2,    sizeof(ws2),    root, "fws2"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(fdir, &err), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(ws1,  &err), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(ws2,  &err), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(out1, sizeof(out1), ws1, "art.txt"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(out2, sizeof(out2), ws2, "art.txt"), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(out1, "signed-artifact\n", 16U, 0644U, &err), FCI_OK);

        fci_cas_t c1, c2;
        EXPECT_EQ_U64(fci_cas_open(&c1, cas1_d, 1U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_cas_open(&c2, cas2_d, 1U, &err), FCI_OK);
        fci_digest_t akey;
        fci_blake3("file-signed-action-key", 22U, &akey);
        const char *outs[1] = {"art.txt"};
        EXPECT_EQ_U64(fci_cas_put(&c1, &akey, "signed_job", ws1, outs, 1U, 0, 1ULL,
                                  "", 0U, "", 0U, NULL, &err), FCI_OK);

        char furl[FCI_MAX_PATH + 16U];
        (void)snprintf(furl, sizeof(furl), "file://%s", fdir);

        fci_remote_cas_opts_t ro_good, ro_bad;
        memset(&ro_good, 0, sizeof(ro_good));
        memset(&ro_bad,  0, sizeof(ro_bad));
        ro_good.url         = furl;
        ro_good.signing_key = "file-mac-secret-k1";
        ro_bad.url          = furl;
        ro_bad.signing_key  = "wrong-mac-secret-k2";

        fci_remote_cas_t *rc_good = fci_remote_cas_open(&ro_good, &err);
        fci_remote_cas_t *rc_bad  = fci_remote_cas_open(&ro_bad,  &err);
        EXPECT_TRUE(rc_good != NULL && rc_bad != NULL);

        fci_remote_cas_push_action(rc_good, &c1, &akey);

        /* Wrong key MUST reject MAC */
        bool hit_bad = true;
        EXPECT_EQ_U64(fci_remote_cas_fetch_action(rc_bad, &c2, &akey, &hit_bad), FCI_OK);
        EXPECT_TRUE(!hit_bad);

        /* Correct key MUST accept MAC and restore identical artifact */
        bool hit_good = false;
        EXPECT_EQ_U64(fci_remote_cas_fetch_action(rc_good, &c2, &akey, &hit_good), FCI_OK);
        EXPECT_TRUE(hit_good);
        {
            fci_cas_restore_t rest;
            EXPECT_EQ_U64(fci_cas_get(&c2, &akey, ws2, &rest, &err), FCI_OK);
            EXPECT_TRUE(rest.hit);
            fci_cas_restore_free(&rest);
            uint8_t *obuf = NULL;
            size_t   olen = 0U;
            EXPECT_EQ_U64(fci_read_file(out2, 1024U, &obuf, &olen, &err), FCI_OK);
            EXPECT_TRUE(obuf != NULL && olen == 16U && memcmp(obuf, "signed-artifact\n", 16U) == 0);
            free(obuf);
        }

        /* Tamper with on-disk remote manifest JSON -> correct key MUST reject! */
        char hex[65], ac_dir[FCI_MAX_PATH], ac_sub[FCI_MAX_PATH], ac_json[FCI_MAX_PATH], fn[80];
        fci_digest_to_hex(&akey, hex);
        char shard[3] = {hex[0], hex[1], '\0'};
        EXPECT_EQ_U64(fci_path_join(ac_dir, sizeof(ac_dir), fdir, "ac"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(ac_sub, sizeof(ac_sub), ac_dir, shard), FCI_OK);
        (void)snprintf(fn, sizeof(fn), "%s.json", hex);
        EXPECT_EQ_U64(fci_path_join(ac_json, sizeof(ac_json), ac_sub, fn), FCI_OK);
        {
            uint8_t *jbuf = NULL;
            size_t   jlen = 0U;
            EXPECT_EQ_U64(fci_read_file(ac_json, 1048576U, &jbuf, &jlen, &err), FCI_OK);
            EXPECT_TRUE(jbuf != NULL && jlen > 2U);
            jbuf[jlen - 1U] = (jbuf[jlen - 1U] == ' ') ? '\n' : ' ';
            EXPECT_EQ_U64(fci_write_file_atomic(ac_json, jbuf, jlen, 0644U, &err), FCI_OK);
            free(jbuf);
        }
        char cas3_d[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(cas3_d, sizeof(cas3_d), root, "fcas3"), FCI_OK);
        fci_cas_t c3;
        EXPECT_EQ_U64(fci_cas_open(&c3, cas3_d, 1U, &err), FCI_OK);
        bool hit_tampered = true;
        EXPECT_EQ_U64(fci_remote_cas_fetch_action(rc_good, &c3, &akey, &hit_tampered), FCI_OK);
        EXPECT_TRUE(!hit_tampered);

        fci_remote_cas_close(rc_good);
        fci_remote_cas_close(rc_bad);
    }

    /* 5b. Remote CAS HTTP server split --token / --read-token RBAC + X-FastCi-Action-Mac */
    {
        char srv_dir[FCI_MAX_PATH], c_rw_d[FCI_MAX_PATH], c_ro_d[FCI_MAX_PATH], c_tmp_d[FCI_MAX_PATH];
        char ws_rw[FCI_MAX_PATH], ws_ro[FCI_MAX_PATH], out_rw[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(srv_dir, sizeof(srv_dir), root, "http_srv"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(c_rw_d,  sizeof(c_rw_d),  root, "hcas_rw"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(c_ro_d,  sizeof(c_ro_d),  root, "hcas_ro"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(c_tmp_d, sizeof(c_tmp_d), root, "hcas_tmp"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(ws_rw,   sizeof(ws_rw),   root, "hws_rw"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(ws_ro,   sizeof(ws_ro),   root, "hws_ro"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(ws_rw, &err), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(ws_ro, &err), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(out_rw, sizeof(out_rw), ws_rw, "bin.dat"), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(out_rw, "http-signed-payload", 19U, 0644U, &err), FCI_OK);

        fci_cas_t cas_rw, cas_ro, cas_tmp;
        EXPECT_EQ_U64(fci_cas_open(&cas_rw,  c_rw_d,  1U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_cas_open(&cas_ro,  c_ro_d,  1U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_cas_open(&cas_tmp, c_tmp_d, 1U, &err), FCI_OK);

        fci_digest_t akey1, akey2, bdig;
        fci_blake3("http-signed-ac-1", 16U, &akey1);
        fci_blake3("http-unsigned-ac-2", 18U, &akey2);
        fci_blake3("ro-forbidden-blob", 17U, &bdig);
        const char *outs[1] = {"bin.dat"};
        EXPECT_EQ_U64(fci_cas_put(&cas_rw, &akey1, "j1", ws_rw, outs, 1U, 0, 1ULL,
                                  "", 0U, "", 0U, NULL, &err), FCI_OK);
        EXPECT_EQ_U64(fci_cas_put(&cas_rw, &akey2, "j2", ws_rw, outs, 1U, 0, 1ULL,
                                  "", 0U, "", 0U, NULL, &err), FCI_OK);
        EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas_rw, &bdig, "ro-forbidden-blob", 17U, &err), FCI_OK);

        uint16_t       bound_port = 0U;
        volatile int   ready      = 0;
        test_srv_arg_t srv_arg;
        memset(&srv_arg, 0, sizeof(srv_arg));
        srv_arg.opts.bind_host      = "127.0.0.1";
        srv_arg.opts.port           = 0U;
        srv_arg.opts.storage_dir    = srv_dir;
        srv_arg.opts.bearer_token   = "rw-prod-token-999";
        srv_arg.opts.read_token     = "ro-pr-token-111";
        srv_arg.opts.signing_key    = "http-shared-mac-secret";
        srv_arg.opts.workers        = 4U;
        srv_arg.opts.max_requests   = 11U;
        srv_arg.opts.quiet          = true;
        srv_arg.opts.bound_port_out = &bound_port;
        srv_arg.opts.ready_flag     = &ready;

#if defined(FCI_OS_WINDOWS)
        uintptr_t th = _beginthreadex(NULL, 0U, test_http_srv_thread, &srv_arg, 0U, NULL);
        EXPECT_TRUE(th != 0U);
#else
        pthread_t th;
        EXPECT_EQ_U64((uint64_t)pthread_create(&th, NULL, test_http_srv_thread, &srv_arg), 0U);
#endif
        for (uint32_t w = 0U; w < 400U && !ready; ++w) test_sleep_ms(5U);
        EXPECT_TRUE(ready != 0 && bound_port != 0U);

        char url[128];
        (void)snprintf(url, sizeof(url), "http://127.0.0.1:%u", (unsigned)bound_port);

        /* 1. RW signed client pushes action akey1 -> succeeds */
        fci_remote_cas_opts_t o_rw;
        memset(&o_rw, 0, sizeof(o_rw));
        o_rw.url          = url;
        o_rw.bearer_token = "rw-prod-token-999";
        o_rw.signing_key  = "http-shared-mac-secret";
        o_rw.timeout_ms   = 5000U;
        fci_remote_cas_t *rc_rw = fci_remote_cas_open(&o_rw, &err);
        EXPECT_TRUE(rc_rw != NULL);
        fci_remote_cas_push_action(rc_rw, &cas_rw, &akey1);

        /* 2. RO signed client fetches akey1 -> HIT! And RO PUT blob -> 403 error! */
        fci_remote_cas_opts_t o_ro;
        memset(&o_ro, 0, sizeof(o_ro));
        o_ro.url          = url;
        o_ro.bearer_token = "ro-pr-token-111";
        o_ro.signing_key  = "http-shared-mac-secret";
        o_ro.timeout_ms   = 5000U;
        fci_remote_cas_t *rc_ro = fci_remote_cas_open(&o_ro, &err);
        EXPECT_TRUE(rc_ro != NULL);
        bool ro_hit = false;
        EXPECT_EQ_U64(fci_remote_cas_fetch_action(rc_ro, &cas_ro, &akey1, &ro_hit), FCI_OK);
        EXPECT_TRUE(ro_hit);
        {
            fci_cas_restore_t rest;
            EXPECT_EQ_U64(fci_cas_get(&cas_ro, &akey1, ws_ro, &rest, &err), FCI_OK);
            EXPECT_TRUE(rest.hit);
            fci_cas_restore_free(&rest);
        }
        EXPECT_TRUE(fci_remote_cas_push_blob_checked(rc_ro, &cas_rw, &bdig) != FCI_OK);

        /* 3. Unauthorized token -> cannot fetch */
        fci_remote_cas_opts_t o_unauth = o_ro;
        o_unauth.bearer_token = "invalid-token";
        fci_remote_cas_t *rc_unauth = fci_remote_cas_open(&o_unauth, &err);
        EXPECT_TRUE(rc_unauth != NULL);
        bool unauth_hit = true;
        EXPECT_EQ_U64(fci_remote_cas_fetch_action(rc_unauth, &cas_tmp, &akey1, &unauth_hit), FCI_OK);
        EXPECT_TRUE(!unauth_hit);

        /* 4. RO client with wrong MAC key -> rejects server's valid MAC */
        fci_remote_cas_opts_t o_badmac = o_ro;
        o_badmac.signing_key = "wrong-http-mac-secret";
        fci_remote_cas_t *rc_badmac = fci_remote_cas_open(&o_badmac, &err);
        EXPECT_TRUE(rc_badmac != NULL);
        bool badmac_hit = true;
        EXPECT_EQ_U64(fci_remote_cas_fetch_action(rc_badmac, &cas_tmp, &akey1, &badmac_hit), FCI_OK);
        EXPECT_TRUE(!badmac_hit);

        /* 5. RW client WITHOUT signing_key tries to push akey2 -> server rejects unsigned PUT (403) */
        fci_remote_cas_opts_t o_nosign = o_rw;
        o_nosign.signing_key = NULL;
        fci_remote_cas_t *rc_nosign = fci_remote_cas_open(&o_nosign, &err);
        EXPECT_TRUE(rc_nosign != NULL);
        fci_remote_cas_push_action(rc_nosign, &cas_rw, &akey2);
        bool akey2_hit = true;
        EXPECT_EQ_U64(fci_remote_cas_fetch_action(rc_ro, &cas_tmp, &akey2, &akey2_hit), FCI_OK);
        EXPECT_TRUE(!akey2_hit);

        /* 6. Tamper with server's stored akey1 .json on disk -> RO signed client MUST reject! */
        {
            char hex[65], ac_dir[FCI_MAX_PATH], ac_sub[FCI_MAX_PATH], ac_json[FCI_MAX_PATH], fn[80];
            fci_digest_to_hex(&akey1, hex);
            char shard[3] = {hex[0], hex[1], '\0'};
            EXPECT_EQ_U64(fci_path_join(ac_dir, sizeof(ac_dir), srv_dir, "ac"), FCI_OK);
            EXPECT_EQ_U64(fci_path_join(ac_sub, sizeof(ac_sub), ac_dir, shard), FCI_OK);
            (void)snprintf(fn, sizeof(fn), "%s.json", hex);
            EXPECT_EQ_U64(fci_path_join(ac_json, sizeof(ac_json), ac_sub, fn), FCI_OK);
            uint8_t *jbuf = NULL;
            size_t   jlen = 0U;
            EXPECT_EQ_U64(fci_read_file(ac_json, 1048576U, &jbuf, &jlen, &err), FCI_OK);
            EXPECT_TRUE(jbuf != NULL && jlen > 2U);
            jbuf[jlen - 1U] = (jbuf[jlen - 1U] == ' ') ? '\n' : ' ';
            EXPECT_EQ_U64(fci_write_file_atomic(ac_json, jbuf, jlen, 0644U, &err), FCI_OK);
            free(jbuf);

            bool tamp_hit = true;
            EXPECT_EQ_U64(fci_remote_cas_fetch_action(rc_ro, &cas_tmp, &akey1, &tamp_hit), FCI_OK);
            EXPECT_TRUE(!tamp_hit);
        }

        fci_remote_cas_close(rc_rw);
        fci_remote_cas_close(rc_ro);
        fci_remote_cas_close(rc_unauth);
        fci_remote_cas_close(rc_badmac);
        fci_remote_cas_close(rc_nosign);

#if defined(FCI_OS_WINDOWS)
        (void)WaitForSingleObject((HANDLE)th, 5000U);
        CloseHandle((HANDLE)th);
#else
        (void)pthread_join(th, NULL);
#endif
        EXPECT_EQ_U64(srv_arg.status, FCI_OK);
    }

    (void)fci_remove_tree(root, NULL);
}
void test_metrics_native_export_render(void) {
    fci_ccache_summary_t sum;
    memset(&sum, 0, sizeof(sum));
    sum.calls           = 13U;
    sum.hits            = 5U;
    sum.remote_hits     = 2U;
    sum.misses          = 3U;
    sum.uncacheable     = 2U;
    sum.failed          = 1U;
    sum.miss_exec_ns    = 900000000ULL;
    sum.hit_total_ns    = 150000000ULL;
    sum.direct_exec_ns  = 400000000ULL;
    const char *reason0 = "reason \"q\" \\ path\nline";
    const char *reason1 = "unsupported invocation";
    EXPECT_TRUE(strlen(reason0) < sizeof(sum.top_reasons[0]));
    EXPECT_TRUE(strlen(reason1) < sizeof(sum.top_reasons[0]));
    memcpy(sum.top_reasons[0], reason0, strlen(reason0) + 1U);
    memcpy(sum.top_reasons[1], reason1, strlen(reason1) + 1U);
    sum.top_reason_counts[0] = 2U;
    sum.top_reason_counts[1] = 1U;
    sum.top_reason_count     = 2U;

    fci_cas_stats_t cas;
    memset(&cas, 0, sizeof(cas));
    cas.entry_count         = 4U;
    cas.total_archive_bytes = 1000U;
    cas.total_meta_bytes    = 250U;
    cas.total_logical_bytes = 4096U;

    const char *label = "cache \"q\" \\ dir\nline";
    fci_err_t err;
    fci_err_clear(&err);

    /* Format name parsing. */
    fci_metrics_format_t fmt = FCI_METRICS_PROMETHEUS;
    EXPECT_EQ_U64(fci_metrics_format_from_name("prometheus", &fmt), FCI_OK);
    EXPECT_EQ_U64(fmt, FCI_METRICS_PROMETHEUS);
    EXPECT_EQ_U64(fci_metrics_format_from_name("otel-json", &fmt), FCI_OK);
    EXPECT_EQ_U64(fmt, FCI_METRICS_OTEL_JSON);
    EXPECT_EQ_U64(fci_metrics_format_from_name("", &fmt), FCI_ERR_INVAL);
    EXPECT_EQ_U64(fci_metrics_format_from_name("bogus", &fmt), FCI_ERR_INVAL);
    EXPECT_EQ_U64(fci_metrics_format_from_name(NULL, &fmt), FCI_ERR_INVAL);

    /* Exact Prometheus text 0.0.4 output, including label escaping/order. */
    char  *prom = NULL;
    size_t plen = 0U;
    EXPECT_EQ_U64(fci_metrics_render(&sum, &cas, label, FCI_METRICS_PROMETHEUS,
                                     &prom, &plen, &err), FCI_OK);
    EXPECT_TRUE(prom != NULL && plen > 0U && strlen(prom) == plen);
    EXPECT_TRUE(prom[plen - 1U] == '\n');
    static const char *const expected_lines[] = {
        "# HELP fastci_cache_calls_total Total compiler-cache wrapper invocations recorded in stats.log.",
        "# TYPE fastci_cache_calls_total counter",
        "fastci_cache_calls_total{cache_dir=\"cache \\\"q\\\" \\\\ dir\\nline\"} 13",
        "# HELP fastci_cache_hits_total Local compiler-cache hits (excludes remote hits).",
        "# TYPE fastci_cache_hits_total counter",
        "fastci_cache_hits_total{cache_dir=\"cache \\\"q\\\" \\\\ dir\\nline\"} 5",
        "# HELP fastci_cache_remote_hits_total Compiler-cache hits served from the remote cache.",
        "# TYPE fastci_cache_remote_hits_total counter",
        "fastci_cache_remote_hits_total{cache_dir=\"cache \\\"q\\\" \\\\ dir\\nline\"} 2",
        "# HELP fastci_cache_misses_total Compiler-cache misses that executed the compiler.",
        "# TYPE fastci_cache_misses_total counter",
        "fastci_cache_misses_total{cache_dir=\"cache \\\"q\\\" \\\\ dir\\nline\"} 3",
        "# HELP fastci_cache_uncacheable_total Compiler-cache calls that were bypassed as uncacheable.",
        "# TYPE fastci_cache_uncacheable_total counter",
        "fastci_cache_uncacheable_total{cache_dir=\"cache \\\"q\\\" \\\\ dir\\nline\"} 2",
        "# HELP fastci_cache_failed_total Compiler-cache calls where the wrapped tool exited non-zero.",
        "# TYPE fastci_cache_failed_total counter",
        "fastci_cache_failed_total{cache_dir=\"cache \\\"q\\\" \\\\ dir\\nline\"} 1",
        "# HELP fastci_cache_miss_exec_ns_total Compiler execution time on cache misses, in nanoseconds.",
        "# TYPE fastci_cache_miss_exec_ns_total counter",
        "fastci_cache_miss_exec_ns_total{cache_dir=\"cache \\\"q\\\" \\\\ dir\\nline\"} 900000000",
        "# HELP fastci_cache_hit_time_ns_total Wall time spent serving cache hits (including restore), in nanoseconds.",
        "# TYPE fastci_cache_hit_time_ns_total counter",
        "fastci_cache_hit_time_ns_total{cache_dir=\"cache \\\"q\\\" \\\\ dir\\nline\"} 150000000",
        "# HELP fastci_cache_direct_exec_ns_total Compiler execution time on uncacheable calls, in nanoseconds.",
        "# TYPE fastci_cache_direct_exec_ns_total counter",
        "fastci_cache_direct_exec_ns_total{cache_dir=\"cache \\\"q\\\" \\\\ dir\\nline\"} 400000000",
        "# HELP fastci_cache_time_saved_ns_total Estimated time saved by cache hits in nanoseconds (hits x average miss compile time minus hit time).",
        "# TYPE fastci_cache_time_saved_ns_total gauge",
        "fastci_cache_time_saved_ns_total{cache_dir=\"cache \\\"q\\\" \\\\ dir\\nline\"} 1950000000",
        "# HELP fastci_cache_cas_entries Number of entries in the local CAS (actions and blobs).",
        "# TYPE fastci_cache_cas_entries gauge",
        "fastci_cache_cas_entries{cache_dir=\"cache \\\"q\\\" \\\\ dir\\nline\"} 4",
        "# HELP fastci_cache_cas_archive_bytes Total archive/blob bytes stored in the local CAS.",
        "# TYPE fastci_cache_cas_archive_bytes gauge",
        "fastci_cache_cas_archive_bytes{cache_dir=\"cache \\\"q\\\" \\\\ dir\\nline\"} 1000",
        "# HELP fastci_cache_cas_meta_bytes Total metadata bytes stored in the local CAS.",
        "# TYPE fastci_cache_cas_meta_bytes gauge",
        "fastci_cache_cas_meta_bytes{cache_dir=\"cache \\\"q\\\" \\\\ dir\\nline\"} 250",
        "# HELP fastci_cache_cas_total_bytes Total archive/blob plus metadata bytes stored in the local CAS.",
        "# TYPE fastci_cache_cas_total_bytes gauge",
        "fastci_cache_cas_total_bytes{cache_dir=\"cache \\\"q\\\" \\\\ dir\\nline\"} 1250",
        "# HELP fastci_cache_uncacheable_reasons_total Uncacheable compiler-cache calls grouped by reason.",
        "# TYPE fastci_cache_uncacheable_reasons_total counter",
        "fastci_cache_uncacheable_reasons_total{cache_dir=\"cache \\\"q\\\" \\\\ dir\\nline\",reason=\"reason \\\"q\\\" \\\\ path\\nline\"} 2",
        "fastci_cache_uncacheable_reasons_total{cache_dir=\"cache \\\"q\\\" \\\\ dir\\nline\",reason=\"unsupported invocation\"} 1"
    };
    char expected[8192];
    size_t off = 0U;
    for (size_t i = 0U; i < sizeof(expected_lines) / sizeof(expected_lines[0]); ++i) {
        int n = snprintf(expected + off, sizeof(expected) - off, "%s\n", expected_lines[i]);
        EXPECT_TRUE(n > 0 && (size_t)n < sizeof(expected) - off);
        off += (size_t)n;
    }
    EXPECT_EQ_U64(plen, off);
    EXPECT_TRUE(memcmp(prom, expected, off) == 0);
    free(prom);

    /* OTLP JSON output: parse with sJson and verify resource/scope/metrics. */
    char  *otel = NULL;
    size_t olen = 0U;
    EXPECT_EQ_U64(fci_metrics_render(&sum, &cas, label, FCI_METRICS_OTEL_JSON,
                                     &otel, &olen, &err), FCI_OK);
    EXPECT_TRUE(otel != NULL && olen > 0U && strlen(otel) == olen);
    EXPECT_TRUE(otel[olen - 1U] == '\n');

    JsonArena *ja = json_arena_create(NULL, 64U * 1024U);
    EXPECT_TRUE(ja != NULL);
    JsonError jerr = JSON_OK;
    JsonValue *root = json_parse(ja, otel, olen, &jerr);
    EXPECT_TRUE(root != NULL && jerr == JSON_OK);
    free(otel);

    JsonValue *attrs = json_path(root, "resourceMetrics[0].resource.attributes", NULL);
    JsonValue *metrics = json_path(root, "resourceMetrics[0].scopeMetrics[0].metrics", NULL);
    EXPECT_TRUE(attrs != NULL && metrics != NULL);
    EXPECT_TRUE(metrics_test_otel_attr(attrs, "service.name", "fastci"));
    EXPECT_TRUE(metrics_test_otel_attr(attrs, "service.version", FCI_VERSION_STR));
    EXPECT_TRUE(metrics_test_otel_attr(attrs, "fastci.cache_dir", label));
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(root, "resourceMetrics[0].scopeMetrics[0].scope.name", NULL), "fastci"));
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(root, "resourceMetrics[0].scopeMetrics[0].scope.version", NULL),
        FCI_VERSION_STR));

    uint32_t mcount = 0U;
    EXPECT_EQ_U64(json_get_arr_len(metrics, &mcount), JSON_OK);
    EXPECT_EQ_U64(mcount, 15U);

    static const struct {
        const char *name;
        const char *unit;
        const char *value;
        bool        gauge;
    } expm[] = {
        {"fastci_cache_calls_total", "1", "13", false},
        {"fastci_cache_hits_total", "1", "5", false},
        {"fastci_cache_remote_hits_total", "1", "2", false},
        {"fastci_cache_misses_total", "1", "3", false},
        {"fastci_cache_uncacheable_total", "1", "2", false},
        {"fastci_cache_failed_total", "1", "1", false},
        {"fastci_cache_miss_exec_ns_total", "ns", "900000000", false},
        {"fastci_cache_hit_time_ns_total", "ns", "150000000", false},
        {"fastci_cache_direct_exec_ns_total", "ns", "400000000", false},
        {"fastci_cache_time_saved_ns_total", "ns", "1950000000", true},
        {"fastci_cache_cas_entries", "1", "4", true},
        {"fastci_cache_cas_archive_bytes", "By", "1000", true},
        {"fastci_cache_cas_meta_bytes", "By", "250", true},
        {"fastci_cache_cas_total_bytes", "By", "1250", true}
    };
    for (size_t i = 0U; i < sizeof(expm) / sizeof(expm[0]); ++i) {
        JsonValue *m = metrics_test_find_metric(metrics, expm[i].name);
        EXPECT_TRUE(m != NULL);
        EXPECT_TRUE(metrics_test_otel_unit(m, expm[i].unit));
        EXPECT_TRUE(metrics_test_otel_as_int(m, expm[i].gauge, expm[i].value));
        if (!expm[i].gauge) {
            JsonValue *sbox = metrics_test_obj(m, "sum");
            JsonValue *mono = metrics_test_obj(sbox, "isMonotonic");
            JsonValue *temp = metrics_test_obj(sbox, "aggregationTemporality");
            bool    bv = false;
            int64_t iv = 0;
            EXPECT_TRUE(mono != NULL && json_get_bool(mono, &bv) == JSON_OK && bv);
            EXPECT_TRUE(temp != NULL && json_get_int(temp, &iv) == JSON_OK && iv == 2);
        }
    }

    JsonValue *rmetric = metrics_test_find_metric(metrics, "fastci_cache_uncacheable_reasons_total");
    EXPECT_TRUE(rmetric != NULL);
    EXPECT_TRUE(metrics_test_otel_unit(rmetric, "1"));
    JsonValue *rsum = metrics_test_obj(rmetric, "sum");
    JsonValue *rdps = metrics_test_obj(rsum, "dataPoints");
    uint32_t   rcount = 0U;
    EXPECT_EQ_U64(json_get_arr_len(rdps, &rcount), JSON_OK);
    EXPECT_EQ_U64(rcount, 2U);
    for (uint32_t i = 0U; i < 2U; ++i) {
        JsonValue *dp = NULL;
        EXPECT_EQ_U64(json_arr_get(rdps, i, &dp), JSON_OK);
        EXPECT_TRUE(metrics_test_json_string_eq(metrics_test_obj(dp, "asInt"),
                                                i == 0U ? "2" : "1"));
        EXPECT_TRUE(metrics_test_otel_attr(metrics_test_obj(dp, "attributes"), "reason",
                                           i == 0U ? reason0 : reason1));
    }
    json_arena_destroy(ja);

    /* NULL snapshot renders zero metrics; invalid arguments/format error. */
    char  *zero = NULL;
    size_t zlen = 0U;
    EXPECT_EQ_U64(fci_metrics_render(NULL, NULL, NULL, FCI_METRICS_PROMETHEUS,
                                     &zero, &zlen, &err), FCI_OK);
    EXPECT_TRUE(zero != NULL && zlen > 0U);
    EXPECT_TRUE(strstr(zero, "fastci_cache_calls_total{cache_dir=\"\"} 0\n") != NULL);
    EXPECT_TRUE(strstr(zero, "fastci_cache_cas_total_bytes{cache_dir=\"\"} 0\n") != NULL);
    free(zero);
    zero = NULL;
    EXPECT_EQ_U64(fci_metrics_render(&sum, &cas, label, FCI_METRICS_PROMETHEUS,
                                     NULL, &zlen, &err), FCI_ERR_INVAL);
    EXPECT_EQ_U64(fci_metrics_render(&sum, &cas, label, (fci_metrics_format_t)99,
                                     &zero, &zlen, &err), FCI_ERR_INVAL);
    EXPECT_TRUE(zero == NULL);
}
void test_metrics_cli_export(void) {
#if defined(FASTCI_TEST_BIN)
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], missing[FCI_MAX_PATH];
    char cache[FCI_MAX_PATH], slog[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_metrics_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(missing, sizeof(missing), root, "no-such-cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(slog, sizeof(slog), cache, "stats.log"), FCI_OK);
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(cache, &err), FCI_OK);

    fci_proc_result_t res;

    /* Missing cache dir: zero metrics, exit 0, directory is not created. */
    const char *margv[6] = {FASTCI_TEST_BIN, "metrics", "--cache-dir", missing,
                            "--format", "prometheus"};
    EXPECT_TRUE(metrics_test_run_cli(margv, 6U, &res, &err));
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    EXPECT_TRUE(res.stdout_buf != NULL && res.stdout_len > 0U);
    EXPECT_TRUE(res.stdout_buf[res.stdout_len - 1U] == '\n');
    char esc_missing[FCI_MAX_PATH * 2U];
    metrics_test_prom_escape(missing, esc_missing, sizeof(esc_missing));
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_calls_total",
                                       esc_missing, NULL, "0"));
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_misses_total",
                                       esc_missing, NULL, "0"));
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_cas_entries",
                                       esc_missing, NULL, "0"));
    EXPECT_TRUE(strstr(res.stdout_buf, "# HELP fastci_cache_calls_total ") != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, "# TYPE fastci_cache_calls_total counter\n") != NULL);
    EXPECT_TRUE(!fci_file_exists(missing) && !fci_is_dir(missing));
    fci_proc_result_free(&res);

    /* Known stats.log + one 5-byte CAS blob. */
    const char *log_text =
        "v1\thit\tgcc\t5\t20\t\n"
        "v1\thit\tgcc\t5\t20\t\n"
        "v1\trhit\tgcc\t5\t30\t\n"
        "v1\tmiss\tgcc\t1000\t1100\t\n"
        "v1\tmiss\tgcc\t2000\t2100\t\n"
        "v1\tdirect\tclang\t50\t60\tunsupported \"quoted\" reason\n"
        "v1\tfail\tgcc\t10\t90\tcompiler failed\n";
    EXPECT_EQ_U64(fci_write_file_atomic(slog, log_text, strlen(log_text), 0644U, &err), FCI_OK);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cache, 1U, &err), FCI_OK);
    fci_digest_t blob_key;
    fci_blake3("metrics-blob", 12U, &blob_key);
    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas, &blob_key, "hello", 5U, &err), FCI_OK);

    char esc_cache[FCI_MAX_PATH * 2U];
    char esc_reason[512];
    metrics_test_prom_escape(cache, esc_cache, sizeof(esc_cache));
    metrics_test_prom_escape("unsupported \"quoted\" reason", esc_reason, sizeof(esc_reason));

    const char *pargv[5] = {FASTCI_TEST_BIN, "metrics", "--cache-dir", cache,
                            "--format=prometheus"};
    EXPECT_TRUE(metrics_test_run_cli(pargv, 5U, &res, &err));
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    EXPECT_TRUE(res.stdout_buf != NULL && res.stdout_len > 0U);
    EXPECT_TRUE(res.stdout_buf[res.stdout_len - 1U] == '\n');
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_calls_total", esc_cache, NULL, "7"));
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_hits_total", esc_cache, NULL, "2"));
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_remote_hits_total", esc_cache, NULL, "1"));
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_misses_total", esc_cache, NULL, "2"));
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_uncacheable_total", esc_cache, NULL, "1"));
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_failed_total", esc_cache, NULL, "1"));
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_miss_exec_ns_total", esc_cache, NULL, "3000"));
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_hit_time_ns_total", esc_cache, NULL, "70"));
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_direct_exec_ns_total", esc_cache, NULL, "50"));
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_time_saved_ns_total", esc_cache, NULL, "4430"));
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_cas_entries", esc_cache, NULL, "1"));
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_cas_archive_bytes", esc_cache, NULL, "5"));
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_cas_meta_bytes", esc_cache, NULL, "0"));
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_cas_total_bytes", esc_cache, NULL, "5"));
    EXPECT_TRUE(metrics_test_prom_line(res.stdout_buf, "fastci_cache_uncacheable_reasons_total",
                                       esc_cache, esc_reason, "1"));
    fci_proc_result_free(&res);

    /* OTLP JSON output from the same cache parses with sJson. */
    const char *oargv[6] = {FASTCI_TEST_BIN, "metrics", "--cache-dir", cache,
                            "--format", "otel-json"};
    EXPECT_TRUE(metrics_test_run_cli(oargv, 6U, &res, &err));
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    EXPECT_TRUE(res.stdout_buf != NULL && res.stdout_len > 0U);
    EXPECT_TRUE(res.stdout_buf[res.stdout_len - 1U] == '\n');
    JsonArena *ja = json_arena_create(NULL, 64U * 1024U);
    EXPECT_TRUE(ja != NULL);
    JsonError  jerr = JSON_OK;
    JsonValue *proot = json_parse(ja, res.stdout_buf, res.stdout_len, &jerr);
    EXPECT_TRUE(proot != NULL && jerr == JSON_OK);
    JsonValue *oattrs = json_path(proot, "resourceMetrics[0].resource.attributes", NULL);
    JsonValue *ometrics = json_path(proot, "resourceMetrics[0].scopeMetrics[0].metrics", NULL);
    EXPECT_TRUE(oattrs != NULL && ometrics != NULL);
    EXPECT_TRUE(metrics_test_otel_attr(oattrs, "fastci.cache_dir", cache));
    JsonValue *om = metrics_test_find_metric(ometrics, "fastci_cache_calls_total");
    EXPECT_TRUE(om != NULL && metrics_test_otel_as_int(om, false, "7"));
    om = metrics_test_find_metric(ometrics, "fastci_cache_misses_total");
    EXPECT_TRUE(om != NULL && metrics_test_otel_as_int(om, false, "2"));
    om = metrics_test_find_metric(ometrics, "fastci_cache_remote_hits_total");
    EXPECT_TRUE(om != NULL && metrics_test_otel_as_int(om, false, "1"));
    om = metrics_test_find_metric(ometrics, "fastci_cache_time_saved_ns_total");
    EXPECT_TRUE(om != NULL && metrics_test_otel_as_int(om, true, "4430"));
    om = metrics_test_find_metric(ometrics, "fastci_cache_cas_entries");
    EXPECT_TRUE(om != NULL && metrics_test_otel_as_int(om, true, "1"));
    om = metrics_test_find_metric(ometrics, "fastci_cache_cas_archive_bytes");
    EXPECT_TRUE(om != NULL && metrics_test_otel_as_int(om, true, "5"));
    JsonValue *rompt = metrics_test_find_metric(ometrics, "fastci_cache_uncacheable_reasons_total");
    EXPECT_TRUE(rompt != NULL);
    JsonValue *rdps = metrics_test_obj(metrics_test_obj(rompt, "sum"), "dataPoints");
    JsonValue *rdp  = NULL;
    EXPECT_EQ_U64(json_arr_get(rdps, 0U, &rdp), JSON_OK);
    EXPECT_TRUE(metrics_test_json_string_eq(metrics_test_obj(rdp, "asInt"), "1"));
    EXPECT_TRUE(metrics_test_otel_attr(metrics_test_obj(rdp, "attributes"), "reason",
                                       "unsupported \"quoted\" reason"));
    json_arena_destroy(ja);
    fci_proc_result_free(&res);

    /* Invalid format and unknown option return usage errors. */
    const char *bargv[6] = {FASTCI_TEST_BIN, "metrics", "--cache-dir", cache,
                            "--format", "xml"};
    EXPECT_TRUE(metrics_test_run_cli(bargv, 6U, &res, &err));
    EXPECT_EQ_U64((uint64_t)res.exit_code, 2U);
    EXPECT_TRUE(res.stderr_buf != NULL && strstr(res.stderr_buf, "invalid --format") != NULL);
    EXPECT_TRUE(res.stdout_len == 0U);
    fci_proc_result_free(&res);

    const char *uargv[3] = {FASTCI_TEST_BIN, "metrics", "--bogus"};
    EXPECT_TRUE(metrics_test_run_cli(uargv, 3U, &res, &err));
    EXPECT_EQ_U64((uint64_t)res.exit_code, 2U);
    EXPECT_TRUE(res.stderr_buf != NULL && strstr(res.stderr_buf, "unknown option") != NULL);
    fci_proc_result_free(&res);

    const char *hargv[3] = {FASTCI_TEST_BIN, "metrics", "--help"};
    EXPECT_TRUE(metrics_test_run_cli(hargv, 3U, &res, &err));
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    EXPECT_TRUE(res.stdout_buf != NULL &&
                strstr(res.stdout_buf, "Usage: fastci metrics") != NULL &&
                strstr(res.stdout_buf, "prometheus") != NULL &&
                strstr(res.stdout_buf, "otel-json") != NULL);
    fci_proc_result_free(&res);

    const char *tophelp[2] = {FASTCI_TEST_BIN, "--help"};
    EXPECT_TRUE(metrics_test_run_cli(tophelp, 2U, &res, &err));
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    EXPECT_TRUE(res.stdout_buf != NULL && strstr(res.stdout_buf, "fastci metrics") != NULL);
    fci_proc_result_free(&res);

#if !defined(FCI_OS_WINDOWS)
    /* POSIX allows quotes/backslashes in directory names: CLI label escaping. */
    char special[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(special, sizeof(special), root, "cache \"q\" \\ dir"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(special, &err), FCI_OK);
    char sesc[FCI_MAX_PATH * 2U];
    metrics_test_prom_escape(special, sesc, sizeof(sesc));
    const char *sargv[5] = {FASTCI_TEST_BIN, "metrics", "--cache-dir", special,
                            "--format=prometheus"};
    EXPECT_TRUE(metrics_test_run_cli(sargv, 5U, &res, &err));
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    EXPECT_TRUE(res.stdout_buf != NULL &&
                metrics_test_prom_line(res.stdout_buf, "fastci_cache_calls_total",
                                       sesc, NULL, "0"));
    EXPECT_TRUE(strstr(res.stdout_buf, "cache \\\"q\\\" \\\\ dir") != NULL);
    fci_proc_result_free(&res);
#endif

    (void)fci_remove_tree(root, NULL);
#endif
}
void test_report_stats_time_saved_and_tools(void) {
    char root[FCI_MAX_PATH], cache[FCI_MAX_PATH], slog[FCI_MAX_PATH];
    report_test_root(root, sizeof(root), "report_stats");
    EXPECT_TRUE(root[0] != '\0');
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(slog, sizeof(slog), cache, "stats.log"), FCI_OK);
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(cache, &err), FCI_OK);

    const char *log_text =
        "v1\thit\tgcc\t100\t1000\t\n"
        "v1\thit\tgcc\t100\t1000\t\n"
        "v1\trhit\tgcc\t100\t2000\t\n"
        "v1\tmiss\tgcc\t1000000\t1100000\t\n"
        "v1\tmiss\tclang\t2000000\t2100000\t\n"
        "v1\tdirect\tclang\t50000\t60000\tunsupported \"quoted\" reason\n"
        "v1\tdirect\trustc\t70000\t80000\tother reason\n"
        "v1\tfail\tgcc\t10\t90\tcompiler failed\n"
        "v1\tfail\trustc\t20\t100\tcompiler failed too\n";
    EXPECT_EQ_U64(fci_write_file_atomic(slog, log_text, strlen(log_text), 0644U, &err),
                  FCI_OK);

    fci_ccache_summary_t s;
    EXPECT_EQ_U64(fci_ccache_summary(cache, &s, &err), FCI_OK);
    EXPECT_EQ_U64(s.calls, 9U);
    EXPECT_EQ_U64(s.hits, 2U);
    EXPECT_EQ_U64(s.remote_hits, 1U);
    EXPECT_EQ_U64(s.misses, 2U);
    EXPECT_EQ_U64(s.uncacheable, 2U);
    EXPECT_EQ_U64(s.failed, 2U);
    EXPECT_EQ_U64(s.miss_exec_ns, 3000000U);
    EXPECT_EQ_U64(s.hit_total_ns, 4000U);
    EXPECT_EQ_U64(s.direct_exec_ns, 120000U);
    EXPECT_EQ_U64(s.top_reason_count, 2U);
    EXPECT_STREQ(s.top_reasons[0], "unsupported \"quoted\" reason");
    EXPECT_STREQ(s.top_reasons[1], "other reason");
    EXPECT_EQ_U64(s.tool_count, 3U);
    EXPECT_STREQ(s.tools[0].tool, "gcc");
    EXPECT_EQ_U64(s.tools[0].calls, 5U);
    EXPECT_EQ_U64(s.tools[0].hits, 2U);
    EXPECT_EQ_U64(s.tools[0].remote_hits, 1U);
    EXPECT_EQ_U64(s.tools[0].misses, 1U);
    EXPECT_EQ_U64(s.tools[0].uncacheable, 0U);
    EXPECT_EQ_U64(s.tools[0].failed, 1U);
    EXPECT_EQ_U64(s.tools[0].miss_exec_ns, 1000000U);
    EXPECT_EQ_U64(s.tools[0].hit_total_ns, 4000U);
    EXPECT_STREQ(s.tools[1].tool, "clang");
    EXPECT_EQ_U64(s.tools[1].calls, 2U);
    EXPECT_EQ_U64(s.tools[1].misses, 1U);
    EXPECT_EQ_U64(s.tools[1].uncacheable, 1U);
    EXPECT_EQ_U64(s.tools[1].miss_exec_ns, 2000000U);
    EXPECT_EQ_U64(s.tools[1].direct_exec_ns, 50000U);
    EXPECT_STREQ(s.tools[2].tool, "rustc");
    EXPECT_EQ_U64(s.tools[2].calls, 2U);
    EXPECT_EQ_U64(s.tools[2].uncacheable, 1U);
    EXPECT_EQ_U64(s.tools[2].failed, 1U);
    EXPECT_EQ_U64(s.tools[2].direct_exec_ns, 70000U);

    /* Shared time-saved helper: hits=3, avg miss=1.5ms, hit time=4us. */
    uint64_t saved = fci_report_estimated_time_saved_ns(&s);
    EXPECT_EQ_U64(saved, 4496000U);

    char *prom = NULL;
    size_t plen = 0U;
    EXPECT_EQ_U64(fci_metrics_render(&s, NULL, "statcache", FCI_METRICS_PROMETHEUS,
                                     &prom, &plen, &err), FCI_OK);
    EXPECT_TRUE(prom != NULL &&
                strstr(prom, "fastci_cache_time_saved_ns_total{cache_dir=\"statcache\"} 4496000\n") != NULL);
    free(prom);

    fci_ccache_summary_t edge;
    memset(&edge, 0, sizeof(edge));
    EXPECT_EQ_U64(fci_report_estimated_time_saved_ns(NULL), 0U);
    EXPECT_EQ_U64(fci_report_estimated_time_saved_ns(&edge), 0U);
    edge.hits = 1U;
    edge.miss_exec_ns = 100U;
    EXPECT_EQ_U64(fci_report_estimated_time_saved_ns(&edge), 0U); /* no misses */
    edge.misses = 1U;
    edge.hit_total_ns = 150U;
    EXPECT_EQ_U64(fci_report_estimated_time_saved_ns(&edge), 0U); /* clamped */
    edge.hit_total_ns = 40U;
    EXPECT_EQ_U64(fci_report_estimated_time_saved_ns(&edge), 60U);
    edge.miss_exec_ns = UINT64_MAX;
    edge.misses = 1U;
    edge.hits = 2U;
    edge.hit_total_ns = 0U;
    EXPECT_EQ_U64(fci_report_estimated_time_saved_ns(&edge), UINT64_MAX); /* saturates */

    fci_report_snapshot_t snap;
    EXPECT_EQ_U64(fci_report_collect(cache, 10U, &snap, &err), FCI_OK);
    EXPECT_EQ_U64(snap.estimated_time_saved_ns, 4496000U);
    EXPECT_EQ_U64(snap.total_exec_ns, 3120000U);
    EXPECT_EQ_U64(snap.stats.tool_count, 3U);
    EXPECT_EQ_U64(snap.entries_total, 0U);
    EXPECT_EQ_U64(snap.bytes_total, 0U);
    EXPECT_EQ_U64(snap.near_hits_total, 0U);
    fci_report_snapshot_free(&snap);

    (void)fci_remove_tree(root, NULL);
}
void test_report_heaviest_entries(void) {
    char root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    report_test_root(root, sizeof(root), "report_heavy");
    EXPECT_TRUE(root[0] != '\0');
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(cache, &err), FCI_OK);

    char ka[65], kb[65], kc[65], kd[65], ke[65], kf[65], kg[65];
    report_test_key(ka, 'a');
    report_test_key(kb, 'b');
    report_test_key(kc, 'c');
    report_test_key(kd, 'd');
    report_test_key(ke, 'e');
    report_test_key(kf, 'f');
    report_test_key(kg, 'g');
    char rel[256];

    /* Archive a: 100B object + 20B meta = 120B. */
    (void)snprintf(rel, sizeof(rel), "meta/aa/%s.json", ka);
    EXPECT_TRUE(report_test_cache_file(cache, rel, 20U, 'm'));
    (void)snprintf(rel, sizeof(rel), "objects/aa/%s.slz", ka);
    EXPECT_TRUE(report_test_cache_file(cache, rel, 100U, 'o'));
    /* Meta-only archive g: 5B meta, missing object tolerated. */
    (void)snprintf(rel, sizeof(rel), "meta/gg/%s.json", kg);
    EXPECT_TRUE(report_test_cache_file(cache, rel, 5U, 'm'));
    /* Orphan object f: skipped (no matching meta). */
    (void)snprintf(rel, sizeof(rel), "objects/ff/%s.slz", kf);
    EXPECT_TRUE(report_test_cache_file(cache, rel, 999U, 'o'));
    /* Blobs: 150B b/d tie (key asc), 10B e. */
    (void)snprintf(rel, sizeof(rel), "blobs/bb/%s.blob", kb);
    EXPECT_TRUE(report_test_cache_file(cache, rel, 150U, 'b'));
    (void)snprintf(rel, sizeof(rel), "blobs/dd/%s.blob", kd);
    EXPECT_TRUE(report_test_cache_file(cache, rel, 150U, 'd'));
    (void)snprintf(rel, sizeof(rel), "blobs/ee/%s.blob", ke);
    EXPECT_TRUE(report_test_cache_file(cache, rel, 10U, 'e'));
    /* Corrupt manifest c (counted for size, skipped/reported invalid near-hit). */
    (void)snprintf(rel, sizeof(rel), "manifests/cc/%s.man", kc);
    EXPECT_TRUE(report_test_cache_file(cache, rel, 90U, 'X'));
    /* Stale staging names and unrelated extensions are skipped. */
    EXPECT_TRUE(report_test_cache_file(cache, "blobs/aa/stale.tmp.1.blob", 500U, 's'));
    EXPECT_TRUE(report_test_cache_file(cache, "blobs/aa/x.part", 500U, 'p'));
    EXPECT_TRUE(report_test_cache_file(cache, "blobs/aa/readme.txt", 500U, 't'));

    fci_report_snapshot_t snap;
    EXPECT_EQ_U64(fci_report_collect(cache, 3U, &snap, &err), FCI_OK);
    EXPECT_EQ_U64(snap.entries_total, 6U);
    EXPECT_EQ_U64(snap.bytes_total, 525U);
    EXPECT_EQ_U64(snap.archive_entries, 2U);
    EXPECT_EQ_U64(snap.blob_entries, 3U);
    EXPECT_EQ_U64(snap.manifest_entries, 1U);
    EXPECT_EQ_U64(snap.entry_count, 3U);
    EXPECT_EQ_U64(snap.manifests_invalid, 1U);
    EXPECT_EQ_U64(snap.manifests_scanned, 0U);
    EXPECT_EQ_U64(snap.near_hit_count, 0U);
    EXPECT_TRUE(!snap.entries_truncated);
    EXPECT_STREQ(snap.entries[0].type, "blob");
    EXPECT_STREQ(snap.entries[0].key, kb);
    EXPECT_EQ_U64(snap.entries[0].size_bytes, 150U);
    EXPECT_EQ_U64(snap.entries[0].meta_bytes, 0U);
    EXPECT_STREQ(snap.entries[1].type, "blob");
    EXPECT_STREQ(snap.entries[1].key, kd);
    EXPECT_EQ_U64(snap.entries[1].size_bytes, 150U);
    EXPECT_STREQ(snap.entries[2].type, "archive");
    EXPECT_STREQ(snap.entries[2].key, ka);
    EXPECT_EQ_U64(snap.entries[2].size_bytes, 120U);
    EXPECT_EQ_U64(snap.entries[2].meta_bytes, 20U);
    fci_report_snapshot_free(&snap);

    EXPECT_EQ_U64(fci_report_collect(cache, 6U, &snap, &err), FCI_OK);
    EXPECT_EQ_U64(snap.entry_count, 6U);
    static const char *const exp_type[6] = {
        "blob", "blob", "archive", "manifest", "blob", "archive"
    };
    static const char exp_keys[6] = {'b', 'd', 'a', 'c', 'e', 'g'};
    static const uint64_t exp_size[6] = {150U, 150U, 120U, 90U, 10U, 5U};
    static const uint64_t exp_meta[6] = {0U, 0U, 20U, 0U, 0U, 5U};
    for (size_t i = 0U; i < 6U; ++i) {
        char expect_key[65];
        report_test_key(expect_key, exp_keys[i]);
        EXPECT_STREQ(snap.entries[i].type, exp_type[i]);
        EXPECT_STREQ(snap.entries[i].key, expect_key);
        EXPECT_EQ_U64(snap.entries[i].size_bytes, exp_size[i]);
        EXPECT_EQ_U64(snap.entries[i].meta_bytes, exp_meta[i]);
    }
    fci_report_snapshot_free(&snap);

    EXPECT_EQ_U64(fci_report_collect(cache, 1U, &snap, &err), FCI_OK);
    EXPECT_EQ_U64(snap.entry_count, 1U);
    EXPECT_STREQ(snap.entries[0].key, kb);
    fci_report_snapshot_free(&snap);

#if !defined(FCI_OS_WINDOWS)
    /* Symlinked files inside the cache must never be followed or counted. */
    {
        char outside[FCI_MAX_PATH], linkdir[FCI_MAX_PATH], linkpath[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(outside, sizeof(outside), root, "outside.bin"), FCI_OK);
        EXPECT_TRUE(report_test_write_bytes(outside, 1000U, 'z'));
        EXPECT_EQ_U64(fci_path_join(linkdir, sizeof(linkdir), cache, "blobs/bb"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(linkdir, &err), FCI_OK);
        int ln = snprintf(linkpath, sizeof(linkpath), "%s/external.blob", linkdir);
        EXPECT_TRUE(ln > 0 && (size_t)ln < sizeof(linkpath));
        EXPECT_EQ_U64((uint64_t)symlink(outside, linkpath), 0U);
        EXPECT_EQ_U64(fci_report_collect(cache, 10U, &snap, &err), FCI_OK);
        EXPECT_EQ_U64(snap.entries_total, 6U);
        EXPECT_EQ_U64(snap.bytes_total, 525U);
        for (size_t i = 0U; i < snap.entry_count; ++i) {
            EXPECT_TRUE(strcmp(snap.entries[i].key, "external") != 0);
        }
        fci_report_snapshot_free(&snap);
    }
#endif

    /* Invalid options are rejected without creating state. */
    memset(&snap, 0, sizeof(snap));
    EXPECT_EQ_U64(fci_report_collect(cache, 0U, &snap, &err), FCI_ERR_INVAL);
    EXPECT_EQ_U64(fci_report_collect(cache, FCI_REPORT_MAX_TOP + 1U, &snap, &err),
                  FCI_ERR_INVAL);
    EXPECT_EQ_U64(fci_report_collect(cache, 1U, NULL, &err), FCI_ERR_INVAL);
    EXPECT_EQ_U64(fci_report_collect_with_threshold(cache, 1U, 101U, &snap, &err),
                  FCI_ERR_INVAL);

    (void)fci_remove_tree(root, NULL);
}
void test_report_near_hits(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    report_test_root(root, sizeof(root), "report_near");
    EXPECT_TRUE(root[0] != '\0');
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(ws, &err), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cache, &err), FCI_OK);

    const char *ca = "alpha-v1", *cb = "beta-v1", *cc = "gamma-v1", *cd = "delta-v1";
    char fa[FCI_MAX_PATH], fb[FCI_MAX_PATH], fc[FCI_MAX_PATH], fd[FCI_MAX_PATH];
    char fmiss[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(fa, sizeof(fa), ws, "a.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fb, sizeof(fb), ws, "b.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fc, sizeof(fc), ws, "c.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fd, sizeof(fd), ws, "d.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fmiss, sizeof(fmiss), ws, "missing.h"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(fa, ca, strlen(ca), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(fb, cb, strlen(cb), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(fc, cc, strlen(cc), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(fd, cd, strlen(cd), 0644U, &err), FCI_OK);
    report_test_norm(fa);
    report_test_norm(fb);
    report_test_norm(fc);
    report_test_norm(fd);
    report_test_norm(fmiss);

    fci_digest_t da, db, dc, dd, old_b, old_c, old_a;
    fci_blake3(ca, strlen(ca), &da);
    fci_blake3(cb, strlen(cb), &db);
    fci_blake3(cc, strlen(cc), &dc);
    fci_blake3(cd, strlen(cd), &dd);
    fci_blake3("beta-old", 8U, &old_b);
    fci_blake3("gamma-old", 9U, &old_c);
    fci_blake3("alpha-old", 9U, &old_a);

    char k1[65], k2[65], k3[65], k4[65], k5[65], k6[65], k7[65], k8[65];
    report_test_key(k1, '1');
    report_test_key(k2, '2');
    report_test_key(k3, '3');
    report_test_key(k4, '4');
    report_test_key(k5, '5');
    report_test_key(k6, '6');
    report_test_key(k7, '7');
    report_test_key(k8, '8');

    /* M1: 1/2 unchanged (50%) -> near-hit. */
    {
        const char *paths[2] = {fa, fb};
        const fci_digest_t digs[2] = {da, old_b};
        EXPECT_TRUE(report_test_write_manifest(cache, k1, paths, digs, 2U));
    }
    /* M2: 1/3 unchanged (33.3%) -> only with threshold <= 33. */
    {
        const char *paths[3] = {fa, fb, fc};
        const fci_digest_t digs[3] = {da, old_b, old_c};
        EXPECT_TRUE(report_test_write_manifest(cache, k2, paths, digs, 3U));
    }
    /* M3: exact match -> not a near-hit. */
    {
        const char *paths[2] = {fa, fb};
        const fci_digest_t digs[2] = {da, db};
        EXPECT_TRUE(report_test_write_manifest(cache, k3, paths, digs, 2U));
    }
    /* M4: all inputs changed -> not a near-hit even at threshold 0. */
    {
        const char *paths[2] = {fa, fb};
        const fci_digest_t digs[2] = {old_a, old_b};
        EXPECT_TRUE(report_test_write_manifest(cache, k4, paths, digs, 2U));
    }
    /* M5: 1/2 unchanged, 1 missing -> near-hit with missing count. */
    {
        const char *paths[2] = {fa, fmiss};
        const fci_digest_t digs[2] = {da, da};
        EXPECT_TRUE(report_test_write_manifest(cache, k5, paths, digs, 2U));
    }
    /* M6: valid manifest with a flipped byte -> CRC mismatch (invalid). */
    {
        const char *paths[1] = {fa};
        const fci_digest_t digs[1] = {da};
        EXPECT_TRUE(report_test_write_manifest(cache, k6, paths, digs, 1U));
        char mp[FCI_MAX_PATH];
        EXPECT_TRUE(report_test_manifest_path(cache, k6, mp, sizeof(mp)));
        uint8_t *buf = NULL;
        size_t len = 0U;
        EXPECT_EQ_U64(fci_read_file(mp, 1024U * 1024U, &buf, &len, &err), FCI_OK);
        EXPECT_TRUE(buf != NULL && len > 100U);
        buf[len - 1U] ^= 0xFFU;
        EXPECT_EQ_U64(fci_write_file_atomic(mp, buf, len, 0644U, &err), FCI_OK);
        free(buf);
    }
    /* M7: garbage manifest file (invalid). */
    {
        EXPECT_TRUE(report_test_cache_file(cache, "manifests/77/garbage.man", 13U, 'g'));
    }
    /* M8: 2/4 unchanged (50%) -> near-hit. */
    {
        const char *paths[4] = {fa, fb, fc, fd};
        const fci_digest_t digs[4] = {da, old_b, old_c, dd};
        EXPECT_TRUE(report_test_write_manifest(cache, k8, paths, digs, 4U));
    }

    fci_report_snapshot_t snap;
    EXPECT_EQ_U64(fci_report_collect(cache, 10U, &snap, &err), FCI_OK);
    EXPECT_EQ_U64(snap.manifests_scanned, 6U);
    EXPECT_EQ_U64(snap.manifests_invalid, 2U);
    EXPECT_EQ_U64(snap.near_hits_total, 3U);
    EXPECT_EQ_U64(snap.near_hit_count, 3U);
    EXPECT_EQ_U64(snap.entries_total, 8U);
    EXPECT_EQ_U64(snap.manifest_entries, 8U);
    EXPECT_EQ_U64(snap.near_threshold_pct, 50U);
    EXPECT_STREQ(snap.near_hits[0].key, k1);
    EXPECT_EQ_U64(snap.near_hits[0].inputs_total, 2U);
    EXPECT_EQ_U64(snap.near_hits[0].inputs_unchanged, 1U);
    EXPECT_EQ_U64(snap.near_hits[0].inputs_changed, 1U);
    EXPECT_EQ_U64(snap.near_hits[0].inputs_missing, 0U);
    EXPECT_STREQ(snap.near_hits[0].changed_path, fb);
    EXPECT_TRUE(snap.near_hits[0].similarity > 0.499 && snap.near_hits[0].similarity < 0.501);
    EXPECT_STREQ(snap.near_hits[1].key, k5);
    EXPECT_EQ_U64(snap.near_hits[1].inputs_changed, 0U);
    EXPECT_EQ_U64(snap.near_hits[1].inputs_missing, 1U);
    EXPECT_STREQ(snap.near_hits[1].changed_path, fmiss);
    EXPECT_STREQ(snap.near_hits[2].key, k8);
    EXPECT_EQ_U64(snap.near_hits[2].inputs_total, 4U);
    EXPECT_EQ_U64(snap.near_hits[2].inputs_unchanged, 2U);
    EXPECT_EQ_U64(snap.near_hits[2].inputs_changed, 2U);
    EXPECT_STREQ(snap.near_hits[2].changed_path, fb);
    fci_report_snapshot_free(&snap);

    /* --top bounds stored near-hits but not detected total. */
    EXPECT_EQ_U64(fci_report_collect(cache, 2U, &snap, &err), FCI_OK);
    EXPECT_EQ_U64(snap.near_hits_total, 3U);
    EXPECT_EQ_U64(snap.near_hit_count, 2U);
    EXPECT_STREQ(snap.near_hits[0].key, k1);
    EXPECT_STREQ(snap.near_hits[1].key, k5);
    fci_report_snapshot_free(&snap);

    /* Threshold boundary: 1/3 = 33.3% passes at 33, fails at 34. */
    EXPECT_EQ_U64(fci_report_collect_with_threshold(cache, 10U, 33U, &snap, &err), FCI_OK);
    EXPECT_EQ_U64(snap.near_hits_total, 4U);
    EXPECT_EQ_U64(snap.near_hit_count, 4U);
    EXPECT_STREQ(snap.near_hits[0].key, k1);
    EXPECT_STREQ(snap.near_hits[1].key, k5);
    EXPECT_STREQ(snap.near_hits[2].key, k8);
    EXPECT_STREQ(snap.near_hits[3].key, k2);
    EXPECT_EQ_U64(snap.near_hits[3].inputs_total, 3U);
    EXPECT_EQ_U64(snap.near_hits[3].inputs_unchanged, 1U);
    EXPECT_EQ_U64(snap.near_hits[3].inputs_changed, 2U);
    EXPECT_STREQ(snap.near_hits[3].changed_path, fb);
    EXPECT_TRUE(snap.near_hits[3].similarity > 0.333 && snap.near_hits[3].similarity < 0.334);
    fci_report_snapshot_free(&snap);

    EXPECT_EQ_U64(fci_report_collect_with_threshold(cache, 10U, 34U, &snap, &err), FCI_OK);
    EXPECT_EQ_U64(snap.near_hits_total, 3U);
    EXPECT_EQ_U64(snap.near_hit_count, 3U);
    fci_report_snapshot_free(&snap);

    /* Threshold 0 still requires at least one unchanged input. */
    EXPECT_EQ_U64(fci_report_collect_with_threshold(cache, 10U, 0U, &snap, &err), FCI_OK);
    EXPECT_EQ_U64(snap.near_hits_total, 4U);
    fci_report_snapshot_free(&snap);

    /* Threshold 100 requires all inputs unchanged, which is excluded as an exact hit. */
    EXPECT_EQ_U64(fci_report_collect_with_threshold(cache, 10U, 100U, &snap, &err), FCI_OK);
    EXPECT_EQ_U64(snap.near_hits_total, 0U);
    EXPECT_EQ_U64(snap.near_hit_count, 0U);
    fci_report_snapshot_free(&snap);

    EXPECT_EQ_U64(fci_report_collect_with_threshold(cache, 10U, 101U, &snap, &err),
                  FCI_ERR_INVAL);

    (void)fci_remove_tree(root, NULL);
}
void test_report_render_json_and_text(void) {
    char cache_dir[] = "cache \"q\" \\ dir\nline";
    char reason[] = "bad \"reason\"\n\x01";
    char toolname[] = "g\"cc";
    char key0[] = "k\"1\\";
    char key1[] = "blob\tkey";
    char nkey[] = "n\"1";
    char npath[] = "p\t\"x\\y";

    fci_report_entry_t entries[2];
    memset(entries, 0, sizeof(entries));
    entries[0].type = (char *)"archive";
    entries[0].key = key0;
    entries[0].size_bytes = 120U;
    entries[0].meta_bytes = 20U;
    entries[1].type = (char *)"blob";
    entries[1].key = key1;
    entries[1].size_bytes = 80U;
    entries[1].meta_bytes = 0U;

    fci_report_near_hit_t near_items[1];
    memset(near_items, 0, sizeof(near_items));
    near_items[0].key = nkey;
    near_items[0].changed_path = npath;
    near_items[0].inputs_total = 3U;
    near_items[0].inputs_unchanged = 2U;
    near_items[0].inputs_changed = 1U;
    near_items[0].inputs_missing = 0U;
    near_items[0].similarity = 2.0 / 3.0;

    fci_report_snapshot_t snap;
    memset(&snap, 0, sizeof(snap));
    snap.cache_dir = cache_dir;
    snap.stats.calls = 4U;
    snap.stats.hits = 1U;
    snap.stats.remote_hits = 1U;
    snap.stats.misses = 1U;
    snap.stats.uncacheable = 1U;
    snap.stats.failed = 0U;
    snap.stats.miss_exec_ns = 1000000U;
    snap.stats.hit_total_ns = 1000U;
    snap.stats.direct_exec_ns = 500000U;
    memcpy(snap.stats.top_reasons[0], reason, strlen(reason) + 1U);
    snap.stats.top_reason_counts[0] = 1U;
    snap.stats.top_reason_count = 1U;
    memcpy(snap.stats.tools[0].tool, toolname, strlen(toolname) + 1U);
    snap.stats.tools[0].calls = 4U;
    snap.stats.tools[0].hits = 1U;
    snap.stats.tools[0].remote_hits = 1U;
    snap.stats.tools[0].misses = 1U;
    snap.stats.tools[0].uncacheable = 1U;
    snap.stats.tools[0].failed = 0U;
    snap.stats.tool_count = 1U;
    snap.estimated_time_saved_ns = 1999000U;
    snap.total_exec_ns = 1500000U;
    snap.entries = entries;
    snap.entry_count = 2U;
    snap.entries_total = 5U;
    snap.bytes_total = 999U;
    snap.archive_entries = 1U;
    snap.blob_entries = 1U;
    snap.manifest_entries = 3U;
    snap.entries_truncated = true;
    snap.near_hits = near_items;
    snap.near_hit_count = 1U;
    snap.near_hits_total = 4U;
    snap.manifests_scanned = 5U;
    snap.manifests_invalid = 2U;
    snap.near_scan_truncated = true;
    snap.near_threshold_pct = 50U;
    snap.top_n = 10U;

    fci_err_t err;
    fci_err_clear(&err);
    char *json = NULL;
    size_t jlen = 0U;
    EXPECT_EQ_U64(fci_report_render_json(&snap, &json, &jlen, &err), FCI_OK);
    EXPECT_TRUE(json != NULL && jlen > 0U && strlen(json) == jlen);
    EXPECT_TRUE(json[jlen - 1U] == '\n');
    for (size_t i = 0U; i + 1U < jlen; ++i) {
        unsigned char c = (unsigned char)json[i];
        EXPECT_TRUE(c >= 0x20U && c != '\r');
    }
    EXPECT_TRUE(strstr(json, "\\u0001") != NULL);
    EXPECT_TRUE(strstr(json, "bad \\\"reason\\\"\\n\\u0001") != NULL);
    EXPECT_TRUE(strstr(json, "k\\\"1\\\\") != NULL);

    JsonArena *ja = json_arena_create(NULL, 128U * 1024U);
    EXPECT_TRUE(ja != NULL);
    JsonValue *root = NULL;
    EXPECT_TRUE(report_test_parse_json(ja, json, jlen, &root));
    free(json);
    EXPECT_TRUE(metrics_test_json_string_eq(json_path(root, "cache_dir", NULL),
                                            cache_dir));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "stats.calls", NULL), 4U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "stats.local_hits", NULL), 1U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "stats.remote_hits", NULL), 1U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "stats.misses", NULL), 1U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "stats.uncacheable", NULL), 1U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "stats.failed", NULL), 0U));
    EXPECT_TRUE(report_test_json_num(json_path(root, "stats.hit_rate", NULL),
                                     0.6667, 0.0002));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "stats.miss_exec_ns", NULL),
                                     1000000U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "stats.direct_exec_ns", NULL),
                                     500000U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "stats.hit_time_ns", NULL),
                                     1000U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "stats.total_exec_ns", NULL),
                                     1500000U));
    EXPECT_TRUE(report_test_json_u64(
        json_path(root, "stats.estimated_time_saved_ns", NULL), 1999000U));
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(root, "stats.uncacheable_reasons[0].reason", NULL), reason));
    EXPECT_TRUE(report_test_json_u64(
        json_path(root, "stats.uncacheable_reasons[0].count", NULL), 1U));
    EXPECT_TRUE(metrics_test_json_string_eq(json_path(root, "stats.tools[0].tool", NULL),
                                            toolname));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "stats.tools[0].calls", NULL), 4U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "stats.tools[0].local_hits", NULL), 1U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "stats.tools[0].remote_hits", NULL), 1U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "stats.tools[0].misses", NULL), 1U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "stats.tools[0].uncacheable", NULL), 1U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "stats.tools[0].failed", NULL), 0U));
    EXPECT_TRUE(report_test_json_num(json_path(root, "stats.tools[0].hit_rate", NULL),
                                     0.6667, 0.0002));

    EXPECT_TRUE(report_test_json_u64(json_path(root, "cache.entries_total", NULL), 5U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "cache.bytes_total", NULL), 999U));
    EXPECT_TRUE(report_test_json_bool(json_path(root, "cache.entries_truncated", NULL), true));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "cache.archives", NULL), 1U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "cache.blobs", NULL), 1U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "cache.manifests", NULL), 3U));
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(root, "cache.top_entries[0].type", NULL), "archive"));
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(root, "cache.top_entries[0].key", NULL), key0));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "cache.top_entries[0].size_bytes", NULL),
                                     120U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "cache.top_entries[0].meta_bytes", NULL),
                                     20U));
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(root, "cache.top_entries[1].type", NULL), "blob"));
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(root, "cache.top_entries[1].key", NULL), key1));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "cache.top_entries[1].size_bytes", NULL),
                                     80U));

    EXPECT_TRUE(report_test_json_u64(json_path(root, "near_hits.threshold_pct", NULL), 50U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "near_hits.manifests_scanned", NULL), 5U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "near_hits.manifests_invalid", NULL), 2U));
    EXPECT_TRUE(report_test_json_bool(json_path(root, "near_hits.truncated", NULL), true));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "near_hits.total", NULL), 4U));
    EXPECT_TRUE(metrics_test_json_string_eq(json_path(root, "near_hits.items[0].key", NULL),
                                            nkey));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "near_hits.items[0].inputs_total", NULL), 3U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "near_hits.items[0].inputs_unchanged", NULL), 2U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "near_hits.items[0].inputs_changed", NULL), 1U));
    EXPECT_TRUE(report_test_json_u64(json_path(root, "near_hits.items[0].inputs_missing", NULL), 0U));
    EXPECT_TRUE(report_test_json_num(json_path(root, "near_hits.items[0].similarity", NULL),
                                     0.6667, 0.0002));
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(root, "near_hits.items[0].changed_path", NULL), npath));
    json_arena_destroy(ja);

    char *text = NULL;
    size_t tlen = 0U;
    EXPECT_EQ_U64(fci_report_render_text(&snap, &text, &tlen, &err), FCI_OK);
    EXPECT_TRUE(text != NULL && tlen > 0U && strlen(text) == tlen);
    EXPECT_TRUE(text[tlen - 1U] == '\n');
    EXPECT_TRUE(strstr(text, "Compiler cache (hit/miss breakdown)") != NULL);
    EXPECT_TRUE(strstr(text, "calls: 4") != NULL);
    EXPECT_TRUE(strstr(text, "local hits: 1") != NULL);
    EXPECT_TRUE(strstr(text, "remote hits: 1") != NULL);
    EXPECT_TRUE(strstr(text, "hit rate: 66.67%") != NULL);
    EXPECT_TRUE(strstr(text, "estimated time saved: 1.999 ms") != NULL);
    EXPECT_TRUE(strstr(text, "per-tool breakdown:") != NULL);
    EXPECT_TRUE(strstr(text, toolname) != NULL);
    EXPECT_TRUE(strstr(text, "Heaviest cache entries (top 2 of 5, 999 bytes total; "
                             "1 archives, 1 blobs, 3 manifests)") != NULL);
    EXPECT_TRUE(strstr(text, "archive k\"1\\ 120 bytes (meta 20 bytes)") != NULL);
    EXPECT_TRUE(strstr(text, "scan capped") != NULL);
    EXPECT_TRUE(strstr(text, "Near-hits (>= 50% unchanged inputs; showing 1 of 4; "
                             "scanned 5 manifests, 2 invalid)") != NULL);
    EXPECT_TRUE(strstr(text, "n\"1 similarity 66.67% (2/3 unchanged, 1 changed, 0 missing)") != NULL);
    EXPECT_TRUE(strstr(text, "changed: p\t\"x\\y") != NULL);
    EXPECT_TRUE(strstr(text, "near-hit scan truncated") != NULL);
    free(text);

    /* Empty snapshot renders zeros and empty arrays. */
    fci_report_snapshot_t empty;
    memset(&empty, 0, sizeof(empty));
    empty.cache_dir = (char *)"none";
    empty.near_threshold_pct = FCI_REPORT_NEAR_DEFAULT_PCT;
    json = NULL;
    jlen = 0U;
    EXPECT_EQ_U64(fci_report_render_json(&empty, &json, &jlen, &err), FCI_OK);
    EXPECT_TRUE(json != NULL && jlen > 0U && json[jlen - 1U] == '\n');
    ja = json_arena_create(NULL, 64U * 1024U);
    EXPECT_TRUE(ja != NULL);
    root = NULL;
    EXPECT_TRUE(report_test_parse_json(ja, json, jlen, &root));
    free(json);
    EXPECT_TRUE(report_test_json_u64(json_path(root, "stats.calls", NULL), 0U));
    uint32_t arrn = 99U;
    EXPECT_EQ_U64(json_get_arr_len(json_path(root, "stats.tools", NULL), &arrn), JSON_OK);
    EXPECT_EQ_U64(arrn, 0U);
    arrn = 99U;
    EXPECT_EQ_U64(json_get_arr_len(json_path(root, "cache.top_entries", NULL), &arrn), JSON_OK);
    EXPECT_EQ_U64(arrn, 0U);
    arrn = 99U;
    EXPECT_EQ_U64(json_get_arr_len(json_path(root, "near_hits.items", NULL), &arrn), JSON_OK);
    EXPECT_EQ_U64(arrn, 0U);
    json_arena_destroy(ja);
    text = NULL;
    tlen = 0U;
    EXPECT_EQ_U64(fci_report_render_text(&empty, &text, &tlen, &err), FCI_OK);
    EXPECT_TRUE(text != NULL &&
                strstr(text, "Compiler cache (hit/miss breakdown)") != NULL &&
                strstr(text, "Heaviest cache entries") != NULL &&
                strstr(text, "Near-hits") != NULL &&
                strstr(text, "(none)") != NULL);
    free(text);

    /* Invalid renderer arguments. */
    EXPECT_EQ_U64(fci_report_render_json(NULL, &json, &jlen, &err), FCI_ERR_INVAL);
    EXPECT_EQ_U64(fci_report_render_text(&snap, NULL, &tlen, &err), FCI_ERR_INVAL);
    EXPECT_EQ_U64(fci_report_render_json(&snap, &json, NULL, &err), FCI_ERR_INVAL);
}
void test_report_cli(void) {
#if defined(FASTCI_TEST_BIN)
    char root[FCI_MAX_PATH], missing[FCI_MAX_PATH];
    report_test_root(root, sizeof(root), "report_cli");
    EXPECT_TRUE(root[0] != '\0');
    EXPECT_EQ_U64(fci_path_join(missing, sizeof(missing), root, "no-such-cache"), FCI_OK);
    fci_err_t err;
    fci_err_clear(&err);
    fci_proc_result_t res;

    /* Missing cache dir: zeros/empty arrays, exit 0, directory not created. */
    const char *margv[5] = {FASTCI_TEST_BIN, "report", "--cache-dir", missing, "--json"};
    EXPECT_TRUE(metrics_test_run_cli(margv, 5U, &res, &err));
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    EXPECT_TRUE(res.stdout_buf != NULL && res.stdout_len > 0U);
    EXPECT_TRUE(res.stdout_buf[res.stdout_len - 1U] == '\n');
    for (size_t i = 0U; i + 1U < res.stdout_len; ++i) {
        EXPECT_TRUE((unsigned char)res.stdout_buf[i] >= 0x20U &&
                    res.stdout_buf[i] != '\r');
    }
    EXPECT_TRUE(!fci_file_exists(missing) && !fci_is_dir(missing));
    JsonArena *ja = json_arena_create(NULL, 64U * 1024U);
    EXPECT_TRUE(ja != NULL);
    JsonValue *rootv = NULL;
    EXPECT_TRUE(report_test_parse_json(ja, res.stdout_buf, res.stdout_len, &rootv));
    EXPECT_TRUE(metrics_test_json_string_eq(json_path(rootv, "cache_dir", NULL), missing));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "stats.calls", NULL), 0U));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "stats.local_hits", NULL), 0U));
    EXPECT_TRUE(report_test_json_num(json_path(rootv, "stats.hit_rate", NULL), 0.0, 0.0001));
    uint32_t arrn = 99U;
    EXPECT_EQ_U64(json_get_arr_len(json_path(rootv, "stats.tools", NULL), &arrn), JSON_OK);
    EXPECT_EQ_U64(arrn, 0U);
    arrn = 99U;
    EXPECT_EQ_U64(json_get_arr_len(json_path(rootv, "cache.top_entries", NULL), &arrn), JSON_OK);
    EXPECT_EQ_U64(arrn, 0U);
    arrn = 99U;
    EXPECT_EQ_U64(json_get_arr_len(json_path(rootv, "near_hits.items", NULL), &arrn), JSON_OK);
    EXPECT_EQ_U64(arrn, 0U);
    json_arena_destroy(ja);
    fci_proc_result_free(&res);

    const char *thargv[4] = {FASTCI_TEST_BIN, "report", "--cache-dir", missing};
    EXPECT_TRUE(metrics_test_run_cli(thargv, 4U, &res, &err));
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    EXPECT_TRUE(res.stdout_buf != NULL &&
                strstr(res.stdout_buf, "Compiler cache (hit/miss breakdown)") != NULL &&
                strstr(res.stdout_buf, "Heaviest cache entries") != NULL &&
                strstr(res.stdout_buf, "Near-hits") != NULL &&
                strstr(res.stdout_buf, "(none)") != NULL &&
                strchr(res.stdout_buf, '\r') == NULL);
    fci_proc_result_free(&res);

    /* Populated cache: stats.log + archive + blobs + one near-hit manifest. */
    char cache[FCI_MAX_PATH], ws[FCI_MAX_PATH], slog[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(slog, sizeof(slog), cache, "stats.log"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cache, &err), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(ws, &err), FCI_OK);
    const char *log_text =
        "v1\thit\tgcc\t100\t1000\t\n"
        "v1\thit\tgcc\t100\t2000\t\n"
        "v1\trhit\tgcc\t100\t3000\t\n"
        "v1\tmiss\tgcc\t1000000\t1100000\t\n"
        "v1\tmiss\tclang\t2000000\t2100000\t\n"
        "v1\tdirect\tclang\t50000\t60000\tunsupported\n"
        "v1\tfail\trustc\t10\t20\tboom\n";
    EXPECT_EQ_U64(fci_write_file_atomic(slog, log_text, strlen(log_text), 0644U, &err),
                  FCI_OK);

    char ka[65], kb[65], kc[65], kd[65];
    report_test_key(ka, 'a');
    report_test_key(kb, 'b');
    report_test_key(kc, 'c');
    report_test_key(kd, 'd');
    char rel[256];
    (void)snprintf(rel, sizeof(rel), "meta/cc/%s.json", kc);
    EXPECT_TRUE(report_test_cache_file(cache, rel, 10U, 'm'));
    (void)snprintf(rel, sizeof(rel), "objects/cc/%s.slz", kc);
    EXPECT_TRUE(report_test_cache_file(cache, rel, 100U, 'o'));
    (void)snprintf(rel, sizeof(rel), "blobs/aa/%s.blob", ka);
    EXPECT_TRUE(report_test_cache_file(cache, rel, 50U, 'a'));
    (void)snprintf(rel, sizeof(rel), "blobs/bb/%s.blob", kb);
    EXPECT_TRUE(report_test_cache_file(cache, rel, 20U, 'b'));

    char f1[FCI_MAX_PATH], f2[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(f1, sizeof(f1), ws, "f1.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f2, sizeof(f2), ws, "f2.h"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(f1, "one", 3U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(f2, "two", 3U, 0644U, &err), FCI_OK);
    report_test_norm(f1);
    report_test_norm(f2);
    fci_digest_t d1, d2old;
    fci_blake3("one", 3U, &d1);
    fci_blake3("two-old", 7U, &d2old);
    const char *mpaths[2] = {f1, f2};
    const fci_digest_t mdigs[2] = {d1, d2old};
    EXPECT_TRUE(report_test_write_manifest(cache, kd, mpaths, mdigs, 2U));
    char mpath[FCI_MAX_PATH];
    EXPECT_TRUE(report_test_manifest_path(cache, kd, mpath, sizeof(mpath)));
    fci_stat_t mst;
    memset(&mst, 0, sizeof(mst));
    EXPECT_EQ_U64(fci_stat(mpath, &mst), FCI_OK);
    EXPECT_TRUE(mst.exists && mst.size > 0U);
    uint64_t expect_bytes = 180U + mst.size;

    const char *jargv[7] = {FASTCI_TEST_BIN, "report", "--cache-dir", cache,
                            "--json", "--top", "2"};
    EXPECT_TRUE(metrics_test_run_cli(jargv, 7U, &res, &err));
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    EXPECT_TRUE(res.stdout_buf != NULL && res.stdout_len > 0U);
    EXPECT_TRUE(res.stdout_buf[res.stdout_len - 1U] == '\n');
    for (size_t i = 0U; i + 1U < res.stdout_len; ++i) {
        EXPECT_TRUE((unsigned char)res.stdout_buf[i] >= 0x20U &&
                    res.stdout_buf[i] != '\r');
    }
    ja = json_arena_create(NULL, 128U * 1024U);
    EXPECT_TRUE(ja != NULL);
    rootv = NULL;
    EXPECT_TRUE(report_test_parse_json(ja, res.stdout_buf, res.stdout_len, &rootv));
    EXPECT_TRUE(metrics_test_json_string_eq(json_path(rootv, "cache_dir", NULL), cache));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "stats.calls", NULL), 7U));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "stats.local_hits", NULL), 2U));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "stats.remote_hits", NULL), 1U));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "stats.misses", NULL), 2U));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "stats.uncacheable", NULL), 1U));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "stats.failed", NULL), 1U));
    EXPECT_TRUE(report_test_json_num(json_path(rootv, "stats.hit_rate", NULL), 0.6, 0.0002));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "stats.miss_exec_ns", NULL), 3000000U));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "stats.direct_exec_ns", NULL), 50000U));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "stats.hit_time_ns", NULL), 6000U));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "stats.total_exec_ns", NULL), 3050000U));
    EXPECT_TRUE(report_test_json_u64(
        json_path(rootv, "stats.estimated_time_saved_ns", NULL), 4494000U));
    EXPECT_TRUE(report_test_json_u64(
        json_path(rootv, "stats.uncacheable_reasons[0].count", NULL), 1U));
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(rootv, "stats.uncacheable_reasons[0].reason", NULL), "unsupported"));
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(rootv, "stats.tools[0].tool", NULL), "gcc"));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "stats.tools[0].calls", NULL), 4U));
    EXPECT_TRUE(report_test_json_num(
        json_path(rootv, "stats.tools[0].hit_rate", NULL), 0.75, 0.0002));
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(rootv, "stats.tools[1].tool", NULL), "clang"));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "stats.tools[1].uncacheable", NULL), 1U));
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(rootv, "stats.tools[2].tool", NULL), "rustc"));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "stats.tools[2].failed", NULL), 1U));

    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "cache.entries_total", NULL), 4U));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "cache.bytes_total", NULL),
                                     expect_bytes));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "cache.archives", NULL), 1U));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "cache.blobs", NULL), 2U));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "cache.manifests", NULL), 1U));
    arrn = 99U;
    EXPECT_EQ_U64(json_get_arr_len(json_path(rootv, "cache.top_entries", NULL), &arrn), JSON_OK);
    EXPECT_EQ_U64(arrn, 2U);
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(rootv, "cache.top_entries[0].type", NULL), "manifest"));
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(rootv, "cache.top_entries[0].key", NULL), kd));
    EXPECT_TRUE(report_test_json_u64(
        json_path(rootv, "cache.top_entries[0].size_bytes", NULL), mst.size));
    EXPECT_TRUE(report_test_json_u64(
        json_path(rootv, "cache.top_entries[0].meta_bytes", NULL), 0U));
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(rootv, "cache.top_entries[1].type", NULL), "archive"));
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(rootv, "cache.top_entries[1].key", NULL), kc));
    EXPECT_TRUE(report_test_json_u64(
        json_path(rootv, "cache.top_entries[1].size_bytes", NULL), 110U));
    EXPECT_TRUE(report_test_json_u64(
        json_path(rootv, "cache.top_entries[1].meta_bytes", NULL), 10U));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "near_hits.total", NULL), 1U));
    EXPECT_TRUE(report_test_json_u64(json_path(rootv, "near_hits.manifests_scanned", NULL), 1U));
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(rootv, "near_hits.items[0].key", NULL), kd));
    EXPECT_TRUE(report_test_json_u64(
        json_path(rootv, "near_hits.items[0].inputs_changed", NULL), 1U));
    EXPECT_TRUE(report_test_json_num(
        json_path(rootv, "near_hits.items[0].similarity", NULL), 0.5, 0.0002));
    EXPECT_TRUE(metrics_test_json_string_eq(
        json_path(rootv, "near_hits.items[0].changed_path", NULL), f2));
    json_arena_destroy(ja);
    fci_proc_result_free(&res);

    char cache_arg[FCI_MAX_PATH + 16U];
    int ca_n = snprintf(cache_arg, sizeof(cache_arg), "--cache-dir=%s", cache);
    EXPECT_TRUE(ca_n > 0 && (size_t)ca_n < sizeof(cache_arg));
    const char *hargv[4] = {FASTCI_TEST_BIN, "report", cache_arg, "--top=2"};
    EXPECT_TRUE(metrics_test_run_cli(hargv, 4U, &res, &err));
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    EXPECT_TRUE(res.stdout_buf != NULL);
    EXPECT_TRUE(strchr(res.stdout_buf, '\r') == NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, "Compiler cache (hit/miss breakdown)") != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, "calls: 7") != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, "local hits: 2") != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, "remote hits: 1") != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, "hit rate: 60.00%") != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, "estimated time saved: 4.494 ms") != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, "per-tool breakdown:") != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, "- gcc: calls=4") != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, "Heaviest cache entries (top 2 of 4,") != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, "manifest ") != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, kd) != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, "archive ") != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, kc) != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, "110 bytes (meta 10 bytes)") != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, "Near-hits (>= 50% unchanged inputs; showing 1 of 1;") != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, kd) != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, "similarity 50.00%") != NULL);
    EXPECT_TRUE(strstr(res.stdout_buf, f2) != NULL);
    fci_proc_result_free(&res);

    /* Invalid arguments return usage exit code 2. */
    const char *b1[3] = {FASTCI_TEST_BIN, "report", "--bogus"};
    report_test_cli_error(b1, 3U, "unknown option");
    const char *b2[3] = {FASTCI_TEST_BIN, "report", "--top"};
    report_test_cli_error(b2, 3U, "requires a value");
    const char *b3[4] = {FASTCI_TEST_BIN, "report", "--top", "0"};
    report_test_cli_error(b3, 4U, "invalid --top");
    const char *b4[4] = {FASTCI_TEST_BIN, "report", "--top", "abc"};
    report_test_cli_error(b4, 4U, "invalid --top");
    const char *b5[4] = {FASTCI_TEST_BIN, "report", "--top", "1001"};
    report_test_cli_error(b5, 4U, "invalid --top");
    const char *b6[3] = {FASTCI_TEST_BIN, "report", "--cache-dir"};
    report_test_cli_error(b6, 3U, "requires a directory");
    const char *b7[3] = {FASTCI_TEST_BIN, "report", "--cache-dir="};
    report_test_cli_error(b7, 3U, "requires a directory");
    const char *b8[3] = {FASTCI_TEST_BIN, "report", "positional"};
    report_test_cli_error(b8, 3U, "unknown option");

    const char *help[3] = {FASTCI_TEST_BIN, "report", "--help"};
    EXPECT_TRUE(metrics_test_run_cli(help, 3U, &res, &err));
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    EXPECT_TRUE(res.stdout_buf != NULL &&
                strstr(res.stdout_buf, "Usage: fastci report") != NULL &&
                strstr(res.stdout_buf, "--top") != NULL &&
                strstr(res.stdout_buf, "--json") != NULL);
    fci_proc_result_free(&res);
    const char *tophelp[2] = {FASTCI_TEST_BIN, "--help"};
    EXPECT_TRUE(metrics_test_run_cli(tophelp, 2U, &res, &err));
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    EXPECT_TRUE(res.stdout_buf != NULL && strstr(res.stdout_buf, "fastci report") != NULL);
    fci_proc_result_free(&res);

    (void)fci_remove_tree(root, NULL);
#endif
}
/* `fastci cache` must reject invalid/missing option values instead of silently
 * running GC with 0 MiB or clearing the default cache directory. */
void test_cache_cli_option_validation(void) {
#if defined(FASTCI_TEST_BIN)
    char root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_cachecli_%llu",
                   (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cache, 1U, &err), FCI_OK);
    fci_digest_t key;
    fci_blake3("cache-cli-keep-key", 19U, &key);
    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas, &key, "keep", 4U, &err), FCI_OK);
    EXPECT_TRUE(fci_cas_has_blob(&cas, &key));

    char *out_buf = NULL, *err_buf = NULL;
    size_t out_len = 0U, err_len = 0U;
    const char *argv_bad[7] = {FASTCI_TEST_BIN, "cache", "gc", "--cache-dir", cache,
                               "--max-mb", "abc"};
    int rc = init_test_cli(argv_bad, 7U, &out_buf, &out_len, &err_buf, &err_len);
    free(out_buf); free(err_buf);
    out_buf = NULL; err_buf = NULL;
    EXPECT_EQ_U64((uint64_t)(int64_t)rc, 2U);
    EXPECT_TRUE(fci_cas_has_blob(&cas, &key));

    const char *argv_missing[4] = {FASTCI_TEST_BIN, "cache", "clear", "--cache-dir"};
    rc = init_test_cli(argv_missing, 4U, &out_buf, &out_len, &err_buf, &err_len);
    free(out_buf); free(err_buf);
    out_buf = NULL; err_buf = NULL;
    EXPECT_EQ_U64((uint64_t)(int64_t)rc, 2U);
    EXPECT_TRUE(fci_cas_has_blob(&cas, &key));

    const char *argv_unknown[4] = {FASTCI_TEST_BIN, "cache", "stats", "--bogus"};
    rc = init_test_cli(argv_unknown, 4U, &out_buf, &out_len, &err_buf, &err_len);
    free(out_buf); free(err_buf);
    out_buf = NULL; err_buf = NULL;
    EXPECT_EQ_U64((uint64_t)(int64_t)rc, 2U);
    (void)fci_remove_tree(root, NULL);
#endif
}
