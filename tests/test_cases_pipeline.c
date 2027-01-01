/* FastCi - Test module: pipeline. */
#include "test_support.h"

/* ---- 5. ASM-accelerated C/C++ #include dep scanner ---- */
void test_dep_scanner(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_dep_%llu", (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);

    char p_main[FCI_MAX_PATH], p_a[FCI_MAX_PATH], p_b[FCI_MAX_PATH], p_inc[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(p_main, sizeof(p_main), root, "src/main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(p_a, sizeof(p_a), root, "inc/a.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(p_b, sizeof(p_b), root, "inc/b.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(p_inc, sizeof(p_inc), root, "inc"), FCI_OK);

    const char *src_main =
        "/* #include \"ghost.h\" */\n"
        "// #include \"ghost2.h\"\n"
        "#include <stdio.h>\n"
        "#include \"a.h\"\n"
        "int main(void) { return VAL_B; }\n";
    const char *hdr_a =
        "#ifndef A_H\n#define A_H\n#include \"b.h\"\n#endif\n";
    const char *hdr_b =
        "#ifndef B_H\n#define B_H\n#include \"a.h\"\n#define VAL_B 42\n#endif\n";

    EXPECT_EQ_U64(fci_write_file_atomic(p_main, src_main, strlen(src_main), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(p_a, hdr_a, strlen(hdr_a), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(p_b, hdr_b, strlen(hdr_b), 0644U, &err), FCI_OK);

    const char *entries[1] = {"src/main.c"};
    const char *idirs[1]   = {"inc"};

    fci_dep_scan_result_t r1, r2;
    EXPECT_EQ_U64(fci_dep_scan_c(root, entries, 1U, idirs, 1U, true, &r1, &err), FCI_OK);
    EXPECT_EQ_U64(r1.files_scanned, 3U); /* main.c, a.h, b.h — cycle safe, comments ignored */
    EXPECT_EQ_U64(r1.unresolved_system_includes, 1U); /* <stdio.h> */

    /* Mutating transitive header b.h MUST change combined_digest */
    const char *hdr_b2 =
        "#ifndef B_H\n#define B_H\n#include \"a.h\"\n#define VAL_B 99\n#endif\n";
    EXPECT_EQ_U64(fci_write_file_atomic(p_b, hdr_b2, strlen(hdr_b2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan_c(root, entries, 1U, idirs, 1U, false, &r2, &err), FCI_OK);
    EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));

    fci_dep_scan_result_free(&r1);
    fci_dep_scan_result_free(&r2);
    (void)fci_remove_tree(root, NULL);
}
/* ---- 7. End-to-end parallel DAG scheduler + warm CAS + reports ---- */
void test_e2e_parallel_dag_and_cache(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_dag_%llu", (unsigned long long)fci_now_ns());

    fci_err_t err;
    fci_err_clear(&err);

    char in_a[FCI_MAX_PATH], in_b[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(in_a, sizeof(in_a), root, "in/a.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(in_b, sizeof(in_b), root, "in/b.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(in_a, "alpha", 5U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(in_b, "beta",  4U, 0644U, &err), FCI_OK);

#if defined(FCI_OS_WINDOWS)
    static const char k_dag_json[] =
        "{"
        "  \"name\": \"e2e-dag\","
        "  \"cache_dir\": \".cache\","
        "  \"jobs\": ["
        "    {\"id\":\"a\",\"shell\":\"mkdir out 2>nul & echo A>out\\\\a.out\",\"inputs\":[\"in/a.txt\"],\"outputs\":[\"out/a.out\"]},"
        "    {\"id\":\"b\",\"shell\":\"mkdir out 2>nul & echo B>out\\\\b.out\",\"inputs\":[\"in/b.txt\"],\"outputs\":[\"out/b.out\"]},"
        "    {\"id\":\"join\",\"needs\":[\"a\",\"b\"],\"shell\":\"copy /b out\\\\a.out+out\\\\b.out out\\\\final.out >nul\",\"inputs\":[\"out/a.out\",\"out/b.out\"],\"outputs\":[\"out/final.out\"]}"
        "  ]"
        "}";
#else
    static const char k_dag_json[] =
        "{"
        "  \"name\": \"e2e-dag\","
        "  \"cache_dir\": \".cache\","
        "  \"jobs\": ["
        "    {\"id\":\"a\",\"shell\":\"mkdir -p out && printf A > out/a.out\",\"inputs\":[\"in/a.txt\"],\"outputs\":[\"out/a.out\"]},"
        "    {\"id\":\"b\",\"shell\":\"mkdir -p out && printf B > out/b.out\",\"inputs\":[\"in/b.txt\"],\"outputs\":[\"out/b.out\"]},"
        "    {\"id\":\"join\",\"needs\":[\"a\",\"b\"],\"shell\":\"cat out/a.out out/b.out > out/final.out\",\"inputs\":[\"out/a.out\",\"out/b.out\"],\"outputs\":[\"out/final.out\"]}"
        "  ]"
        "}";
#endif

    fci_pipeline_t p;
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_dag_json, sizeof(k_dag_json) - 1U, root, &p, &err), FCI_OK);

    fci_sched_opts_t sopts;
    memset(&sopts, 0, sizeof(sopts));
    sopts.max_workers = 2U;
    sopts.use_cache   = true;
    sopts.fail_fast   = true;

    /* Run 1: cold cache -> all 3 jobs execute */
    fci_run_summary_t s1;
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s1, &err), FCI_OK);
    EXPECT_TRUE(s1.success);
    EXPECT_EQ_U64(s1.jobs_passed, 3U);
    EXPECT_EQ_U64(s1.jobs_cached, 0U);

    char out_dir[FCI_MAX_PATH], final_out[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(out_dir, sizeof(out_dir), root, "out"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(final_out, sizeof(final_out), root, "out/final.out"), FCI_OK);
    EXPECT_TRUE(fci_file_exists(final_out));

    /* Write JSON report, Chrome Trace, Markdown summary, and GHA workflow (default & opt-in Defender) */
    char r_json[FCI_MAX_PATH], r_trace[FCI_MAX_PATH], r_md[FCI_MAX_PATH];
    char r_gha[FCI_MAX_PATH], r_gha_optin[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(r_json,      sizeof(r_json),      root, "rep.json"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(r_trace,     sizeof(r_trace),     root, "trace.json"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(r_md,        sizeof(r_md),        root, "summary.md"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(r_gha,       sizeof(r_gha),       root, "gha.yml"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(r_gha_optin, sizeof(r_gha_optin), root, "gha_optin.yml"), FCI_OK);
    EXPECT_EQ_U64(fci_report_write_json(r_json, &p, &s1, &err), FCI_OK);
    EXPECT_EQ_U64(fci_report_write_trace(r_trace, &p, &s1, &err), FCI_OK);
    EXPECT_EQ_U64(fci_report_write_markdown(r_md, &p, &s1, &err), FCI_OK);
    EXPECT_EQ_U64(fci_report_emit_gha(r_gha, &p, "fastci.json", false, &err), FCI_OK);
    EXPECT_EQ_U64(fci_report_emit_gha(r_gha_optin, &p, "fastci.json", true, &err), FCI_OK);
    EXPECT_TRUE(fci_file_exists(r_json) && fci_file_exists(r_trace) &&
                fci_file_exists(r_md) && fci_file_exists(r_gha) && fci_file_exists(r_gha_optin));

    /* Verify Defender exclusion is OFF by default and PR-guarded when explicitly enabled */
    uint8_t *gha_def = NULL, *gha_opt = NULL;
    size_t   gha_def_len = 0, gha_opt_len = 0;
    EXPECT_EQ_U64(fci_read_file(r_gha,       1024U * 1024U, &gha_def, &gha_def_len, &err), FCI_OK);
    EXPECT_EQ_U64(fci_read_file(r_gha_optin, 1024U * 1024U, &gha_opt, &gha_opt_len, &err), FCI_OK);
    EXPECT_TRUE(strstr((const char *)gha_def, "Add-MpPreference") == NULL);
    EXPECT_TRUE(strstr((const char *)gha_opt, "Add-MpPreference") != NULL);
    EXPECT_TRUE(strstr((const char *)gha_opt, "github.event_name != 'pull_request'") != NULL);
    free(gha_def);
    free(gha_opt);
    fci_run_summary_free(&s1);

    /* Delete outputs and Run 2: warm cache -> all 3 jobs MUST be cached and restore outputs */
    EXPECT_EQ_U64(fci_remove_tree(out_dir, &err), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(final_out));

    fci_run_summary_t s2;
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s2, &err), FCI_OK);
    EXPECT_TRUE(s2.success);
    EXPECT_EQ_U64(s2.jobs_cached, 3U);
    EXPECT_EQ_U64(s2.jobs_passed, 0U);
    EXPECT_TRUE(fci_file_exists(final_out));
    fci_run_summary_free(&s2);

    /* Mutate in/a.txt -> job 'b' MUST stay CACHED while 'a' and 'join' re-run! */
    EXPECT_EQ_U64(fci_write_file_atomic(in_a, "alpha-v2", 8U, 0644U, &err), FCI_OK);
    fci_run_summary_t s3;
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s3, &err), FCI_OK);
    EXPECT_TRUE(s3.success);
    EXPECT_EQ_U64(s3.jobs_cached, 1U); /* 'b' */
    EXPECT_EQ_U64(s3.jobs_passed, 2U); /* 'a' and 'join' */
    fci_run_summary_free(&s3);

    fci_pipeline_destroy(&p);
    (void)fci_remove_tree(root, NULL);
}
void test_scheduler_statcache_mtime_preserved(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], ws[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char incdir[FCI_MAX_PATH], hdr[FCI_MAX_PATH], out[FCI_MAX_PATH], man[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_scm_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(incdir, sizeof(incdir), ws, "include"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr, sizeof(hdr), incdir, "value.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out, sizeof(out), ws, "out.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(man, sizeof(man), ws, "fastci.json"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(incdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *hdr_a = "header-payload-AAAA\n";
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, hdr_a, strlen(hdr_a), 0644U, &err), FCI_OK);

#if defined(FCI_OS_WINDOWS)
    const char *manifest =
        "{\"version\":\"1\",\"name\":\"sc-mtime\",\"jobs\":[{\"id\":\"copy\","
        "\"shell\":\"copy /y include\\\\value.h out.txt >nul\","
        "\"inputs\":[\"include/value.h\"],\"outputs\":[\"out.txt\"]}]}";
#else
    const char *manifest =
        "{\"version\":\"1\",\"name\":\"sc-mtime\",\"jobs\":[{\"id\":\"copy\","
        "\"shell\":\"cp include/value.h out.txt\","
        "\"inputs\":[\"include/value.h\"],\"outputs\":[\"out.txt\"]}]}";
#endif
    EXPECT_EQ_U64(fci_write_file_atomic(man, manifest, strlen(manifest), 0644U, &err), FCI_OK);

    char r1[FCI_MAX_PATH], r2[FCI_MAX_PATH], r3[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(r1, sizeof(r1), ws, "r1.json"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(r2, sizeof(r2), ws, "r2.json"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(r3, sizeof(r3), ws, "r3.json"), FCI_OK);

    /* Run 1: cold, executes. */
    EXPECT_TRUE(statcache_test_run(ws, cache, "r1.json", &err));
    EXPECT_TRUE(statcache_test_out_is(out, hdr_a, strlen(hdr_a)));
    EXPECT_EQ_U64((uint64_t)statcache_test_report_field(r1, "jobs_cached"), 0U);
    EXPECT_EQ_U64((uint64_t)statcache_test_report_field(r1, "jobs_passed"), 1U);

    /* statcache.bin must have been flushed for the next process to load. */
    char scpath[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(scpath, sizeof(scpath), cache, "statcache.bin"), FCI_OK);
    EXPECT_TRUE(fci_file_exists(scpath));

    /* Run 2: change one header byte, restore mtime, delete the output. The
     * action key must change; a statcache false hit restores the old bytes. */
    fci_stat_t st;
    EXPECT_EQ_U64(fci_stat(hdr, &st), FCI_OK);
    EXPECT_TRUE(test_overwrite_preserve_mtime(hdr, 15U, (uint8_t)'B', st.mtime_ns));
    EXPECT_EQ_U64(fci_remove_file(out), FCI_OK);
    EXPECT_TRUE(statcache_test_run(ws, cache, "r2.json", &err));
    EXPECT_TRUE(statcache_test_out_is(out, "header-payload-BAAA\n", 20U));
    EXPECT_EQ_U64((uint64_t)statcache_test_report_field(r2, "jobs_cached"), 0U);
    EXPECT_EQ_U64((uint64_t)statcache_test_report_field(r2, "jobs_passed"), 1U);

    /* Run 3: the new key is cached; deleting the output must restore it. */
    EXPECT_EQ_U64(fci_remove_file(out), FCI_OK);
    EXPECT_TRUE(statcache_test_run(ws, cache, "r3.json", &err));
    EXPECT_TRUE(statcache_test_out_is(out, "header-payload-BAAA\n", 20U));
    EXPECT_EQ_U64((uint64_t)statcache_test_report_field(r3, "jobs_cached"), 1U);
    EXPECT_EQ_U64((uint64_t)statcache_test_report_field(r3, "jobs_passed"), 0U);

    (void)fci_remove_tree(root, NULL);
}
/* A cache-store failure must not turn a successful job into a failed one.
 * Only a missing declared output is a build error. Break the CAS objects dir
 * from the job itself, so the output exists and the store must fail with I/O. */
void test_action_store_error_does_not_fail_job(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], ws[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char script[FCI_MAX_PATH], man[FCI_MAX_PATH], out[FCI_MAX_PATH];
    char report[FCI_MAX_PATH], ws2[FCI_MAX_PATH], cache2[FCI_MAX_PATH];
    char man2[FCI_MAX_PATH], report2[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_serr_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(script, sizeof(script), ws, "break.sh"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(man, sizeof(man), ws, "fastci.json"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out, sizeof(out), ws, "out.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(report, sizeof(report), ws, "r.json"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(ws, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
#if defined(FCI_OS_WINDOWS)
    char break_bat[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(break_bat, sizeof(break_bat), ws, "break.bat"), FCI_OK);
    char win_cache[FCI_MAX_PATH];
    (void)snprintf(win_cache, sizeof(win_cache), "%s", cache);
    for (char *p = win_cache; *p != '\0'; ++p) {
        if (*p == '/') *p = '\\';
    }
    char body[1024];
    int  n = snprintf(body, sizeof(body),
                      "@echo off\r\necho payload>out.txt\r\n"
                      "rmdir /s /q \"%s\\objects\"\r\necho x>\"%s\\objects\"\r\n",
                      win_cache, win_cache);
    EXPECT_TRUE(n > 0 && (size_t)n < sizeof(body));
    EXPECT_EQ_U64(fci_write_file_atomic(break_bat, body, (size_t)n, 0644U, &err), FCI_OK);
    const char *manifest =
        "{\"version\":\"1\",\"name\":\"store-error\",\"jobs\":[{\"id\":\"job\","
        "\"shell\":\"cmd /c break.bat\",\"outputs\":[\"out.txt\"]}]}";
#else
    char body[1024];
    int  n = snprintf(body, sizeof(body),
                      "#!/bin/sh\nprintf payload > out.txt\n"
                      "rm -rf '%s/objects'\nprintf x > '%s/objects'\n", cache, cache);
    EXPECT_TRUE(n > 0 && (size_t)n < sizeof(body));
    EXPECT_EQ_U64(fci_write_file_atomic(script, body, (size_t)n, 0644U, &err), FCI_OK);
    const char *manifest =
        "{\"version\":\"1\",\"name\":\"store-error\",\"jobs\":[{\"id\":\"job\","
        "\"shell\":\"sh break.sh\",\"outputs\":[\"out.txt\"]}]}";
#endif
    EXPECT_EQ_U64(fci_write_file_atomic(man, manifest, strlen(manifest), 0644U, &err), FCI_OK);

    const char *argv[9] = {FASTCI_TEST_BIN, "run", "-f", "fastci.json",
                           "--cache-dir", cache, "--report", "r.json", NULL};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 8U;
    spec.cwd              = ws;
    spec.timeout_ms       = 120000U;
    spec.max_output_bytes = 1024U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ran = fci_proc_run(&spec, &res, &err) == FCI_OK && !res.timed_out;
    EXPECT_TRUE(ran);
    EXPECT_EQ_U64(res.exit_code, 0);
    fci_proc_result_free(&res);
    EXPECT_TRUE(fci_file_exists(out));
    EXPECT_EQ_U64((uint64_t)statcache_test_report_field(report, "jobs_passed"), 1U);
    EXPECT_EQ_U64((uint64_t)statcache_test_report_field(report, "jobs_failed"), 0U);

    /* A declared output that never appears is still a hard error. */
    EXPECT_EQ_U64(fci_path_join(ws2, sizeof(ws2), root, "ws2"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache2, sizeof(cache2), root, "cache2"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(man2, sizeof(man2), ws2, "fastci.json"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(report2, sizeof(report2), ws2, "r.json"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(ws2, NULL), FCI_OK);
#if defined(FCI_OS_WINDOWS)
    const char *missing_manifest =
        "{\"version\":\"1\",\"name\":\"missing-output\",\"jobs\":[{\"id\":\"job\","
        "\"shell\":\"cmd /c exit /b 0\",\"outputs\":[\"out.txt\"]}]}";
#else
    const char *missing_manifest =
        "{\"version\":\"1\",\"name\":\"missing-output\",\"jobs\":[{\"id\":\"job\","
        "\"shell\":\"true\",\"outputs\":[\"out.txt\"]}]}";
#endif
    EXPECT_EQ_U64(fci_write_file_atomic(man2, missing_manifest, strlen(missing_manifest),
                                        0644U, &err), FCI_OK);
    const char *argv2[9] = {FASTCI_TEST_BIN, "run", "-f", "fastci.json",
                            "--cache-dir", cache2, "--report", "r.json", NULL};
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv2;
    spec.argc             = 8U;
    spec.cwd              = ws2;
    spec.timeout_ms       = 120000U;
    spec.max_output_bytes = 1024U * 1024U;
    memset(&res, 0, sizeof(res));
    ran = fci_proc_run(&spec, &res, &err) == FCI_OK && !res.timed_out;
    EXPECT_TRUE(ran);
    EXPECT_TRUE(res.exit_code != 0);
    fci_proc_result_free(&res);
    EXPECT_EQ_U64((uint64_t)statcache_test_report_field(report2, "jobs_failed"), 1U);

    (void)fci_remove_tree(root, NULL);
}
/* ---- 10. Multi-language SIMD dependency scanner (all 10 language families) ---- */
void test_multilang_dep_scanner(void) {
    EXPECT_EQ_U64(fci_lang_from_name("rust"), FCI_LANG_RUST);
    EXPECT_EQ_U64(fci_lang_from_name("ts"), FCI_LANG_JS);
    EXPECT_EQ_U64(fci_lang_from_name("cs"), FCI_LANG_CSHARP);
    EXPECT_EQ_U64(fci_lang_detect_ext("src/lib.rs"), FCI_LANG_RUST);
    EXPECT_EQ_U64(fci_lang_detect_ext("pkg/main.go"), FCI_LANG_GO);
    EXPECT_EQ_U64(fci_lang_detect_ext("src/app.zig"), FCI_LANG_ZIG);
    EXPECT_EQ_U64(fci_lang_detect_ext("pkg/mod.py"), FCI_LANG_PYTHON);
    EXPECT_EQ_U64(fci_lang_detect_ext("web/app.tsx"), FCI_LANG_JS);
    EXPECT_EQ_U64(fci_lang_detect_ext("src/Main.java"), FCI_LANG_JAVA);
    EXPECT_EQ_U64(fci_lang_detect_ext("App/Program.cs"), FCI_LANG_CSHARP);
    EXPECT_EQ_U64(fci_lang_detect_ext("Sources/App.swift"), FCI_LANG_SWIFT);
    EXPECT_EQ_U64(fci_lang_detect_ext("arch/kern.asm"), FCI_LANG_ASM);
    EXPECT_STREQ(fci_lang_name(FCI_LANG_RUST), "rust");

    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_mlang_%llu", (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);

    struct { const char *rel; const char *body; } files[] = {
        /* ASM */
        {"asm/boot.s",       ".include \"defs.inc\"\nnop\n"},
        {"asm/defs.inc",     ".equ MAGIC, 42\n"},
        /* Rust */
        {"rs/main.rs",       "mod util;\nstatic D: &str = include_str!(\"data.txt\");\nfn main() {}\n"},
        {"rs/util.rs",       "pub fn f() -> u32 { 1 }\n"},
        {"rs/data.txt",      "rust-embed-v1\n"},
        /* Go */
        {"go/main.go",       "package main\n//go:embed msg.txt\nvar msg string\n"},
        {"go/helper.go",     "package main\nfunc helper() {}\n"},
        {"go/msg.txt",       "hello-go\n"},
        /* Zig */
        {"zig/main.zig",     "const m = @import(\"math.zig\");\nconst t = @embedFile(\"tbl.bin\");\n"},
        {"zig/math.zig",     "pub fn add(a: i32, b: i32) i32 { return a + b; }\n"},
        {"zig/tbl.bin",      "ZIGBIN"},
        /* Python */
        {"py/app.py",        "from helpers import run\nrun()\n"},
        {"py/helpers.py",    "def run(): return 1\n"},
        /* JS / TS */
        {"js/index.ts",      "import { val } from './lib';\nconsole.log(val);\n"},
        {"js/lib.ts",        "export const val = 7;\n"},
        /* Java */
        {"java/Main.java",   "import app.Util;\npublic class Main {}\n"},
        {"java/app/Util.java","package app;\npublic class Util {}\n"},
        /* C# */
        {"cs/Program.cs",    "using System;\nclass Program {}\n"},
        {"cs/Service.cs",    "class Service {}\n"},
        /* Swift */
        {"sw/App.swift",     "import Foundation\nstruct App {}\n"},
        {"sw/Model.swift",   "struct Model {}\n"}
    };

    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); ++i) {
        char fp[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(fp, sizeof(fp), root, files[i].rel), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(fp, files[i].body, strlen(files[i].body), 0644U, &err), FCI_OK);
    }

    struct { fci_lang_t lang; const char *entry; const char *sdir; size_t min_files; } cases[] = {
        {FCI_LANG_ASM,    "asm/boot.s",     "asm",  2U},
        {FCI_LANG_RUST,   "rs/main.rs",     "rs",   3U},
        {FCI_LANG_GO,     "go/main.go",     "go",   3U},
        {FCI_LANG_ZIG,    "zig/main.zig",   "zig",  3U},
        {FCI_LANG_PYTHON, "py/app.py",      "py",   2U},
        {FCI_LANG_JS,     "js/index.ts",    "js",   2U},
        {FCI_LANG_JAVA,   "java/Main.java", "java", 2U},
        {FCI_LANG_CSHARP, "cs/Program.cs",  "cs",   2U},
        {FCI_LANG_SWIFT,  "sw/App.swift",   "sw",   2U}
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        const char *entries[1] = {cases[i].entry};
        const char *sdirs[1]   = {cases[i].sdir};
        fci_dep_scan_result_t r;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_AUTO, root, entries, 1U, sdirs, 1U,
                                   NULL, true, &r, &err), FCI_OK);
        EXPECT_TRUE(r.files_scanned >= cases[i].min_files);
        fci_dep_scan_result_free(&r);
    }

    /* Mutating Rust embedded file must invalidate combined digest */
    const char *rs_entries[1] = {"rs/main.rs"};
    const char *rs_sdirs[1]   = {"rs"};
    fci_dep_scan_result_t ra, rb;
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, root, rs_entries, 1U, rs_sdirs, 1U,
                               NULL, false, &ra, &err), FCI_OK);
    char dp[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(dp, sizeof(dp), root, "rs/data.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(dp, "rust-embed-v2\n", 14U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, root, rs_entries, 1U, rs_sdirs, 1U,
                               NULL, false, &rb, &err), FCI_OK);
    EXPECT_TRUE(!fci_digest_eq(&ra.combined_digest, &rb.combined_digest));
    fci_dep_scan_result_free(&ra);
    fci_dep_scan_result_free(&rb);

    (void)fci_remove_tree(root, NULL);
}
/* Rust tokenization must see module/include/env macros separated by newlines,
 * comments or attributes; strings and comments must not create phantom deps. */
void test_rust_multiline_dep_tokens(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rustml_%llu",
                   (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);

    struct { const char *rel; const char *body; } files[] = {
        {"rs/main.rs",
         "/* env!(\"FAKE_BLOCK\") */\n"
         "// env!(\"FAKE_LINE\")\n"
         "const FAKE: &str = \"env!(\\\"FAKE_STRING\\\")\";\n"
         "#[path =\n"
         " \"alt.rs\"]\n"
         "mod\n"
         "    alt;\n"
         "mod\n"
         "    util;\n"
         "static D: &str = include_str /* gap */\n"
         "    !(\"data.txt\");\n"
         "const E: &str = env\n"
         "    !(\"FASTCI_RUST_MULTILINE_ENV\");\n"
         "fn main() {}\n"},
        {"rs/alt.rs",  "pub fn alt() -> u32 { 1 }\n"},
        {"rs/util.rs", "pub fn util() -> u32 { 1 }\n"},
        {"rs/data.txt", "data-v1\n"}
    };
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); ++i) {
        char fp[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(fp, sizeof(fp), root, files[i].rel), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(fp, files[i].body, strlen(files[i].body),
                                            0644U, &err), FCI_OK);
    }

    const char *entries[1] = {"rs/main.rs"};
    const char *rs_dirs[1] = {"rs"};
    fci_dep_scan_result_t r0, r1, r2, r3;
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, root, entries, 1U, rs_dirs, 1U,
                               NULL, false, &r0, &err), FCI_OK);
    EXPECT_EQ_U64(r0.files_scanned, 4U);
    EXPECT_EQ_U64(r0.rust_env_names.count, 1U);
    EXPECT_TRUE(r0.rust_env_names.count == 1U &&
                strcmp(r0.rust_env_names.paths[0], "FASTCI_RUST_MULTILINE_ENV") == 0);
    EXPECT_TRUE(!r0.rust_env_opaque);

    char p[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(p, sizeof(p), root, "rs/data.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(p, "data-v2\n", 8U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, root, entries, 1U, rs_dirs, 1U,
                               NULL, false, &r1, &err), FCI_OK);
    EXPECT_TRUE(!fci_digest_eq(&r0.combined_digest, &r1.combined_digest));

    EXPECT_EQ_U64(fci_path_join(p, sizeof(p), root, "rs/util.rs"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(p, "pub fn util() -> u32 { 2 }\n", 27U,
                                        0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, root, entries, 1U, rs_dirs, 1U,
                               NULL, false, &r2, &err), FCI_OK);
    EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));

    EXPECT_EQ_U64(fci_path_join(p, sizeof(p), root, "rs/alt.rs"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(p, "pub fn alt() -> u32 { 2 }\n", 26U,
                                        0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, root, entries, 1U, rs_dirs, 1U,
                               NULL, false, &r3, &err), FCI_OK);
    EXPECT_TRUE(!fci_digest_eq(&r2.combined_digest, &r3.combined_digest));
    fci_dep_scan_result_free(&r0);
    fci_dep_scan_result_free(&r1);
    fci_dep_scan_result_free(&r2);
    fci_dep_scan_result_free(&r3);

    char opaque_rs[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(opaque_rs, sizeof(opaque_rs), root, "rs/opaque.rs"), FCI_OK);
    const char *opaque_src =
        "const E: &str = env!(concat!(\"FASTCI\", \"_OPAQUE\"));\n";
    EXPECT_EQ_U64(fci_write_file_atomic(opaque_rs, opaque_src, strlen(opaque_src),
                                        0644U, &err), FCI_OK);
    const char *opaque_entries[1] = {"rs/opaque.rs"};
    fci_dep_scan_result_t ro;
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, root, opaque_entries, 1U, rs_dirs, 1U,
                               NULL, false, &ro, &err), FCI_OK);
    EXPECT_TRUE(ro.rust_env_opaque);
    fci_dep_scan_result_free(&ro);

    const char *opaque_inc_src =
        "const I: &str = include_str!(concat!(\"data\", \".txt\"));\n";
    EXPECT_EQ_U64(fci_write_file_atomic(opaque_rs, opaque_inc_src, strlen(opaque_inc_src),
                                        0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, root, opaque_entries, 1U, rs_dirs, 1U,
                               NULL, false, &ro, &err), FCI_OK);
    EXPECT_TRUE(ro.rust_env_opaque);
    fci_dep_scan_result_free(&ro);

    (void)fci_remove_tree(root, NULL);
}
/* ---- 11. Scheduler direct-spawn shell bypass + persistent statcache + scan_deps ---- */
void test_direct_spawn_and_statcache_sched(void) {
    char root[FCI_MAX_PATH], rs_main[FCI_MAX_PATH], rs_mod[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_ds_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(rs_main, sizeof(rs_main), root, "src/main.rs"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rs_mod,  sizeof(rs_mod),  root, "src/m.rs"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(rs_main, "mod m;\nfn main() {}\n", 19U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(rs_mod,  "pub fn v() -> u32 { 1 }\n", 24U, 0644U, &err), FCI_OK);

    /* Simple metachar-free `shell` command ("whoami") exercises direct-spawn bypass.
     * Use an OS utility instead of git: the MinGW CI image installs only the C toolchain. */
    static const char k_json[] =
        "{"
        "  \"name\": \"direct-spawn-test\","
        "  \"cache_dir\": \".cache\","
        "  \"jobs\": [{"
        "    \"id\": \"probe\","
        "    \"shell\": \"whoami\","
        "    \"inputs\": [\"src/main.rs\"],"
        "    \"scan_deps\": [\"src/main.rs\"],"
        "    \"lang\": \"rust\","
        "    \"search_dirs\": [\"src\"]"
        "  }]"
        "}";

    fci_pipeline_t p;
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_json, sizeof(k_json) - 1U, root, &p, &err), FCI_OK);
    EXPECT_EQ_U64(p.jobs[0].scan_deps_lang, FCI_LANG_RUST);

    fci_sched_opts_t sopts;
    memset(&sopts, 0, sizeof(sopts));
    sopts.max_workers = 1U;
    sopts.use_cache   = true;
    sopts.fail_fast   = true;

    /* Run 1: cold -> executes via direct-spawn, records statcache misses */
    fci_run_summary_t s1;
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s1, &err), FCI_OK);
    EXPECT_TRUE(s1.success);
    EXPECT_EQ_U64(s1.jobs_passed, 1U);
    EXPECT_EQ_U64(s1.direct_spawns, 1U);
    EXPECT_TRUE(s1.statcache_misses >= 1U);
    fci_run_summary_free(&s1);

    /* Run 2: warm -> hits persistent statcache + CAS */
    fci_run_summary_t s2;
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s2, &err), FCI_OK);
    EXPECT_TRUE(s2.success);
    EXPECT_EQ_U64(s2.jobs_cached, 1U);
    EXPECT_TRUE(s2.statcache_hits >= 1U);
    fci_run_summary_free(&s2);

    /* Mutate transitive Rust module -> invalidates cache and re-runs */
    EXPECT_EQ_U64(fci_write_file_atomic(rs_mod, "pub fn v() -> u32 { 200 }\n", 26U, 0644U, &err), FCI_OK);
    fci_run_summary_t s3;
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s3, &err), FCI_OK);
    EXPECT_TRUE(s3.success);
    EXPECT_EQ_U64(s3.jobs_passed, 1U);
    EXPECT_EQ_U64(s3.jobs_cached, 0U);
    fci_run_summary_free(&s3);

    fci_pipeline_destroy(&p);
    (void)fci_remove_tree(root, NULL);
}
/* Regression: computed Rust include!/env! operands (rust_env_opaque) must make
 * pipeline actions uncacheable instead of hashing a partial dependency graph
 * (a computed include! file was never scanned, so edits could serve stale
 * outputs). */
void test_sched_rust_opaque_scan_deps_uncacheable(void) {
    char root[FCI_MAX_PATH], src_dir[FCI_MAX_PATH], main_rs[FCI_MAX_PATH], gen_rs[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rustopq_%llu",
                   (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_path_join(src_dir, sizeof(src_dir), root, "src"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_rs, sizeof(main_rs), src_dir, "main.rs"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(gen_rs,  sizeof(gen_rs),  src_dir, "generated.rs"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(src_dir, &err), FCI_OK);
    static const char k_main[] =
        "include!(concat!(\"src/\", \"generated.rs\"));\n"
        "fn main() {}\n";
    static const char k_gen[] = "pub fn gen() -> u32 { 1 }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(main_rs, k_main, sizeof(k_main) - 1U, 0644U, &err),
                  FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(gen_rs, k_gen, sizeof(k_gen) - 1U, 0644U, &err),
                  FCI_OK);

    static const char k_json[] =
        "{"
        "  \"name\": \"rust-opaque-test\","
        "  \"cache_dir\": \".cache\","
        "  \"jobs\": [{"
        "    \"id\": \"rust-opaque\","
        "    \"shell\": \"whoami\","
        "    \"inputs\": [\"src/main.rs\"],"
        "    \"scan_deps\": [\"src/main.rs\"],"
        "    \"lang\": \"rust\","
        "    \"search_dirs\": [\"src\"]"
        "  }]"
        "}";
    fci_pipeline_t p;
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_json, sizeof(k_json) - 1U, root, &p, &err),
                  FCI_OK);
    EXPECT_EQ_U64(p.jobs[0].scan_deps_lang, FCI_LANG_RUST);

    fci_sched_opts_t sopts;
    memset(&sopts, 0, sizeof(sopts));
    sopts.max_workers = 1U;
    sopts.use_cache   = true;
    sopts.fail_fast   = true;

    fci_run_summary_t s1;
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s1, &err), FCI_OK);
    EXPECT_TRUE(s1.success);
    EXPECT_EQ_U64(s1.jobs_passed, 1U);
    EXPECT_EQ_U64(s1.jobs_cached, 0U);
    fci_run_summary_free(&s1);

    /* Opaque computed include! must stay uncached on every run. */
    fci_run_summary_t s2;
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s2, &err), FCI_OK);
    EXPECT_TRUE(s2.success);
    EXPECT_EQ_U64(s2.jobs_passed, 1U);
    EXPECT_EQ_U64(s2.jobs_cached, 0U);
    fci_run_summary_free(&s2);

    fci_pipeline_destroy(&p);
    (void)fci_remove_tree(root, NULL);
}
/* Relative include dirs must resolve against the job cwd, like the compiler. */
void test_dep_scan_relative_base(void) {
    char root[FCI_MAX_PATH], sub[FCI_MAX_PATH], inc[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], hdr[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_relbase_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(sub, sizeof(sub), root, "sub"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(inc, sizeof(inc), sub,  "inc"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), sub,  "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr, sizeof(hdr), inc,  "config.h"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(inc, &err), FCI_OK);
    const char *src_body = "#include \"config.h\"\nint f(void) { return V; }\n";
    const char *hdr_body = "#define V 1\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_body, strlen(src_body), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, hdr_body, strlen(hdr_body), 0644U, &err), FCI_OK);

    const char *entries[1] = {"sub/main.c"};
    const char *dirs[1]    = {"inc"};
    fci_dep_scan_c_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.use_env_includes = false;
    copts.relative_base    = sub;

    fci_dep_scan_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_dep_scan_ex(FCI_LANG_C, root, entries, 1U, dirs, 1U,
                                  &copts, NULL, false, &res, &err), FCI_OK);
    EXPECT_EQ_U64(res.files_scanned, 2U);
    fci_dep_scan_result_free(&res);
    (void)fci_remove_tree(root, NULL);
}
/* MSVC / clang-cl: #include "..." that misses the including file's directory is
 * searched in the directories of the open includers (parent, grandparent, ...)
 * before /I. src/sub/a.h's "b.h" is src/b.h: it must be in the key. */
void test_dep_scan_msvc_includer_dirs(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_msvcchain_%llu",
                   (unsigned long long)fci_now_ns());
    test_write_rel(root, "src/main.c", "#include \"sub/a.h\"\nint main(void){ return VALUE; }\n");
    test_write_rel(root, "src/sub/a.h", "#include \"b.h\"\n");
    test_write_rel(root, "src/b.h", "#define VALUE 1\n");

    const char *entries[1] = {"src/main.c"};
    fci_dep_scan_c_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    fci_err_t err;
    fci_err_clear(&err);

    /* GCC semantics (no includer chain): b.h is not visible from src/sub. */
    fci_dep_scan_result_t gcc;
    memset(&gcc, 0, sizeof(gcc));
    EXPECT_EQ_U64(fci_dep_scan_ex(FCI_LANG_C, root, entries, 1U, NULL, 0U,
                                  &copts, NULL, true, &gcc, &err), FCI_OK);
    EXPECT_EQ_U64(gcc.files_scanned, 2U);
    EXPECT_TRUE(!test_res_has_suffix(&gcc, "src/b.h"));
    fci_dep_scan_result_free(&gcc);

    copts.msvc_forced_include_order = true;
    copts.msvc_includer_dirs        = true;
    fci_dep_scan_result_t r1, r2;
    memset(&r1, 0, sizeof(r1));
    memset(&r2, 0, sizeof(r2));
    EXPECT_EQ_U64(fci_dep_scan_ex(FCI_LANG_C, root, entries, 1U, NULL, 0U,
                                  &copts, NULL, true, &r1, &err), FCI_OK);
    EXPECT_EQ_U64(r1.files_scanned, 3U);
    EXPECT_TRUE(test_res_has_suffix(&r1, "src/b.h"));

    /* Changing b.h must change the combined digest (the stale-object bug). */
    test_write_rel(root, "src/b.h", "#define VALUE 2\n");
    EXPECT_EQ_U64(fci_dep_scan_ex(FCI_LANG_C, root, entries, 1U, NULL, 0U,
                                  &copts, NULL, true, &r2, &err), FCI_OK);
    EXPECT_TRUE(memcmp(r1.combined_digest.bytes, r2.combined_digest.bytes, 32U) != 0);
    fci_dep_scan_result_free(&r1);
    fci_dep_scan_result_free(&r2);
    (void)fci_remove_tree(root, NULL);
}
/* The includer chain is per inclusion, not per file: src/x/c.h reached first from
 * main.c (chain: src) and then from src/sub/a.h (chain: src/sub, src). Only the
 * second finds src/sub/only_sub.h, so c.h must be rescanned under the new chain. */
void test_dep_scan_msvc_includer_dirs_per_chain(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_msvcchain2_%llu",
                   (unsigned long long)fci_now_ns());
    test_write_rel(root, "src/main.c",
                   "#include \"sub/a.h\"\n#include \"x/c.h\"\nint main(void){ return 0; }\n");
    test_write_rel(root, "src/sub/a.h", "#include \"../x/c.h\"\n");
    test_write_rel(root, "src/x/c.h", "#include \"only_sub.h\"\n");
    test_write_rel(root, "src/sub/only_sub.h", "#define ONLY_SUB 1\n");

    const char *entries[1] = {"src/main.c"};
    fci_dep_scan_c_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.msvc_forced_include_order = true;
    copts.msvc_includer_dirs        = true;
    fci_err_t err;
    fci_err_clear(&err);
    fci_dep_scan_result_t r;
    memset(&r, 0, sizeof(r));
    EXPECT_EQ_U64(fci_dep_scan_ex(FCI_LANG_C, root, entries, 1U, NULL, 0U,
                                  &copts, NULL, true, &r, &err), FCI_OK);
    EXPECT_TRUE(test_res_has_suffix(&r, "src/sub/only_sub.h"));
    EXPECT_EQ_U64(r.files_scanned, 4U); /* revisits are not double counted */
    fci_dep_scan_result_free(&r);
    (void)fci_remove_tree(root, NULL);
}
/* Directive introducers other than '#': digraph %: and trigraph ??=. The compiler
 * reads these headers, so they must be in the key. */
void test_dep_scan_digraph_trigraph_directives(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_digraph_%llu",
                   (unsigned long long)fci_now_ns());
    test_write_rel(root, "d.h", "#define D 1\n");
    test_write_rel(root, "t.h", "#define T 1\n");
    test_write_rel(root, "e.bin", "xyz");
    test_write_rel(root, "main.c",
                   "%:include \"d.h\"\n"
                   "  %: /* c */ include \"t.h\"\n"
                   "const char e[] = {\n%:embed \"e.bin\"\n};\n");
    fci_dep_scan_result_t r;
    test_dep_scan_one(root, "main.c", &r);
    EXPECT_TRUE(test_res_has_suffix(&r, "d.h"));
    EXPECT_TRUE(test_res_has_suffix(&r, "t.h"));
    EXPECT_TRUE(test_res_has_suffix(&r, "e.bin"));
    fci_dep_scan_result_free(&r);

    test_write_rel(root, "tri.c", "?\?=include \"t.h\"\nint x;\n");
    test_dep_scan_one(root, "tri.c", &r);
    EXPECT_TRUE(test_res_has_suffix(&r, "t.h"));
    fci_dep_scan_result_free(&r);

    /* A computed include whose macro is defined with %:define is not inert. */
    test_write_rel(root, "comp.c", "%:define HDR \"d.h\"\n#include HDR\n");
    test_dep_scan_one(root, "comp.c", &r);
    EXPECT_TRUE(r.has_computed_include);
    EXPECT_TRUE(r.computed_macro_defined);
    fci_dep_scan_result_free(&r);

    /* "?\?/" trigraph line splice: not modeled, the include must be treated as opaque. */
    test_write_rel(root, "spl.c", "#inc?\?/\nlude \"d.h\"\n");
    test_dep_scan_one(root, "spl.c", &r);
    EXPECT_TRUE(r.has_computed_include && r.computed_opaque);
    fci_dep_scan_result_free(&r);
    (void)fci_remove_tree(root, NULL);
}
/* .incbin hidden by literal concatenation, a line splice or a macro: the
 * assembler reads the file, so the scanner must flag it. */
void test_dep_scan_incbin_variants(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_incbin_%llu",
                   (unsigned long long)fci_now_ns());
    static const char *const bodies[] = {
        "__asm__(\".inc\" \"bin \\\"f.bin\\\"\");\n",
        "asm volatile(\".inc\\\nbin \\\"f.bin\\\"\");\n",
        "#define S(x) #x\nasm(S(.incbin) \" \\\"f.bin\\\"\");\n",
        "__asm(\".INCLUDE \\\"m.s\\\"\");\n",
    };
    for (size_t i = 0U; i < sizeof(bodies) / sizeof(bodies[0]); ++i) {
        test_write_rel(root, "a.c", bodies[i]);
        fci_dep_scan_result_t r;
        test_dep_scan_one(root, "a.c", &r);
        EXPECT_TRUE(r.has_asm_file_directive);
        fci_dep_scan_result_free(&r);
    }
    /* Plain asm, ordinary strings, and C comments mentioning .include/.incbin
     * or __DATE__/__TIME__ (such as Linux arch/x86/include/asm/nospec-branch.h)
     * must stay cacheable. */
    test_write_rel(root, "a.c",
                   "/* from C via asm(\".include <asm/nospec-branch.h>\") */\n"
                   "// .incbin \"fake.bin\" and __DATE__ __TIME__\n"
                   "void f(void){ __asm__ volatile(\"nop\"); }\n"
                   "const char *s = \".inc\";\n");
    fci_dep_scan_result_t r;
    test_dep_scan_one(root, "a.c", &r);
    EXPECT_TRUE(!r.has_asm_file_directive);
    EXPECT_TRUE(!r.has_time_macros);
    fci_dep_scan_result_free(&r);
    (void)fci_remove_tree(root, NULL);
}
/* ---- 28. DAG action keys track inherited process environment (#8) ---- */
void test_dag_inherited_env_cache_invalidation(void) {
    test_env_slot_t saved[2] = {
        {"FASTCI_TEST_REPRO_VAL", false, NULL},
        {"FASTCI_CACHE_DIR",      false, NULL}
    };
    test_env_save_all(saved, 2U);

    char root[FCI_MAX_PATH], in_f[FCI_MAX_PATH], out_f[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_envdag_%llu", (unsigned long long)fci_now_ns());

    bool ok = true;
    fci_err_t err;
    fci_err_clear(&err);
    if (fci_path_join(in_f,  sizeof(in_f),  root, "in.txt") != FCI_OK ||
        fci_path_join(out_f, sizeof(out_f), root, "out.txt") != FCI_OK ||
        fci_write_file_atomic(in_f, "seed\n", 5U, 0644U, &err) != FCI_OK) {
        ok = false;
    }

#if defined(FCI_OS_WINDOWS)
    static const char k_inherit_json[] =
        "{"
        "  \"name\": \"env-inherit-test\","
        "  \"cache_dir\": \".cache\","
        "  \"jobs\": [{"
        "    \"id\": \"emit\","
        "    \"shell\": \"echo %FASTCI_TEST_REPRO_VAL%>out.txt\","
        "    \"inputs\": [\"in.txt\"],"
        "    \"outputs\": [\"out.txt\"]"
        "  }]"
        "}";
    static const char k_pinned_json[] =
        "{"
        "  \"name\": \"env-pinned-test\","
        "  \"cache_dir\": \".cache_pin\","
        "  \"jobs\": [{"
        "    \"id\": \"emit\","
        "    \"env\": {\"FASTCI_TEST_REPRO_VAL\": \"pinned\"},"
        "    \"shell\": \"echo %FASTCI_TEST_REPRO_VAL%>out.txt\","
        "    \"inputs\": [\"in.txt\"],"
        "    \"outputs\": [\"out.txt\"]"
        "  }]"
        "}";
#else
    static const char k_inherit_json[] =
        "{"
        "  \"name\": \"env-inherit-test\","
        "  \"cache_dir\": \".cache\","
        "  \"jobs\": [{"
        "    \"id\": \"emit\","
        "    \"shell\": \"printf '%s' \\\"$FASTCI_TEST_REPRO_VAL\\\" > out.txt\","
        "    \"inputs\": [\"in.txt\"],"
        "    \"outputs\": [\"out.txt\"]"
        "  }]"
        "}";
    static const char k_pinned_json[] =
        "{"
        "  \"name\": \"env-pinned-test\","
        "  \"cache_dir\": \".cache_pin\","
        "  \"jobs\": [{"
        "    \"id\": \"emit\","
        "    \"env\": {\"FASTCI_TEST_REPRO_VAL\": \"pinned\"},"
        "    \"shell\": \"printf '%s' \\\"$FASTCI_TEST_REPRO_VAL\\\" > out.txt\","
        "    \"inputs\": [\"in.txt\"],"
        "    \"outputs\": [\"out.txt\"]"
        "  }]"
        "}";
#endif

    fci_pipeline_t p_inh, p_pin;
    memset(&p_inh, 0, sizeof(p_inh));
    memset(&p_pin, 0, sizeof(p_pin));
    bool has_inh = false, has_pin = false;

    if (ok) {
        if (fci_manifest_parse_mem(k_inherit_json, sizeof(k_inherit_json) - 1U, root, &p_inh, &err) == FCI_OK) {
            has_inh = true;
        } else {
            ok = false;
        }
        if (fci_manifest_parse_mem(k_pinned_json, sizeof(k_pinned_json) - 1U, root, &p_pin, &err) == FCI_OK) {
            has_pin = true;
        } else {
            ok = false;
        }
    }

    fci_sched_opts_t sopts;
    memset(&sopts, 0, sizeof(sopts));
    sopts.max_workers = 1U;
    sopts.use_cache   = true;
    sopts.fail_fast   = true;

    /* 1. Inherited FASTCI_TEST_REPRO_VAL=one -> cold miss, writes "one" */
    if (ok) {
        test_env_set_var("FASTCI_TEST_REPRO_VAL", "one");
        fci_run_summary_t s1;
        if (fci_sched_run(&p_inh, &sopts, &s1, &err) != FCI_OK ||
            !s1.success || s1.jobs_passed != 1U || s1.jobs_cached != 0U) {
            ok = false;
        }
        fci_run_summary_free(&s1);
        uint8_t *buf = NULL; size_t blen = 0;
        if (ok && (fci_read_file(out_f, 1024U, &buf, &blen, &err) != FCI_OK ||
                   strstr((const char *)buf, "one") == NULL)) {
            ok = false;
        }
        free(buf);
    }

    /* 2. Same inherited env + different FASTCI_CACHE_DIR plumbing var -> MUST cache HIT */
    if (ok) {
        (void)fci_remove_file(out_f);
        test_env_set_var("FASTCI_CACHE_DIR", "/tmp/irrelevant_plumbing_path");
        fci_run_summary_t s2;
        if (fci_sched_run(&p_inh, &sopts, &s2, &err) != FCI_OK ||
            !s2.success || s2.jobs_cached != 1U || s2.jobs_passed != 0U) {
            ok = false;
        }
        fci_run_summary_free(&s2);
        uint8_t *buf = NULL; size_t blen = 0;
        if (ok && (fci_read_file(out_f, 1024U, &buf, &blen, &err) != FCI_OK ||
                   strstr((const char *)buf, "one") == NULL)) {
            ok = false;
        }
        free(buf);
    }

    /* 3. Change inherited FASTCI_TEST_REPRO_VAL=two -> MUST cache MISS and write "two"! */
    if (ok) {
        test_env_set_var("FASTCI_TEST_REPRO_VAL", "two");
        fci_run_summary_t s3;
        if (fci_sched_run(&p_inh, &sopts, &s3, &err) != FCI_OK ||
            !s3.success || s3.jobs_passed != 1U || s3.jobs_cached != 0U) {
            ok = false;
        }
        fci_run_summary_free(&s3);
        uint8_t *buf = NULL; size_t blen = 0;
        if (ok && (fci_read_file(out_f, 1024U, &buf, &blen, &err) != FCI_OK ||
                   strstr((const char *)buf, "two") == NULL)) {
            ok = false;
        }
        free(buf);
    }

    /* 4. Manifest explicit env override shadows parent env -> changing parent MUST STILL HIT */
    if (ok) {
        test_env_set_var("FASTCI_TEST_REPRO_VAL", "parent_alpha");
        fci_run_summary_t sp1;
        if (fci_sched_run(&p_pin, &sopts, &sp1, &err) != FCI_OK ||
            !sp1.success || sp1.jobs_passed != 1U || sp1.jobs_cached != 0U) {
            ok = false;
        }
        fci_run_summary_free(&sp1);

        (void)fci_remove_file(out_f);
        test_env_set_var("FASTCI_TEST_REPRO_VAL", "parent_beta");
        fci_run_summary_t sp2;
        if (fci_sched_run(&p_pin, &sopts, &sp2, &err) != FCI_OK ||
            !sp2.success || sp2.jobs_cached != 1U || sp2.jobs_passed != 0U) {
            ok = false;
        }
        fci_run_summary_free(&sp2);
        uint8_t *buf = NULL; size_t blen = 0;
        if (ok && (fci_read_file(out_f, 1024U, &buf, &blen, &err) != FCI_OK ||
                   strstr((const char *)buf, "pinned") == NULL)) {
            ok = false;
        }
        free(buf);
    }

    if (has_inh) fci_pipeline_destroy(&p_inh);
    if (has_pin) fci_pipeline_destroy(&p_pin);
    test_env_restore_all(saved, 2U);
    (void)fci_remove_tree(root, NULL);
    EXPECT_TRUE(ok);
}
/* #120 bug #5: transitive headers & included .inc fragments from preprocessed .S assembly */
void test_dep_scan_asm_transitive_headers(void) {
    char root[FCI_MAX_PATH], asm_s[FCI_MAX_PATH], ah[FCI_MAX_PATH], bh[FCI_MAX_PATH];
    char frag[FCI_MAX_PATH], ch[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_asm120_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(asm_s, sizeof(asm_s), root, "unit.S"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ah, sizeof(ah), root, "a.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(bh, sizeof(bh), root, "b.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(frag, sizeof(frag), root, "frag.inc"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ch, sizeof(ch), root, "c.h"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *s_txt = "#include \"a.h\"\n.include \"frag.inc\"\n.data\n.long VAL_B + VAL_C\n";
    const char *a_txt = "#include \"b.h\"\n";
    const char *b_txt = "#define VAL_B 10\n";
    const char *f_txt = "#include \"c.h\"\n";
    const char *c_txt = "#define VAL_C 5\n";
    EXPECT_EQ_U64(fci_write_file_atomic(asm_s, s_txt, strlen(s_txt), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(ah, a_txt, strlen(a_txt), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(bh, b_txt, strlen(b_txt), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(frag, f_txt, strlen(f_txt), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(ch, c_txt, strlen(c_txt), 0644U, &err), FCI_OK);

    const char *entries[1] = {"unit.S"};
    const char *incs[1]    = {"."};
    fci_dep_scan_result_t dres;
    memset(&dres, 0, sizeof(dres));
    EXPECT_EQ_U64(fci_dep_scan_ex(FCI_LANG_ASM, root, entries, 1U, incs, 1U,
                                  NULL, NULL, true, &dres, &err), FCI_OK);

    bool found_a = false, found_b = false, found_frag = false, found_c = false;
    for (size_t k = 0U; k < dres.resolved_files.count; ++k) {
        if (strstr(dres.resolved_files.paths[k], "a.h") != NULL) found_a = true;
        if (strstr(dres.resolved_files.paths[k], "b.h") != NULL) found_b = true;
        if (strstr(dres.resolved_files.paths[k], "frag.inc") != NULL) found_frag = true;
        if (strstr(dres.resolved_files.paths[k], "c.h") != NULL) found_c = true;
    }
    EXPECT_TRUE(found_a);
    EXPECT_TRUE(found_b);
    EXPECT_TRUE(found_frag);
    EXPECT_TRUE(found_c);
    fci_dep_scan_result_free(&dres);

#if !defined(FCI_OS_WINDOWS)
    /* End-to-end ccache check on .S -> a.h -> b.h (architecture-independent .data/.long) */
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    char cdir[FCI_MAX_PATH], obj[FCI_MAX_PATH], direct[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct.o"), FCI_OK);
    const char *s_hdr_only = "#include \"a.h\"\n.data\n.long VAL_B\n";
    EXPECT_EQ_U64(fci_write_file_atomic(asm_s, s_hdr_only, strlen(s_hdr_only), 0644U, &err), FCI_OK);
    const char *probe_cc[5] = {cc, "-c", asm_s, "-o", direct};
    if (link_test_run(probe_cc, 5U)) {
        fci_ccache_opts_t copts;
        memset(&copts, 0, sizeof(copts));
        copts.cache_dir = cdir;
        const char *argv_s[5] = {cc, "-c", asm_s, "-o", obj};
        fci_ccache_stats_t s1, s2;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_s, 5U, &s1, &err), FCI_OK);
        EXPECT_TRUE(s1.cacheable && !s1.cache_hit && s1.exit_code == 0);

        const char *b_txt2 = "#define VAL_B 99\n";
        EXPECT_EQ_U64(fci_write_file_atomic(bh, b_txt2, strlen(b_txt2), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_s, 5U, &s2, &err), FCI_OK);
        EXPECT_TRUE(!s2.cache_hit && s2.exit_code == 0);
    }
#endif

    (void)fci_remove_tree(root, NULL);
}
/* Regression coverage for language-specific import/embed forms that previously
 * left pipeline scan_deps digests unchanged after editing a dependency. */
void test_dep_scanner_language_forms(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_depforms_%llu",
                   (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);

    /* Go: //go:embed directory tree, same-line import block, wildcard opaque. */
    test_dep_write_rel(root, "go/main.go",
        "package main\n"
        "import _ \"embed\"\n"
        "//go:embed assets\n"
        "var content embed.FS\n", &err);
    test_dep_write_rel(root, "go/assets/a.txt", "v1", &err);
    test_dep_write_rel(root, "go/assets/sub/b.txt", "nested-v1", &err);
    test_dep_write_rel(root, "go2/main.go",
        "package main\n"
        "import ( \"example/a\"; \"example/b\" )\n", &err);
    test_dep_write_rel(root, "go2/a/a.go", "package a\n", &err);
    test_dep_write_rel(root, "go2/b/b.go", "package b\n", &err);
    test_dep_write_rel(root, "go3/main.go",
        "package main\n"
        "import _ \"embed\"\n"
        "//go:embed assets/*.txt\n"
        "var content embed.FS\n", &err);
    test_dep_write_rel(root, "go3/assets/a.txt", "wild", &err);
    test_dep_write_rel(root, "go4/main.go",
        "package main\n"
        "import _ \"embed\"\n"
        "//go:embed all:assets\n"
        "var content embed.FS\n", &err);
    test_dep_write_rel(root, "go4/assets/.hidden", "h1", &err);
    test_dep_write_rel(root, "go4/assets/a.txt", "a1", &err);
    {
        const char *go_ent[1] = {"go/main.go"};
        const char *go_sdirs[1] = {"go"};
        fci_dep_scan_result_t g1, g2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_GO, root, go_ent, 1U, go_sdirs, 1U,
                                   NULL, false, &g1, &err), FCI_OK);
        EXPECT_EQ_U64(g1.files_scanned, 3U);
        test_dep_write_rel(root, "go/assets/sub/b.txt", "nested-v2", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_GO, root, go_ent, 1U, go_sdirs, 1U,
                                   NULL, false, &g2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&g1.combined_digest, &g2.combined_digest));
        fci_dep_scan_result_free(&g1);
        fci_dep_scan_result_free(&g2);

        const char *go2_ent[1] = {"go2/main.go"};
        const char *go2_sdirs[1] = {"go2"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_GO, root, go2_ent, 1U, go2_sdirs, 1U,
                                   NULL, false, &g1, &err), FCI_OK);
        EXPECT_EQ_U64(g1.files_scanned, 3U);
        fci_dep_scan_result_free(&g1);

        const char *go3_ent[1] = {"go3/main.go"};
        const char *go3_sdirs[1] = {"go3"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_GO, root, go3_ent, 1U, go3_sdirs, 1U,
                                   NULL, false, &g1, &err), FCI_OK);
        EXPECT_TRUE(g1.has_opaque_dep);
        fci_dep_scan_result_free(&g1);

        const char *go4_ent[1] = {"go4/main.go"};
        const char *go4_sdirs[1] = {"go4"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_GO, root, go4_ent, 1U, go4_sdirs, 1U,
                                   NULL, false, &g1, &err), FCI_OK);
        EXPECT_EQ_U64(g1.files_scanned, 3U);
        test_dep_write_rel(root, "go4/assets/.hidden", "h2", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_GO, root, go4_ent, 1U, go4_sdirs, 1U,
                                   NULL, false, &g2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&g1.combined_digest, &g2.combined_digest));
        fci_dep_scan_result_free(&g1);
        fci_dep_scan_result_free(&g2);
    }

    /* Zig: multiline @import/@embedFile with trailing comma; computed embed opaque. */
    test_dep_write_rel(root, "zig/main.zig",
        "const m = @import(\n    \"math.zig\",\n);\n"
        "const d = @embedFile(\"tbl.bin\",);\n", &err);
    test_dep_write_rel(root, "zig/math.zig", "pub fn x() void {}\n", &err);
    test_dep_write_rel(root, "zig/tbl.bin", "abc", &err);
    test_dep_write_rel(root, "zig2/main.zig",
        "const d = @embedFile(\"tbl\" ++ \".bin\");\n", &err);
    {
        const char *zig_ent[1] = {"zig/main.zig"};
        fci_dep_scan_result_t z1, z2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_ZIG, root, zig_ent, 1U, NULL, 0U,
                                   NULL, false, &z1, &err), FCI_OK);
        EXPECT_EQ_U64(z1.files_scanned, 3U);
        test_dep_write_rel(root, "zig/math.zig", "pub fn x() void { 1; }\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_ZIG, root, zig_ent, 1U, NULL, 0U,
                                   NULL, false, &z2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&z1.combined_digest, &z2.combined_digest));
        fci_dep_scan_result_free(&z1);
        fci_dep_scan_result_free(&z2);

        const char *zig2_ent[1] = {"zig2/main.zig"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_ZIG, root, zig2_ent, 1U, NULL, 0U,
                                   NULL, false, &z1, &err), FCI_OK);
        EXPECT_TRUE(z1.has_opaque_dep);
        fci_dep_scan_result_free(&z1);
    }

    /* Python: semicolon-separated statements, inline suites, # inside strings. */
    test_dep_write_rel(root, "py/a.py",
        "import helpers; import other\n"
        "if True: import inline_mod\n"
        "x = \"#\"; import after\n", &err);
    test_dep_write_rel(root, "py/helpers.py", "x = 1\n", &err);
    test_dep_write_rel(root, "py/other.py", "y = 1\n", &err);
    test_dep_write_rel(root, "py/inline_mod.py", "z = 1\n", &err);
    test_dep_write_rel(root, "py/after.py", "w = 1\n", &err);
    {
        const char *py_ent[1] = {"py/a.py"};
        fci_dep_scan_result_t p1, p2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, py_ent, 1U, NULL, 0U,
                                   NULL, false, &p1, &err), FCI_OK);
        EXPECT_EQ_U64(p1.files_scanned, 5U);
        test_dep_write_rel(root, "py/inline_mod.py", "z = 2\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, py_ent, 1U, NULL, 0U,
                                   NULL, false, &p2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&p1.combined_digest, &p2.combined_digest));
        fci_dep_scan_result_free(&p1);
        fci_dep_scan_result_free(&p2);
    }

    /* Java/Kotlin: wildcard packages, static wildcard and nested type imports. */
    test_dep_write_rel(root, "java/Wild.java",
        "import app.*;\nimport other.*;\npublic class Wild {}\n", &err);
    test_dep_write_rel(root, "java/StaticWild.java",
        "import static app.Util.*;\npublic class StaticWild {}\n", &err);
    test_dep_write_rel(root, "java/Nested.java",
        "import app.Outer.Inner;\npublic class Nested {}\n", &err);
    test_dep_write_rel(root, "java/app/Util.java", "package app;\npublic class Util {}\n", &err);
    test_dep_write_rel(root, "java/app/Outer.java",
        "package app;\npublic class Outer { public static class Inner {} }\n", &err);
    test_dep_write_rel(root, "java/other/Extra.java", "package other;\npublic class Extra {}\n", &err);
    test_dep_write_rel(root, "kt/Main.kt", "import app.*\nfun main() {}\n", &err);
    test_dep_write_rel(root, "kt/app/Ul.kt", "package app\nfun x() {}\n", &err);
    {
        const char *jw_ent[1] = {"java/Wild.java"};
        const char *js_ent[1] = {"java/StaticWild.java"};
        const char *jn_ent[1] = {"java/Nested.java"};
        const char *j_dirs[1] = {"java"};
        const char *kt_ent[1] = {"kt/Main.kt"};
        const char *kt_dirs[1] = {"kt"};
        fci_dep_scan_result_t j1, j2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JAVA, root, jw_ent, 1U, j_dirs, 1U,
                                   NULL, false, &j1, &err), FCI_OK);
        /* Direct same-package siblings (StaticWild.java, Nested.java) are included. */
        EXPECT_EQ_U64(j1.files_scanned, 6U);
        test_dep_write_rel(root, "java/app/Util.java",
            "package app;\npublic class Util { int v = 2; }\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JAVA, root, jw_ent, 1U, j_dirs, 1U,
                                   NULL, false, &j2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&j1.combined_digest, &j2.combined_digest));
        fci_dep_scan_result_free(&j1);
        fci_dep_scan_result_free(&j2);

        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JAVA, root, js_ent, 1U, j_dirs, 1U,
                                   NULL, false, &j1, &err), FCI_OK);
        EXPECT_EQ_U64(j1.files_scanned, 6U);
        fci_dep_scan_result_free(&j1);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JAVA, root, jn_ent, 1U, j_dirs, 1U,
                                   NULL, false, &j1, &err), FCI_OK);
        EXPECT_EQ_U64(j1.files_scanned, 6U);
        fci_dep_scan_result_free(&j1);

        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JAVA, root, kt_ent, 1U, kt_dirs, 1U,
                                   NULL, false, &j1, &err), FCI_OK);
        EXPECT_EQ_U64(j1.files_scanned, 2U);
        fci_dep_scan_result_free(&j1);
    }

    /* Swift: attributes, access modifiers and import kinds. */
    test_dep_write_rel(root, "Sources/App/App.swift",
        "@testable import Lib\n"
        "import struct Lib.Thing\n"
        "@_exported import Other\n"
        "public import Third\n", &err);
    test_dep_write_rel(root, "Sources/Lib/Lib.swift", "public struct Thing {}\n", &err);
    test_dep_write_rel(root, "Sources/Lib/Utils/Add.swift",
        "public func add() -> Int { 1 }\n", &err);
    test_dep_write_rel(root, "Sources/Other/O.swift", "public struct O {}\n", &err);
    test_dep_write_rel(root, "Sources/Third/T.swift", "public struct T {}\n", &err);
    test_dep_write_rel(root, "Sources/App/Views/View.swift",
        "public struct View {}\n", &err);
    {
        const char *sw_ent[1] = {"Sources/App/App.swift"};
        fci_dep_scan_result_t s1, s2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_SWIFT, root, sw_ent, 1U, NULL, 0U,
                                   NULL, false, &s1, &err), FCI_OK);
        EXPECT_EQ_U64(s1.files_scanned, 6U);
        test_dep_write_rel(root, "Sources/Lib/Lib.swift",
            "public struct Thing { var v = 1 }\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_SWIFT, root, sw_ent, 1U, NULL, 0U,
                                   NULL, false, &s2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&s1.combined_digest, &s2.combined_digest));
        /* Nested source inside an imported module changes the digest. */
        fci_dep_scan_result_free(&s1);
        test_dep_write_rel(root, "Sources/Lib/Utils/Add.swift",
            "public func add() -> Int { 2 }\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_SWIFT, root, sw_ent, 1U, NULL, 0U,
                                   NULL, false, &s1, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&s2.combined_digest, &s1.combined_digest));
        /* Nested source inside the entry module changes the digest too. */
        fci_dep_scan_result_free(&s2);
        test_dep_write_rel(root, "Sources/App/Views/View.swift",
            "public struct View { var x = 1 }\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_SWIFT, root, sw_ent, 1U, NULL, 0U,
                                   NULL, false, &s2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&s1.combined_digest, &s2.combined_digest));
        fci_dep_scan_result_free(&s1);
        fci_dep_scan_result_free(&s2);
    }

    /* JS/TS: multiple static imports per line and comments next to import. */
    test_dep_write_rel(root, "js/a.js",
        "import { a } from './a'; import { b } from './b';\n"
        "import/* comment */ x from './c';\n"
        "export { y } from './d';\n", &err);
    test_dep_write_rel(root, "js/a.ts", "export const a = 1;\n", &err);
    test_dep_write_rel(root, "js/b.ts", "export const b = 1;\n", &err);
    test_dep_write_rel(root, "js/c.ts", "export const x = 1;\n", &err);
    test_dep_write_rel(root, "js/d.ts", "export const y = 1;\n", &err);
    {
        const char *js_ent[1] = {"js/a.js"};
        fci_dep_scan_result_t j1, j2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JS, root, js_ent, 1U, NULL, 0U,
                                   NULL, false, &j1, &err), FCI_OK);
        EXPECT_EQ_U64(j1.files_scanned, 5U);
        test_dep_write_rel(root, "js/b.ts", "export const b = 2;\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JS, root, js_ent, 1U, NULL, 0U,
                                   NULL, false, &j2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&j1.combined_digest, &j2.combined_digest));
        fci_dep_scan_result_free(&j1);
        fci_dep_scan_result_free(&j2);
    }

    /* TS NodeNext: .js/.jsx/.mjs/.cjs specifiers map to TS source files. */
    test_dep_write_rel(root, "ts/app.ts",
        "import { x } from './dep.js';\n"
        "import { y } from './view.jsx';\n"
        "import { z } from './esm.mjs';\n"
        "console.log(x, y, z);\n", &err);
    test_dep_write_rel(root, "ts/dep.ts", "export const x = 1;\n", &err);
    test_dep_write_rel(root, "ts/view.tsx", "export const y = 1;\n", &err);
    test_dep_write_rel(root, "ts/esm.mts", "export const z = 1;\n", &err);
    {
        const char *ts_ent[1] = {"ts/app.ts"};
        fci_dep_scan_result_t t1, t2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JS, root, ts_ent, 1U, NULL, 0U,
                                   NULL, false, &t1, &err), FCI_OK);
        EXPECT_EQ_U64(t1.files_scanned, 4U);
        test_dep_write_rel(root, "ts/dep.ts", "export const x = 2;\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JS, root, ts_ent, 1U, NULL, 0U,
                                   NULL, false, &t2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&t1.combined_digest, &t2.combined_digest));
        fci_dep_scan_result_free(&t1);
        fci_dep_scan_result_free(&t2);
    }

    /* C#: using alias and multiple directives on one line. */
    test_dep_write_rel(root, "cs/Program.cs",
        "using Alias = app.Util;\n"
        "using app2; using other;\n"
        "class Program {}\n", &err);
    test_dep_write_rel(root, "cs/app/Util.cs", "namespace app { class Util {} }\n", &err);
    test_dep_write_rel(root, "cs/app2/A.cs", "namespace app2 { class A {} }\n", &err);
    test_dep_write_rel(root, "cs/other/B.cs", "namespace other { class B {} }\n", &err);
    {
        const char *cs_ent[1] = {"cs/Program.cs"};
        const char *cs_dirs[1] = {"cs"};
        fci_dep_scan_result_t c1, c2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_CSHARP, root, cs_ent, 1U, cs_dirs, 1U,
                                   NULL, false, &c1, &err), FCI_OK);
        EXPECT_EQ_U64(c1.files_scanned, 4U);
        test_dep_write_rel(root, "cs/other/B.cs",
            "namespace other { class B { int v = 1; } }\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_CSHARP, root, cs_ent, 1U, cs_dirs, 1U,
                                   NULL, false, &c2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&c1.combined_digest, &c2.combined_digest));
        fci_dep_scan_result_free(&c1);
        fci_dep_scan_result_free(&c2);
    }

    (void)fci_remove_tree(root, NULL);
}
/* Regression coverage for issue #211 stale-cache gaps across language scanners. */
void test_dep_scan_issue211_stale_cache_fixes(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_dep211_%llu",
                   (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);

    /* 1. JS/TS: regex literals with quotes/comments hide requires/imports;
     * computed/non-static calls and unresolved bare specifiers are opaque;
     * node_modules packages resolve statically. */
    test_dep_write_rel(root, "js211/regex/regex.js",
        "const r1 = /'/;\n"
        "const r2 = /\\/\\//; import { y } from './dep2';\n"
        "require('./dep1.js');\n", &err);
    test_dep_write_rel(root, "js211/regex/dep1.js", "export const a = 1;\n", &err);
    test_dep_write_rel(root, "js211/regex/dep2.ts", "export const y = 1;\n", &err);
    test_dep_write_rel(root, "js211/computed/req.js",
        "const name = './x.js';\nrequire(name);\n", &err);
    test_dep_write_rel(root, "js211/computed/imp.js",
        "const name = 'x';\nimport(`./${name}.js`);\n", &err);
    test_dep_write_rel(root, "js211/computed/concat.js",
        "require('./a' + suffix);\n", &err);
    test_dep_write_rel(root, "js211/bare/unresolved.js",
        "import x from 'ghost-pkg';\n", &err);
    test_dep_write_rel(root, "js211/bare_ok/entry.js",
        "import { x } from 'pkg';\n", &err);
    test_dep_write_rel(root, "js211/bare_ok/node_modules/pkg/index.js",
        "export const x = 1;\n", &err);
    {
        const char *ent[1] = {"js211/regex/regex.js"};
        fci_dep_scan_result_t r1, r2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JS, root, ent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 3U);
        EXPECT_TRUE(!r1.has_opaque_dep);
        test_dep_write_rel(root, "js211/regex/dep1.js", "export const a = 2;\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JS, root, ent, 1U, NULL, 0U,
                                   NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);

        const char *req_ent[1] = {"js211/computed/req.js"};
        const char *imp_ent[1] = {"js211/computed/imp.js"};
        const char *cat_ent[1] = {"js211/computed/concat.js"};
        const char *bad_ent[1] = {"js211/bare/unresolved.js"};
        fci_dep_scan_result_t o;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JS, root, req_ent, 1U, NULL, 0U,
                                   NULL, false, &o, &err), FCI_OK);
        EXPECT_TRUE(o.has_opaque_dep);
        fci_dep_scan_result_free(&o);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JS, root, imp_ent, 1U, NULL, 0U,
                                   NULL, false, &o, &err), FCI_OK);
        EXPECT_TRUE(o.has_opaque_dep);
        fci_dep_scan_result_free(&o);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JS, root, cat_ent, 1U, NULL, 0U,
                                   NULL, false, &o, &err), FCI_OK);
        EXPECT_TRUE(o.has_opaque_dep);
        fci_dep_scan_result_free(&o);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JS, root, bad_ent, 1U, NULL, 0U,
                                   NULL, false, &o, &err), FCI_OK);
        EXPECT_TRUE(o.has_opaque_dep);
        fci_dep_scan_result_free(&o);

        const char *nm_ent[1] = {"js211/bare_ok/entry.js"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JS, root, nm_ent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 2U);
        EXPECT_TRUE(!r1.has_opaque_dep);
        test_dep_write_rel(root, "js211/bare_ok/node_modules/pkg/index.js",
            "export const x = 2;\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JS, root, nm_ent, 1U, NULL, 0U,
                                   NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);
    }

    /* 2. Python: strings (incl. triple strings) and brackets; unclosed opaque. */
    test_dep_write_rel(root, "py211/paren/paren.py",
        "s = \"(\"; import a\nimport b\n", &err);
    test_dep_write_rel(root, "py211/paren/a.py", "A = 1\n", &err);
    test_dep_write_rel(root, "py211/paren/b.py", "B = 1\n", &err);
    test_dep_write_rel(root, "py211/triple/triple.py",
        "s = \"\"\"(\nimport fake\n\"\"\"\nimport c\n", &err);
    test_dep_write_rel(root, "py211/triple/c.py", "C = 1\n", &err);
    test_dep_write_rel(root, "py211/open/open.py", "x = (\nimport c\n", &err);
    {
        const char *ent[1] = {"py211/paren/paren.py"};
        fci_dep_scan_result_t r1, r2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, ent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 3U);
        EXPECT_TRUE(!r1.has_opaque_dep);
        test_dep_write_rel(root, "py211/paren/b.py", "B = 2\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, ent, 1U, NULL, 0U,
                                   NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);

        const char *tri_ent[1] = {"py211/triple/triple.py"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, tri_ent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 2U);
        EXPECT_EQ_U64(r1.unresolved_system_includes, 0U);
        EXPECT_TRUE(!r1.has_opaque_dep);
        test_dep_write_rel(root, "py211/triple/c.py", "C = 2\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, tri_ent, 1U, NULL, 0U,
                                   NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);

        const char *open_ent[1] = {"py211/open/open.py"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, open_ent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_TRUE(r1.has_opaque_dep);
        fci_dep_scan_result_free(&r1);

        /* libFuzzer regression: non-ASCII byte must advance the scanner (K 0xfe
         * previously looped forever) and imports after it must still resolve. */
        {
            const uint8_t raw[2] = {0x4bU, 0xfeU};
            char np[FCI_MAX_PATH];
            EXPECT_EQ_U64(fci_path_join(np, sizeof(np), root, "py211/nonascii/bin.py"),
                          FCI_OK);
            EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);
            char ndir[FCI_MAX_PATH];
            EXPECT_EQ_U64(fci_path_join(ndir, sizeof(ndir), root, "py211/nonascii"),
                          FCI_OK);
            EXPECT_EQ_U64(fci_mkdir_p(ndir, &err), FCI_OK);
            EXPECT_EQ_U64(fci_write_file_atomic(np, raw, sizeof(raw), 0644U, &err),
                          FCI_OK);
        }
        {
            const uint8_t raw[] = {'K', 0xfe, '\n', 'i', 'm', 'p', 'o', 'r', 't',
                                   ' ', 'd', 'e', 'p', '\n'};
            char mp[FCI_MAX_PATH];
            EXPECT_EQ_U64(fci_path_join(mp, sizeof(mp), root, "py211/nonascii/mixed.py"),
                          FCI_OK);
            EXPECT_EQ_U64(fci_write_file_atomic(mp, raw, sizeof(raw), 0644U, &err),
                          FCI_OK);
        }
        test_dep_write_rel(root, "py211/nonascii/dep.py", "DEP = 1\n", &err);
        const char *na_ent[1] = {"py211/nonascii/bin.py"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, na_ent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 1U);
        fci_dep_scan_result_free(&r1);
        const char *mx_ent[1] = {"py211/nonascii/mixed.py"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, mx_ent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 2U);
        EXPECT_TRUE(!r1.has_opaque_dep);
        fci_dep_scan_result_free(&r1);
    }

    /* 3. Swift: multiline strings and nested block comments must not hide imports. */
    test_dep_write_rel(root, "sw211/App.swift",
        "let s = \"\"\"\n"
        "/*\n"
        "\" */\n"
        "\"\"\"\n"
        "/* outer /* inner */\n"
        "import Ghost\n"
        "*/\n"
        "let t = \"/*\"\n"
        "import Dep\n"
        "let v = 1\n", &err);
    test_dep_write_rel(root, "sw211/Dep/Dep.swift", "public struct Dep {}\n", &err);
    {
        const char *ent[1] = {"sw211/App.swift"};
        const char *sdirs[1] = {"sw211"};
        fci_dep_scan_result_t r1, r2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_SWIFT, root, ent, 1U, sdirs, 1U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 2U);
        EXPECT_EQ_U64(r1.unresolved_system_includes, 0U);
        EXPECT_TRUE(!r1.has_opaque_dep);
        test_dep_write_rel(root, "sw211/Dep/Dep.swift",
            "public struct Dep { var v = 1 }\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_SWIFT, root, ent, 1U, sdirs, 1U,
                                   NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);
    }

    /* 4. Assembly: directives after labels and multiple statements per line. */
    test_dep_write_rel(root, "asm211/main.s",
        "foo: .include \"a.inc\"\n"
        "bar: incbin \"b.inc\"; .incbin \"c.inc\"\n"
        "baz: include \"d.inc\"\n"
        "qux: %include \"e.inc\"\n", &err);
    test_dep_write_rel(root, "asm211/a.inc", ".set A, 1\n", &err);
    test_dep_write_rel(root, "asm211/b.inc", ".set B, 1\n", &err);
    test_dep_write_rel(root, "asm211/c.inc", ".set C, 1\n", &err);
    test_dep_write_rel(root, "asm211/d.inc", ".set D, 1\n", &err);
    test_dep_write_rel(root, "asm211/e.inc", ".set E, 1\n", &err);
    test_dep_write_rel(root, "asm211/bad.s", "foo: .include\n", &err);
    {
        const char *ent[1] = {"asm211/main.s"};
        fci_dep_scan_result_t r1, r2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_ASM, root, ent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 6U);
        EXPECT_TRUE(!r1.unresolved_asm_include);
        EXPECT_TRUE(!r1.has_opaque_dep);
        test_dep_write_rel(root, "asm211/e.inc", ".set E, 2\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_ASM, root, ent, 1U, NULL, 0U,
                                   NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);

        const char *bad_ent[1] = {"asm211/bad.s"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_ASM, root, bad_ent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_TRUE(r1.has_opaque_dep);
        fci_dep_scan_result_free(&r1);
    }

    /* 5. Zig: @cImport/@cInclude headers resolve (incl. include search dirs);
     * unresolved/computed forms are opaque. */
    test_dep_write_rel(root, "zig211/main.zig",
        "const c = @cImport({\n"
        "    @cInclude(\"dep.h\");\n"
        "    @cInclude(\"extra.h\");\n"
        "});\n", &err);
    test_dep_write_rel(root, "zig211/dep.h", "#include \"inner.h\"\n", &err);
    test_dep_write_rel(root, "zig211/inner.h", "#define INNER 1\n", &err);
    test_dep_write_rel(root, "zig211/inc/extra.h", "#define EXTRA 1\n", &err);
    test_dep_write_rel(root, "zig211/missing.zig",
        "const c = @cImport({ @cInclude(\"nope.h\"); });\n", &err);
    test_dep_write_rel(root, "zig211/computed.zig",
        "const h = \"dep.h\";\n"
        "const c = @cImport({ @cInclude(h); });\n", &err);
    test_dep_write_rel(root, "zig211/single.zig",
        "const c = @cImport(@cInclude(\"dep.h\"));\n", &err);
    {
        const char *ent[1] = {"zig211/main.zig"};
        const char *sdirs[1] = {"zig211/inc"};
        fci_dep_scan_result_t r1, r2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_ZIG, root, ent, 1U, sdirs, 1U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 4U);
        EXPECT_TRUE(!r1.has_opaque_dep);
        test_dep_write_rel(root, "zig211/inner.h", "#define INNER 2\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_ZIG, root, ent, 1U, sdirs, 1U,
                                   NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);

        const char *mis_ent[1] = {"zig211/missing.zig"};
        const char *cmp_ent[1] = {"zig211/computed.zig"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_ZIG, root, mis_ent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_TRUE(r1.has_opaque_dep);
        fci_dep_scan_result_free(&r1);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_ZIG, root, cmp_ent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_TRUE(r1.has_opaque_dep);
        fci_dep_scan_result_free(&r1);

        const char *sng_ent[1] = {"zig211/single.zig"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_ZIG, root, sng_ent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 3U);
        EXPECT_TRUE(!r1.has_opaque_dep);
        fci_dep_scan_result_free(&r1);
    }

    /* 6. Java/Kotlin: same-package siblings and comments around imports. */
    test_dep_write_rel(root, "java211/sib/App.java",
        "package app;\npublic class App { Helper h; }\n", &err);
    test_dep_write_rel(root, "java211/sib/Helper.java",
        "package app;\npublic class Helper { int x = 1; }\n", &err);
    test_dep_write_rel(root, "kt211/Main.kt", "package app\nfun main() {}\n", &err);
    test_dep_write_rel(root, "kt211/Util.kt", "package app\nfun u() {}\n", &err);
    test_dep_write_rel(root, "kt211/build.kts", "val script = 1\n", &err);
    test_dep_write_rel(root, "java211/comment/Comments.java",
        "/* leading */ import app.Helper; /* trailing */\n"
        "/* block\n"
        "   comment */\n"
        "import app.Other;\n"
        "public class Comments {}\n", &err);
    test_dep_write_rel(root, "java211/comment/app/Helper.java",
        "package app;\npublic class Helper {}\n", &err);
    test_dep_write_rel(root, "java211/comment/app/Other.java",
        "package app;\npublic class Other {}\n", &err);
    test_dep_write_rel(root, "java211/kcomment/Main.kt",
        "/* leading */ import app.Helper; /* trailing */\n", &err);
    test_dep_write_rel(root, "java211/kcomment/app/Helper.kt",
        "package app\nfun helper() {}\n", &err);
    {
        const char *japp[1] = {"java211/sib/App.java"};
        fci_dep_scan_result_t r1, r2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JAVA, root, japp, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 2U);
        EXPECT_TRUE(!r1.has_opaque_dep);
        test_dep_write_rel(root, "java211/sib/Helper.java",
            "package app;\npublic class Helper { int x = 2; }\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JAVA, root, japp, 1U, NULL, 0U,
                                   NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);

        const char *kt[1] = {"kt211/Main.kt"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JAVA, root, kt, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 3U);
        test_dep_write_rel(root, "kt211/build.kts", "val script = 2\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JAVA, root, kt, 1U, NULL, 0U,
                                   NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);

        const char *jc[1] = {"java211/comment/Comments.java"};
        const char *jd[1] = {"java211/comment"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JAVA, root, jc, 1U, jd, 1U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 3U);
        EXPECT_TRUE(!r1.has_opaque_dep);
        test_dep_write_rel(root, "java211/comment/app/Other.java",
            "package app;\npublic class Other { int y = 2; }\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JAVA, root, jc, 1U, jd, 1U,
                                   NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);

        const char *kc[1] = {"java211/kcomment/Main.kt"};
        const char *kd[1] = {"java211/kcomment"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JAVA, root, kc, 1U, kd, 1U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 2U);
        EXPECT_TRUE(!r1.has_opaque_dep);
        test_dep_write_rel(root, "java211/kcomment/app/Helper.kt",
            "package app\nfun helper() { 1 }\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JAVA, root, kc, 1U, kd, 1U,
                                   NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);
    }

    /* 7. AUTO language scanning: unknown-extension headers inherit C/ASM. */
    test_dep_write_rel(root, "auto211/c/main.c",
        "#include \"one.inl\"\nint main(void) { return 0; }\n", &err);
    test_dep_write_rel(root, "auto211/c/one.inl", "#include \"two.tpp\"\n", &err);
    test_dep_write_rel(root, "auto211/c/two.tpp", "#include \"three.ipp\"\n", &err);
    test_dep_write_rel(root, "auto211/c/three.ipp", "#define THREE 1\n", &err);
    test_dep_write_rel(root, "auto211/asm/main.s", ".include \"a.mac\"\n", &err);
    test_dep_write_rel(root, "auto211/asm/a.mac", ".include \"b.mac\"\n", &err);
    test_dep_write_rel(root, "auto211/asm/b.mac", ".include \"c.mac\"\n", &err);
    test_dep_write_rel(root, "auto211/asm/c.mac", ".set V, 1\n", &err);
    {
        const char *cent[1] = {"auto211/c/main.c"};
        const char *aent[1] = {"auto211/asm/main.s"};
        fci_dep_scan_result_t r1, r2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_AUTO, root, cent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 4U);
        EXPECT_TRUE(!r1.has_opaque_dep);
        test_dep_write_rel(root, "auto211/c/three.ipp", "#define THREE 2\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_AUTO, root, cent, 1U, NULL, 0U,
                                   NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);

        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_AUTO, root, aent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 4U);
        EXPECT_TRUE(!r1.has_opaque_dep);
        test_dep_write_rel(root, "auto211/asm/c.mac", ".set V, 2\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_AUTO, root, aent, 1U, NULL, 0U,
                                   NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);
    }

    /* 8. Rust: inline module nesting and unresolved mod opaque. */
    test_dep_write_rel(root, "rs211/src/lib.rs",
        "pub mod alpha {\n"
        "    pub mod beta;\n"
        "}\n"
        "pub mod gamma {\n"
        "    pub mod delta {\n"
        "        pub mod epsilon;\n"
        "    }\n"
        "}\n", &err);
    test_dep_write_rel(root, "rs211/src/alpha/beta.rs",
        "pub fn beta() -> i32 { 1 }\n", &err);
    test_dep_write_rel(root, "rs211/src/gamma/delta/epsilon/mod.rs",
        "pub fn eps() -> i32 { 1 }\n", &err);
    test_dep_write_rel(root, "rs211/src/foo.rs",
        "mod bar {\n    mod child;\n}\n", &err);
    test_dep_write_rel(root, "rs211/src/foo/bar/child.rs",
        "pub fn child() -> i32 { 1 }\n", &err);
    test_dep_write_rel(root, "rs211/src/bad.rs", "mod absent;\n", &err);
    {
        const char *rs[1] = {"rs211/src/lib.rs"};
        fci_dep_scan_result_t r1, r2, r3;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, root, rs, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 3U);
        EXPECT_EQ_U64(r1.unresolved_system_includes, 0U);
        EXPECT_TRUE(!r1.has_opaque_dep);
        test_dep_write_rel(root, "rs211/src/alpha/beta.rs",
            "pub fn beta() -> i32 { 2 }\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, root, rs, 1U, NULL, 0U,
                                   NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
        test_dep_write_rel(root, "rs211/src/gamma/delta/epsilon/mod.rs",
            "pub fn eps() -> i32 { 2 }\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, root, rs, 1U, NULL, 0U,
                                   NULL, false, &r3, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r2.combined_digest, &r3.combined_digest));
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);
        fci_dep_scan_result_free(&r3);

        const char *fo[1] = {"rs211/src/foo.rs"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, root, fo, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 2U);
        EXPECT_TRUE(!r1.has_opaque_dep);
        test_dep_write_rel(root, "rs211/src/foo/bar/child.rs",
            "pub fn child() -> i32 { 2 }\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, root, fo, 1U, NULL, 0U,
                                   NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);

        const char *bad[1] = {"rs211/src/bad.rs"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, root, bad, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_TRUE(r1.has_opaque_dep);
        EXPECT_TRUE(r1.unresolved_system_includes >= 1U);
        fci_dep_scan_result_free(&r1);
    }

    (void)fci_remove_tree(root, NULL);
}
void test_dep_scan_audit_regressions(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_dep121_%llu", (unsigned long long)fci_now_ns());

    fci_err_t err;
    fci_err_clear(&err);

    /* 1. String literal containing block-comment opener must not hide #include;
     *    and .c++ extension is recognized as C/C++. */
    char c_src[FCI_MAX_PATH], c_hdr[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(c_src, sizeof(c_src), root, "unit.c++"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(c_hdr, sizeof(c_hdr), root, "real.h"), FCI_OK);
    EXPECT_EQ_U64(fci_lang_detect_ext(c_src), FCI_LANG_C);
    const char *c_body =
        "const char *s = \"/* not a comment\";\n"
        "#include \"real.h\"\n"
        "int v(void) { return REAL_V; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(c_src, c_body, strlen(c_body), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(c_hdr, "#define REAL_V 1\n", 17U, 0644U, &err), FCI_OK);
    const char *c_ent[1] = {"unit.c++"};
    fci_dep_scan_result_t cr1, cr2;
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_AUTO, root, c_ent, 1U, NULL, 0U, NULL, false, &cr1, &err), FCI_OK);
    EXPECT_EQ_U64(cr1.files_scanned, 2U);
    EXPECT_EQ_U64(fci_write_file_atomic(c_hdr, "#define REAL_V 2\n", 17U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_AUTO, root, c_ent, 1U, NULL, 0U, NULL, false, &cr2, &err), FCI_OK);
    EXPECT_TRUE(!fci_digest_eq(&cr1.combined_digest, &cr2.combined_digest));
    fci_dep_scan_result_free(&cr1);
    fci_dep_scan_result_free(&cr2);

    /* 2. Rust lifetime ('a) must not start a char literal that eats mod sub; */
    char rs_main[FCI_MAX_PATH], rs_sub[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(rs_main, sizeof(rs_main), root, "lib.rs"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rs_sub,  sizeof(rs_sub),  root, "sub.rs"), FCI_OK);
    const char *rs_body =
        "pub fn borrow<'a>(s: &'a str) -> &'a str { s }\n"
        "pub mod sub;\n";
    EXPECT_EQ_U64(fci_write_file_atomic(rs_main, rs_body, strlen(rs_body), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(rs_sub, "pub fn x() -> i32 { 1 }\n", 24U, 0644U, &err), FCI_OK);
    const char *rs_ent[1] = {"lib.rs"};
    fci_dep_scan_result_t rsr;
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, root, rs_ent, 1U, NULL, 0U, NULL, false, &rsr, &err), FCI_OK);
    EXPECT_EQ_U64(rsr.files_scanned, 2U);
    fci_dep_scan_result_free(&rsr);

    /* 3. Python multi-import: from pkg import a, b, c */
    char py_main[FCI_MAX_PATH], py_a[FCI_MAX_PATH], py_b[FCI_MAX_PATH], py_c[FCI_MAX_PATH];
    char py_init[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(py_main, sizeof(py_main), root, "app.py"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(py_a,    sizeof(py_a),    root, "pkg/a.py"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(py_b,    sizeof(py_b),    root, "pkg/b.py"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(py_c,    sizeof(py_c),    root, "pkg/c.py"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(py_init, sizeof(py_init), root, "pkg/__init__.py"), FCI_OK);
    const char *py_body = "from pkg import a, b, c\n";
    EXPECT_EQ_U64(fci_write_file_atomic(py_main, py_body, strlen(py_body), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(py_init, "PKG = 1\n", 8U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(py_a, "A = 1\n", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(py_b, "B = 2\n", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(py_c, "C = 3\n", 6U, 0644U, &err), FCI_OK);
    const char *py_ent[1] = {"app.py"};
    fci_dep_scan_result_t pyr;
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, py_ent, 1U, NULL, 0U, NULL, false, &pyr, &err), FCI_OK);
    EXPECT_EQ_U64(pyr.files_scanned, 5U);
    fci_dep_scan_result_free(&pyr);

    /* 3b. Python parenthesized and backslash-continued imports */
    char py_multi[FCI_MAX_PATH], py_d[FCI_MAX_PATH], py_e[FCI_MAX_PATH];
    char py_f[FCI_MAX_PATH], py_g[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(py_multi, sizeof(py_multi), root, "multi.py"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(py_d,     sizeof(py_d),     root, "pkg/d.py"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(py_e,     sizeof(py_e),     root, "pkg/e.py"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(py_f,     sizeof(py_f),     root, "pkg/f.py"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(py_g,     sizeof(py_g),     root, "pkg/g.py"), FCI_OK);
    const char *py_multi_body =
        "from pkg import (\n"
        "    a,\n"
        "    b as bb,  # alias with comment\n"
        "\n"
        "    c,\n"
        ")\n"
        "from pkg import d, \\\n"
        "    e\n"
        "import pkg.f, \\\n"
        "    pkg.g\n";
    EXPECT_EQ_U64(fci_write_file_atomic(py_multi, py_multi_body, strlen(py_multi_body),
                                        0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(py_d, "D = 4\n", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(py_e, "E = 5\n", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(py_f, "F = 6\n", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(py_g, "G = 7\n", 6U, 0644U, &err), FCI_OK);
    const char *py_multi_ent[1] = {"multi.py"};
    fci_dep_scan_result_t pm1, pm2;
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, py_multi_ent, 1U, NULL, 0U,
                               NULL, false, &pm1, &err), FCI_OK);
    EXPECT_EQ_U64(pm1.files_scanned, 9U);
    EXPECT_EQ_U64(fci_write_file_atomic(py_e, "E = 55\n", 7U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, py_multi_ent, 1U, NULL, 0U,
                               NULL, false, &pm2, &err), FCI_OK);
    EXPECT_TRUE(!fci_digest_eq(&pm1.combined_digest, &pm2.combined_digest));
    fci_dep_scan_result_free(&pm1);
    fci_dep_scan_result_free(&pm2);

    /* 3c. Dotted imports must hash parent package __init__.py files, and
     * relative imports must resolve the package init and imported submodule. */
    char py_dotted[FCI_MAX_PATH], py_rel[FCI_MAX_PATH], py_relsub[FCI_MAX_PATH];
    char py_sub_init[FCI_MAX_PATH], py_sub_c[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(py_dotted,  sizeof(py_dotted),  root, "dotted.py"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(py_rel,     sizeof(py_rel),     root, "pkg/rel.py"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(py_relsub,  sizeof(py_relsub),  root, "pkg/relsub.py"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(py_sub_init, sizeof(py_sub_init), root, "pkg/sub/__init__.py"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(py_sub_c,   sizeof(py_sub_c),   root, "pkg/sub/c.py"), FCI_OK);
    const char *py_dotted_body = "import pkg.a\n";
    const char *py_rel_body    = "from . import a\n";
    const char *py_relsub_body = "from .sub import c\n";
    EXPECT_EQ_U64(fci_write_file_atomic(py_dotted, py_dotted_body, strlen(py_dotted_body),
                                        0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(py_rel, py_rel_body, strlen(py_rel_body),
                                        0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(py_relsub, py_relsub_body, strlen(py_relsub_body),
                                        0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(py_sub_init, "SUB = 1\n", 8U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(py_sub_c, "SC = 1\n", 7U, 0644U, &err), FCI_OK);
    const char *py_dotted_ent[1] = {"dotted.py"};
    fci_dep_scan_result_t pd1, pd2;
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, py_dotted_ent, 1U, NULL, 0U,
                               NULL, false, &pd1, &err), FCI_OK);
    EXPECT_EQ_U64(pd1.files_scanned, 3U);
    EXPECT_EQ_U64(fci_write_file_atomic(py_init, "PKG = 2\n", 8U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, py_dotted_ent, 1U, NULL, 0U,
                               NULL, false, &pd2, &err), FCI_OK);
    EXPECT_TRUE(!fci_digest_eq(&pd1.combined_digest, &pd2.combined_digest));
    fci_dep_scan_result_free(&pd1);
    fci_dep_scan_result_free(&pd2);

    const char *py_rel_ent[1] = {"pkg/rel.py"};
    fci_dep_scan_result_t pr;
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, py_rel_ent, 1U, NULL, 0U,
                               NULL, false, &pr, &err), FCI_OK);
    EXPECT_EQ_U64(pr.files_scanned, 3U);
    fci_dep_scan_result_free(&pr);

    const char *py_relsub_ent[1] = {"pkg/relsub.py"};
    fci_dep_scan_result_t prs;
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, py_relsub_ent, 1U, NULL, 0U,
                               NULL, false, &prs, &err), FCI_OK);
    EXPECT_EQ_U64(prs.files_scanned, 4U);
    fci_dep_scan_result_free(&prs);

    /* 4. JS multi-line import { ... } from './dep.js' */
    char js_main[FCI_MAX_PATH], js_dep[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(js_main, sizeof(js_main), root, "entry.js"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(js_dep,  sizeof(js_dep),  root, "dep.js"), FCI_OK);
    const char *js_body =
        "import {\n"
        "  alpha,\n"
        "  beta\n"
        "} from './dep.js';\n";
    EXPECT_EQ_U64(fci_write_file_atomic(js_main, js_body, strlen(js_body), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(js_dep, "export const alpha = 1;\n", 24U, 0644U, &err), FCI_OK);
    const char *js_ent[1] = {"entry.js"};
    fci_dep_scan_result_t jsr;
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JS, root, js_ent, 1U, NULL, 0U, NULL, false, &jsr, &err), FCI_OK);
    EXPECT_EQ_U64(jsr.files_scanned, 2U);
    fci_dep_scan_result_free(&jsr);

    /* 4a. Static import/export split across lines/comments */
    char js_split[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(js_split, sizeof(js_split), root, "split.js"), FCI_OK);
    const char *js_split_body =
        "import x\n"
        "from './dep.js';\n"
        "import y from\n"
        "  './dep.js';\n"
        "import z from /* gap */ './dep.js';\n"
        "export *\n"
        "from './dep.js';\n";
    EXPECT_EQ_U64(fci_write_file_atomic(js_split, js_split_body, strlen(js_split_body),
                                        0644U, &err), FCI_OK);
    const char *js_split_ent[1] = {"split.js"};
    fci_dep_scan_result_t jsp;
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JS, root, js_split_ent, 1U, NULL, 0U,
                               NULL, false, &jsp, &err), FCI_OK);
    EXPECT_EQ_U64(jsp.files_scanned, 2U);
    EXPECT_EQ_U64(jsp.unresolved_system_includes, 0U);
    fci_dep_scan_result_free(&jsp);

    /* 4b. JS multiline dynamic import()/require() and comments between tokens */
    char js_dyn[FCI_MAX_PATH], js_req_dep[FCI_MAX_PATH], js_dyn_dep[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(js_dyn,     sizeof(js_dyn),     root, "dyn.js"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(js_req_dep, sizeof(js_req_dep), root, "req_dep.js"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(js_dyn_dep, sizeof(js_dyn_dep), root, "dyn_dep.js"), FCI_OK);
    const char *js_dyn_body =
        "/* import('./ghost.js') */\n"
        "const a = require\n"
        "  ( /* gap */ './req_dep.js' );\n"
        "const c = require('./dep.js');\n"
        "async function f() {\n"
        "  const b = await import(\n"
        "    `./dyn_dep.js`\n"
        "  );\n"
        "  return a.V + b.V + c.alpha;\n"
        "}\n";
    EXPECT_EQ_U64(fci_write_file_atomic(js_dyn, js_dyn_body, strlen(js_dyn_body),
                                        0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(js_req_dep, "export const V = 1;\n",
                                        strlen("export const V = 1;\n"), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(js_dyn_dep, "export const V = 2;\n",
                                        strlen("export const V = 2;\n"), 0644U, &err), FCI_OK);
    const char *js_dyn_ent[1] = {"dyn.js"};
    fci_dep_scan_result_t jd1, jd2;
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JS, root, js_dyn_ent, 1U, NULL, 0U,
                               NULL, false, &jd1, &err), FCI_OK);
    EXPECT_EQ_U64(jd1.files_scanned, 4U);
    EXPECT_EQ_U64(jd1.unresolved_system_includes, 0U);
    EXPECT_EQ_U64(fci_write_file_atomic(js_dyn_dep, "export const V = 9;\n",
                                        strlen("export const V = 9;\n"), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JS, root, js_dyn_ent, 1U, NULL, 0U,
                               NULL, false, &jd2, &err), FCI_OK);
    EXPECT_TRUE(!fci_digest_eq(&jd1.combined_digest, &jd2.combined_digest));
    fci_dep_scan_result_free(&jd1);
    fci_dep_scan_result_free(&jd2);

    /* 5. Binary #embed payload containing NUL bytes must be hashed without scanning */
    char emb_c[FCI_MAX_PATH], emb_bin[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(emb_c,   sizeof(emb_c),   root, "emb.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(emb_bin, sizeof(emb_bin), root, "data.bin"), FCI_OK);
    const char *emb_body = "static const unsigned char d[] = {\n#embed \"data.bin\"\n};\n";
    uint8_t bin1[8] = {0x00, '#', 'i', 'n', 'c', 0x00, 0x01, 0x02};
    uint8_t bin2[8] = {0x00, '#', 'i', 'n', 'c', 0x00, 0x01, 0x09};
    EXPECT_EQ_U64(fci_write_file_atomic(emb_c,   emb_body, strlen(emb_body), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(emb_bin, bin1,     sizeof(bin1),     0644U, &err), FCI_OK);
    const char *emb_ent[1] = {"emb.c"};
    fci_dep_scan_result_t er1, er2;
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_C, root, emb_ent, 1U, NULL, 0U, NULL, false, &er1, &err), FCI_OK);
    EXPECT_EQ_U64(er1.files_scanned, 2U);
    EXPECT_EQ_U64(fci_write_file_atomic(emb_bin, bin2, sizeof(bin2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_C, root, emb_ent, 1U, NULL, 0U, NULL, false, &er2, &err), FCI_OK);
    EXPECT_TRUE(!fci_digest_eq(&er1.combined_digest, &er2.combined_digest));
    fci_dep_scan_result_free(&er1);
    fci_dep_scan_result_free(&er2);

    (void)fci_remove_tree(root, NULL);
}
/* Regression coverage for the second pipeline scan/init audit batch. */
void test_pipeline_scan_audit_round2(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_pipe2_%llu",
                   (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);

    /* 1. Non-C relative search dirs resolve against relative_base (job cwd). */
    test_dep_write_rel(root, "relpy/sub/app.py", "import lib\n", &err);
    test_dep_write_rel(root, "relpy/sub/pylib/lib.py", "X = 1\n", &err);
    {
        char py_ws[FCI_MAX_PATH], py_cwd[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(py_ws, sizeof(py_ws), root, "relpy"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(py_cwd, sizeof(py_cwd), py_ws, "sub"), FCI_OK);
        const char *ent[1]  = {"sub/app.py"};
        const char *dirs[1] = {"pylib"};
        fci_dep_scan_c_opts_t opts;
        memset(&opts, 0, sizeof(opts));
        opts.relative_base = py_cwd;
        fci_dep_scan_result_t res;
        EXPECT_EQ_U64(fci_dep_scan_ex(FCI_LANG_PYTHON, py_ws, ent, 1U, dirs, 1U,
                                      &opts, NULL, true, &res, &err), FCI_OK);
        EXPECT_EQ_U64(res.files_scanned, 2U);
        EXPECT_TRUE(test_res_has_suffix(&res, "pylib/lib.py"));
        fci_dep_scan_result_free(&res);
    }
    test_dep_write_rel(root, "reljs/sub/main.js", "import 'pkg';\n", &err);
    test_dep_write_rel(root, "reljs/sub/jsdir/pkg.js", "export const x = 1;\n", &err);
    {
        char js_ws[FCI_MAX_PATH], js_cwd[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(js_ws, sizeof(js_ws), root, "reljs"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(js_cwd, sizeof(js_cwd), js_ws, "sub"), FCI_OK);
        const char *ent[1]  = {"sub/main.js"};
        const char *dirs[1] = {"jsdir"};
        fci_dep_scan_c_opts_t opts;
        memset(&opts, 0, sizeof(opts));
        opts.relative_base = js_cwd;
        fci_dep_scan_result_t res;
        EXPECT_EQ_U64(fci_dep_scan_ex(FCI_LANG_JS, js_ws, ent, 1U, dirs, 1U,
                                      &opts, NULL, true, &res, &err), FCI_OK);
        EXPECT_EQ_U64(res.files_scanned, 2U);
        EXPECT_TRUE(test_res_has_suffix(&res, "jsdir/pkg.js"));
        fci_dep_scan_result_free(&res);
    }

    /* 2. Go import prefix stripping beyond four leading segments. */
    test_dep_write_rel(root, "golong/main.go",
        "package main\nimport _ \"a/b/c/d/e/f\"\n", &err);
    test_dep_write_rel(root, "golong/f/f.go", "package f\n", &err);
    {
        const char *ent[1]  = {"golong/main.go"};
        const char *dirs[1] = {"golong"};
        fci_dep_scan_result_t res;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_GO, root, ent, 1U, dirs, 1U,
                                   NULL, false, &res, &err), FCI_OK);
        EXPECT_EQ_U64(res.files_scanned, 2U);
        fci_dep_scan_result_free(&res);
    }

    /* 3. Python dynamic imports: literal resolved, computed opaque. */
    test_dep_write_rel(root, "pydyn/app.py",
        "import importlib\n"
        "m = importlib.import_module(\"pkg.mod\")\n"
        "n = __import__(\"pkg.other\")\n", &err);
    test_dep_write_rel(root, "pydyn/pkg/mod.py", "M = 1\n", &err);
    test_dep_write_rel(root, "pydyn/pkg/other.py", "O = 1\n", &err);
    {
        const char *ent[1] = {"pydyn/app.py"};
        fci_dep_scan_result_t r1, r2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, ent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 3U);
        EXPECT_TRUE(!r1.has_opaque_dep);
        test_dep_write_rel(root, "pydyn/pkg/other.py", "O = 2\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, ent, 1U, NULL, 0U,
                                   NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);

        test_dep_write_rel(root, "pydyn/bad.py",
            "import importlib\n"
            "name = \"pkg.mod\"\n"
            "m = importlib.import_module(name)\n", &err);
        const char *bad_ent[1] = {"pydyn/bad.py"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, bad_ent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_TRUE(r1.has_opaque_dep);
        fci_dep_scan_result_free(&r1);

        test_dep_write_rel(root, "pydyn/fstr.py",
            "m = __import__(f\"pkg.{x}\")\n", &err);
        const char *fstr_ent[1] = {"pydyn/fstr.py"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_PYTHON, root, fstr_ent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_TRUE(r1.has_opaque_dep);
        fci_dep_scan_result_free(&r1);
    }

    /* 4. C# nested project directory namespace resolution + internal opaque. */
    test_dep_write_rel(root, "csnested/App/Models/User.cs",
        "namespace App.Models { public class User {} }\n", &err);
    test_dep_write_rel(root, "csnested/App/Services/Service.cs",
        "using App.Models;\npublic class Service {}\n", &err);
    {
        const char *ent[1] = {"csnested/App/Services/Service.cs"};
        fci_dep_scan_result_t r1, r2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_CSHARP, root, ent, 1U, NULL, 0U,
                                   NULL, true, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 2U);
        EXPECT_TRUE(!r1.has_opaque_dep);
        EXPECT_TRUE(test_res_has_suffix(&r1, "Models/User.cs"));
        test_dep_write_rel(root, "csnested/App/Models/User.cs",
            "namespace App.Models { public class User { int v = 1; } }\n", &err);
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_CSHARP, root, ent, 1U, NULL, 0U,
                                   NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);

        test_dep_write_rel(root, "csnested/App/Services/Bad.cs",
            "using App.Missing;\nclass Bad {}\n", &err);
        const char *bad_ent[1] = {"csnested/App/Services/Bad.cs"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_CSHARP, root, bad_ent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_TRUE(r1.has_opaque_dep);
        fci_dep_scan_result_free(&r1);

        test_dep_write_rel(root, "csnested/App/ServicesGood/Sys.cs",
            "using System;\nclass Sys {}\n", &err);
        const char *sys_ent[1] = {"csnested/App/ServicesGood/Sys.cs"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_CSHARP, root, sys_ent, 1U, NULL, 0U,
                                   NULL, false, &r1, &err), FCI_OK);
        EXPECT_TRUE(!r1.has_opaque_dep);
        fci_dep_scan_result_free(&r1);
    }

    /* 5. C++20 import/export module directives are recognized and opaque
     *    (while the same words inside strings/comments are not). */
    test_dep_write_rel(root, "cppmod/unit.cpp",
        "export module foo;\nimport bar;\n", &err);
    test_dep_write_rel(root, "cppmod/plain.cpp",
        "const char *s = \"import fake;\";\n"
        "// import fake;\n"
        "int v(void) { return 1; }\n", &err);
    {
        const char *ent[1] = {"cppmod/unit.cpp"};
        fci_dep_scan_result_t res;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_C, root, ent, 1U, NULL, 0U,
                                   NULL, false, &res, &err), FCI_OK);
        EXPECT_TRUE(res.has_import_directive);
        fci_dep_scan_result_free(&res);

        const char *plain[1] = {"cppmod/plain.cpp"};
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_C, root, plain, 1U, NULL, 0U,
                                   NULL, false, &res, &err), FCI_OK);
        EXPECT_TRUE(!res.has_import_directive);
        fci_dep_scan_result_free(&res);
    }

    /* 6. JS object-literal `}` followed by division must not start a regex
     *    that swallows a later require; block `}` followed by regex still works. */
    test_dep_write_rel(root, "jsobj/main.js",
        "const cfg = { ratio: 1 } / 2;\n"
        "const dep = require('./dep');\n"
        "if (cfg) {}\n"
        "/abc/.test('x');\n"
        "const dep2 = require('./dep2');\n", &err);
    test_dep_write_rel(root, "jsobj/dep.js", "module.exports = { v: 1 };\n", &err);
    test_dep_write_rel(root, "jsobj/dep2.js", "module.exports = { v: 2 };\n", &err);
    {
        const char *ent[1] = {"jsobj/main.js"};
        fci_dep_scan_result_t res;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_JS, root, ent, 1U, NULL, 0U,
                                   NULL, true, &res, &err), FCI_OK);
        EXPECT_EQ_U64(res.files_scanned, 3U);
        EXPECT_TRUE(!res.has_opaque_dep);
        EXPECT_TRUE(test_res_has_suffix(&res, "jsobj/dep.js"));
        EXPECT_TRUE(test_res_has_suffix(&res, "jsobj/dep2.js"));
        fci_dep_scan_result_free(&res);
    }

    (void)fci_remove_tree(root, NULL);
}
void test_init_scan_audit_round2(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH];
    fci_err_t err;
    init_test_root(root, sizeof(root), "audit2");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    fci_err_clear(&err);

    /* Go //go:embed assets become inputs of the generated go-build job. */
    init_test_write(root, "ws/go.mod", "module example.com/demo\n");
    init_test_write(root, "ws/cmd/main.go",
        "package main\n"
        "import _ \"embed\"\n"
        "//go:embed assets\n"
        "//go:embed all:secret\n"
        "var content embed.FS\n"
        "func main() {}\n");
    init_test_write(root, "ws/cmd/assets/msg.txt", "hello\n");
    init_test_write(root, "ws/cmd/assets/sub/inner.txt", "inner\n");
    init_test_write(root, "ws/cmd/secret/.hidden", "hidden\n");

    /* More than 32 Maven/Gradle modules must all be included. */
    init_test_write(root, "ws/pom.xml", "<project></project>\n");
    init_test_write(root, "ws/build.gradle.kts", "plugins {}\n");
    init_test_write(root, "ws/settings.gradle.kts", "rootProject.name = \"demo\"\n");
    for (unsigned m = 1U; m <= 40U; ++m) {
        char rel[128];
        (void)snprintf(rel, sizeof(rel), "ws/m%02u/pom.xml", m);
        init_test_write(root, rel, "<project></project>\n");
        (void)snprintf(rel, sizeof(rel), "ws/m%02u/build.gradle.kts", m);
        init_test_write(root, rel, "plugins {}\n");
    }

    fci_init_report_t r;
    memset(&r, 0, sizeof(r));
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    char *mj = NULL;
    size_t mjl = 0U;
    EXPECT_EQ_U64(fci_init_manifest_json(&r, &mj, &mjl, &err), FCI_OK);
    fci_pipeline_t p;
    memset(&p, 0, sizeof(p));
    EXPECT_EQ_U64(fci_manifest_parse_mem(mj, mjl, ws, &p, &err), FCI_OK);

    int32_t gi = fci_pipeline_find_job(&p, "go-build");
    EXPECT_TRUE(gi >= 0);
    if (gi >= 0) {
        const fci_job_t *j = &p.jobs[(size_t)gi];
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "cmd/assets"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "cmd/secret"));
    }
    int32_t ji = fci_pipeline_find_job(&p, "java-build");
    EXPECT_TRUE(ji >= 0);
    if (ji >= 0) {
        const fci_job_t *j = &p.jobs[(size_t)ji];
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/pom.xml"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "m40/pom.xml"));
        EXPECT_TRUE(init_test_job_has_item((const char *const *)j->outputs,
                                           j->outputs_count, "m40/target"));
    }
    int32_t gri = fci_pipeline_find_job(&p, "gradle-test");
    EXPECT_TRUE(gri >= 0);
    if (gri >= 0) {
        const fci_job_t *j = &p.jobs[(size_t)gri];
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                           "m40/build.gradle.kts"));
        EXPECT_TRUE(init_test_job_has_item((const char *const *)j->outputs,
                                           j->outputs_count, "m40/build"));
    }

    fci_pipeline_destroy(&p);
    free(mj);
    fci_init_report_free(&r);
    (void)fci_remove_tree(root, NULL);
}
void test_hook_dep_dir_hashes_cache_dirs(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_hookdir_%llu",
                   (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);
    test_dep_write_rel(root, "deps/target/.cache/state.txt", "v1\n", &err);

    char hp[1024];
    EXPECT_TRUE(test_json_escape(FASTCI_FAKE_HOOK, hp, sizeof(hp)));
    char reg_json[4096];
    int rn = snprintf(reg_json, sizeof(reg_json),
        "{\"hooks\":{\"h\":{\"command\":[\"%s\",\"--mode\",\"valid\",\"--dep\",\"deps\"],"
        "\"timeout_ms\":2000,\"max_output_bytes\":4096}}}", hp);
    EXPECT_TRUE(rn > 0 && (size_t)rn < sizeof(reg_json));
    fci_hook_registry_t reg;
    memset(&reg, 0, sizeof(reg));
    EXPECT_EQ_U64(fci_hook_registry_parse_mem(reg_json, (size_t)rn, root, &reg, &err), FCI_OK);
    const fci_hook_def_t *hook = fci_hook_registry_find(&reg, "h");
    EXPECT_TRUE(hook != NULL);
    if (hook != NULL) {
        fci_hook_request_t req;
        memset(&req, 0, sizeof(req));
        req.workspace_root = root;
        req.kind           = "dep";
        req.job_id         = "job1";
        fci_blake3_t h1, h2;
        fci_blake3_init(&h1);
        fci_err_clear(&err);
        EXPECT_EQ_U64(fci_hook_run_and_hash(hook, &req, NULL, FCI_STATCACHE_STRICT,
                                            &h1, NULL, &err), FCI_OK);
        fci_digest_t d1, d2;
        fci_blake3_final(&h1, &d1);
        test_dep_write_rel(root, "deps/target/.cache/state.txt", "v2\n", &err);
        fci_blake3_init(&h2);
        fci_err_clear(&err);
        EXPECT_EQ_U64(fci_hook_run_and_hash(hook, &req, NULL, FCI_STATCACHE_STRICT,
                                            &h2, NULL, &err), FCI_OK);
        fci_blake3_final(&h2, &d2);
        EXPECT_TRUE(!fci_digest_eq(&d1, &d2));
    }
    fci_hook_registry_free(&reg);
    (void)fci_remove_tree(root, NULL);
}
void test_sched_toolchain_truncated_uncacheable(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_tctrunc_%llu",
                   (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);
    test_dep_write_rel(root, "src.txt", "v1\n", &err);
#if defined(FCI_OS_WINDOWS)
    static const char k_json[] =
        "{\"name\":\"tctrunc\",\"cache_dir\":\".cache\",\"jobs\":[{\"id\":\"j\","
        "\"shell\":\"echo hi>out.txt\","
        "\"toolchain_cmd\":[\"cmd\",\"/c\","
        "\"for /L %i in (1,1,2000) do @echo xxxxxxxxxx\"],"
        "\"inputs\":[\"src.txt\"],\"outputs\":[\"out.txt\"]}]}";
#else
    static const char k_json[] =
        "{\"name\":\"tctrunc\",\"cache_dir\":\".cache\",\"jobs\":[{\"id\":\"j\","
        "\"shell\":\"echo hi > out.txt\","
        "\"toolchain_cmd\":[\"sh\",\"-c\","
        "\"i=0; while [ $i -lt 2000 ]; do echo xxxxxxxxxx; i=$((i+1)); done\"],"
        "\"inputs\":[\"src.txt\"],\"outputs\":[\"out.txt\"]}]}";
#endif
    fci_pipeline_t p;
    memset(&p, 0, sizeof(p));
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_json, sizeof(k_json) - 1U, root, &p, &err), FCI_OK);
    fci_sched_opts_t sopts;
    memset(&sopts, 0, sizeof(sopts));
    sopts.max_workers = 1U;
    sopts.use_cache   = true;
    sopts.fail_fast   = true;
    fci_run_summary_t s1, s2;
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s1, &err), FCI_OK);
    EXPECT_TRUE(s1.success && s1.jobs_passed == 1U);
    fci_run_summary_free(&s1);
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s2, &err), FCI_OK);
    EXPECT_TRUE(s2.success && s2.jobs_passed == 1U && s2.jobs_cached == 0U);
    fci_run_summary_free(&s2);
    fci_pipeline_destroy(&p);
    (void)fci_remove_tree(root, NULL);
}
void test_init_scan_empty_and_errors(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH], missing[FCI_MAX_PATH];
    char afile[FCI_MAX_PATH];
    init_test_root(root, sizeof(root), "empty");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(missing, sizeof(missing), root, "does-not-exist"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(afile, sizeof(afile), root, "plain.txt"), FCI_OK);
    fci_err_t mkerr;
    fci_err_clear(&mkerr);
    EXPECT_EQ_U64(fci_mkdir_p(ws, &mkerr), FCI_OK);
    init_test_write(root, "plain.txt", "not a dir");

    fci_init_report_t r1, r2;
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r1, &err), FCI_OK);
    EXPECT_EQ_U64(r1.ecosystems.count, 0U);
    EXPECT_EQ_U64(r1.files.count, 0U);
    EXPECT_EQ_U64((uint64_t)r1.manifest_present, 0U);
    EXPECT_EQ_U64(r1.step_count, 1U); /* legacy placeholder hello */
    EXPECT_EQ_U64(r1.cacheable_steps, 0U);
    EXPECT_EQ_U64(r1.uncacheable_steps, 1U);
    EXPECT_STREQ(r1.steps[0].id, "hello");
    EXPECT_TRUE(!r1.steps[0].cacheable);
    EXPECT_TRUE(strstr(r1.steps[0].reason, "no known build system") != NULL);
    EXPECT_EQ_U64(r1.saved_ms_low, 0U);
    EXPECT_EQ_U64(r1.saved_ms_high, 0U);
    EXPECT_STREQ(r1.confidence, "low");
    EXPECT_TRUE(strstr(r1.basis, "no cacheable steps") != NULL);
    EXPECT_TRUE(strstr(r1.basis, "not a benchmark") != NULL);

    /* deterministic JSON report */
    char  *j1 = NULL, *j2 = NULL;
    size_t j1l = 0U, j2l = 0U;
    EXPECT_EQ_U64(fci_init_report_to_json(&r1, &j1, &j1l, &err), FCI_OK);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r2, &err), FCI_OK);
    EXPECT_EQ_U64(fci_init_report_to_json(&r2, &j2, &j2l, &err), FCI_OK);
    EXPECT_EQ_U64(j1l, j2l);
    EXPECT_TRUE(j1 != NULL && j2 != NULL && memcmp(j1, j2, j1l) == 0);
    EXPECT_EQ_U64(r1.saved_ms_low, r2.saved_ms_low);
    EXPECT_EQ_U64(r1.saved_ms_high, r2.saved_ms_high);

    JsonArena *ja = json_arena_create(NULL, 64U * 1024U);
    EXPECT_TRUE(ja != NULL);
    JsonError je = JSON_OK;
    JsonValue *rootj = json_parse(ja, j1, j1l, &je);
    EXPECT_TRUE(rootj != NULL && json_is_object(rootj));
    JsonValue *manifestj = NULL;
    EXPECT_TRUE(json_obj_get(rootj, "manifest", &manifestj) == JSON_OK);
    bool present = true;
    EXPECT_TRUE(init_test_json_bool(manifestj, "present", &present));
    EXPECT_TRUE(!present);
    JsonValue *stepsj = NULL;
    EXPECT_TRUE(json_obj_get(rootj, "steps", &stepsj) == JSON_OK);
    uint32_t nsteps = 0U;
    EXPECT_TRUE(json_get_arr_len(stepsj, &nsteps) == JSON_OK);
    EXPECT_EQ_U64(nsteps, 1U);
    JsonValue *stepj = init_test_find_step(rootj, "hello");
    EXPECT_TRUE(stepj != NULL);
    bool cacheable = true;
    EXPECT_TRUE(init_test_json_bool(stepj, "cacheable", &cacheable));
    EXPECT_TRUE(!cacheable);
    JsonValue *estj = NULL;
    EXPECT_TRUE(json_obj_get(rootj, "estimate", &estj) == JSON_OK);
    int64_t est_lo = -1, est_hi = -1;
    JsonValue *vlo = NULL, *vhi = NULL;
    EXPECT_TRUE(json_obj_get(estj, "saved_ms_low", &vlo) == JSON_OK);
    EXPECT_TRUE(json_obj_get(estj, "saved_ms_high", &vhi) == JSON_OK);
    EXPECT_TRUE(json_get_int(vlo, &est_lo) == JSON_OK);
    EXPECT_TRUE(json_get_int(vhi, &est_hi) == JSON_OK);
    EXPECT_EQ_U64((uint64_t)est_lo, 0U);
    EXPECT_EQ_U64((uint64_t)est_hi, 0U);
    JsonValue *confj = NULL;
    const char *confs = NULL;
    uint32_t confl = 0U;
    EXPECT_TRUE(json_obj_get(estj, "confidence", &confj) == JSON_OK);
    EXPECT_TRUE(json_get_string(confj, &confs, &confl) == JSON_OK);
    EXPECT_EQ_U64(confl, 3U);
    EXPECT_TRUE(memcmp(confs, "low", 3U) == 0);
    json_arena_destroy(ja);

    /* generated manifest fallback is the legacy hello job and validates */
    char  *mj = NULL;
    size_t mjl = 0U;
    EXPECT_EQ_U64(fci_init_manifest_json(&r1, &mj, &mjl, &err), FCI_OK);
    fci_pipeline_t pipe;
    memset(&pipe, 0, sizeof(pipe));
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(mj, mjl, ws, &pipe, &err), FCI_OK);
    EXPECT_EQ_U64(pipe.job_count, 1U);
    EXPECT_STREQ(pipe.jobs[0].id, "hello");
    EXPECT_TRUE(!pipe.jobs[0].cacheable);
    fci_pipeline_destroy(&pipe);
    free(mj);
    free(j1);
    free(j2);
    fci_init_report_free(&r1);
    fci_init_report_free(&r2);

    /* missing root */
    fci_err_clear(&err);
    EXPECT_TRUE(fci_init_scan(missing, NULL, true, &r1, &err) != FCI_OK);
    EXPECT_TRUE(strstr(err.msg, "not found") != NULL);
    /* root that is a regular file */
    fci_err_clear(&err);
    EXPECT_TRUE(fci_init_scan(afile, NULL, true, &r1, &err) != FCI_OK);
    EXPECT_TRUE(strstr(err.msg, "not a directory") != NULL);
    /* explicit missing manifest */
    fci_err_clear(&err);
    EXPECT_TRUE(fci_init_scan(ws, missing, true, &r1, &err) != FCI_OK);
    EXPECT_TRUE(strstr(err.msg, "manifest not found") != NULL);
    /* explicit manifest path is a directory */
    fci_err_clear(&err);
    EXPECT_TRUE(fci_init_scan(ws, ws, true, &r1, &err) != FCI_OK);
    EXPECT_TRUE(strstr(err.msg, "not a file") != NULL);
    /* malformed existing manifest */
    init_test_write(root, "badws/fastci.json", "{not valid json");
    char badws[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(badws, sizeof(badws), root, "badws"), FCI_OK);
    fci_err_clear(&err);
    EXPECT_TRUE(fci_init_scan(badws, NULL, true, &r1, &err) != FCI_OK);
    EXPECT_TRUE(err.msg[0] != '\0');

    (void)fci_remove_tree(root, NULL);
}
void test_init_scan_cmake_and_manifest_builder(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH];
    init_test_root(root, sizeof(root), "cmake");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    init_test_write(root, "ws/CMakeLists.txt", "cmake_minimum_required(VERSION 3.20)\n");
    init_test_write(root, "ws/src/main.c", "int main(void) { return 0; }\n");
    init_test_write(root, "ws/src/util.c", "int util(void) { return 42; }\n");
    init_test_write(root, "ws/include/util.h", "#define UTIL_H 1\n");

    size_t len_main = 0U, len_util = 0U, len_hdr = 0U;
    char pm[FCI_MAX_PATH], pu[FCI_MAX_PATH], ph[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(pm, sizeof(pm), ws, "src/main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(pu, sizeof(pu), ws, "src/util.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ph, sizeof(ph), ws, "include/util.h"), FCI_OK);
    char *rm = init_test_read(pm, &len_main);
    char *ru = init_test_read(pu, &len_util);
    char *rh = init_test_read(ph, &len_hdr);
    EXPECT_TRUE(rm != NULL && ru != NULL && rh != NULL);
    uint64_t expected_bytes = (uint64_t)len_main + (uint64_t)len_util + (uint64_t)len_hdr;
    free(rm);
    free(ru);
    free(rh);

    fci_init_report_t r;
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)r.manifest_present, 0U);
    EXPECT_EQ_U64(r.ecosystems.count, 1U);
    EXPECT_STREQ(r.ecosystems.paths[0], "cmake");
    EXPECT_EQ_U64(r.files.count, 1U);
    EXPECT_STREQ(r.files.paths[0], "CMakeLists.txt");
    EXPECT_EQ_U64(r.step_count, 2U);
    EXPECT_EQ_U64(r.cacheable_steps, 1U);
    EXPECT_EQ_U64(r.uncacheable_steps, 1U);
    EXPECT_EQ_U64(r.source_files, 3U);
    EXPECT_EQ_U64(r.source_bytes, expected_bytes);
    EXPECT_EQ_U64(r.workspace_files, 4U);
    EXPECT_EQ_U64(r.build_files, 1U);
    EXPECT_EQ_U64((uint64_t)r.existing_stats_available, 0U);
    int bi = init_test_find_step_index(&r, "c-build");
    int ti = init_test_find_step_index(&r, "c-test");
    EXPECT_TRUE(bi >= 0 && ti >= 0);
    const fci_init_step_t *bstep = &r.steps[(size_t)bi];
    const fci_init_step_t *tstep = &r.steps[(size_t)ti];
    EXPECT_TRUE(bstep->cacheable);
    EXPECT_TRUE(!tstep->cacheable);
    EXPECT_STREQ(bstep->source, "suggested");
    EXPECT_EQ_U64(bstep->inputs_count, 6U);
    EXPECT_EQ_U64(bstep->outputs_count, 1U);
    EXPECT_TRUE(strstr(bstep->reason, "inputs") != NULL);
    EXPECT_TRUE(strstr(bstep->reason, "outputs") != NULL);
    EXPECT_TRUE(strstr(bstep->reason, "CMake") != NULL);
    EXPECT_TRUE(strstr(tstep->reason, "no inputs") != NULL);
    EXPECT_TRUE(strstr(tstep->reason, "uncacheable") != NULL);
    EXPECT_TRUE(r.saved_ms_low >= 100U);
    EXPECT_TRUE(r.saved_ms_high > r.saved_ms_low);
    EXPECT_EQ_U64(r.saved_ms_low % 100U, 0U);
    EXPECT_EQ_U64(r.saved_ms_high % 100U, 0U);
    EXPECT_STREQ(r.confidence, "low");
    EXPECT_TRUE(strstr(r.basis, "heuristic v1") != NULL);
    EXPECT_TRUE(strstr(r.basis, "not a benchmark") != NULL);

    /* discovery must not create or modify workspace files */
    char manifest_in_ws[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(manifest_in_ws, sizeof(manifest_in_ws), ws, "fastci.json"), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(manifest_in_ws));

    /* JSON schema + deterministic repeat */
    char *j1 = NULL, *j2 = NULL;
    size_t j1l = 0U, j2l = 0U;
    EXPECT_EQ_U64(fci_init_report_to_json(&r, &j1, &j1l, &err), FCI_OK);
    fci_init_report_t r2;
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r2, &err), FCI_OK);
    EXPECT_EQ_U64(fci_init_report_to_json(&r2, &j2, &j2l, &err), FCI_OK);
    EXPECT_EQ_U64(j1l, j2l);
    EXPECT_TRUE(j1 != NULL && j2 != NULL && memcmp(j1, j2, j1l) == 0);
    fci_init_report_free(&r2);

    JsonArena *ja = json_arena_create(NULL, 64U * 1024U);
    EXPECT_TRUE(ja != NULL);
    JsonError je = JSON_OK;
    JsonValue *rj = json_parse(ja, j1, j1l, &je);
    EXPECT_TRUE(rj != NULL && json_is_object(rj));
    JsonValue *wsj = NULL, *detj = NULL, *statsj = NULL, *estj = NULL;
    const char *wss = NULL;
    uint32_t wsl = 0U;
    EXPECT_TRUE(json_obj_get(rj, "workspace", &wsj) == JSON_OK);
    EXPECT_TRUE(json_get_string(wsj, &wss, &wsl) == JSON_OK);
    EXPECT_EQ_U64(wsl, strlen(ws));
    EXPECT_TRUE(memcmp(wss, ws, wsl) == 0);
    EXPECT_TRUE(json_obj_get(rj, "detected", &detj) == JSON_OK);
    JsonValue *ecoarr = NULL;
    EXPECT_TRUE(json_obj_get(detj, "ecosystems", &ecoarr) == JSON_OK);
    uint32_t nco = 0U;
    EXPECT_TRUE(json_get_arr_len(ecoarr, &nco) == JSON_OK);
    EXPECT_EQ_U64(nco, 1U);
    JsonValue *ecoval = NULL;
    const char *ecos = NULL;
    uint32_t ecol = 0U;
    EXPECT_TRUE(json_arr_get(ecoarr, 0U, &ecoval) == JSON_OK);
    EXPECT_TRUE(json_get_string(ecoval, &ecos, &ecol) == JSON_OK);
    EXPECT_EQ_U64(ecol, 5U);
    EXPECT_TRUE(memcmp(ecos, "cmake", 5U) == 0);
    EXPECT_TRUE(json_obj_get(rj, "stats", &statsj) == JSON_OK);
    JsonValue *sfv = NULL;
    int64_t sf = -1;
    EXPECT_TRUE(json_obj_get(statsj, "source_files", &sfv) == JSON_OK);
    EXPECT_TRUE(json_get_int(sfv, &sf) == JSON_OK);
    EXPECT_EQ_U64((uint64_t)sf, 3U);
    JsonValue *exj = NULL;
    EXPECT_TRUE(json_obj_get(statsj, "existing_fastci_stats", &exj) == JSON_OK);
    bool avail = true;
    EXPECT_TRUE(init_test_json_bool(exj, "available", &avail));
    EXPECT_TRUE(!avail);
    JsonValue *sbj = init_test_find_step(rj, "c-build");
    JsonValue *stj = init_test_find_step(rj, "c-test");
    EXPECT_TRUE(sbj != NULL && stj != NULL);
    bool bc = false, tc = true;
    EXPECT_TRUE(init_test_json_bool(sbj, "cacheable", &bc));
    EXPECT_TRUE(init_test_json_bool(stj, "cacheable", &tc));
    EXPECT_TRUE(bc && !tc);
    JsonValue *srcj = NULL;
    const char *srcs = NULL;
    uint32_t srcl = 0U;
    EXPECT_TRUE(json_obj_get(sbj, "source", &srcj) == JSON_OK);
    EXPECT_TRUE(json_get_string(srcj, &srcs, &srcl) == JSON_OK);
    EXPECT_EQ_U64(srcl, 9U);
    EXPECT_TRUE(memcmp(srcs, "suggested", 9U) == 0);
    EXPECT_TRUE(json_obj_get(rj, "estimate", &estj) == JSON_OK);
    int64_t lo = -1, hi = -1;
    JsonValue *lov = NULL, *hiv = NULL;
    EXPECT_TRUE(json_obj_get(estj, "saved_ms_low", &lov) == JSON_OK);
    EXPECT_TRUE(json_obj_get(estj, "saved_ms_high", &hiv) == JSON_OK);
    EXPECT_TRUE(json_get_int(lov, &lo) == JSON_OK);
    EXPECT_TRUE(json_get_int(hiv, &hi) == JSON_OK);
    EXPECT_EQ_U64((uint64_t)lo, r.saved_ms_low);
    EXPECT_EQ_U64((uint64_t)hi, r.saved_ms_high);
    json_arena_destroy(ja);

    /* generated manifest validates with the real parser and matches classification */
    char  *mj = NULL;
    size_t mjl = 0U;
    EXPECT_EQ_U64(fci_init_manifest_json(&r, &mj, &mjl, &err), FCI_OK);
    fci_pipeline_t pipe;
    memset(&pipe, 0, sizeof(pipe));
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(mj, mjl, ws, &pipe, &err), FCI_OK);
    EXPECT_EQ_U64(pipe.job_count, 2U);
    EXPECT_STREQ(pipe.jobs[0].id, "c-build");
    EXPECT_TRUE(pipe.jobs[0].cacheable);
    EXPECT_EQ_U64(pipe.jobs[0].inputs_count, 6U);
    EXPECT_EQ_U64(pipe.jobs[0].outputs_count, 1U);
    EXPECT_EQ_U64((uint64_t)pipe.jobs[0].scan_deps_lang, (uint64_t)FCI_LANG_C);
    EXPECT_EQ_U64(pipe.jobs[0].include_dirs_count, 2U);
    EXPECT_STREQ(pipe.jobs[1].id, "c-test");
    EXPECT_TRUE(!pipe.jobs[1].cacheable);
    EXPECT_EQ_U64(pipe.jobs[1].dep_count, 1U);
    fci_pipeline_destroy(&pipe);
    free(mj);
    free(j1);
    free(j2);
    fci_init_report_free(&r);
    (void)fci_remove_tree(root, NULL);
}
void test_init_scan_make_meson_ninja_xcode(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH];
    fci_err_t err;
    fci_init_report_t r;

    /* Makefile with a test target */
    init_test_root(root, sizeof(root), "make");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    init_test_write(root, "ws/Makefile", "all:\n\techo all\ntest:\n\techo test\n");
    init_test_write(root, "ws/src/main.c", "int main(void) { return 0; }\n");
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    EXPECT_EQ_U64(r.ecosystems.count, 1U);
    EXPECT_STREQ(r.ecosystems.paths[0], "make");
    EXPECT_EQ_U64(r.files.count, 1U);
    EXPECT_STREQ(r.files.paths[0], "Makefile");
    int mb = init_test_find_step_index(&r, "make-build");
    int mt = init_test_find_step_index(&r, "make-test");
    EXPECT_TRUE(mb >= 0 && mt >= 0);
    EXPECT_TRUE(r.steps[(size_t)mb].cacheable);
    EXPECT_TRUE(!r.steps[(size_t)mt].cacheable);
    EXPECT_TRUE(strstr(r.steps[(size_t)mb].reason, "no outputs") != NULL);
    EXPECT_TRUE(strstr(r.steps[(size_t)mt].reason, "test") != NULL);
    EXPECT_STREQ(r.steps[(size_t)mt].command, "make test");
    fci_init_report_free(&r);
    (void)fci_remove_tree(root, NULL);

    /* Meson */
    init_test_root(root, sizeof(root), "meson");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    init_test_write(root, "ws/meson.build", "project('demo', 'c')\n");
    init_test_write(root, "ws/src/a.c", "int a(void) { return 1; }\n");
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    EXPECT_EQ_U64(r.ecosystems.count, 1U);
    EXPECT_STREQ(r.ecosystems.paths[0], "meson");
    int meb = init_test_find_step_index(&r, "meson-build");
    int met = init_test_find_step_index(&r, "meson-test");
    EXPECT_TRUE(meb >= 0 && met >= 0);
    EXPECT_TRUE(r.steps[(size_t)meb].cacheable);
    EXPECT_TRUE(!r.steps[(size_t)met].cacheable);
    EXPECT_EQ_U64(r.steps[(size_t)meb].outputs_count, 1U);
    fci_init_report_free(&r);
    (void)fci_remove_tree(root, NULL);

    /* Ninja-only workspace gets a cacheable log-only build suggestion */
    init_test_root(root, sizeof(root), "ninja");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    init_test_write(root, "ws/build.ninja", "rule cc\n  command = cc\n");
    init_test_write(root, "ws/src/a.c", "int a(void) { return 1; }\n");
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    EXPECT_EQ_U64(r.ecosystems.count, 1U);
    EXPECT_STREQ(r.ecosystems.paths[0], "ninja");
    int nb = init_test_find_step_index(&r, "ninja-build");
    EXPECT_TRUE(nb >= 0);
    EXPECT_TRUE(r.steps[(size_t)nb].cacheable);
    EXPECT_TRUE(strstr(r.steps[(size_t)nb].reason, "no outputs") != NULL);
    fci_init_report_free(&r);
    (void)fci_remove_tree(root, NULL);

    /* Xcode project */
    init_test_root(root, sizeof(root), "xcode");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    init_test_write(root, "ws/App.xcodeproj/project.pbxproj", "// pbx\n");
    init_test_write(root, "ws/App/Sources.swift", "struct S {}\n");
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    EXPECT_EQ_U64(r.ecosystems.count, 1U);
    EXPECT_STREQ(r.ecosystems.paths[0], "xcode");
    EXPECT_EQ_U64(r.files.count, 1U);
    EXPECT_STREQ(r.files.paths[0], "App.xcodeproj/project.pbxproj");
    int xb = init_test_find_step_index(&r, "xcode-build");
    EXPECT_TRUE(xb >= 0);
    EXPECT_TRUE(!r.steps[(size_t)xb].cacheable);
    EXPECT_TRUE(strstr(r.steps[(size_t)xb].reason, "opaque") != NULL);
    EXPECT_TRUE(strstr(r.steps[(size_t)xb].reason, "xcodebuild") != NULL);
    fci_init_report_free(&r);
    (void)fci_remove_tree(root, NULL);

    /* Linux kernel Makefile gets a refined out-of-tree build manifest. */
    init_test_root(root, sizeof(root), "linuxkernel");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    init_test_write(root, "ws/Makefile",
                    "VERSION = 6\nPATCHLEVEL = 12\nSUBLEVEL = 0\n"
                    "all:\n\techo build\ntest:\n\techo test\n");
    init_test_write(root, "ws/Kconfig", "mainmenu \"Kernel\"\n");
    init_test_write(root, "ws/Kbuild", "obj-y += init/\n");
    init_test_write(root, "ws/arch/x86/Kconfig", "config X86\n\tbool\n");
    init_test_write(root, "ws/kernel/fork.c", "int fork(void) { return 0; }\n");
    init_test_write(root, "ws/scripts/Makefile.build", "all:\n");
    init_test_write(root, "ws/include/linux/init.h", "#define INIT 1\n");
    init_test_write(root, "ws/init/main.c", "int main(void) { return 0; }\n");
    init_test_write(root, "ws/drivers/base/driver.c", "int d(void) { return 1; }\n");
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    EXPECT_EQ_U64(r.manifest_present, 0U);
    EXPECT_EQ_U64(r.ecosystems.count, 2U);
    EXPECT_STREQ(r.ecosystems.paths[0], "make");
    EXPECT_STREQ(r.ecosystems.paths[1], "linux-kernel");
    EXPECT_EQ_U64(r.step_count, 1U);
    int kb = init_test_find_step_index(&r, "linux-kernel-build");
    EXPECT_TRUE(kb == 0);
    EXPECT_TRUE(r.steps[0].cacheable);
    EXPECT_TRUE(r.steps[0].outputs_count == 1U);
    EXPECT_TRUE(r.steps[0].inputs_count >= 6U);
    EXPECT_TRUE(strstr(r.steps[0].command, ".fastci-kernel-build") != NULL);
    EXPECT_TRUE(strstr(r.steps[0].command, "defconfig") != NULL);
    EXPECT_TRUE(strstr(r.steps[0].reason, "Linux kernel") != NULL);
    EXPECT_TRUE(strstr(r.steps[0].reason, "outputs") != NULL);
    char  *kmj = NULL;
    size_t kmjl = 0U;
    EXPECT_EQ_U64(fci_init_manifest_json(&r, &kmj, &kmjl, &err), FCI_OK);
    fci_pipeline_t kpipe;
    memset(&kpipe, 0, sizeof(kpipe));
    EXPECT_EQ_U64(fci_manifest_parse_mem(kmj, kmjl, ws, &kpipe, &err), FCI_OK);
    EXPECT_EQ_U64(kpipe.job_count, 1U);
    EXPECT_STREQ(kpipe.jobs[0].id, "linux-kernel-build");
    EXPECT_TRUE(kpipe.jobs[0].cacheable);
    EXPECT_EQ_U64(kpipe.jobs[0].outputs_count, 1U);
    EXPECT_STREQ(kpipe.jobs[0].outputs[0], ".fastci-kernel-build");
    EXPECT_TRUE(kpipe.jobs[0].inputs_count >= 6U);
    EXPECT_TRUE(init_test_job_has_item(kpipe.jobs[0].inputs,
                                       kpipe.jobs[0].inputs_count, "Kbuild"));
    fci_pipeline_destroy(&kpipe);
    free(kmj);
    fci_init_report_free(&r);
    (void)fci_remove_tree(root, NULL);
}
void test_init_scan_other_ecosystems(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH];
    fci_err_t err;
    fci_init_report_t r;
    init_test_root(root, sizeof(root), "ecos");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    init_test_write(root, "ws/Cargo.toml", "[workspace]\nmembers = [\"crates/a\"]\n");
    init_test_write(root, "ws/src/lib.rs", "pub fn f() {}\n");
    init_test_write(root, "ws/pyproject.toml", "[project]\nname = \"demo\"\n");
    init_test_write(root, "ws/go.mod", "module example.com/demo\n");
    init_test_write(root, "ws/build.zig", "pub fn build(b: *Build) void {}\n");
    init_test_write(root, "ws/pom.xml", "<project></project>\n");
    init_test_write(root, "ws/build.gradle.kts", "plugins {}\n");
    init_test_write(root, "ws/settings.gradle.kts", "rootProject.name = \"demo\"\n");
    init_test_write(root, "ws/App.csproj", "<Project></Project>\n");
    init_test_write(root, "ws/Demo.sln", "Microsoft Visual Studio Solution File\n");
    init_test_write(root, "ws/Program.cs", "class P {}\n");
    init_test_write(root, "ws/Package.swift", "// swift-tools-version: 5.9\n");
    init_test_write(root, "ws/Sources/demo/main.swift", "print(1)\n");
    init_test_write(root, "ws/script.py", "print(1)\n");
    init_test_write(root, "ws/cmd/main.go", "package main\n");
    init_test_write(root, "ws/zigsrc/main.zig", "pub fn main() void {}\n");

    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)r.manifest_present, 0U);
    /* ecosystems detection order is fixed */
    const char *const eco_expected[] = {
        "cargo", "go", "zig", "python", "maven", "gradle", "dotnet", "swift"
    };
    EXPECT_EQ_U64(r.ecosystems.count, sizeof(eco_expected) / sizeof(eco_expected[0]));
    for (size_t i = 0U; i < sizeof(eco_expected) / sizeof(eco_expected[0]); ++i) {
        EXPECT_STREQ(r.ecosystems.paths[i], eco_expected[i]);
    }
    int rb = init_test_find_step_index(&r, "rust-build");
    int rt = init_test_find_step_index(&r, "rust-test");
    int gb = init_test_find_step_index(&r, "go-build");
    int gt = init_test_find_step_index(&r, "go-test");
    int zb = init_test_find_step_index(&r, "zig-build");
    int zt = init_test_find_step_index(&r, "zig-test");
    int pb = init_test_find_step_index(&r, "python-test");
    int jb = init_test_find_step_index(&r, "java-build");
    int jt = init_test_find_step_index(&r, "java-test");
    int gr = init_test_find_step_index(&r, "gradle-test");
    int db = init_test_find_step_index(&r, "dotnet-build");
    int dt = init_test_find_step_index(&r, "dotnet-test");
    int sb = init_test_find_step_index(&r, "swift-build");
    int stt = init_test_find_step_index(&r, "swift-test");
    EXPECT_TRUE(rb >= 0 && rt >= 0 && gb >= 0 && gt >= 0 && zb >= 0 && zt >= 0);
    EXPECT_TRUE(pb >= 0 && jb >= 0 && jt >= 0 && gr >= 0 && db >= 0 && dt >= 0);
    EXPECT_TRUE(sb >= 0 && stt >= 0);
    EXPECT_TRUE(r.steps[(size_t)rb].cacheable);
    EXPECT_TRUE(!r.steps[(size_t)rt].cacheable);
    EXPECT_TRUE(strstr(r.steps[(size_t)rb].reason, "workspace") != NULL);
    EXPECT_TRUE(r.steps[(size_t)gb].cacheable);
    EXPECT_TRUE(!r.steps[(size_t)gt].cacheable);
    EXPECT_TRUE(r.steps[(size_t)zb].cacheable);
    EXPECT_TRUE(!r.steps[(size_t)zt].cacheable);
    EXPECT_TRUE(r.steps[(size_t)pb].cacheable);
    EXPECT_TRUE(r.steps[(size_t)jb].cacheable);
    EXPECT_TRUE(!r.steps[(size_t)jt].cacheable);
    EXPECT_TRUE(r.steps[(size_t)gr].cacheable);
    EXPECT_TRUE(r.steps[(size_t)db].cacheable);
    EXPECT_TRUE(!r.steps[(size_t)dt].cacheable);
    EXPECT_TRUE(strstr(r.steps[(size_t)db].reason, "project/solution") != NULL);
    EXPECT_TRUE(r.steps[(size_t)sb].cacheable);
    EXPECT_TRUE(!r.steps[(size_t)stt].cacheable);
    EXPECT_TRUE(r.cacheable_steps == 8U);
    EXPECT_TRUE(r.uncacheable_steps == 6U);
    /* files are sorted and include nested project files */
    for (size_t i = 1U; i < r.files.count; ++i) {
        EXPECT_TRUE(strcmp(r.files.paths[i - 1U], r.files.paths[i]) < 0);
    }
    EXPECT_TRUE(strstr(r.basis, "not a benchmark") != NULL);
    char *emj = NULL;
    size_t emjl = 0U;
    EXPECT_EQ_U64(fci_init_manifest_json(&r, &emj, &emjl, &err), FCI_OK);
    EXPECT_TRUE(emj != NULL);
    EXPECT_TRUE(strstr(emj, "**/*.rs") != NULL);
    EXPECT_TRUE(strstr(emj, "**/*.go") != NULL);
    EXPECT_TRUE(strstr(emj, "**/*.zig") != NULL);
    EXPECT_TRUE(strstr(emj, "**/*.py") != NULL);
    EXPECT_TRUE(strstr(emj, "**/*.cs") != NULL);
    EXPECT_TRUE(strstr(emj, "\"target/release\"") != NULL);
    EXPECT_TRUE(strstr(emj, "\"bin\"") != NULL);
    EXPECT_TRUE(strstr(emj, "\"obj\"") != NULL);
    EXPECT_TRUE(strstr(emj, "\".build\"") != NULL);
    fci_pipeline_t epipe;
    memset(&epipe, 0, sizeof(epipe));
    EXPECT_EQ_U64(fci_manifest_parse_mem(emj, emjl, ws, &epipe, &err), FCI_OK);
    EXPECT_TRUE(epipe.job_count >= 10U);
    fci_pipeline_destroy(&epipe);
    free(emj);
    fci_init_report_free(&r);

    /* setup.py-only Python workspace and gradle settings-only workspace */
    init_test_root(root, sizeof(root), "pysetup");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    init_test_write(root, "ws/setup.py", "from setuptools import setup\n");
    init_test_write(root, "ws/settings.gradle", "rootProject.name = 'demo'\n");
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    EXPECT_EQ_U64(r.ecosystems.count, 2U);
    EXPECT_STREQ(r.ecosystems.paths[0], "python");
    EXPECT_STREQ(r.ecosystems.paths[1], "gradle");
    int pt = init_test_find_step_index(&r, "python-test");
    int gt2 = init_test_find_step_index(&r, "gradle-test");
    EXPECT_TRUE(pt >= 0 && gt2 >= 0);
    EXPECT_TRUE(r.steps[(size_t)pt].cacheable);
    EXPECT_TRUE(r.steps[(size_t)gt2].cacheable);
    char  *mj = NULL;
    size_t mjl = 0U;
    EXPECT_EQ_U64(fci_init_manifest_json(&r, &mj, &mjl, &err), FCI_OK);
    EXPECT_TRUE(mj != NULL && strstr(mj, "setup.py") != NULL);
    EXPECT_TRUE(strstr(mj, "settings.gradle") != NULL);
    free(mj);
    fci_init_report_free(&r);
    (void)fci_remove_tree(root, NULL);
}
void test_init_scan_refined_manifest_details(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH];
    fci_err_t err;
    fci_init_report_t r;
    char *mj = NULL;
    size_t mjl = 0U;
    fci_pipeline_t p;

    /* Workspace A: source globs, lock/manifest inputs, exclusions and outputs. */
    init_test_root(root, sizeof(root), "refineda");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    init_test_write(root, "ws/Cargo.toml", "[workspace]\nmembers = [\"crates/a\"]\n");
    init_test_write(root, "ws/Cargo.lock", "# lock\n");
    init_test_write(root, "ws/rust-toolchain.toml", "[toolchain]\nchannel = \"stable\"\n");
    init_test_write(root, "ws/.cargo/config.toml", "[build]\n");
    init_test_write(root, "ws/crates/a/Cargo.toml", "[package]\nname = \"a\"\n");
    init_test_write(root, "ws/crates/a/src/lib.rs", "pub fn f() {}\n");
    init_test_write(root, "ws/target/generated.rs", "// generated\n");
    init_test_write(root, "ws/go.mod", "module example.com/demo\n");
    init_test_write(root, "ws/go.sum", "example.com/x v1.0.0 h1:abc\n");
    init_test_write(root, "ws/go.work", "go 1.22\nuse .\n");
    init_test_write(root, "ws/cmd/main.go", "package main\n");
    init_test_write(root, "ws/build.zig", "pub fn build(b: *Build) void {}\n");
    init_test_write(root, "ws/build.zig.zon", ".{ .name = \"demo\" }\n");
    init_test_write(root, "ws/zigsrc/main.zig", "pub fn main() void {}\n");
    init_test_write(root, "ws/pyproject.toml", "[project]\nname = \"demo\"\n");
    init_test_write(root, "ws/pytest.ini", "[pytest]\n");
    init_test_write(root, "ws/tox.ini", "[tox]\n");
    init_test_write(root, "ws/pkg/a.py", "print(1)\n");
    init_test_write(root, "ws/pkg/b.pyi", "x: int\n");
    init_test_write(root, "ws/.venv/lib/x.py", "print(2)\n");
    init_test_write(root, "ws/pkg/__pycache__/a.pyc", "bytecode\n");
    init_test_write(root, "ws/CMakeLists.txt", "cmake_minimum_required(VERSION 3.20)\n");
    init_test_write(root, "ws/nested/CMakeLists.txt", "add_library(extra extra.cpp)\n");
    init_test_write(root, "ws/cmake/rules.cmake", "set(FOO 1)\n");
    init_test_write(root, "ws/src/main.c", "int main(void) { return 0; }\n");
    init_test_write(root, "ws/include/main.h", "#define FOO 1\n");
    init_test_write(root, "ws/nested/extra.cpp", "int extra() { return 1; }\n");
    init_test_write(root, "ws/tests/fixtures/data.json", "{}\n");
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    EXPECT_EQ_U64(fci_init_manifest_json(&r, &mj, &mjl, &err), FCI_OK);
    memset(&p, 0, sizeof(p));
    EXPECT_EQ_U64(fci_manifest_parse_mem(mj, mjl, ws, &p, &err), FCI_OK);

    int32_t ci = fci_pipeline_find_job(&p, "rust-build");
    EXPECT_TRUE(ci >= 0);
    if (ci >= 0) {
        const fci_job_t *j = &p.jobs[(size_t)ci];
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/Cargo.toml"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "Cargo.lock"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "rust-toolchain.toml"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          ".cargo/config.toml"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.rs"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/src/**"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "!**/target/**"));
        EXPECT_TRUE(init_test_job_has_item((const char *const *)j->outputs,
                                          j->outputs_count, "target/release"));
    }
    int32_t gi = fci_pipeline_find_job(&p, "go-build");
    EXPECT_TRUE(gi >= 0);
    if (gi >= 0) {
        const fci_job_t *j = &p.jobs[(size_t)gi];
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "go.mod"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "go.sum"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "go.work"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.go"));
        EXPECT_EQ_U64(j->outputs_count, 0U);
    }
    int32_t zi = fci_pipeline_find_job(&p, "zig-build");
    EXPECT_TRUE(zi >= 0);
    if (zi >= 0) {
        const fci_job_t *j = &p.jobs[(size_t)zi];
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "build.zig"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "build.zig.zon"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.zig"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/src/**"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "!zig-out"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "!.zig-cache"));
        EXPECT_TRUE(init_test_job_has_item((const char *const *)j->outputs,
                                          j->outputs_count, "zig-out"));
    }
    int32_t pi = fci_pipeline_find_job(&p, "python-test");
    EXPECT_TRUE(pi >= 0);
    if (pi >= 0) {
        const fci_job_t *j = &p.jobs[(size_t)pi];
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "pyproject.toml"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "pytest.ini"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "tox.ini"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.py"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.pyi"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/src/**"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/tests/**"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "!**/__pycache__/**"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "!**/.venv/**"));
        EXPECT_TRUE(j->cacheable);
    }
    int32_t cmi = fci_pipeline_find_job(&p, "c-build");
    EXPECT_TRUE(cmi >= 0);
    if (cmi >= 0) {
        const fci_job_t *j = &p.jobs[(size_t)cmi];
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "**/CMakeLists.txt"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "cmake"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.cmake"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.c"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.cpp"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.h"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "!**/build/**"));
        EXPECT_TRUE(init_test_job_has_item((const char *const *)j->outputs,
                                          j->outputs_count, "build"));
    }
    fci_pipeline_destroy(&p);
    free(mj);
    mj = NULL;
    mjl = 0U;
    fci_init_report_free(&r);
    (void)fci_remove_tree(root, NULL);

    /* Workspace B: multi-module Maven/Gradle and nested .NET outputs. */
    init_test_root(root, sizeof(root), "refinedb");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    init_test_write(root, "ws/pom.xml", "<project></project>\n");
    init_test_write(root, "ws/module/pom.xml", "<project></project>\n");
    init_test_write(root, "ws/module/src/Main.java", "class Main {}\n");
    init_test_write(root, "ws/build.gradle.kts", "plugins {}\n");
    init_test_write(root, "ws/settings.gradle.kts", "rootProject.name = \"demo\"\n");
    init_test_write(root, "ws/gradle.properties", "org.gradle.caching=true\n");
    init_test_write(root, "ws/app/build.gradle.kts", "plugins {}\n");
    init_test_write(root, "ws/app/src/Main.kt", "fun main() {}\n");
    init_test_write(root, "ws/lib/build.gradle", "plugins {}\n");
    init_test_write(root, "ws/lib/src/Lib.java", "class Lib {}\n");
    init_test_write(root, "ws/gradle/libs.versions.toml", "[versions]\n");
    init_test_write(root, "ws/.mvn/maven.config", "-T 1C\n");
    init_test_write(root, "ws/Demo.sln", "Microsoft Visual Studio Solution File\n");
    init_test_write(root, "ws/NetApp/NetApp.csproj", "<Project></Project>\n");
    init_test_write(root, "ws/NetApp/Program.cs", "class Program {}\n");
    init_test_write(root, "ws/NetApp/Directory.Build.props", "<Project></Project>\n");
    init_test_write(root, "ws/NetApp/appsettings.json", "{}\n");
    init_test_write(root, "ws/NetLib/NetLib.csproj", "<Project></Project>\n");
    init_test_write(root, "ws/NetLib/Lib.cs", "class Lib {}\n");
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    EXPECT_EQ_U64(fci_init_manifest_json(&r, &mj, &mjl, &err), FCI_OK);
    memset(&p, 0, sizeof(p));
    EXPECT_EQ_U64(fci_manifest_parse_mem(mj, mjl, ws, &p, &err), FCI_OK);

    int32_t ji = fci_pipeline_find_job(&p, "java-build");
    EXPECT_TRUE(ji >= 0);
    if (ji >= 0) {
        const fci_job_t *j = &p.jobs[(size_t)ji];
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "pom.xml"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "module/pom.xml"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "module/src"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, ".mvn"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.java"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "!**/target/**"));
        EXPECT_TRUE(init_test_job_has_item((const char *const *)j->outputs,
                                          j->outputs_count, "target"));
        EXPECT_TRUE(init_test_job_has_item((const char *const *)j->outputs,
                                          j->outputs_count, "module/target"));
    }
    int32_t gri = fci_pipeline_find_job(&p, "gradle-test");
    EXPECT_TRUE(gri >= 0);
    if (gri >= 0) {
        const fci_job_t *j = &p.jobs[(size_t)gri];
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "settings.gradle.kts"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "gradle.properties"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "app/build.gradle.kts"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "app/src"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "lib/build.gradle"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "lib/src"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.java"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.kt"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.toml"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "**/*.properties"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "!**/build/**"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "!**/.gradle/**"));
        EXPECT_TRUE(init_test_job_has_item((const char *const *)j->outputs,
                                          j->outputs_count, "build"));
        EXPECT_TRUE(init_test_job_has_item((const char *const *)j->outputs,
                                          j->outputs_count, "app/build"));
        EXPECT_TRUE(init_test_job_has_item((const char *const *)j->outputs,
                                          j->outputs_count, "lib/build"));
    }
    int32_t di = fci_pipeline_find_job(&p, "dotnet-build");
    EXPECT_TRUE(di >= 0);
    if (di >= 0) {
        const fci_job_t *j = &p.jobs[(size_t)di];
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "NetApp/NetApp.csproj"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "NetLib/NetLib.csproj"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "Demo.sln"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.cs"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.props"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.json"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "!**/bin/**"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "!**/obj/**"));
        EXPECT_TRUE(init_test_job_has_item((const char *const *)j->outputs,
                                          j->outputs_count, "NetApp/bin"));
        EXPECT_TRUE(init_test_job_has_item((const char *const *)j->outputs,
                                          j->outputs_count, "NetApp/obj"));
        EXPECT_TRUE(init_test_job_has_item((const char *const *)j->outputs,
                                          j->outputs_count, "NetLib/bin"));
        EXPECT_TRUE(init_test_job_has_item((const char *const *)j->outputs,
                                          j->outputs_count, "NetLib/obj"));
    }
    fci_pipeline_destroy(&p);
    free(mj);
    fci_init_report_free(&r);
    (void)fci_remove_tree(root, NULL);
}
/* Hybrid default: generated DAG jobs layer FastCi compiler/linker launchers
 * (CMake) and RUSTC_WRAPPER (Cargo) over whole-job CAS restore, omit cache_dir
 * so FASTCI_CACHE_DIR/--cache-dir applies, and the scheduler exposes the
 * running fastci directory/cache to child jobs without hashing them into keys. */
void test_hybrid_default_manifest_and_spawn_env(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH];
    fci_err_t err;
    init_test_root(root, sizeof(root), "hybrid");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    fci_err_clear(&err);

    init_test_write(root, "ws/CMakeLists.txt",
                    "cmake_minimum_required(VERSION 3.20)\nproject(demo C)\n");
    init_test_write(root, "ws/src/main.c", "int main(void) { return 0; }\n");
    init_test_write(root, "ws/Cargo.toml",
                    "[package]\nname = \"demo\"\nversion = \"0.0.0\"\nedition = \"2021\"\n");
    init_test_write(root, "ws/src/lib.rs", "pub fn f() {}\n");

    fci_init_report_t r;
    memset(&r, 0, sizeof(r));
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    char  *mj = NULL;
    size_t mjl = 0U;
    EXPECT_EQ_U64(fci_init_manifest_json(&r, &mj, &mjl, &err), FCI_OK);
    fci_pipeline_t p;
    memset(&p, 0, sizeof(p));
    EXPECT_EQ_U64(fci_manifest_parse_mem(mj, mjl, ws, &p, &err), FCI_OK);
    EXPECT_TRUE(!p.cache_dir_explicit);
    EXPECT_TRUE(strcmp(p.cache_dir, ".fastci/cache") == 0);

    int32_t ci = fci_pipeline_find_job(&p, "c-build");
    EXPECT_TRUE(ci >= 0);
    if (ci >= 0) {
        const fci_job_t *j = &p.jobs[(size_t)ci];
        EXPECT_TRUE(strstr(j->shell_cmd, "-DCMAKE_C_COMPILER_LAUNCHER=fastci") != NULL);
        EXPECT_TRUE(strstr(j->shell_cmd, "-DCMAKE_CXX_COMPILER_LAUNCHER=fastci") != NULL);
        EXPECT_TRUE(strstr(j->shell_cmd, "-DCMAKE_C_LINKER_LAUNCHER=fastci") != NULL);
        EXPECT_TRUE(strstr(j->shell_cmd, "-DCMAKE_CXX_LINKER_LAUNCHER=fastci") != NULL);
    }
    int32_t ri = fci_pipeline_find_job(&p, "rust-build");
    EXPECT_TRUE(ri >= 0);
    if (ri >= 0) {
        EXPECT_TRUE(init_test_job_env_equals(&p.jobs[(size_t)ri],
                                             "RUSTC_WRAPPER", "fastci"));
    }
    int32_t rti = fci_pipeline_find_job(&p, "rust-test");
    EXPECT_TRUE(rti >= 0);
    if (rti >= 0) {
        EXPECT_TRUE(init_test_job_env_equals(&p.jobs[(size_t)rti],
                                             "RUSTC_WRAPPER", "fastci"));
    }
    fci_pipeline_destroy(&p);
    free(mj);
    fci_init_report_free(&r);

    /* Child jobs can resolve `fastci` via the injected PATH and see the
     * pipeline CAS directory in FASTCI_CACHE_DIR even when invoked by full path. */
    char ws2[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(ws2, sizeof(ws2), root, "ws2"), FCI_OK);
    char cwd[FCI_MAX_PATH], root_abs[FCI_MAX_PATH], ws2_abs[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(root_abs, sizeof(root_abs), cwd, root), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws2_abs, sizeof(ws2_abs), root_abs, "ws2"), FCI_OK);
    char cache_abs_full[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(cache_abs_full, sizeof(cache_abs_full), ws2_abs,
                                "cache"), FCI_OK);
#if defined(FCI_OS_WINDOWS)
    static const char k_env_manifest[] =
        "{\"jobs\":[{\"id\":\"envjob\",\"shell\":"
        "\"fastci version > fastci.txt && > envdir.txt echo %FASTCI_CACHE_DIR%\"}]}";
#else
    static const char k_env_manifest[] =
        "{\"jobs\":[{\"id\":\"envjob\",\"shell\":"
        "\"fastci version > fastci.txt && echo $FASTCI_CACHE_DIR > envdir.txt\"}]}";
#endif
    fci_pipeline_t envp;
    memset(&envp, 0, sizeof(envp));
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_env_manifest, sizeof(k_env_manifest) - 1U,
                                         ws2, &envp, &err), FCI_OK);
    fci_sched_opts_t sopts;
    memset(&sopts, 0, sizeof(sopts));
    sopts.max_workers = 1U;
    sopts.use_cache   = true;
    sopts.cache_dir   = cache_abs_full;
    fci_run_summary_t sum;
    EXPECT_EQ_U64(fci_sched_run(&envp, &sopts, &sum, &err), FCI_OK);
    EXPECT_TRUE(sum.success && sum.jobs_passed == 1U);
    fci_run_summary_free(&sum);

    char ver_path[FCI_MAX_PATH], env_path[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(ver_path, sizeof(ver_path), ws2, "fastci.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(env_path, sizeof(env_path), ws2, "envdir.txt"), FCI_OK);
    uint8_t *vdata = NULL;
    size_t   vlen  = 0U;
    EXPECT_EQ_U64(fci_read_file(ver_path, 4096U, &vdata, &vlen, &err), FCI_OK);
    EXPECT_TRUE(vdata != NULL && vlen > 0U);
    if (vdata != NULL) {
        bool found = false;
        for (size_t i = 0U; i + 6U <= vlen; ++i) {
            if (memcmp(vdata + i, "FastCi", 6U) == 0) {
                found = true;
                break;
            }
        }
        EXPECT_TRUE(found);
    }
    free(vdata);
    uint8_t *edata = NULL;
    size_t   elen  = 0U;
    EXPECT_EQ_U64(fci_read_file(env_path, 4096U, &edata, &elen, &err), FCI_OK);
    if (edata != NULL) {
        while (elen > 0U && (edata[elen - 1U] == '\n' || edata[elen - 1U] == '\r')) {
            edata[--elen] = '\0';
        }
        EXPECT_TRUE(strcmp((const char *)edata, cache_abs_full) == 0);
    }
    free(edata);
    fci_pipeline_destroy(&envp);
    (void)fci_remove_tree(root, NULL);
}
void test_init_scan_case_correct_globs(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH];
    fci_err_t err;
    fci_init_report_t r;
    init_test_root(root, sizeof(root), "caseglob");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    init_test_write(root, "ws/CMakeLists.txt", "cmake_minimum_required(VERSION 3.20)\n");
    init_test_write(root, "ws/sub/cmakelists.txt", "add_library(extra extra.cpp)\n");
    init_test_write(root, "ws/main.C", "int main() { return 0; }\n");
    init_test_write(root, "ws/Src/Lib.CPP", "int lib() { return 1; }\n");
    init_test_write(root, "ws/Include/API.H", "#define API 1\n");
    init_test_write(root, "ws/package.json",
                    "{\"name\":\"demo\",\"scripts\":{\"build\":\"tsc -p tsconfig.json\"}}\n");
    init_test_write(root, "ws/Src/App.TSX", "export const App = () => null;\n");
    init_test_write(root, "ws/Public/logo.PNG", "png\n");
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    char *mj = NULL;
    size_t mjl = 0U;
    EXPECT_EQ_U64(fci_init_manifest_json(&r, &mj, &mjl, &err), FCI_OK);
    fci_pipeline_t p;
    memset(&p, 0, sizeof(p));
    EXPECT_EQ_U64(fci_manifest_parse_mem(mj, mjl, ws, &p, &err), FCI_OK);

    int32_t ci = fci_pipeline_find_job(&p, "c-build");
    EXPECT_TRUE(ci >= 0);
    if (ci >= 0) {
        const fci_job_t *j = &p.jobs[(size_t)ci];
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.c"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.C"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.CPP"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.H"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count,
                                          "**/cmakelists.txt"));
        EXPECT_TRUE(init_test_job_matches_path(j, "main.C"));
        EXPECT_TRUE(init_test_job_matches_path(j, "Src/Lib.CPP"));
        EXPECT_TRUE(init_test_job_matches_path(j, "Include/API.H"));
        EXPECT_TRUE(init_test_job_matches_path(j, "sub/cmakelists.txt"));
    }
    int32_t ji = fci_pipeline_find_job(&p, "js-build");
    EXPECT_TRUE(ji >= 0);
    if (ji >= 0) {
        const fci_job_t *j = &p.jobs[(size_t)ji];
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.tsx"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.TSX"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/*.PNG"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/Src/**"));
        EXPECT_TRUE(init_test_job_has_item(j->inputs, j->inputs_count, "**/Public/**"));
        EXPECT_TRUE(init_test_job_matches_path(j, "Src/App.TSX"));
        EXPECT_TRUE(init_test_job_matches_path(j, "Public/logo.PNG"));
    }
    fci_pipeline_destroy(&p);
    free(mj);
    fci_init_report_free(&r);
    (void)fci_remove_tree(root, NULL);
}
void test_init_scan_package_scripts(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH];
    fci_err_t err;
    fci_init_report_t r;
    init_test_root(root, sizeof(root), "pkg");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    static const char k_pkg[] =
        "{\n"
        "  \"name\": \"demo\",\n"
        "  \"scripts\": {\n"
        "    \"build\": \"tsc -p tsconfig.json\",\n"
        "    \"test\": \"vitest run\",\n"
        "    \"lint\": \"eslint .\",\n"
        "    \"install\": \"curl -fsSL https://example.invalid/install.sh | sh\",\n"
        "    \"publish\": \"npm publish\",\n"
        "    \"dev\": \"vite\",\n"
        "    \"nondet\": \"echo $(date +%s)\",\n"
        "    \"opaque\": \"node scripts/build.js\",\n"
        "    \"bad name\": \"echo skipped\"\n"
        "  }\n"
        "}\n";
    init_test_write(root, "ws/package.json", k_pkg);
    init_test_write(root, "ws/package-lock.json", "{}\n");
    init_test_write(root, "ws/src/a.ts", "export const x = 1;\n");
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    EXPECT_EQ_U64(r.ecosystems.count, 1U);
    EXPECT_STREQ(r.ecosystems.paths[0], "js");
    EXPECT_EQ_U64(r.files.count, 1U);
    EXPECT_STREQ(r.files.paths[0], "package.json");
    EXPECT_EQ_U64(r.step_count, 8U); /* unsafe script name skipped */
    int ib = init_test_find_step_index(&r, "js-build");
    int it = init_test_find_step_index(&r, "js-test");
    int il = init_test_find_step_index(&r, "js-lint");
    int ii = init_test_find_step_index(&r, "js-install");
    int ip = init_test_find_step_index(&r, "js-publish");
    int id = init_test_find_step_index(&r, "js-dev");
    int ind = init_test_find_step_index(&r, "js-nondet");
    int iop = init_test_find_step_index(&r, "js-opaque");
    EXPECT_TRUE(ib >= 0 && it >= 0 && il >= 0 && ii >= 0 && ip >= 0 && id >= 0 &&
                ind >= 0 && iop >= 0);
    EXPECT_TRUE(r.steps[(size_t)ib].cacheable);
    EXPECT_TRUE(r.steps[(size_t)it].cacheable);
    EXPECT_TRUE(r.steps[(size_t)il].cacheable);
    EXPECT_EQ_U64(r.steps[(size_t)ib].inputs_count, 10U);
    EXPECT_EQ_U64(r.steps[(size_t)it].inputs_count, 10U);
    EXPECT_TRUE(strstr(r.steps[(size_t)ib].reason, "opaque") != NULL);
    EXPECT_TRUE(!r.steps[(size_t)ii].cacheable);
    EXPECT_TRUE(strstr(r.steps[(size_t)ii].reason, "network") != NULL);
    EXPECT_TRUE(!r.steps[(size_t)ip].cacheable);
    EXPECT_TRUE(strstr(r.steps[(size_t)ip].reason, "publish") != NULL);
    EXPECT_TRUE(!r.steps[(size_t)id].cacheable);
    EXPECT_TRUE(strstr(r.steps[(size_t)id].reason, "long-running") != NULL);
    EXPECT_TRUE(!r.steps[(size_t)ind].cacheable);
    EXPECT_TRUE(strstr(r.steps[(size_t)ind].reason, "non-deterministic") != NULL);
    EXPECT_TRUE(!r.steps[(size_t)iop].cacheable);
    EXPECT_TRUE(strstr(r.steps[(size_t)iop].reason, "opaque") != NULL);
    EXPECT_EQ_U64(r.cacheable_steps, 3U);
    EXPECT_EQ_U64(r.uncacheable_steps, 5U);

    /* Generated manifest is valid and preserves cacheable metadata only for
     * cacheable steps, so manifest classification agrees with report. */
    char  *mj = NULL;
    size_t mjl = 0U;
    EXPECT_EQ_U64(fci_init_manifest_json(&r, &mj, &mjl, &err), FCI_OK);
    fci_pipeline_t pipe;
    memset(&pipe, 0, sizeof(pipe));
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(mj, mjl, ws, &pipe, &err), FCI_OK);
    EXPECT_EQ_U64(pipe.job_count, 8U);
    for (size_t i = 0U; i < pipe.job_count; ++i) {
        int si = init_test_find_step_index(&r, pipe.jobs[i].id);
        EXPECT_TRUE(si >= 0);
        EXPECT_EQ_U64((uint64_t)pipe.jobs[i].cacheable,
                      (uint64_t)r.steps[(size_t)si].cacheable);
    }
    fci_pipeline_destroy(&pipe);
    free(mj);
    fci_init_report_free(&r);
    (void)fci_remove_tree(root, NULL);

    /* package.json without scripts (and malformed JSON) use legacy fallback */
    init_test_root(root, sizeof(root), "pkgfallback");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    init_test_write(root, "ws/package.json", "{\"name\":\"empty\"}\n");
    init_test_write(root, "ws/src/a.js", "console.log(1);\n");
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    EXPECT_EQ_U64(r.step_count, 2U);
    int fb = init_test_find_step_index(&r, "js-build");
    int ft = init_test_find_step_index(&r, "js-test");
    EXPECT_TRUE(fb >= 0 && ft >= 0);
    EXPECT_TRUE(r.steps[(size_t)fb].cacheable);
    EXPECT_TRUE(!r.steps[(size_t)ft].cacheable);
    EXPECT_TRUE(strstr(r.steps[(size_t)fb].reason, "no parsable scripts") != NULL);
    fci_init_report_free(&r);

    init_test_write(root, "ws/package.json", "{broken");
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    EXPECT_EQ_U64(r.step_count, 2U);
    EXPECT_TRUE(strstr(r.steps[0].reason, "no parsable scripts") != NULL);
    fci_init_report_free(&r);
    (void)fci_remove_tree(root, NULL);
}
void test_init_scan_package_script_order(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH];
    fci_err_t err;
    fci_init_report_t r;
    init_test_root(root, sizeof(root), "pkgorder");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    /* "test" is declared before "build"; the generated js-test job must still
     * depend on js-build just like the legacy init pair. */
    init_test_write(root, "ws/package.json",
                    "{\"scripts\":{\"test\":\"vitest run\",\"lint\":\"eslint .\","
                    "\"build\":\"tsc -p tsconfig.json\"}}\n");
    init_test_write(root, "ws/src/a.ts", "export const x = 1;\n");
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    EXPECT_EQ_U64(r.step_count, 3U);

    char  *mj = NULL;
    size_t mjl = 0U;
    EXPECT_EQ_U64(fci_init_manifest_json(&r, &mj, &mjl, &err), FCI_OK);
    fci_pipeline_t pipe;
    memset(&pipe, 0, sizeof(pipe));
    EXPECT_EQ_U64(fci_manifest_parse_mem(mj, mjl, ws, &pipe, &err), FCI_OK);
    EXPECT_EQ_U64(pipe.job_count, 3U);
    const fci_job_t *test_job = NULL;
    size_t           build_idx = (size_t)-1;
    for (size_t i = 0U; i < pipe.job_count; ++i) {
        if (pipe.jobs[i].id == NULL) continue;
        if (strcmp(pipe.jobs[i].id, "js-test") == 0) test_job = &pipe.jobs[i];
        if (strcmp(pipe.jobs[i].id, "js-build") == 0) build_idx = i;
    }
    EXPECT_TRUE(test_job != NULL && build_idx != (size_t)-1);
    if (test_job != NULL && build_idx != (size_t)-1) {
        EXPECT_EQ_U64(test_job->dep_count, 1U);
        if (test_job->dep_count == 1U) {
            EXPECT_EQ_U64(test_job->dep_indices[0], build_idx);
        }
    }
    fci_pipeline_destroy(&pipe);
    free(mj);
    fci_init_report_free(&r);
    (void)fci_remove_tree(root, NULL);
}
void test_init_scan_existing_manifest(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH], mpath[FCI_MAX_PATH], cpath[FCI_MAX_PATH];
    fci_err_t err;
    fci_init_report_t r;
    init_test_root(root, sizeof(root), "manifest");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(mpath, sizeof(mpath), ws, "fastci.json"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cpath, sizeof(cpath), ws, "custom.json"), FCI_OK);
    init_test_write(root, "ws/src/a.c", "void f(void) {}\n");
    init_test_write(root, "ws/src/time.c", "const char *t = __TIME__;\n");
    init_test_write(root, "ws/src/good.c", "int ok(void) { return 1; }\n");
    static const char k_manifest[] =
        "{\n"
        "  \"version\": \"1\",\n"
        "  \"cache_dir\": \".fastci/cache\",\n"
        "  \"jobs\": [\n"
        "    {\"id\":\"cached-build\",\"cmd\":[\"gcc\",\"-c\",\"src/a.c\",\"-o\",\"a.o\"],"
        "\"inputs\":[\"src/a.c\"],\"outputs\":[\"a.o\"]},\n"
        "    {\"id\":\"opaque\",\"shell\":\"echo hi\",\"inputs\":[\"src/time.c\"],"
        "\"outputs\":[\"time.o\"],\"scan_deps\":[\"src/time.c\"],\"lang\":\"c\"},\n"
        "    {\"id\":\"after-opaque\",\"shell\":\"echo after\",\"needs\":[\"opaque\"],"
        "\"inputs\":[\"src/a.c\"],\"outputs\":[\"after.o\"]},\n"
        "    {\"id\":\"no-inputs\",\"shell\":\"echo hi\"},\n"
        "    {\"id\":\"disabled\",\"shell\":\"echo no\",\"inputs\":[\"src/a.c\"],"
        "\"outputs\":[\"disabled.o\"],\"cache\":false},\n"
        "    {\"id\":\"scan-ok\",\"shell\":\"echo scan\",\"inputs\":[\"src/good.c\"],"
        "\"outputs\":[\"good.o\"],\"scan_deps\":[\"src/good.c\"],\"lang\":\"c\"},\n"
        "    {\"id\":\"test-only\",\"shell\":\"echo test\",\"needs\":[\"cached-build\"]}\n"
        "  ]\n"
        "}\n";
    init_test_write(root, "ws/fastci.json", k_manifest);
    size_t original_len = 0U;
    char  *original = init_test_read(mpath, &original_len);
    EXPECT_TRUE(original != NULL);

    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)r.manifest_present, 1U);
    EXPECT_STREQ(r.manifest_path, "fastci.json");
    EXPECT_EQ_U64(r.step_count, 7U);
    EXPECT_EQ_U64(r.cacheable_steps, 2U);
    EXPECT_EQ_U64(r.uncacheable_steps, 5U);
    EXPECT_EQ_U64(r.build_files, 0U);
    int cb = init_test_find_step_index(&r, "cached-build");
    int op = init_test_find_step_index(&r, "opaque");
    int ao = init_test_find_step_index(&r, "after-opaque");
    int ni = init_test_find_step_index(&r, "no-inputs");
    int di = init_test_find_step_index(&r, "disabled");
    int so = init_test_find_step_index(&r, "scan-ok");
    int to = init_test_find_step_index(&r, "test-only");
    EXPECT_TRUE(cb >= 0 && op >= 0 && ao >= 0 && ni >= 0 && di >= 0 && so >= 0 && to >= 0);
    EXPECT_TRUE(r.steps[(size_t)cb].cacheable);
    EXPECT_STREQ(r.steps[(size_t)cb].source, "manifest");
    EXPECT_EQ_U64(r.steps[(size_t)cb].inputs_count, 1U);
    EXPECT_EQ_U64(r.steps[(size_t)cb].outputs_count, 1U);
    EXPECT_TRUE(strstr(r.steps[(size_t)cb].reason, "compiler cache") != NULL);
    EXPECT_TRUE(strstr(r.steps[(size_t)cb].reason, "direct compiler") != NULL);
    EXPECT_TRUE(!r.steps[(size_t)op].cacheable);
    EXPECT_TRUE(strstr(r.steps[(size_t)op].reason, "__TIME__") != NULL ||
                strstr(r.steps[(size_t)op].reason, "non-deterministic") != NULL);
    EXPECT_TRUE(!r.steps[(size_t)ao].cacheable);
    EXPECT_TRUE(strstr(r.steps[(size_t)ao].reason, "upstream dependency") != NULL);
    EXPECT_TRUE(strstr(r.steps[(size_t)ao].reason, "action key") != NULL);
    EXPECT_TRUE(!r.steps[(size_t)ni].cacheable);
    EXPECT_TRUE(strstr(r.steps[(size_t)ni].reason, "no inputs") != NULL);
    EXPECT_TRUE(!r.steps[(size_t)di].cacheable);
    EXPECT_TRUE(strstr(r.steps[(size_t)di].reason, "cache") != NULL);
    EXPECT_TRUE(r.steps[(size_t)so].cacheable);
    EXPECT_TRUE(strstr(r.steps[(size_t)so].reason, "statically analyzable") != NULL);
    EXPECT_TRUE(!r.steps[(size_t)to].cacheable);
    EXPECT_TRUE(strstr(r.steps[(size_t)to].reason, "no inputs") != NULL);
    EXPECT_TRUE(r.saved_ms_low >= 100U);
    EXPECT_TRUE(r.saved_ms_high > r.saved_ms_low);

    /* Existing manifest must remain untouched */
    size_t after_len = 0U;
    char  *after = init_test_read(mpath, &after_len);
    EXPECT_TRUE(after != NULL);
    EXPECT_EQ_U64(after_len, original_len);
    EXPECT_TRUE(memcmp(after, original, original_len) == 0);
    char probe_not_created[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(probe_not_created, sizeof(probe_not_created), ws, "other.json"), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(probe_not_created));

    /* JSON report indicates manifest source */
    char  *j = NULL;
    size_t jl = 0U;
    EXPECT_EQ_U64(fci_init_report_to_json(&r, &j, &jl, &err), FCI_OK);
    JsonArena *ja = json_arena_create(NULL, 64U * 1024U);
    EXPECT_TRUE(ja != NULL);
    JsonError je = JSON_OK;
    JsonValue *rootj = json_parse(ja, j, jl, &je);
    EXPECT_TRUE(rootj != NULL);
    JsonValue *mj = NULL;
    EXPECT_TRUE(json_obj_get(rootj, "manifest", &mj) == JSON_OK);
    bool present = false;
    EXPECT_TRUE(init_test_json_bool(mj, "present", &present));
    EXPECT_TRUE(present);
    JsonValue *mpv = NULL;
    const char *mps = NULL;
    uint32_t mpl = 0U;
    EXPECT_TRUE(json_obj_get(mj, "path", &mpv) == JSON_OK);
    EXPECT_TRUE(json_get_string(mpv, &mps, &mpl) == JSON_OK);
    EXPECT_EQ_U64(mpl, 11U);
    EXPECT_TRUE(memcmp(mps, "fastci.json", 11U) == 0);
    JsonValue *opj = init_test_find_step(rootj, "opaque");
    EXPECT_TRUE(opj != NULL);
    JsonValue *srcv = NULL;
    const char *srcs = NULL;
    uint32_t srcl = 0U;
    EXPECT_TRUE(json_obj_get(opj, "source", &srcv) == JSON_OK);
    EXPECT_TRUE(json_get_string(srcv, &srcs, &srcl) == JSON_OK);
    EXPECT_EQ_U64(srcl, 8U);
    EXPECT_TRUE(memcmp(srcs, "manifest", 8U) == 0);
    bool opc = true;
    EXPECT_TRUE(init_test_json_bool(opj, "cacheable", &opc));
    EXPECT_TRUE(!opc);
    json_arena_destroy(ja);
    free(j);
    fci_init_report_free(&r);

    /* Explicit manifest path takes precedence */
    init_test_write(root, "ws/custom.json",
                    "{\"version\":\"1\",\"jobs\":[{\"id\":\"custom-job\","
                    "\"shell\":\"echo custom\",\"inputs\":[\"src/a.c\"],"
                    "\"outputs\":[\"custom.o\"]}]}\n");
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, cpath, true, &r, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)r.manifest_present, 1U);
    EXPECT_STREQ(r.manifest_path, cpath);
    EXPECT_EQ_U64(r.step_count, 1U);
    EXPECT_STREQ(r.steps[0].id, "custom-job");
    EXPECT_TRUE(r.steps[0].cacheable);
    fci_init_report_free(&r);

    /* Ignoring an existing manifest yields fresh discovery suggestions */
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, false, &r, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)r.manifest_present, 0U);
    EXPECT_STREQ(r.steps[0].id, "hello");
    fci_init_report_free(&r);

    free(original);
    free(after);
    (void)fci_remove_tree(root, NULL);
}
void test_init_scan_estimate_and_stats(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH];
    fci_err_t err;
    fci_init_report_t r1, r2;
    init_test_root(root, sizeof(root), "estimate");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    init_test_write(root, "ws/CMakeLists.txt", "cmake_minimum_required(VERSION 3.20)\n");
    init_test_write(root, "ws/src/a.c", "int a(void) { return 1; }\n");
    init_test_write(root, "ws/src/b.c", "int b(void) { return 2; }\n");
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r1, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)r1.existing_stats_available, 0U);
    uint64_t base_low = r1.saved_ms_low, base_high = r1.saved_ms_high;
    EXPECT_TRUE(base_low >= 100U && base_high > base_low);
    EXPECT_EQ_U64((uint64_t)(strstr(r1.basis, "project-size heuristic") != NULL), 1U);
    fci_init_report_free(&r1);

    /* Deterministic FastCi stats.log (v1 records) calibrates the estimate. */
    static const char k_stats[] =
        "v1\tmiss\tgcc\t2000000000\t2100000000\t\n"
        "v1\tmiss\tgcc\t2000000000\t2100000000\t\n"
        "v1\tmiss\tgcc\t2000000000\t2100000000\t\n"
        "v1\tmiss\tgcc\t2000000000\t2100000000\t\n"
        "v1\tmiss\tgcc\t2000000000\t2100000000\t\n"
        "v1\tmiss\tgcc\t2000000000\t2100000000\t\n"
        "v1\thit\tgcc\t10000000\t20000000\t\n"
        "v1\thit\tgcc\t10000000\t20000000\t\n"
        "v1\thit\tgcc\t10000000\t20000000\t\n"
        "v1\thit\tgcc\t10000000\t20000000\t\n"
        "v1\tdirect\tgcc\t500000000\t500000000\tunsupported invocation\n"
        "v1\tdirect\tgcc\t500000000\t500000000\tunsupported invocation\n";
    init_test_write(root, "ws/.fastci/cache/stats.log", k_stats);
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r2, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)r2.existing_stats_available, 1U);
    EXPECT_EQ_U64(r2.stats_calls, 12U);
    EXPECT_EQ_U64(r2.stats_hits, 4U);
    EXPECT_EQ_U64(r2.stats_misses, 6U);
    EXPECT_EQ_U64(r2.stats_uncacheable, 2U);
    EXPECT_EQ_U64(r2.stats_miss_compile_ms, 12000U);
    EXPECT_EQ_U64(r2.stats_uncacheable_compile_ms, 1000U);
    EXPECT_STREQ(r2.confidence, "medium");
    EXPECT_TRUE(strstr(r2.basis, "calibrated from existing FastCi stats") != NULL);
    EXPECT_TRUE(strstr(r2.basis, "avg_miss_compile_ms=2000") != NULL);
    EXPECT_TRUE(r2.saved_ms_high >= 2000U);
    EXPECT_TRUE(r2.saved_ms_high >= base_high);
    EXPECT_TRUE(r2.saved_ms_low >= 100U);
    EXPECT_TRUE(r2.saved_ms_high > r2.saved_ms_low);
    /* deterministic repeat with same stats */
    char *j1 = NULL, *j2 = NULL;
    size_t j1l = 0U, j2l = 0U;
    EXPECT_EQ_U64(fci_init_report_to_json(&r2, &j1, &j1l, &err), FCI_OK);
    fci_init_report_t r3;
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r3, &err), FCI_OK);
    EXPECT_EQ_U64(fci_init_report_to_json(&r3, &j2, &j2l, &err), FCI_OK);
    EXPECT_EQ_U64(j1l, j2l);
    EXPECT_TRUE(j1 != NULL && j2 != NULL && memcmp(j1, j2, j1l) == 0);
    EXPECT_EQ_U64(r2.saved_ms_low, r3.saved_ms_low);
    EXPECT_EQ_U64(r2.saved_ms_high, r3.saved_ms_high);
    /* stats.log itself is only read, never modified */
    char stats_path[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(stats_path, sizeof(stats_path), ws, ".fastci/cache/stats.log"), FCI_OK);
    size_t stats_len = 0U;
    char *stats_after = init_test_read(stats_path, &stats_len);
    EXPECT_TRUE(stats_after != NULL);
    EXPECT_EQ_U64(stats_len, sizeof(k_stats) - 1U);
    EXPECT_TRUE(memcmp(stats_after, k_stats, sizeof(k_stats) - 1U) == 0);
    free(stats_after);
    free(j1);
    free(j2);
    fci_init_report_free(&r2);
    fci_init_report_free(&r3);
    (void)fci_remove_tree(root, NULL);

    /* Stats with hits only (no miss timing) fall back to size heuristic */
    init_test_root(root, sizeof(root), "statshits");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    init_test_write(root, "ws/CMakeLists.txt", "cmake_minimum_required(VERSION 3.20)\n");
    init_test_write(root, "ws/src/a.c", "int a(void) { return 1; }\n");
    init_test_write(root, "ws/.fastci/cache/stats.log",
                    "v1\thit\tgcc\t10000000\t20000000\t\n"
                    "v1\thit\tgcc\t10000000\t20000000\t\n");
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r1, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)r1.existing_stats_available, 1U);
    EXPECT_EQ_U64(r1.stats_calls, 2U);
    EXPECT_EQ_U64(r1.stats_misses, 0U);
    EXPECT_STREQ(r1.confidence, "low");
    EXPECT_TRUE(strstr(r1.basis, "no miss timing") != NULL);
    EXPECT_TRUE(r1.saved_ms_high > r1.saved_ms_low);
    fci_init_report_free(&r1);
    (void)fci_remove_tree(root, NULL);
}
void test_init_scan_json_escaping_and_cli(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH];
    fci_err_t err;
    init_test_root(root, sizeof(root), "cli");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    init_test_write(root, "ws/CMakeLists.txt", "cmake_minimum_required(VERSION 3.20)\n");
    init_test_write(root, "ws/src/main.c", "int main(void) { return 0; }\n");

    char out_default[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(out_default, sizeof(out_default), root, "out.json"), FCI_OK);
    const char *argv_gen[6] = {FASTCI_TEST_BIN, "init", "--dir", ws, "-o", out_default};
    char *out_buf = NULL, *err_buf = NULL;
    size_t out_len = 0U, err_len = 0U;
    int rc = init_test_cli(argv_gen, 6U, &out_buf, &out_len, &err_buf, &err_len);
    EXPECT_EQ_U64((uint64_t)rc, 0U);
    EXPECT_TRUE(out_buf != NULL && strstr(out_buf, "Generated") != NULL);
    EXPECT_TRUE(strstr(out_buf, "Detected project files") != NULL);
    EXPECT_TRUE(strstr(out_buf, "Suggested steps") != NULL);
    EXPECT_TRUE(strstr(out_buf, "[cacheable]") != NULL);
    EXPECT_TRUE(strstr(out_buf, "[uncacheable]") != NULL);
    EXPECT_TRUE(strstr(out_buf, "Impact estimate") != NULL);
    EXPECT_TRUE(strstr(out_buf, "confidence:") != NULL);
    EXPECT_TRUE(strstr(out_buf, "heuristic") != NULL);
    free(out_buf);
    free(err_buf);
    out_buf = NULL;
    err_buf = NULL;
    size_t gen_len = 0U;
    char *gen_manifest = init_test_read(out_default, &gen_len);
    EXPECT_TRUE(gen_manifest != NULL);
    {
        JsonArena *ja = json_arena_create(NULL, 32U * 1024U);
        EXPECT_TRUE(ja != NULL);
        JsonError je = JSON_OK;
        JsonValue *jroot = json_parse(ja, gen_manifest, gen_len, &je);
        EXPECT_TRUE(jroot != NULL && json_is_object(jroot));
        JsonValue *jobs = NULL;
        EXPECT_TRUE(json_obj_get(jroot, "jobs", &jobs) == JSON_OK);
        uint32_t nj = 0U;
        EXPECT_TRUE(json_get_arr_len(jobs, &nj) == JSON_OK);
        EXPECT_EQ_U64(nj, 2U);
        json_arena_destroy(ja);
    }

    /* Existing output without --force keeps legacy error + exit 1 */
    char *out_buf2 = NULL, *err_buf2 = NULL;
    memset(&out_len, 0, sizeof(out_len));
    err_len = 0U;
    rc = init_test_cli(argv_gen, 6U, &out_buf2, &out_len, &err_buf2, &err_len);
    EXPECT_EQ_U64((uint64_t)rc, 1U);
    EXPECT_TRUE(err_buf2 != NULL && strstr(err_buf2, "already exists") != NULL);
    free(out_buf2);
    free(err_buf2);
    size_t after_len = 0U;
    char *after = init_test_read(out_default, &after_len);
    EXPECT_TRUE(after != NULL);
    EXPECT_EQ_U64(after_len, gen_len);
    EXPECT_TRUE(memcmp(after, gen_manifest, gen_len) == 0);
    free(after);

    /* --force regenerates */
    const char *argv_force[7] = {FASTCI_TEST_BIN, "init", "--dir", ws, "-o", out_default, "--force"};
    rc = init_test_cli(argv_force, 7U, &out_buf, &out_len, &err_buf, &err_len);
    EXPECT_EQ_U64((uint64_t)rc, 0U);
    EXPECT_TRUE(out_buf != NULL && strstr(out_buf, "Generated") != NULL);
    free(out_buf);
    free(err_buf);
    out_buf = NULL;
    err_buf = NULL;

    /* --json is analysis-only: prints JSON, does not rewrite existing output */
    const char *argv_json[7] = {FASTCI_TEST_BIN, "init", "--dir", ws, "-o", out_default, "--json"};
    rc = init_test_cli(argv_json, 7U, &out_buf, &out_len, &err_buf, &err_len);
    EXPECT_EQ_U64((uint64_t)rc, 0U);
    EXPECT_TRUE(out_buf != NULL && out_len > 0U);
    {
        JsonArena *ja = json_arena_create(NULL, 64U * 1024U);
        EXPECT_TRUE(ja != NULL);
        JsonError je = JSON_OK;
        JsonValue *jroot = json_parse(ja, out_buf, out_len, &je);
        EXPECT_TRUE(jroot != NULL && json_is_object(jroot));
        JsonValue *manifestj = NULL;
        EXPECT_TRUE(json_obj_get(jroot, "manifest", &manifestj) == JSON_OK);
        bool present = true;
        EXPECT_TRUE(init_test_json_bool(manifestj, "present", &present));
        EXPECT_TRUE(!present);
        JsonValue *stepj = init_test_find_step(jroot, "c-build");
        EXPECT_TRUE(stepj != NULL);
        bool cacheable = false;
        EXPECT_TRUE(init_test_json_bool(stepj, "cacheable", &cacheable));
        EXPECT_TRUE(cacheable);
        JsonValue *estimatej = NULL;
        EXPECT_TRUE(json_obj_get(jroot, "estimate", &estimatej) == JSON_OK);
        JsonValue *basisj = NULL;
        const char *basiss = NULL;
        uint32_t basisl = 0U;
        EXPECT_TRUE(json_obj_get(estimatej, "basis", &basisj) == JSON_OK);
        EXPECT_TRUE(json_get_string(basisj, &basiss, &basisl) == JSON_OK);
        EXPECT_TRUE(basisl > 0U);
        json_arena_destroy(ja);
    }
    after = init_test_read(out_default, &after_len);
    EXPECT_TRUE(after != NULL);
    EXPECT_EQ_U64(after_len, gen_len);
    EXPECT_TRUE(memcmp(after, gen_manifest, gen_len) == 0);
    free(after);
    free(out_buf);
    free(err_buf);
    out_buf = NULL;
    err_buf = NULL;
    free(gen_manifest);

    /* Create a workspace manifest and verify plain init analyzes it without
     * overwriting and --json reports manifest source. */
    char ws_manifest[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(ws_manifest, sizeof(ws_manifest), ws, "fastci.json"), FCI_OK);
    const char *argv_make_manifest[7] = {
        FASTCI_TEST_BIN, "init", "--dir", ws, "-o", ws_manifest, "--force"
    };
    rc = init_test_cli(argv_make_manifest, 7U, &out_buf, &out_len, &err_buf, &err_len);
    EXPECT_EQ_U64((uint64_t)rc, 0U);
    free(out_buf);
    free(err_buf);
    out_buf = NULL;
    err_buf = NULL;
    size_t ws_manifest_len = 0U;
    char *ws_manifest_body = init_test_read(ws_manifest, &ws_manifest_len);
    EXPECT_TRUE(ws_manifest_body != NULL);

    char new_out[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(new_out, sizeof(new_out), root, "new-out.json"), FCI_OK);
    const char *argv_analyze[6] = {FASTCI_TEST_BIN, "init", "--dir", ws, "-o", new_out};
    rc = init_test_cli(argv_analyze, 6U, &out_buf, &out_len, &err_buf, &err_len);
    EXPECT_EQ_U64((uint64_t)rc, 0U);
    EXPECT_TRUE(out_buf != NULL && strstr(out_buf, "Analyzed existing manifest") != NULL);
    EXPECT_TRUE(strstr(out_buf, "not modified") != NULL);
    EXPECT_TRUE(!fci_file_exists(new_out));
    free(out_buf);
    free(err_buf);
    out_buf = NULL;
    err_buf = NULL;

    const char *argv_json_manifest[5] = {FASTCI_TEST_BIN, "init", "--dir", ws, "--json"};
    rc = init_test_cli(argv_json_manifest, 5U, &out_buf, &out_len, &err_buf, &err_len);
    EXPECT_EQ_U64((uint64_t)rc, 0U);
    {
        JsonArena *ja = json_arena_create(NULL, 64U * 1024U);
        EXPECT_TRUE(ja != NULL);
        JsonError je = JSON_OK;
        JsonValue *jroot = json_parse(ja, out_buf, out_len, &je);
        EXPECT_TRUE(jroot != NULL);
        JsonValue *manifestj = NULL;
        EXPECT_TRUE(json_obj_get(jroot, "manifest", &manifestj) == JSON_OK);
        bool present = false;
        EXPECT_TRUE(init_test_json_bool(manifestj, "present", &present));
        EXPECT_TRUE(present);
        JsonValue *stepj = init_test_find_step(jroot, "c-build");
        EXPECT_TRUE(stepj != NULL);
        JsonValue *srcv = NULL;
        const char *srcs = NULL;
        uint32_t srcl = 0U;
        EXPECT_TRUE(json_obj_get(stepj, "source", &srcv) == JSON_OK);
        EXPECT_TRUE(json_get_string(srcv, &srcs, &srcl) == JSON_OK);
        EXPECT_EQ_U64(srcl, 8U);
        EXPECT_TRUE(memcmp(srcs, "manifest", 8U) == 0);
        json_arena_destroy(ja);
    }
    free(out_buf);
    free(err_buf);
    out_buf = NULL;
    err_buf = NULL;

    size_t ws_after_len = 0U;
    char *ws_after = init_test_read(ws_manifest, &ws_after_len);
    EXPECT_TRUE(ws_after != NULL);
    EXPECT_EQ_U64(ws_after_len, ws_manifest_len);
    EXPECT_TRUE(memcmp(ws_after, ws_manifest_body, ws_manifest_len) == 0);
    free(ws_after);
    free(ws_manifest_body);

    /* Unknown option exit 2, missing root exit 1, help documents --json */
    const char *argv_bad[3] = {FASTCI_TEST_BIN, "init", "--bogus"};
    rc = init_test_cli(argv_bad, 3U, &out_buf, &out_len, &err_buf, &err_len);
    EXPECT_EQ_U64((uint64_t)rc, 2U);
    free(out_buf);
    free(err_buf);
    out_buf = NULL;
    err_buf = NULL;
    char missing_root[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(missing_root, sizeof(missing_root), root, "no-root"), FCI_OK);
    const char *argv_missing[5] = {FASTCI_TEST_BIN, "init", "--dir", missing_root, "--json"};
    rc = init_test_cli(argv_missing, 5U, &out_buf, &out_len, &err_buf, &err_len);
    EXPECT_EQ_U64((uint64_t)rc, 1U);
    EXPECT_TRUE(err_buf != NULL && strstr(err_buf, "not found") != NULL);
    free(out_buf);
    free(err_buf);
    out_buf = NULL;
    err_buf = NULL;
    const char *argv_help[2] = {FASTCI_TEST_BIN, "--help"};
    rc = init_test_cli(argv_help, 2U, &out_buf, &out_len, &err_buf, &err_len);
    EXPECT_EQ_U64((uint64_t)rc, 0U);
    EXPECT_TRUE(out_buf != NULL && strstr(out_buf, "fastci init") != NULL);
    EXPECT_TRUE(strstr(out_buf, "--json") != NULL);
    free(out_buf);
    free(err_buf);

    /* Manifest JSON escaping: quotes, backslashes, tabs, newlines, control byte */
    init_test_root(root, sizeof(root), "escape");
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    init_test_write(root, "ws/src/a.c", "void f(void) {}\n");
    static const char k_escape_manifest[] =
        "{\"version\":\"1\",\"jobs\":[{\"id\":\"esc-job\","
        "\"shell\":\"echo \\\"q\\\" \\\\\\\\ path\\tline\\n\\u0001end\","
        "\"inputs\":[\"src/a.c\"],\"outputs\":[\"a.o\"]}]}\n";
    init_test_write(root, "ws/fastci.json", k_escape_manifest);
    fci_init_report_t r;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_init_scan(ws, NULL, true, &r, &err), FCI_OK);
    EXPECT_EQ_U64(r.step_count, 1U);
    char *ej = NULL;
    size_t ejl = 0U;
    EXPECT_EQ_U64(fci_init_report_to_json(&r, &ej, &ejl, &err), FCI_OK);
    EXPECT_TRUE(ej != NULL && ejl > 0U);
    for (size_t i = 0U; i < ejl; ++i) {
        unsigned char c = (unsigned char)ej[i];
        EXPECT_TRUE(c == '\n' || c >= 0x20U);
    }
    EXPECT_TRUE(strstr(ej, "\\u0001") != NULL);
    JsonArena *eja = json_arena_create(NULL, 64U * 1024U);
    EXPECT_TRUE(eja != NULL);
    JsonError eje = JSON_OK;
    JsonValue *eroot = json_parse(eja, ej, ejl, &eje);
    EXPECT_TRUE(eroot != NULL);
    JsonValue *estep = init_test_find_step(eroot, "esc-job");
    EXPECT_TRUE(estep != NULL);
    JsonValue *cmdv = NULL;
    const char *cmds = NULL;
    uint32_t cmdl = 0U;
    EXPECT_TRUE(json_obj_get(estep, "command", &cmdv) == JSON_OK);
    EXPECT_TRUE(json_get_string(cmdv, &cmds, &cmdl) == JSON_OK);
    static const char k_expected_cmd[] = "echo \"q\" \\\\ path\tline\n" "\x01" "end";
    EXPECT_EQ_U64(cmdl, sizeof(k_expected_cmd) - 1U);
    EXPECT_TRUE(memcmp(cmds, k_expected_cmd, sizeof(k_expected_cmd) - 1U) == 0);
    json_arena_destroy(eja);
    free(ej);
    fci_init_report_free(&r);
    (void)fci_remove_tree(root, NULL);
}
/* ---- Hook manifest/config(schema) + output strict validation ---- */
void test_hooks_manifest_and_output_validation(void) {
    fci_pipeline_t p;
    fci_err_t      err;
    fci_err_clear(&err);

    static const char k_valid[] =
        "{\"hooks\":{\"scan\":{\"command\":[\"tool\",\"--deps\"],\"timeout_ms\":2500,"
        "\"max_output_bytes\":4096,\"languages\":[\"foo\",\"bar\"]}},"
        "\"jobs\":[{\"id\":\"j\",\"cmd\":[\"x\"],\"dep_hook\":\"scan\"}]}";
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_valid, sizeof(k_valid) - 1U, ".", &p, &err), FCI_OK);
    EXPECT_EQ_U64(p.hook_count, 1U);
    EXPECT_STREQ(p.hooks[0].name, "scan");
    EXPECT_STREQ(p.hooks[0].command[0], "tool");
    EXPECT_EQ_U64(p.hooks[0].command_count, 2U);
    EXPECT_EQ_U64(p.hooks[0].timeout_ms, 2500U);
    EXPECT_EQ_U64(p.hooks[0].max_output_bytes, 4096U);
    EXPECT_EQ_U64(p.hooks[0].language_count, 2U);
    EXPECT_TRUE(p.jobs[0].dep_hook == &p.hooks[0]);
    EXPECT_STREQ(p.jobs[0].dep_hook_name, "scan");
    EXPECT_TRUE(p.jobs[0].cacheable);
    fci_pipeline_destroy(&p);

    /* A job with explicit lang auto-binds to a unique hook declaring it. */
    static const char k_auto_lang[] =
        "{\"hooks\":{\"scan\":{\"command\":[\"tool\"],\"languages\":[\"foo\"]}},"
        "\"jobs\":[{\"id\":\"j\",\"cmd\":[\"x\"],\"lang\":\"foo\"}]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_auto_lang, sizeof(k_auto_lang) - 1U, ".", &p, &err), FCI_OK);
    EXPECT_TRUE(p.jobs[0].dep_hook == &p.hooks[0]);
    EXPECT_STREQ(p.jobs[0].lang_name, "foo");
    fci_pipeline_destroy(&p);

    static const char k_ambig_lang[] =
        "{\"hooks\":{\"a\":{\"command\":[\"t1\"],\"languages\":[\"foo\"]},"
        "\"b\":{\"command\":[\"t2\"],\"languages\":[\"foo\"]}},"
        "\"jobs\":[{\"id\":\"j\",\"cmd\":[\"x\"],\"lang\":\"foo\"}]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_ambig_lang, sizeof(k_ambig_lang) - 1U, ".", &p, &err),
                  FCI_ERR_PARSE);

    /* Unknown hook reference, wrong types, unknown hook fields, unsafe command path. */
    static const char k_unknown_ref[] =
        "{\"hooks\":{\"scan\":{\"command\":[\"tool\"]}},"
        "\"jobs\":[{\"id\":\"j\",\"cmd\":[\"x\"],\"dep_hook\":\"missing\"}]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_unknown_ref, sizeof(k_unknown_ref) - 1U, ".", &p, &err),
                  FCI_ERR_PARSE);
    EXPECT_TRUE(strstr(err.msg, "missing") != NULL);

    static const char k_unknown_field[] =
        "{\"hooks\":{\"scan\":{\"command\":[\"tool\"],\"bogus\":1}},"
        "\"jobs\":[{\"id\":\"j\",\"cmd\":[\"x\"],\"dep_hook\":\"scan\"}]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_unknown_field, sizeof(k_unknown_field) - 1U, ".", &p, &err),
                  FCI_ERR_PARSE);
    EXPECT_TRUE(strstr(err.msg, "unknown field") != NULL);

    static const char k_bad_hooks_type[] =
        "{\"hooks\":[],\"jobs\":[{\"id\":\"j\",\"cmd\":[\"x\"]}]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_bad_hooks_type, sizeof(k_bad_hooks_type) - 1U, ".", &p, &err),
                  FCI_ERR_PARSE);

    static const char k_missing_cmd[] =
        "{\"hooks\":{\"scan\":{}},\"jobs\":[{\"id\":\"j\",\"cmd\":[\"x\"]}]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_missing_cmd, sizeof(k_missing_cmd) - 1U, ".", &p, &err),
                  FCI_ERR_PARSE);

    static const char k_empty_cmd[] =
        "{\"hooks\":{\"scan\":{\"command\":[]}},\"jobs\":[{\"id\":\"j\",\"cmd\":[\"x\"]}]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_empty_cmd, sizeof(k_empty_cmd) - 1U, ".", &p, &err),
                  FCI_ERR_PARSE);

    static const char k_bad_timeout[] =
        "{\"hooks\":{\"scan\":{\"command\":[\"tool\"],\"timeout_ms\":0}},"
        "\"jobs\":[{\"id\":\"j\",\"cmd\":[\"x\"],\"dep_hook\":\"scan\"}]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_bad_timeout, sizeof(k_bad_timeout) - 1U, ".", &p, &err),
                  FCI_ERR_PARSE);

    static const char k_bad_timeout_type[] =
        "{\"hooks\":{\"scan\":{\"command\":[\"tool\"],\"timeout_ms\":\"5\"}},"
        "\"jobs\":[{\"id\":\"j\",\"cmd\":[\"x\"],\"dep_hook\":\"scan\"}]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_bad_timeout_type, sizeof(k_bad_timeout_type) - 1U, ".", &p, &err),
                  FCI_ERR_PARSE);

    static const char k_bad_maxout[] =
        "{\"hooks\":{\"scan\":{\"command\":[\"tool\"],\"max_output_bytes\":32}},"
        "\"jobs\":[{\"id\":\"j\",\"cmd\":[\"x\"],\"dep_hook\":\"scan\"}]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_bad_maxout, sizeof(k_bad_maxout) - 1U, ".", &p, &err),
                  FCI_ERR_PARSE);

    static const char k_bad_lang[] =
        "{\"hooks\":{\"scan\":{\"command\":[\"tool\"],\"languages\":[\"bad/lang\"]}},"
        "\"jobs\":[{\"id\":\"j\",\"cmd\":[\"x\"],\"dep_hook\":\"scan\"}]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_bad_lang, sizeof(k_bad_lang) - 1U, ".", &p, &err),
                  FCI_ERR_PARSE);

    static const char k_unsafe_cmd[] =
        "{\"hooks\":{\"scan\":{\"command\":[\"../evil\",\"x\"]}},"
        "\"jobs\":[{\"id\":\"j\",\"cmd\":[\"x\"],\"dep_hook\":\"scan\"}]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_unsafe_cmd, sizeof(k_unsafe_cmd) - 1U, ".", &p, &err),
                  FCI_ERR_UNSAFE);

    static const char k_bad_ref_type[] =
        "{\"hooks\":{\"scan\":{\"command\":[\"tool\"]}},"
        "\"jobs\":[{\"id\":\"j\",\"cmd\":[\"x\"],\"dep_hook\":123}]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_bad_ref_type, sizeof(k_bad_ref_type) - 1U, ".", &p, &err),
                  FCI_ERR_PARSE);

    /* Oversized command argument and argument count limits. */
    char big[8192];
    size_t pos = 0U;
    bool ok = test_buf_append(big, sizeof(big), &pos,
                              "{\"hooks\":{\"scan\":{\"command\":[\"tool\",\"");
    if (ok) {
        memset(big + pos, 'a', 5000U);
        pos += 5000U;
        big[pos] = '\0';
        ok = test_buf_append(big, sizeof(big), &pos,
                             "\"]}},\"jobs\":[{\"id\":\"j\",\"cmd\":[\"x\"]}]}");
    }
    EXPECT_TRUE(ok);
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(big, pos, ".", &p, &err), FCI_ERR_LIMIT);

    char many[16384];
    pos = 0U;
    ok = test_buf_append(many, sizeof(many), &pos,
                         "{\"hooks\":{\"scan\":{\"command\":[\"tool\"");
    for (unsigned i = 0U; ok && i < 512U; ++i) {
        ok = test_buf_append(many, sizeof(many), &pos, ",\"a\"");
    }
    if (ok) {
        ok = test_buf_append(many, sizeof(many), &pos,
                             "]}},\"jobs\":[{\"id\":\"j\",\"cmd\":[\"x\"]}]}");
    }
    EXPECT_TRUE(ok);
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(many, pos, ".", &p, &err), FCI_ERR_LIMIT);

    /* Standalone hooks file parsing shares strict schema. */
    fci_hook_registry_t reg;
    memset(&reg, 0, sizeof(reg));
    static const char k_reg_valid[] =
        "{\"hooks\":{\"h\":{\"command\":[\"tool\",\"--x\"],\"timeout_ms\":1500}}}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_hook_registry_parse_mem(k_reg_valid, sizeof(k_reg_valid) - 1U,
                                              ".", &reg, &err), FCI_OK);
    EXPECT_EQ_U64(reg.count, 1U);
    EXPECT_TRUE(fci_hook_registry_find(&reg, "h") != NULL);
    EXPECT_TRUE(fci_hook_registry_find(&reg, "nope") == NULL);
    fci_hook_registry_free(&reg);

    static const char k_reg_unknown_top[] =
        "{\"hooks\":{\"h\":{\"command\":[\"tool\"]}},\"jobs\":[]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_hook_registry_parse_mem(k_reg_unknown_top,
                                              sizeof(k_reg_unknown_top) - 1U,
                                              ".", &reg, &err), FCI_ERR_PARSE);
    static const char k_reg_unknown_field[] =
        "{\"hooks\":{\"h\":{\"command\":[\"tool\"],\"extra\":\"x\"}}}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_hook_registry_parse_mem(k_reg_unknown_field,
                                              sizeof(k_reg_unknown_field) - 1U,
                                              ".", &reg, &err), FCI_ERR_PARSE);

    /* Output JSON strict schema, sorting/dedup, bounds and path safety. */
    fci_hook_result_t res;
    static const char k_out_valid[] =
        "{\"dependencies\":[\"b.txt\",\"a.txt\",\"a.txt\"],\"cacheable\":false,"
        "\"digest_inputs\":[\"z=1\",\"a=2\",\"a=2\"],\"reason\":\"opaque x\"}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_hook_parse_output(k_out_valid, sizeof(k_out_valid) - 1U, &res, &err), FCI_OK);
    EXPECT_EQ_U64(res.dependency_count, 2U);
    EXPECT_STREQ(res.dependencies[0], "a.txt");
    EXPECT_STREQ(res.dependencies[1], "b.txt");
    EXPECT_EQ_U64(res.digest_input_count, 2U);
    EXPECT_STREQ(res.digest_inputs[0], "a=2");
    EXPECT_STREQ(res.digest_inputs[1], "z=1");
    EXPECT_TRUE(!res.cacheable);
    EXPECT_STREQ(res.reason, "opaque x");
    fci_hook_result_free(&res);

    static const char *const k_bad_outputs[] = {
        "not json",
        "[]",
        "{\"dependencies\":[],\"extra\":1}",
        "{\"cacheable\":true}",
        "{\"dependencies\":\"x\"}",
        "{\"dependencies\":[1]}",
        "{\"dependencies\":[],\"cacheable\":1}",
        "{\"dependencies\":[],\"cacheable\":\"yes\"}",
        "{\"dependencies\":[],\"digest_inputs\":\"x\"}",
        "{\"dependencies\":[],\"digest_inputs\":[1]}",
        "{\"dependencies\":[],\"reason\":123}",
        "{\"dependencies\":[\"a\\u0000b\"]}",
        "{\"dependencies\":[\"\"]}"
    };
    for (size_t i = 0U; i < sizeof(k_bad_outputs) / sizeof(k_bad_outputs[0]); ++i) {
        fci_err_clear(&err);
        fci_hook_result_t br;
        memset(&br, 0, sizeof(br));
        fci_status_t st = fci_hook_parse_output(k_bad_outputs[i], strlen(k_bad_outputs[i]),
                                               &br, &err);
        EXPECT_TRUE(st != FCI_OK);
        fci_hook_result_free(&br);
    }
    static const char *const k_unsafe_outputs[] = {
        "{\"dependencies\":[\"../escape\"]}",
        "{\"dependencies\":[\"/etc/passwd\"]}",
        "{\"dependencies\":[\"C:/Windows/x\"]}",
        "{\"dependencies\":[\".\"]}",
        "{\"dependencies\":[\"a/../b\"]}",
        "{\"dependencies\":[\"src/*.c\"]}",
        "{\"dependencies\":[\"!src/a.c\"]}",
        "{\"dependencies\":[\"src\\\\..\\\\b\"]}"
    };
    for (size_t i = 0U; i < sizeof(k_unsafe_outputs) / sizeof(k_unsafe_outputs[0]); ++i) {
        fci_err_clear(&err);
        fci_hook_result_t br;
        memset(&br, 0, sizeof(br));
        fci_status_t st = fci_hook_parse_output(k_unsafe_outputs[i],
                                               strlen(k_unsafe_outputs[i]), &br, &err);
        EXPECT_EQ_U64((uint64_t)st, (uint64_t)FCI_ERR_UNSAFE);
        fci_hook_result_free(&br);
    }
    /* Normalization of safe duplicate separators/dot segments. */
    static const char k_out_norm[] =
        "{\"dependencies\":[\"src//sub/./a.foo\",\"src\\\\sub\\\\b.foo\"]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_hook_parse_output(k_out_norm, sizeof(k_out_norm) - 1U, &res, &err), FCI_OK);
    EXPECT_EQ_U64(res.dependency_count, 2U);
    EXPECT_STREQ(res.dependencies[0], "src/sub/a.foo");
    EXPECT_STREQ(res.dependencies[1], "src/sub/b.foo");
    fci_hook_result_free(&res);

    /* Output reason length limit. */
    char long_reason[1024];
    pos = 0U;
    ok = test_buf_append(long_reason, sizeof(long_reason), &pos,
                         "{\"dependencies\":[],\"reason\":\"");
    if (ok) {
        memset(long_reason + pos, 'r', 300U);
        pos += 300U;
        long_reason[pos] = '\0';
        ok = test_buf_append(long_reason, sizeof(long_reason), &pos, "\"}");
    }
    EXPECT_TRUE(ok);
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_hook_parse_output(long_reason, pos, &res, &err), FCI_ERR_LIMIT);
}
void test_hooks_execution_safety(void) {
#if defined(FASTCI_FAKE_HOOK)
    char cwd[FCI_MAX_PATH];
    char root[FCI_MAX_PATH];
    char dep[FCI_MAX_PATH];
    char marker[FCI_MAX_PATH];
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), &err), FCI_OK);
    (void)snprintf(root, sizeof(root), ".fastci_t_hookexec_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep, sizeof(dep), root, "dep.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(marker, sizeof(marker), root, "marker.txt"), FCI_OK);
    const char *dep_v1 = "dep-v1\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep, dep_v1, strlen(dep_v1), 0644U, &err), FCI_OK);

    char hp[1024];
    EXPECT_TRUE(test_json_escape(FASTCI_FAKE_HOOK, hp, sizeof(hp)));
    char reg_json[4096];
    int rn = snprintf(reg_json, sizeof(reg_json),
        "{\"hooks\":{\"h\":{\"command\":[\"%s\",\"--mode\",\"valid\",\"--dep\",\"dep.txt\","
        "\"--digest\",\"k=v1\"],\"timeout_ms\":2000,\"max_output_bytes\":4096}}}", hp);
    EXPECT_TRUE(rn > 0 && (size_t)rn < sizeof(reg_json));

    fci_hook_registry_t reg;
    memset(&reg, 0, sizeof(reg));
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_hook_registry_parse_mem(reg_json, (size_t)rn, root, &reg, &err), FCI_OK);
    const fci_hook_def_t *hook = fci_hook_registry_find(&reg, "h");
    EXPECT_TRUE(hook != NULL);
    if (hook == NULL) {
        fci_hook_registry_free(&reg);
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_hook_request_t req;
    memset(&req, 0, sizeof(req));
    req.workspace_root = root;
    req.kind           = "dep";
    req.job_id         = "job1";

    fci_hook_result_t res;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_hook_run(hook, &req, &res, &err), FCI_OK);
    EXPECT_TRUE(res.cacheable);
    EXPECT_EQ_U64(res.dependency_count, 1U);
    EXPECT_STREQ(res.dependencies[0], "dep.txt");
    EXPECT_EQ_U64(res.digest_input_count, 1U);
    EXPECT_STREQ(res.digest_inputs[0], "k=v1");
    fci_hook_result_free(&res);

    /* Dependency content and hook identity/config changes alter the key digest. */
    fci_blake3_t h1, h2, h3;
    fci_blake3_init(&h1);
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_hook_run_and_hash(hook, &req, NULL, FCI_STATCACHE_STRICT, &h1, NULL, &err), FCI_OK);
    fci_digest_t d1, d2;
    fci_blake3_final(&h1, &d1);
    const char *dep_v2 = "dep-v2-changed\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep, dep_v2, strlen(dep_v2), 0644U, &err), FCI_OK);
    fci_blake3_init(&h2);
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_hook_run_and_hash(hook, &req, NULL, FCI_STATCACHE_STRICT, &h2, NULL, &err), FCI_OK);
    fci_blake3_final(&h2, &d2);
    EXPECT_TRUE(!fci_digest_eq(&d1, &d2));

    fci_hook_registry_t reg2;
    memset(&reg2, 0, sizeof(reg2));
    char reg2_json[4096];
    rn = snprintf(reg2_json, sizeof(reg2_json),
        "{\"hooks\":{\"h\":{\"command\":[\"%s\",\"--mode\",\"valid\",\"--dep\",\"dep.txt\","
        "\"--digest\",\"k=v2\"],\"timeout_ms\":2000,\"max_output_bytes\":4096}}}", hp);
    EXPECT_TRUE(rn > 0 && (size_t)rn < sizeof(reg2_json));
    EXPECT_EQ_U64(fci_hook_registry_parse_mem(reg2_json, (size_t)rn, root, &reg2, &err), FCI_OK);
    const fci_hook_def_t *hook2 = fci_hook_registry_find(&reg2, "h");
    EXPECT_TRUE(hook2 != NULL);
    fci_blake3_init(&h3);
    fci_err_clear(&err);
    if (hook2 != NULL) {
        EXPECT_EQ_U64(fci_hook_run_and_hash(hook2, &req, NULL, FCI_STATCACHE_STRICT, &h3, NULL, &err), FCI_OK);
    }
    fci_digest_t d3;
    fci_blake3_final(&h3, &d3);
    EXPECT_TRUE(!fci_digest_eq(&d1, &d3));
    fci_hook_registry_free(&reg2);

    /* Helper to build an ad-hoc hook def with the mock helper. */
    const char *arg_invalid[] = {FASTCI_FAKE_HOOK, "--mode", "invalid-json", NULL};
    const char *arg_unknown[] = {FASTCI_FAKE_HOOK, "--mode", "unknown-field", NULL};
    const char *arg_missing[] = {FASTCI_FAKE_HOOK, "--mode", "missing-deps", NULL};
    const char *arg_huge[]    = {FASTCI_FAKE_HOOK, "--mode", "huge", NULL};
    const char *arg_hugeerr[] = {FASTCI_FAKE_HOOK, "--mode", "huge-stderr", NULL};
    const char *arg_fail[]    = {FASTCI_FAKE_HOOK, "--mode", "fail", NULL};
    const char *arg_hangmark[] = {FASTCI_FAKE_HOOK, "--mode", "hang", "--marker",
                                  "marker.txt", NULL};
    const char *arg_opaque[]  = {FASTCI_FAKE_HOOK, "--mode", "valid", "--dep", "dep.txt",
                                 "--cacheable", "0", "--reason", "custom opaque", NULL};
    const char *arg_unsafe[]  = {FASTCI_FAKE_HOOK, "--mode", "valid", "--dep", "../escape", NULL};
    const char *arg_ghost[]   = {FASTCI_FAKE_HOOK, "--mode", "valid", "--dep", "ghost.txt", NULL};
    const char *arg_env[]     = {FASTCI_FAKE_HOOK, "--mode", "env-check", "--dep", "dep.txt", NULL};
    const char *arg_missing_exe[] = {"fastci_definitely_missing_hook_exe_xyz", NULL};
    const char *arg_sleep[]   = {FASTCI_FAKE_HOOK, "--mode", "sleep-valid", "--sleep-ms", "60",
                                 "--dep", "dep.txt", NULL};
    struct {
        const char *name;
        const char **argv;
        size_t argc;
        uint64_t timeout_ms;
        size_t maxout;
    } cases[] = {
        {"invalid", arg_invalid, 3U, 2000U, 4096U},
        {"unknown", arg_unknown, 3U, 2000U, 4096U},
        {"missingdeps", arg_missing, 3U, 2000U, 4096U},
        {"huge", arg_huge, 3U, 2000U, 128U},
        {"hugeerr", arg_hugeerr, 3U, 2000U, 128U},
        {"fail", arg_fail, 3U, 2000U, 4096U},
        {"unsafe", arg_unsafe, 5U, 2000U, 4096U},
        {"missingexe", arg_missing_exe, 1U, 2000U, 4096U},
        {"opaque", arg_opaque, 9U, 2000U, 4096U},
        {"ghost", arg_ghost, 5U, 2000U, 4096U}
    };
    for (size_t i = 0U; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        fci_hook_def_t hd;
        memset(&hd, 0, sizeof(hd));
        hd.name             = cases[i].name;
        hd.command          = cases[i].argv;
        hd.command_count    = cases[i].argc;
        hd.timeout_ms       = cases[i].timeout_ms;
        hd.max_output_bytes = cases[i].maxout;
        fci_err_clear(&err);
        fci_hook_result_t rr;
        memset(&rr, 0, sizeof(rr));
        fci_status_t st = fci_hook_run(&hd, &req, &rr, &err);
        if (strcmp(cases[i].name, "opaque") == 0) {
            EXPECT_EQ_U64((uint64_t)st, (uint64_t)FCI_OK);
            EXPECT_TRUE(!rr.cacheable);
            EXPECT_STREQ(rr.reason, "custom opaque");
            fci_hook_result_free(&rr);
            fci_err_clear(&err);
            fci_blake3_t hh;
            fci_blake3_init(&hh);
            EXPECT_EQ_U64(fci_hook_run_and_hash(&hd, &req, NULL, FCI_STATCACHE_STRICT,
                                                &hh, NULL, &err), FCI_ERR_UNSUP);
            EXPECT_TRUE(strstr(err.msg, "custom opaque") != NULL);
        } else if (strcmp(cases[i].name, "ghost") == 0) {
            EXPECT_EQ_U64((uint64_t)st, (uint64_t)FCI_OK);
            fci_hook_result_free(&rr);
            fci_err_clear(&err);
            fci_blake3_t hh;
            fci_blake3_init(&hh);
            EXPECT_EQ_U64(fci_hook_run_and_hash(&hd, &req, NULL, FCI_STATCACHE_STRICT,
                                                &hh, NULL, &err), FCI_ERR_NOTFOUND);
        } else if (strcmp(cases[i].name, "huge") == 0 ||
                   strcmp(cases[i].name, "hugeerr") == 0) {
            EXPECT_EQ_U64((uint64_t)st, (uint64_t)FCI_ERR_LIMIT);
            EXPECT_TRUE(strstr(err.msg, "exceeded") != NULL);
            fci_hook_result_free(&rr);
        } else if (strcmp(cases[i].name, "fail") == 0) {
            EXPECT_EQ_U64((uint64_t)st, (uint64_t)FCI_ERR_IO);
            EXPECT_TRUE(strstr(err.msg, "status 7") != NULL);
            fci_hook_result_free(&rr);
        } else if (strcmp(cases[i].name, "unsafe") == 0) {
            EXPECT_EQ_U64((uint64_t)st, (uint64_t)FCI_ERR_UNSAFE);
            fci_hook_result_free(&rr);
        } else if (strcmp(cases[i].name, "missingexe") == 0) {
            EXPECT_TRUE(st != FCI_OK);
            EXPECT_TRUE(strstr(err.msg, "not found") != NULL ||
                        strstr(err.msg, "spawn") != NULL);
            fci_hook_result_free(&rr);
        } else {
            EXPECT_EQ_U64((uint64_t)st, (uint64_t)FCI_ERR_PARSE);
            fci_hook_result_free(&rr);
        }
    }

    /* Timeout kills the process tree/group: delayed grandchild marker absent. */
    {
        fci_hook_def_t hd;
        memset(&hd, 0, sizeof(hd));
        hd.name             = "hang";
        hd.command          = arg_hangmark;
        hd.command_count    = 5U;
        hd.timeout_ms       = 150U;
        hd.max_output_bytes = 4096U;
        fci_hook_result_t rr;
        fci_err_clear(&err);
        uint64_t t0 = fci_now_ns();
        fci_status_t st = fci_hook_run(&hd, &req, &rr, &err);
        uint64_t elapsed = fci_now_ns() - t0;
        EXPECT_EQ_U64((uint64_t)st, (uint64_t)FCI_ERR_TIMEOUT);
        EXPECT_TRUE(strstr(err.msg, "timed out") != NULL);
        EXPECT_TRUE(elapsed < 5000000000ULL);
        fci_hook_result_free(&rr);
        test_sleep_ms(1200U);
        EXPECT_TRUE(!fci_file_exists(marker));
    }

    /* Sanitized environment: secrets stripped; recursion guards present. */
    {
        test_env_slot_t saved[6];
        saved[0].name = "FASTCI_TEST_SECRET";
        saved[1].name = "FASTCI_REMOTE_TOKEN";
        saved[2].name = "FASTCI_DIST_TOKEN";
        saved[3].name = "FASTCI_HOOK_ACTIVE";
        saved[4].name = "FASTCI_HOOKS_FILE";
        saved[5].name = "FASTCI_DEP_HOOK";
        test_env_save_all(saved, 6U);
        test_env_set_var("FASTCI_TEST_SECRET", "must-not-leak");
        test_env_set_var("FASTCI_REMOTE_TOKEN", "must-not-leak");
        test_env_set_var("FASTCI_DIST_TOKEN", "must-not-leak");
        test_env_set_var("FASTCI_HOOK_ACTIVE", NULL);

        fci_hook_def_t hd;
        memset(&hd, 0, sizeof(hd));
        hd.name             = "env";
        hd.command          = arg_env;
        hd.command_count    = 5U;
        hd.timeout_ms       = 3000U;
        hd.max_output_bytes = 4096U;
        fci_hook_result_t rr;
        fci_err_clear(&err);
        EXPECT_EQ_U64(fci_hook_run(&hd, &req, &rr, &err), FCI_OK);
        EXPECT_EQ_U64(rr.dependency_count, 1U);
        fci_hook_result_free(&rr);

        test_env_set_var("FASTCI_HOOK_ACTIVE", "1");
        fci_err_clear(&err);
        EXPECT_EQ_U64(fci_hook_run(&hd, &req, &rr, &err), FCI_ERR_UNSUP);
        EXPECT_TRUE(strstr(err.msg, "recursion") != NULL);
        fci_hook_result_free(&rr);
        test_env_restore_all(saved, 6U);
    }

    /* Concurrent hook invocations are isolated and complete cleanly. */
    {
        fci_hook_def_t hd;
        memset(&hd, 0, sizeof(hd));
        hd.name             = "conc";
        hd.command          = arg_sleep;
        hd.command_count    = 7U;
        hd.timeout_ms       = 5000U;
        hd.max_output_bytes = 4096U;
        hook_test_thread_arg_t args[4];
        fci_thread_t *threads[4];
        memset(args, 0, sizeof(args));
        for (size_t i = 0U; i < 4U; ++i) {
            args[i].hook = &hd;
            args[i].req  = &req;
        }
        for (size_t i = 0U; i < 4U; ++i) {
            threads[i] = fci_thread_create(hook_test_thread_fn, &args[i]);
        }
        for (size_t i = 0U; i < 4U; ++i) {
            if (threads[i] != NULL) {
                fci_thread_join(threads[i]);
            }
        }
        for (size_t i = 0U; i < 4U; ++i) {
            EXPECT_TRUE(args[i].ok);
        }
    }

    fci_hook_registry_free(&reg);
    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- Pipeline E2E: hook cache key/invalidation/fail-closed ---- */
void test_hooks_pipeline_e2e(void) {
#if defined(FASTCI_FAKE_HOOK) && defined(FASTCI_FAKE_CC)
    char cwd[FCI_MAX_PATH];
    char root[FCI_MAX_PATH];
    char abs_root[FCI_MAX_PATH];
    char src[FCI_MAX_PATH];
    char dep_a[FCI_MAX_PATH];
    char dep_b[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH];
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), &err), FCI_OK);
    (void)snprintf(root, sizeof(root), ".fastci_t_hookpipe_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(abs_root, sizeof(abs_root), cwd, root), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(abs_root, &err), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), abs_root, "src.foo"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_a, sizeof(dep_a), abs_root, "dep_a.foo"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_b, sizeof(dep_b), abs_root, "dep_b.foo"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), abs_root, "obj.bin"), FCI_OK);
    const char *src_body = "source-v1\n";
    const char *dep_a_v1 = "dep-a-v1\n";
    const char *dep_b_v1 = "dep-b-v1\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_body, strlen(src_body), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(dep_a, dep_a_v1, strlen(dep_a_v1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(dep_b, dep_b_v1, strlen(dep_b_v1), 0644U, &err), FCI_OK);

    fci_sched_opts_t sopts;
    memset(&sopts, 0, sizeof(sopts));
    sopts.max_workers = 2U;
    sopts.use_cache   = true;
    sopts.fail_fast   = true;

    char manifest[8192];
    int  mn = test_hook_manifest_build(
        manifest, sizeof(manifest),
        ",\"--mode\",\"valid\",\"--dep\",\"src.foo\",\"--dep\",\"dep_a.foo\","
        "\"--dep\",\"dep_b.foo\",\"--digest\",\"mode=v1\"",
        ",\"timeout_ms\":3000", true, NULL);
    EXPECT_TRUE(mn > 0 && (size_t)mn < sizeof(manifest));

    fci_pipeline_t p;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(manifest, (size_t)mn, abs_root, &p, &err), FCI_OK);
    fci_run_summary_t s;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s, &err), FCI_OK);
    EXPECT_TRUE(s.success && s.jobs_passed == 1U && s.jobs_cached == 0U);
    EXPECT_TRUE(s.runs[0].has_action_key);
    EXPECT_TRUE(s.runs[0].opaque_reason[0] == '\0');
    EXPECT_TRUE(fci_file_exists(obj));
    fci_run_summary_free(&s);

    /* Warm hit after removing output. */
    (void)fci_remove_file(obj);
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s, &err), FCI_OK);
    EXPECT_TRUE(s.success && s.jobs_cached == 1U);
    EXPECT_TRUE(fci_file_exists(obj));
    fci_run_summary_free(&s);

    /* Mutating a hook-reported dependency invalidates cache. */
    const char *dep_a_v2 = "dep-a-v2-changed\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_a, dep_a_v2, strlen(dep_a_v2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s, &err), FCI_OK);
    EXPECT_TRUE(s.success && s.jobs_passed == 1U && s.jobs_cached == 0U);
    EXPECT_TRUE(fci_file_exists(obj));
    fci_run_summary_free(&s);
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s, &err), FCI_OK);
    EXPECT_TRUE(s.success && s.jobs_cached == 1U);
    fci_run_summary_free(&s);

    /* Mutating the source file (also reported) invalidates cache. */
    const char *src_v2 = "source-v2-changed\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_v2, strlen(src_v2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s, &err), FCI_OK);
    EXPECT_TRUE(s.success && s.jobs_passed == 1U && s.jobs_cached == 0U);
    fci_run_summary_free(&s);

    /* Changing hook command args/digest inputs invalidates cache. */
    char manifest2[8192];
    mn = test_hook_manifest_build(
        manifest2, sizeof(manifest2),
        ",\"--mode\",\"valid\",\"--dep\",\"src.foo\",\"--dep\",\"dep_a.foo\","
        "\"--dep\",\"dep_b.foo\",\"--digest\",\"mode=v2\"",
        ",\"timeout_ms\":3000", true, NULL);
    EXPECT_TRUE(mn > 0 && (size_t)mn < sizeof(manifest2));
    fci_pipeline_t p2;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(manifest2, (size_t)mn, abs_root, &p2, &err), FCI_OK);
    EXPECT_EQ_U64(fci_sched_run(&p2, &sopts, &s, &err), FCI_OK);
    EXPECT_TRUE(s.success && s.jobs_passed == 1U && s.jobs_cached == 0U);
    fci_run_summary_free(&s);
    EXPECT_EQ_U64(fci_sched_run(&p2, &sopts, &s, &err), FCI_OK);
    EXPECT_TRUE(s.success && s.jobs_cached == 1U);
    fci_run_summary_free(&s);
    fci_pipeline_destroy(&p2);

    /* Changing hook timeout/config invalidates cache even if command is same. */
    char manifest3[8192];
    mn = test_hook_manifest_build(
        manifest3, sizeof(manifest3),
        ",\"--mode\",\"valid\",\"--dep\",\"src.foo\",\"--dep\",\"dep_a.foo\","
        "\"--dep\",\"dep_b.foo\",\"--digest\",\"mode=v1\"",
        ",\"timeout_ms\":2500", true, NULL);
    EXPECT_TRUE(mn > 0 && (size_t)mn < sizeof(manifest3));
    fci_pipeline_t p3;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(manifest3, (size_t)mn, abs_root, &p3, &err), FCI_OK);
    EXPECT_EQ_U64(fci_sched_run(&p3, &sopts, &s, &err), FCI_OK);
    EXPECT_TRUE(s.success && s.jobs_passed == 1U && s.jobs_cached == 0U);
    fci_run_summary_free(&s);
    fci_pipeline_destroy(&p3);

    /* Editing the hook executable content invalidates cache (copy helper, append byte). */
    char tools_dir[FCI_MAX_PATH];
    char copy_path[FCI_MAX_PATH];
#if defined(FCI_OS_WINDOWS)
    const char *copy_name = "hooktool.exe";
#else
    const char *copy_name = "hooktool";
#endif
    EXPECT_EQ_U64(fci_path_join(tools_dir, sizeof(tools_dir), abs_root, "tools"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(tools_dir, &err), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(copy_path, sizeof(copy_path), tools_dir, copy_name), FCI_OK);
    EXPECT_EQ_U64(fci_copy_file(FASTCI_FAKE_HOOK, copy_path, &err), FCI_OK);
#if !defined(FCI_OS_WINDOWS)
    EXPECT_EQ_U64((uint64_t)chmod(copy_path, 0755), 0U);
#endif
    char rel_cmd[128];
    (void)snprintf(rel_cmd, sizeof(rel_cmd), "./tools/%s", copy_name);
    char manifest4[8192];
    mn = test_hook_manifest_build_ex(
        manifest4, sizeof(manifest4), rel_cmd,
        ",\"--mode\",\"valid\",\"--dep\",\"src.foo\",\"--dep\",\"dep_a.foo\","
        "\"--dep\",\"dep_b.foo\",\"--digest\",\"mode=v1\"",
        ",\"timeout_ms\":3000", true, NULL);
    EXPECT_TRUE(mn > 0 && (size_t)mn < sizeof(manifest4));
    fci_pipeline_t p4;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(manifest4, (size_t)mn, abs_root, &p4, &err), FCI_OK);
    EXPECT_EQ_U64(fci_sched_run(&p4, &sopts, &s, &err), FCI_OK);
    EXPECT_TRUE(s.success && s.jobs_passed == 1U && s.jobs_cached == 0U);
    fci_run_summary_free(&s);
    EXPECT_EQ_U64(fci_sched_run(&p4, &sopts, &s, &err), FCI_OK);
    EXPECT_TRUE(s.success && s.jobs_cached == 1U);
    fci_run_summary_free(&s);
    {
        uint8_t *hook_bytes = NULL;
        size_t   hook_len   = 0U;
        EXPECT_EQ_U64(fci_read_file(copy_path, 64U * 1024U * 1024U,
                                    &hook_bytes, &hook_len, &err), FCI_OK);
        uint8_t *edited = (uint8_t *)malloc(hook_len + 1U);
        EXPECT_TRUE(edited != NULL);
        memcpy(edited, hook_bytes, hook_len);
        edited[hook_len] = (uint8_t)'X';
        /* Atomic replace avoids transient ETXTBSY while a just-exited hook
         * executable's old inode is still being torn down on slow runners. */
        EXPECT_EQ_U64(fci_write_file_atomic(copy_path, edited, hook_len + 1U,
                                            0755U, &err), FCI_OK);
#if !defined(FCI_OS_WINDOWS)
        EXPECT_EQ_U64((uint64_t)chmod(copy_path, 0755), 0U);
#endif
        free(edited);
        free(hook_bytes);
    }
    EXPECT_EQ_U64(fci_sched_run(&p4, &sopts, &s, &err), FCI_OK);
    EXPECT_TRUE(s.success && s.jobs_passed == 1U && s.jobs_cached == 0U);
    fci_run_summary_free(&s);
    fci_pipeline_destroy(&p4);

    /* Unsupported language auto-binding via "languages" + job "lang". */
    char manifest_lang[8192];
    mn = test_hook_manifest_build(
        manifest_lang, sizeof(manifest_lang),
        ",\"--mode\",\"valid\",\"--dep\",\"src.foo\",\"--dep\",\"dep_a.foo\","
        "\"--dep\",\"dep_b.foo\"",
        ",\"languages\":[\"foo\"]", false, ",\"lang\":\"foo\"");
    EXPECT_TRUE(mn > 0 && (size_t)mn < sizeof(manifest_lang));
    fci_pipeline_t plang;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(manifest_lang, (size_t)mn, abs_root, &plang, &err), FCI_OK);
    EXPECT_TRUE(plang.jobs[0].dep_hook != NULL);
    fci_pipeline_destroy(&plang);

    /* Fail-closed cases: job still runs but never gets a cache hit. */
    struct {
        const char *args;
        const char *fields;
        const char *expect_substr;
        bool expect_timeout_bound;
    } fail_cases[] = {
        {",\"--mode\",\"fail\"", "", "exited with status", false},
        {",\"--mode\",\"invalid-json\"", "", "invalid output", false},
        {",\"--mode\",\"unknown-field\"", "", "unknown field", false},
        {",\"--mode\",\"missing-deps\"", "", "missing required 'dependencies'", false},
        {",\"--mode\",\"huge\"", ",\"max_output_bytes\":128", "output exceeded", false},
        {",\"--mode\",\"valid\",\"--dep\",\"../escape\"", "", "unsafe", false},
        {",\"--mode\",\"valid\",\"--dep\",\"ghost.foo\"", "", "not found", false},
        {",\"--mode\",\"hang\"", ",\"timeout_ms\":150", "timed out", true},
        {",\"--mode\",\"valid\",\"--dep\",\"dep_a.foo\",\"--cacheable\",\"0\",\"--reason\",\"verdict reason\"",
         "", "cacheable=false", false}
    };
    for (size_t ci = 0U; ci < sizeof(fail_cases) / sizeof(fail_cases[0]); ++ci) {
        char fm[8192];
        int fn = test_hook_manifest_build(fm, sizeof(fm), fail_cases[ci].args,
                                          fail_cases[ci].fields, true, NULL);
        EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fm));
        fci_pipeline_t pf;
        fci_err_clear(&err);
        EXPECT_EQ_U64(fci_manifest_parse_mem(fm, (size_t)fn, abs_root, &pf, &err), FCI_OK);
        for (int pass = 0; pass < 2; ++pass) {
            fci_run_summary_t sf;
            fci_err_clear(&err);
            uint64_t t0 = fci_now_ns();
            EXPECT_EQ_U64(fci_sched_run(&pf, &sopts, &sf, &err), FCI_OK);
            uint64_t elapsed = fci_now_ns() - t0;
            EXPECT_TRUE(sf.success);
            EXPECT_EQ_U64(sf.jobs_passed, 1U);
            EXPECT_EQ_U64(sf.jobs_cached, 0U);
            EXPECT_TRUE(sf.runs[0].state == FCI_JOB_OK);
            EXPECT_TRUE(!sf.runs[0].has_action_key);
            EXPECT_TRUE(strstr(sf.runs[0].opaque_reason, "dep_hook") != NULL);
            EXPECT_TRUE(strstr(sf.runs[0].opaque_reason,
                               fail_cases[ci].expect_substr) != NULL);
            if (fail_cases[ci].expect_timeout_bound) {
                EXPECT_TRUE(elapsed < 5000000000ULL);
            }
            fci_run_summary_free(&sf);
        }
        fci_pipeline_destroy(&pf);
    }

    /* Missing hook executable fails closed at runtime (parse still valid). */
    {
        char cpp[1024];
        EXPECT_TRUE(test_json_escape(FASTCI_FAKE_CC, cpp, sizeof(cpp)));
        char miss[2048];
        int n = snprintf(miss, sizeof(miss),
            "{\"cache_dir\":\".cache\",\"hooks\":{\"scanner\":{"
            "\"command\":[\"fastci_missing_hook_exe_xyz\"]}},"
            "\"jobs\":[{\"id\":\"j\",\"dep_hook\":\"scanner\","
            "\"cmd\":[\"%s\",\"-c\",\"src.foo\",\"-o\",\"obj.bin\"],"
            "\"outputs\":[\"obj.bin\"]}]}", cpp);
        EXPECT_TRUE(n > 0 && (size_t)n < sizeof(miss));
        fci_pipeline_t pm;
        fci_err_clear(&err);
        EXPECT_EQ_U64(fci_manifest_parse_mem(miss, (size_t)n, abs_root, &pm, &err), FCI_OK);
        fci_run_summary_t sm;
        EXPECT_EQ_U64(fci_sched_run(&pm, &sopts, &sm, &err), FCI_OK);
        EXPECT_TRUE(sm.success && sm.jobs_passed == 1U && sm.jobs_cached == 0U);
        EXPECT_TRUE(strstr(sm.runs[0].opaque_reason, "dep_hook") != NULL);
        EXPECT_TRUE(strstr(sm.runs[0].opaque_reason, "not found") != NULL ||
                    strstr(sm.runs[0].opaque_reason, "spawn") != NULL);
        fci_run_summary_free(&sm);
        fci_pipeline_destroy(&pm);
    }

    fci_pipeline_destroy(&p);
    (void)fci_remove_tree(root, NULL);
#endif
}
/* Excluded explicit inputs must be skipped before stat/hash so an excluded
 * missing path does not fail the job and its path never enters the key. */
void test_sched_excluded_missing_input(void) {
    char root[FCI_MAX_PATH], src_dir[FCI_MAX_PATH], src_file[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_excl_%llu",
                   (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_path_join(src_dir, sizeof(src_dir), root, "src"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src_file, sizeof(src_file), src_dir, "optional.c"), FCI_OK);
    static const char k_json[] =
        "{"
        "  \"name\": \"excluded-input-test\","
        "  \"cache_dir\": \".cache\","
        "  \"jobs\": [{"
        "    \"id\": \"probe\","
        "    \"shell\": \"whoami\","
        "    \"inputs\": [\"src/optional.c\", \"!src/optional.c\"]"
        "  }]"
        "}";
    fci_pipeline_t p;
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_json, sizeof(k_json) - 1U, root, &p, &err),
                  FCI_OK);
    fci_sched_opts_t sopts;
    memset(&sopts, 0, sizeof(sopts));
    sopts.max_workers = 1U;
    sopts.use_cache   = true;
    sopts.fail_fast   = true;
    fci_run_summary_t s1, s2;
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s1, &err), FCI_OK);
    EXPECT_TRUE(s1.success);
    EXPECT_EQ_U64(s1.jobs_passed, 1U);
    fci_run_summary_free(&s1);
    /* Creating the excluded file afterwards must not change the key. */
    EXPECT_EQ_U64(fci_mkdir_p(src_dir, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src_file, "int x;\n", 7U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s2, &err), FCI_OK);
    EXPECT_TRUE(s2.success);
    EXPECT_EQ_U64(s2.jobs_cached, 1U);
    fci_run_summary_free(&s2);
    fci_pipeline_destroy(&p);
    (void)fci_remove_tree(root, NULL);
}
