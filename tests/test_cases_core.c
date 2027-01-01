/* FastCi - Test module: core. */
#include "test_support.h"

/* ---- 1. Official BLAKE3-256 test vectors (one-shot & streaming) ---- */
void test_blake3_vectors(void) {
    struct {
        size_t      len;
        const char *lit;
        const char *expected_hex;
    } vecs[] = {
        {0U,    "",    "af1349b9f5f9a1a6a0404dea36dcc9499bcb25c9adc112b7cc9a93cae41f3262"},
        {3U,    "abc", "6437b3ac38465133ffb63b75273a8db548c558465d79db03fd359c6cd5bd9d85"},
        {1U,    NULL,  "2d3adedff11b61f14c886e35afa036736dcd87a74d27b5c1510225d0f592e213"},
        {64U,   NULL,  "4eed7141ea4a5cd4b788606bd23f46e212af9cacebacdc7d1f4c6dc7f2511b98"},
        {65U,   NULL,  "de1e5fa0be70df6d2be8fffd0e99ceaa8eb6e8c93a63f2d8d1c30ecb6b263dee"},
        {1024U, NULL,  "42214739f095a406f3fc83deb889744ac00df831c10daa55189b5d121c855af7"},
        {1025U, NULL,  "d00278ae47eb27b34faecf67b4fe263f82d5412916c1ffd97c8cb7fb814b8444"},
        {2048U, NULL,  "e776b6028c7cd22a4d0ba182a8bf62205d2ef576467e838ed6f2529b85fba24a"},
        {3073U, NULL,  "7124b49501012f81cc7f11ca069ec9226cecb8a2c850cfe644e327d22d3e1cd3"}
    };

    uint8_t *buf = (uint8_t *)malloc(4096U);
    EXPECT_TRUE(buf != NULL);
    for (size_t i = 0; i < 4096U; ++i) {
        buf[i] = (uint8_t)(i % 251U);
    }

    for (size_t v = 0; v < sizeof(vecs) / sizeof(vecs[0]); ++v) {
        const uint8_t *in = (vecs[v].lit != NULL) ? (const uint8_t *)vecs[v].lit : buf;
        fci_digest_t d1, d2;
        char hex1[65], hex2[65];

        fci_blake3(in, vecs[v].len, &d1);
        fci_digest_to_hex(&d1, hex1);
        EXPECT_STREQ(hex1, vecs[v].expected_hex);

        /* Streaming with odd prime chunk size (17 bytes) must match one-shot */
        fci_blake3_t st;
        fci_blake3_init(&st);
        size_t pos = 0;
        while (pos < vecs[v].len) {
            size_t step = vecs[v].len - pos;
            if (step > 17U) step = 17U;
            fci_blake3_update(&st, in + pos, step);
            pos += step;
        }
        fci_blake3_final(&st, &d2);
        fci_digest_to_hex(&d2, hex2);
        EXPECT_STREQ(hex2, vecs[v].expected_hex);
    }

    free(buf);
}
/* ---- 1b. BLAKE3 accepts unaligned input (SIMD batch path must fall back) ---- */
void test_blake3_unaligned_input(void) {
    enum { N = 32768 };
    uint8_t *buf = (uint8_t *)malloc((size_t)N + 16U);
    uint8_t *aligned = (uint8_t *)malloc(N);
    EXPECT_TRUE(buf != NULL && aligned != NULL);
    if (buf == NULL || aligned == NULL) {
        free(buf);
        free(aligned);
        return;
    }
    for (size_t i = 0U; i < (size_t)N + 16U; ++i) {
        buf[i] = (uint8_t)((i * 37U + 11U) & 0xFFU);
    }
    for (size_t off = 1U; off <= 7U; ++off) {
        size_t len = 16384U;
        fci_digest_t d1, d2;
        memcpy(aligned, buf + off, len);
        fci_blake3(aligned, len, &d1);
        fci_blake3(buf + off, len, &d2);
        EXPECT_TRUE(fci_digest_eq(&d1, &d2));
    }
    free(buf);
    free(aligned);
}
/* ---- 2. Official CRC32C vectors + Differential ASM vs C kernel tests ---- */
void test_asm_differential_kernels(void) {
    /* RFC 3720 Castagnoli CRC32C check value */
    EXPECT_EQ_U64(fci_crc32c("", 0U), 0x00000000U);
    EXPECT_EQ_U64(fci_crc32c("123456789", 9U), 0xE3069283U);
    EXPECT_EQ_U64(~fci_c_crc32c(~0U, (const uint8_t *)"123456789", 9U), 0xE3069283U);

    uint8_t zeros[32];
    uint8_t ones[32];
    uint8_t seq[32];
    memset(zeros, 0x00, 32U);
    memset(ones, 0xFF, 32U);
    for (uint8_t i = 0; i < 32U; ++i) seq[i] = i;

    EXPECT_EQ_U64(fci_crc32c(zeros, 32U), 0x8A9136AAU);
    EXPECT_EQ_U64(fci_crc32c(ones, 32U),  0x62A8AB43U);
    EXPECT_EQ_U64(fci_crc32c(seq, 32U),   0x46DD794EU);

    /* Differential BLAKE3 rounds ASM vs C across randomized states */
    for (uint32_t t = 0; t < 64U; ++t) {
        uint32_t s_asm[16], s_c[16], msg[16];
        for (uint32_t i = 0; i < 16U; ++i) {
            uint32_t v = 0x9E3779B9U * (t + 1U) ^ (i * 0x85EBCA6BU);
            s_asm[i] = v;
            s_c[i]   = v;
            msg[i]   = (v << 7U) | (v >> 25U);
        }
        fci_c_blake3_rounds(s_c, msg);
#if FCI_HAS_ASM_KERNELS
        fci_asm_blake3_rounds(s_asm, msg);
#else
        fci_c_blake3_rounds(s_asm, msg);
#endif
        EXPECT_TRUE(memcmp(s_asm, s_c, sizeof(s_c)) == 0);
    }

    /* Differential CRC32C, Mix64, and find_byte across exact edge lengths (0..4097)
     * Exact-sized heap allocations verify ZERO out-of-bounds over-reads under Fil-C / ASan! */
    static const size_t k_lens[] = {0, 1, 2, 3, 7, 8, 9, 15, 16, 17, 31, 32, 33, 63, 64, 65, 127, 128, 1025, 4097};
    for (size_t li = 0; li < sizeof(k_lens) / sizeof(k_lens[0]); ++li) {
        size_t n = k_lens[li];
        uint8_t *exact = (uint8_t *)malloc(n > 0 ? n : 1U);
        EXPECT_TRUE(exact != NULL);
        for (size_t i = 0; i < n; ++i) {
            exact[i] = (uint8_t)('a' + (i % 26U));
        }

        /* CRC32C differential */
        uint32_t c_crc   = ~fci_c_crc32c(~0x12345678U, exact, n);
        uint32_t asm_crc = fci_crc32c_update(0x12345678U, exact, n);
        EXPECT_EQ_U64(asm_crc, c_crc);

        /* Mix64 differential */
        uint64_t c_mix   = fci_c_mix64(exact, n, 0xCAFEBABEDEADBEEFULL);
        uint64_t asm_mix = fci_mix64(exact, n, 0xCAFEBABEDEADBEEFULL);
        EXPECT_EQ_U64(asm_mix, c_mix);

        /* find_byte absent needle */
        EXPECT_EQ_U64(fci_find_byte(exact, n, '#'), n);
        EXPECT_EQ_U64(fci_c_find_byte(exact, n, '#'), n);

        /* find_byte at start, middle, and exact last byte */
        if (n > 0) {
            size_t probes[3] = {0U, n / 2U, n - 1U};
            for (size_t pi = 0; pi < 3U; ++pi) {
                size_t p = probes[pi];
                uint8_t saved = exact[p];
                exact[p] = '#';
                size_t got = fci_find_byte(exact, n, '#');
                size_t ref = fci_c_find_byte(exact, n, '#');
                EXPECT_EQ_U64(got, ref);
                EXPECT_EQ_U64(got, p);
                exact[p] = saved;
            }
        }
        free(exact);
    }
}
/* ---- 3. Arena allocator & checked arithmetic ---- */
void test_arena_and_safety(void) {
    fci_arena_t a;
    EXPECT_TRUE(fci_arena_init(&a, 4096U));

    for (size_t i = 0; i < 200U; ++i) {
        void *p = fci_arena_alloc(&a, 37U + (i % 64U));
        EXPECT_TRUE(p != NULL);
        EXPECT_EQ_U64(((uintptr_t)p) & (FCI_ARENA_ALIGN - 1U), 0U);
    }
    char *s = fci_arena_strdup(&a, "fastci-hardened");
    EXPECT_STREQ(s, "fastci-hardened");
    EXPECT_TRUE(a.bytes_reserved > 4096U);

    fci_arena_reset(&a);
    EXPECT_EQ_U64(a.bytes_allocated, 0U);
    fci_arena_destroy(&a);

    /* Path traversal security tests */
    EXPECT_TRUE(fci_path_is_safe_rel("src/main.c"));
    EXPECT_TRUE(fci_path_is_safe_rel("build/out.bin"));
    EXPECT_TRUE(!fci_path_is_safe_rel(""));
    EXPECT_TRUE(!fci_path_is_safe_rel("../secret"));
    EXPECT_TRUE(!fci_path_is_safe_rel("a/../../etc/passwd"));
    EXPECT_TRUE(!fci_path_is_safe_rel("/etc/passwd"));
    EXPECT_TRUE(!fci_path_is_safe_rel("\\windows\\system32"));
    EXPECT_TRUE(!fci_path_is_safe_rel("C:/temp/a"));
    EXPECT_TRUE(!fci_path_is_safe_rel(".."));
}
/* ---- 4. sJson manifest parsing, matrix expansion, cycles & critical path ---- */
void test_manifest_and_dag(void) {
    static const char k_valid_json[] =
        "{"
        "  \"version\": \"1\","
        "  \"name\": \"matrix-test\","
        "  \"env\": { \"GLOBAL_FLAG\": \"hello\" },"
        "  \"jobs\": ["
        "    {\"id\": \"prep\", \"cmd\": [\"echo\", \"${env.GLOBAL_FLAG}\"], \"weight\": 5},"
        "    {"
        "      \"id\": \"compile-${matrix.arch}-${matrix.opt}\","
        "      \"matrix\": { \"arch\": [\"x64\", \"arm64\"], \"opt\": [\"O2\", \"O3\"] },"
        "      \"needs\": [\"prep\"],"
        "      \"cmd\": [\"cc\", \"-${matrix.opt}\"],"
        "      \"weight\": 20"
        "    },"
        "    {\"id\": \"link\", \"needs\": [\"compile-x64-O2\", \"compile-arm64-O3\"], \"cmd\": [\"ld\"], \"weight\": 10}"
        "  ]"
        "}";

    fci_pipeline_t p;
    fci_err_t      err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_valid_json, sizeof(k_valid_json) - 1U, ".", &p, &err), FCI_OK);
    EXPECT_STREQ(p.name, "matrix-test");
    EXPECT_EQ_U64(p.job_count, 6U); /* prep + 4 matrix + link */

    int32_t prep_i = fci_pipeline_find_job(&p, "prep");
    int32_t c_i    = fci_pipeline_find_job(&p, "compile-x64-O2");
    int32_t c2_i   = fci_pipeline_find_job(&p, "compile-x64-O3");
    int32_t lnk_i  = fci_pipeline_find_job(&p, "link");
    EXPECT_TRUE(prep_i >= 0 && c_i >= 0 && c2_i >= 0 && lnk_i >= 0);

    /* Critical path: prep(5) -> compile-x64-O2(20) -> link(10) = 35
     * compile-x64-O3 has no child so its critical_path_weight = 20 */
    EXPECT_EQ_U64(p.jobs[prep_i].critical_path_weight, 35U);
    EXPECT_EQ_U64(p.jobs[c_i].critical_path_weight, 30U);
    EXPECT_EQ_U64(p.jobs[c2_i].critical_path_weight, 20U);
    EXPECT_EQ_U64(p.jobs[lnk_i].critical_path_weight, 10U);
    EXPECT_STREQ(p.jobs[prep_i].cmd[1], "hello");
    fci_pipeline_destroy(&p);

    /* Cycle detection must return FCI_ERR_CYCLE */
    static const char k_cycle_json[] =
        "{\"jobs\":["
        "  {\"id\":\"a\",\"needs\":[\"b\"],\"cmd\":[\"x\"]},"
        "  {\"id\":\"b\",\"needs\":[\"a\"],\"cmd\":[\"y\"]}"
        "]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_cycle_json, sizeof(k_cycle_json) - 1U, ".", &p, &err),
                  FCI_ERR_CYCLE);

    /* Path traversal in outputs must be rejected with FCI_ERR_UNSAFE */
    static const char k_unsafe_json[] =
        "{\"jobs\":[{\"id\":\"bad\",\"cmd\":[\"x\"],\"outputs\":[\"../escape.bin\"]}]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_unsafe_json, sizeof(k_unsafe_json) - 1U, ".", &p, &err),
                  FCI_ERR_UNSAFE);
}
/* v1 manifest contract: accept exact version "1" (or absent legacy default),
 * reject wrong types/old/future versions and oversized documents/counts with
 * a clean error instead of silently defaulting or partially parsing. */
void test_manifest_version_and_size_contract(void) {
    static const char k_v1[] =
        "{\"version\":\"1\",\"jobs\":[{\"id\":\"j\",\"cmd\":[\"true\"]}]}";
    static const char k_legacy[] =
        "{\"jobs\":[{\"id\":\"j\",\"cmd\":[\"true\"]}]}";
    static const char k_bad_type[] =
        "{\"version\":1,\"jobs\":[{\"id\":\"j\",\"cmd\":[\"true\"]}]}";
    static const char k_future[] =
        "{\"version\":\"2\",\"jobs\":[{\"id\":\"j\",\"cmd\":[\"true\"]}]}";
    static const char k_old[] =
        "{\"version\":\"0\",\"jobs\":[{\"id\":\"j\",\"cmd\":[\"true\"]}]}";
    static const char k_semver[] =
        "{\"version\":\"0.5.0\",\"jobs\":[{\"id\":\"j\",\"cmd\":[\"true\"]}]}";
    static const char k_empty_ver[] =
        "{\"version\":\"\",\"jobs\":[{\"id\":\"j\",\"cmd\":[\"true\"]}]}";
    static const char k_truncated[] =
        "{\"version\":\"1\",\"jobs\":[{\"id\":\"j\"";

    fci_pipeline_t p;
    fci_err_t      err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_v1, sizeof(k_v1) - 1U, ".", &p, &err), FCI_OK);
    EXPECT_STREQ(p.version, "1");
    EXPECT_EQ_U64(p.job_count, 1U);
    fci_pipeline_destroy(&p);

    /* Missing version is the legacy v1 form and still accepted. */
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_legacy, sizeof(k_legacy) - 1U, ".", &p, &err), FCI_OK);
    EXPECT_STREQ(p.version, "1");
    fci_pipeline_destroy(&p);

    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_bad_type, sizeof(k_bad_type) - 1U, ".", &p, &err),
                  FCI_ERR_PARSE);
    EXPECT_TRUE(strstr(err.msg, "version") != NULL);

    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_future, sizeof(k_future) - 1U, ".", &p, &err),
                  FCI_ERR_UNSUP);
    EXPECT_TRUE(strstr(err.msg, "version") != NULL);
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_old, sizeof(k_old) - 1U, ".", &p, &err),
                  FCI_ERR_UNSUP);
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_semver, sizeof(k_semver) - 1U, ".", &p, &err),
                  FCI_ERR_UNSUP);
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_empty_ver, sizeof(k_empty_ver) - 1U, ".", &p, &err),
                  FCI_ERR_UNSUP);
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_truncated, sizeof(k_truncated) - 1U, ".", &p, &err),
                  FCI_ERR_PARSE);

    /* Size limit is enforced before parsing, including memory callers. */
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_v1, (size_t)FCI_MAX_MANIFEST_BYTES + 1U, ".",
                                         &p, &err),
                  FCI_ERR_LIMIT);
    EXPECT_TRUE(strstr(err.msg, "FCI_MAX_MANIFEST_BYTES") != NULL);

    /* Job count is bounded by FCI_MAX_JOBS. */
    size_t cap = (size_t)FCI_MAX_JOBS * 48U + 128U;
    char  *buf = (char *)malloc(cap);
    EXPECT_TRUE(buf != NULL);
    size_t pos = (size_t)snprintf(buf, cap, "{\"version\":\"1\",\"jobs\":[");
    for (unsigned i = 0U; i <= (unsigned)FCI_MAX_JOBS && pos + 64U < cap; ++i) {
        int w = snprintf(buf + pos, cap - pos,
                         "%s{\"id\":\"j%u\",\"cmd\":[\"true\"]}",
                         (i == 0U) ? "" : ",", i);
        EXPECT_TRUE(w > 0);
        pos += (size_t)w;
    }
    int tail = snprintf(buf + pos, cap - pos, "]}");
    EXPECT_TRUE(tail > 0);
    pos += (size_t)tail;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(buf, pos, ".", &p, &err), FCI_ERR_LIMIT);
    free(buf);
}
/* ---- 4b. Manifest expansion budgets reject amplification with FCI_ERR_LIMIT ---- */
void test_manifest_expansion_limits(void) {
    const size_t big_len = 1024U * 1024U;
    size_t       len     = 0U;
    fci_pipeline_t p;
    fci_err_t      err;

    /* One argument expanding to > 4 MiB must fail with the per-string limit. */
    char *json = build_expansion_manifest(big_len, 1U, 5U, true, &len);
    EXPECT_TRUE(json != NULL);
    if (json != NULL) {
        fci_err_clear(&err);
        EXPECT_EQ_U64(fci_manifest_parse_mem(json, len, ".", &p, &err), FCI_ERR_LIMIT);
        EXPECT_TRUE(strstr(err.msg, "limit") != NULL);
        fci_pipeline_destroy(&p);
        free(json);
    }

    /* 8 matrix combinations x 512 args x 1 MiB would have expanded to 4 GiB. */
    json = build_expansion_manifest(big_len, 8U, 512U, false, &len);
    EXPECT_TRUE(json != NULL);
    if (json != NULL) {
        fci_err_clear(&err);
        EXPECT_EQ_U64(fci_manifest_parse_mem(json, len, ".", &p, &err), FCI_ERR_LIMIT);
        EXPECT_TRUE(strstr(err.msg, "limit") != NULL);
        fci_pipeline_destroy(&p);
        free(json);
    }
}
/* ---- 4c. Canonical output paths and overlap validation ---- */
void test_manifest_canonical_output_overlap(void) {
    fci_pipeline_t p;
    fci_err_t      err;

    static const char k_dot_overlap[] =
        "{\"jobs\":["
        "{\"id\":\"a\",\"cmd\":[\"x\"],\"outputs\":[\"out/./x\"]},"
        "{\"id\":\"b\",\"cmd\":[\"y\"],\"outputs\":[\"out/x\"]}"
        "]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_dot_overlap, sizeof(k_dot_overlap) - 1U, ".", &p, &err),
                  FCI_ERR_INVAL);
    fci_pipeline_destroy(&p);

    static const char k_slash_overlap[] =
        "{\"jobs\":["
        "{\"id\":\"a\",\"cmd\":[\"x\"],\"outputs\":[\"out//x\"]},"
        "{\"id\":\"b\",\"cmd\":[\"y\"],\"outputs\":[\"out/x\"]}"
        "]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_slash_overlap, sizeof(k_slash_overlap) - 1U, ".", &p, &err),
                  FCI_ERR_INVAL);
    fci_pipeline_destroy(&p);

    static const char k_prefix_overlap[] =
        "{\"jobs\":["
        "{\"id\":\"a\",\"cmd\":[\"x\"],\"outputs\":[\"build\"]},"
        "{\"id\":\"b\",\"cmd\":[\"y\"],\"outputs\":[\"build/./sub//out.o\"]}"
        "]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_prefix_overlap, sizeof(k_prefix_overlap) - 1U, ".", &p, &err),
                  FCI_ERR_INVAL);
    fci_pipeline_destroy(&p);

    /* Ordered jobs may share outputs, and stored outputs use the canonical form. */
    static const char k_ordered[] =
        "{\"jobs\":["
        "{\"id\":\"a\",\"cmd\":[\"x\"],\"outputs\":[\"out/./x\"]},"
        "{\"id\":\"b\",\"needs\":[\"a\"],\"cmd\":[\"y\"],\"outputs\":[\"out//x\"]}"
        "]}";
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_ordered, sizeof(k_ordered) - 1U, ".", &p, &err), FCI_OK);
    EXPECT_EQ_U64(p.job_count, 2U);
    EXPECT_STREQ(p.jobs[0].outputs[0], "out/x");
    EXPECT_STREQ(p.jobs[1].outputs[0], "out/x");
    fci_pipeline_destroy(&p);

    /* Case-insensitive overlap on Windows/macOS, case-sensitive on POSIX. */
    static const char k_case_paths[] =
        "{\"jobs\":["
        "{\"id\":\"a\",\"cmd\":[\"x\"],\"outputs\":[\"Out/X\"]},"
        "{\"id\":\"b\",\"cmd\":[\"y\"],\"outputs\":[\"out/x\"]}"
        "]}";
    fci_err_clear(&err);
#if defined(FCI_OS_WINDOWS) || defined(FCI_OS_MACOS)
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_case_paths, sizeof(k_case_paths) - 1U, ".", &p, &err),
                  FCI_ERR_INVAL);
#else
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_case_paths, sizeof(k_case_paths) - 1U, ".", &p, &err),
                  FCI_OK);
#endif
    fci_pipeline_destroy(&p);
}
/* ---- 4d. Many-output overlap check stays fast and catches prefix overlaps ---- */
void test_manifest_many_outputs_overlap(void) {
    enum { NJOBS = 128, NOUT = 32 };
    size_t cap = 512U * 1024U;
    char  *json = (char *)malloc(cap);
    EXPECT_TRUE(json != NULL);
    if (json == NULL) {
        return;
    }

    for (int pass = 0; pass < 2; ++pass) {
        size_t pos = 0U;
        bool   ok  = test_buf_append(json, cap, &pos, "{\"jobs\":[");
        for (unsigned i = 0U; ok && i < (unsigned)NJOBS; ++i) {
            char item[96];
            (void)snprintf(item, sizeof(item),
                           "%s{\"id\":\"j%03u\",\"cmd\":[\"true\"],\"outputs\":[",
                           i ? "," : "", i);
            ok = test_buf_append(json, cap, &pos, item);
            for (unsigned o = 0U; ok && o < (unsigned)NOUT; ++o) {
                if (pass == 1 && i == (unsigned)(NJOBS - 1) && o == (unsigned)(NOUT - 1)) {
                    ok = test_buf_append(json, cap, &pos, ",\"out/j000\"");
                } else {
                    (void)snprintf(item, sizeof(item), "%s\"out/j%03u/f%02u.bin\"",
                                   o ? "," : "", i, o);
                    ok = test_buf_append(json, cap, &pos, item);
                }
            }
            ok = ok && test_buf_append(json, cap, &pos, "]}");
        }
        ok = ok && test_buf_append(json, cap, &pos, "]}");
        EXPECT_TRUE(ok);

        fci_pipeline_t p;
        fci_err_t      err;
        fci_err_clear(&err);
        fci_status_t st = fci_manifest_parse_mem(json, pos, ".", &p, &err);
        if (pass == 0) {
            EXPECT_EQ_U64(st, FCI_OK);
            EXPECT_EQ_U64(p.job_count, (uint64_t)NJOBS);
        } else {
            EXPECT_EQ_U64(st, FCI_ERR_INVAL);
        }
        fci_pipeline_destroy(&p);
    }
    free(json);
}
/* The metadata captured from the same handle as the data read must match a
 * subsequent exact stat, or the dep-scan statcache would silently miss. */
void test_read_file_meta_matches_stat(void) {
    char root[FCI_MAX_PATH], file[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rfmeta_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(file, sizeof(file), root, "meta.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "meta-data-0123456789";
    EXPECT_EQ_U64(fci_write_file_atomic(file, text, strlen(text), 0644U, &err), FCI_OK);

    uint8_t *data = NULL;
    size_t   len  = 0U;
    fci_stat_t meta;
    EXPECT_EQ_U64(fci_read_file_meta(file, 4096U, &data, &len, &meta, &err), FCI_OK);
    EXPECT_EQ_U64(len, strlen(text));
    EXPECT_TRUE(data != NULL && memcmp(data, text, len) == 0);
    free(data);

    fci_stat_t exact;
    EXPECT_EQ_U64(fci_stat_exact(file, &exact), FCI_OK);
    EXPECT_TRUE(meta.exists && exact.exists);
    EXPECT_EQ_U64(meta.size, exact.size);
    EXPECT_EQ_U64((uint64_t)meta.mtime_ns, (uint64_t)exact.mtime_ns);
    EXPECT_EQ_U64((uint64_t)meta.ctime_ns, (uint64_t)exact.ctime_ns);
    EXPECT_EQ_U64(meta.inode_id, exact.inode_id);
    EXPECT_EQ_U64(meta.change_id, exact.change_id);
    EXPECT_EQ_U64((uint64_t)meta.identity_exact, (uint64_t)exact.identity_exact);

    (void)fci_remove_tree(root, NULL);
}
/* ---- 8j. GAS resolves .include against cwd, not the source directory ---- */
void test_asm_relative_include_not_stale(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    char direct[FCI_MAX_PATH], inc_src[FCI_MAX_PATH], inc_cwd[128], asm_text[512];
    uint64_t stamp = (uint64_t)fci_now_ns();
    (void)snprintf(root, sizeof(root), ".fastci_t_asminc_%llu", (unsigned long long)stamp);
    (void)snprintf(inc_cwd, sizeof(inc_cwd), ".fastci_t_asminc_%llu.inc",
                   (unsigned long long)stamp);
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.s"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(inc_src, sizeof(inc_src), root, inc_cwd), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *inc_one  = ".set AV, 1\n";
    const char *inc_two  = ".set AV, 2\n";
    const char *inc_other = ".set AV, 999\n";
    EXPECT_EQ_U64(fci_write_file_atomic(inc_cwd, inc_one, strlen(inc_one), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(inc_src, inc_other, strlen(inc_other), 0644U, &err), FCI_OK);
    int an = snprintf(asm_text, sizeof(asm_text),
                      ".include \"%s\"\n.text\n.globl fci_asm\nfci_asm:\n mov $AV, %%eax\n ret\n",
                      inc_cwd);
    EXPECT_TRUE(an > 0 && (size_t)an < sizeof(asm_text));
    EXPECT_EQ_U64(fci_write_file_atomic(src, asm_text, strlen(asm_text), 0644U, &err), FCI_OK);

    /* Assemblers that do not implement .include skip the regression. */
    const char *probe_cc[5] = {cc, "-c", src, "-o", direct};
    if (!link_test_run(probe_cc, 5U)) {
        (void)fci_remove_file(inc_cwd);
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

    /* Change only the cwd candidate; the source-dir copy stays stale-looking. */
    EXPECT_EQ_U64(fci_write_file_atomic(inc_cwd, inc_two, strlen(inc_two), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit && fci_file_exists(obj));

    /* The rebuilt object must match a direct compile that sees AV=2. */
    EXPECT_TRUE(link_test_run(probe_cc, 5U));
    fci_digest_t d1, d2;
    EXPECT_EQ_U64(fci_blake3_file(obj, &d1, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_blake3_file(direct, &d2, NULL, &err), FCI_OK);
    EXPECT_TRUE(fci_digest_eq(&d1, &d2));

    (void)fci_remove_file(inc_cwd);
    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8n. Inline asm .incbin/.include reads unmodeled files ---- */
void test_inline_asm_file_directive_not_cached(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], blob[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], direct[FCI_MAX_PATH], src_text[1024];
    (void)snprintf(root, sizeof(root), ".fastci_t_asmblob_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(blob, sizeof(blob), root, "data.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct.o"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(blob, "ABCD", 4U, 0644U, &err), FCI_OK);
    int n = snprintf(src_text, sizeof(src_text),
                     "__asm__(\".incbin \\\"%s\\\"\");\n"
                     "int fci_inline(void) { return 0; }\n", blob);
    EXPECT_TRUE(n > 0 && (size_t)n < sizeof(src_text));
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err), FCI_OK);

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
    EXPECT_TRUE(!st1.cacheable && !st1.cache_hit && fci_file_exists(obj));
    EXPECT_TRUE(strstr(st1.reason, "inline assembly") != NULL);

    EXPECT_EQ_U64(fci_write_file_atomic(blob, "WXYZ", 4U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit && fci_file_exists(obj));

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 9. Persistent statcache + zero-copy link/move fast I/O ---- */
void test_statcache_and_fast_io(void) {
    char root[FCI_MAX_PATH], sc_path[FCI_MAX_PATH], f1[FCI_MAX_PATH], f2[FCI_MAX_PATH], f3[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_sc_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(sc_path, sizeof(sc_path), root, "statcache.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f1, sizeof(f1), root, "a.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f2, sizeof(f2), root, "b.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f3, sizeof(f3), root, "c.bin"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *p1 = "statcache-payload-alpha-1234567890";
    EXPECT_EQ_U64(fci_write_file_atomic(f1, p1, strlen(p1), 0644U, &err), FCI_OK);

    /* Hardlink/copy and zero-copy move */
    EXPECT_EQ_U64(fci_link_or_copy_file(f1, f2, &err), FCI_OK);
    EXPECT_TRUE(fci_file_exists(f2));
    EXPECT_EQ_U64(fci_move_file(f2, f3, &err), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(f2));
    EXPECT_TRUE(fci_file_exists(f3));

    fci_digest_t expected;
    fci_blake3(p1, strlen(p1), &expected);

    /* Cold miss -> hot hit -> flush -> reload hit */
    fci_statcache_t *sc = fci_statcache_open(sc_path);
    EXPECT_TRUE(sc != NULL);

    fci_digest_t d1, d2, d3, d4;
    bool hit = true;
    EXPECT_EQ_U64(fci_statcache_hash_file(sc, f1, &d1, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(!hit);
    EXPECT_TRUE(fci_digest_eq(&d1, &expected));

    EXPECT_EQ_U64(fci_statcache_hash_file(sc, f1, &d2, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(hit);
    EXPECT_TRUE(fci_digest_eq(&d2, &expected));

    fci_statcache_stats_t st;
    fci_statcache_stats(sc, &st);
    EXPECT_EQ_U64(st.hits, 1U);
    EXPECT_EQ_U64(st.misses, 1U);
    EXPECT_EQ_U64(fci_statcache_flush(sc, &err), FCI_OK);
    fci_statcache_close(sc);

    /* Reopen from disk -> must hit immediately */
    sc = fci_statcache_open(sc_path);
    EXPECT_TRUE(sc != NULL);
    hit = false;
    EXPECT_EQ_U64(fci_statcache_hash_file(sc, f1, &d3, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(hit);
    EXPECT_TRUE(fci_digest_eq(&d3, &expected));

    /* Mutate file size -> must miss and compute new digest */
    const char *p2 = "statcache-payload-beta-mutated-longer-bytes";
    EXPECT_EQ_U64(fci_write_file_atomic(f1, p2, strlen(p2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_statcache_hash_file(sc, f1, &d4, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(!hit);
    EXPECT_TRUE(!fci_digest_eq(&d4, &expected));
    fci_statcache_close(sc);

    /* Tampering with statcache.bin must trigger CRC32C rejection and clean start */
    EXPECT_EQ_U64(fci_write_file_atomic(sc_path, "FCS1CORRUPT!", 12U, 0644U, &err), FCI_OK);
    sc = fci_statcache_open(sc_path);
    EXPECT_TRUE(sc != NULL);
    hit = true;
    EXPECT_EQ_U64(fci_statcache_hash_file(sc, f1, &d4, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(!hit);
    fci_statcache_close(sc);

    (void)fci_remove_tree(root, NULL);
}
void test_cross_process_cache_gc_stress(void) {
    int failed_before = g_failed;
    char root[FCI_MAX_PATH], cache[FCI_MAX_PATH], rel[96];
    char cwd[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    (void)snprintf(rel, sizeof(rel), ".fastci_t_cgc_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

#if defined(FCI_OS_WINDOWS)
    /* Exercise a cache root beyond MAX_PATH on Windows as well. */
    char long_rel[96];
    (void)snprintf(long_rel, sizeof(long_rel), ".fastci_t_cgc_cache_%llu",
                   (unsigned long long)fci_now_ns());
    char cache_base[FCI_MAX_PATH], cache_prefix[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(cache_base, sizeof(cache_base), cwd, long_rel), FCI_OK);
    (void)snprintf(cache_prefix, sizeof(cache_prefix), "%s", cache_base);
    size_t off = strlen(cache_base);
    for (unsigned k = 0U; k < 3U; ++k) {
        char part[81];
        memset(part, (int)('j' + k), 80U);
        part[80] = '\0';
        int n = snprintf(cache_base + off, sizeof(cache_base) - off, "/%s", part);
        EXPECT_TRUE(n > 0 && off + (size_t)n < sizeof(cache_base));
        off += (size_t)n;
    }
    EXPECT_TRUE(off > 260U);
    EXPECT_EQ_U64(fci_mkdir_p(cache_base, NULL), FCI_OK);
    (void)snprintf(cache, sizeof(cache), "%s", cache_base);
#else
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cache, NULL), FCI_OK);
#endif

    enum { WORKERS = 4 };
    /* Paths must outlive the setup loop: the worker threads keep pointers to
     * them until join. Stack locals here used to be reused by every iteration,
     * making all workers share the last workspace. */
    static char s_wdir[WORKERS][FCI_MAX_PATH];
    static char s_man[WORKERS][FCI_MAX_PATH];
    static char s_in[WORKERS][FCI_MAX_PATH];
    static char s_out[WORKERS][FCI_MAX_PATH];
    cache_stress_worker_t args[WORKERS];
    fci_thread_t         *threads[WORKERS];
    memset(args, 0, sizeof(args));
    memset(threads, 0, sizeof(threads));

    for (unsigned i = 0U; i < WORKERS; ++i) {
        char *wdir = s_wdir[i];
        char *man  = s_man[i];
        char *in   = s_in[i];
        char *out  = s_out[i];
        char wrel[32], mtext[512];
        (void)snprintf(wrel, sizeof(wrel), "w%u", i);
        EXPECT_EQ_U64(fci_path_join(wdir, FCI_MAX_PATH, root, wrel), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(wdir, NULL), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(man, FCI_MAX_PATH, wdir, "fastci.json"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(in, FCI_MAX_PATH, wdir, "in.txt"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(out, FCI_MAX_PATH, wdir, "out.txt"), FCI_OK);

        char contents[4096];
        for (size_t j = 0U; j < sizeof(contents); ++j) {
            contents[j] = (char)((j * 31U + i * 17U) & 0x7FU);
        }
        fci_err_t err;
        fci_err_clear(&err);
        EXPECT_EQ_U64(fci_write_file_atomic(in, contents, sizeof(contents), 0644U, &err),
                      FCI_OK);
#if defined(FCI_OS_WINDOWS)
        int mn = snprintf(mtext, sizeof(mtext),
                          "{\"name\":\"gc-stress-%u\",\"jobs\":[{\"id\":\"copy\","
                          "\"shell\":\"copy /y in.txt out.txt >nul\","
                          "\"inputs\":[\"in.txt\"],\"outputs\":[\"out.txt\"]}]}", i);
#else
        int mn = snprintf(mtext, sizeof(mtext),
                          "{\"name\":\"gc-stress-%u\",\"jobs\":[{\"id\":\"copy\","
                          "\"shell\":\"cp in.txt out.txt\","
                          "\"inputs\":[\"in.txt\"],\"outputs\":[\"out.txt\"]}]}", i);
#endif
        EXPECT_TRUE(mn > 0 && (size_t)mn < sizeof(mtext));
        EXPECT_EQ_U64(fci_write_file_atomic(man, mtext, (size_t)mn, 0644U, &err), FCI_OK);

        args[i].fastci    = FASTCI_TEST_BIN;
        args[i].cache_dir = cache;
        args[i].workspace = wdir;
        args[i].input     = in;
        args[i].output    = out;
        args[i].id        = i;
    }

    volatile int     gc_stop = 0;
    cache_stress_gc_t gc;
    memset(&gc, 0, sizeof(gc));
    gc.fastci    = FASTCI_TEST_BIN;
    gc.cache_dir = cache;
    gc.max_mb    = "0";
    gc.stop      = &gc_stop;
    gc.ok        = true;
    fci_thread_t *gc_thread = fci_thread_create(cache_stress_gc, &gc);
    EXPECT_TRUE(gc_thread != NULL);

    for (unsigned i = 0U; i < WORKERS; ++i) {
        threads[i] = fci_thread_create(cache_stress_worker, &args[i]);
        EXPECT_TRUE(threads[i] != NULL);
    }
    for (unsigned i = 0U; i < WORKERS; ++i) {
        fci_thread_join(threads[i]);
        EXPECT_TRUE(args[i].ok);
    }
    gc_stop = 1;
    fci_thread_join(gc_thread);
    EXPECT_TRUE(gc.ok && gc.runs > 0U);

    if (g_failed != failed_before) {
        const char *keep = getenv("FASTCI_TEST_KEEP");
        if (keep != NULL && keep[0] != '\0') {
            fprintf(stderr, "KEEP stress workspace: %s (cache %s)\n", root, cache);
            for (unsigned i = 0U; i < WORKERS; ++i) {
                fprintf(stderr, "  w%u ok=%d input=%s output=%s\n", i, args[i].ok ? 1 : 0,
                        args[i].input, args[i].output);
            }
            return;
        }
    }
    (void)fci_remove_tree(root, NULL);
#if defined(FCI_OS_WINDOWS)
    (void)fci_remove_tree(cache_base, NULL);
    (void)fci_remove_tree(cache_prefix, NULL);
#endif
}
/* Two statcache instances opened before either flush both start empty. The
 * second flush must merge the first instance's entries, not overwrite them:
 * concurrent processes lose each other's hashes with last-writer-wins. */
/* A truncated statcache record, wrong count or trailing garbage (even with a
 * recomputed CRC) must discard the whole cache file rather than loading a
 * partial table. */
void test_statcache_reject_malformed_framing(void) {
    char root[FCI_MAX_PATH], sc_path[FCI_MAX_PATH], f1[FCI_MAX_PATH], f2[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_scframe_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(sc_path, sizeof(sc_path), root, "statcache.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f1, sizeof(f1), root, "a.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f2, sizeof(f2), root, "b.bin"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *p1 = "statcache-frame-alpha-111";
    const char *p2 = "statcache-frame-beta-222";
    EXPECT_EQ_U64(fci_write_file_atomic(f1, p1, strlen(p1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(f2, p2, strlen(p2), 0644U, &err), FCI_OK);

    fci_statcache_t *sc = fci_statcache_open(sc_path);
    EXPECT_TRUE(sc != NULL);
    fci_digest_t d;
    bool hit = false;
    EXPECT_EQ_U64(fci_statcache_hash_file(sc, f1, &d, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(!hit);
    EXPECT_EQ_U64(fci_statcache_hash_file(sc, f2, &d, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(!hit);
    EXPECT_EQ_U64(fci_statcache_flush(sc, &err), FCI_OK);
    fci_statcache_close(sc);

    /* Baseline: valid cache hits. */
    sc = fci_statcache_open(sc_path);
    hit = false;
    EXPECT_EQ_U64(fci_statcache_hash_file(sc, f1, &d, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(hit);
    fci_statcache_close(sc);

    uint8_t *raw = NULL;
    size_t   raw_len = 0U;
    EXPECT_EQ_U64(fci_read_file(sc_path, 1024U * 1024U, &raw, &raw_len, &err), FCI_OK);
    EXPECT_TRUE(raw != NULL && raw_len >= 48U + 2U * 96U);

    /* Wrong count fields (1 or 3 instead of 2) leave the CRC untouched and
     * previously loaded a partial table. */
    for (unsigned bad_count = 1U; bad_count <= 3U; bad_count += 2U) {
        uint8_t *mut = (uint8_t *)malloc(raw_len);
        EXPECT_TRUE(mut != NULL);
        if (mut == NULL) {
            free(raw);
            return;
        }
        memcpy(mut, raw, raw_len);
        mut[8]  = (uint8_t)(bad_count & 0xFFU);
        mut[9]  = (uint8_t)((bad_count >> 8U) & 0xFFU);
        mut[10] = 0U;
        mut[11] = 0U;
        EXPECT_EQ_U64(fci_write_file_atomic(sc_path, mut, raw_len, 0600U, &err), FCI_OK);
        free(mut);
        sc = fci_statcache_open(sc_path);
        const char *files[2] = {f1, f2};
        for (size_t i = 0U; i < 2U; ++i) {
            hit = true;
            EXPECT_EQ_U64(fci_statcache_hash_file(sc, files[i], &d, NULL, &hit, &err), FCI_OK);
            EXPECT_TRUE(!hit);
        }
        fci_statcache_close(sc);
    }

    /* Trailing garbage with a valid recomputed CRC: previously accepted the
     * original records and ignored the tail. */
    uint8_t *tail = (uint8_t *)malloc(raw_len + 1U);
    EXPECT_TRUE(tail != NULL);
    if (tail == NULL) {
        free(raw);
        return;
    }
    memcpy(tail, raw, raw_len);
    tail[raw_len] = 0xAAU;
    uint32_t crc = fci_crc32c(tail + 16U, raw_len + 1U - 16U);
    tail[12] = (uint8_t)(crc & 0xFFU);
    tail[13] = (uint8_t)((crc >> 8U) & 0xFFU);
    tail[14] = (uint8_t)((crc >> 16U) & 0xFFU);
    tail[15] = (uint8_t)((crc >> 24U) & 0xFFU);
    EXPECT_EQ_U64(fci_write_file_atomic(sc_path, tail, raw_len + 1U, 0600U, &err), FCI_OK);
    free(tail);
    free(raw);

    sc = fci_statcache_open(sc_path);
    hit = true;
    EXPECT_EQ_U64(fci_statcache_hash_file(sc, f1, &d, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(!hit);
    fci_statcache_close(sc);

    (void)fci_remove_tree(root, NULL);
}
/* FCS2 v5 contract: wrong magic/version, bad CRC, truncated/trailing records,
 * invalid path framing and reserved flag bits must discard the whole cache;
 * current v5 framing plus user flags must still be accepted. */
void test_v1_statcache_contract_framing(void) {
    char root[FCI_MAX_PATH], sc_path[FCI_MAX_PATH], f1[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_sccontract_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(sc_path, sizeof(sc_path), root, "statcache.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f1, sizeof(f1), root, "input.bin"), FCI_OK);
    fci_err_t err;
    fci_err_clear(&err);
    const char *payload = "fcs2-contract-payload-0123456789";
    EXPECT_EQ_U64(fci_write_file_atomic(f1, payload, strlen(payload), 0644U, &err), FCI_OK);

    fci_statcache_t *sc = fci_statcache_open(sc_path);
    EXPECT_TRUE(sc != NULL);
    fci_digest_t d;
    bool hit = false;
    EXPECT_EQ_U64(fci_statcache_hash_file(sc, f1, &d, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(!hit);
    EXPECT_EQ_U64(fci_statcache_flush(sc, &err), FCI_OK);
    fci_statcache_close(sc);

    uint8_t *raw = NULL;
    size_t   raw_len = 0U;
    EXPECT_EQ_U64(fci_read_file(sc_path, 1024U * 1024U, &raw, &raw_len, &err), FCI_OK);
    EXPECT_TRUE(raw != NULL && raw_len >= 48U + 96U);

    /* Baseline current v5 accepted. */
    sc = fci_statcache_open(sc_path);
    hit = false;
    EXPECT_EQ_U64(fci_statcache_hash_file(sc, f1, &d, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(hit);
    fci_statcache_close(sc);

    uint8_t *mut = (uint8_t *)malloc(raw_len + 1U);
    EXPECT_TRUE(mut != NULL);
    if (mut == NULL) {
        free(raw);
        return;
    }
    uint32_t plen = fci_load_le32(raw + 48U);
    EXPECT_TRUE(plen > 1U && plen < FCI_MAX_PATH);
    uint32_t rflags = fci_load_le32(raw + 48U + 44U);

    /* Wrong magic (even with recalculated payload CRC). */
    memcpy(mut, raw, raw_len);
    mut[0] = (uint8_t)'X';
    test_statcache_crc_seal(mut, raw_len);
    EXPECT_TRUE(test_statcache_buffer_rejected(sc_path, mut, raw_len, f1));

    /* Old (4) and future (6) versions must never be reinterpreted as v5. */
    uint32_t bad_versions[2] = {4U, 6U};
    for (size_t i = 0U; i < 2U; ++i) {
        memcpy(mut, raw, raw_len);
        fci_store_le32(mut + 4U, bad_versions[i]);
        test_statcache_crc_seal(mut, raw_len);
        EXPECT_TRUE(test_statcache_buffer_rejected(sc_path, mut, raw_len, f1));
    }

    /* Truncated header, truncated record and trailing byte with valid CRC. */
    memcpy(mut, raw, 47U);
    EXPECT_TRUE(test_statcache_buffer_rejected(sc_path, mut, 47U, f1));
    memcpy(mut, raw, raw_len - 1U);
    test_statcache_crc_seal(mut, raw_len - 1U);
    EXPECT_TRUE(test_statcache_buffer_rejected(sc_path, mut, raw_len - 1U, f1));
    memcpy(mut, raw, raw_len);
    mut[raw_len] = 0xAAU;
    test_statcache_crc_seal(mut, raw_len + 1U);
    EXPECT_TRUE(test_statcache_buffer_rejected(sc_path, mut, raw_len + 1U, f1));

    /* Header count 0 / above SC_MAX_ENTRIES. */
    memcpy(mut, raw, raw_len);
    fci_store_le32(mut + 8U, 0U);
    test_statcache_crc_seal(mut, raw_len);
    EXPECT_TRUE(test_statcache_buffer_rejected(sc_path, mut, raw_len, f1));
    memcpy(mut, raw, raw_len);
    fci_store_le32(mut + 8U, 65537U);
    test_statcache_crc_seal(mut, raw_len);
    EXPECT_TRUE(test_statcache_buffer_rejected(sc_path, mut, raw_len, f1));

    /* Record path length bounds and embedded NUL rejection. */
    memcpy(mut, raw, raw_len);
    fci_store_le32(mut + 48U, 0U);
    test_statcache_crc_seal(mut, raw_len);
    EXPECT_TRUE(test_statcache_buffer_rejected(sc_path, mut, raw_len, f1));
    memcpy(mut, raw, raw_len);
    fci_store_le32(mut + 48U, FCI_MAX_PATH);
    test_statcache_crc_seal(mut, raw_len);
    EXPECT_TRUE(test_statcache_buffer_rejected(sc_path, mut, raw_len, f1));
    memcpy(mut, raw, raw_len);
    mut[48U + 96U + 1U] = 0U;
    test_statcache_crc_seal(mut, raw_len);
    EXPECT_TRUE(test_statcache_buffer_rejected(sc_path, mut, raw_len, f1));

    /* Reserved flag bits (mask 0x0000FFFC) reject; user flags (upper 16) stay valid. */
    memcpy(mut, raw, raw_len);
    fci_store_le32(mut + 48U + 44U, rflags | 4U);
    test_statcache_crc_seal(mut, raw_len);
    EXPECT_TRUE(test_statcache_buffer_rejected(sc_path, mut, raw_len, f1));

    /* Bad body CRC (digest byte flipped without updating CRC). */
    memcpy(mut, raw, raw_len);
    mut[raw_len - 1U] ^= 0x01U;
    EXPECT_TRUE(test_statcache_buffer_rejected(sc_path, mut, raw_len, f1));

    /* Valid v5 with a caller user flag bit still loads and hits. */
    memcpy(mut, raw, raw_len);
    fci_store_le32(mut + 48U + 44U, rflags | FCI_SC_USER_FLAG_MASK);
    test_statcache_crc_seal(mut, raw_len);
    EXPECT_EQ_U64(fci_write_file_atomic(sc_path, mut, raw_len, 0600U, &err), FCI_OK);
    sc = fci_statcache_open(sc_path);
    hit = false;
    EXPECT_EQ_U64(fci_statcache_hash_file(sc, f1, &d, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(hit);
    fci_statcache_close(sc);

    /* Restoring the exact original v5 file accepts it again. */
    EXPECT_EQ_U64(fci_write_file_atomic(sc_path, raw, raw_len, 0600U, &err), FCI_OK);
    sc = fci_statcache_open(sc_path);
    hit = false;
    EXPECT_EQ_U64(fci_statcache_hash_file(sc, f1, &d, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(hit);
    fci_statcache_close(sc);

    free(mut);
    free(raw);
    (void)fci_remove_tree(root, NULL);
}
void test_statcache_flush_merge(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], scpath[FCI_MAX_PATH];
    char f1[FCI_MAX_PATH], f2[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_scmrg_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(scpath, sizeof(scpath), root, "statcache.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f1, sizeof(f1), root, "a.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f2, sizeof(f2), root, "b.bin"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *body1 = "first-statcache-entry-payload";
    const char *body2 = "second-statcache-entry-payload";
    EXPECT_EQ_U64(fci_write_file_atomic(f1, body1, strlen(body1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(f2, body2, strlen(body2), 0644U, &err), FCI_OK);

    fci_statcache_t *a = fci_statcache_open(scpath);
    fci_statcache_t *b = fci_statcache_open(scpath);
    EXPECT_TRUE(a != NULL && b != NULL);
    if (a == NULL || b == NULL) {
        fci_statcache_close(a);
        fci_statcache_close(b);
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_digest_t dig;
    bool hit = true;
    EXPECT_EQ_U64(fci_statcache_hash_file(a, f1, &dig, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(!hit);
    EXPECT_EQ_U64(fci_statcache_hash_file(b, f2, &dig, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(!hit);

    EXPECT_EQ_U64(fci_statcache_flush(a, &err), FCI_OK);
    EXPECT_EQ_U64(fci_statcache_flush(b, &err), FCI_OK);
    fci_statcache_close(a);
    fci_statcache_close(b);

    fci_statcache_t *c = fci_statcache_open(scpath);
    EXPECT_TRUE(c != NULL);
    if (c != NULL) {
        hit = false;
        EXPECT_EQ_U64(fci_statcache_hash_file(c, f1, &dig, NULL, &hit, &err), FCI_OK);
        EXPECT_TRUE(hit);
        hit = false;
        EXPECT_EQ_U64(fci_statcache_hash_file(c, f2, &dig, NULL, &hit, &err), FCI_OK);
        EXPECT_TRUE(hit);
        fci_statcache_close(c);
    }
    (void)fci_remove_tree(root, NULL);
}
void test_statcache_concurrent_flush(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], f1[FCI_MAX_PATH], f2[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_scc_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f1, sizeof(f1), root, "a.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f2, sizeof(f2), root, "b.bin"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *body1 = "concurrent-statcache-entry-one";
    const char *body2 = "concurrent-statcache-entry-two";
    EXPECT_EQ_U64(fci_write_file_atomic(f1, body1, strlen(body1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(f2, body2, strlen(body2), 0644U, &err), FCI_OK);

    statcache_barrier_t barrier;
    memset(&barrier, 0, sizeof(barrier));
    barrier.mu    = fci_mutex_create();
    barrier.cv    = fci_cond_create();
    barrier.total = 2;
    EXPECT_TRUE(barrier.mu != NULL && barrier.cv != NULL);
    if (barrier.mu == NULL || barrier.cv == NULL) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    bool all_ok = true;
    for (unsigned iter = 0U; iter < 20U && all_ok; ++iter) {
        char scpath[FCI_MAX_PATH];
        char srel[64];
        (void)snprintf(srel, sizeof(srel), "sc%u.bin", iter);
        EXPECT_EQ_U64(fci_path_join(scpath, sizeof(scpath), root, srel), FCI_OK);
        (void)fci_remove_file(scpath);

        statcache_flush_thread_arg_t args[2];
        memset(args, 0, sizeof(args));
        args[0].scpath  = scpath;
        args[0].file    = f1;
        args[0].barrier = &barrier;
        args[1].scpath  = scpath;
        args[1].file    = f2;
        args[1].barrier = &barrier;
        barrier.arrived    = 0;
        barrier.generation = 0;

        fci_thread_t *t1 = fci_thread_create(statcache_flush_thread, &args[0]);
        fci_thread_t *t2 = fci_thread_create(statcache_flush_thread, &args[1]);
        EXPECT_TRUE(t1 != NULL && t2 != NULL);
        fci_thread_join(t1);
        fci_thread_join(t2);
        if (!args[0].ok || !args[1].ok) {
            all_ok = false;
            break;
        }

        fci_statcache_t *check = fci_statcache_open(scpath);
        EXPECT_TRUE(check != NULL);
        if (check != NULL) {
            fci_digest_t dig;
            bool hit1 = false, hit2 = false;
            EXPECT_EQ_U64(fci_statcache_hash_file(check, f1, &dig, NULL, &hit1, &err), FCI_OK);
            EXPECT_EQ_U64(fci_statcache_hash_file(check, f2, &dig, NULL, &hit2, &err), FCI_OK);
            if (!hit1 || !hit2) {
                all_ok = false;
            }
            fci_statcache_close(check);
        } else {
            all_ok = false;
        }
        (void)fci_remove_file(scpath);
        char lock_path[FCI_MAX_PATH];
        int  ln = snprintf(lock_path, sizeof(lock_path), "%s.lock", scpath);
        if (ln > 0 && (size_t)ln < sizeof(lock_path)) {
            (void)fci_remove_file(lock_path);
        }
    }
    EXPECT_TRUE(all_ok);

    fci_cond_destroy(barrier.cv);
    fci_mutex_destroy(barrier.mu);
    (void)fci_remove_tree(root, NULL);
}
void test_statcache_cross_process_flush(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], f1[FCI_MAX_PATH], f2[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_scx_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f1, sizeof(f1), root, "a.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f2, sizeof(f2), root, "b.bin"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *body1 = "xproc-statcache-entry-one";
    const char *body2 = "xproc-statcache-entry-two";
    EXPECT_EQ_U64(fci_write_file_atomic(f1, body1, strlen(body1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(f2, body2, strlen(body2), 0644U, &err), FCI_OK);

    bool all_ok = true;
    for (unsigned iter = 0U; iter < 10U && all_ok; ++iter) {
        char scpath[FCI_MAX_PATH], gate[FCI_MAX_PATH], r1[FCI_MAX_PATH], r2[FCI_MAX_PATH];
        char nr[32];
        (void)snprintf(nr, sizeof(nr), "sc%u.bin", iter);
        EXPECT_EQ_U64(fci_path_join(scpath, sizeof(scpath), root, nr), FCI_OK);
        (void)snprintf(nr, sizeof(nr), "gate%u", iter);
        EXPECT_EQ_U64(fci_path_join(gate, sizeof(gate), root, nr), FCI_OK);
        (void)snprintf(nr, sizeof(nr), "ready%u_a", iter);
        EXPECT_EQ_U64(fci_path_join(r1, sizeof(r1), root, nr), FCI_OK);
        (void)snprintf(nr, sizeof(nr), "ready%u_b", iter);
        EXPECT_EQ_U64(fci_path_join(r2, sizeof(r2), root, nr), FCI_OK);
        (void)fci_remove_file(scpath);
        (void)fci_remove_file(gate);
        (void)fci_remove_file(r1);
        (void)fci_remove_file(r2);

        statcache_xproc_arg_t args[2];
        memset(args, 0, sizeof(args));
        args[0].scpath = scpath; args[0].file = f1; args[0].gate = gate; args[0].ready = r1;
        args[1].scpath = scpath; args[1].file = f2; args[1].gate = gate; args[1].ready = r2;
        fci_thread_t *t1 = fci_thread_create(statcache_xproc_thread, &args[0]);
        fci_thread_t *t2 = fci_thread_create(statcache_xproc_thread, &args[1]);
        EXPECT_TRUE(t1 != NULL && t2 != NULL);
        for (unsigned w = 0U; w < 1000U; ++w) {
            if (fci_file_exists(r1) && fci_file_exists(r2)) {
                break;
            }
            test_sleep_ms(5U);
        }
        EXPECT_TRUE(fci_file_exists(r1) && fci_file_exists(r2));
        EXPECT_EQ_U64(fci_write_file_atomic(gate, "1", 1U, 0644U, &err), FCI_OK);
        fci_thread_join(t1);
        fci_thread_join(t2);
        if (!args[0].ok || !args[1].ok) {
            all_ok = false;
            break;
        }

        fci_statcache_t *check = fci_statcache_open(scpath);
        EXPECT_TRUE(check != NULL);
        if (check != NULL) {
            fci_digest_t dig;
            bool hit1 = false, hit2 = false;
            EXPECT_EQ_U64(fci_statcache_hash_file(check, f1, &dig, NULL, &hit1, &err), FCI_OK);
            EXPECT_EQ_U64(fci_statcache_hash_file(check, f2, &dig, NULL, &hit2, &err), FCI_OK);
            if (!hit1 || !hit2) {
                all_ok = false;
            }
            fci_statcache_close(check);
        } else {
            all_ok = false;
        }
        (void)fci_remove_file(scpath);
        char lock_path[FCI_MAX_PATH];
        int  ln = snprintf(lock_path, sizeof(lock_path), "%s.lock", scpath);
        if (ln > 0 && (size_t)ln < sizeof(lock_path)) {
            (void)fci_remove_file(lock_path);
        }
        (void)fci_remove_file(gate);
        (void)fci_remove_file(r1);
        (void)fci_remove_file(r2);
    }
    EXPECT_TRUE(all_ok);

    (void)fci_remove_tree(root, NULL);
}
/* ---- 13. Statcache v5 same-mtime/same-size tamper detection & critical_inputs ---- */
void test_statcache_v2_tamper_and_critical_inputs(void) {
    char root[FCI_MAX_PATH], sc_path[FCI_MAX_PATH], f1[FCI_MAX_PATH], cfg[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_sc2_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(sc_path, sizeof(sc_path), root, "statcache.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f1,      sizeof(f1),      root, "payload.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cfg,     sizeof(cfg),     root, "critical.cfg"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);

    /* 32 KiB file so head/mid/tail sampling covers offset 0, middle (16384), and tail */
    const size_t k_sz = 32768U;
    uint8_t *buf = (uint8_t *)malloc(k_sz);
    EXPECT_TRUE(buf != NULL);
    for (size_t i = 0; i < k_sz; ++i) {
        buf[i] = (uint8_t)((i * 31U + 7U) & 0xFFU);
    }
    EXPECT_EQ_U64(fci_write_file_atomic(f1, buf, k_sz, 0644U, &err), FCI_OK);

    fci_stat_t fst_orig;
    EXPECT_EQ_U64(fci_stat(f1, &fst_orig), FCI_OK);
    EXPECT_TRUE(fst_orig.exists && fst_orig.size == k_sz);

    fci_digest_t expected_orig, expected_mut;
    fci_blake3(buf, k_sz, &expected_orig);

    fci_statcache_t *sc = fci_statcache_open(sc_path);
    EXPECT_TRUE(sc != NULL);

    fci_digest_t d1, d2, d3, d4;
    bool hit = true;
    EXPECT_EQ_U64(fci_statcache_hash_file_ex(sc, f1, FCI_STATCACHE_SAMPLE, &d1, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(!hit);
    EXPECT_TRUE(fci_digest_eq(&d1, &expected_orig));

    /* Clean verified hit in SAMPLE mode */
    EXPECT_EQ_U64(fci_statcache_hash_file_ex(sc, f1, FCI_STATCACHE_SAMPLE, &d2, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(hit);
    EXPECT_TRUE(fci_digest_eq(&d2, &expected_orig));

    fci_statcache_stats_t st;
    fci_statcache_stats(sc, &st);
    EXPECT_EQ_U64(st.verified_hits, 1U);
    EXPECT_EQ_U64(fci_statcache_flush(sc, &err), FCI_OK);
    fci_statcache_close(sc);

    /* Mutate 1 byte in the middle IN-PLACE while preserving EXACT size AND mtime_ns! */
    uint8_t mut_byte = (uint8_t)(buf[16384U] ^ 0x5AU);
    buf[16384U] = mut_byte;
    fci_blake3(buf, k_sz, &expected_mut);
    EXPECT_TRUE(!fci_digest_eq(&expected_orig, &expected_mut));
    EXPECT_TRUE(test_overwrite_preserve_mtime(f1, 16384U, mut_byte, fst_orig.mtime_ns));

    /* Reopen statcache v5 from disk -> SAMPLE mode MUST catch the mutation! */
    sc = fci_statcache_open(sc_path);
    EXPECT_TRUE(sc != NULL);
    hit = true;
    EXPECT_EQ_U64(fci_statcache_hash_file_ex(sc, f1, FCI_STATCACHE_SAMPLE, &d3, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(!hit);
    EXPECT_TRUE(fci_digest_eq(&d3, &expected_mut));

    /* STRICT mode ALWAYS hashes via BLAKE3 and never trusts cached metadata */
    hit = true;
    EXPECT_EQ_U64(fci_statcache_hash_file_ex(sc, f1, FCI_STATCACHE_STRICT, &d4, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(!hit);
    EXPECT_TRUE(fci_digest_eq(&d4, &expected_mut));

    /* A second same-size/same-mtime in-place rewrite: FAST must detect it via
     * ctime/inode (NTFS USN on Windows), never serve the old digest. */
    uint8_t mut_byte2 = (uint8_t)(buf[16385U] ^ 0x33U);
    buf[16385U] = mut_byte2;
    fci_digest_t expected_mut2;
    fci_blake3(buf, k_sz, &expected_mut2);
    EXPECT_TRUE(!fci_digest_eq(&expected_mut, &expected_mut2));
    EXPECT_TRUE(test_overwrite_preserve_mtime(f1, 16385U, mut_byte2, fst_orig.mtime_ns));
    fci_digest_t d5;
    hit = true;
    EXPECT_EQ_U64(fci_statcache_hash_file_ex(sc, f1, FCI_STATCACHE_FAST, &d5, NULL, &hit, &err), FCI_OK);
    EXPECT_TRUE(!hit);
    EXPECT_TRUE(fci_digest_eq(&d5, &expected_mut2));
    fci_statcache_close(sc);
    free(buf);

    /* Scheduler test: verify_inputs = "fast", but job declares `critical_inputs: ["critical.cfg"]` */
    const char *cfg_v1 = "SIGNING_KEY_ID=00001111\n";
    EXPECT_EQ_U64(fci_write_file_atomic(cfg, cfg_v1, strlen(cfg_v1), 0644U, &err), FCI_OK);
    fci_stat_t cfg_st;
    EXPECT_EQ_U64(fci_stat(cfg, &cfg_st), FCI_OK);

#if defined(FCI_OS_WINDOWS)
    static const char k_crit_json[] =
        "{"
        "  \"name\": \"crit-test\","
        "  \"cache_dir\": \".cache\","
        "  \"verify_inputs\": \"fast\","
        "  \"jobs\": [{"
        "    \"id\": \"sign\","
        "    \"shell\": \"mkdir out 2>nul & copy /y critical.cfg out\\\\signed.cfg >nul\","
        "    \"inputs\": [\"critical.cfg\"],"
        "    \"critical_inputs\": [\"critical.cfg\"],"
        "    \"outputs\": [\"out/signed.cfg\"]"
        "  }]"
        "}";
#else
    static const char k_crit_json[] =
        "{"
        "  \"name\": \"crit-test\","
        "  \"cache_dir\": \".cache\","
        "  \"verify_inputs\": \"fast\","
        "  \"jobs\": [{"
        "    \"id\": \"sign\","
        "    \"shell\": \"mkdir -p out && cp critical.cfg out/signed.cfg\","
        "    \"inputs\": [\"critical.cfg\"],"
        "    \"critical_inputs\": [\"critical.cfg\"],"
        "    \"outputs\": [\"out/signed.cfg\"]"
        "  }]"
        "}";
#endif

    fci_pipeline_t p;
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_crit_json, sizeof(k_crit_json) - 1U, root, &p, &err), FCI_OK);
    fci_sched_opts_t sopts;
    memset(&sopts, 0, sizeof(sopts));
    sopts.max_workers = 1U;
    sopts.use_cache   = true;
    sopts.fail_fast   = true;

    fci_run_summary_t s1, s2;
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s1, &err), FCI_OK);
    EXPECT_TRUE(s1.success && s1.jobs_passed == 1U && s1.jobs_cached == 0U);
    fci_run_summary_free(&s1);

    /* Mutate critical.cfg in-place preserving EXACT size and mtime_ns -> MUST re-run! */
    EXPECT_TRUE(test_overwrite_preserve_mtime(cfg, 19U, '9', cfg_st.mtime_ns));
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s2, &err), FCI_OK);
    EXPECT_TRUE(s2.success && s2.jobs_passed == 1U && s2.jobs_cached == 0U);
    fci_run_summary_free(&s2);

    fci_pipeline_destroy(&p);
    (void)fci_remove_tree(root, NULL);
}
/* A same-tick rewrite yields identical size/mtime/ctime/inode. FAST must not
 * trust such metadata for buffered hashes or manifest record verification;
 * recent files must verify the stored sample MAC or rehash. */
void test_statcache_recent_fast_guards(void) {
    EXPECT_EQ_U64((uint64_t)fci_ccache_default_verify_mode(),
                  (uint64_t)FCI_STATCACHE_FAST);
    char root[FCI_MAX_PATH], sc_path[FCI_MAX_PATH], fpath[FCI_MAX_PATH];
    char fpath2[FCI_MAX_PATH], fpath3[FCI_MAX_PATH], fpath4[FCI_MAX_PATH], fpath5[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_scfast_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sc_path, sizeof(sc_path), root, "sc.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fpath,   sizeof(fpath),   root, "buf.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fpath2,  sizeof(fpath2),  root, "mac.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fpath3,  sizeof(fpath3),  root, "rec.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fpath4,  sizeof(fpath4),  root, "recok.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fpath5,  sizeof(fpath5),  root, "fastmac.bin"), FCI_OK);

    uint8_t payload_a[64];
    uint8_t payload_b[64];
    for (size_t i = 0U; i < sizeof(payload_a); ++i) {
        payload_a[i] = (uint8_t)((i * 17U + 3U) & 0xFFU);
        payload_b[i] = payload_a[i];
    }
    payload_b[7U] ^= 0x5AU;
    fci_digest_t da, db;
    fci_blake3(payload_a, sizeof(payload_a), &da);
    fci_blake3(payload_b, sizeof(payload_b), &db);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(fpath, payload_a, sizeof(payload_a), 0644U, &err),
                  FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(fpath2, payload_a, sizeof(payload_a), 0644U, &err),
                  FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(fpath3, payload_b, sizeof(payload_b), 0644U, &err),
                  FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(fpath4, payload_b, sizeof(payload_b), 0644U, &err),
                  FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(fpath5, payload_a, sizeof(payload_a), 0644U, &err),
                  FCI_OK);

    fci_statcache_t *sc = fci_statcache_open(sc_path);
    EXPECT_TRUE(sc != NULL);
    fci_statcache_set_verify(sc, FCI_STATCACHE_FAST);

    /* 1. Fast buffer hit after a cold miss: a same-tick rewrite must not reuse
     * the old digest even when the captured metadata tuple is identical. */
    uint8_t *fdata = NULL;
    size_t   flen  = 0U;
    fci_stat_t fmeta;
    memset(&fmeta, 0, sizeof(fmeta));
    EXPECT_EQ_U64(fci_read_file_meta(fpath, 1024U, &fdata, &flen, &fmeta, &err), FCI_OK);
    EXPECT_TRUE(fdata != NULL && flen == sizeof(payload_a) && fmeta.exists);
    fci_digest_t got1, got2;
    bool hit = true;
    if (fdata != NULL && flen == sizeof(payload_a)) {
        fci_statcache_hash_buffer_ex(sc, fpath, fdata, flen, &fmeta, &got1, &hit);
        EXPECT_TRUE(!hit);
        EXPECT_TRUE(fci_digest_eq(&got1, &da));

        hit = true;
        fci_statcache_hash_buffer_ex(sc, fpath, payload_b, sizeof(payload_b), &fmeta,
                                     &got2, &hit);
        EXPECT_TRUE(!hit);
        EXPECT_TRUE(fci_digest_eq(&got2, &db));
    }
    free(fdata);

    /* 2. Recent FAST hit with a stored sample MAC verifies the buffer; changed
     * bytes with identical metadata are caught and rehashed. */
    fci_statcache_set_verify(sc, FCI_STATCACHE_SAMPLE);
    fdata = NULL;
    flen  = 0U;
    memset(&fmeta, 0, sizeof(fmeta));
    EXPECT_EQ_U64(fci_read_file_meta(fpath2, 1024U, &fdata, &flen, &fmeta, &err), FCI_OK);
    if (fdata != NULL && flen == sizeof(payload_a)) {
        hit = true;
        fci_statcache_hash_buffer_ex(sc, fpath2, fdata, flen, &fmeta, &got1, &hit);
        EXPECT_TRUE(!hit);
        EXPECT_TRUE(fci_digest_eq(&got1, &da));
        fci_statcache_set_verify(sc, FCI_STATCACHE_FAST);
        hit = false;
        fci_statcache_hash_buffer_ex(sc, fpath2, fdata, flen, &fmeta, &got1, &hit);
        EXPECT_TRUE(hit);
        EXPECT_TRUE(fci_digest_eq(&got1, &da));
        hit = true;
        fci_statcache_hash_buffer_ex(sc, fpath2, payload_b, sizeof(payload_b), &fmeta,
                                     &got2, &hit);
        EXPECT_TRUE(!hit);
        EXPECT_TRUE(fci_digest_eq(&got2, &db));
    }
    free(fdata);

    /* 3. Manifest-style record verification in FAST mode must fail for a recent
     * record without a MAC, even when the metadata tuple matches exactly. */
    fci_stat_t st3;
    memset(&st3, 0, sizeof(st3));
    EXPECT_EQ_U64(fci_stat_exact(fpath3, &st3), FCI_OK);
    EXPECT_TRUE(st3.exists && st3.size == sizeof(payload_b));
    fci_statcache_record_t rec;
    memset(&rec, 0, sizeof(rec));
    rec.size      = st3.size;
    rec.mtime_ns  = st3.mtime_ns;
    rec.ctime_ns  = st3.ctime_ns;
    rec.inode_id  = st3.inode_id;
    rec.change_id = st3.change_id;
    rec.flags     = 2U; /* EXACT_META, no HAS_MAC */
    rec.digest    = da; /* stale digest from the same-tick earlier contents */
    uint8_t skey[FCI_BLAKE3_OUT_LEN];
    memset(skey, 0x5A, sizeof(skey));
    EXPECT_TRUE(!fci_statcache_verify_record(fpath3, skey, FCI_STATCACHE_FAST, &rec));

    /* 4. A recent record with a valid sample MAC still verifies in FAST mode. */
    fci_statcache_t *sc2 = fci_statcache_open(NULL);
    EXPECT_TRUE(sc2 != NULL);
    fci_statcache_set_verify(sc2, FCI_STATCACHE_SAMPLE);
    fdata = NULL;
    flen  = 0U;
    memset(&fmeta, 0, sizeof(fmeta));
    EXPECT_EQ_U64(fci_read_file_meta(fpath4, 1024U, &fdata, &flen, &fmeta, &err), FCI_OK);
    if (sc2 != NULL && fdata != NULL && flen == sizeof(payload_b)) {
        hit = true;
        fci_statcache_hash_buffer_ex(sc2, fpath4, fdata, flen, &fmeta, &got1, &hit);
        EXPECT_TRUE(!hit);
        fci_statcache_record_t rec4;
        EXPECT_TRUE(fci_statcache_get_record(sc2, fpath4, &rec4));
        uint8_t key4[FCI_BLAKE3_OUT_LEN];
        fci_statcache_get_sample_key(sc2, key4);
        EXPECT_TRUE(fci_statcache_verify_record(fpath4, key4, FCI_STATCACHE_FAST, &rec4));
    }
    free(fdata);

    /* 5. A FAST-mode cold miss on a recent file must persist the sample MAC,
     * so the next FAST lookup verifies the sample and hits instead of
     * rehashing (and manifests saved under the FAST default keep their MAC). */
    fci_statcache_t *sc3 = fci_statcache_open(NULL);
    EXPECT_TRUE(sc3 != NULL);
    if (sc3 != NULL) {
        fci_statcache_set_verify(sc3, FCI_STATCACHE_FAST);
        fdata = NULL;
        flen  = 0U;
        memset(&fmeta, 0, sizeof(fmeta));
        EXPECT_EQ_U64(fci_read_file_meta(fpath5, 1024U, &fdata, &flen, &fmeta, &err), FCI_OK);
        if (fdata != NULL && flen == sizeof(payload_a)) {
            hit = true;
            fci_statcache_hash_buffer_ex(sc3, fpath5, fdata, flen, &fmeta, &got1, &hit);
            EXPECT_TRUE(!hit);
            EXPECT_TRUE(fci_digest_eq(&got1, &da));
            fci_statcache_record_t rec5;
            EXPECT_TRUE(fci_statcache_get_record(sc3, fpath5, &rec5));
            EXPECT_TRUE((rec5.flags & 1U) != 0U); /* HAS_MAC persisted */
            uint8_t key5[FCI_BLAKE3_OUT_LEN];
            fci_statcache_get_sample_key(sc3, key5);
            EXPECT_TRUE(fci_statcache_verify_record(fpath5, key5,
                                                    FCI_STATCACHE_FAST, &rec5));
            hit = false;
            fci_statcache_hash_buffer_ex(sc3, fpath5, fdata, flen, &fmeta, &got1, &hit);
            EXPECT_TRUE(hit);
            EXPECT_TRUE(fci_digest_eq(&got1, &da));
            fci_statcache_stats_t st5;
            fci_statcache_stats(sc3, &st5);
            EXPECT_TRUE(st5.verified_hits >= 1U);
        }
        free(fdata);
        fci_statcache_close(sc3);
    }
    fci_statcache_close(sc2);
    fci_statcache_close(sc);
    (void)fci_remove_tree(root, NULL);
}
/* ---- 18. Globs, !exclusions, and toolchain_cmd invalidation ---- */
void test_globs_exclusions_and_toolchain_cmd(void) {
    /* Pure glob matcher unit assertions */
    EXPECT_TRUE(fci_glob_match("*.c", "main.c"));
    EXPECT_TRUE(!fci_glob_match("*.c", "src/main.c"));
    EXPECT_TRUE(fci_glob_match("src/**/*.c", "src/a/b/main.c"));
    EXPECT_TRUE(fci_glob_match("src/**/*.c", "src/main.c"));
    EXPECT_TRUE(fci_glob_match("**/src/**", "src/data.json"));
    EXPECT_TRUE(fci_glob_match("**/src/**", "crates/a/src/data.json"));
    EXPECT_TRUE(fci_glob_match("**/tests/**", "tests/fixtures/data.json"));
    EXPECT_TRUE(fci_glob_match("src/**/*.h", "src\\sub\\types.h"));
    EXPECT_TRUE(fci_glob_match("a?c", "abc"));
    EXPECT_TRUE(!fci_glob_match("a?c", "a/c"));
    EXPECT_TRUE(fci_glob_match("**/*.o", "build/x/foo.o"));
    EXPECT_TRUE(fci_glob_match("**/*.o", "foo.o"));
    EXPECT_TRUE(!fci_glob_match("**/*.o", "build/x/foo.c"));
    /* Double-star slash must only collapse zero segments at a path-segment boundary */
    EXPECT_TRUE(!fci_glob_match("foo**/bar", "foobar"));
    EXPECT_TRUE(!fci_glob_match("src**/*.c", "srcfoo.c"));
    EXPECT_TRUE(!fci_glob_match("foo**\\bar", "foobar"));
    EXPECT_TRUE(fci_glob_match("foo**/bar", "foo/bar"));
    EXPECT_TRUE(fci_glob_match("foo**/bar", "foox/bar"));
    EXPECT_TRUE(fci_glob_match("foo**/bar", "foox/sub/bar"));
    EXPECT_TRUE(fci_glob_match("src**/*.c", "src2/sub/a.c"));
    EXPECT_TRUE(fci_glob_match("a\\**\\b", "a/b"));
    EXPECT_TRUE(fci_glob_match("a\\**\\b", "a/x/y/b"));
    EXPECT_TRUE(fci_glob_match("src/**", "src/a/b.c"));
    EXPECT_TRUE(!fci_glob_match("src/**", "src"));
    EXPECT_TRUE(fci_glob_match("objects/**.slz", "objects/ab/cd.slz"));
    /* Parent-directory traversal segments ("..") must never match wildcards */
    EXPECT_TRUE(!fci_glob_match("src/**/*.c", "src/../evil.c"));
    EXPECT_TRUE(!fci_glob_match("src/**/*.c", "src/foo/../evil.c"));
    EXPECT_TRUE(!fci_glob_match("**/*.c", "src/../evil.c"));
    EXPECT_TRUE(!fci_glob_match("src/*/evil.c", "src/../evil.c"));
    EXPECT_TRUE(!fci_glob_match("src/?" "?/evil.c", "src/../evil.c"));
    EXPECT_TRUE(!fci_glob_match("src/**", "src\\..\\evil.c"));
    EXPECT_TRUE(!fci_glob_match("**", "../evil.c"));
    EXPECT_TRUE(!fci_glob_match("../evil.c", "../evil.c"));
    /* Filenames merely containing ".." as substring (not a ".." segment) still match */
    EXPECT_TRUE(fci_glob_match("src/**/*.c", "src/foo..bar/a.c"));
    EXPECT_TRUE(fci_glob_match("src/**/*.c", "src/..hidden/a.c"));
    EXPECT_TRUE(fci_glob_match("src/**/*.c", "src/a../b.c"));
    /* Trailing double-star slash at segment boundary matches everything under that directory */
    EXPECT_TRUE(fci_glob_match("src/**/", "src/a"));
    EXPECT_TRUE(fci_glob_match("src/**/", "src/a/b.c"));
    EXPECT_TRUE(fci_glob_match("src/**/", "src/"));
    EXPECT_TRUE(!fci_glob_match("src/**/", "src"));
    EXPECT_TRUE(!fci_glob_match("src/**/", "src2/a"));
    EXPECT_TRUE(!fci_glob_match("src/**/", "src/../evil.c"));
    EXPECT_TRUE(fci_glob_match("src\\**\\", "src/a"));
    EXPECT_TRUE(fci_glob_match("**/", "a"));
    EXPECT_TRUE(fci_glob_match("**/", "a/b/c"));
    EXPECT_TRUE(fci_glob_match("**/foo/**/", "x/foo/a"));
    EXPECT_TRUE(!fci_glob_match("**/foo/**/", "x/foo"));
    EXPECT_TRUE(fci_glob_match("src/**/**/", "src/a"));
    /* Pathological backtracking must stay O(P*S) without false negatives or stack overflow */
    EXPECT_TRUE(!fci_glob_match("a*a*a*a*a*a*a*a*a*a*a*b", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));
    EXPECT_TRUE(fci_glob_match("**/*a*a*a*a*a*a*a*b", "aaaaaaaaaaaaaaaaaaaaaaaa/aaaaaaaab"));
    EXPECT_TRUE(fci_glob_match("**x*a*a*a*a*a*a*a*b", "xaaaaaaaaaaaaaaaaaaaaaaaa/xaaaaaaaab"));
    {
        /* Deep wildcard pattern (1024 '*'s) and >FCI_MAX_PATH heap DP fallback */
        char deep_pat[2050];
        char deep_str[2050];
        for (size_t i = 0U; i < 1024U; ++i) {
            deep_pat[2U * i]      = '*';
            deep_pat[2U * i + 1U] = 'a';
            deep_str[i]           = 'a';
        }
        deep_pat[2048] = '\0';
        deep_str[1024] = '\0';
        EXPECT_TRUE(fci_glob_match(deep_pat, deep_str));
        deep_str[1023] = 'b';
        EXPECT_TRUE(!fci_glob_match(deep_pat, deep_str));

        char long_path[FCI_MAX_PATH + 64U];
        memset(long_path, 'x', FCI_MAX_PATH + 32U);
        long_path[FCI_MAX_PATH + 16U] = '/';
        memcpy(long_path + FCI_MAX_PATH + 32U, "end.c", 6U);
        EXPECT_TRUE(fci_glob_match("**/*end.c", long_path));
        EXPECT_TRUE(!fci_glob_match("**/*end.h", long_path));
    }

    char root[FCI_MAX_PATH], real_f[FCI_MAX_PATH], ign_f[FCI_MAX_PATH], tc_f[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_glob_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(real_f, sizeof(real_f), root, "src/sub/real.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ign_f,  sizeof(ign_f),  root, "src/ignored/noise.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(tc_f,   sizeof(tc_f),   root, "tc.ver"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(real_f, "real-v1\n", 8U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(ign_f,  "noise-v1\n", 9U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(tc_f,   "toolchain-1.0\n", 14U, 0644U, &err), FCI_OK);

#if defined(FCI_OS_WINDOWS)
    static const char k_glob_json[] =
        "{"
        "  \"name\": \"glob-tc-test\","
        "  \"cache_dir\": \".cache\","
        "  \"jobs\": [{"
        "    \"id\": \"gjob\","
        "    \"shell\": \"mkdir out 2>nul & copy /y src\\\\sub\\\\real.txt out\\\\out.txt >nul\","
        "    \"toolchain_cmd\": [\"cmd\", \"/c\", \"type\", \"tc.ver\"],"
        "    \"inputs\": [\"src/**/*.txt\", \"!src/ignored/**\"],"
        "    \"outputs\": [\"out/out.txt\"]"
        "  }]"
        "}";
#else
    static const char k_glob_json[] =
        "{"
        "  \"name\": \"glob-tc-test\","
        "  \"cache_dir\": \".cache\","
        "  \"jobs\": [{"
        "    \"id\": \"gjob\","
        "    \"shell\": \"mkdir -p out && cp src/sub/real.txt out/out.txt\","
        "    \"toolchain_cmd\": [\"cat\", \"tc.ver\"],"
        "    \"inputs\": [\"src/**/*.txt\", \"!src/ignored/**\"],"
        "    \"outputs\": [\"out/out.txt\"]"
        "  }]"
        "}";
#endif

    fci_pipeline_t p;
    EXPECT_EQ_U64(fci_manifest_parse_mem(k_glob_json, sizeof(k_glob_json) - 1U, root, &p, &err), FCI_OK);
    fci_sched_opts_t sopts;
    memset(&sopts, 0, sizeof(sopts));
    sopts.max_workers = 1U;
    sopts.use_cache   = true;
    sopts.fail_fast   = true;

    /* Run 1: cold miss */
    fci_run_summary_t s1, s2, s3, s4;
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s1, &err), FCI_OK);
    EXPECT_TRUE(s1.success && s1.jobs_passed == 1U && s1.jobs_cached == 0U);
    fci_run_summary_free(&s1);

    /* Mutate excluded file -> Run 2 MUST STILL HIT CACHE */
    EXPECT_EQ_U64(fci_write_file_atomic(ign_f, "noise-v2-changed-completely\n", 28U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s2, &err), FCI_OK);
    EXPECT_TRUE(s2.success && s2.jobs_cached == 1U && s2.jobs_passed == 0U);
    fci_run_summary_free(&s2);

    /* Mutate matched file -> Run 3 MUST MISS */
    EXPECT_EQ_U64(fci_write_file_atomic(real_f, "real-v2-changed\n", 16U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s3, &err), FCI_OK);
    EXPECT_TRUE(s3.success && s3.jobs_passed == 1U && s3.jobs_cached == 0U);
    fci_run_summary_free(&s3);

    /* Mutate toolchain_cmd output -> Run 4 MUST MISS */
    EXPECT_EQ_U64(fci_write_file_atomic(tc_f, "toolchain-2.0\n", 14U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s4, &err), FCI_OK);
    EXPECT_TRUE(s4.success && s4.jobs_passed == 1U && s4.jobs_cached == 0U);
    fci_run_summary_free(&s4);

    fci_pipeline_destroy(&p);
    (void)fci_remove_tree(root, NULL);
}
/* ---- 19. Security route validation & manifest exclusion traversal guard ---- */
void test_security_route_and_exclusion_guards(void) {
    char kind[16];
    char hex[65];

    const char *good_hex = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    char        good_uri[128];
    (void)snprintf(good_uri, sizeof(good_uri), "/cas/%s", good_hex);
    EXPECT_TRUE(fci_remote_cas_validate_route(good_uri, kind, sizeof(kind), hex, sizeof(hex)));
    EXPECT_STREQ(kind, "cas");
    EXPECT_STREQ(hex, good_hex);

    (void)snprintf(good_uri, sizeof(good_uri), "/ac/%s", good_hex);
    EXPECT_TRUE(fci_remote_cas_validate_route(good_uri, kind, sizeof(kind), hex, sizeof(hex)));
    EXPECT_STREQ(kind, "ac");

    (void)snprintf(good_uri, sizeof(good_uri), "/blobs/%s", good_hex);
    EXPECT_TRUE(fci_remote_cas_validate_route(good_uri, kind, sizeof(kind), hex, sizeof(hex)));
    EXPECT_STREQ(kind, "blobs");

    /* Malicious & malformed routes MUST be rejected */
    EXPECT_TRUE(!fci_remote_cas_validate_route("/cas/../../etc/passwd", kind, sizeof(kind), hex, sizeof(hex)));
    EXPECT_TRUE(!fci_remote_cas_validate_route("/secret/0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef", kind, sizeof(kind), hex, sizeof(hex)));
    EXPECT_TRUE(!fci_remote_cas_validate_route("/cas/0123456789ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef", kind, sizeof(kind), hex, sizeof(hex)));
    EXPECT_TRUE(!fci_remote_cas_validate_route("/cas/012345", kind, sizeof(kind), hex, sizeof(hex)));
    EXPECT_TRUE(!fci_remote_cas_validate_route("", kind, sizeof(kind), hex, sizeof(hex)));
    EXPECT_TRUE(!fci_remote_cas_validate_route(NULL, kind, sizeof(kind), hex, sizeof(hex)));

    /* Path traversal inside negated exclusion pattern MUST fail manifest validation */
    static const char k_bad_excl[] =
        "{\"name\":\"bad\",\"jobs\":[{\"id\":\"j\",\"shell\":\"echo x\",\"inputs\":[\"!../escape.txt\"]}]}";
    fci_pipeline_t p;
    fci_err_t      err;
    fci_err_clear(&err);
    EXPECT_TRUE(fci_manifest_parse_mem(k_bad_excl, sizeof(k_bad_excl) - 1U, ".", &p, &err) != FCI_OK);
}
/* ---- 20. Phase 5: 4-way SIMD BLAKE3 hash4 differential & multi-chunk streaming equivalence ---- */
void test_blake3_hash4_and_multichunk(void) {
    /* Exact-sized heap buffers ensure Fil-C / ASan catch any 1-byte out-of-bounds over-read */
    uint8_t  *inputs = (uint8_t *)malloc(4U * 1024U);
    uint32_t *out_c  = (uint32_t *)malloc(32U * sizeof(uint32_t));
    uint32_t *out_a  = (uint32_t *)malloc(32U * sizeof(uint32_t));
    EXPECT_TRUE(inputs != NULL && out_c != NULL && out_a != NULL);

    static const uint32_t k_iv[8] = {
        0x6A09E667U, 0xBB67AE85U, 0x3C6EF372U, 0xA54FF53AU,
        0x510E527FU, 0x9B05688CU, 0x1F83D9ABU, 0x5BE0CD19U
    };
    static const uint64_t k_counters[4] = {
        0ULL,
        1ULL,
        0xFFFFFFFCULL, /* maximum low-32 base counter without carry across 4 lanes */
        0x123456789ABCDEF0ULL
    };

    for (size_t t = 0; t < 4U; ++t) {
        for (size_t i = 0; i < 4096U; ++i) {
            inputs[i] = (uint8_t)((i * 37U + t * 101U + 13U) & 0xFFU);
        }
        uint32_t params[12];
        for (uint32_t k = 0; k < 8U; ++k) {
            params[k] = k_iv[k] ^ (uint32_t)(t * 0x01010101U);
        }
        params[8]  = (uint32_t)(k_counters[t] & 0xFFFFFFFFULL);
        params[9]  = (uint32_t)(k_counters[t] >> 32);
        params[10] = (t == 0U) ? 0U : 16U;
        params[11] = 0U;

        memset(out_c, 0xAA, 32U * sizeof(uint32_t));
        memset(out_a, 0x55, 32U * sizeof(uint32_t));
        fci_c_blake3_hash4(out_c, inputs, params);
#if FCI_HAS_ASM_KERNELS
        fci_asm_blake3_hash4(out_a, inputs, params);
#else
        fci_c_blake3_hash4(out_a, inputs, params);
#endif
        EXPECT_TRUE(memcmp(out_c, out_a, 32U * sizeof(uint32_t)) == 0);
    }

    free(inputs);
    free(out_c);
    free(out_a);

    /* Multi-chunk equivalence: one-shot (exercises 4-way SIMD batch path for len > 4096)
     * vs 31-byte streaming (never enters 4-way batch path; exercises 1-way rounds kernel). */
    static const size_t k_sizes[] = {
        0U, 1U, 64U, 1024U, 1025U, 4095U, 4096U, 4097U,
        8191U, 8192U, 8193U, 12289U, 16384U, 16385U, 65536U
    };
    const size_t max_sz = 65536U;
    uint8_t *big = (uint8_t *)malloc(max_sz);
    EXPECT_TRUE(big != NULL);
    for (size_t i = 0; i < max_sz; ++i) {
        big[i] = (uint8_t)(i % 251U);
    }

    for (size_t si = 0; si < sizeof(k_sizes) / sizeof(k_sizes[0]); ++si) {
        size_t n = k_sizes[si];
        fci_digest_t d_one, d_stream;
        fci_blake3(big, n, &d_one);

        fci_blake3_t st;
        fci_blake3_init(&st);
        size_t pos = 0;
        while (pos < n) {
            size_t step = n - pos;
            if (step > 31U) {
                step = 31U;
            }
            fci_blake3_update(&st, big + pos, step);
            pos += step;
        }
        fci_blake3_final(&st, &d_stream);
        EXPECT_TRUE(fci_digest_eq(&d_one, &d_stream));
    }

    /* Official BLAKE3-256 test vectors for 4096, 16384, and 65536 bytes of (i % 251) */
    fci_digest_t d4k, d16k, d64k;
    char hex4k[65], hex16k[65], hex64k[65];
    fci_blake3(big, 4096U, &d4k);
    fci_blake3(big, 16384U, &d16k);
    fci_blake3(big, 65536U, &d64k);
    fci_digest_to_hex(&d4k, hex4k);
    fci_digest_to_hex(&d16k, hex16k);
    fci_digest_to_hex(&d64k, hex64k);
    EXPECT_STREQ(hex4k,  "015094013f57a5277b59d8475c0501042c0b642e531b0a1c8f58d2163229e969");
    EXPECT_STREQ(hex16k, "f875d6646de28985646f34ee13be9a576fd515f76b5b0a26bb324735041ddde4");
    EXPECT_STREQ(hex64k, "68d647e619a930e7b1082f74f334b0c65a315725569bdc123f0ee11881717bfe");

    free(big);
}
/* ---- 26. Path normalization with > 256 components (#6) ---- */
void test_deep_path_normalization_over_256_components(void) {
    char root[FCI_MAX_PATH], sub_dir[FCI_MAX_PATH], hdr[FCI_MAX_PATH], src[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_norm256_%llu", (unsigned long long)fci_now_ns());

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_path_join(sub_dir, sizeof(sub_dir), root, "sub"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr,     sizeof(hdr),     sub_dir, "deep.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src,     sizeof(src),     root, "main.c"), FCI_OK);

    const char *h1 = "#define N256_VAL 71\n";
    const char *h2 = "#define N256_VAL 72\n";
    EXPECT_EQ_U64(fci_write_file_atomic(hdr, h1, strlen(h1), 0644U, &err), FCI_OK);

    /* Push 270 live components ("a/" x 270) then pop all 270 ("../" x 270) -> "sub/deep.h".
     * With a fixed 256-entry normalizer stack, 14 "a" entries were dropped and 14 extra "../"
     * escaped root, causing deep.h to be silently missed. */
    char inc_path[2048];
    size_t p = 0;
    for (unsigned i = 0; i < 270U; ++i) {
        inc_path[p++] = 'a';
        inc_path[p++] = '/';
    }
    for (unsigned i = 0; i < 270U; ++i) {
        inc_path[p++] = '.';
        inc_path[p++] = '.';
        inc_path[p++] = '/';
    }
    memcpy(inc_path + p, "sub/deep.h", 11U);
    p += 10U;

    char src_buf[2304];
    int  sn = snprintf(src_buf, sizeof(src_buf),
                       "#include \"%s\"\nint f(void) { return N256_VAL; }\n", inc_path);
    EXPECT_TRUE(sn > 0 && (size_t)sn < sizeof(src_buf));
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_buf, (size_t)sn, 0644U, &err), FCI_OK);

    const char *ent[1] = {"main.c"};
    fci_dep_scan_result_t r1, r2;
    memset(&r1, 0, sizeof(r1));
    memset(&r2, 0, sizeof(r2));
    EXPECT_EQ_U64(fci_dep_scan_c(root, ent, 1U, NULL, 0U, false, &r1, &err), FCI_OK);
    EXPECT_EQ_U64(r1.files_scanned, 2U);

    EXPECT_EQ_U64(fci_write_file_atomic(hdr, h2, strlen(h2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan_c(root, ent, 1U, NULL, 0U, false, &r2, &err), FCI_OK);
    EXPECT_EQ_U64(r2.files_scanned, 2U);
    EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));
    fci_dep_scan_result_free(&r1);
    fci_dep_scan_result_free(&r2);

#if !defined(FCI_OS_WINDOWS)
    /* Real 270-level nested directory tree on POSIX (546 bytes total path) */
    char rel_270[1024];
    size_t dpos = 0;
    for (unsigned i = 0; i < 270U; ++i) {
        rel_270[dpos++] = 'd';
        rel_270[dpos++] = '/';
    }
    memcpy(rel_270 + dpos, "leaf.h", 7U);
    dpos += 6U;

    char leaf_path[FCI_MAX_PATH], src270[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(leaf_path, sizeof(leaf_path), root, rel_270), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src270,    sizeof(src270),    root, "main270.c"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(leaf_path, h1, strlen(h1), 0644U, &err), FCI_OK);

    sn = snprintf(src_buf, sizeof(src_buf),
                  "#include \"%s\"\nint f270(void) { return N256_VAL; }\n", rel_270);
    EXPECT_TRUE(sn > 0 && (size_t)sn < sizeof(src_buf));
    EXPECT_EQ_U64(fci_write_file_atomic(src270, src_buf, (size_t)sn, 0644U, &err), FCI_OK);

    const char *ent270[1] = {"main270.c"};
    fci_dep_scan_result_t rd1, rd2;
    memset(&rd1, 0, sizeof(rd1));
    memset(&rd2, 0, sizeof(rd2));
    EXPECT_EQ_U64(fci_dep_scan_c(root, ent270, 1U, NULL, 0U, false, &rd1, &err), FCI_OK);
    EXPECT_EQ_U64(rd1.files_scanned, 2U);

    EXPECT_EQ_U64(fci_write_file_atomic(leaf_path, h2, strlen(h2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan_c(root, ent270, 1U, NULL, 0U, false, &rd2, &err), FCI_OK);
    EXPECT_EQ_U64(rd2.files_scanned, 2U);
    EXPECT_TRUE(!fci_digest_eq(&rd1.combined_digest, &rd2.combined_digest));
    fci_dep_scan_result_free(&rd1);
    fci_dep_scan_result_free(&rd2);
#endif

    (void)fci_remove_tree(root, NULL);
}
/* ---- 27. CPU architecture identity & -march=native bypass (#7) ---- */
void test_arch_identity_and_native_cpu_guard(void) {
    const char *rt_arch = fci_os_arch_name();
    const char *ct_arch = FCI_ARCH_NAME;
    EXPECT_TRUE(rt_arch != NULL && rt_arch[0] != '\0');
    EXPECT_TRUE(strcmp(rt_arch, "unknown") != 0);
    EXPECT_TRUE(ct_arch != NULL && ct_arch[0] != '\0');

#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe_argv[2] = {cc, "--version"};
    fci_proc_spec_t pspec; memset(&pspec, 0, sizeof(pspec));
    pspec.argv = probe_argv; pspec.argc = 2U;
    fci_proc_result_t pres;
    bool has_cc = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
    fci_proc_result_free(&pres);
    if (has_cc) {
        char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
        (void)snprintf(root, sizeof(root), ".fastci_t_arch_%llu", (unsigned long long)fci_now_ns());
        fci_err_t err; fci_err_clear(&err);
        EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(src,  sizeof(src),  root, "a.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(obj,  sizeof(obj),  root, "a.o"), FCI_OK);
        const char *code = "int arch_fn(void) { return 7; }\n";
        EXPECT_EQ_U64(fci_write_file_atomic(src, code, strlen(code), 0644U, &err), FCI_OK);

        fci_ccache_opts_t copts;
        memset(&copts, 0, sizeof(copts));
        copts.cache_dir = cdir;

        /* Normal compilation is cacheable */
        const char *cc_ok[5] = {cc, "-c", src, "-o", obj};
        fci_ccache_stats_t s1, s2, s_nat;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cc_ok, 5U, &s1, &err), FCI_OK);
        EXPECT_TRUE(s1.cacheable && !s1.cache_hit && s1.exit_code == 0);
        (void)fci_remove_file(obj);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cc_ok, 5U, &s2, &err), FCI_OK);
        EXPECT_TRUE(s2.cacheable && s2.cache_hit && s2.exit_code == 0);

        /* Host-microarchitecture -march=native MUST bypass cache (non-portable output) */
        const char *cc_nat[6] = {cc, "-march=native", "-c", src, "-o", obj};
        (void)fci_ccache_exec(&copts, cc_nat, 6U, &s_nat, &err);
        EXPECT_TRUE(!s_nat.cacheable && !s_nat.cache_hit);

        (void)fci_remove_tree(root, NULL);
    }
#endif
}
/* ---- 28b. Workspace walks skip Rust target/ and other build/cache dirs ---- */
void test_walk_skips_build_cache_dirs(void) {
    char root[FCI_MAX_PATH], target_dir[FCI_MAX_PATH], nm_dir[FCI_MAX_PATH], src_dir[FCI_MAX_PATH];
    char target_file[FCI_MAX_PATH], nm_file[FCI_MAX_PATH], src_file[FCI_MAX_PATH], top_file[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_walkcache_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(target_dir, sizeof(target_dir), root, "target/debug"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(nm_dir, sizeof(nm_dir), root, "node_modules/pkg"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src_dir, sizeof(src_dir), root, "src"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(target_file, sizeof(target_file), target_dir, "out.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(nm_file, sizeof(nm_file), nm_dir, "index.js"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src_file, sizeof(src_file), src_dir, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(top_file, sizeof(top_file), root, "top.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(target_dir, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(nm_dir, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(src_dir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(target_file, "target\n", 7U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(nm_file, "module\n", 7U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src_file, "src\n", 4U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(top_file, "top\n", 4U, 0644U, &err), FCI_OK);

    fci_str_list_t list;
    memset(&list, 0, sizeof(list));
    EXPECT_EQ_U64(fci_walk_files(root, true, &list, &err), FCI_OK);
    EXPECT_EQ_U64(list.count, 2U);
    bool saw_cache = false;
    for (size_t i = 0; i < list.count; ++i) {
        if (strstr(list.paths[i], "target") != NULL ||
            strstr(list.paths[i], "node_modules") != NULL) {
            saw_cache = true;
        }
    }
    EXPECT_TRUE(!saw_cache);
    fci_str_list_free(&list);

    /* Explicit opt-in restores the full walk. */
    test_env_set_var("FASTCI_WALK_CACHE_DIRS", "1");
    memset(&list, 0, sizeof(list));
    EXPECT_EQ_U64(fci_walk_files(root, true, &list, &err), FCI_OK);
    EXPECT_EQ_U64(list.count, 4U);
    fci_str_list_free(&list);
    test_env_set_var("FASTCI_WALK_CACHE_DIRS", NULL);

    /* CAS-style walks pass skip_vcs=false and still see every file. */
    memset(&list, 0, sizeof(list));
    EXPECT_EQ_U64(fci_walk_files(root, false, &list, &err), FCI_OK);
    EXPECT_EQ_U64(list.count, 4U);
    fci_str_list_free(&list);

    (void)fci_remove_tree(root, NULL);
}
void test_walk_files_strict_and_tolerant(void) {
    char root[FCI_MAX_PATH], sub[FCI_MAX_PATH], sub_file[FCI_MAX_PATH];
    char top_file[FCI_MAX_PATH], missing[FCI_MAX_PATH], cyc[FCI_MAX_PATH];
    char cyc_file[FCI_MAX_PATH], cyc_link[FCI_MAX_PATH], locked[FCI_MAX_PATH];
    char locked_file[FCI_MAX_PATH], dangling[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_walkerr_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(sub,      sizeof(sub),      root, "sub"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sub_file, sizeof(sub_file), sub,  "ok.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(top_file, sizeof(top_file), root, "top.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(missing,  sizeof(missing),  root, "does_not_exist"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cyc,      sizeof(cyc),      root, "cyc"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cyc_file, sizeof(cyc_file), cyc,  "seed.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cyc_link, sizeof(cyc_link), cyc,  "loop"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(locked,   sizeof(locked),   root, "locked"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(locked_file, sizeof(locked_file), locked, "inside.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dangling, sizeof(dangling), root, "dangling"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(sub, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cyc, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(locked, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(top_file, "top\n", 4U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(sub_file, "sub\n", 4U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(cyc_file, "seed\n", 5U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(locked_file, "hidden\n", 7U, 0644U, &err), FCI_OK);

    fci_str_list_t list;
    memset(&list, 0, sizeof(list));
    EXPECT_EQ_U64(fci_walk_files_strict(missing, false, false, &list, &err),
                  FCI_ERR_NOTFOUND);
    EXPECT_EQ_U64((uint64_t)err.code, (uint64_t)FCI_ERR_NOTFOUND);
    fci_str_list_free(&list);

    /* Legacy tolerant API keeps its missing-root contract. */
    memset(&list, 0, sizeof(list));
    EXPECT_EQ_U64(fci_walk_files(missing, false, &list, &err), FCI_ERR_NOTFOUND);
    fci_str_list_free(&list);

    /* Non-directory root yields a single empty relative entry in both modes. */
    memset(&list, 0, sizeof(list));
    EXPECT_EQ_U64(fci_walk_files_strict(top_file, false, false, &list, &err), FCI_OK);
    EXPECT_EQ_U64(list.count, 1U);
    EXPECT_STREQ(list.paths[0], "");
    fci_str_list_free(&list);

    memset(&list, 0, sizeof(list));
    EXPECT_EQ_U64(fci_walk_files_strict(top_file, false, true, &list, &err), FCI_OK);
    EXPECT_EQ_U64(list.count, 1U);
    EXPECT_STREQ(list.paths[0], "");
    fci_str_list_free(&list);

    /* Dangling links are skipped (raced/vanish semantics preserved). */
#if defined(FCI_OS_WINDOWS)
    char cwd[FCI_MAX_PATH], root_abs[FCI_MAX_PATH], cyc_abs[FCI_MAX_PATH];
    char dangling_abs[FCI_MAX_PATH], cyc_link_abs[FCI_MAX_PATH], missing_abs[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), &err), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(root_abs, sizeof(root_abs), cwd, root), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cyc_abs, sizeof(cyc_abs), root_abs, "cyc"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dangling_abs, sizeof(dangling_abs), root_abs, "dangling"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cyc_link_abs, sizeof(cyc_link_abs), cyc_abs, "loop"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(missing_abs, sizeof(missing_abs), root_abs, "missing_target"), FCI_OK);
    EXPECT_TRUE(test_walk_make_junction(dangling_abs, missing_abs));
#else
    EXPECT_TRUE(symlink("missing_target", dangling) == 0);
#endif

    memset(&list, 0, sizeof(list));
    EXPECT_EQ_U64(fci_walk_files_strict(root, true, true, &list, &err), FCI_OK);
    EXPECT_EQ_U64(list.count, 4U);
    fci_str_list_free(&list);

    /* follow_links cycle detection still returns FCI_ERR_LIMIT in both walkers. */
#if defined(FCI_OS_WINDOWS)
    EXPECT_TRUE(test_walk_make_junction(cyc_link_abs, cyc_abs));
#else
    EXPECT_TRUE(symlink("..", cyc_link) == 0);
#endif
    memset(&list, 0, sizeof(list));
    EXPECT_EQ_U64(fci_walk_files_strict(root, true, true, &list, &err), FCI_ERR_LIMIT);
    fci_str_list_free(&list);

    memset(&list, 0, sizeof(list));
    EXPECT_EQ_U64(fci_walk_files_ex(root, true, true, &list, &err), FCI_ERR_LIMIT);
    fci_str_list_free(&list);

    /* Unreadable directory: strict propagates IO; tolerant returns partial list
     * when real permission denial is available. As root / on DrvFs we fall back
     * to a too-deep tree, which both walkers reject with FCI_ERR_LIMIT. */
    bool locked_perm = false;
    bool unwalkable = test_walk_make_unwalkable(locked, &locked_perm);
    fci_str_list_t strict_list;
    memset(&strict_list, 0, sizeof(strict_list));
    fci_err_t serr;
    fci_err_clear(&serr);
    fci_status_t strict_status =
        fci_walk_files_strict(root, false, false, &strict_list, &serr);
    fci_str_list_free(&strict_list);
    fci_str_list_t tol_list;
    memset(&tol_list, 0, sizeof(tol_list));
    fci_status_t tol_status = fci_walk_files(root, false, &tol_list, &err);
    size_t tol_count = tol_list.count;
    fci_str_list_free(&tol_list);
    test_walk_restore_dir(locked, locked_perm);

    EXPECT_TRUE(unwalkable);
    EXPECT_TRUE(strict_status != FCI_OK);
    if (locked_perm) {
        EXPECT_EQ_U64((uint64_t)strict_status, (uint64_t)FCI_ERR_IO);
        EXPECT_EQ_U64((uint64_t)serr.code, (uint64_t)FCI_ERR_IO);
        EXPECT_EQ_U64((uint64_t)tol_status, FCI_OK);
        EXPECT_EQ_U64(tol_count, 3U);
    } else {
        EXPECT_EQ_U64((uint64_t)strict_status, (uint64_t)FCI_ERR_LIMIT);
        EXPECT_EQ_U64((uint64_t)tol_status, (uint64_t)FCI_ERR_LIMIT);
    }

#if !defined(FCI_OS_WINDOWS)
    /* Isolate a stat failure (not an opendir failure): skip the locked tree via
     * skip_vcs and follow a symlink whose target resolution is denied. */
    if (locked_perm) {
        char sroot[FCI_MAX_PATH], starget[FCI_MAX_PATH], sfile[FCI_MAX_PATH];
        char slink[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(sroot, sizeof(sroot), root, "statroot"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(starget, sizeof(starget), sroot, "target"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(sfile, sizeof(sfile), starget, "inside.txt"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(slink, sizeof(slink), sroot, "link"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(sroot, NULL), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(starget, NULL), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(sfile, "x", 1U, 0644U, &err), FCI_OK);
        EXPECT_TRUE(symlink("target/inside.txt", slink) == 0);

        test_env_slot_t envslot[1] = {{"FASTCI_WALK_CACHE_DIRS", false, NULL}};
        test_env_save_all(envslot, 1U);
        test_env_set_var("FASTCI_WALK_CACHE_DIRS", NULL);
        bool stat_locked = test_walk_lock_dir(starget);
        fci_str_list_t stat_list;
        memset(&stat_list, 0, sizeof(stat_list));
        fci_err_t serr2;
        fci_err_clear(&serr2);
        fci_status_t stat_st =
            fci_walk_files_strict(sroot, true, true, &stat_list, &serr2);
        fci_str_list_free(&stat_list);
        test_walk_restore_dir(starget, stat_locked);
        test_env_restore_all(envslot, 1U);

        EXPECT_TRUE(stat_locked);
        EXPECT_EQ_U64((uint64_t)stat_st, (uint64_t)FCI_ERR_IO);
    }
#endif

    (void)fci_remove_tree(root, NULL);
}
/* Dependency scanning must not derive a partial digest when a workspace walk fails. */
void test_walk_files_strict_dep_scan_error(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH], gofile[FCI_MAX_PATH];
    char locked[FCI_MAX_PATH], locked_file[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_walkdep_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(gofile, sizeof(gofile), ws, "main.go"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(locked, sizeof(locked), ws, "locked"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(locked_file, sizeof(locked_file), locked, "inside.go"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(ws, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(locked, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    static const char k_go[] = "package main\nfunc main() {}\n";
    EXPECT_EQ_U64(fci_write_file_atomic(gofile, k_go, sizeof(k_go) - 1U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(locked_file, k_go, sizeof(k_go) - 1U, 0644U, &err),
                  FCI_OK);

    bool locked_perm = false;
    bool unwalkable = test_walk_make_unwalkable(locked, &locked_perm);
    const char *entries[1] = {"main.go"};
    fci_dep_scan_result_t res;
    memset(&res, 0, sizeof(res));
    fci_status_t st = fci_dep_scan(FCI_LANG_GO, ws, entries, 1U, NULL, 0U, NULL,
                                   false, &res, &err);
    bool opaque = res.has_opaque_dep;
    test_walk_restore_dir(locked, locked_perm);

    EXPECT_TRUE(unwalkable);
    EXPECT_EQ_U64((uint64_t)st, (uint64_t)FCI_OK);
    EXPECT_TRUE(opaque);
    fci_dep_scan_result_free(&res);
    (void)fci_remove_tree(root, NULL);
}
/* Archive packing and manifest input hashing fail on unwalkable trees; CAS
 * stats/GC and report listing intentionally remain tolerant. */
void test_walk_files_strict_pack_manifest_and_gc(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], ws[FCI_MAX_PATH];
    char outdir[FCI_MAX_PATH], outfile[FCI_MAX_PATH], locked[FCI_MAX_PATH];
    char locked_file[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_walkpack_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(outdir, sizeof(outdir), ws, "out"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(outfile, sizeof(outfile), outdir, "ok.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(locked, sizeof(locked), outdir, "locked"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(locked_file, sizeof(locked_file), locked, "hidden.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(outdir, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(locked, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(outfile, "ok\n", 3U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(locked_file, "secret\n", 7U, 0644U, &err), FCI_OK);

    bool pack_locked = false;
    bool pack_made = test_walk_make_unwalkable(locked, &pack_locked);
    fci_cas_t cas;
    fci_status_t cas_open_st = fci_cas_open(&cas, cdir, 2U, &err);
    fci_status_t put_st = FCI_ERR_IO;
    if (cas_open_st == FCI_OK) {
        fci_digest_t key;
        static const char k_key[] = "walk-err-pack-key";
        fci_blake3(k_key, sizeof(k_key) - 1U, &key);
        const char *outs[1] = {"out"};
        put_st = fci_cas_put(&cas, &key, "job", ws, outs, 1U, 0, 1ULL,
                             "", 0U, "", 0U, NULL, &err);
    }
    test_walk_restore_dir(locked, pack_locked);
    EXPECT_TRUE(pack_made);
    EXPECT_EQ_U64((uint64_t)cas_open_st, (uint64_t)FCI_OK);
    EXPECT_TRUE(put_st != FCI_OK);

    /* Unwalkable objects subtree: strict CAS stats/GC still succeed because the
     * LRU scan only needs meta/blobs, while report listing is explicitly tolerant. */
    if (cas_open_st == FCI_OK) {
        char obj_locked[FCI_MAX_PATH], obj_file[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(obj_locked, sizeof(obj_locked), cdir, "objects/locked"),
                      FCI_OK);
        EXPECT_EQ_U64(fci_path_join(obj_file, sizeof(obj_file), obj_locked, "x.bin"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(obj_locked, NULL), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(obj_file, "x", 1U, 0644U, &err), FCI_OK);
        bool obj_locked_perm = false;
        bool obj_made = test_walk_make_unwalkable(obj_locked, &obj_locked_perm);

        fci_cas_stats_t stats;
        memset(&stats, 0, sizeof(stats));
        fci_status_t stats_st = fci_cas_stats(&cas, &stats, &err);
        fci_cas_stats_t gcstats;
        memset(&gcstats, 0, sizeof(gcstats));
        fci_status_t gc_st = fci_cas_gc(&cas, ~0ULL, &gcstats, &err);
        fci_report_snapshot_t snap;
        memset(&snap, 0, sizeof(snap));
        fci_status_t report_st = fci_report_collect(cdir, 5U, &snap, &err);
        test_walk_restore_dir(obj_locked, obj_locked_perm);

        EXPECT_TRUE(obj_made);
        EXPECT_EQ_U64((uint64_t)stats_st, (uint64_t)FCI_OK);
        EXPECT_EQ_U64((uint64_t)gc_st, (uint64_t)FCI_OK);
        EXPECT_EQ_U64((uint64_t)report_st, (uint64_t)FCI_OK);
        if (report_st == FCI_OK) {
            fci_report_snapshot_free(&snap);
        }
    }

    /* Manifest input discovery: unreadable directory fails the job instead of
     * hashing a partial tree. Under root/DrvFs the depth fallback becomes
     * uncacheable (FCI_ERR_LIMIT) and still never produces a cache hit. */
    char manws[FCI_MAX_PATH], man_in[FCI_MAX_PATH], man_ok[FCI_MAX_PATH];
    char man_locked[FCI_MAX_PATH], man_secret[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(manws, sizeof(manws), root, "man"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(man_in, sizeof(man_in), manws, "in"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(man_ok, sizeof(man_ok), man_in, "ok.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(man_locked, sizeof(man_locked), man_in, "locked"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(man_secret, sizeof(man_secret), man_locked, "x.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(man_in, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(man_locked, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(man_ok, "ok\n", 3U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(man_secret, "secret\n", 7U, 0644U, &err), FCI_OK);

    bool man_locked_perm = false;
    bool man_made = test_walk_make_unwalkable(man_locked, &man_locked_perm);
    static const char k_json[] =
        "{"
        "  \"name\": \"walk-err-manifest\","
        "  \"cache_dir\": \".cache_walkerr\","
        "  \"jobs\": [{"
        "    \"id\": \"bundle\","
        "    \"shell\": \"echo ok > out.txt\","
        "    \"inputs\": [\"in\"],"
        "    \"outputs\": [\"out.txt\"]"
        "  }]"
        "}";
    fci_pipeline_t p;
    fci_pipeline_t *pp = &p;
    memset(&p, 0, sizeof(p));
    fci_err_t perr;
    fci_err_clear(&perr);
    fci_status_t parse_st =
        fci_manifest_parse_mem(k_json, sizeof(k_json) - 1U, manws, &p, &perr);
    fci_run_summary_t summary;
    memset(&summary, 0, sizeof(summary));
    fci_status_t sched_st = FCI_ERR_IO;
    if (parse_st == FCI_OK) {
        fci_sched_opts_t sopts;
        memset(&sopts, 0, sizeof(sopts));
        sopts.max_workers = 1U;
        sopts.use_cache   = true;
        sopts.fail_fast   = true;
        sched_st = fci_sched_run(pp, &sopts, &summary, &perr);
    }
    test_walk_restore_dir(man_locked, man_locked_perm);

    EXPECT_TRUE(man_made);
    EXPECT_EQ_U64((uint64_t)parse_st, (uint64_t)FCI_OK);
    EXPECT_EQ_U64((uint64_t)sched_st, (uint64_t)FCI_OK);
    if (man_locked_perm) {
        EXPECT_TRUE(!summary.success);
        EXPECT_EQ_U64(summary.jobs_failed, 1U);
        EXPECT_EQ_U64(summary.jobs_cached, 0U);
    } else {
        EXPECT_TRUE(summary.success);
        EXPECT_EQ_U64(summary.jobs_passed, 1U);
        EXPECT_EQ_U64(summary.jobs_cached, 0U);
    }
    fci_run_summary_free(&summary);
    if (parse_st == FCI_OK) {
        fci_pipeline_destroy(&p);
    }
    (void)fci_remove_tree(root, NULL);
}
/* ---- 30. Forced includes (-include/-imacros//FI), #import, #include_next, macro #include (#10) ---- */
void test_forced_includes_import_include_next_and_macro_include(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH];
    char defs_h[FCI_MAX_PATH], trans_h[FCI_MAX_PATH], imp_h[FCI_MAX_PATH];
    char inc1[FCI_MAX_PATH], inc2[FCI_MAX_PATH], c1_h[FCI_MAX_PATH], c2_h[FCI_MAX_PATH];
    char main_fi[FCI_MAX_PATH], main_imp[FCI_MAX_PATH], main_next[FCI_MAX_PATH], main_mac[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_forcedinc_%llu", (unsigned long long)fci_now_ns());

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_path_join(cdir,      sizeof(cdir),      root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(defs_h,    sizeof(defs_h),    root, "defs.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(trans_h,   sizeof(trans_h),   root, "trans.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(imp_h,     sizeof(imp_h),     root, "imp.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(inc1,      sizeof(inc1),      root, "inc1"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(inc2,      sizeof(inc2),      root, "inc2"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(c1_h,      sizeof(c1_h),      inc1, "chain.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(c2_h,      sizeof(c2_h),      inc2, "chain.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_fi,   sizeof(main_fi),   root, "main_fi.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_imp,  sizeof(main_imp),  root, "main_imp.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_next, sizeof(main_next), root, "main_next.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_mac,  sizeof(main_mac),  root, "main_mac.c"), FCI_OK);

    const char *tr1  = "#define FI_VAL 10\n";
    const char *tr2  = "#define FI_VAL 20\n";
    const char *df1  = "#include \"trans.h\"\n";
    const char *im1  = "#define IMP_VAL 31\n";
    const char *im2  = "#define IMP_VAL 32\n";
    const char *ch1  = "#include_next \"chain.h\"\n";
    const char *ch2a = "#define NEXT_VAL 51\n";
    const char *ch2b = "#define NEXT_VAL 52\n";
    const char *s_fi = "int main(void) { return FI_VAL; }\n";
    const char *s_im = "#import \"imp.h\"\nint main(void) { return IMP_VAL; }\n";
    const char *s_nx = "#include \"chain.h\"\nint main(void) { return NEXT_VAL; }\n";
    const char *s_mc = "#include HDR_MACRO\nint main(void) { return IMP_VAL; }\n";

    EXPECT_EQ_U64(fci_write_file_atomic(trans_h,   tr1,  strlen(tr1),  0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(defs_h,    df1,  strlen(df1),  0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(imp_h,     im1,  strlen(im1),  0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(c1_h,      ch1,  strlen(ch1),  0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(c2_h,      ch2a, strlen(ch2a), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(main_fi,   s_fi, strlen(s_fi), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(main_imp,  s_im, strlen(s_im), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(main_next, s_nx, strlen(s_nx), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(main_mac,  s_mc, strlen(s_mc), 0644U, &err), FCI_OK);

    /* Part A: dep_scan forced_includes (including transitive include inside forced header) */
    {
        const char *ent[1] = {"main_fi.c"};
        const char *fis[1] = {"defs.h"};
        fci_dep_scan_c_opts_t opts;
        memset(&opts, 0, sizeof(opts));
        opts.forced_includes      = fis;
        opts.forced_include_count = 1U;
        fci_dep_scan_result_t r1, r2, rmiss;
        memset(&r1, 0, sizeof(r1));
        memset(&r2, 0, sizeof(r2));
        memset(&rmiss, 0, sizeof(rmiss));
        EXPECT_EQ_U64(fci_dep_scan_ex(FCI_LANG_C, root, ent, 1U, NULL, 0U, &opts, NULL, false, &r1, &err), FCI_OK);
        EXPECT_EQ_U64(r1.files_scanned, 3U); /* main_fi.c + defs.h + trans.h */
        EXPECT_TRUE(!r1.has_computed_include);

        EXPECT_EQ_U64(fci_write_file_atomic(trans_h, tr2, strlen(tr2), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_dep_scan_ex(FCI_LANG_C, root, ent, 1U, NULL, 0U, &opts, NULL, false, &r2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&r1.combined_digest, &r2.combined_digest));

        /* Missing forced include MUST return FCI_ERR_NOTFOUND */
        const char *bad_fis[1] = {"does_not_exist.h"};
        opts.forced_includes = bad_fis;
        EXPECT_EQ_U64(fci_dep_scan_ex(FCI_LANG_C, root, ent, 1U, NULL, 0U, &opts, NULL, false, &rmiss, &err),
                      FCI_ERR_NOTFOUND);

        fci_dep_scan_result_free(&r1);
        fci_dep_scan_result_free(&r2);
        fci_dep_scan_result_free(&rmiss);
        EXPECT_EQ_U64(fci_write_file_atomic(trans_h, tr1, strlen(tr1), 0644U, &err), FCI_OK);
    }

    /* Part B: dep_scan #import, #include_next, and computed macro #include */
    {
        const char *e_im[1] = {"main_imp.c"};
        fci_dep_scan_result_t ri1, ri2;
        memset(&ri1, 0, sizeof(ri1)); memset(&ri2, 0, sizeof(ri2));
        EXPECT_EQ_U64(fci_dep_scan_c(root, e_im, 1U, NULL, 0U, false, &ri1, &err), FCI_OK);
        EXPECT_EQ_U64(ri1.files_scanned, 2U);
        EXPECT_EQ_U64(fci_write_file_atomic(imp_h, im2, strlen(im2), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_dep_scan_c(root, e_im, 1U, NULL, 0U, false, &ri2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&ri1.combined_digest, &ri2.combined_digest));
        fci_dep_scan_result_free(&ri1);
        fci_dep_scan_result_free(&ri2);
        EXPECT_EQ_U64(fci_write_file_atomic(imp_h, im1, strlen(im1), 0644U, &err), FCI_OK);

        const char *e_nx[1]  = {"main_next.c"};
        const char *idirs[2] = {"inc1", "inc2"};
        fci_dep_scan_result_t rn1, rn2;
        memset(&rn1, 0, sizeof(rn1)); memset(&rn2, 0, sizeof(rn2));
        EXPECT_EQ_U64(fci_dep_scan_c(root, e_nx, 1U, idirs, 2U, false, &rn1, &err), FCI_OK);
        EXPECT_EQ_U64(rn1.files_scanned, 3U); /* main_next.c + inc1/chain.h + inc2/chain.h */
        EXPECT_EQ_U64(fci_write_file_atomic(c2_h, ch2b, strlen(ch2b), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_dep_scan_c(root, e_nx, 1U, idirs, 2U, false, &rn2, &err), FCI_OK);
        EXPECT_TRUE(!fci_digest_eq(&rn1.combined_digest, &rn2.combined_digest));
        fci_dep_scan_result_free(&rn1);
        fci_dep_scan_result_free(&rn2);

        const char *e_mc[1] = {"main_mac.c"};
        fci_dep_scan_result_t rm;
        memset(&rm, 0, sizeof(rm));
        EXPECT_EQ_U64(fci_dep_scan_c(root, e_mc, 1U, NULL, 0U, false, &rm, &err), FCI_OK);
        EXPECT_TRUE(rm.has_computed_include);
        fci_dep_scan_result_free(&rm);
    }

    /* Part C: End-to-end ccache tests for -include / /FI, #import, and computed #include bypass */
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;

#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe_argv[2] = {cc, "--version"};
    fci_proc_spec_t pspec; memset(&pspec, 0, sizeof(pspec));
    pspec.argv = probe_argv; pspec.argc = 2U;
    fci_proc_result_t pres;
    bool has_cc = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
    fci_proc_result_free(&pres);
    if (has_cc) {
        char obj[FCI_MAX_PATH], exe[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "fi.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "fi_bin"), FCI_OK);
        const char *link_argv[4] = {cc, obj, "-o", exe};
        const char *run_argv[1]  = {exe};

        /* 1. -include defs.h (with transitive trans.h mutation) */
        const char *fi_argv[7] = {cc, "-c", main_fi, "-include", defs_h, "-o", obj};
        fci_ccache_stats_t s1, s2, s3;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, fi_argv, 7U, &s1, &err), FCI_OK);
        EXPECT_TRUE(s1.cacheable && !s1.cache_hit && s1.exit_code == 0);
        {
            fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls)); ls.argv = link_argv; ls.argc = 4U;
            fci_proc_result_t lr; EXPECT_EQ_U64(fci_proc_run(&ls, &lr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)lr.exit_code, 0U); fci_proc_result_free(&lr);
            fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs)); rs.argv = run_argv; rs.argc = 1U;
            fci_proc_result_t rr; EXPECT_EQ_U64(fci_proc_run(&rs, &rr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)rr.exit_code, 10U); fci_proc_result_free(&rr);
        }
        (void)fci_remove_file(obj);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, fi_argv, 7U, &s2, &err), FCI_OK);
        EXPECT_TRUE(s2.cache_hit && s2.exit_code == 0);

        EXPECT_EQ_U64(fci_write_file_atomic(trans_h, tr2, strlen(tr2), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, fi_argv, 7U, &s3, &err), FCI_OK);
        EXPECT_TRUE(!s3.cache_hit && s3.exit_code == 0);
        {
            fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls)); ls.argv = link_argv; ls.argc = 4U;
            fci_proc_result_t lr; EXPECT_EQ_U64(fci_proc_run(&ls, &lr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)lr.exit_code, 0U); fci_proc_result_free(&lr);
            fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs)); rs.argv = run_argv; rs.argc = 1U;
            fci_proc_result_t rr; EXPECT_EQ_U64(fci_proc_run(&rs, &rr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)rr.exit_code, 20U); fci_proc_result_free(&rr);
        }

        /* 2. #import "imp.h" end-to-end invalidation */
        const char *im_argv[6] = {cc, "-Wno-deprecated", "-c", main_imp, "-o", obj};
        fci_ccache_stats_t si1, si2, si3;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, im_argv, 6U, &si1, &err), FCI_OK);
        EXPECT_TRUE(si1.cacheable && !si1.cache_hit && si1.exit_code == 0);
        (void)fci_remove_file(obj);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, im_argv, 6U, &si2, &err), FCI_OK);
        EXPECT_TRUE(si2.cache_hit && si2.exit_code == 0);

        EXPECT_EQ_U64(fci_write_file_atomic(imp_h, im2, strlen(im2), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, im_argv, 6U, &si3, &err), FCI_OK);
        EXPECT_TRUE(!si3.cache_hit && si3.exit_code == 0);
        {
            fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls)); ls.argv = link_argv; ls.argc = 4U;
            fci_proc_result_t lr; EXPECT_EQ_U64(fci_proc_run(&ls, &lr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)lr.exit_code, 0U); fci_proc_result_free(&lr);
            fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs)); rs.argv = run_argv; rs.argc = 1U;
            fci_proc_result_t rr; EXPECT_EQ_U64(fci_proc_run(&rs, &rr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)rr.exit_code, 32U); fci_proc_result_free(&rr);
        }

        /* 3. Computed #include HDR_MACRO is cached safely via compiler-exact depfiles
         *    and invalidates when the included header changes. */
        const char *mc_argv[6] = {cc, "-DHDR_MACRO=\"imp.h\"", "-c", main_mac, "-o", obj};
        fci_ccache_stats_t sm1, sm2, sm3;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, mc_argv, 6U, &sm1, &err), FCI_OK);
        EXPECT_TRUE(sm1.cacheable && !sm1.cache_hit && sm1.exit_code == 0);
        (void)fci_remove_file(obj);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, mc_argv, 6U, &sm2, &err), FCI_OK);
        EXPECT_TRUE(sm2.cacheable && sm2.cache_hit && sm2.exit_code == 0);
        const char *im3 = "#define IMP_VAL 44\n";
        EXPECT_EQ_U64(fci_write_file_atomic(imp_h, im3, strlen(im3), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, mc_argv, 6U, &sm3, &err), FCI_OK);
        EXPECT_TRUE(sm3.cacheable && !sm3.cache_hit && sm3.exit_code == 0);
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
        char obj[FCI_MAX_PATH], exe[FCI_MAX_PATH], fi_abs[FCI_MAX_PATH];
        char fo_arg[FCI_MAX_PATH + 8U], fe_arg[FCI_MAX_PATH + 8U], fi_arg[FCI_MAX_PATH + 8U];
        char cwd[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "fi.obj"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "fi.exe"), FCI_OK);
        /* cl resolves a relative /FI path against the source directory, not cwd. */
        EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(fi_abs, sizeof(fi_abs), cwd, defs_h), FCI_OK);
        (void)snprintf(fo_arg, sizeof(fo_arg), "/Fo:%s", obj);
        (void)snprintf(fe_arg, sizeof(fe_arg), "/Fe:%s", exe);
        (void)snprintf(fi_arg, sizeof(fi_arg), "/FI%s",  fi_abs);
        const char *cl_argv[6]   = {"cl", "/nologo", "/c", fi_arg, main_fi, fo_arg};
        const char *link_argv[4] = {"cl", "/nologo", obj, fe_arg};
        const char *run_argv[1]  = {exe};
        fci_ccache_stats_t s1, s2, s3;

        EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 6U, &s1, &err), FCI_OK);
        EXPECT_TRUE(s1.cacheable && !s1.cache_hit && s1.exit_code == 0);
        {
            fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls)); ls.argv = link_argv; ls.argc = 4U;
            fci_proc_result_t lr; EXPECT_EQ_U64(fci_proc_run(&ls, &lr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)lr.exit_code, 0U); fci_proc_result_free(&lr);
            fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs)); rs.argv = run_argv; rs.argc = 1U;
            fci_proc_result_t rr; EXPECT_EQ_U64(fci_proc_run(&rs, &rr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)rr.exit_code, 10U); fci_proc_result_free(&rr);
        }
        (void)fci_remove_file(obj);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 6U, &s2, &err), FCI_OK);
        EXPECT_TRUE(s2.cache_hit && s2.exit_code == 0);

        EXPECT_EQ_U64(fci_write_file_atomic(trans_h, tr2, strlen(tr2), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 6U, &s3, &err), FCI_OK);
        EXPECT_TRUE(!s3.cache_hit && s3.exit_code == 0);
        {
            fci_proc_spec_t ls; memset(&ls, 0, sizeof(ls)); ls.argv = link_argv; ls.argc = 4U;
            fci_proc_result_t lr; EXPECT_EQ_U64(fci_proc_run(&ls, &lr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)lr.exit_code, 0U); fci_proc_result_free(&lr);
            fci_proc_spec_t rs; memset(&rs, 0, sizeof(rs)); rs.argv = run_argv; rs.argc = 1U;
            fci_proc_result_t rr; EXPECT_EQ_U64(fci_proc_run(&rs, &rr, NULL), FCI_OK);
            EXPECT_EQ_U64((uint64_t)rr.exit_code, 20U); fci_proc_result_free(&rr);
        }

        /* Computed #include HDR_MACRO is cached safely via /showIncludes on MSVC too */
        const char *mc_argv[6] = {"cl", "/nologo", "/c", "/DHDR_MACRO=\"imp.h\"", main_mac, fo_arg};
        fci_ccache_stats_t sm1, sm2, sm3;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, mc_argv, 6U, &sm1, &err), FCI_OK);
        EXPECT_TRUE(sm1.cacheable && !sm1.cache_hit && sm1.exit_code == 0);
        (void)fci_remove_file(obj);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, mc_argv, 6U, &sm2, &err), FCI_OK);
        EXPECT_TRUE(sm2.cacheable && sm2.cache_hit && sm2.exit_code == 0);
        const char *im3 = "#define IMP_VAL 44\n";
        EXPECT_EQ_U64(fci_write_file_atomic(imp_h, im3, strlen(im3), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, mc_argv, 6U, &sm3, &err), FCI_OK);
        EXPECT_TRUE(sm3.cacheable && !sm3.cache_hit && sm3.exit_code == 0);
    }
#endif

    (void)fci_remove_tree(root, NULL);
}
/* #120 bugs #1 & #10: statcache hash_buffer locking + flush dirty preservation */
void test_statcache_hash_buffer_mt_and_flush_dirty(void) {
    char root[FCI_MAX_PATH], sc_fast_path[FCI_MAX_PATH], sc_sample_path[FCI_MAX_PATH];
    char sc_dir_path[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_sc120_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sc_fast_path, sizeof(sc_fast_path), root, "fast.sc"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sc_sample_path, sizeof(sc_sample_path), root, "sample.sc"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sc_dir_path, sizeof(sc_dir_path), root, "blocked.sc"), FCI_OK);

    char    paths[8][FCI_MAX_PATH];
    uint8_t payloads[8][64];
    fci_err_t err;
    fci_err_clear(&err);
    for (size_t k = 0U; k < 8U; ++k) {
        char fname[32];
        (void)snprintf(fname, sizeof(fname), "f_%zu.bin", k);
        EXPECT_EQ_U64(fci_path_join(paths[k], sizeof(paths[k]), root, fname), FCI_OK);
        for (size_t b = 0U; b < 64U; ++b) {
            payloads[k][b] = (uint8_t)((k * 31U + b * 7U + 3U) & 0xFFU);
        }
        EXPECT_EQ_U64(fci_write_file_atomic(paths[k], payloads[k], 64U, 0644U, &err), FCI_OK);
    }

    /* Concurrent FAST (promoted to SAMPLE on Windows) and SAMPLE stress */
    for (int mode = 0; mode < 2; ++mode) {
        const char *sc_file = (mode == 0) ? sc_fast_path : sc_sample_path;
        fci_statcache_t *sc = fci_statcache_open(sc_file);
        EXPECT_TRUE(sc != NULL);
        fci_statcache_set_verify(sc, mode == 0 ? FCI_STATCACHE_FAST : FCI_STATCACHE_SAMPLE);

        sc_mt_buf_ctx_t ctx;
        memset(&ctx, 0, sizeof(ctx));
        ctx.sc         = sc;
        ctx.paths      = paths;
        ctx.data       = payloads;
        ctx.file_count = 8U;

        fci_thread_t *th[4];
        for (size_t t = 0U; t < 4U; ++t) {
            th[t] = fci_thread_create(sc_mt_buf_worker, &ctx);
            EXPECT_TRUE(th[t] != NULL);
        }
        for (size_t t = 0U; t < 4U; ++t) {
            fci_thread_join(th[t]);
        }
        EXPECT_EQ_U64((uint64_t)ctx.errors, 0U);

        /* SAMPLE mode must detect mutated buffer content even with matching stat */
        if (mode == 1) {
            uint8_t tampered[64];
            memcpy(tampered, payloads[0], 64U);
            tampered[0] ^= 0x5AU;
            fci_digest_t got, exp;
            bool hit = true;
            fci_statcache_hash_buffer_ex(sc, paths[0], tampered, 64U, NULL, &got, &hit);
            fci_blake3(tampered, 64U, &exp);
            EXPECT_TRUE(!hit);
            EXPECT_TRUE(fci_digest_eq(&got, &exp));
            fci_statcache_stats_t sstat;
            fci_statcache_stats(sc, &sstat);
            EXPECT_TRUE(sstat.tamper_detected >= 1U);
        }

        EXPECT_EQ_U64(fci_statcache_flush(sc, &err), FCI_OK);
        fci_statcache_close(sc);
    }

    /* Flush failure must preserve sc->dirty so a subsequent flush writes the file. */
    EXPECT_EQ_U64(fci_mkdir_p(sc_dir_path, &err), FCI_OK);
    fci_statcache_t *sc_fail = fci_statcache_open(sc_dir_path);
    EXPECT_TRUE(sc_fail != NULL);
    fci_digest_t d0;
    bool hit0 = false;
    EXPECT_EQ_U64(fci_statcache_hash_file(sc_fail, paths[0], &d0, NULL, &hit0, &err), FCI_OK);
    EXPECT_TRUE(fci_statcache_flush(sc_fail, &err) != FCI_OK);
    /* Remove the blocking directory; second flush must still be dirty and persist. */
    EXPECT_EQ_U64(fci_remove_tree(sc_dir_path, &err), FCI_OK);
    EXPECT_EQ_U64(fci_statcache_flush(sc_fail, &err), FCI_OK);
    EXPECT_TRUE(fci_is_regular_file(sc_dir_path));
    fci_statcache_close(sc_fail);

    (void)fci_remove_tree(root, NULL);
}
/* ---- 36. Issue #121 regressions: OS PAL, dep_scan, ccache, sched, remote CAS, report, bench ---- */
void test_os_pal_edge_cases_audit(void) {
    char root[FCI_MAX_PATH], reg[FCI_MAX_PATH], sub[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_os121_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(reg, sizeof(reg), root, "plain.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sub, sizeof(sub), reg, "child"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *payload = "keep-me-intact\n";
    EXPECT_EQ_U64(fci_write_file_atomic(reg, payload, strlen(payload), 0644U, &err), FCI_OK);

    /* fci_mkdir_p on an existing regular file (and below it) MUST fail */
    EXPECT_TRUE(fci_mkdir_p(reg, &err) != FCI_OK);
    EXPECT_TRUE(fci_mkdir_p(sub, &err) != FCI_OK);

    /* fci_link_or_copy_file(src, src) MUST preserve file contents intact */
    EXPECT_EQ_U64(fci_link_or_copy_file(reg, reg, &err), FCI_OK);
    uint8_t *got = NULL;
    size_t   glen = 0U;
    EXPECT_EQ_U64(fci_read_file(reg, 4096U, &got, &glen, &err), FCI_OK);
    EXPECT_EQ_U64(glen, strlen(payload));
    EXPECT_TRUE(got != NULL && memcmp(got, payload, glen) == 0);
    free(got);

    /* fci_proc_run MUST reject invalid spec.env entries (NULL, empty, or '=' in key) */
#if defined(FCI_OS_WINDOWS)
    const char *pargv[3] = {"cmd.exe", "/c", "echo ok"};
    size_t      pargc    = 3U;
#else
    const char *pargv[3] = {"/bin/sh", "-c", "echo ok"};
    size_t      pargc    = 3U;
#endif
    fci_env_kv_t bad_envs[3] = {
        {NULL, "v"},
        {"", "v"},
        {"BAD=KEY", "v"}
    };
    for (size_t i = 0U; i < 3U; ++i) {
        fci_proc_spec_t spec;
        memset(&spec, 0, sizeof(spec));
        spec.argv      = pargv;
        spec.argc      = pargc;
        spec.env       = &bad_envs[i];
        spec.env_count = 1U;
        fci_proc_result_t res;
        memset(&res, 0, sizeof(res));
        fci_err_clear(&err);
        EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_ERR_INVAL);
        fci_proc_result_free(&res);
    }

    (void)fci_remove_tree(root, NULL);
}
/* Shared segment-aware parent-reference detection: legitimate names containing
 * ".." substrings/segments (libfoo..a, a..b.c, cache..v1, ...) must work across
 * OS/PAL, statcache, CAS, ccache, remote CAS and dist archives, while actual
 * ".." traversal segments remain rejected everywhere. */
void test_dotdot_path_false_positives_and_parent_refs(void) {
    /* 1. Shared helper and edge cases (both '/' and '\\' separators). */
    EXPECT_TRUE(!fci_path_has_parent_ref(NULL));
    EXPECT_TRUE(!fci_path_has_parent_ref(""));

    const char *legit_paths[] = {
        "libfoo..a", "a..b.c", "cache..v1", "work..dir",
        "....", ". .", "..a", "a..", "a...b", ".", ".. .", ". ..", ".. /x",
        "dir/foo..bar/baz..qux.c", "a/.../b", "a/. ./b", "a/.. /b",
        "a/b..", "a/", "a//b", "trailing/",
        "/abs/cache..v1/libfoo..a",
        "C:\\cache..v1\\libfoo..a", "C:\\work..dir\\a..b.c",
        "C:/work..dir/a..b.c",
        "\\\\server\\share\\cache..v1\\libfoo..a",
        "\\\\?\\C:\\work..dir\\a..b.c",
        "https://host/cache..v1/libfoo..a", "file:///tmp/cache..v1"
    };
    for (size_t i = 0U; i < sizeof(legit_paths) / sizeof(legit_paths[0]); ++i) {
        EXPECT_TRUE(!fci_path_has_parent_ref(legit_paths[i]));
    }

    const char *parent_paths[] = {
        "..", "../x", "a/../b", "a\\..\\b", "a/..", "a\\..", "..\\x",
        "/..", "/../x", "C:\\..\\x", "C:\\a\\..\\b", "C:/a/../b",
        "\\\\server\\share\\..\\x", "\\\\?\\C:\\a\\..\\b",
        "a/../", "a\\..\\", "https://host/a/../b", "file:///tmp/a/../b",
        "a/..\\b"
    };
    for (size_t i = 0U; i < sizeof(parent_paths) / sizeof(parent_paths[0]); ++i) {
        EXPECT_TRUE(fci_path_has_parent_ref(parent_paths[i]));
    }

    /* 2. OS path helpers: safe_rel keeps absolute/drive restrictions and is
     * segment-aware; glob/join/file-lock accept ".." substrings only. */
    EXPECT_TRUE(fci_path_is_safe_rel("src/main.c"));
    EXPECT_TRUE(fci_path_is_safe_rel("libfoo..a"));
    EXPECT_TRUE(fci_path_is_safe_rel("a..b.c"));
    EXPECT_TRUE(fci_path_is_safe_rel("cache..v1/libfoo..a"));
    EXPECT_TRUE(fci_path_is_safe_rel("...."));
    EXPECT_TRUE(fci_path_is_safe_rel(". ."));
    EXPECT_TRUE(fci_path_is_safe_rel("..a"));
    EXPECT_TRUE(fci_path_is_safe_rel("a.."));
    EXPECT_TRUE(fci_path_is_safe_rel("flags..rsp"));
    EXPECT_TRUE(fci_path_is_safe_rel("sub/flags..rsp"));
    EXPECT_TRUE(fci_path_is_safe_rel("dir\\a..b"));
    EXPECT_TRUE(fci_path_is_safe_rel("a/"));
    EXPECT_TRUE(fci_path_is_safe_rel("a//b"));
    EXPECT_TRUE(!fci_path_is_safe_rel(""));
    EXPECT_TRUE(!fci_path_is_safe_rel(".."));
    EXPECT_TRUE(!fci_path_is_safe_rel("../secret"));
    EXPECT_TRUE(!fci_path_is_safe_rel("a/../../etc/passwd"));
    EXPECT_TRUE(!fci_path_is_safe_rel("a/../b"));
    EXPECT_TRUE(!fci_path_is_safe_rel("a\\..\\b"));
    EXPECT_TRUE(!fci_path_is_safe_rel("a/.."));
    EXPECT_TRUE(!fci_path_is_safe_rel("flags/../flags..rsp"));
    EXPECT_TRUE(!fci_path_is_safe_rel("/libfoo..a"));
    EXPECT_TRUE(!fci_path_is_safe_rel("\\libfoo..a"));
    EXPECT_TRUE(!fci_path_is_safe_rel("C:/libfoo..a"));
    EXPECT_TRUE(!fci_path_is_safe_rel("C:libfoo..a"));

    EXPECT_TRUE(fci_glob_match("**/*.c", "work..dir/a..b.c"));
    EXPECT_TRUE(fci_glob_match("src/**", "src/..../libfoo..a"));
    EXPECT_TRUE(!fci_glob_match("src/**", "src/../libfoo..a"));
    EXPECT_TRUE(!fci_glob_match("src/**", "src\\..\\libfoo..a"));

    char joined[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(joined, sizeof(joined), "cache..v1", "libfoo..a"), FCI_OK);
    EXPECT_STREQ(joined, "cache..v1/libfoo..a");

    char root[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_dotdot_%llu",
                   (unsigned long long)fci_now_ns());
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);

    {
        char lock_dir[FCI_MAX_PATH], lock_ok[FCI_MAX_PATH], lock_bad[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(lock_dir, sizeof(lock_dir), root, "cache..v1"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(lock_dir, &err), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(lock_ok, sizeof(lock_ok), lock_dir, "lock..file"), FCI_OK);
        fci_file_lock_t lk;
        memset(&lk, 0, sizeof(lk));
        EXPECT_TRUE(fci_file_lock_acquire(lock_ok, &lk));
        fci_file_lock_release(&lk);
        EXPECT_EQ_U64(fci_path_join(lock_bad, sizeof(lock_bad), lock_dir,
                                    "../escape..lock"), FCI_OK);
        fci_file_lock_t lk_bad;
        memset(&lk_bad, 0, sizeof(lk_bad));
        EXPECT_TRUE(!fci_file_lock_acquire(lock_bad, &lk_bad));
    }

    /* Dist worker allowlists validate exact segments, not substrings. */
    EXPECT_TRUE(fci_dist_worker_arg_safe("-march=x86..64"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-march=../evil"));
    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("c", "archive", "-Ilibfoo..a"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("c", "archive", "-I.."));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("c", "archive", "-I../evil"));
    {
        const char *sys_ok = "#include <libfoo..a.h>\n";
        const char *sys_bad = "#include <a/../b.h>\n";
        EXPECT_TRUE(fci_dist_worker_archive_source_safe(
            (const uint8_t *)sys_ok, strlen(sys_ok), false));
        EXPECT_TRUE(!fci_dist_worker_archive_source_safe(
            (const uint8_t *)sys_bad, strlen(sys_bad), false));
    }

    /* 3. Statcache: cache root/file names with ".." substrings work; real ".."
     * segments are rejected by fci_statcache_verify_record. */
    {
        char sc_dir[FCI_MAX_PATH], sc_path[FCI_MAX_PATH];
        char work_dir[FCI_MAX_PATH], sc_file[FCI_MAX_PATH];
        char bad_fwd[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(sc_dir, sizeof(sc_dir), root, "cache..v1"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(sc_path, sizeof(sc_path), sc_dir, "statcache.bin"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(work_dir, sizeof(work_dir), root, "work..dir"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(work_dir, &err), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(sc_file, sizeof(sc_file), work_dir, "libfoo..a"), FCI_OK);
        const char *spayload = "statcache-dotdot-payload-v1\n";
        EXPECT_EQ_U64(fci_write_file_atomic(sc_file, spayload, strlen(spayload), 0644U, &err),
                      FCI_OK);

        fci_statcache_t *sc = fci_statcache_open(sc_path);
        EXPECT_TRUE(sc != NULL);
        fci_digest_t sd;
        bool shit = true;
        EXPECT_EQ_U64(fci_statcache_hash_file_ex(sc, sc_file, FCI_STATCACHE_SAMPLE,
                                                 &sd, NULL, &shit, &err), FCI_OK);
        EXPECT_TRUE(!shit);
        EXPECT_EQ_U64(fci_statcache_flush(sc, &err), FCI_OK);
        fci_statcache_close(sc);

        sc = fci_statcache_open(sc_path);
        EXPECT_TRUE(sc != NULL);
        fci_statcache_record_t rec;
        memset(&rec, 0, sizeof(rec));
        EXPECT_TRUE(fci_statcache_get_record(sc, sc_file, &rec));
        uint8_t skey[FCI_BLAKE3_OUT_LEN];
        memset(skey, 0, sizeof(skey));
        fci_statcache_get_sample_key(sc, skey);
        EXPECT_TRUE(fci_statcache_verify_record(sc_file, skey, FCI_STATCACHE_SAMPLE, &rec));
        EXPECT_TRUE(fci_statcache_verify_record(sc_file, skey, FCI_STATCACHE_STRICT, &rec));

        EXPECT_EQ_U64(fci_path_join(bad_fwd, sizeof(bad_fwd), work_dir,
                                    "../libfoo..a"), FCI_OK);
        const char *bad_bsl = "work..dir\\..\\libfoo..a";
        EXPECT_TRUE(!fci_statcache_verify_record(bad_fwd, skey, FCI_STATCACHE_SAMPLE, &rec));
        EXPECT_TRUE(!fci_statcache_verify_record(bad_fwd, skey, FCI_STATCACHE_STRICT, &rec));
        EXPECT_TRUE(!fci_statcache_verify_record(bad_bsl, skey, FCI_STATCACHE_SAMPLE, &rec));
        fci_statcache_close(sc);
    }

    /* 4. CAS blob/action/metadata paths and quarantine with ".." substrings. */
    {
        char cas_root[FCI_MAX_PATH], cas_src[FCI_MAX_PATH], restore_path[FCI_MAX_PATH];
        char ws2[FCI_MAX_PATH], out2[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(cas_root, sizeof(cas_root), root,
                                    "cache..v1/cas..store"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(cas_src, sizeof(cas_src), root,
                                    "work..dir/libfoo..a"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(restore_path, sizeof(restore_path), root,
                                    "work..dir/restored..blob"), FCI_OK);

        fci_cas_t cas;
        EXPECT_EQ_U64(fci_cas_open(&cas, cas_root, 1U, &err), FCI_OK);

        const char *bpayload = "cas-dotdot-blob-payload";
        fci_digest_t bkey;
        fci_blake3(bpayload, strlen(bpayload), &bkey);
        EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas, &bkey, bpayload, strlen(bpayload), &err),
                      FCI_OK);
        EXPECT_TRUE(fci_cas_has_blob(&cas, &bkey));
        bool bhit = false;
        EXPECT_EQ_U64(fci_cas_get_blob(&cas, &bkey, restore_path, &bhit, &err), FCI_OK);
        EXPECT_TRUE(bhit);
        uint8_t *bd = NULL;
        size_t   bl = 0U;
        EXPECT_EQ_U64(fci_read_file(restore_path, 4096U, &bd, &bl, &err), FCI_OK);
        EXPECT_TRUE(bd != NULL && bl == strlen(bpayload) &&
                    memcmp(bd, bpayload, bl) == 0);
        free(bd);

        const char *fpayload = "cas-file-blob-payload-v1\n";
        EXPECT_EQ_U64(fci_write_file_atomic(cas_src, fpayload, strlen(fpayload), 0644U, &err),
                      FCI_OK);
        fci_digest_t fkey;
        fci_blake3(fpayload, strlen(fpayload), &fkey);
        EXPECT_EQ_U64(fci_cas_put_blob(&cas, &fkey, cas_src, &err), FCI_OK);
        EXPECT_TRUE(fci_cas_has_blob(&cas, &fkey));

        /* Action metadata + archive roundtrip and quarantine under cache..v1. */
        const char *apayload = "cas-action-output-libfoo..a\n";
        EXPECT_EQ_U64(fci_write_file_atomic(cas_src, apayload, strlen(apayload), 0644U, &err),
                      FCI_OK);
        fci_digest_t akey;
        fci_blake3("action..key", 10U, &akey);
        const char *outs[1] = {"libfoo..a"};
        char work_ws[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(work_ws, sizeof(work_ws), root, "work..dir"), FCI_OK);
        EXPECT_EQ_U64(fci_cas_put(&cas, &akey, "job..id", work_ws,
                                  outs, 1U, 0, 2ULL, "out..log", 8U, "err..log", 8U,
                                  NULL, &err), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(ws2, sizeof(ws2), root,
                                    "cache..v1/restore..ws"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(ws2, &err), FCI_OK);
        fci_cas_restore_t rest;
        memset(&rest, 0, sizeof(rest));
        EXPECT_EQ_U64(fci_cas_get(&cas, &akey, ws2, &rest, &err), FCI_OK);
        EXPECT_TRUE(rest.hit);
        EXPECT_EQ_U64(fci_path_join(out2, sizeof(out2), ws2, "libfoo..a"), FCI_OK);
        uint8_t *ad = NULL;
        size_t   al = 0U;
        EXPECT_EQ_U64(fci_read_file(out2, 4096U, &ad, &al, &err), FCI_OK);
        EXPECT_TRUE(ad != NULL && al == strlen(apayload) &&
                    memcmp(ad, apayload, al) == 0);
        free(ad);
        fci_cas_restore_free(&rest);

        EXPECT_EQ_U64(fci_cas_quarantine_key(&cas, &akey, "test..reason", &err), FCI_OK);
        fci_cas_stats_t cstats;
        EXPECT_EQ_U64(fci_cas_stats(&cas, &cstats, &err), FCI_OK);
        EXPECT_EQ_U64(cstats.quarantined_entries, 1U);

        /* Real ".." segments in CAS root/blob/action/metadata paths are rejected. */
        fci_cas_t bad_cas;
        memset(&bad_cas, 0, sizeof(bad_cas));
        const char *bad_root = "cache..v1/../cas_escape";
        EXPECT_TRUE(fci_cas_open(&bad_cas, bad_root, 1U, &err) != FCI_OK);
        bad_cas = cas;
        memcpy(bad_cas.root_dir, bad_root, strlen(bad_root) + 1U);
        EXPECT_EQ_U64(fci_cas_put_blob_mem(&bad_cas, &bkey, bpayload, strlen(bpayload),
                                           &err), FCI_ERR_INVAL);
        EXPECT_TRUE(!fci_cas_has_blob(&bad_cas, &bkey));
        EXPECT_EQ_U64(fci_cas_get_blob(&bad_cas, &bkey, restore_path, &bhit, &err),
                      FCI_ERR_INVAL);
        EXPECT_EQ_U64(fci_cas_put(&bad_cas, &akey, "job", work_ws,
                                  outs, 1U, 0, 1ULL, "", 0U, "", 0U, NULL, &err),
                      FCI_ERR_INVAL);
        EXPECT_EQ_U64(fci_cas_quarantine_key(&bad_cas, &akey, "x", &err), FCI_ERR_INVAL);
    }

    /* 5. Remote CAS file:// URLs/options and paths with ".." substrings; real
     * ".." URL segments are rejected at parse time. */
    {
        char remote_dir[FCI_MAX_PATH], remote_url[FCI_MAX_PATH + 16U];
        char local_dir[FCI_MAX_PATH], fetch_dir[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(remote_dir, sizeof(remote_dir), root,
                                    "cache..v1/remote..store"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(local_dir, sizeof(local_dir), root,
                                    "work..dir/local..cas"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(fetch_dir, sizeof(fetch_dir), root,
                                    "cache..v1/fetch..cas"), FCI_OK);
        (void)snprintf(remote_url, sizeof(remote_url), "file://%s", remote_dir);

        fci_cas_t lcas, fcas;
        EXPECT_EQ_U64(fci_cas_open(&lcas, local_dir, 1U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_cas_open(&fcas, fetch_dir, 1U, &err), FCI_OK);
        const char *rpayload = "remote-dotdot-blob-payload";
        fci_digest_t rkey;
        fci_blake3(rpayload, strlen(rpayload), &rkey);
        EXPECT_EQ_U64(fci_cas_put_blob_mem(&lcas, &rkey, rpayload, strlen(rpayload), &err),
                      FCI_OK);

        fci_remote_cas_opts_t ropts;
        memset(&ropts, 0, sizeof(ropts));
        ropts.url        = remote_url;
        ropts.timeout_ms = 5000U;
        fci_remote_cas_t *rc = fci_remote_cas_open(&ropts, &err);
        EXPECT_TRUE(rc != NULL);
        EXPECT_EQ_U64(fci_remote_cas_push_blob_checked(rc, &lcas, &rkey), FCI_OK);
        bool rhit = false;
        EXPECT_EQ_U64(fci_remote_cas_fetch_blob(rc, &fcas, &rkey, &rhit), FCI_OK);
        EXPECT_TRUE(rhit);
        uint8_t *rd = NULL;
        size_t   rl = 0U;
        bool     rgot = false;
        EXPECT_EQ_U64(fci_cas_read_blob(&fcas, &rkey, 4096U, &rd, &rl, &rgot, &err), FCI_OK);
        EXPECT_TRUE(rgot && rd != NULL && rl == strlen(rpayload) &&
                    memcmp(rd, rpayload, rl) == 0);
        free(rd);
        fci_remote_cas_close(rc);

        fci_remote_cas_opts_t hopts;
        memset(&hopts, 0, sizeof(hopts));
        hopts.url = "http://127.0.0.1:1/cache..v1/libfoo..a";
        fci_remote_cas_t *hc = fci_remote_cas_open(&hopts, &err);
        EXPECT_TRUE(hc != NULL);
        if (hc != NULL) fci_remote_cas_close(hc);

        const char *bad_urls[] = {
            "file:///tmp/cache/../escape",
            "file:///tmp/cache\\..\\escape",
            "file:///tmp/..",
            "http://127.0.0.1:1/cache/../escape",
            "https://127.0.0.1:1/cache/../escape",
            "http://127.0.0.1:1/.."
        };
        for (size_t i = 0U; i < sizeof(bad_urls) / sizeof(bad_urls[0]); ++i) {
            fci_remote_cas_opts_t bopts;
            memset(&bopts, 0, sizeof(bopts));
            bopts.url = bad_urls[i];
            fci_err_clear(&err);
            EXPECT_TRUE(fci_remote_cas_open(&bopts, &err) == NULL);
        }
        char rkind[16], rhex[65];
        EXPECT_TRUE(!fci_remote_cas_validate_route("/cas/../../etc/passwd",
                                                   rkind, sizeof(rkind), rhex, sizeof(rhex)));
        EXPECT_TRUE(!fci_remote_cas_validate_route("/blobs/..",
                                                   rkind, sizeof(rkind), rhex, sizeof(rhex)));
    }

    /* 6. Dist archive pack/unpack with ".." substrings; traversal entries rejected. */
    {
        char pack_root[FCI_MAX_PATH], pack_dir[FCI_MAX_PATH], pack_file[FCI_MAX_PATH];
        char unpack_dir[FCI_MAX_PATH], unpacked_file[FCI_MAX_PATH], escaped_file[FCI_MAX_PATH];
        char canon[FCI_DIST_ARCHIVE_PATH_MAX];
        EXPECT_TRUE(fci_dist_archive_canonical_path("src/a..b.c", canon, sizeof(canon)));
        EXPECT_STREQ(canon, "src/a..b.c");
        EXPECT_TRUE(fci_dist_archive_canonical_path("inc/libfoo..a", canon, sizeof(canon)));
        EXPECT_STREQ(canon, "inc/libfoo..a");
        EXPECT_TRUE(fci_dist_archive_path_safe("src/libfoo..a"));
        EXPECT_TRUE(fci_dist_archive_path_safe("src/a..b.c"));
        EXPECT_TRUE(!fci_dist_archive_path_safe("../libfoo..a"));
        EXPECT_TRUE(!fci_dist_archive_path_safe("src/../libfoo..a"));
        EXPECT_TRUE(!fci_dist_archive_path_safe("src\\..\\libfoo..a"));
        EXPECT_TRUE(!fci_dist_archive_path_safe("src/libfoo..a/"));

        EXPECT_EQ_U64(fci_path_join(pack_root, sizeof(pack_root), root,
                                    "work..dir/pack..root"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(pack_dir, sizeof(pack_dir), pack_root,
                                    "libfoo..a"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(pack_dir, &err), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(pack_file, sizeof(pack_file), pack_dir,
                                    "a..b.c"), FCI_OK);
        const char *apayload = "int dotdot_archive_value = 42;\n";
        EXPECT_EQ_U64(fci_write_file_atomic(pack_file, apayload, strlen(apayload),
                                            0644U, &err), FCI_OK);
        const char *rels[1] = {"libfoo..a/a..b.c"};
        uint8_t *abuf = NULL;
        size_t   alen = 0U;
        EXPECT_EQ_U64(fci_dist_archive_pack_files(pack_root, rels, 1U, 1U << 20,
                                                  &abuf, &alen, &err), FCI_OK);
        EXPECT_TRUE(abuf != NULL && alen > 16U);
        EXPECT_EQ_U64(fci_path_join(unpack_dir, sizeof(unpack_dir), root,
                                    "cache..v1/unpack..dest"), FCI_OK);
        size_t unpacked = 0U;
        EXPECT_EQ_U64(fci_dist_archive_unpack(abuf, alen, unpack_dir, 1U << 20,
                                              &unpacked, &err), FCI_OK);
        EXPECT_EQ_U64(unpacked, 1U);
        EXPECT_EQ_U64(fci_path_join(unpacked_file, sizeof(unpacked_file), unpack_dir,
                                    "libfoo..a/a..b.c"), FCI_OK);
        uint8_t *ad = NULL;
        size_t   al = 0U;
        EXPECT_EQ_U64(fci_read_file(unpacked_file, 4096U, &ad, &al, &err), FCI_OK);
        EXPECT_TRUE(ad != NULL && al == strlen(apayload) &&
                    memcmp(ad, apayload, al) == 0);
        free(ad);

        fci_dist_archive_entry_t trav[1] = {
            {"src/../escape.c", (const uint8_t *)apayload, strlen(apayload)}
        };
        uint8_t *bad_buf = NULL;
        size_t   bad_len = 0U;
        EXPECT_TRUE(fci_dist_archive_pack(trav, 1U, 1U << 20, &bad_buf, &bad_len,
                                          &err) != FCI_OK);
        const char *bad_rel[1] = {"../escape.c"};
        EXPECT_TRUE(fci_dist_archive_pack_files(pack_root, bad_rel, 1U, 1U << 20,
                                                &bad_buf, &bad_len, &err) != FCI_OK);

        /* Same-length path mutation turns a valid archive into a traversal one. */
        fci_dist_archive_entry_t ok_ent[1] = {
            {"aa/evil.c", (const uint8_t *)apayload, strlen(apayload)}
        };
        uint8_t *mut_buf = NULL;
        size_t   mut_len = 0U;
        EXPECT_EQ_U64(fci_dist_archive_pack(ok_ent, 1U, 1U << 20, &mut_buf, &mut_len,
                                            &err), FCI_OK);
        EXPECT_TRUE(mut_buf != NULL && mut_len > 28U + 9U);
        memcpy(mut_buf + 28U, "../evil.c", 9U);
        char bad_unpack_dir[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(bad_unpack_dir, sizeof(bad_unpack_dir), root,
                                    "cache..v1/unpack..bad"), FCI_OK);
        size_t bad_unpacked = 0U;
        EXPECT_TRUE(fci_dist_archive_unpack(mut_buf, mut_len, bad_unpack_dir, 1U << 20,
                                            &bad_unpacked, &err) != FCI_OK);
        EXPECT_EQ_U64(fci_path_join(escaped_file, sizeof(escaped_file), root,
                                    "cache..v1/evil.c"), FCI_OK);
        EXPECT_TRUE(!fci_file_exists(escaped_file));
        free(abuf);
        free(mut_buf);
    }

    /* 7. Ccache compile/cache dirs/source/header/response-file names with ".."
     * substrings work and hit; parent-ref response paths stay rejected by
     * FASTCI_RSP_WORKSPACE_ONLY. */
    {
        char cc_work[FCI_MAX_PATH], cc_cache[FCI_MAX_PATH];
        char cc_src[FCI_MAX_PATH], cc_hdr[FCI_MAX_PATH], cc_obj[FCI_MAX_PATH];
        char cc_rsp[FCI_MAX_PATH], cc_rsp_arg[FCI_MAX_PATH + 2U];
        char cc_rsp_bad[FCI_MAX_PATH], cc_rsp_bad_arg[FCI_MAX_PATH + 2U];
        EXPECT_EQ_U64(fci_path_join(cc_work, sizeof(cc_work), root, "work..dir"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(cc_cache, sizeof(cc_cache), root,
                                    "cache..v1/ccache..store"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(cc_src, sizeof(cc_src), cc_work, "a..b.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(cc_hdr, sizeof(cc_hdr), cc_work, "libfoo..a.h"), FCI_OK);
#if defined(_MSC_VER)
        EXPECT_EQ_U64(fci_path_join(cc_obj, sizeof(cc_obj), cc_work, "out..obj.obj"), FCI_OK);
#else
        EXPECT_EQ_U64(fci_path_join(cc_obj, sizeof(cc_obj), cc_work, "out..obj.o"), FCI_OK);
#endif
        EXPECT_EQ_U64(fci_mkdir_p(cc_work, &err), FCI_OK);
        const char *hdr_body = "#define DOTDOT_VAL 42\n";
        const char *src_body =
            "#ifndef DOTDOT_RSP\n#error missing response define\n#endif\n"
            "#include \"libfoo..a.h\"\n"
            "int fci_dotdot_value(void) { return DOTDOT_VAL + DOTDOT_RSP; }\n";
        EXPECT_EQ_U64(fci_write_file_atomic(cc_hdr, hdr_body, strlen(hdr_body), 0644U, &err),
                      FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(cc_src, src_body, strlen(src_body), 0644U, &err),
                      FCI_OK);
        EXPECT_EQ_U64(fci_path_join(cc_rsp, sizeof(cc_rsp), cc_work, "flags..rsp"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(cc_rsp_bad, sizeof(cc_rsp_bad), cc_work,
                                    "../flags..rsp"), FCI_OK);
#if defined(_MSC_VER)
        const char *rsp_body = "/DDOTDOT_RSP=1\n";
#else
        const char *rsp_body = "-DDOTDOT_RSP=1\n";
#endif
        EXPECT_EQ_U64(fci_write_file_atomic(cc_rsp, rsp_body, strlen(rsp_body), 0644U, &err),
                      FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(cc_rsp_bad, rsp_body, strlen(rsp_body),
                                            0644U, &err), FCI_OK);
        (void)snprintf(cc_rsp_arg, sizeof(cc_rsp_arg), "@%s", cc_rsp);
        (void)snprintf(cc_rsp_bad_arg, sizeof(cc_rsp_bad_arg), "@%s", cc_rsp_bad);

        fci_ccache_opts_t copts;
        memset(&copts, 0, sizeof(copts));
        copts.cache_dir = cc_cache;

        test_env_slot_t rsp_env[1];
        rsp_env[0].name = "FASTCI_RSP_WORKSPACE_ONLY";
        test_env_save_all(rsp_env, 1U);
        test_env_set_var("FASTCI_RSP_WORKSPACE_ONLY", "1");

#if defined(_MSC_VER)
        char fo_arg[FCI_MAX_PATH + 8U];
        (void)snprintf(fo_arg, sizeof(fo_arg), "/Fo:%s", cc_obj);
        const char *cargv[6] = {FASTCI_TEST_CC, "/nologo", "/c", cc_src, fo_arg, cc_rsp_arg};
        const char *cargv_bad[6] = {FASTCI_TEST_CC, "/nologo", "/c", cc_src, fo_arg,
                                    cc_rsp_bad_arg};
#else
        const char *cargv[6] = {FASTCI_TEST_CC, "-c", cc_src, "-o", cc_obj, cc_rsp_arg};
        const char *cargv_bad[6] = {FASTCI_TEST_CC, "-c", cc_src, "-o", cc_obj,
                                    cc_rsp_bad_arg};
#endif
        fci_ccache_stats_t cs1, cs2, csb;
        memset(&cs1, 0, sizeof(cs1));
        memset(&cs2, 0, sizeof(cs2));
        memset(&csb, 0, sizeof(csb));
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cargv, 6U, &cs1, &err), FCI_OK);
        EXPECT_TRUE(cs1.cacheable && !cs1.cache_hit && cs1.exit_code == 0);
        EXPECT_TRUE(fci_file_exists(cc_obj));
        EXPECT_EQ_U64(fci_remove_file(cc_obj), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cargv, 6U, &cs2, &err), FCI_OK);
        EXPECT_TRUE(cs2.cacheable && cs2.cache_hit && cs2.exit_code == 0);
        EXPECT_TRUE(fci_file_exists(cc_obj));

        EXPECT_EQ_U64(fci_remove_file(cc_obj), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cargv_bad, 6U, &csb, &err), FCI_OK);
        EXPECT_TRUE(!csb.cacheable && !csb.cache_hit && csb.exit_code == 0);
        test_env_restore_all(rsp_env, 1U);
    }

    (void)fci_remove_tree(root, NULL);
}
