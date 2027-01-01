/* FastCi - Test module: remote. */
#include "test_support.h"

/* ---- 14. Remote CAS `file://` backend across isolated ephemeral runners + read-only ---- */
void test_remote_cas_file_backend(void) {
    char root[FCI_MAX_PATH], remote_dir[FCI_MAX_PATH], remote_url[FCI_MAX_PATH + 16U];
    char ws_a[FCI_MAX_PATH], ws_b[FCI_MAX_PATH], in_a[FCI_MAX_PATH], in_b[FCI_MAX_PATH];
    char out_b[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rfile_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(remote_dir, sizeof(remote_dir), root, "shared_remote"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws_a,       sizeof(ws_a),       root, "runner_a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws_b,       sizeof(ws_b),       root, "runner_b"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(in_a,       sizeof(in_a),       ws_a, "in.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(in_b,       sizeof(in_b),       ws_b, "in.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_b,      sizeof(out_b),      ws_b, "out/result.txt"), FCI_OK);
    (void)snprintf(remote_url, sizeof(remote_url), "file://%s", remote_dir);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(in_a, "shared-input-v1", 15U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(in_b, "shared-input-v1", 15U, 0644U, &err), FCI_OK);

#if defined(FCI_OS_WINDOWS)
    static const char k_rf_json[] =
        "{"
        "  \"name\": \"remote-file-test\","
        "  \"cache_dir\": \".local_cas\","
        "  \"jobs\": [{"
        "    \"id\": \"build\","
        "    \"shell\": \"mkdir out 2>nul & copy /y in.txt out\\\\result.txt >nul\","
        "    \"inputs\": [\"in.txt\"],"
        "    \"outputs\": [\"out/result.txt\"]"
        "  }]"
        "}";
#else
    static const char k_rf_json[] =
        "{"
        "  \"name\": \"remote-file-test\","
        "  \"cache_dir\": \".local_cas\","
        "  \"jobs\": [{"
        "    \"id\": \"build\","
        "    \"shell\": \"mkdir -p out && cp in.txt out/result.txt\","
        "    \"inputs\": [\"in.txt\"],"
        "    \"outputs\": [\"out/result.txt\"]"
        "  }]"
        "}";
#endif

    /* Ephemeral Runner A: empty local CAS -> executes and uploads to Remote CAS */
    fci_pipeline_t pa;
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_rf_json, sizeof(k_rf_json) - 1U, ws_a, &pa, &err), FCI_OK);
    fci_sched_opts_t opts_a;
    memset(&opts_a, 0, sizeof(opts_a));
    opts_a.max_workers      = 1U;
    opts_a.use_cache        = true;
    opts_a.fail_fast        = true;
    opts_a.remote_cache_url = remote_url;

    fci_run_summary_t sa;
    EXPECT_EQ_U64(fci_sched_run(&pa, &opts_a, &sa, &err), FCI_OK);
    EXPECT_TRUE(sa.success && sa.jobs_passed == 1U && sa.jobs_cached == 0U);
    EXPECT_EQ_U64(sa.remote_uploads, 1U);
    fci_run_summary_free(&sa);
    fci_pipeline_destroy(&pa);

    /* Ephemeral Runner B (brand-new empty local CAS, read-only remote) -> pulls HIT from Remote CAS! */
    fci_pipeline_t pb;
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_rf_json, sizeof(k_rf_json) - 1U, ws_b, &pb, &err), FCI_OK);
    fci_sched_opts_t opts_b;
    memset(&opts_b, 0, sizeof(opts_b));
    opts_b.max_workers      = 1U;
    opts_b.use_cache        = true;
    opts_b.fail_fast        = true;
    opts_b.remote_cache_url = remote_url;
    opts_b.remote_read_only = true;

    fci_run_summary_t sb;
    EXPECT_EQ_U64(fci_sched_run(&pb, &opts_b, &sb, &err), FCI_OK);
    EXPECT_TRUE(sb.success && sb.jobs_cached == 1U && sb.jobs_passed == 0U);
    EXPECT_EQ_U64(sb.remote_hits, 1U);
    EXPECT_EQ_U64(sb.remote_uploads, 0U);
    EXPECT_TRUE(fci_file_exists(out_b));
    fci_run_summary_free(&sb);

    /* Mutate Runner B input under read-only mode -> must NOT upload to Remote CAS */
    EXPECT_EQ_U64(fci_write_file_atomic(in_b, "pr-untrusted-v2", 15U, 0644U, &err), FCI_OK);
    fci_run_summary_t sb2;
    EXPECT_EQ_U64(fci_sched_run(&pb, &opts_b, &sb2, &err), FCI_OK);
    EXPECT_TRUE(sb2.success && sb2.jobs_passed == 1U && sb2.remote_uploads == 0U);
    fci_run_summary_free(&sb2);
    fci_pipeline_destroy(&pb);

    (void)fci_remove_tree(root, NULL);
}
void test_remote_cas_blob_integrity_and_parallel(void) {
    char root[FCI_MAX_PATH], remote_dir[FCI_MAX_PATH], remote_url[FCI_MAX_PATH + 16U];
    char src_dir[FCI_MAX_PATH], bad_dir[FCI_MAX_PATH], good_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rbi_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(remote_dir, sizeof(remote_dir), root, "remote"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src_dir, sizeof(src_dir), root, "src"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(bad_dir, sizeof(bad_dir), root, "bad"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(good_dir, sizeof(good_dir), root, "good"), FCI_OK);
    (void)snprintf(remote_url, sizeof(remote_url), "file://%s", remote_dir);

    static const char k_good[] = "fastci-blob-payload-0123456789";
    static const char k_evil[] = "evil";
    fci_digest_t key;
    fci_blake3(k_good, sizeof(k_good) - 1U, &key);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas_src, cas_bad, cas_good;
    EXPECT_EQ_U64(fci_cas_open(&cas_src, src_dir, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_open(&cas_bad, bad_dir, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_open(&cas_good, good_dir, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas_src, &key, k_evil, sizeof(k_evil) - 1U, &err),
                  FCI_OK);

    fci_remote_cas_opts_t rw;
    memset(&rw, 0, sizeof(rw));
    rw.url        = remote_url;
    rw.timeout_ms = 5000U;
    fci_remote_cas_t *rc_rw = fci_remote_cas_open(&rw, &err);
    EXPECT_TRUE(rc_rw != NULL);
    fci_remote_cas_push_blob(rc_rw, &cas_src, &key);

    /* Poisoned remote content (self-consistent sidecar, wrong key) must be rejected. */
    fci_remote_cas_opts_t ro;
    memset(&ro, 0, sizeof(ro));
    ro.url        = remote_url;
    ro.timeout_ms = 5000U;
    ro.read_only  = true;
    fci_remote_cas_t *rc_ro = fci_remote_cas_open(&ro, &err);
    EXPECT_TRUE(rc_ro != NULL);
    bool hit = false;
    EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc_ro, &cas_bad, &key, &hit), FCI_OK);
    EXPECT_TRUE(!hit);
    fci_remote_cas_stats_t bad_stats;
    fci_remote_cas_stats(rc_ro, &bad_stats);
    EXPECT_TRUE(bad_stats.errors >= 1U);

    /* Repair the entry and verify a clean fetch installs the right bytes. */
    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas_good, &key, k_good, sizeof(k_good) - 1U, &err),
                  FCI_OK);
    fci_remote_cas_push_blob(rc_rw, &cas_good, &key);
    hit = false;
    EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc_ro, &cas_bad, &key, &hit), FCI_OK);
    EXPECT_TRUE(hit);
    fci_remote_cas_close(rc_ro);
    fci_remote_cas_close(rc_rw);

    /* Parallel pushes/fetches against the same file:// remote entry. */
    /* Phase 1: parallel fetches of the same remote key into separate CAS dirs. */
    enum { MT_BLOB_THREADS = 8 };
    mt_blob_arg_t args[MT_BLOB_THREADS];
    fci_thread_t *threads[MT_BLOB_THREADS];
    memset(args, 0, sizeof(args));
    memset(threads, 0, sizeof(threads));
    for (unsigned i = 0U; i < MT_BLOB_THREADS; ++i) {
        char rel[64];
        (void)snprintf(rel, sizeof(rel), "f%u", i);
        EXPECT_EQ_U64(fci_path_join(args[i].cas_dir, sizeof(args[i].cas_dir), root, rel),
                      FCI_OK);
        args[i].url      = remote_url;
        args[i].key      = &key;
        args[i].data     = k_good;
        args[i].data_len = sizeof(k_good) - 1U;
        args[i].push     = false;
        threads[i]       = fci_thread_create(mt_blob_worker, &args[i]);
        EXPECT_TRUE(threads[i] != NULL);
    }
    for (unsigned i = 0U; i < MT_BLOB_THREADS; ++i) {
        fci_thread_join(threads[i]);
        EXPECT_TRUE(args[i].ok);
    }

    /* Phase 2: parallel pushes of the same key (unique staging names, atomic commit). */
    memset(args, 0, sizeof(args));
    memset(threads, 0, sizeof(threads));
    for (unsigned i = 0U; i < MT_BLOB_THREADS / 2U; ++i) {
        char rel[64];
        (void)snprintf(rel, sizeof(rel), "p%u", i);
        EXPECT_EQ_U64(fci_path_join(args[i].cas_dir, sizeof(args[i].cas_dir), root, rel),
                      FCI_OK);
        args[i].url      = remote_url;
        args[i].key      = &key;
        args[i].data     = k_good;
        args[i].data_len = sizeof(k_good) - 1U;
        args[i].push     = true;
        threads[i]       = fci_thread_create(mt_blob_worker, &args[i]);
        EXPECT_TRUE(threads[i] != NULL);
    }
    for (unsigned i = 0U; i < MT_BLOB_THREADS / 2U; ++i) {
        fci_thread_join(threads[i]);
        EXPECT_TRUE(args[i].ok);
    }

    /* Final read-back from a fresh local CAS. */
    char final_dir[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(final_dir, sizeof(final_dir), root, "final"), FCI_OK);
    fci_cas_t cas_final;
    EXPECT_EQ_U64(fci_cas_open(&cas_final, final_dir, 1U, &err), FCI_OK);
    fci_remote_cas_opts_t ro2;
    memset(&ro2, 0, sizeof(ro2));
    ro2.url       = remote_url;
    ro2.read_only = true;
    fci_remote_cas_t *rc_final = fci_remote_cas_open(&ro2, &err);
    EXPECT_TRUE(rc_final != NULL);
    hit = false;
    EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc_final, &cas_final, &key, &hit), FCI_OK);
    EXPECT_TRUE(hit);
    uint8_t *buf = NULL;
    size_t   len = 0U;
    bool     got = false;
    EXPECT_EQ_U64(fci_cas_read_blob(&cas_final, &key, 4U * 1024U * 1024U, &buf, &len, &got,
                                    &err), FCI_OK);
    EXPECT_TRUE(got && len == sizeof(k_good) - 1U &&
                memcmp(buf, k_good, sizeof(k_good) - 1U) == 0);
    free(buf);
    fci_remote_cas_close(rc_final);

    (void)fci_remove_tree(root, NULL);
}
void test_remote_cas_http_server_and_integrity(void) {
    char root[FCI_MAX_PATH], srv_dir[FCI_MAX_PATH];
    char cas_a_dir[FCI_MAX_PATH], cas_b_dir[FCI_MAX_PATH], cas_c_dir[FCI_MAX_PATH];
    char ws_a[FCI_MAX_PATH], ws_b[FCI_MAX_PATH], art_a[FCI_MAX_PATH], art_b[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rhttp_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(srv_dir,   sizeof(srv_dir),   root, "srv"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_a_dir, sizeof(cas_a_dir), root, "cas_a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_b_dir, sizeof(cas_b_dir), root, "cas_b"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_c_dir, sizeof(cas_c_dir), root, "cas_c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws_a,      sizeof(ws_a),      root, "ws_a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws_b,      sizeof(ws_b),      root, "ws_b"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(art_a,     sizeof(art_a),     ws_a, "out/app.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(art_b,     sizeof(art_b),     ws_b, "out/app.bin"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *payload = "HTTP-REMOTE-CAS-VERIFIED-ARTIFACT-PAYLOAD-0123456789";
    EXPECT_EQ_U64(fci_write_file_atomic(art_a, payload, strlen(payload), 0644U, &err), FCI_OK);

    fci_cas_t cas_a, cas_b, cas_c;
    EXPECT_EQ_U64(fci_cas_open(&cas_a, cas_a_dir, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_open(&cas_b, cas_b_dir, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_open(&cas_c, cas_c_dir, 1U, &err), FCI_OK);

    fci_digest_t key;
    fci_blake3("http-remote-cas-key-1", 21U, &key);
    const char *outs[1] = {"out/app.bin"};
    uint64_t arch_bytes = 0;
    EXPECT_EQ_U64(fci_cas_put(&cas_a, &key, "http-job", ws_a, outs, 1U, 0, 50000ULL,
                              "built-ok", 8U, "", 0U, &arch_bytes, &err), FCI_OK);
    EXPECT_TRUE(arch_bytes > 0);

    /* Launch built-in HTTP/1.1 server on ephemeral loopback port (exactly 8 test requests) */
    uint16_t     bound_port = 0;
    volatile int ready      = 0;
    test_srv_arg_t srv_arg;
    memset(&srv_arg, 0, sizeof(srv_arg));
    srv_arg.opts.storage_dir    = srv_dir;
    srv_arg.opts.bind_host      = "127.0.0.1";
    srv_arg.opts.port           = 0U;
    srv_arg.opts.bearer_token   = "fci-test-bearer-secret";
    srv_arg.opts.read_only      = false;
    srv_arg.opts.max_requests   = 8U;
    srv_arg.opts.bound_port_out = &bound_port;
    srv_arg.opts.ready_flag     = &ready;
    srv_arg.opts.quiet          = true;

#if defined(FCI_OS_WINDOWS)
    uintptr_t th = _beginthreadex(NULL, 0U, test_http_srv_thread, &srv_arg, 0U, NULL);
    EXPECT_TRUE(th != 0U);
#else
    pthread_t th;
    EXPECT_EQ_U64((uint64_t)pthread_create(&th, NULL, test_http_srv_thread, &srv_arg), 0U);
#endif

    for (uint32_t w = 0; w < 400U && !ready; ++w) {
        test_sleep_ms(5U);
    }
    EXPECT_TRUE(ready != 0 && bound_port != 0U);

    char url[128];
    (void)snprintf(url, sizeof(url), "http://127.0.0.1:%u", (unsigned)bound_port);

    /* Request 1: Wrong Bearer token -> rejected with 401 */
    fci_remote_cas_opts_t bad_opts;
    memset(&bad_opts, 0, sizeof(bad_opts));
    bad_opts.url          = url;
    bad_opts.bearer_token = "wrong-token";
    bad_opts.timeout_ms   = 5000U;
    fci_remote_cas_t *rc_bad = fci_remote_cas_open(&bad_opts, &err);
    EXPECT_TRUE(rc_bad != NULL);
    bool hit = true;
    EXPECT_EQ_U64(fci_remote_cas_fetch_action(rc_bad, &cas_b, &key, &hit), FCI_OK);
    EXPECT_TRUE(!hit);
    fci_remote_cas_stats_t bad_st;
    fci_remote_cas_stats(rc_bad, &bad_st);
    EXPECT_TRUE(bad_st.errors >= 1U);
    fci_remote_cas_close(rc_bad);

    /* Valid Bearer token client */
    fci_remote_cas_opts_t ok_opts;
    memset(&ok_opts, 0, sizeof(ok_opts));
    ok_opts.url          = url;
    ok_opts.bearer_token = "fci-test-bearer-secret";
    ok_opts.timeout_ms   = 5000U;
    fci_remote_cas_t *rc = fci_remote_cas_open(&ok_opts, &err);
    EXPECT_TRUE(rc != NULL);

    /* Request 2: Cold miss (404) */
    hit = true;
    EXPECT_EQ_U64(fci_remote_cas_fetch_action(rc, &cas_b, &key, &hit), FCI_OK);
    EXPECT_TRUE(!hit);

    /* Requests 3 & 4: Push .slz + action meta JSON from cas_a to HTTP server */
    fci_remote_cas_push_action(rc, &cas_a, &key);

    /* Requests 5 & 6: Fetch into fresh local cas_b -> HIT + restore exact artifact! */
    hit = false;
    EXPECT_EQ_U64(fci_remote_cas_fetch_action(rc, &cas_b, &key, &hit), FCI_OK);
    EXPECT_TRUE(hit);

    fci_cas_restore_t rest;
    EXPECT_EQ_U64(fci_cas_get(&cas_b, &key, ws_b, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit && rest.unpacked_files == 1U);
    fci_cas_restore_free(&rest);

    uint8_t *got_b = NULL;
    size_t   got_len = 0;
    EXPECT_EQ_U64(fci_read_file(art_b, 4096U, &got_b, &got_len, &err), FCI_OK);
    EXPECT_EQ_U64(got_len, strlen(payload));
    EXPECT_TRUE(memcmp(got_b, payload, got_len) == 0);
    free(got_b);

    /* Corrupt the .slz archive directly on the HTTP server disk! */
    char hex[65];
    char srv_slz[FCI_MAX_PATH + 96U];
    fci_digest_to_hex(&key, hex);
    (void)snprintf(srv_slz, sizeof(srv_slz), "%s/cas/%.2s/%s.slz", srv_dir, hex, hex);
    EXPECT_TRUE(fci_file_exists(srv_slz));
    EXPECT_EQ_U64(fci_write_file_atomic(srv_slz, "POISONED-REMOTE-ARCHIVE", 23U, 0644U, &err), FCI_OK);

    /* Requests 7 & 8: Fresh cas_c downloads poisoned archive -> local BLAKE3 MUST reject it! */
    hit = true;
    EXPECT_EQ_U64(fci_remote_cas_fetch_action(rc, &cas_c, &key, &hit), FCI_OK);
    EXPECT_TRUE(!hit);

    fci_remote_cas_stats_t rc_st;
    fci_remote_cas_stats(rc, &rc_st);
    EXPECT_EQ_U64(rc_st.uploads, 1U);
    EXPECT_EQ_U64(rc_st.hits, 1U);
    EXPECT_EQ_U64(rc_st.verified_downloads, 1U);
    EXPECT_TRUE(rc_st.errors >= 1U);
    fci_remote_cas_close(rc);

#if defined(FCI_OS_WINDOWS)
    (void)WaitForSingleObject((HANDLE)th, 5000U);
    CloseHandle((HANDLE)th);
#else
    (void)pthread_join(th, NULL);
#endif
    EXPECT_EQ_U64(srv_arg.status, FCI_OK);
    (void)fci_remove_tree(root, NULL);
}
void test_remote_cas_mt_keepalive_and_ping(void) {
    char root[FCI_MAX_PATH], srv_dir[FCI_MAX_PATH];
    char cas_s1[FCI_MAX_PATH], cas_s2[FCI_MAX_PATH], cas_d1[FCI_MAX_PATH], cas_d2[FCI_MAX_PATH];
    char ws1[FCI_MAX_PATH], ws2[FCI_MAX_PATH], f1[FCI_MAX_PATH], f2[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rmt_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(srv_dir, sizeof(srv_dir), root, "srv"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_s1,  sizeof(cas_s1),  root, "cs1"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_s2,  sizeof(cas_s2),  root, "cs2"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_d1,  sizeof(cas_d1),  root, "cd1"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_d2,  sizeof(cas_d2),  root, "cd2"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws1,     sizeof(ws1),     root, "ws1"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws2,     sizeof(ws2),     root, "ws2"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f1,      sizeof(f1),      ws1,  "a.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f2,      sizeof(f2),      ws2,  "b.bin"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(f1, "MT-PAYLOAD-ALPHA", 16U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(f2, "MT-PAYLOAD-BETA!", 16U, 0644U, &err), FCI_OK);

    fci_cas_t cs1, cs2, cd1, cd2;
    EXPECT_EQ_U64(fci_cas_open(&cs1, cas_s1, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_open(&cs2, cas_s2, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_open(&cd1, cas_d1, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_open(&cd2, cas_d2, 1U, &err), FCI_OK);

    fci_digest_t k1, k2;
    fci_blake3("mt-key-alpha", 12U, &k1);
    fci_blake3("mt-key-beta",  11U, &k2);
    const char *o1[1] = {"a.bin"};
    const char *o2[1] = {"b.bin"};
    EXPECT_EQ_U64(fci_cas_put(&cs1, &k1, "j1", ws1, o1, 1U, 0, 100ULL, "", 0U, "", 0U, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cs2, &k2, "j2", ws2, o2, 1U, 0, 100ULL, "", 0U, "", 0U, NULL, &err), FCI_OK);

    uint16_t       bound_port = 0;
    volatile int   ready      = 0;
    test_srv_arg_t srv_arg;
    memset(&srv_arg, 0, sizeof(srv_arg));
    srv_arg.opts.storage_dir    = srv_dir;
    srv_arg.opts.bind_host      = "127.0.0.1";
    srv_arg.opts.port           = 0U;
    srv_arg.opts.bearer_token   = "p4-mt-secret";
    srv_arg.opts.workers        = 4U;
    srv_arg.opts.max_mb         = 16U;
    /* 1 /healthz ping + 2 clients * (2 PUTs + 4 GETs) = 13 requests */
    srv_arg.opts.max_requests   = 13U;
    srv_arg.opts.bound_port_out = &bound_port;
    srv_arg.opts.ready_flag     = &ready;
    srv_arg.opts.quiet          = true;

#if defined(FCI_OS_WINDOWS)
    uintptr_t sth = _beginthreadex(NULL, 0U, test_http_srv_thread, &srv_arg, 0U, NULL);
    EXPECT_TRUE(sth != 0U);
#else
    pthread_t sth;
    EXPECT_EQ_U64((uint64_t)pthread_create(&sth, NULL, test_http_srv_thread, &srv_arg), 0U);
#endif

    for (uint32_t w = 0; w < 400U && !ready; ++w) {
        test_sleep_ms(5U);
    }
    EXPECT_TRUE(ready != 0 && bound_port != 0U);

    char url[128];
    (void)snprintf(url, sizeof(url), "http://127.0.0.1:%u", (unsigned)bound_port);

    fci_remote_cas_opts_t ping_opts;
    memset(&ping_opts, 0, sizeof(ping_opts));
    ping_opts.url        = url;
    ping_opts.timeout_ms = 3000U;
    ping_opts.read_only  = true;
    fci_remote_cas_t *rc_ping = fci_remote_cas_open(&ping_opts, &err);
    EXPECT_TRUE(rc_ping != NULL);
    uint64_t rtt_ns = 0;
    char     detail[128];
    detail[0] = '\0';
    EXPECT_EQ_U64(fci_remote_cas_ping(rc_ping, &rtt_ns, detail, sizeof(detail)), FCI_OK);
    fci_remote_cas_close(rc_ping);

    mt_client_arg_t c1 = {url, "p4-mt-secret", &cs1, &cd1, k1, false};
    mt_client_arg_t c2 = {url, "p4-mt-secret", &cs2, &cd2, k2, false};
    fci_thread_t *t1 = fci_thread_create(mt_remote_client_fn, &c1);
    fci_thread_t *t2 = fci_thread_create(mt_remote_client_fn, &c2);
    EXPECT_TRUE(t1 != NULL && t2 != NULL);
    fci_thread_join(t1);
    fci_thread_join(t2);
    EXPECT_TRUE(c1.ok);
    EXPECT_TRUE(c2.ok);

#if defined(FCI_OS_WINDOWS)
    (void)WaitForSingleObject((HANDLE)sth, 5000U);
    CloseHandle((HANDLE)sth);
#else
    (void)pthread_join(sth, NULL);
#endif
    EXPECT_EQ_U64(srv_arg.status, FCI_OK);
    (void)fci_remove_tree(root, NULL);
}
/* The remote prune walks the whole storage dir and evicts by mtime. It must
 * never delete an in-flight staging file (*.part / *.tmp.*): a concurrent PUT
 * would lose its temp and fail its rename. Simulate an old staging file and
 * force pruning with two large PUTs under a small cap. */
void test_remote_cas_prune_preserves_staging(void) {
    char root[FCI_MAX_PATH], srv_dir[FCI_MAX_PATH], stale[FCI_MAX_PATH];
    char cas_a_dir[FCI_MAX_PATH], cas_b_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rpr_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(srv_dir, sizeof(srv_dir), root, "srv"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(stale, sizeof(stale), srv_dir, "inflight.part"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_a_dir, sizeof(cas_a_dir), root, "ca"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_b_dir, sizeof(cas_b_dir), root, "cb"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(srv_dir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(stale, "PART", 4U, 0644U, &err), FCI_OK);
    int64_t old_mtime_ms = fci_wall_time_ms() - 48LL * 60LL * 60LL * 1000LL;
    EXPECT_TRUE(test_overwrite_preserve_mtime(stale, 0U, (uint8_t)'P',
                                              old_mtime_ms * 1000000LL));

    const size_t blob_size = 700U * 1024U;
    uint8_t *buf = (uint8_t *)malloc(blob_size);
    EXPECT_TRUE(buf != NULL);
    if (buf == NULL) {
        (void)fci_remove_tree(root, NULL);
        return;
    }
    fci_cas_t cas_a, cas_b;
    EXPECT_EQ_U64(fci_cas_open(&cas_a, cas_a_dir, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_open(&cas_b, cas_b_dir, 1U, &err), FCI_OK);

    for (size_t i = 0U; i < blob_size; ++i) buf[i] = (uint8_t)(i & 0xFFU);
    fci_digest_t k1;
    fci_blake3(buf, blob_size, &k1);
    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas_a, &k1, buf, blob_size, &err), FCI_OK);
    for (size_t i = 0U; i < blob_size; ++i) buf[i] = (uint8_t)((i * 7U + 3U) & 0xFFU);
    fci_digest_t k2;
    fci_blake3(buf, blob_size, &k2);
    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas_b, &k2, buf, blob_size, &err), FCI_OK);
    free(buf);

    uint16_t       bound_port = 0;
    volatile int   ready      = 0;
    test_srv_arg_t srv_arg;
    memset(&srv_arg, 0, sizeof(srv_arg));
    srv_arg.opts.storage_dir    = srv_dir;
    srv_arg.opts.bind_host      = "127.0.0.1";
    srv_arg.opts.port           = 0U;
    srv_arg.opts.workers        = 2U;
    srv_arg.opts.max_mb         = 1U;
    srv_arg.opts.max_requests   = 2U; /* the two PUTs */
    srv_arg.opts.bound_port_out = &bound_port;
    srv_arg.opts.ready_flag     = &ready;
    srv_arg.opts.quiet          = true;

#if defined(FCI_OS_WINDOWS)
    uintptr_t sth = _beginthreadex(NULL, 0U, test_http_srv_thread, &srv_arg, 0U, NULL);
    EXPECT_TRUE(sth != 0U);
#else
    pthread_t sth;
    EXPECT_EQ_U64((uint64_t)pthread_create(&sth, NULL, test_http_srv_thread, &srv_arg), 0U);
#endif
    for (uint32_t w = 0; w < 400U && !ready; ++w) {
        test_sleep_ms(5U);
    }
    EXPECT_TRUE(ready != 0 && bound_port != 0U);

    char url[128];
    (void)snprintf(url, sizeof(url), "http://127.0.0.1:%u", (unsigned)bound_port);
    fci_remote_cas_opts_t ropts;
    memset(&ropts, 0, sizeof(ropts));
    ropts.url        = url;
    ropts.timeout_ms = 5000U;
    fci_remote_cas_t *rc = fci_remote_cas_open(&ropts, &err);
    EXPECT_TRUE(rc != NULL);
    if (rc != NULL) {
        fci_remote_cas_push_blob(rc, &cas_a, &k1);
        fci_remote_cas_push_blob(rc, &cas_b, &k2);
        fci_remote_cas_close(rc);
    }

#if defined(FCI_OS_WINDOWS)
    (void)WaitForSingleObject((HANDLE)sth, 5000U);
    CloseHandle((HANDLE)sth);
#else
    (void)pthread_join(sth, NULL);
#endif
    EXPECT_EQ_U64(srv_arg.status, FCI_OK);
    EXPECT_TRUE(fci_file_exists(stale));

    (void)fci_remove_tree(root, NULL);
}
void test_remote_cas_concurrent_put_prune_stress(void) {
    char root[FCI_MAX_PATH], srv_dir[FCI_MAX_PATH], stale[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rps_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(srv_dir, sizeof(srv_dir), root, "srv"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(stale, sizeof(stale), srv_dir, "inflight.part"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(srv_dir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(stale, "PART", 4U, 0644U, &err), FCI_OK);
    int64_t old_mtime_ms = fci_wall_time_ms() - 48LL * 60LL * 60LL * 1000LL;
    EXPECT_TRUE(test_overwrite_preserve_mtime(stale, 0U, (uint8_t)'P',
                                              old_mtime_ms * 1000000LL));

    enum { CLIENTS = 3, ITERS = 4 };
    fci_cas_t src_cas[CLIENTS], dst_cas[CLIENTS];
    for (unsigned i = 0U; i < CLIENTS; ++i) {
        char sd[FCI_MAX_PATH], dd[FCI_MAX_PATH], nm[32];
        (void)snprintf(nm, sizeof(nm), "src%u", i);
        EXPECT_EQ_U64(fci_path_join(sd, sizeof(sd), root, nm), FCI_OK);
        (void)snprintf(nm, sizeof(nm), "dst%u", i);
        EXPECT_EQ_U64(fci_path_join(dd, sizeof(dd), root, nm), FCI_OK);
        EXPECT_EQ_U64(fci_cas_open(&src_cas[i], sd, 1U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_cas_open(&dst_cas[i], dd, 1U, &err), FCI_OK);
    }

    uint16_t     bound_port = 0;
    volatile int ready      = 0;
    static test_srv_arg_t srv_arg;
    memset(&srv_arg, 0, sizeof(srv_arg));
    srv_arg.opts.storage_dir    = srv_dir;
    srv_arg.opts.bind_host      = "127.0.0.1";
    srv_arg.opts.port           = 0U;
    srv_arg.opts.workers        = 4U;
    srv_arg.opts.max_mb         = 1U;
    srv_arg.opts.max_requests   = 40U;
    srv_arg.opts.bound_port_out = &bound_port;
    srv_arg.opts.ready_flag     = &ready;
    srv_arg.opts.quiet          = true;

#if defined(FCI_OS_WINDOWS)
    uintptr_t sth = _beginthreadex(NULL, 0U, test_http_srv_thread, &srv_arg, 0U, NULL);
    EXPECT_TRUE(sth != 0U);
#else
    pthread_t sth;
    EXPECT_EQ_U64((uint64_t)pthread_create(&sth, NULL, test_http_srv_thread, &srv_arg), 0U);
#endif
    for (uint32_t w = 0U; w < 400U && !ready; ++w) {
        test_sleep_ms(5U);
    }
    EXPECT_TRUE(ready != 0 && bound_port != 0U);

    char url[128];
    (void)snprintf(url, sizeof(url), "http://127.0.0.1:%u", (unsigned)bound_port);
    static prune_storm_client_t clients[CLIENTS];
    fci_thread_t *threads[CLIENTS];
    memset(clients, 0, sizeof(clients));
    memset(threads, 0, sizeof(threads));
    for (unsigned i = 0U; i < CLIENTS; ++i) {
        clients[i].url        = url;
        clients[i].id         = i;
        clients[i].iterations = ITERS;
        clients[i].src        = &src_cas[i];
        clients[i].dst        = &dst_cas[i];
        threads[i] = fci_thread_create(prune_storm_client_fn, &clients[i]);
        EXPECT_TRUE(threads[i] != NULL);
    }
    for (unsigned i = 0U; i < CLIENTS; ++i) {
        fci_thread_join(threads[i]);
        EXPECT_TRUE(clients[i].ok);
    }

    /* Drain the request budget so the server stops even if a client failed. */
    fci_remote_cas_opts_t popts;
    memset(&popts, 0, sizeof(popts));
    popts.url        = url;
    popts.timeout_ms = 3000U;
    popts.read_only  = true;
    fci_remote_cas_t *rc_ping = fci_remote_cas_open(&popts, &err);
    if (rc_ping != NULL) {
        for (unsigned i = 0U; i < 24U; ++i) {
            uint64_t rtt = 0U;
            char     detail[64];
            if (fci_remote_cas_ping(rc_ping, &rtt, detail, sizeof(detail)) != FCI_OK) {
                break;
            }
        }
        fci_remote_cas_close(rc_ping);
    }

#if defined(FCI_OS_WINDOWS)
    (void)WaitForSingleObject((HANDLE)sth, 10000U);
    CloseHandle((HANDLE)sth);
#else
    (void)pthread_join(sth, NULL);
#endif
    EXPECT_EQ_U64(srv_arg.status, FCI_OK);
    EXPECT_TRUE(fci_file_exists(stale));

    (void)fci_remove_tree(root, NULL);
}
#if (defined(FCI_OS_WINDOWS))
void test_remote_cas_long_storage_path(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], base[FCI_MAX_PATH];
    char srv_dir[FCI_MAX_PATH], cs_dir[FCI_MAX_PATH], cd_dir[FCI_MAX_PATH];
    char body_path[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_rlp_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(base, sizeof(base), root, "long"), FCI_OK);
    size_t off = strlen(base);
    for (unsigned k = 0U; k < 3U; ++k) {
        char part[81];
        memset(part, (int)('q' + k), 80U);
        part[80] = '\0';
        int n = snprintf(base + off, sizeof(base) - off, "/%s", part);
        EXPECT_TRUE(n > 0 && off + (size_t)n < sizeof(base));
        off += (size_t)n;
    }
    EXPECT_TRUE(off > 260U);
    EXPECT_EQ_U64(fci_mkdir_p(base, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(srv_dir, sizeof(srv_dir), base, "srv"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cs_dir, sizeof(cs_dir), base, "cs"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cd_dir, sizeof(cd_dir), base, "cd"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(body_path, sizeof(body_path), root, "body.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(srv_dir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *body = "remote-long-path-payload-0123456789";
    EXPECT_EQ_U64(fci_write_file_atomic(body_path, body, strlen(body), 0644U, &err), FCI_OK);
    fci_digest_t key;
    fci_blake3(body, strlen(body), &key);

    fci_cas_t cas_src, cas_dst;
    EXPECT_EQ_U64(fci_cas_open(&cas_src, cs_dir, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_open(&cas_dst, cd_dir, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas_src, &key, body, strlen(body), &err), FCI_OK);

    uint16_t       bound_port = 0;
    volatile int   ready      = 0;
    test_srv_arg_t srv_arg;
    memset(&srv_arg, 0, sizeof(srv_arg));
    srv_arg.opts.storage_dir    = srv_dir;
    srv_arg.opts.bind_host      = "127.0.0.1";
    srv_arg.opts.port           = 0U;
    srv_arg.opts.workers        = 2U;
    srv_arg.opts.max_mb         = 0U;
    srv_arg.opts.max_requests   = 2U; /* PUT + GET */
    srv_arg.opts.bound_port_out = &bound_port;
    srv_arg.opts.ready_flag     = &ready;
    srv_arg.opts.quiet          = true;

    uintptr_t sth = _beginthreadex(NULL, 0U, test_http_srv_thread, &srv_arg, 0U, NULL);
    EXPECT_TRUE(sth != 0U);
    for (uint32_t w = 0U; w < 400U && !ready; ++w) {
        test_sleep_ms(5U);
    }
    EXPECT_TRUE(ready != 0 && bound_port != 0U);

    char url[128];
    (void)snprintf(url, sizeof(url), "http://127.0.0.1:%u", (unsigned)bound_port);
    fci_remote_cas_opts_t ropts;
    memset(&ropts, 0, sizeof(ropts));
    ropts.url        = url;
    ropts.timeout_ms = 5000U;
    fci_remote_cas_t *rc = fci_remote_cas_open(&ropts, &err);
    EXPECT_TRUE(rc != NULL);
    if (rc != NULL) {
        fci_remote_cas_push_blob(rc, &cas_src, &key);
        bool hit = false;
        EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc, &cas_dst, &key, &hit), FCI_OK);
        EXPECT_TRUE(hit);
        uint8_t *got = NULL;
        size_t   glen = 0U;
        bool     got_hit = false;
        EXPECT_EQ_U64(fci_cas_read_blob(&cas_dst, &key, 4096U, &got, &glen, &got_hit, &err),
                      FCI_OK);
        EXPECT_TRUE(got_hit && got != NULL && glen == strlen(body) &&
                    memcmp(got, body, glen) == 0);
        free(got);
        fci_remote_cas_close(rc);
    }

    (void)WaitForSingleObject((HANDLE)sth, 10000U);
    CloseHandle((HANDLE)sth);
    EXPECT_EQ_U64(srv_arg.status, FCI_OK);

    (void)fci_remove_tree(root, NULL);
}
#endif

void test_remote_cas_http_framing_storm(void) {
    char root[FCI_MAX_PATH], srv_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_fst_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(srv_dir, sizeof(srv_dir), root, "srv"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(srv_dir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    uint16_t       bound_port = 0;
    volatile int   ready      = 0;
    static test_srv_arg_t srv_arg;
    memset(&srv_arg, 0, sizeof(srv_arg));
    srv_arg.opts.storage_dir    = srv_dir;
    srv_arg.opts.bind_host      = "127.0.0.1";
    srv_arg.opts.port           = 0U;
    srv_arg.opts.workers        = 4U;
    srv_arg.opts.max_mb         = 0U;
    srv_arg.opts.max_requests   = 64U;
    srv_arg.opts.bound_port_out = &bound_port;
    srv_arg.opts.ready_flag     = &ready;
    srv_arg.opts.quiet          = true;

#if defined(FCI_OS_WINDOWS)
    uintptr_t sth = _beginthreadex(NULL, 0U, test_http_srv_thread, &srv_arg, 0U, NULL);
    EXPECT_TRUE(sth != 0U);
#else
    pthread_t sth;
    EXPECT_EQ_U64((uint64_t)pthread_create(&sth, NULL, test_http_srv_thread, &srv_arg), 0U);
#endif
    for (uint32_t w = 0U; w < 400U && !ready; ++w) {
        test_sleep_ms(5U);
    }
    EXPECT_TRUE(ready != 0 && bound_port != 0U);

    enum { STORM = 6 };
    static framing_storm_arg_t args[STORM];
    fci_thread_t *threads[STORM];
    memset(args, 0, sizeof(args));
    memset(threads, 0, sizeof(threads));
    for (unsigned i = 0U; i < STORM; ++i) {
        args[i].port = bound_port;
        args[i].id   = i;
        threads[i]   = fci_thread_create(framing_storm_thread, &args[i]);
        EXPECT_TRUE(threads[i] != NULL);
    }
    for (unsigned i = 0U; i < STORM; ++i) {
        fci_thread_join(threads[i]);
        EXPECT_TRUE(args[i].ok);
    }

    /* The server must still accept a normal PUT/GET after the storm. */
    char url[128];
    (void)snprintf(url, sizeof(url), "http://127.0.0.1:%u", (unsigned)bound_port);
    char cs[FCI_MAX_PATH], cd[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(cs, sizeof(cs), root, "cs"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cd, sizeof(cd), root, "cd"), FCI_OK);
    fci_cas_t cas_src, cas_dst;
    EXPECT_EQ_U64(fci_cas_open(&cas_src, cs, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_open(&cas_dst, cd, 1U, &err), FCI_OK);
    const char *body = "framing-storm-valid-payload";
    fci_digest_t key;
    fci_blake3(body, strlen(body), &key);
    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas_src, &key, body, strlen(body), &err), FCI_OK);

    fci_remote_cas_opts_t ropts;
    memset(&ropts, 0, sizeof(ropts));
    ropts.url        = url;
    ropts.timeout_ms = 5000U;
    fci_remote_cas_t *rc = fci_remote_cas_open(&ropts, &err);
    EXPECT_TRUE(rc != NULL);
    if (rc != NULL) {
        fci_remote_cas_push_blob(rc, &cas_src, &key);
        bool hit = false;
        EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc, &cas_dst, &key, &hit), FCI_OK);
        EXPECT_TRUE(hit);
        uint8_t *got = NULL;
        size_t   glen = 0U;
        bool     got_hit = false;
        EXPECT_EQ_U64(fci_cas_read_blob(&cas_dst, &key, 4096U, &got, &glen, &got_hit, &err),
                      FCI_OK);
        EXPECT_TRUE(got_hit && got != NULL && glen == strlen(body) &&
                    memcmp(got, body, glen) == 0);
        free(got);
        fci_remote_cas_close(rc);
    }

    /* Drain the request budget so the server stops even if a malformed request
     * was never counted. */
    fci_remote_cas_opts_t popts;
    memset(&popts, 0, sizeof(popts));
    popts.url        = url;
    popts.timeout_ms = 3000U;
    popts.read_only  = true;
    fci_remote_cas_t *rc_ping = fci_remote_cas_open(&popts, &err);
    if (rc_ping != NULL) {
        for (unsigned i = 0U; i < 48U; ++i) {
            uint64_t rtt = 0U;
            char     detail[64];
            if (fci_remote_cas_ping(rc_ping, &rtt, detail, sizeof(detail)) != FCI_OK) {
                break;
            }
        }
        fci_remote_cas_close(rc_ping);
    }

#if defined(FCI_OS_WINDOWS)
    (void)WaitForSingleObject((HANDLE)sth, 10000U);
    CloseHandle((HANDLE)sth);
#else
    (void)pthread_join(sth, NULL);
#endif
    EXPECT_EQ_U64(srv_arg.status, FCI_OK);

    (void)fci_remove_tree(root, NULL);
}
void test_remote_cas_action_prune_stress(void) {
    char root[FCI_MAX_PATH], srv_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rap_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(srv_dir, sizeof(srv_dir), root, "srv"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(srv_dir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    uint16_t       bound_port = 0;
    volatile int   ready      = 0;
    static test_srv_arg_t srv_arg;
    memset(&srv_arg, 0, sizeof(srv_arg));
    srv_arg.opts.storage_dir    = srv_dir;
    srv_arg.opts.bind_host      = "127.0.0.1";
    srv_arg.opts.port           = 0U;
    srv_arg.opts.workers        = 4U;
    srv_arg.opts.max_mb         = 1U;
    srv_arg.opts.max_requests   = 128U;
    srv_arg.opts.bound_port_out = &bound_port;
    srv_arg.opts.ready_flag     = &ready;
    srv_arg.opts.quiet          = true;

#if defined(FCI_OS_WINDOWS)
    uintptr_t sth = _beginthreadex(NULL, 0U, test_http_srv_thread, &srv_arg, 0U, NULL);
    EXPECT_TRUE(sth != 0U);
#else
    pthread_t sth;
    EXPECT_EQ_U64((uint64_t)pthread_create(&sth, NULL, test_http_srv_thread, &srv_arg), 0U);
#endif
    for (uint32_t w = 0U; w < 400U && !ready; ++w) {
        test_sleep_ms(5U);
    }
    EXPECT_TRUE(ready != 0 && bound_port != 0U);

    char url[128];
    (void)snprintf(url, sizeof(url), "http://127.0.0.1:%u", (unsigned)bound_port);
    enum { CLIENTS = 3 };
    static action_storm_arg_t args[CLIENTS];
    fci_thread_t *threads[CLIENTS];
    memset(args, 0, sizeof(args));
    memset(threads, 0, sizeof(threads));
    for (unsigned i = 0U; i < CLIENTS; ++i) {
        args[i].url  = url;
        args[i].root = root;
        args[i].id   = i;
        threads[i]   = fci_thread_create(action_storm_thread, &args[i]);
        EXPECT_TRUE(threads[i] != NULL);
    }
    for (unsigned i = 0U; i < CLIENTS; ++i) {
        fci_thread_join(threads[i]);
        EXPECT_TRUE(args[i].ok);
    }

    unsigned hits = 0U, misses = 0U, errors = 0U;
    for (unsigned i = 0U; i < CLIENTS; ++i) {
        char rpath[FCI_MAX_PATH], rname[64];
        (void)snprintf(rname, sizeof(rname), "result_%u.txt", i);
        EXPECT_EQ_U64(fci_path_join(rpath, sizeof(rpath), root, rname), FCI_OK);
        uint8_t *data = NULL;
        size_t   len  = 0U;
        unsigned h = 0U, m = 0U, e = 0U;
        if (fci_read_file(rpath, 256U, &data, &len, &err) == FCI_OK && data != NULL) {
            char text[129];
            size_t copy = (len < 128U) ? len : 128U;
            memcpy(text, data, copy);
            text[copy] = '\0';
            (void)sscanf(text, "%u %u %u", &h, &m, &e);
        }
        free(data);
        hits += h;
        misses += m;
        errors += e;
    }
    EXPECT_EQ_U64(errors, 0U);
    EXPECT_EQ_U64(hits + misses, 9U);
    EXPECT_TRUE(hits > 0U);

    fci_remote_cas_opts_t popts;
    memset(&popts, 0, sizeof(popts));
    popts.url        = url;
    popts.timeout_ms = 3000U;
    popts.read_only  = true;
    fci_remote_cas_t *rc_ping = fci_remote_cas_open(&popts, &err);
    if (rc_ping != NULL) {
        for (unsigned i = 0U; i < 120U; ++i) {
            uint64_t rtt = 0U;
            char     detail[64];
            if (fci_remote_cas_ping(rc_ping, &rtt, detail, sizeof(detail)) != FCI_OK) {
                break;
            }
        }
        fci_remote_cas_close(rc_ping);
    }

#if defined(FCI_OS_WINDOWS)
    (void)WaitForSingleObject((HANDLE)sth, 10000U);
    CloseHandle((HANDLE)sth);
#else
    (void)pthread_join(sth, NULL);
#endif
    EXPECT_EQ_U64(srv_arg.status, FCI_OK);

    (void)fci_remove_tree(root, NULL);
}
void test_remote_cas_http_framing_security(void) {
    char root[FCI_MAX_PATH], srv_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_frm_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(srv_dir, sizeof(srv_dir), root, "srv"), FCI_OK);

    uint16_t       bound_port = 0;
    volatile int   ready      = 0;
    test_srv_arg_t srv_arg;
    memset(&srv_arg, 0, sizeof(srv_arg));
    srv_arg.opts.storage_dir    = srv_dir;
    srv_arg.opts.bind_host      = "127.0.0.1";
    srv_arg.opts.port           = 0U;
    srv_arg.opts.workers        = 2U;
    srv_arg.opts.max_mb         = 16U;
    srv_arg.opts.max_requests   = 17U;
    srv_arg.opts.bound_port_out = &bound_port;
    srv_arg.opts.ready_flag     = &ready;
    srv_arg.opts.quiet          = true;

#if defined(FCI_OS_WINDOWS)
    uintptr_t sth = _beginthreadex(NULL, 0U, test_http_srv_thread, &srv_arg, 0U, NULL);
    EXPECT_TRUE(sth != 0U);
#else
    pthread_t sth;
    EXPECT_EQ_U64((uint64_t)pthread_create(&sth, NULL, test_http_srv_thread, &srv_arg), 0U);
#endif

    for (uint32_t w = 0; w < 400U && !ready; ++w) {
        test_sleep_ms(5U);
    }
    EXPECT_TRUE(ready != 0 && bound_port != 0U);

    static const char k_hex_a[] =
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    static const char k_hex_b[] =
        "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";

    char req[1024];
    char resp[4096];

    /* 1. TE + CL smuggling attempt with pipelined GET /metrics -> 400 + close, NO /metrics */
    int rn = snprintf(req, sizeof(req),
                      "PUT /cas/%s HTTP/1.1\r\n"
                      "Host: 127.0.0.1\r\n"
                      "Transfer-Encoding: chunked\r\n"
                      "Content-Length: 5\r\n\r\n"
                      "0\r\n\r\n"
                      "GET /metrics HTTP/1.1\r\n"
                      "Host: 127.0.0.1\r\n\r\n",
                      k_hex_a);
    EXPECT_TRUE(rn > 0);
    EXPECT_TRUE(test_raw_http_exchange(bound_port, req, (size_t)rn, resp, sizeof(resp), NULL));
    EXPECT_TRUE(strncmp(resp, "HTTP/1.1 400 ", 13U) == 0);
    EXPECT_TRUE(strstr(resp, "Connection: close") != NULL);
    EXPECT_TRUE(strstr(resp, "\"requests\"") == NULL);
    EXPECT_TRUE(strstr(resp + 13U, "HTTP/1.1 ") == NULL);

    /* 2. Transfer-Encoding alone + pipelined GET /healthz -> 501 + close, NO /healthz */
    rn = snprintf(req, sizeof(req),
                  "PUT /cas/%s HTTP/1.1\r\n"
                  "Host: 127.0.0.1\r\n"
                  "Transfer-Encoding: chunked\r\n\r\n"
                  "0\r\n\r\n"
                  "GET /healthz HTTP/1.1\r\n"
                  "Host: 127.0.0.1\r\n\r\n",
                  k_hex_a);
    EXPECT_TRUE(rn > 0);
    EXPECT_TRUE(test_raw_http_exchange(bound_port, req, (size_t)rn, resp, sizeof(resp), NULL));
    EXPECT_TRUE(strncmp(resp, "HTTP/1.1 501 ", 13U) == 0);
    EXPECT_TRUE(strstr(resp, "Connection: close") != NULL);
    EXPECT_TRUE(strstr(resp + 13U, "HTTP/1.1 ") == NULL);

    /* 3. Conflicting duplicate Content-Length -> 400 + close */
    rn = snprintf(req, sizeof(req),
                  "PUT /cas/%s HTTP/1.1\r\n"
                  "Host: 127.0.0.1\r\n"
                  "Content-Length: 5\r\n"
                  "Content-Length: 10\r\n\r\n"
                  "hello",
                  k_hex_a);
    EXPECT_TRUE(rn > 0);
    EXPECT_TRUE(test_raw_http_exchange(bound_port, req, (size_t)rn, resp, sizeof(resp), NULL));
    EXPECT_TRUE(strncmp(resp, "HTTP/1.1 400 ", 13U) == 0);
    EXPECT_TRUE(strstr(resp, "Connection: close") != NULL);

    /* 4. Identical duplicate Content-Length -> 400 + close */
    rn = snprintf(req, sizeof(req),
                  "PUT /cas/%s HTTP/1.1\r\n"
                  "Host: 127.0.0.1\r\n"
                  "Content-Length: 5\r\n"
                  "Content-Length: 5\r\n\r\n"
                  "hello",
                  k_hex_a);
    EXPECT_TRUE(rn > 0);
    EXPECT_TRUE(test_raw_http_exchange(bound_port, req, (size_t)rn, resp, sizeof(resp), NULL));
    EXPECT_TRUE(strncmp(resp, "HTTP/1.1 400 ", 13U) == 0);
    EXPECT_TRUE(strstr(resp, "Connection: close") != NULL);

    /* 5-10. Malformed / negative / signed / comma / empty / overflowing Content-Length -> 400 */
    static const char *const k_bad_cl[6] = {
        "5abc", "-1", "+5", "5, 5", "", "99999999999999999999999999999"
    };
    for (size_t i = 0; i < 6U; ++i) {
        rn = snprintf(req, sizeof(req),
                      "PUT /cas/%s HTTP/1.1\r\n"
                      "Host: 127.0.0.1\r\n"
                      "Content-Length: %s\r\n\r\n"
                      "hello",
                      k_hex_a, k_bad_cl[i]);
        EXPECT_TRUE(rn > 0);
        EXPECT_TRUE(test_raw_http_exchange(bound_port, req, (size_t)rn, resp, sizeof(resp), NULL));
        EXPECT_TRUE(strncmp(resp, "HTTP/1.1 400 ", 13U) == 0);
        EXPECT_TRUE(strstr(resp, "Connection: close") != NULL);
    }

    /* 11. Whitespace before ':' in header name -> 400 + close */
    rn = snprintf(req, sizeof(req),
                  "PUT /cas/%s HTTP/1.1\r\n"
                  "Host: 127.0.0.1\r\n"
                  "Content-Length : 5\r\n\r\n"
                  "hello",
                  k_hex_a);
    EXPECT_TRUE(rn > 0);
    EXPECT_TRUE(test_raw_http_exchange(bound_port, req, (size_t)rn, resp, sizeof(resp), NULL));
    EXPECT_TRUE(strncmp(resp, "HTTP/1.1 400 ", 13U) == 0);
    EXPECT_TRUE(strstr(resp, "Connection: close") != NULL);

    /* 12. Obs-fold header continuation -> 400 + close */
    rn = snprintf(req, sizeof(req),
                  "GET /healthz HTTP/1.1\r\n"
                  "Host: 127.0.0.1\r\n"
                  " continued\r\n\r\n");
    EXPECT_TRUE(rn > 0);
    EXPECT_TRUE(test_raw_http_exchange(bound_port, req, (size_t)rn, resp, sizeof(resp), NULL));
    EXPECT_TRUE(strncmp(resp, "HTTP/1.1 400 ", 13U) == 0);
    EXPECT_TRUE(strstr(resp, "Connection: close") != NULL);

    /* 13. Non-zero Content-Length on GET with smuggled pipelined request -> 400 + close */
    rn = snprintf(req, sizeof(req),
                  "GET /healthz HTTP/1.1\r\n"
                  "Host: 127.0.0.1\r\n"
                  "Content-Length: 44\r\n\r\n"
                  "GET /metrics HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
    EXPECT_TRUE(rn > 0);
    EXPECT_TRUE(test_raw_http_exchange(bound_port, req, (size_t)rn, resp, sizeof(resp), NULL));
    EXPECT_TRUE(strncmp(resp, "HTTP/1.1 400 ", 13U) == 0);
    EXPECT_TRUE(strstr(resp, "Connection: close") != NULL);
    EXPECT_TRUE(strstr(resp, "\"requests\"") == NULL);
    EXPECT_TRUE(strstr(resp + 13U, "HTTP/1.1 ") == NULL);

    /* 14. PUT without Content-Length -> 411 Length Required + close */
    rn = snprintf(req, sizeof(req),
                  "PUT /cas/%s HTTP/1.1\r\n"
                  "Host: 127.0.0.1\r\n\r\n",
                  k_hex_a);
    EXPECT_TRUE(rn > 0);
    EXPECT_TRUE(test_raw_http_exchange(bound_port, req, (size_t)rn, resp, sizeof(resp), NULL));
    EXPECT_TRUE(strncmp(resp, "HTTP/1.1 411 ", 13U) == 0);
    EXPECT_TRUE(strstr(resp, "Connection: close") != NULL);

    /* 15. PUT on invalid route with body + pipelined GET /healthz -> 404 + close (no smuggling) */
    rn = snprintf(req, sizeof(req),
                  "PUT /invalid-route HTTP/1.1\r\n"
                  "Host: 127.0.0.1\r\n"
                  "Content-Length: 5\r\n\r\n"
                  "hello"
                  "GET /healthz HTTP/1.1\r\n"
                  "Host: 127.0.0.1\r\n\r\n");
    EXPECT_TRUE(rn > 0);
    EXPECT_TRUE(test_raw_http_exchange(bound_port, req, (size_t)rn, resp, sizeof(resp), NULL));
    EXPECT_TRUE(strncmp(resp, "HTTP/1.1 404 ", 13U) == 0);
    EXPECT_TRUE(strstr(resp, "Connection: close") != NULL);
    EXPECT_TRUE(strstr(resp + 13U, "HTTP/1.1 ") == NULL);

    /* 16-17. Valid pipelined Keep-Alive PUT + GET on one connection MUST succeed cleanly */
    rn = snprintf(req, sizeof(req),
                  "PUT /cas/%s HTTP/1.1\r\n"
                  "Host: 127.0.0.1\r\n"
                  "Content-Length: 5\r\n"
                  "Connection: keep-alive\r\n\r\n"
                  "hello"
                  "GET /cas/%s HTTP/1.1\r\n"
                  "Host: 127.0.0.1\r\n"
                  "Connection: close\r\n\r\n",
                  k_hex_b, k_hex_b);
    EXPECT_TRUE(rn > 0);
    EXPECT_TRUE(test_raw_http_exchange(bound_port, req, (size_t)rn, resp, sizeof(resp), NULL));
    EXPECT_TRUE(strncmp(resp, "HTTP/1.1 201 ", 13U) == 0);
    const char *second_resp = strstr(resp + 13U, "HTTP/1.1 200 ");
    EXPECT_TRUE(second_resp != NULL);
    EXPECT_TRUE(strstr(second_resp, "\r\n\r\nhello") != NULL);

#if defined(FCI_OS_WINDOWS)
    (void)WaitForSingleObject((HANDLE)sth, 5000U);
    (void)CloseHandle((HANDLE)sth);
#else
    (void)pthread_join(sth, NULL);
#endif
    EXPECT_EQ_U64(srv_arg.status, FCI_OK);
    (void)fci_remove_tree(root, NULL);
}
void test_remote_cas_file_limits(void) {
    enum {
        TEST_RC_MAX_META = 16 * 1024 * 1024,
        TEST_RC_MAX_BODY = 256 * 1024 * 1024
    };
    char root[FCI_MAX_PATH], remote_dir[FCI_MAX_PATH], remote_url[FCI_MAX_PATH + 16U];
    char cas_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rlim_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(remote_dir, sizeof(remote_dir), root, "remote"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_dir, sizeof(cas_dir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(remote_dir, NULL), FCI_OK);
    (void)snprintf(remote_url, sizeof(remote_url), "file://%s", remote_dir);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cas_dir, 1U, &err), FCI_OK);

    fci_remote_cas_opts_t opts;
    memset(&opts, 0, sizeof(opts));
    opts.url        = remote_url;
    opts.timeout_ms = 2000U;
    opts.read_only  = true;
    fci_remote_cas_t *rc = fci_remote_cas_open(&opts, &err);
    EXPECT_TRUE(rc != NULL);

    /* Oversized metadata (> 16 MiB) must be rejected before copying/reading. */
    fci_digest_t key;
    char         hex[65];
    fci_blake3("oversized-meta-key", 19U, &key);
    fci_digest_to_hex(&key, hex);
    char meta_path[FCI_MAX_PATH + 128U];
    (void)snprintf(meta_path, sizeof(meta_path), "%s/ac/%.2s/%s.json",
                   remote_dir, hex, hex);
    EXPECT_TRUE(test_rc_make_parent_dirs(meta_path));
    {
        FILE *fp = fci_fopen_utf8(meta_path, "wb");
        EXPECT_TRUE(fp != NULL);
        uint8_t *zbuf = (uint8_t *)calloc(1U, 1024U * 1024U);
        EXPECT_TRUE(zbuf != NULL);
        bool wrote_ok = true;
        for (unsigned i = 0U; i < 17U; ++i) {
            if (fwrite(zbuf, 1U, 1024U * 1024U, fp) != 1024U * 1024U) {
                wrote_ok = false;
                break;
            }
        }
        free(zbuf);
        EXPECT_EQ_U64(fclose(fp), 0);
        EXPECT_TRUE(wrote_ok);
    }
    fci_remote_cas_stats_t before, after;
    fci_remote_cas_stats(rc, &before);
    uint64_t t0  = fci_now_ns();
    bool     hit = true;
    EXPECT_EQ_U64(fci_remote_cas_fetch_action(rc, &cas, &key, &hit), FCI_OK);
    uint64_t elapsed_ms = (fci_now_ns() - t0) / 1000000ULL;
    EXPECT_TRUE(!hit);
    EXPECT_TRUE(elapsed_ms < 3000ULL);
    fci_remote_cas_stats(rc, &after);
    EXPECT_TRUE(after.errors > before.errors);

    /* Oversized blob (> 256 MiB, sparse) must be rejected from stat alone. */
    fci_blake3("oversized-blob-key", 19U, &key);
    fci_digest_to_hex(&key, hex);
    char blob_path[FCI_MAX_PATH + 128U];
    (void)snprintf(blob_path, sizeof(blob_path), "%s/blobs/%.2s/%s.blob",
                   remote_dir, hex, hex);
    EXPECT_TRUE(test_rc_make_parent_dirs(blob_path));
    bool made_sparse = false;
#if defined(FCI_OS_WINDOWS)
    HANDLE h = CreateFileA(blob_path, GENERIC_WRITE, 0U, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER li;
        li.QuadPart = (LONGLONG)TEST_RC_MAX_BODY + 1LL;
        made_sparse = (SetFilePointerEx(h, li, NULL, FILE_BEGIN) != 0);
        if (made_sparse) made_sparse = (SetEndOfFile(h) != 0);
        CloseHandle(h);
    }
#else
    int fd = open(blob_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
        made_sparse = (ftruncate(fd, (off_t)TEST_RC_MAX_BODY + 1) == 0);
        (void)close(fd);
    }
#endif
    EXPECT_TRUE(made_sparse);
    fci_remote_cas_stats(rc, &before);
    t0  = fci_now_ns();
    hit = true;
    EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc, &cas, &key, &hit), FCI_OK);
    elapsed_ms = (fci_now_ns() - t0) / 1000000ULL;
    EXPECT_TRUE(!hit && elapsed_ms < 3000ULL);
    fci_remote_cas_stats(rc, &after);
    EXPECT_TRUE(after.errors > before.errors);

#if !defined(FCI_OS_WINDOWS)
    /* Symlink to /dev/zero and a FIFO must be rejected without blocking/reading. */
    char special_path[FCI_MAX_PATH + 128U];
    fci_blake3("symlink-zero-key", 17U, &key);
    fci_digest_to_hex(&key, hex);
    (void)snprintf(special_path, sizeof(special_path), "%s/blobs/%.2s/%s.blob",
                   remote_dir, hex, hex);
    EXPECT_TRUE(test_rc_make_parent_dirs(special_path));
    if (symlink("/dev/zero", special_path) == 0) {
        fci_remote_cas_stats(rc, &before);
        t0  = fci_now_ns();
        hit = true;
        EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc, &cas, &key, &hit), FCI_OK);
        elapsed_ms = (fci_now_ns() - t0) / 1000000ULL;
        EXPECT_TRUE(!hit && elapsed_ms < 2000ULL);
        fci_remote_cas_stats(rc, &after);
        EXPECT_TRUE(after.errors > before.errors);
        (void)unlink(special_path);
    }
    fci_blake3("fifo-blob-key", 14U, &key);
    fci_digest_to_hex(&key, hex);
    (void)snprintf(special_path, sizeof(special_path), "%s/blobs/%.2s/%s.blob",
                   remote_dir, hex, hex);
    EXPECT_TRUE(test_rc_make_parent_dirs(special_path));
    if (mkfifo(special_path, 0600) == 0) {
        fci_remote_cas_stats(rc, &before);
        t0  = fci_now_ns();
        hit = true;
        EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc, &cas, &key, &hit), FCI_OK);
        elapsed_ms = (fci_now_ns() - t0) / 1000000ULL;
        EXPECT_TRUE(!hit && elapsed_ms < 2000ULL);
        fci_remote_cas_stats(rc, &after);
        EXPECT_TRUE(after.errors > before.errors);
        (void)unlink(special_path);
    }
#endif

    fci_remote_cas_close(rc);
    (void)fci_remove_tree(root, NULL);
}
void test_remote_cas_http_slowloris_deadline(void) {
    char root[FCI_MAX_PATH], srv_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rslow_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(srv_dir, sizeof(srv_dir), root, "srv"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(srv_dir, NULL), FCI_OK);

    uint16_t       bound_port = 0U;
    volatile int   ready      = 0;
    test_srv_arg_t srv_arg;
    memset(&srv_arg, 0, sizeof(srv_arg));
    srv_arg.opts.storage_dir    = srv_dir;
    srv_arg.opts.bind_host      = "127.0.0.1";
    srv_arg.opts.port           = 0U;
    srv_arg.opts.workers        = 2U;
    srv_arg.opts.max_requests   = 2U; /* body-trickle PUT + /healthz */
    srv_arg.opts.timeout_ms     = 400U;
    srv_arg.opts.bound_port_out = &bound_port;
    srv_arg.opts.ready_flag     = &ready;
    srv_arg.opts.quiet          = true;

#if defined(FCI_OS_WINDOWS)
    uintptr_t sth = _beginthreadex(NULL, 0U, test_http_srv_thread, &srv_arg, 0U, NULL);
    EXPECT_TRUE(sth != 0U);
#else
    pthread_t sth;
    EXPECT_EQ_U64((uint64_t)pthread_create(&sth, NULL, test_http_srv_thread, &srv_arg), 0U);
#endif
    for (uint32_t w = 0U; w < 400U && !ready; ++w) {
        test_sleep_ms(5U);
    }
    EXPECT_TRUE(ready != 0 && bound_port != 0U);

    test_slowloris_arg_t args[2];
    fci_thread_t        *threads[2];
    memset(args, 0, sizeof(args));
    memset(threads, 0, sizeof(threads));
    for (unsigned i = 0U; i < 2U; ++i) {
        args[i].port      = bound_port;
        args[i].body_mode = (i == 1U);
        threads[i]        = fci_thread_create(test_slowloris_thread, &args[i]);
        EXPECT_TRUE(threads[i] != NULL);
    }
    for (uint32_t w = 0U; w < 400U; ++w) {
        if (args[0].ready && args[1].ready) break;
        test_sleep_ms(5U);
    }
    EXPECT_TRUE(args[0].ready && args[1].ready);
    test_sleep_ms(50U); /* let both workers dequeue the slow connections */

    char url[128];
    (void)snprintf(url, sizeof(url), "http://127.0.0.1:%u", (unsigned)bound_port);
    fci_remote_cas_opts_t popts;
    memset(&popts, 0, sizeof(popts));
    popts.url        = url;
    popts.timeout_ms = 3000U;
    popts.read_only  = true;
    fci_remote_cas_t *rc_ping = fci_remote_cas_open(&popts, NULL);
    fci_status_t      pst      = FCI_ERR_IO;
    uint64_t          ping_ms  = 0U;
    if (rc_ping != NULL) {
        uint64_t rtt = 0U;
        char     detail[128];
        uint64_t pt0 = fci_now_ns();
        pst = fci_remote_cas_ping(rc_ping, &rtt, detail, sizeof(detail));
        ping_ms = (fci_now_ns() - pt0) / 1000000ULL;
        fci_remote_cas_close(rc_ping);
    }
    for (unsigned i = 0U; i < 2U; ++i) {
        if (threads[i] != NULL) fci_thread_join(threads[i]);
    }
#if defined(FCI_OS_WINDOWS)
    (void)WaitForSingleObject((HANDLE)sth, 5000U);
    CloseHandle((HANDLE)sth);
#else
    (void)pthread_join(sth, NULL);
#endif
    EXPECT_EQ_U64(pst, FCI_OK);
    EXPECT_TRUE(ping_ms < 3000ULL);
    for (unsigned i = 0U; i < 2U; ++i) {
        EXPECT_TRUE(args[i].closed);
        EXPECT_TRUE(args[i].elapsed_ms >= 150ULL && args[i].elapsed_ms < 2500ULL);
    }
    EXPECT_EQ_U64(srv_arg.status, FCI_OK);
    (void)fci_remove_tree(root, NULL);
}
void test_remote_cas_client_io_deadlines(void) {
    char root[FCI_MAX_PATH], cas_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rcto_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cas_dir, sizeof(cas_dir), root, "cas"), FCI_OK);
    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cas_dir, 1U, &err), FCI_OK);

    for (unsigned mode = 0U; mode < 2U; ++mode) {
        test_trickle_srv_t srv;
        memset(&srv, 0, sizeof(srv));
        uint16_t port = 0U;
        EXPECT_TRUE(test_trickle_listener_open(&srv, &port));
        srv.body_mode = (mode == 1U);
        fci_thread_t *th = fci_thread_create(test_trickle_srv_thread, &srv);
        EXPECT_TRUE(th != NULL);
        char url[128];
        (void)snprintf(url, sizeof(url), "http://127.0.0.1:%u", (unsigned)port);
        fci_remote_cas_opts_t ropts;
        memset(&ropts, 0, sizeof(ropts));
        ropts.url        = url;
        ropts.timeout_ms = 350U;
        ropts.read_only  = true;
        fci_remote_cas_t *rc = fci_remote_cas_open(&ropts, &err);
        EXPECT_TRUE(rc != NULL);
        fci_digest_t key;
        fci_blake3("client-trickle-key", 19U, &key);
        fci_remote_cas_stats_t before, after;
        fci_remote_cas_stats(rc, &before);
        bool     hit = true;
        uint64_t t0  = fci_now_ns();
        fci_status_t st = fci_remote_cas_fetch_blob(rc, &cas, &key, &hit);
        uint64_t elapsed_ms = (fci_now_ns() - t0) / 1000000ULL;
        fci_remote_cas_stats(rc, &after);
        fci_thread_join(th);
        fci_sock_close(srv.listen_sock);
        EXPECT_TRUE(srv.accepted);
        EXPECT_EQ_U64(st, FCI_OK);
        EXPECT_TRUE(!hit);
        EXPECT_TRUE(after.errors > before.errors);
        EXPECT_TRUE(elapsed_ms >= 150ULL && elapsed_ms < 1500ULL);
        fci_remote_cas_close(rc);
    }

    /* Client PUT response-header deadline against a trickling server. */
    {
        test_trickle_srv_t srv;
        memset(&srv, 0, sizeof(srv));
        uint16_t port = 0U;
        EXPECT_TRUE(test_trickle_listener_open(&srv, &port));
        srv.body_mode = false;
        fci_thread_t *th = fci_thread_create(test_trickle_srv_thread, &srv);
        EXPECT_TRUE(th != NULL);
        char url[128];
        (void)snprintf(url, sizeof(url), "http://127.0.0.1:%u", (unsigned)port);
        fci_remote_cas_opts_t ropts;
        memset(&ropts, 0, sizeof(ropts));
        ropts.url        = url;
        ropts.timeout_ms = 350U;
        fci_remote_cas_t *rc = fci_remote_cas_open(&ropts, &err);
        EXPECT_TRUE(rc != NULL);
        const char *body = "client-put-timeout-payload";
        fci_digest_t key;
        fci_blake3(body, strlen(body), &key);
        EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas, &key, body, strlen(body), &err), FCI_OK);
        fci_remote_cas_stats_t before, after;
        fci_remote_cas_stats(rc, &before);
        uint64_t t0 = fci_now_ns();
        fci_status_t st = fci_remote_cas_push_blob_checked(rc, &cas, &key);
        uint64_t elapsed_ms = (fci_now_ns() - t0) / 1000000ULL;
        fci_remote_cas_stats(rc, &after);
        fci_thread_join(th);
        fci_sock_close(srv.listen_sock);
        EXPECT_TRUE(srv.accepted);
        EXPECT_TRUE(st != FCI_OK);
        EXPECT_TRUE(after.errors > before.errors);
        EXPECT_TRUE(elapsed_ms >= 150ULL && elapsed_ms < 1500ULL);
        fci_remote_cas_close(rc);
    }

    (void)fci_remove_tree(root, NULL);
}
void test_remote_cas_http_concurrent_consistency(void) {
    char root[FCI_MAX_PATH], srv_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_cget_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(srv_dir, sizeof(srv_dir), root, "srv"), FCI_OK);

    uint16_t     bound_port = 0;
    volatile int ready      = 0;
    test_srv_arg_t srv_arg;
    memset(&srv_arg, 0, sizeof(srv_arg));
    srv_arg.opts.storage_dir    = srv_dir;
    srv_arg.opts.bind_host      = "127.0.0.1";
    srv_arg.opts.port           = 0U;
    srv_arg.opts.workers        = 8U;
    srv_arg.opts.max_mb         = 64U;
    /* 1 initial PUT + 4*40 GET + 2*40 PUT = 241 attempted; stop a little early
     * so the server thread joins even if a client socket fails. */
    srv_arg.opts.max_requests   = 230U;
    srv_arg.opts.bound_port_out = &bound_port;
    srv_arg.opts.ready_flag     = &ready;
    srv_arg.opts.quiet          = true;

#if defined(FCI_OS_WINDOWS)
    uintptr_t sth = _beginthreadex(NULL, 0U, test_http_srv_thread, &srv_arg, 0U, NULL);
    EXPECT_TRUE(sth != 0U);
#else
    pthread_t sth;
    EXPECT_EQ_U64((uint64_t)pthread_create(&sth, NULL, test_http_srv_thread, &srv_arg), 0U);
#endif
    for (uint32_t w = 0; w < 400U && !ready; ++w) {
        test_sleep_ms(5U);
    }
    EXPECT_TRUE(ready != 0 && bound_port != 0U);

    const size_t blob_len = 512U * 1024U;
    char *a_data = (char *)malloc(blob_len);
    char *b_data = (char *)malloc(blob_len);
    EXPECT_TRUE(a_data != NULL && b_data != NULL);
    if (a_data == NULL || b_data == NULL) {
        free(a_data);
        free(b_data);
        (void)fci_remove_tree(root, NULL);
        return;
    }
    memset(a_data, 'A', blob_len);
    memset(b_data, 'B', blob_len);
    fci_digest_t da, db, key;
    char         ha[65], hb[65], hk[65];
    fci_blake3(a_data, blob_len, &da);
    fci_blake3(b_data, blob_len, &db);
    fci_blake3("http-consistency-key", 20U, &key);
    fci_digest_to_hex(&da, ha);
    fci_digest_to_hex(&db, hb);
    fci_digest_to_hex(&key, hk);

    int st = 0;
    EXPECT_TRUE(test_http_raw_put(bound_port, hk, a_data, blob_len, ha, &st) && st == 201);

    enum { GET_THREADS = 4, GET_ITERS = 40, PUT_THREADS = 2, PUT_ITERS = 40 };
    http_get_arg_t gets[GET_THREADS];
    http_put_arg_t puts[PUT_THREADS];
    fci_thread_t *gt[GET_THREADS];
    fci_thread_t *pt[PUT_THREADS];
    memset(gets, 0, sizeof(gets));
    memset(puts, 0, sizeof(puts));
    memset(gt, 0, sizeof(gt));
    memset(pt, 0, sizeof(pt));
    for (unsigned i = 0U; i < GET_THREADS; ++i) {
        gets[i].port   = bound_port;
        gets[i].hexkey = hk;
        gets[i].hash_a = ha;
        gets[i].hash_b = hb;
        gets[i].iters  = GET_ITERS;
        gt[i]          = fci_thread_create(http_get_worker, &gets[i]);
        EXPECT_TRUE(gt[i] != NULL);
    }
    for (unsigned i = 0U; i < PUT_THREADS; ++i) {
        puts[i].port     = bound_port;
        puts[i].hexkey   = hk;
        puts[i].data     = (i % 2U == 0U) ? b_data : a_data;
        puts[i].len      = blob_len;
        puts[i].hash_hex = (i % 2U == 0U) ? hb : ha;
        puts[i].iters    = PUT_ITERS;
        pt[i]            = fci_thread_create(http_put_worker, &puts[i]);
        EXPECT_TRUE(pt[i] != NULL);
    }

    unsigned get_ok = 0U, mismatch = 0U, put_ok = 0U;
    for (unsigned i = 0U; i < GET_THREADS; ++i) {
        fci_thread_join(gt[i]);
        get_ok    += gets[i].ok;
        mismatch  += gets[i].mismatch;
    }
    for (unsigned i = 0U; i < PUT_THREADS; ++i) {
        fci_thread_join(pt[i]);
        put_ok += puts[i].ok;
    }

#if defined(FCI_OS_WINDOWS)
    (void)WaitForSingleObject((HANDLE)sth, 15000U);
    (void)CloseHandle((HANDLE)sth);
#else
    (void)pthread_join(sth, NULL);
#endif
    EXPECT_EQ_U64(srv_arg.status, FCI_OK);

    /* Every received 200 must have matching CL/hash/body. A missing response
     * during shutdown is a miss, not a mismatch. */
    EXPECT_EQ_U64(mismatch, 0U);
    EXPECT_TRUE(get_ok >= 20U);
    EXPECT_TRUE(put_ok >= 10U);

    free(a_data);
    free(b_data);
    (void)fci_remove_tree(root, NULL);
}
/* #120 bug #13: token control-char validation, fragmented ping response, thread-safe init */
void test_remote_cas_token_and_fragmented_ping(void) {
    fci_err_t err;
    fci_err_clear(&err);

    /* Reject CRLF / control characters in bearer_token */
    fci_remote_cas_opts_t bad_opts;
    memset(&bad_opts, 0, sizeof(bad_opts));
    bad_opts.url          = "http://127.0.0.1:9999";
    bad_opts.bearer_token = "tok\r\nX-Injected: 1";
    EXPECT_TRUE(fci_remote_cas_open(&bad_opts, &err) == NULL);
    EXPECT_EQ_U64((uint64_t)err.code, (uint64_t)FCI_ERR_INVAL);

    fci_err_clear(&err);
    bad_opts.bearer_token = "tok\nnext";
    EXPECT_TRUE(fci_remote_cas_open(&bad_opts, &err) == NULL);
    EXPECT_EQ_U64((uint64_t)err.code, (uint64_t)FCI_ERR_INVAL);

    /* Multi-threaded lazy init of fci_cpu_caps and fci_c_crc32c */
    mt_init_ctx_t init_ctx;
    init_ctx.bad = 0;
    fci_thread_t *ith[4];
    for (size_t k = 0U; k < 4U; ++k) {
        ith[k] = fci_thread_create(mt_init_once_worker, &init_ctx);
        EXPECT_TRUE(ith[k] != NULL);
    }
    for (size_t k = 0U; k < 4U; ++k) {
        fci_thread_join(ith[k]);
    }
    EXPECT_EQ_U64((uint64_t)init_ctx.bad, 0U);

    /* Fragmented HTTP response to fci_remote_cas_ping must succeed */
#if defined(FCI_OS_WINDOWS)
    WSADATA wsa;
    EXPECT_EQ_U64((uint64_t)WSAStartup(MAKEWORD(2, 2), &wsa), 0U);
    SOCKET lfd = socket(AF_INET, SOCK_STREAM, 0);
    EXPECT_TRUE(lfd != INVALID_SOCKET);
    int alen = (int)sizeof(struct sockaddr_in);
#else
    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    EXPECT_TRUE(lfd >= 0);
    socklen_t alen = (socklen_t)sizeof(struct sockaddr_in);
#endif
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    EXPECT_EQ_U64((uint64_t)inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr), 1U);
    addr.sin_port   = 0;
    EXPECT_EQ_U64((uint64_t)bind(lfd, (struct sockaddr *)&addr, alen), 0U);
    EXPECT_EQ_U64((uint64_t)listen(lfd, 2), 0U);
    EXPECT_EQ_U64((uint64_t)getsockname(lfd, (struct sockaddr *)&addr, &alen), 0U);
    uint16_t port = ntohs(addr.sin_port);

    frag_ping_srv_t srv;
    srv.listen_fd = lfd;
    srv.ok        = 0;
    fci_thread_t *sth = fci_thread_create(frag_ping_srv_worker, &srv);
    EXPECT_TRUE(sth != NULL);

    char url[64];
    (void)snprintf(url, sizeof(url), "http://127.0.0.1:%u", (unsigned)port);
    fci_remote_cas_opts_t popts;
    memset(&popts, 0, sizeof(popts));
    popts.url        = url;
    popts.timeout_ms = 5000U;
    fci_remote_cas_t *rc = fci_remote_cas_open(&popts, &err);
    EXPECT_TRUE(rc != NULL);
    uint64_t rtt = 0ULL;
    char detail[128];
    EXPECT_EQ_U64(fci_remote_cas_ping(rc, &rtt, detail, sizeof(detail)), FCI_OK);
    EXPECT_TRUE(strstr(detail, "HTTP 200") != NULL);
    fci_remote_cas_close(rc);

    fci_thread_join(sth);
#if defined(FCI_OS_WINDOWS)
    closesocket(lfd);
#else
    close(lfd);
#endif
    EXPECT_EQ_U64((uint64_t)srv.ok, 1U);
}
void test_sched_remote_report_bench_audit(void) {
    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_sr121_%llu", (unsigned long long)fci_now_ns());

    fci_err_t err;
    fci_err_clear(&err);

    /* 1. Bench iterations overflow guard */
    fci_bench_results_t bres;
    EXPECT_EQ_U64(fci_bench_run(200000U, false, &bres, &err), FCI_ERR_INVAL);

    /* 2. Remote CAS URL & bearer token CRLF/whitespace/port validation */
    const char *bad_urls[] = {
        "http://127.0.0.1:8080/a\r\nX-Injected: 1",
        "http://127.0.0.1:8080/has space",
        "http://127.0.0.1:notaport",
        "http://127.0.0.1:99999",
        "http://127.0.0.1:0"
    };
    for (size_t i = 0U; i < sizeof(bad_urls) / sizeof(bad_urls[0]); ++i) {
        fci_remote_cas_opts_t ropts;
        memset(&ropts, 0, sizeof(ropts));
        ropts.url = bad_urls[i];
        fci_err_clear(&err);
        EXPECT_TRUE(fci_remote_cas_open(&ropts, &err) == NULL);
    }

    /* 3. GHA workflow YAML escaping prevents newline / quote injection */
    char gha_path[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(gha_path, sizeof(gha_path), root, "ci.yml"), FCI_OK);
    fci_pipeline_t gp;
    memset(&gp, 0, sizeof(gp));
    gp.name      = "safe\ninjected_key: true\n'quoted'";
    gp.cache_dir = ".fastci/cache";
    EXPECT_EQ_U64(fci_report_emit_gha(gha_path, &gp, "fastci's\nmanifest.json", false, &err), FCI_OK);
    uint8_t *ybuf = NULL;
    size_t   ylen = 0U;
    EXPECT_EQ_U64(fci_read_file(gha_path, 65536U, &ybuf, &ylen, &err), FCI_OK);
    EXPECT_TRUE(ybuf != NULL && ylen > 0U);
    if (ybuf != NULL) {
        char *ytxt = (char *)malloc(ylen + 1U);
        EXPECT_TRUE(ytxt != NULL);
        if (ytxt != NULL) {
            memcpy(ytxt, ybuf, ylen);
            ytxt[ylen] = '\0';
            EXPECT_TRUE(strstr(ytxt, "\ninjected_key:") == NULL);
            EXPECT_TRUE(strstr(ytxt, "''quoted''") != NULL);
            free(ytxt);
        }
    }
    free(ybuf);

    /* 4. Scheduler directory input with trailing slash ("src/") respects !exclusions */
    char ws1[FCI_MAX_PATH], f_real[FCI_MAX_PATH], f_ign[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(ws1,    sizeof(ws1),    root, "ws_slash"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f_real, sizeof(f_real), ws1,  "src/real.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f_ign,  sizeof(f_ign),  ws1,  "src/ignored/tmp.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(f_real, "v1\n", 3U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(f_ign,  "n1\n", 3U, 0644U, &err), FCI_OK);
#if defined(FCI_OS_WINDOWS)
    static const char k_slash_json[] =
        "{\"name\":\"slash\",\"cache_dir\":\".cas\",\"jobs\":[{\"id\":\"j\","
        "\"shell\":\"copy /y src\\\\real.txt out.txt >nul\","
        "\"inputs\":[\"src/\",\"!src/ignored/**\"],\"outputs\":[\"out.txt\"]}]}";
#else
    static const char k_slash_json[] =
        "{\"name\":\"slash\",\"cache_dir\":\".cas\",\"jobs\":[{\"id\":\"j\","
        "\"shell\":\"cp src/real.txt out.txt\","
        "\"inputs\":[\"src/\",\"!src/ignored/**\"],\"outputs\":[\"out.txt\"]}]}";
#endif
    fci_pipeline_t ps;
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_slash_json, sizeof(k_slash_json) - 1U, ws1, &ps, &err), FCI_OK);
    fci_sched_opts_t sopts;
    memset(&sopts, 0, sizeof(sopts));
    sopts.max_workers = 1U;
    sopts.use_cache   = true;
    sopts.fail_fast   = true;
    fci_run_summary_t s1, s2;
    EXPECT_EQ_U64(fci_sched_run(&ps, &sopts, &s1, &err), FCI_OK);
    EXPECT_TRUE(s1.success && s1.jobs_passed == 1U && s1.jobs_cached == 0U);
    fci_run_summary_free(&s1);
    EXPECT_EQ_U64(fci_write_file_atomic(f_ign, "n2-changed\n", 11U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_sched_run(&ps, &sopts, &s2, &err), FCI_OK);
    EXPECT_TRUE(s2.success && s2.jobs_cached == 1U && s2.jobs_passed == 0U);
    fci_run_summary_free(&s2);
    fci_pipeline_destroy(&ps);

    /* 5. Merkle-DAG: allow_failure upstream failure vs success produces distinct downstream key */
    char ws2[FCI_MAX_PATH], trig[FCI_MAX_PATH], bout[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(ws2,  sizeof(ws2),  root, "ws_af"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(trig, sizeof(trig), ws2,  "trigger.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(bout, sizeof(bout), ws2,  "b.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(ws2, &err), FCI_OK);
#if defined(FCI_OS_WINDOWS)
    static const char k_af_json[] =
        "{\"name\":\"af\",\"cache_dir\":\".cas\",\"jobs\":["
        "{\"id\":\"a\",\"cache\":false,\"allow_failure\":true,"
        " \"shell\":\"if exist trigger.txt (exit /b 0) else (exit /b 1)\"},"
        "{\"id\":\"b\",\"needs\":[\"a\"],"
        " \"shell\":\"if exist trigger.txt (echo present>b.txt) else (echo missing>b.txt)\","
        " \"outputs\":[\"b.txt\"]}]}";
#else
    static const char k_af_json[] =
        "{\"name\":\"af\",\"cache_dir\":\".cas\",\"jobs\":["
        "{\"id\":\"a\",\"cache\":false,\"allow_failure\":true,"
        " \"shell\":\"test -f trigger.txt\"},"
        "{\"id\":\"b\",\"needs\":[\"a\"],"
        " \"shell\":\"if [ -f trigger.txt ]; then echo present > b.txt; else echo missing > b.txt; fi\","
        " \"outputs\":[\"b.txt\"]}]}";
#endif
    fci_pipeline_t paf;
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_af_json, sizeof(k_af_json) - 1U, ws2, &paf, &err), FCI_OK);
    fci_run_summary_t af1, af2, af3;
    EXPECT_EQ_U64(fci_sched_run(&paf, &sopts, &af1, &err), FCI_OK);
    EXPECT_TRUE(af1.success && af1.jobs_failed == 1U && af1.jobs_passed == 1U && af1.jobs_cached == 0U);
    fci_run_summary_free(&af1);

    EXPECT_EQ_U64(fci_write_file_atomic(trig, "1\n", 2U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_sched_run(&paf, &sopts, &af2, &err), FCI_OK);
    EXPECT_TRUE(af2.success && af2.jobs_failed == 0U && af2.jobs_passed == 2U && af2.jobs_cached == 0U);
    fci_run_summary_free(&af2);

    uint8_t *bbuf = NULL;
    size_t   blen = 0U;
    EXPECT_EQ_U64(fci_read_file(bout, 1024U, &bbuf, &blen, &err), FCI_OK);
    EXPECT_TRUE(bbuf != NULL && strstr((const char *)bbuf, "present") != NULL);
    free(bbuf);

    EXPECT_EQ_U64(fci_sched_run(&paf, &sopts, &af3, &err), FCI_OK);
    EXPECT_TRUE(af3.success && af3.jobs_cached == 1U);
    fci_run_summary_free(&af3);
    fci_pipeline_destroy(&paf);

    /* 6. `fastci cache stats --json` includes CAS storage fields */
#if defined(FASTCI_TEST_BIN)
    {
        char cdir[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cli_cas"), FCI_OK);
        const char *argv[6] = {FASTCI_TEST_BIN, "cache", "stats", "--cache-dir", cdir, "--json"};
        fci_proc_spec_t spec;
        memset(&spec, 0, sizeof(spec));
        spec.argv       = argv;
        spec.argc       = 6U;
        spec.timeout_ms = 30000U;
        fci_proc_result_t res;
        memset(&res, 0, sizeof(res));
        EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
        EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
        EXPECT_TRUE(res.stdout_buf != NULL &&
                    strstr(res.stdout_buf, "\"cas_entries\":") != NULL &&
                    strstr(res.stdout_buf, "\"cas_total_bytes\":") != NULL);
        fci_proc_result_free(&res);
    }
#endif

    (void)fci_remove_tree(root, NULL);
}
/* ---- Regression (#127): remote compiler cache action manifests (file:// + HTTP) ---- */
void test_ccache_remote_cache_hit_and_integrity(void) {
    char root[FCI_MAX_PATH], cas_a_dir[FCI_MAX_PATH], cas_b_dir[FCI_MAX_PATH];
    char cas_c_dir[FCI_MAX_PATH], cas_d_dir[FCI_MAX_PATH];
    char rem_file_dir[FCI_MAX_PATH], rem_file_url[FCI_MAX_PATH + 16U];
    char srv_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_ccrem_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cas_a_dir,    sizeof(cas_a_dir),    root, "cas_a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_b_dir,    sizeof(cas_b_dir),    root, "cas_b"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_c_dir,    sizeof(cas_c_dir),    root, "cas_c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_d_dir,    sizeof(cas_d_dir),    root, "cas_d"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rem_file_dir, sizeof(rem_file_dir), root, "rem_file"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(srv_dir,      sizeof(srv_dir),      root, "srv"), FCI_OK);
    (void)snprintf(rem_file_url, sizeof(rem_file_url), "file://%s", rem_file_dir);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas_a, cas_b, cas_c, cas_d;
    EXPECT_EQ_U64(fci_cas_open(&cas_a, cas_a_dir, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_open(&cas_b, cas_b_dir, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_open(&cas_c, cas_c_dir, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_open(&cas_d, cas_d_dir, 1U, &err), FCI_OK);

    /* Action keys are deliberately NOT equal to BLAKE3(payload) (just like ccache). */
    fci_digest_t base_key, out_keys[2], stdout_key, stderr_key;
    fci_blake3("cc-action-base-key", 18U, &base_key);
    out_keys[0] = base_key;
    fci_blake3("cc-action-opt-key-1", 19U, &out_keys[1]);
    fci_blake3("cc-action-stdout-key", 20U, &stdout_key);
    fci_blake3("cc-action-stderr-key", 20U, &stderr_key);

    static const char k_obj[]    = "ELF-FAKE-COMPILED-OBJECT-BYTES-0123456789";
    static const char k_stderr[] = "unit.c:1: warning: test diagnostic\n";
    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas_a, &out_keys[0], k_obj, sizeof(k_obj) - 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas_a, &stdout_key, "", 0U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas_a, &stderr_key, k_stderr, sizeof(k_stderr) - 1U, &err), FCI_OK);

    bool out_opt[2]     = {false, true};
    bool out_present[2] = {true, false};

    /* 1. file:// backend: push -> cold fetch HIT + optional-output preservation */
    fci_remote_cas_opts_t fopts;
    memset(&fopts, 0, sizeof(fopts));
    fopts.url = rem_file_url;
    fci_remote_cas_t *rc_file = fci_remote_cas_open(&fopts, &err);
    EXPECT_TRUE(rc_file != NULL);
    fci_remote_cas_push_cc_action(rc_file, &cas_a, &base_key,
                                  out_keys, out_present, 2U,
                                  &stdout_key, &stderr_key);
    bool got_present[2] = {false, true};
    bool hit = false;
    EXPECT_EQ_U64(fci_remote_cas_fetch_cc_action(rc_file, &cas_b, &base_key,
                                                 out_keys, 2U, out_opt,
                                                 &stdout_key, &stderr_key,
                                                 got_present, &hit), FCI_OK);
    EXPECT_TRUE(hit);
    EXPECT_TRUE(got_present[0]);
    EXPECT_TRUE(!got_present[1]);

    uint8_t *buf = NULL;
    size_t   len = 0U;
    bool     bhit = false;
    EXPECT_EQ_U64(fci_cas_read_blob(&cas_b, &out_keys[0], 4096U, &buf, &len, &bhit, &err), FCI_OK);
    EXPECT_TRUE(bhit && buf != NULL && len == sizeof(k_obj) - 1U &&
                memcmp(buf, k_obj, len) == 0);
    free(buf);
    buf = NULL; len = 0U; bhit = false;
    EXPECT_EQ_U64(fci_cas_read_blob(&cas_b, &stderr_key, 4096U, &buf, &len, &bhit, &err), FCI_OK);
    EXPECT_TRUE(bhit && buf != NULL && len == sizeof(k_stderr) - 1U &&
                memcmp(buf, k_stderr, len) == 0);
    free(buf);

    /* 2. Corrupt content-addressed blob on remote -> BLAKE3 check MUST reject hit */
    fci_digest_t obj_content_d;
    char obj_content_hex[65];
    char poisoned_path[FCI_MAX_PATH + 96U];
    fci_blake3(k_obj, sizeof(k_obj) - 1U, &obj_content_d);
    fci_digest_to_hex(&obj_content_d, obj_content_hex);
    (void)snprintf(poisoned_path, sizeof(poisoned_path), "%s/blobs/%.2s/%s.blob",
                   rem_file_dir, obj_content_hex, obj_content_hex);
    EXPECT_TRUE(fci_file_exists(poisoned_path));
    EXPECT_EQ_U64(fci_write_file_atomic(poisoned_path, "TAMPERED-OBJECT", 15U, 0644U, &err), FCI_OK);
    hit = true;
    EXPECT_EQ_U64(fci_remote_cas_fetch_cc_action(rc_file, &cas_c, &base_key,
                                                 out_keys, 2U, out_opt,
                                                 &stdout_key, &stderr_key,
                                                 got_present, &hit), FCI_OK);
    EXPECT_TRUE(!hit);
    EXPECT_TRUE(!fci_cas_has_blob(&cas_c, &out_keys[0]));
    fci_remote_cas_close(rc_file);

    /* 3. HTTP backend (`fci_remote_cas_serve`): push (4 PUTs) + fetch (4 GETs) = 8 requests */
    uint16_t     bound_port = 0U;
    volatile int ready      = 0;
    test_srv_arg_t srv_arg;
    memset(&srv_arg, 0, sizeof(srv_arg));
    srv_arg.opts.storage_dir    = srv_dir;
    srv_arg.opts.bind_host      = "127.0.0.1";
    srv_arg.opts.port           = 0U;
    srv_arg.opts.bearer_token   = "cc-remote-test-token";
    srv_arg.opts.read_only      = false;
    srv_arg.opts.max_requests   = 8U;
    srv_arg.opts.bound_port_out = &bound_port;
    srv_arg.opts.ready_flag     = &ready;
    srv_arg.opts.quiet          = true;

#if defined(FCI_OS_WINDOWS)
    uintptr_t th = _beginthreadex(NULL, 0U, test_http_srv_thread, &srv_arg, 0U, NULL);
    EXPECT_TRUE(th != 0U);
#else
    pthread_t th;
    EXPECT_EQ_U64((uint64_t)pthread_create(&th, NULL, test_http_srv_thread, &srv_arg), 0U);
#endif
    for (uint32_t w = 0U; w < 400U && !ready; ++w) {
        test_sleep_ms(5U);
    }
    EXPECT_TRUE(ready != 0 && bound_port != 0U);

    char http_url[128];
    (void)snprintf(http_url, sizeof(http_url), "http://127.0.0.1:%u", (unsigned)bound_port);
    fci_remote_cas_opts_t hopts;
    memset(&hopts, 0, sizeof(hopts));
    hopts.url          = http_url;
    hopts.bearer_token = "cc-remote-test-token";
    hopts.timeout_ms   = 5000U;
    fci_remote_cas_t *rc_http = fci_remote_cas_open(&hopts, &err);
    EXPECT_TRUE(rc_http != NULL);

    fci_remote_cas_push_cc_action(rc_http, &cas_a, &base_key,
                                  out_keys, out_present, 2U,
                                  &stdout_key, &stderr_key);
    memset(got_present, 0, sizeof(got_present));
    hit = false;
    EXPECT_EQ_U64(fci_remote_cas_fetch_cc_action(rc_http, &cas_d, &base_key,
                                                 out_keys, 2U, out_opt,
                                                 &stdout_key, &stderr_key,
                                                 got_present, &hit), FCI_OK);
    EXPECT_TRUE(hit);
    EXPECT_TRUE(got_present[0]);
    EXPECT_TRUE(!got_present[1]);
    buf = NULL; len = 0U; bhit = false;
    EXPECT_EQ_U64(fci_cas_read_blob(&cas_d, &out_keys[0], 4096U, &buf, &len, &bhit, &err), FCI_OK);
    EXPECT_TRUE(bhit && buf != NULL && len == sizeof(k_obj) - 1U &&
                memcmp(buf, k_obj, len) == 0);
    free(buf);
    fci_remote_cas_close(rc_http);

#if defined(FCI_OS_WINDOWS)
    (void)WaitForSingleObject((HANDLE)th, 5000U);
    CloseHandle((HANDLE)th);
#else
    (void)pthread_join(th, NULL);
#endif
    EXPECT_EQ_U64(srv_arg.status, FCI_OK);

    /* 4. End-to-end `fci_ccache_exec` push -> cold local cache remote_hit on real compiler */
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') {
#if defined(FCI_OS_WINDOWS)
        cc = "gcc";
#else
        cc = "cc";
#endif
    }
    const char *probe_argv[2] = {cc, "--version"};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = probe_argv;
    pspec.argc = 2U;
    fci_proc_result_t pres;
    bool have_cc = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
    fci_proc_result_free(&pres);

    if (have_cc) {
        char cc_cas1[FCI_MAX_PATH], cc_cas2[FCI_MAX_PATH], cc_rem[FCI_MAX_PATH];
        char cc_rem_url[FCI_MAX_PATH + 16U], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(cc_cas1, sizeof(cc_cas1), root, "cc_cas1"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(cc_cas2, sizeof(cc_cas2), root, "cc_cas2"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(cc_rem,  sizeof(cc_rem),  root, "cc_rem"),  FCI_OK);
        EXPECT_EQ_U64(fci_path_join(src,     sizeof(src),     root, "rem_unit.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(obj,     sizeof(obj),     root, "rem_unit.o"), FCI_OK);
        (void)snprintf(cc_rem_url, sizeof(cc_rem_url), "file://%s", cc_rem);

        const char *c_src = "int fci_remote_ccache_fn(int x) { return x * 3 + 1; }\n";
        EXPECT_EQ_U64(fci_write_file_atomic(src, c_src, strlen(c_src), 0644U, &err), FCI_OK);

        const char *cc_argv[6] = {cc, "-O2", "-c", src, "-o", obj};
        fci_ccache_opts_t copts;
        memset(&copts, 0, sizeof(copts));
        copts.cache_dir  = cc_cas1;
        copts.remote_url = cc_rem_url;

        fci_ccache_stats_t st1, st2;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cc_argv, 6U, &st1, &err), FCI_OK);
        EXPECT_EQ_U64((uint64_t)st1.exit_code, 0U);
        EXPECT_TRUE(st1.cacheable && !st1.cache_hit && !st1.remote_hit);
        EXPECT_TRUE(fci_file_exists(obj));

        uint8_t *obj1 = NULL;
        size_t   obj1_len = 0U;
        EXPECT_EQ_U64(fci_read_file(obj, 1024U * 1024U, &obj1, &obj1_len, &err), FCI_OK);
        EXPECT_TRUE(obj1 != NULL && obj1_len > 0U);

        /* Cold local cache (cc_cas2) + same remote_url MUST hit remotely! */
        EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
        copts.cache_dir = cc_cas2;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cc_argv, 6U, &st2, &err), FCI_OK);
        EXPECT_EQ_U64((uint64_t)st2.exit_code, 0U);
        EXPECT_TRUE(st2.cacheable && st2.cache_hit && st2.remote_hit);
        EXPECT_TRUE(fci_file_exists(obj));

        uint8_t *obj2 = NULL;
        size_t   obj2_len = 0U;
        EXPECT_EQ_U64(fci_read_file(obj, 1024U * 1024U, &obj2, &obj2_len, &err), FCI_OK);
        EXPECT_EQ_U64(obj2_len, obj1_len);
        if (obj1 != NULL && obj2 != NULL && obj2_len == obj1_len) {
            EXPECT_TRUE(memcmp(obj1, obj2, obj1_len) == 0);
        }
        free(obj1);
        free(obj2);
    }

    (void)fci_remove_tree(root, NULL);
}
void test_remote_cas_blob_integrity_immutability_and_keepalive(void) {
    char root[FCI_MAX_PATH], srv_dir[FCI_MAX_PATH], cas_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_blobsec_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(srv_dir, sizeof(srv_dir), root, "srv"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_dir, sizeof(cas_dir), root, "cas"), FCI_OK);

    /* Part A: Server /blobs/<hex> BLAKE3 verification & immutability */
    uint16_t     bound_port = 0;
    volatile int ready      = 0;
    test_srv_arg_t srv_arg;
    memset(&srv_arg, 0, sizeof(srv_arg));
    srv_arg.opts.storage_dir    = srv_dir;
    srv_arg.opts.bind_host      = "127.0.0.1";
    srv_arg.opts.port           = 0U;
    srv_arg.opts.workers        = 2U;
    srv_arg.opts.max_mb         = 16U;
    srv_arg.opts.max_requests   = 7U;
    srv_arg.opts.bound_port_out = &bound_port;
    srv_arg.opts.ready_flag     = &ready;
    srv_arg.opts.quiet          = true;

#if defined(FCI_OS_WINDOWS)
    uintptr_t sth = _beginthreadex(NULL, 0U, test_http_srv_thread, &srv_arg, 0U, NULL);
    EXPECT_TRUE(sth != 0U);
#else
    pthread_t sth;
    EXPECT_EQ_U64((uint64_t)pthread_create(&sth, NULL, test_http_srv_thread, &srv_arg), 0U);
#endif
    for (uint32_t w = 0U; w < 400U && !ready; ++w) {
        test_sleep_ms(5U);
    }
    EXPECT_TRUE(ready != 0 && bound_port != 0U);

    const char *good_body = "immutable-content-addressed-blob-v1";
    const char *evil_body = "poisoned-blob-payload-wrong-digest!";
    fci_digest_t d_good, d_evil;
    char         h_good[65], h_evil[65];
    fci_blake3(good_body, strlen(good_body), &d_good);
    fci_blake3(evil_body, strlen(evil_body), &d_evil);
    fci_digest_to_hex(&d_good, h_good);
    fci_digest_to_hex(&d_evil, h_evil);

    char req[1024], resp[2048];
    size_t rlen = 0U;
    int rn = 0;

    /* 1. PUT /blobs/<h_good> with mismatched body and NO X-FastCi-Blake3 -> 400 */
    rn = snprintf(req, sizeof(req),
                  "PUT /blobs/%s HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                  "Content-Length: %llu\r\nConnection: close\r\n\r\n%s",
                  h_good, (unsigned long long)strlen(evil_body), evil_body);
    EXPECT_TRUE(rn > 0 && test_raw_http_exchange(bound_port, req, (size_t)rn,
                                                 resp, sizeof(resp), &rlen));
    EXPECT_EQ_U64((uint64_t)test_http_status(resp, rlen), 400U);

    /* 2. PUT /blobs/<h_good> with mismatched body + self-consistent header -> 400 */
    rn = snprintf(req, sizeof(req),
                  "PUT /blobs/%s HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                  "Content-Length: %llu\r\nX-FastCi-Blake3: %s\r\n"
                  "Connection: close\r\n\r\n%s",
                  h_good, (unsigned long long)strlen(evil_body), h_evil, evil_body);
    EXPECT_TRUE(rn > 0 && test_raw_http_exchange(bound_port, req, (size_t)rn,
                                                 resp, sizeof(resp), &rlen));
    EXPECT_EQ_U64((uint64_t)test_http_status(resp, rlen), 400U);

    /* 3. GET /blobs/<h_good> must still be 404 */
    rn = snprintf(req, sizeof(req),
                  "GET /blobs/%s HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                  "Connection: close\r\n\r\n", h_good);
    EXPECT_TRUE(rn > 0 && test_raw_http_exchange(bound_port, req, (size_t)rn,
                                                 resp, sizeof(resp), &rlen));
    EXPECT_EQ_U64((uint64_t)test_http_status(resp, rlen), 404U);

    /* 4. Valid PUT /blobs/<h_good> -> 201 */
    rn = snprintf(req, sizeof(req),
                  "PUT /blobs/%s HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                  "Content-Length: %llu\r\nConnection: close\r\n\r\n%s",
                  h_good, (unsigned long long)strlen(good_body), good_body);
    EXPECT_TRUE(rn > 0 && test_raw_http_exchange(bound_port, req, (size_t)rn,
                                                 resp, sizeof(resp), &rlen));
    EXPECT_EQ_U64((uint64_t)test_http_status(resp, rlen), 201U);

    /* 5. Duplicate identical PUT /blobs/<h_good> -> idempotent 201 */
    EXPECT_TRUE(test_raw_http_exchange(bound_port, req, (size_t)rn,
                                       resp, sizeof(resp), &rlen));
    EXPECT_EQ_U64((uint64_t)test_http_status(resp, rlen), 201U);

    /* 6. Poisoning overwrite attempt after valid blob exists -> 400 */
    rn = snprintf(req, sizeof(req),
                  "PUT /blobs/%s HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                  "Content-Length: %llu\r\nConnection: close\r\n\r\n%s",
                  h_good, (unsigned long long)strlen(evil_body), evil_body);
    EXPECT_TRUE(rn > 0 && test_raw_http_exchange(bound_port, req, (size_t)rn,
                                                 resp, sizeof(resp), &rlen));
    EXPECT_EQ_U64((uint64_t)test_http_status(resp, rlen), 400U);

    /* 7. GET /blobs/<h_good> still serves the exact original good_body */
    rn = snprintf(req, sizeof(req),
                  "GET /blobs/%s HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                  "Connection: close\r\n\r\n", h_good);
    EXPECT_TRUE(rn > 0 && test_raw_http_exchange(bound_port, req, (size_t)rn,
                                                 resp, sizeof(resp), &rlen));
    EXPECT_EQ_U64((uint64_t)test_http_status(resp, rlen), 200U);
    EXPECT_TRUE(rlen >= strlen(good_body) &&
                memcmp(resp + rlen - strlen(good_body), good_body, strlen(good_body)) == 0);

#if defined(FCI_OS_WINDOWS)
    (void)WaitForSingleObject((HANDLE)sth, 5000U);
    CloseHandle((HANDLE)sth);
#else
    (void)pthread_join(sth, NULL);
#endif

    /* Part B: Keep-alive client discards socket with trailing bytes past Content-Length */
#if defined(FCI_OS_WINDOWS)
    WSADATA wsa;
    EXPECT_EQ_U64((uint64_t)WSAStartup(MAKEWORD(2, 2), &wsa), 0U);
    SOCKET lfd = socket(AF_INET, SOCK_STREAM, 0);
    EXPECT_TRUE(lfd != INVALID_SOCKET);
    int alen = (int)sizeof(struct sockaddr_in);
#else
    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    EXPECT_TRUE(lfd >= 0);
    socklen_t alen = (socklen_t)sizeof(struct sockaddr_in);
#endif
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    EXPECT_EQ_U64((uint64_t)inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr), 1U);
    addr.sin_port   = 0;
    EXPECT_EQ_U64((uint64_t)bind(lfd, (struct sockaddr *)&addr, alen), 0U);
    EXPECT_EQ_U64((uint64_t)listen(lfd, 4), 0U);
    EXPECT_EQ_U64((uint64_t)getsockname(lfd, (struct sockaddr *)&addr, &alen), 0U);
    uint16_t ka_port = ntohs(addr.sin_port);

    const char *ka_b1 = "first-blob-before-trailing";
    const char *ka_b2 = "second-blob-on-fresh-socket";
    fci_digest_t d1, d2;
    fci_blake3(ka_b1, strlen(ka_b1), &d1);
    fci_blake3(ka_b2, strlen(ka_b2), &d2);

    ka_trailing_srv_t ka_srv;
    ka_srv.listen_fd      = lfd;
    ka_srv.body1          = ka_b1;
    ka_srv.body2          = ka_b2;
    ka_srv.accepted_count = 0U;
    fci_thread_t *kth = fci_thread_create(ka_trailing_srv_worker, &ka_srv);
    EXPECT_TRUE(kth != NULL);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cas_dir, 1U, &err), FCI_OK);

    char ka_url[64];
    (void)snprintf(ka_url, sizeof(ka_url), "http://127.0.0.1:%u", (unsigned)ka_port);
    fci_remote_cas_opts_t ropts;
    memset(&ropts, 0, sizeof(ropts));
    ropts.url        = ka_url;
    ropts.timeout_ms = 2000U;
    fci_remote_cas_t *rc = fci_remote_cas_open(&ropts, &err);
    EXPECT_TRUE(rc != NULL);
    if (rc != NULL) {
        bool hit1 = false, hit2 = false;
        EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc, &cas, &d1, &hit1), FCI_OK);
        EXPECT_TRUE(hit1);
        EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc, &cas, &d2, &hit2), FCI_OK);
        EXPECT_TRUE(hit2);
        fci_remote_cas_close(rc);
    }

    if (kth != NULL) fci_thread_join(kth);
#if defined(FCI_OS_WINDOWS)
    closesocket(lfd);
#else
    close(lfd);
#endif
    EXPECT_EQ_U64((uint64_t)ka_srv.accepted_count, 2U);

    /* Part C: Non-blocking timed connect() fails cleanly on closed loopback port */
    ropts.timeout_ms = 200U;
    fci_remote_cas_t *rc_closed = fci_remote_cas_open(&ropts, &err);
    EXPECT_TRUE(rc_closed != NULL);
    if (rc_closed != NULL) {
        EXPECT_TRUE(fci_remote_cas_ping(rc_closed, NULL, NULL, 0U) != FCI_OK);
        fci_remote_cas_close(rc_closed);
    }

    (void)fci_remove_tree(root, NULL);
}
void test_perf_bottlenecks_dag_cond_and_remote_pool(void) {
    /* 1. Portable fci_cond_timedwait timeout + early wakeup */
    fci_mutex_t *mu = fci_mutex_create();
    fci_cond_t  *cv = fci_cond_create();
    EXPECT_TRUE(mu != NULL && cv != NULL);
    if (mu != NULL && cv != NULL) {
        fci_mutex_lock(mu);
        bool woken = fci_cond_timedwait(cv, mu, 25U);
        fci_mutex_unlock(mu);
        EXPECT_TRUE(!woken);

        cond_wake_arg_t wa = {mu, cv, false};
        fci_thread_t *th = fci_thread_create(cond_wake_thread, &wa);
        EXPECT_TRUE(th != NULL);
        if (th != NULL) {
            uint64_t t0 = fci_now_ns();
            fci_mutex_lock(mu);
            while (!wa.ready) {
                (void)fci_cond_timedwait(cv, mu, 1000U);
            }
            bool got_ready = wa.ready;
            fci_mutex_unlock(mu);
            fci_thread_join(th);
            uint64_t elapsed_ms = (fci_now_ns() - t0) / 1000000ULL;
            EXPECT_TRUE(got_ready);
            EXPECT_TRUE(elapsed_ms < 800ULL);
        }
    }
    fci_cond_destroy(cv);
    fci_mutex_destroy(mu);

    /* 2. O(N) hash-set manifest DAG resolution (128 jobs + duplicate/unknown checks) */
    {
        size_t cap = 65536U;
        char  *buf = (char *)malloc(cap);
        EXPECT_TRUE(buf != NULL);
        if (buf != NULL) {
            size_t pos = 0U;
            pos += (size_t)snprintf(buf + pos, cap - pos,
                                    "{\"name\":\"dag128\",\"jobs\":[");
            for (unsigned i = 0U; i < 128U; ++i) {
                if (i == 0U) {
                    pos += (size_t)snprintf(buf + pos, cap - pos,
                                            "{\"id\":\"j%u\",\"cmd\":[\"true\"]}", i);
                } else {
                    pos += (size_t)snprintf(buf + pos, cap - pos,
                                            ",{\"id\":\"j%u\",\"needs\":[\"j%u\"],\"cmd\":[\"true\"]}",
                                            i, i - 1U);
                }
            }
            pos += (size_t)snprintf(buf + pos, cap - pos, "]}");

            fci_pipeline_t p;
            fci_err_t      err;
            fci_err_clear(&err);
            EXPECT_EQ_U64(fci_manifest_parse_mem(buf, pos, ".", &p, &err), FCI_OK);
            EXPECT_EQ_U64(p.job_count, 128U);
            EXPECT_TRUE(p.topo_order != NULL);
            if (p.job_count == 128U && p.topo_order != NULL) {
                EXPECT_EQ_U64(p.topo_order[0], 0U);
                EXPECT_EQ_U64(p.topo_order[127], 127U);
            }
            fci_pipeline_destroy(&p);

            const char *dup_json =
                "{\"name\":\"dup\",\"jobs\":["
                "{\"id\":\"a\",\"cmd\":[\"true\"]},"
                "{\"id\":\"a\",\"cmd\":[\"true\"]}]}";
            fci_err_clear(&err);
            EXPECT_EQ_U64(fci_manifest_parse_mem(dup_json, strlen(dup_json), ".", &p, &err),
                          FCI_ERR_PARSE);

            const char *unk_json =
                "{\"name\":\"unk\",\"jobs\":["
                "{\"id\":\"a\",\"needs\":[\"missing\"],\"cmd\":[\"true\"]}]}";
            fci_err_clear(&err);
            EXPECT_EQ_U64(fci_manifest_parse_mem(unk_json, strlen(unk_json), ".", &p, &err),
                          FCI_ERR_PARSE);
            free(buf);
        }
    }

    /* 3. Remote CAS fast /blobs/<hex> GET (no double disk read) + keep-alive pool */
    {
        char root[FCI_MAX_PATH], srv_dir[FCI_MAX_PATH], cas_a_dir[FCI_MAX_PATH], cas_b_dir[FCI_MAX_PATH];
        (void)snprintf(root, sizeof(root), ".fastci_t_rpool_%llu", (unsigned long long)fci_now_ns());
        EXPECT_EQ_U64(fci_path_join(srv_dir,   sizeof(srv_dir),   root, "srv"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(cas_a_dir, sizeof(cas_a_dir), root, "cas_a"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(cas_b_dir, sizeof(cas_b_dir), root, "cas_b"), FCI_OK);

        fci_err_t err;
        fci_err_clear(&err);
        fci_cas_t cas_a, cas_b;
        EXPECT_EQ_U64(fci_cas_open(&cas_a, cas_a_dir, 1U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_cas_open(&cas_b, cas_b_dir, 1U, &err), FCI_OK);

        uint16_t       bound_port = 0U;
        volatile int   ready      = 0;
        test_srv_arg_t srv_arg;
        memset(&srv_arg, 0, sizeof(srv_arg));
        srv_arg.opts.bind_host      = "127.0.0.1";
        srv_arg.opts.port           = 0U;
        srv_arg.opts.storage_dir    = srv_dir;
        srv_arg.opts.workers        = 4U;
        srv_arg.opts.max_requests   = 12U; /* 6 PUTs + 6 GETs */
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
        fci_remote_cas_opts_t ropts;
        memset(&ropts, 0, sizeof(ropts));
        ropts.url        = url;
        ropts.timeout_ms = 5000U;
        fci_remote_cas_t *rc = fci_remote_cas_open(&ropts, &err);
        EXPECT_TRUE(rc != NULL);

        fci_digest_t digs[6];
        char         payloads[6][64];
        for (int i = 0; i < 6; ++i) {
            int n = snprintf(payloads[i], sizeof(payloads[i]),
                             "fastci-blob-fastpath-payload-%d-abcdef0123456789", i);
            EXPECT_TRUE(n > 0);
            fci_blake3(payloads[i], (size_t)n, &digs[i]);
            EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas_a, &digs[i], payloads[i], (size_t)n, &err), FCI_OK);
            EXPECT_EQ_U64(fci_remote_cas_push_blob_checked(rc, &cas_a, &digs[i]), FCI_OK);
        }
        for (int i = 0; i < 6; ++i) {
            bool hit = false;
            EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc, &cas_b, &digs[i], &hit), FCI_OK);
            EXPECT_TRUE(hit);
            uint8_t *got = NULL;
            size_t   glen = 0U;
            bool     lhit = false;
            EXPECT_EQ_U64(fci_cas_read_blob(&cas_b, &digs[i], 4096U, &got, &glen, &lhit, &err), FCI_OK);
            EXPECT_TRUE(lhit && glen == strlen(payloads[i]) &&
                        memcmp(got, payloads[i], glen) == 0);
            free(got);
        }

        fci_remote_cas_stats_t st;
        fci_remote_cas_stats(rc, &st);
        EXPECT_EQ_U64(st.errors, 0U);
        EXPECT_EQ_U64(st.hits, 6U);
        fci_remote_cas_close(rc);

#if defined(FCI_OS_WINDOWS)
        (void)WaitForSingleObject((HANDLE)th, 5000U);
        CloseHandle((HANDLE)th);
#else
        (void)pthread_join(th, NULL);
#endif
        EXPECT_EQ_U64(srv_arg.status, FCI_OK);
        (void)fci_remove_tree(root, NULL);
    }
}
/* Remote CAS HTTP protocol v1 contract: fixed route grammar, Bearer auth,
 * strict framing/headers, protocol-version mismatch stays 404, and valid
 * header/body digest pairs are accepted and re-served. */
void test_v1_remote_protocol_contract(void) {
    char root[FCI_MAX_PATH], srv_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rproto_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(srv_dir, sizeof(srv_dir), root, "srv"), FCI_OK);

    uint16_t       bound_port = 0U;
    volatile int   ready      = 0;
    test_srv_arg_t srv_arg;
    memset(&srv_arg, 0, sizeof(srv_arg));
    srv_arg.opts.storage_dir    = srv_dir;
    srv_arg.opts.bind_host      = "127.0.0.1";
    srv_arg.opts.port           = 0U;
    srv_arg.opts.workers        = 2U;
    srv_arg.opts.bearer_token   = "contract-token-42";
    srv_arg.opts.max_requests   = 9U;
    srv_arg.opts.bound_port_out = &bound_port;
    srv_arg.opts.ready_flag     = &ready;
    srv_arg.opts.quiet          = true;

#if defined(FCI_OS_WINDOWS)
    uintptr_t sth = _beginthreadex(NULL, 0U, test_http_srv_thread, &srv_arg, 0U, NULL);
    EXPECT_TRUE(sth != 0U);
#else
    pthread_t sth;
    EXPECT_EQ_U64((uint64_t)pthread_create(&sth, NULL, test_http_srv_thread, &srv_arg), 0U);
#endif
    for (uint32_t w = 0U; w < 400U && !ready; ++w) {
        test_sleep_ms(5U);
    }
    EXPECT_TRUE(ready != 0 && bound_port != 0U);

    const char *body = "data";
    fci_digest_t d;
    char         hex_body[65];
    fci_blake3(body, 4U, &d);
    fci_digest_to_hex(&d, hex_body);
    char hex_key[65];
    memset(hex_key, 'a', 64U);
    hex_key[64] = '\0';
    char bad_hex[65];
    memset(bad_hex, 'g', 64U);
    bad_hex[64] = '\0';
    char zeros[65];
    memset(zeros, '0', 64U);
    zeros[64] = '\0';

    char req[2048], resp[4096];
    size_t rlen = 0U;
    bool   ok   = true;
    int    rn   = 0;

    /* 1. /healthz advertises service/version and requires no auth. */
    rn = snprintf(req, sizeof(req),
                  "GET /healthz HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                  "Connection: close\r\n\r\n");
    ok = ok && (rn > 0 && test_raw_http_exchange(bound_port, req, (size_t)rn, resp,
                                            sizeof(resp), &rlen));
    ok = ok && (test_http_status(resp, rlen) == 200 &&
           strstr(resp, "\"service\":\"fastci-remote-cas\"") != NULL &&
           strstr(resp, "\"version\":\"") != NULL);

    /* 2. Future/unknown protocol path prefix is rejected (404), not reinterpreted. */
    rn = snprintf(req, sizeof(req),
                  "GET /v2/cas/%s HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                  "Authorization: Bearer contract-token-42\r\n"
                  "Connection: close\r\n\r\n", hex_key);
    ok = ok && (rn > 0 && test_raw_http_exchange(bound_port, req, (size_t)rn, resp,
                                            sizeof(resp), &rlen));
    ok = ok && (test_http_status(resp, rlen) == 404);

    /* 3. Wrong Bearer token -> 401. */
    rn = snprintf(req, sizeof(req),
                  "PUT /cas/%s HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                  "Authorization: Bearer wrong-token\r\n"
                  "Content-Length: 4\r\nConnection: close\r\n\r\n%s",
                  hex_key, body);
    ok = ok && (rn > 0 && test_raw_http_exchange(bound_port, req, (size_t)rn, resp,
                                            sizeof(resp), &rlen));
    ok = ok && (test_http_status(resp, rlen) == 401);

    /* 4. PUT without Content-Length -> 411. */
    rn = snprintf(req, sizeof(req),
                  "PUT /cas/%s HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                  "Authorization: Bearer contract-token-42\r\n"
                  "Connection: close\r\n\r\n", hex_key);
    ok = ok && (rn > 0 && test_raw_http_exchange(bound_port, req, (size_t)rn, resp,
                                            sizeof(resp), &rlen));
    ok = ok && (test_http_status(resp, rlen) == 411);

    /* 5. X-FastCi-Blake3 wrong length -> 400. */
    char short_hex[64];
    memset(short_hex, 'a', 63U);
    short_hex[63] = '\0';
    rn = snprintf(req, sizeof(req),
                  "PUT /cas/%s HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                  "Authorization: Bearer contract-token-42\r\n"
                  "Content-Length: 4\r\n"
                  "X-FastCi-Blake3: %s\r\nConnection: close\r\n\r\n%s",
                  hex_key, short_hex, body);
    ok = ok && (rn > 0 && test_raw_http_exchange(bound_port, req, (size_t)rn, resp,
                                            sizeof(resp), &rlen));
    ok = ok && (test_http_status(resp, rlen) == 400);

    /* 6. X-FastCi-Blake3 non-hex 64 bytes -> 400. */
    rn = snprintf(req, sizeof(req),
                  "PUT /cas/%s HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                  "Authorization: Bearer contract-token-42\r\n"
                  "Content-Length: 4\r\n"
                  "X-FastCi-Blake3: %s\r\nConnection: close\r\n\r\n%s",
                  hex_key, bad_hex, body);
    ok = ok && (rn > 0 && test_raw_http_exchange(bound_port, req, (size_t)rn, resp,
                                            sizeof(resp), &rlen));
    ok = ok && (test_http_status(resp, rlen) == 400);

    /* 7. X-FastCi-Blake3 mismatch -> 400 and nothing stored. */
    rn = snprintf(req, sizeof(req),
                  "PUT /cas/%s HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                  "Authorization: Bearer contract-token-42\r\n"
                  "Content-Length: 4\r\n"
                  "X-FastCi-Blake3: %s\r\nConnection: close\r\n\r\n%s",
                  hex_key, zeros, body);
    ok = ok && (rn > 0 && test_raw_http_exchange(bound_port, req, (size_t)rn, resp,
                                            sizeof(resp), &rlen));
    ok = ok && (test_http_status(resp, rlen) == 400);

    /* 8. Valid PUT with matching X-FastCi-Blake3 -> 201. */
    rn = snprintf(req, sizeof(req),
                  "PUT /cas/%s HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                  "Authorization: Bearer contract-token-42\r\n"
                  "Content-Length: 4\r\n"
                  "X-FastCi-Blake3: %s\r\nConnection: close\r\n\r\n%s",
                  hex_body, hex_body, body);
    ok = ok && (rn > 0 && test_raw_http_exchange(bound_port, req, (size_t)rn, resp,
                                            sizeof(resp), &rlen));
    ok = ok && (test_http_status(resp, rlen) == 201);

    /* 9. GET returns stored bytes and the X-FastCi-Blake3 digest header. */
    rn = snprintf(req, sizeof(req),
                  "GET /cas/%s HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                  "Authorization: Bearer contract-token-42\r\n"
                  "Connection: close\r\n\r\n", hex_body);
    ok = ok && (rn > 0 && test_raw_http_exchange(bound_port, req, (size_t)rn, resp,
                                            sizeof(resp), &rlen));
    char bhdr[128];
    (void)snprintf(bhdr, sizeof(bhdr), "X-FastCi-Blake3: %s", hex_body);
    ok = ok && (test_http_status(resp, rlen) == 200 && strstr(resp, bhdr) != NULL &&
           rlen >= 4U && memcmp(resp + rlen - 4U, body, 4U) == 0);

#if defined(FCI_OS_WINDOWS)
    (void)WaitForSingleObject((HANDLE)sth, 5000U);
    CloseHandle((HANDLE)sth);
#else
    (void)pthread_join(sth, NULL);
#endif
    if (!ok) {
        fprintf(stderr, "remote protocol contract mismatch failed\n");
    }
    EXPECT_TRUE(ok);
    EXPECT_EQ_U64(srv_arg.status, FCI_OK);
    (void)fci_remove_tree(root, NULL);
}
void test_remote_backend_redis_mock(void) {
    test_env_slot_t envs[5];
    envs[0].name = "FASTCI_REMOTE_CACHE";
    envs[1].name = "FASTCI_REMOTE_URL";
    envs[2].name = "FASTCI_REMOTE_TOKEN";
    envs[3].name = "FASTCI_REDIS_PASSWORD";
    envs[4].name = "FASTCI_REDIS_USERNAME";
    test_env_save_all(envs, 5U);
    test_env_set_var("FASTCI_REMOTE_CACHE", NULL);
    test_env_set_var("FASTCI_REMOTE_URL", NULL);
    test_env_set_var("FASTCI_REMOTE_TOKEN", NULL);
    test_env_set_var("FASTCI_REDIS_PASSWORD", NULL);
    test_env_set_var("FASTCI_REDIS_USERNAME", NULL);

    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rbredis_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    test_rb_redis_t *srv = (test_rb_redis_t *)calloc(1U, sizeof(test_rb_redis_t));
    EXPECT_TRUE(srv != NULL);
    (void)snprintf(srv->require_user, sizeof(srv->require_user), "alice");
    (void)snprintf(srv->require_pass, sizeof(srv->require_pass), "p@ss");
    srv->require_auth = true;
    (void)snprintf(srv->expected_prefix, sizeof(srv->expected_prefix), "fastci/cache");

    uint16_t port = 0U;
    EXPECT_TRUE(test_rb_listener_open(&srv->listen_sock, &port));
    fci_thread_t *th = fci_thread_create(test_rb_redis_thread, srv);
    EXPECT_TRUE(th != NULL);
    for (uint32_t w = 0U; w < 400U && !srv->ready; ++w) test_sleep_ms(5U);
    EXPECT_TRUE(srv->ready != 0);

    char url[256];
    (void)snprintf(url, sizeof(url), "redis://alice:p%%40ss@127.0.0.1:%u/fastci/cache",
                   (unsigned)port);
    fci_err_t err;
    fci_err_clear(&err);
    fci_remote_backend_opts_t bo;
    memset(&bo, 0, sizeof(bo));
    bo.timeout_ms = 2500U;
    fci_remote_backend_t *be = NULL;
    EXPECT_EQ_U64(fci_remote_backend_open(url, &bo, &be, &err), FCI_OK);
    EXPECT_TRUE(be != NULL);
    EXPECT_EQ_U64(fci_remote_backend_scheme(be), FCI_REMOTE_REDIS);
    EXPECT_STREQ(fci_remote_backend_name(be), "redis");

    uint64_t rtt = 0U;
    char     detail[256];
    EXPECT_EQ_U64(fci_remote_backend_ping(be, &rtt, detail, sizeof(detail)), FCI_OK);
    EXPECT_TRUE(strstr(detail, "PONG") != NULL);

    char src[FCI_MAX_PATH], dst[FCI_MAX_PATH], dst_missing[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "payload.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dst, sizeof(dst), root, "get.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dst_missing, sizeof(dst_missing), root, "none.bin"), FCI_OK);
    size_t plen = 4097U;
    uint8_t *pdata = (uint8_t *)malloc(plen);
    EXPECT_TRUE(pdata != NULL);
    (void)test_rb_fill_payload(pdata, plen, 0x1234U);
    EXPECT_EQ_U64(fci_write_file_atomic(src, pdata, plen, 0644U, &err), FCI_OK);
    fci_digest_t dig;
    fci_blake3(pdata, plen, &dig);
    char b3hex[65];
    fci_digest_to_hex(&dig, b3hex);
    char hex[65];
    memset(hex, 'a', 64U);
    hex[64] = '\0';

    fci_remote_object_t o;
    memset(&o, 0, sizeof(o));
    o.kind         = "blobs";
    o.hex          = hex;
    o.ext          = ".blob";
    o.src_path     = src;
    o.dest_path    = dst;
    o.content_type = "application/octet-stream";
    o.blake3_hex   = b3hex;
    o.max_bytes    = 1024U * 1024U;
    uint64_t sent = 0U;
    EXPECT_TRUE(fci_remote_backend_put(be, &o, &sent));
    EXPECT_EQ_U64(sent, plen);
    bool has = false;
    EXPECT_EQ_U64(fci_remote_backend_exists(be, &o, &has), FCI_OK);
    EXPECT_TRUE(has);
    fci_remote_object_result_t ores;
    bool werr = false;
    EXPECT_TRUE(fci_remote_backend_get(be, &o, &ores, &werr));
    EXPECT_TRUE(!werr);
    EXPECT_EQ_U64(ores.bytes, plen);
    uint8_t *got = NULL;
    size_t   glen = 0U;
    EXPECT_EQ_U64(fci_read_file(dst, plen + 1U, &got, &glen, &err), FCI_OK);
    EXPECT_EQ_U64(glen, plen);
    EXPECT_TRUE(memcmp(got, pdata, plen) == 0);
    free(got);
    bool removed = false;
    EXPECT_EQ_U64(fci_remote_backend_remove(be, &o, &removed), FCI_OK);
    EXPECT_TRUE(removed);
    EXPECT_EQ_U64(fci_remote_backend_exists(be, &o, &has), FCI_OK);
    EXPECT_TRUE(!has);
    o.dest_path = dst_missing;
    werr = true;
    EXPECT_TRUE(!fci_remote_backend_get(be, &o, &ores, &werr));
    EXPECT_TRUE(!werr);
    EXPECT_TRUE(!fci_file_exists(dst_missing));
    removed = true;
    EXPECT_EQ_U64(fci_remote_backend_remove(be, &o, &removed), FCI_OK);
    EXPECT_TRUE(!removed);
    fci_remote_backend_close(be);

    /* Read-only handle keeps reads working and rejects mutations. */
    fci_remote_backend_opts_t ropts = bo;
    ropts.read_only = true;
    fci_remote_backend_t *be_ro = NULL;
    EXPECT_EQ_U64(fci_remote_backend_open(url, &ropts, &be_ro, &err), FCI_OK);
    EXPECT_TRUE(!fci_remote_backend_put(be_ro, &o, &sent));
    EXPECT_EQ_U64(fci_remote_backend_remove(be_ro, &o, &removed), FCI_ERR_UNSUP);
    fci_remote_backend_close(be_ro);

    /* Wrong credentials fail auth cleanly (no silent unauthenticated access). */
    char badurl[256];
    (void)snprintf(badurl, sizeof(badurl),
                   "redis://alice:wrong@127.0.0.1:%u/fastci/cache", (unsigned)port);
    fci_remote_backend_t *be_bad = NULL;
    EXPECT_EQ_U64(fci_remote_backend_open(badurl, &bo, &be_bad, &err), FCI_OK);
    werr = false;
    o.dest_path = dst_missing;
    EXPECT_TRUE(!fci_remote_backend_get(be_bad, &o, &ores, &werr));
    EXPECT_TRUE(werr);
    EXPECT_TRUE(fci_remote_backend_ping(be_bad, &rtt, detail, sizeof(detail)) != FCI_OK);
    fci_remote_backend_close(be_bad);

    /* No credentials against an auth-required server -> NOAUTH error. */
    char nourl[256];
    (void)snprintf(nourl, sizeof(nourl), "redis://127.0.0.1:%u/fastci/cache", (unsigned)port);
    fci_remote_backend_t *be_noauth = NULL;
    EXPECT_EQ_U64(fci_remote_backend_open(nourl, &bo, &be_noauth, &err), FCI_OK);
    EXPECT_TRUE(fci_remote_backend_ping(be_noauth, &rtt, detail, sizeof(detail)) != FCI_OK);
    fci_remote_backend_close(be_noauth);

    /* Environment password fallback when the URL has no userinfo. */
    test_env_set_var("FASTCI_REDIS_USERNAME", "alice");
    test_env_set_var("FASTCI_REDIS_PASSWORD", "p@ss");
    fci_remote_backend_t *be_env = NULL;
    EXPECT_EQ_U64(fci_remote_backend_open(nourl, &bo, &be_env, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remote_backend_ping(be_env, &rtt, detail, sizeof(detail)), FCI_OK);
    fci_remote_backend_close(be_env);
    test_env_set_var("FASTCI_REDIS_PASSWORD", NULL);
    test_env_set_var("FASTCI_REDIS_USERNAME", NULL);

    /* End-to-end Remote CAS blob push/pull through the Redis adapter. */
    char cas_src_dir[FCI_MAX_PATH], cas_dst_dir[FCI_MAX_PATH], cas_act_dir[FCI_MAX_PATH];
    char ws_dir[FCI_MAX_PATH], art_path[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(cas_src_dir, sizeof(cas_src_dir), root, "cas_src"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_dst_dir, sizeof(cas_dst_dir), root, "cas_dst"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_act_dir, sizeof(cas_act_dir), root, "cas_act"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws_dir, sizeof(ws_dir), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(art_path, sizeof(art_path), ws_dir, "out/app.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(ws_dir, &err), FCI_OK);
    char out_dir[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(out_dir, sizeof(out_dir), ws_dir, "out"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(out_dir, &err), FCI_OK);
    const char *art_payload = "redis-remote-action-output-payload-0123456789";
    EXPECT_EQ_U64(fci_write_file_atomic(art_path, art_payload, strlen(art_payload), 0644U, &err),
                  FCI_OK);

    fci_cas_t cas_src, cas_dst, cas_act;
    EXPECT_EQ_U64(fci_cas_open(&cas_src, cas_src_dir, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_open(&cas_dst, cas_dst_dir, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_open(&cas_act, cas_act_dir, 1U, &err), FCI_OK);

    fci_remote_cas_opts_t ro;
    memset(&ro, 0, sizeof(ro));
    ro.url        = url;
    ro.timeout_ms = 3000U;
    fci_remote_cas_t *rc = fci_remote_cas_open(&ro, &err);
    EXPECT_TRUE(rc != NULL);
    EXPECT_EQ_U64(fci_remote_cas_scheme(rc), FCI_REMOTE_REDIS);

    fci_digest_t blob_key;
    fci_blake3(pdata, plen, &blob_key);
    char blob_hex[65];
    fci_digest_to_hex(&blob_key, blob_hex);
    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas_src, &blob_key, pdata, plen, &err), FCI_OK);
    fci_remote_cas_stats_t st_before, st_after;
    fci_remote_cas_stats(rc, &st_before);
    EXPECT_EQ_U64(fci_remote_cas_push_blob_checked(rc, &cas_src, &blob_key), FCI_OK);
    bool hit = false;
    EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc, &cas_dst, &blob_key, &hit), FCI_OK);
    EXPECT_TRUE(hit);
    fci_remote_cas_stats(rc, &st_after);
    EXPECT_TRUE(st_after.uploads > st_before.uploads);
    EXPECT_TRUE(st_after.hits > st_before.hits);
    EXPECT_TRUE(st_after.verified_downloads > st_before.verified_downloads);
    EXPECT_TRUE(st_after.bytes_rx > st_before.bytes_rx);
    uint8_t *back = NULL;
    size_t   back_len = 0U;
    hit = false;
    EXPECT_EQ_U64(fci_cas_read_blob(&cas_dst, &blob_key, plen + 1U, &back, &back_len, &hit, &err),
                  FCI_OK);
    EXPECT_TRUE(hit && back_len == plen && back != NULL && memcmp(back, pdata, plen) == 0);
    free(back);

    /* Clean miss (Redis nil) must not count as an error. */
    fci_digest_t miss_key;
    fci_blake3("redis-missing-key", 18U, &miss_key);
    fci_remote_cas_stats(rc, &st_before);
    hit = true;
    EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc, &cas_dst, &miss_key, &hit), FCI_OK);
    EXPECT_TRUE(!hit);
    fci_remote_cas_stats(rc, &st_after);
    EXPECT_EQ_U64(st_after.errors, st_before.errors);
    EXPECT_TRUE(st_after.misses > st_before.misses);

    /* Poisoned remote bytes under the same key must fail BLAKE3 verification. */
    {
        char poison_path[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(poison_path, sizeof(poison_path), root, "poison.bin"),
                      FCI_OK);
        const char *poison = "poisoned-redis-payload";
        EXPECT_EQ_U64(fci_write_file_atomic(poison_path, poison, strlen(poison), 0644U, &err),
                      FCI_OK);
        fci_remote_object_t po;
        memset(&po, 0, sizeof(po));
        po.kind      = "blobs";
        po.hex       = blob_hex;
        po.ext       = ".blob";
        po.src_path  = poison_path;
        po.max_bytes = 1024U * 1024U;
        fci_remote_backend_t *be_poison = NULL;
        EXPECT_EQ_U64(fci_remote_backend_open(url, &bo, &be_poison, &err), FCI_OK);
        uint64_t psent = 0U;
        EXPECT_TRUE(fci_remote_backend_put(be_poison, &po, &psent));
        fci_remote_backend_close(be_poison);
        fci_remote_cas_stats(rc, &st_before);
        hit = true;
        EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc, &cas_dst, &blob_key, &hit), FCI_OK);
        EXPECT_TRUE(!hit);
        fci_remote_cas_stats(rc, &st_after);
        EXPECT_TRUE(st_after.errors > st_before.errors);
    }

    /* Action manifest + archive push/pull end-to-end. */
    fci_digest_t action_key;
    fci_blake3("redis-remote-action-key", 24U, &action_key);
    const char *outs[1] = {"out/app.bin"};
    EXPECT_EQ_U64(fci_cas_put(&cas_src, &action_key, "redis-job", ws_dir, outs, 1U, 0,
                              50000ULL, "ok", 2U, "", 0U, NULL, &err),
                  FCI_OK);
    fci_remote_cas_push_action(rc, &cas_src, &action_key);
    hit = false;
    EXPECT_EQ_U64(fci_remote_cas_fetch_action(rc, &cas_act, &action_key, &hit), FCI_OK);
    EXPECT_TRUE(hit);
    fci_cas_restore_t rest;
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas_act, &action_key, ws_dir, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit && rest.unpacked_files == 1U);
    fci_cas_restore_free(&rest);
    uint8_t *art_got = NULL;
    size_t   art_len = 0U;
    EXPECT_EQ_U64(fci_read_file(art_path, 4096U, &art_got, &art_len, &err), FCI_OK);
    EXPECT_EQ_U64(art_len, strlen(art_payload));
    EXPECT_TRUE(memcmp(art_got, art_payload, art_len) == 0);
    free(art_got);

    /* CLI/config integration: FASTCI_REMOTE_URL alias + doctor reaches Redis backend. */
    char cache_dir[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(cache_dir, sizeof(cache_dir), root, "doctor_cache"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cache_dir, &err), FCI_OK);
    test_env_set_var("FASTCI_REMOTE_CACHE", NULL);
    test_env_set_var("FASTCI_REMOTE_URL", url);
    test_env_set_var("FASTCI_REMOTE_TOKEN", NULL);
    {
        const char *argv[5] = {FASTCI_TEST_BIN, "doctor", "--cache-dir", cache_dir, "--json"};
        fci_proc_spec_t spec;
        memset(&spec, 0, sizeof(spec));
        spec.argv             = argv;
        spec.argc             = 5U;
        spec.timeout_ms       = 30000U;
        spec.max_output_bytes = 65536U;
        fci_proc_result_t pres;
        memset(&pres, 0, sizeof(pres));
        EXPECT_EQ_U64(fci_proc_run(&spec, &pres, &err), FCI_OK);
        EXPECT_EQ_U64((uint64_t)pres.exit_code, 0U);
        EXPECT_TRUE(pres.stdout_buf != NULL &&
                    strstr(pres.stdout_buf, "\"reachable\"") != NULL &&
                    strstr(pres.stdout_buf, "true") != NULL);
        fci_proc_result_free(&pres);
    }
    test_env_set_var("FASTCI_REMOTE_URL", NULL);

    /* Server error responses surface as stats.errors/miss (not hits). */
    srv->error_mode = 1;
    fci_remote_cas_stats(rc, &st_before);
    EXPECT_TRUE(fci_remote_cas_push_blob_checked(rc, &cas_src, &blob_key) != FCI_OK);
    EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc, &cas_dst, &miss_key, &hit), FCI_OK);
    EXPECT_TRUE(!hit);
    EXPECT_TRUE(fci_remote_cas_ping(rc, &rtt, detail, sizeof(detail)) != FCI_OK);
    fci_remote_cas_stats(rc, &st_after);
    EXPECT_TRUE(st_after.errors > st_before.errors);
    srv->error_mode = 0;
    fci_remote_cas_close(rc);

    /* Oversize bulk-string header is rejected before allocating/reading the body. */
    fci_remote_backend_t *be2 = NULL;
    EXPECT_EQ_U64(fci_remote_backend_open(url, &bo, &be2, &err), FCI_OK);
    o.dest_path = dst_missing;
    o.max_bytes = 128U;
    srv->oversize_len = 4096U;
    srv->oversize_once = 1;
    werr = false;
    uint64_t t0 = fci_now_ns();
    EXPECT_TRUE(!fci_remote_backend_get(be2, &o, &ores, &werr));
    uint64_t elapsed_ms = (fci_now_ns() - t0) / 1000000ULL;
    EXPECT_TRUE(werr);
    EXPECT_TRUE(!fci_file_exists(dst_missing));
    EXPECT_TRUE(elapsed_ms < 1500ULL);
    fci_remote_backend_close(be2);

    /* Server that accepts but never replies: absolute deadline expires deterministically. */
    fci_remote_backend_opts_t topts = bo;
    topts.timeout_ms = 200U;
    fci_remote_backend_t *be_to = NULL;
    EXPECT_EQ_U64(fci_remote_backend_open(url, &topts, &be_to, &err), FCI_OK);
    srv->hang_once = 1;
    t0 = fci_now_ns();
    fci_status_t tst = fci_remote_backend_ping(be_to, &rtt, detail, sizeof(detail));
    elapsed_ms = (fci_now_ns() - t0) / 1000000ULL;
    EXPECT_TRUE(tst != FCI_OK);
    EXPECT_TRUE(elapsed_ms >= 100ULL && elapsed_ms < 2000ULL);
    fci_remote_backend_close(be_to);

    srv->stop = 1;
    fci_thread_join(th);
    fci_sock_close(srv->listen_sock);

    EXPECT_EQ_U64(srv->bad_prefix, 0U);
    EXPECT_TRUE(srv->auth_failures >= 1);
    EXPECT_TRUE(srv->pings >= 1);
    EXPECT_TRUE(srv->gets >= 1);
    EXPECT_TRUE(srv->sets >= 1);
    EXPECT_TRUE(srv->exists_cmds >= 1);
    EXPECT_TRUE(srv->del_cmds >= 1);
    bool saw_blob_key = false;
    bool saw_ac_key   = false;
    bool saw_cas_key  = false;
    bool saw_exact    = false;
    char expect_blob[256];
    (void)snprintf(expect_blob, sizeof(expect_blob), "fastci/cache/blobs/%s", blob_hex);
    for (int i = 0; i < srv->key_count && i < 64; ++i) {
        if (strstr(srv->keys[i], "fastci/cache/blobs/") != NULL) saw_blob_key = true;
        if (strstr(srv->keys[i], "fastci/cache/ac/") != NULL) saw_ac_key = true;
        if (strstr(srv->keys[i], "fastci/cache/cas/") != NULL) saw_cas_key = true;
        if (strcmp(srv->keys[i], expect_blob) == 0) saw_exact = true;
    }
    EXPECT_TRUE(saw_blob_key && saw_ac_key && saw_cas_key && saw_exact);

    free(pdata);
    free(srv);
    (void)fci_remove_tree(root, NULL);
    test_env_restore_all(envs, 5U);
}
void test_remote_backend_s3_mock(void) {
    test_env_slot_t envs[2];
    envs[0].name = "FASTCI_REMOTE_TOKEN";
    envs[1].name = "FASTCI_S3_ENDPOINT";
    test_env_save_all(envs, 2U);
    test_env_set_var("FASTCI_REMOTE_TOKEN", NULL);
    test_env_set_var("FASTCI_S3_ENDPOINT", NULL);

    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rbs3_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    test_rb_s3_t *srv = (test_rb_s3_t *)calloc(1U, sizeof(test_rb_s3_t));
    EXPECT_TRUE(srv != NULL);
    (void)snprintf(srv->require_token, sizeof(srv->require_token), "s3-secret");
    uint16_t port = 0U;
    EXPECT_TRUE(test_rb_listener_open(&srv->listen_sock, &port));
    fci_thread_t *th = fci_thread_create(test_rb_s3_thread, srv);
    EXPECT_TRUE(th != NULL);
    for (uint32_t w = 0U; w < 400U && !srv->ready; ++w) test_sleep_ms(5U);
    EXPECT_TRUE(srv->ready != 0);

    char url[320];
    (void)snprintf(url, sizeof(url),
                   "s3://test-bucket/fastci/cache?endpoint=http://127.0.0.1:%u&region=us-east-1",
                   (unsigned)port);
    fci_err_t err;
    fci_err_clear(&err);
    fci_remote_backend_opts_t bo;
    memset(&bo, 0, sizeof(bo));
    bo.bearer_token = "s3-secret";
    bo.timeout_ms   = 2500U;
    fci_remote_backend_t *be = NULL;
    EXPECT_EQ_U64(fci_remote_backend_open(url, &bo, &be, &err), FCI_OK);
    EXPECT_TRUE(be != NULL);
    EXPECT_EQ_U64(fci_remote_backend_scheme(be), FCI_REMOTE_S3);
    EXPECT_STREQ(fci_remote_backend_name(be), "s3");

    uint64_t rtt = 0U;
    char     detail[256];
    EXPECT_EQ_U64(fci_remote_backend_ping(be, &rtt, detail, sizeof(detail)), FCI_OK);
    EXPECT_TRUE(strstr(detail, "S3 gateway HTTP 200") != NULL);

    char src[FCI_MAX_PATH], dst[FCI_MAX_PATH], dst_missing[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "payload.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dst, sizeof(dst), root, "get.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dst_missing, sizeof(dst_missing), root, "none.bin"), FCI_OK);
    size_t plen = 6001U;
    uint8_t *pdata = (uint8_t *)malloc(plen);
    EXPECT_TRUE(pdata != NULL);
    (void)test_rb_fill_payload(pdata, plen, 0xBEEFU);
    EXPECT_EQ_U64(fci_write_file_atomic(src, pdata, plen, 0644U, &err), FCI_OK);
    fci_digest_t dig;
    fci_blake3(pdata, plen, &dig);
    char b3hex[65];
    fci_digest_to_hex(&dig, b3hex);
    char hex[65];
    memset(hex, 'b', 64U);
    hex[64] = '\0';

    fci_remote_object_t o;
    memset(&o, 0, sizeof(o));
    o.kind         = "blobs";
    o.hex          = hex;
    o.ext          = ".blob";
    o.src_path     = src;
    o.dest_path    = dst;
    o.content_type = "application/octet-stream";
    o.blake3_hex   = b3hex;
    o.max_bytes    = 1024U * 1024U;
    uint64_t sent = 0U;
    EXPECT_TRUE(fci_remote_backend_put(be, &o, &sent));
    EXPECT_EQ_U64(sent, plen);
    bool has = false;
    EXPECT_EQ_U64(fci_remote_backend_exists(be, &o, &has), FCI_OK);
    EXPECT_TRUE(has);
    fci_remote_object_result_t ores;
    bool werr = false;
    EXPECT_TRUE(fci_remote_backend_get(be, &o, &ores, &werr));
    EXPECT_TRUE(!werr);
    EXPECT_EQ_U64(ores.bytes, plen);
    EXPECT_STREQ(ores.blake3_hex, b3hex);
    uint8_t *got = NULL;
    size_t   glen = 0U;
    EXPECT_EQ_U64(fci_read_file(dst, plen + 1U, &got, &glen, &err), FCI_OK);
    EXPECT_EQ_U64(glen, plen);
    EXPECT_TRUE(memcmp(got, pdata, plen) == 0);
    free(got);
    bool removed = false;
    EXPECT_EQ_U64(fci_remote_backend_remove(be, &o, &removed), FCI_OK);
    EXPECT_TRUE(removed);
    EXPECT_EQ_U64(fci_remote_backend_exists(be, &o, &has), FCI_OK);
    EXPECT_TRUE(!has);
    o.dest_path = dst_missing;
    werr = true;
    EXPECT_TRUE(!fci_remote_backend_get(be, &o, &ores, &werr));
    EXPECT_TRUE(!werr);
    EXPECT_TRUE(!fci_file_exists(dst_missing));
    removed = true;
    EXPECT_EQ_U64(fci_remote_backend_remove(be, &o, &removed), FCI_OK);
    EXPECT_TRUE(!removed);
    fci_remote_backend_close(be);

    /* Read-only rejects PUT/DELETE while allowing reads. */
    fci_remote_backend_opts_t rook = bo;
    rook.read_only = true;
    fci_remote_backend_t *be_ro = NULL;
    EXPECT_EQ_U64(fci_remote_backend_open(url, &rook, &be_ro, &err), FCI_OK);
    EXPECT_TRUE(!fci_remote_backend_put(be_ro, &o, &sent));
    EXPECT_EQ_U64(fci_remote_backend_remove(be_ro, &o, &removed), FCI_ERR_UNSUP);
    fci_remote_backend_close(be_ro);

    /* Wrong token -> 403 errors. */
    fci_remote_backend_opts_t badopts = bo;
    badopts.bearer_token = "wrong-token";
    fci_remote_backend_t *be_bad = NULL;
    EXPECT_EQ_U64(fci_remote_backend_open(url, &badopts, &be_bad, &err), FCI_OK);
    EXPECT_TRUE(fci_remote_backend_ping(be_bad, &rtt, detail, sizeof(detail)) != FCI_OK);
    EXPECT_TRUE(strstr(detail, "403") != NULL);
    werr = false;
    o.dest_path = dst_missing;
    EXPECT_TRUE(!fci_remote_backend_get(be_bad, &o, &ores, &werr));
    EXPECT_TRUE(werr);
    fci_remote_backend_close(be_bad);

    /* End-to-end Remote CAS blob + action push/pull through the S3 gateway adapter. */
    char cas_src_dir[FCI_MAX_PATH], cas_dst_dir[FCI_MAX_PATH], cas_act_dir[FCI_MAX_PATH];
    char ws_dir[FCI_MAX_PATH], out_dir[FCI_MAX_PATH], art_path[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(cas_src_dir, sizeof(cas_src_dir), root, "cas_src"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_dst_dir, sizeof(cas_dst_dir), root, "cas_dst"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cas_act_dir, sizeof(cas_act_dir), root, "cas_act"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws_dir, sizeof(ws_dir), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_dir, sizeof(out_dir), ws_dir, "out"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(art_path, sizeof(art_path), out_dir, "app.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(out_dir, &err), FCI_OK);
    const char *art_payload = "s3-remote-action-output-payload-0123456789";
    EXPECT_EQ_U64(fci_write_file_atomic(art_path, art_payload, strlen(art_payload), 0644U, &err),
                  FCI_OK);

    fci_cas_t cas_src, cas_dst, cas_act;
    EXPECT_EQ_U64(fci_cas_open(&cas_src, cas_src_dir, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_open(&cas_dst, cas_dst_dir, 1U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_open(&cas_act, cas_act_dir, 1U, &err), FCI_OK);

    fci_remote_cas_opts_t ro;
    memset(&ro, 0, sizeof(ro));
    ro.url          = url;
    ro.bearer_token = "s3-secret";
    ro.timeout_ms   = 3000U;
    fci_remote_cas_t *rc = fci_remote_cas_open(&ro, &err);
    EXPECT_TRUE(rc != NULL);
    EXPECT_EQ_U64(fci_remote_cas_scheme(rc), FCI_REMOTE_S3);

    fci_digest_t blob_key;
    fci_blake3(pdata, plen, &blob_key);
    char blob_hex[65];
    fci_digest_to_hex(&blob_key, blob_hex);
    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas_src, &blob_key, pdata, plen, &err), FCI_OK);
    fci_remote_cas_stats_t st_before, st_after;
    fci_remote_cas_stats(rc, &st_before);
    EXPECT_EQ_U64(fci_remote_cas_push_blob_checked(rc, &cas_src, &blob_key), FCI_OK);
    bool hit = false;
    EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc, &cas_dst, &blob_key, &hit), FCI_OK);
    EXPECT_TRUE(hit);
    fci_remote_cas_stats(rc, &st_after);
    EXPECT_TRUE(st_after.uploads > st_before.uploads);
    EXPECT_TRUE(st_after.hits > st_before.hits);
    EXPECT_TRUE(st_after.bytes_rx > st_before.bytes_rx);
    uint8_t *back = NULL;
    size_t   back_len = 0U;
    hit = false;
    EXPECT_EQ_U64(fci_cas_read_blob(&cas_dst, &blob_key, plen + 1U, &back, &back_len, &hit, &err),
                  FCI_OK);
    EXPECT_TRUE(hit && back_len == plen && back != NULL && memcmp(back, pdata, plen) == 0);
    free(back);

    fci_digest_t miss_key;
    fci_blake3("s3-missing-key", 13U, &miss_key);
    fci_remote_cas_stats(rc, &st_before);
    hit = true;
    EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc, &cas_dst, &miss_key, &hit), FCI_OK);
    EXPECT_TRUE(!hit);
    fci_remote_cas_stats(rc, &st_after);
    EXPECT_EQ_U64(st_after.errors, st_before.errors);
    EXPECT_TRUE(st_after.misses > st_before.misses);

    /* Poisoned remote bytes under the same key must fail BLAKE3 verification. */
    {
        char poison_path[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(poison_path, sizeof(poison_path), root, "poison.bin"),
                      FCI_OK);
        const char *poison = "poisoned-s3-payload";
        EXPECT_EQ_U64(fci_write_file_atomic(poison_path, poison, strlen(poison), 0644U, &err),
                      FCI_OK);
        fci_remote_object_t po;
        memset(&po, 0, sizeof(po));
        po.kind      = "blobs";
        po.hex       = blob_hex;
        po.ext       = ".blob";
        po.src_path  = poison_path;
        po.max_bytes = 1024U * 1024U;
        fci_remote_backend_t *be_poison = NULL;
        EXPECT_EQ_U64(fci_remote_backend_open(url, &bo, &be_poison, &err), FCI_OK);
        uint64_t psent = 0U;
        EXPECT_TRUE(fci_remote_backend_put(be_poison, &po, &psent));
        fci_remote_backend_close(be_poison);
        fci_remote_cas_stats(rc, &st_before);
        hit = true;
        EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc, &cas_dst, &blob_key, &hit), FCI_OK);
        EXPECT_TRUE(!hit);
        fci_remote_cas_stats(rc, &st_after);
        EXPECT_TRUE(st_after.errors > st_before.errors);
    }

    fci_digest_t action_key;
    fci_blake3("s3-remote-action-key", 21U, &action_key);
    const char *outs[1] = {"out/app.bin"};
    EXPECT_EQ_U64(fci_cas_put(&cas_src, &action_key, "s3-job", ws_dir, outs, 1U, 0,
                              50000ULL, "ok", 2U, "", 0U, NULL, &err),
                  FCI_OK);
    fci_remote_cas_push_action(rc, &cas_src, &action_key);
    hit = false;
    EXPECT_EQ_U64(fci_remote_cas_fetch_action(rc, &cas_act, &action_key, &hit), FCI_OK);
    EXPECT_TRUE(hit);
    fci_cas_restore_t rest;
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas_act, &action_key, ws_dir, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit && rest.unpacked_files == 1U);
    fci_cas_restore_free(&rest);
    uint8_t *art_got = NULL;
    size_t   art_len = 0U;
    EXPECT_EQ_U64(fci_read_file(art_path, 4096U, &art_got, &art_len, &err), FCI_OK);
    EXPECT_EQ_U64(art_len, strlen(art_payload));
    EXPECT_TRUE(memcmp(art_got, art_payload, art_len) == 0);
    free(art_got);

    /* FASTCI_S3_ENDPOINT fallback. */
    char env_endpoint[64];
    (void)snprintf(env_endpoint, sizeof(env_endpoint), "http://127.0.0.1:%u", (unsigned)port);
    test_env_set_var("FASTCI_S3_ENDPOINT", env_endpoint);
    fci_remote_backend_t *be_env = NULL;
    EXPECT_EQ_U64(fci_remote_backend_open("s3://test-bucket/fastci/cache", &bo, &be_env, &err),
                  FCI_OK);
    EXPECT_EQ_U64(fci_remote_backend_ping(be_env, &rtt, detail, sizeof(detail)), FCI_OK);
    fci_remote_backend_close(be_env);
    test_env_set_var("FASTCI_S3_ENDPOINT", NULL);

    /* HTTP 500 responses surface as errors/misses. */
    srv->error_status = 500;
    fci_remote_cas_stats(rc, &st_before);
    EXPECT_TRUE(fci_remote_cas_push_blob_checked(rc, &cas_src, &blob_key) != FCI_OK);
    EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc, &cas_dst, &miss_key, &hit), FCI_OK);
    EXPECT_TRUE(!hit);
    EXPECT_TRUE(fci_remote_cas_ping(rc, &rtt, detail, sizeof(detail)) != FCI_OK);
    EXPECT_TRUE(strstr(detail, "HTTP 500") != NULL);
    fci_remote_cas_stats(rc, &st_after);
    EXPECT_TRUE(st_after.errors > st_before.errors);
    srv->error_status = 0;
    fci_remote_cas_close(rc);

    /* Body cap enforcement: advertised oversized Content-Length and streamed oversize. */
    fci_remote_backend_t *be_ov = NULL;
    EXPECT_EQ_U64(fci_remote_backend_open(url, &bo, &be_ov, &err), FCI_OK);
    char hex_ov[65];
    memset(hex_ov, 'c', 64U);
    hex_ov[64] = '\0';
    o.hex       = hex_ov;
    o.dest_path = dst_missing;
    o.max_bytes = 128U;
    srv->oversize_len = 4096U;
    srv->oversize_header_once = 1;
    werr = false;
    uint64_t t0 = fci_now_ns();
    EXPECT_TRUE(!fci_remote_backend_get(be_ov, &o, &ores, &werr));
    uint64_t elapsed_ms = (fci_now_ns() - t0) / 1000000ULL;
    EXPECT_TRUE(werr);
    EXPECT_TRUE(!fci_file_exists(dst_missing));
    EXPECT_TRUE(elapsed_ms < 1500ULL);
    srv->oversize_stream_once = 1;
    werr = false;
    t0 = fci_now_ns();
    EXPECT_TRUE(!fci_remote_backend_get(be_ov, &o, &ores, &werr));
    elapsed_ms = (fci_now_ns() - t0) / 1000000ULL;
    EXPECT_TRUE(werr);
    EXPECT_TRUE(!fci_file_exists(dst_missing));
    EXPECT_TRUE(elapsed_ms < 1500ULL);
    fci_remote_backend_close(be_ov);

    /* Absolute deadline against a gateway that accepts but never replies. */
    fci_remote_backend_opts_t topts = bo;
    topts.timeout_ms = 200U;
    fci_remote_backend_t *be_to = NULL;
    EXPECT_EQ_U64(fci_remote_backend_open(url, &topts, &be_to, &err), FCI_OK);
    srv->hang_once = 1;
    t0 = fci_now_ns();
    fci_status_t tst = fci_remote_backend_ping(be_to, &rtt, detail, sizeof(detail));
    elapsed_ms = (fci_now_ns() - t0) / 1000000ULL;
    EXPECT_TRUE(tst != FCI_OK);
    EXPECT_TRUE(elapsed_ms >= 100ULL && elapsed_ms < 2000ULL);
    fci_remote_backend_close(be_to);

    srv->stop = 1;
    fci_thread_join(th);
    fci_sock_close(srv->listen_sock);

    EXPECT_TRUE(srv->auth_failures >= 1);
    EXPECT_TRUE(srv->gets >= 1 && srv->puts >= 1 && srv->heads >= 1 && srv->deletes >= 1);
    EXPECT_TRUE(srv->missing >= 1);
    char obj_path[256];
    (void)snprintf(obj_path, sizeof(obj_path), "/test-bucket/fastci/cache/blobs/%s", hex);
    bool saw_put = false, saw_get = false, saw_head_obj = false, saw_del = false;
    bool saw_bucket_ping = false, saw_ac = false, saw_cas = false;
    bool saw_auth = false, saw_b3 = false;
    for (int i = 0; i < srv->log_count && i < 64; ++i) {
        const test_rb_s3_req_t *e = &srv->log[i];
        if (strcmp(e->method, "PUT") == 0 && strcmp(e->path, obj_path) == 0) {
            saw_put = true;
            if (strcmp(e->blake3, b3hex) == 0) saw_b3 = true;
        }
        if (strcmp(e->method, "GET") == 0 && strcmp(e->path, obj_path) == 0) saw_get = true;
        if (strcmp(e->method, "HEAD") == 0 && strcmp(e->path, obj_path) == 0) saw_head_obj = true;
        if (strcmp(e->method, "DELETE") == 0 && strcmp(e->path, obj_path) == 0) saw_del = true;
        if (strcmp(e->method, "HEAD") == 0 && strcmp(e->path, "/test-bucket") == 0) {
            saw_bucket_ping = true;
        }
        if (strstr(e->path, "/test-bucket/fastci/cache/ac/") != NULL) saw_ac = true;
        if (strstr(e->path, "/test-bucket/fastci/cache/cas/") != NULL) saw_cas = true;
        if (strcmp(e->auth, "Bearer s3-secret") == 0) saw_auth = true;
    }
    EXPECT_TRUE(saw_put && saw_get && saw_head_obj && saw_del && saw_bucket_ping);
    EXPECT_TRUE(saw_ac && saw_cas && saw_auth && saw_b3);

    free(pdata);
    free(srv);
    (void)fci_remove_tree(root, NULL);
    test_env_restore_all(envs, 2U);
}
/* S3 HTTPS transport shells out to curl. curl can emit an HTTP 200 status code
 * from -w and still exit non-zero when the transfer fails or is truncated
 * (CURLE_PARTIAL_FILE, --max-filesize, --max-time); such a partial body must
 * never be reported as a successful download. Use a fake curl on PATH (POSIX). */
void test_remote_backend_s3_https_curl_failure(void) {
#if !defined(FCI_OS_WINDOWS)
    test_env_slot_t envs[2];
    envs[0].name = "PATH";
    envs[1].name = "FASTCI_REMOTE_TOKEN";
    test_env_save_all(envs, 2U);
    test_env_set_var("FASTCI_REMOTE_TOKEN", NULL);

    char root[FCI_MAX_PATH], fake[FCI_MAX_PATH], dst[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rbhttps_%llu",
                   (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fake, sizeof(fake), root, "curl"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dst, sizeof(dst), root, "download.bin"), FCI_OK);

    const char *old_path = fci_getenv("PATH");
    size_t      rlen     = strlen(root);
    size_t      olen     = (old_path != NULL) ? strlen(old_path) : 0U;
    char       *new_path = (char *)malloc(rlen + (olen > 0U ? 1U + olen : 0U) + 1U);
    EXPECT_TRUE(new_path != NULL);
    if (new_path != NULL) {
        memcpy(new_path, root, rlen);
        if (olen > 0U) {
            new_path[rlen] = ':';
            memcpy(new_path + rlen + 1U, old_path, olen + 1U);
        } else {
            new_path[rlen] = '\0';
        }
        test_env_set_var("PATH", new_path);
        free(new_path);
    }

    static const char k_fake_curl_fail[] =
        "#!/bin/sh\n"
        "out=\n"
        "hdr=\n"
        "while [ $# -gt 0 ]; do\n"
        "  case \"$1\" in\n"
        "    -o) out=\"$2\"; shift 2 ;;\n"
        "    -D) hdr=\"$2\"; shift 2 ;;\n"
        "    *) shift ;;\n"
        "  esac\n"
        "done\n"
        "if [ -n \"$out\" ]; then printf 'PARTIAL' > \"$out\"; fi\n"
        "if [ -n \"$hdr\" ]; then printf 'HTTP/1.1 200 OK\\r\\nContent-Length: 7\\r\\n\\r\\n' > \"$hdr\"; fi\n"
        "printf 'FASTCI_HTTP_CODE:200'\n"
        "exit 18\n";
    EXPECT_EQ_U64(fci_write_file_atomic(fake, k_fake_curl_fail,
                                        sizeof(k_fake_curl_fail) - 1U, 0755U, &err),
                  FCI_OK);

    fci_remote_backend_opts_t bo;
    memset(&bo, 0, sizeof(bo));
    bo.timeout_ms = 2000U;
    fci_remote_backend_t *be = NULL;
    EXPECT_EQ_U64(fci_remote_backend_open("s3://bucket?endpoint=https://127.0.0.1:1",
                                          &bo, &be, &err),
                  FCI_OK);
    EXPECT_TRUE(be != NULL);

    char hex[65];
    memset(hex, 'd', 64U);
    hex[64] = '\0';
    fci_remote_object_t o;
    memset(&o, 0, sizeof(o));
    o.kind      = "blobs";
    o.hex       = hex;
    o.ext       = ".blob";
    o.dest_path = dst;
    o.tmp_dir   = root;
    o.max_bytes = 1024U;

    fci_remote_object_result_t ores;
    bool werr = false;
    EXPECT_TRUE(!fci_remote_backend_get(be, &o, &ores, &werr));
    EXPECT_TRUE(werr);
    EXPECT_TRUE(!fci_file_exists(dst));

    /* Positive control: a complete curl transfer still succeeds. */
    static const char k_fake_curl_ok[] =
        "#!/bin/sh\n"
        "out=\n"
        "hdr=\n"
        "while [ $# -gt 0 ]; do\n"
        "  case \"$1\" in\n"
        "    -o) out=\"$2\"; shift 2 ;;\n"
        "    -D) hdr=\"$2\"; shift 2 ;;\n"
        "    *) shift ;;\n"
        "  esac\n"
        "done\n"
        "if [ -n \"$out\" ]; then printf 'PAYLOAD' > \"$out\"; fi\n"
        "if [ -n \"$hdr\" ]; then printf 'HTTP/1.1 200 OK\\r\\nContent-Length: 7\\r\\n\\r\\n' > \"$hdr\"; fi\n"
        "printf 'FASTCI_HTTP_CODE:200'\n"
        "exit 0\n";
    EXPECT_EQ_U64(fci_write_file_atomic(fake, k_fake_curl_ok,
                                        sizeof(k_fake_curl_ok) - 1U, 0755U, &err),
                  FCI_OK);
    werr = true;
    EXPECT_TRUE(fci_remote_backend_get(be, &o, &ores, &werr));
    EXPECT_TRUE(!werr);
    EXPECT_EQ_U64(ores.bytes, 7U);
    uint8_t *got = NULL;
    size_t   glen = 0U;
    EXPECT_EQ_U64(fci_read_file(dst, 64U, &got, &glen, &err), FCI_OK);
    EXPECT_EQ_U64(glen, 7U);
    EXPECT_TRUE(got != NULL && glen == 7U && memcmp(got, "PAYLOAD", 7U) == 0);
    free(got);

    fci_remote_backend_close(be);
    (void)fci_remove_tree(root, NULL);
    test_env_restore_all(envs, 2U);
#endif
}
void test_remote_backend_registry_and_url_validation(void) {
    const fci_remote_backend_ops_t *rops = fci_remote_backend_find("redis");
    const fci_remote_backend_ops_t *sops = fci_remote_backend_find("s3");
    EXPECT_TRUE(rops != NULL && rops->scheme == FCI_REMOTE_REDIS);
    EXPECT_TRUE(sops != NULL && sops->scheme == FCI_REMOTE_S3);
    EXPECT_TRUE(fci_remote_backend_find("bogus") == NULL);
    EXPECT_TRUE(fci_remote_backend_find(NULL) == NULL);
    EXPECT_TRUE(fci_remote_backend_find_scheme(FCI_REMOTE_REDIS) == rops);
    EXPECT_TRUE(fci_remote_backend_find_scheme(FCI_REMOTE_S3) == sops);
    EXPECT_TRUE(fci_remote_backend_find_scheme(FCI_REMOTE_HTTP) == NULL);
    EXPECT_EQ_U64(fci_remote_backend_scheme_from_url("redis://127.0.0.1:6379"), FCI_REMOTE_REDIS);
    EXPECT_EQ_U64(fci_remote_backend_scheme_from_url("s3://bucket?endpoint=x"), FCI_REMOTE_S3);
    EXPECT_EQ_U64(fci_remote_backend_scheme_from_url("http://x"), FCI_REMOTE_NONE);
    EXPECT_EQ_U64(fci_remote_backend_scheme_from_url("file:///x"), FCI_REMOTE_NONE);
    EXPECT_EQ_U64(fci_remote_backend_scheme_from_url(NULL), FCI_REMOTE_NONE);

    EXPECT_TRUE(!fci_remote_backend_get(NULL, NULL, NULL, NULL));
    EXPECT_TRUE(!fci_remote_backend_put(NULL, NULL, NULL));
    EXPECT_EQ_U64(fci_remote_backend_exists(NULL, NULL, NULL), FCI_ERR_INVAL);
    EXPECT_EQ_U64(fci_remote_backend_remove(NULL, NULL, NULL), FCI_ERR_INVAL);
    EXPECT_EQ_U64(fci_remote_backend_ping(NULL, NULL, NULL, 0U), FCI_ERR_INVAL);
    fci_err_t berr;
    fci_err_clear(&berr);
    int sentinel = 0;
    fci_remote_backend_t *badbe = (fci_remote_backend_t *)(void *)&sentinel;
    EXPECT_EQ_U64(fci_remote_backend_open("ftp://example", NULL, &badbe, &berr), FCI_ERR_UNSUP);
    EXPECT_TRUE(badbe == NULL);

    test_env_slot_t env_s3[1];
    env_s3[0].name = "FASTCI_S3_ENDPOINT";
    test_env_save_all(env_s3, 1U);
    test_env_set_var("FASTCI_S3_ENDPOINT", NULL);

    EXPECT_TRUE(test_rb_cas_open_fails("ftp://example/cache", "unsupported"));
    EXPECT_TRUE(test_rb_cas_open_fails("rediss://127.0.0.1:6379", "unsupported"));
    EXPECT_TRUE(test_rb_cas_open_fails("redis://", NULL));
    EXPECT_TRUE(test_rb_cas_open_fails("redis://127.0.0.1:99999", "port"));
    EXPECT_TRUE(test_rb_cas_open_fails("redis://127.0.0.1:abc", "port"));
    EXPECT_TRUE(test_rb_cas_open_fails("redis://127.0.0.1:6379/prefix?x=1", "query"));
    EXPECT_TRUE(test_rb_cas_open_fails("redis://127.0.0.1:6379/bad..prefix", "prefix"));
    EXPECT_TRUE(test_rb_cas_open_fails("redis://127.0.0.1:6379/prefix#frag", "fragment"));
    EXPECT_TRUE(test_rb_cas_open_fails("s3://bucket", "endpoint"));
    EXPECT_TRUE(test_rb_cas_open_fails("s3://bucket?endpoint=ftp://h", "http"));
    EXPECT_TRUE(test_rb_cas_open_fails("s3://bucket?endpoint=http://127.0.0.1:1&region=bad!",
                                       "region"));
    EXPECT_TRUE(test_rb_cas_open_fails("s3://bucket?endpoint=http://127.0.0.1:1&foo=bar",
                                       "unsupported s3:// option"));
    EXPECT_TRUE(test_rb_cas_open_fails("s3://bucket?endpoint=http://127.0.0.1:1&endpoint=http://127.0.0.1:2",
                                       "duplicate"));
    EXPECT_TRUE(test_rb_cas_open_fails("s3://bucket?endpoint=http://127.0.0.1:1/path",
                                       "base path"));
    EXPECT_TRUE(test_rb_cas_open_fails("s3://bucket?endpoint=https://127.0.0.1:1#frag",
                                       "fragment"));
    EXPECT_TRUE(test_rb_cas_open_fails("s3://bad bucket?endpoint=http://127.0.0.1:1", "bucket"));

    fci_err_t err;
    fci_err_clear(&err);
    fci_remote_cas_opts_t o;
    memset(&o, 0, sizeof(o));
    o.timeout_ms = 1000U;
    o.read_only  = true;

    static const char k_redis_url[] = "redis://user:p%40ss@127.0.0.1:6379/fastci/cache";
    o.url = k_redis_url;
    fci_remote_cas_t *rc = fci_remote_cas_open(&o, &err);
    EXPECT_TRUE(rc != NULL);
    EXPECT_EQ_U64(fci_remote_cas_scheme(rc), FCI_REMOTE_REDIS);
    fci_remote_cas_close(rc);

    /* Signing-key sidecar MACs are unsupported fail-closed for adapters. */
    o.signing_key = "sign-secret";
    err.msg[0] = '\0';
    EXPECT_TRUE(fci_remote_cas_open(&o, &err) == NULL);
    EXPECT_TRUE(strstr(err.msg, "signing key") != NULL);
    o.signing_key = NULL;

    static const char k_s3_url[] =
        "s3://cache-bucket/fastci/cache?endpoint=http://127.0.0.1:1&region=us-east-1";
    o.url = k_s3_url;
    rc = fci_remote_cas_open(&o, &err);
    EXPECT_TRUE(rc != NULL);
    EXPECT_EQ_U64(fci_remote_cas_scheme(rc), FCI_REMOTE_S3);
    fci_remote_cas_close(rc);
    o.signing_key = "sign-secret";
    err.msg[0] = '\0';
    EXPECT_TRUE(fci_remote_cas_open(&o, &err) == NULL);
    EXPECT_TRUE(strstr(err.msg, "signing key") != NULL);
    o.signing_key = NULL;

    /* HTTPS S3 endpoint is accepted (curl transport is selected at request time). */
    o.url = "s3://cache-bucket?endpoint=https://127.0.0.1:1";
    rc = fci_remote_cas_open(&o, &err);
    EXPECT_TRUE(rc != NULL && fci_remote_cas_scheme(rc) == FCI_REMOTE_S3);
    fci_remote_cas_close(rc);

    /* FASTCI_S3_ENDPOINT fallback when URL has no endpoint query. */
    test_env_set_var("FASTCI_S3_ENDPOINT", "http://127.0.0.1:1");
    o.url = "s3://cache-bucket/fastci/cache";
    rc = fci_remote_cas_open(&o, &err);
    EXPECT_TRUE(rc != NULL && fci_remote_cas_scheme(rc) == FCI_REMOTE_S3);
    fci_remote_cas_close(rc);
    test_env_set_var("FASTCI_S3_ENDPOINT", NULL);
    test_env_restore_all(env_s3, 1U);

    /* Built-in file/HTTP/HTTPS schemes and ABI enum values remain unchanged. */
    o.url = "http://127.0.0.1:1/prefix";
    rc = fci_remote_cas_open(&o, &err);
    EXPECT_TRUE(rc != NULL && fci_remote_cas_scheme(rc) == FCI_REMOTE_HTTP);
    fci_remote_cas_close(rc);
    o.url = "https://127.0.0.1:1/prefix";
    rc = fci_remote_cas_open(&o, &err);
    EXPECT_TRUE(rc != NULL && fci_remote_cas_scheme(rc) == FCI_REMOTE_HTTPS);
    fci_remote_cas_close(rc);
    o.url = "file:///tmp/fastci-rb-regression-nonexistent";
    rc = fci_remote_cas_open(&o, &err);
    EXPECT_TRUE(rc != NULL && fci_remote_cas_scheme(rc) == FCI_REMOTE_FILE);
    fci_remote_cas_close(rc);
    EXPECT_EQ_U64((uint64_t)FCI_REMOTE_FILE, 1U);
    EXPECT_EQ_U64((uint64_t)FCI_REMOTE_HTTP, 2U);
    EXPECT_EQ_U64((uint64_t)FCI_REMOTE_HTTPS, 3U);
    EXPECT_EQ_U64((uint64_t)FCI_REMOTE_REDIS, 4U);
    EXPECT_EQ_U64((uint64_t)FCI_REMOTE_S3, 5U);
}

/* ---- Distributed CAS audit regressions: /ac size cap, GC cleanup budget ---- */
static void test_ac_hdr_srv_thread(void *arg) {
    test_trickle_srv_t *s = (test_trickle_srv_t *)arg;
    fci_sock_t c = accept(s->listen_sock, NULL, NULL);
    if (c == FCI_INVALID_SOCK) return;
    s->accepted = true;
    fci_sock_set_nodelay(c);
    fci_sock_set_timeouts(c, 1000U);
    /* Drain the request headers first so the next recv observes client close. */
    char   req[4096];
    size_t got = 0U;
    uint64_t read_deadline = fci_now_ns() + 500ULL * 1000000ULL;
    while (got + 1U < sizeof(req)) {
        int64_t n = 0;
        if (fci_sock_recv_some_deadline(c, (uint8_t *)req + got, sizeof(req) - 1U - got,
                                        read_deadline, &n) != FCI_NET_IO_OK ||
            n <= 0) {
            break;
        }
        got += (size_t)n;
        req[got] = '\0';
        if (strstr(req, "\r\n\r\n") != NULL) break;
    }
    const char *hdr =
        "HTTP/1.1 200 OK\r\n"
        "Server: fastci-ac-cap-test\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: 16777217\r\n"
        "Connection: close\r\n\r\n";
    if (fci_sock_send_all(c, (const uint8_t *)hdr, strlen(hdr))) {
        /* Hold the body back: the client must reject from Content-Length alone.
         * It closes the socket immediately, waking this recv. */
        uint8_t b = 0U;
        int64_t n = 0;
        (void)fci_sock_recv_some_deadline(c, &b, 1U,
                                          fci_now_ns() + 500ULL * 1000000ULL, &n);
    }
    fci_sock_close(c);
}

static void test_remote_cas_ac_meta_cap_and_gc_budget(void) {
    fci_err_t err;
    fci_err_clear(&err);

    /* Server PUT /ac above 16 MiB must be rejected with 413. */
    {
        char root[FCI_MAX_PATH], srv_dir[FCI_MAX_PATH];
        (void)snprintf(root, sizeof(root), ".fastci_t_accap_%llu",
                       (unsigned long long)fci_now_ns());
        EXPECT_EQ_U64(fci_path_join(srv_dir, sizeof(srv_dir), root, "srv"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(srv_dir, &err), FCI_OK);
        uint16_t       bound_port = 0U;
        volatile int   ready      = 0;
        test_srv_arg_t srv_arg;
        memset(&srv_arg, 0, sizeof(srv_arg));
        srv_arg.opts.storage_dir    = srv_dir;
        srv_arg.opts.bind_host      = "127.0.0.1";
        srv_arg.opts.port           = 0U;
        srv_arg.opts.bearer_token   = "cap-token";
        srv_arg.opts.max_requests   = 1U;
        srv_arg.opts.bound_port_out = &bound_port;
        srv_arg.opts.ready_flag     = &ready;
        srv_arg.opts.quiet          = true;
#if defined(FCI_OS_WINDOWS)
        uintptr_t th = _beginthreadex(NULL, 0U, test_http_srv_thread, &srv_arg, 0U, NULL);
        EXPECT_TRUE(th != 0U);
#else
        pthread_t th;
        EXPECT_EQ_U64((uint64_t)pthread_create(&th, NULL, test_http_srv_thread, &srv_arg), 0U);
#endif
        for (uint32_t w = 0U; w < 400U && !ready; ++w) test_sleep_ms(5U);
        EXPECT_TRUE(ready != 0 && bound_port != 0U);
        char hex[65];
        memset(hex, 'a', 64U);
        hex[64] = '\0';
        char req[1024];
        int  rn = snprintf(req, sizeof(req),
                           "PUT /ac/%s HTTP/1.1\r\n"
                           "Host: 127.0.0.1\r\n"
                           "Authorization: Bearer cap-token\r\n"
                           "Content-Length: 16777217\r\n"
                           "Connection: close\r\n\r\n",
                           hex);
        char resp[2048];
        EXPECT_TRUE(rn > 0 && (size_t)rn < sizeof(req));
        EXPECT_TRUE(test_raw_http_exchange(bound_port, req, (size_t)rn,
                                           resp, sizeof(resp), NULL));
        EXPECT_TRUE(strstr(resp, " 413 ") != NULL);
#if defined(FCI_OS_WINDOWS)
        (void)WaitForSingleObject((HANDLE)th, 5000U);
        CloseHandle((HANDLE)th);
#else
        (void)pthread_join(th, NULL);
#endif
        EXPECT_EQ_U64(srv_arg.status, FCI_OK);
        (void)fci_remove_tree(root, NULL);
    }

    /* Native HTTP client GET /ac with oversized Content-Length must fail from
     * the response header without waiting for/downloading the body. */
    {
        char root[FCI_MAX_PATH], cas_dir[FCI_MAX_PATH];
        (void)snprintf(root, sizeof(root), ".fastci_t_acget_%llu",
                       (unsigned long long)fci_now_ns());
        EXPECT_EQ_U64(fci_path_join(cas_dir, sizeof(cas_dir), root, "cas"), FCI_OK);
        fci_cas_t cas;
        EXPECT_EQ_U64(fci_cas_open(&cas, cas_dir, 1U, &err), FCI_OK);
        test_trickle_srv_t srv;
        memset(&srv, 0, sizeof(srv));
        uint16_t port = 0U;
        EXPECT_TRUE(test_trickle_listener_open(&srv, &port));
        fci_thread_t *th = fci_thread_create(test_ac_hdr_srv_thread, &srv);
        EXPECT_TRUE(th != NULL);
        char url[128];
        (void)snprintf(url, sizeof(url), "http://127.0.0.1:%u", (unsigned)port);
        fci_remote_cas_opts_t ropts;
        memset(&ropts, 0, sizeof(ropts));
        ropts.url        = url;
        ropts.timeout_ms = 1000U;
        ropts.read_only  = true;
        fci_remote_cas_t *rc = fci_remote_cas_open(&ropts, &err);
        EXPECT_TRUE(rc != NULL);
        fci_digest_t key;
        fci_blake3("ac-oversize-key", 15U, &key);
        bool hit = true;
        uint64_t t0 = fci_now_ns();
        EXPECT_EQ_U64(fci_remote_cas_fetch_action(rc, &cas, &key, &hit), FCI_OK);
        uint64_t elapsed_ms = (fci_now_ns() - t0) / 1000000ULL;
        EXPECT_TRUE(!hit);
        EXPECT_TRUE(elapsed_ms < 250ULL);
        fci_remote_cas_close(rc);
        fci_thread_join(th);
        EXPECT_TRUE(srv.accepted);
        (void)fci_remove_tree(root, NULL);
    }

    /* GC must credit stale staging/orphan bytes reclaimed before deciding LRU
     * evictions, so live entries stay when cleanup alone meets the budget. */
    {
        char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], ws[FCI_MAX_PATH];
        char outc[FCI_MAX_PATH];
        (void)snprintf(root, sizeof(root), ".fastci_t_gcbudget_%llu",
                       (unsigned long long)fci_now_ns());
        EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(outc, sizeof(outc), ws, "out.bin"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(ws, &err), FCI_OK);
        uint8_t buf[4096];
        memset(buf, 0x5A, sizeof(buf));
        EXPECT_EQ_U64(fci_write_file_atomic(outc, buf, sizeof(buf), 0644U, &err), FCI_OK);
        fci_cas_t cas;
        EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 1U, &err), FCI_OK);
        fci_digest_t live_key;
        fci_blake3("gc-budget-live", 14U, &live_key);
        const char *outs[1] = {"out.bin"};
        EXPECT_EQ_U64(fci_cas_put(&cas, &live_key, "job", ws, outs, 1U, 0, 1ULL,
                                  "", 0U, "", 0U, NULL, &err), FCI_OK);
        char live_obj[FCI_MAX_PATH], live_meta[FCI_MAX_PATH];
        test_cas_active_paths(cdir, &live_key, live_obj, sizeof(live_obj),
                              live_meta, sizeof(live_meta));
        EXPECT_TRUE(fci_file_exists(live_meta));

        char orphan[FCI_MAX_PATH + 200U], stale_tmp[FCI_MAX_PATH + 64U];
        char sub[FCI_MAX_PATH + 32U];
        (void)snprintf(sub, sizeof(sub), "%s/objects/ab", cdir);
        EXPECT_EQ_U64(fci_mkdir_p(sub, &err), FCI_OK);
        (void)snprintf(orphan, sizeof(orphan), "%s/%064d.slz", sub, 1);
        (void)snprintf(stale_tmp, sizeof(stale_tmp), "%s/tmp/old.part", cdir);
        char filler[8192];
        memset(filler, 0x33, sizeof(filler));
        EXPECT_EQ_U64(fci_write_file_atomic(orphan, filler, sizeof(filler), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(stale_tmp, filler, sizeof(filler), 0644U, &err), FCI_OK);
        int64_t old_ns = (int64_t)fci_wall_time_ms() * 1000000LL -
                         48LL * 60LL * 60LL * 1000000000LL;
        EXPECT_TRUE(test_overwrite_preserve_mtime(orphan, 0U, (uint8_t)0x33, old_ns));
        EXPECT_TRUE(test_overwrite_preserve_mtime(stale_tmp, 0U, (uint8_t)0x33, old_ns));
        fci_cas_stats_t gc;
        memset(&gc, 0, sizeof(gc));
        EXPECT_EQ_U64(fci_cas_gc(&cas, 1ULL, &gc, &err), FCI_OK);
        EXPECT_TRUE(gc.reclaimed_bytes >= 2U * sizeof(filler));
        EXPECT_EQ_U64(gc.evicted_entries, 0U);
        EXPECT_TRUE(fci_file_exists(live_meta));
        EXPECT_TRUE(!fci_file_exists(orphan));
        EXPECT_TRUE(!fci_file_exists(stale_tmp));
        (void)fci_remove_tree(root, NULL);
    }
}

