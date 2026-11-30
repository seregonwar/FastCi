/* FastCi - Comprehensive unit, differential ASM, security, CAS & E2E test suite.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/arena.h"
#include "fastci/asm_kernels.h"
#include "fastci/bench.h"
#include "fastci/cas.h"
#include "fastci/ccache.h"
#include "fastci/cpu.h"
#include "fastci/dep_scan.h"
#include "fastci/err.h"
#include "fastci/hash.h"
#include "fastci/manifest.h"
#include "fastci/os.h"
#include "fastci/report.h"
#include "fastci/sched.h"
#include "fastci/types.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_passed = 0;
static int g_failed = 0;

#define EXPECT_TRUE(cond) do {                                                        \
    if (!(cond)) {                                                                    \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond);            \
        g_failed++;                                                                   \
        return;                                                                       \
    }                                                                                 \
} while (0)

#define EXPECT_EQ_U64(a, b) do {                                                      \
    uint64_t _a = (uint64_t)(a);                                                      \
    uint64_t _b = (uint64_t)(b);                                                      \
    if (_a != _b) {                                                                   \
        fprintf(stderr, "FAIL [%s:%d]: %s (%llu) != %s (%llu)\n",                     \
                __FILE__, __LINE__, #a, (unsigned long long)_a,                       \
                #b, (unsigned long long)_b);                                          \
        g_failed++;                                                                   \
        return;                                                                       \
    }                                                                                 \
} while (0)

#define EXPECT_STREQ(a, b) do {                                                       \
    const char *_a = (a);                                                             \
    const char *_b = (b);                                                             \
    if (_a == NULL || _b == NULL || strcmp(_a, _b) != 0) {                            \
        fprintf(stderr, "FAIL [%s:%d]: '%s' != '%s'\n",                               \
                __FILE__, __LINE__, _a ? _a : "(null)", _b ? _b : "(null)");          \
        g_failed++;                                                                   \
        return;                                                                       \
    }                                                                                 \
} while (0)

#define RUN_TEST(fn) do {                                                             \
    int _before = g_failed;                                                           \
    fn();                                                                             \
    if (g_failed == _before) {                                                        \
        g_passed++;                                                                   \
        printf("  [PASS] %s\n", #fn);                                                 \
    } else {                                                                          \
        printf("  [FAIL] %s\n", #fn);                                                 \
    }                                                                                 \
} while (0)

/* ---- 1. Official BLAKE3-256 test vectors (one-shot & streaming) ---- */
static void test_blake3_vectors(void) {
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

/* ---- 2. Official CRC32C vectors + Differential ASM vs C kernel tests ---- */
static void test_asm_differential_kernels(void) {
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
static void test_arena_and_safety(void) {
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
static void test_manifest_and_dag(void) {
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

/* ---- 5. ASM-accelerated C/C++ #include dep scanner ---- */
static void test_dep_scanner(void) {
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

/* ---- 6. slibz CAS round-trip, tamper rejection & LRU GC ---- */
static void test_cas_roundtrip_and_gc(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH], cdir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_cas_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 2U, &err), FCI_OK);

    char f1[FCI_MAX_PATH], f2[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(f1, sizeof(f1), ws, "out/a/hello.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f2, sizeof(f2), ws, "out/b/hello.txt"), FCI_OK);

    const char *body1 = "artifact-one-payload-repeated-repeated-repeated";
    const char *body2 = "artifact-two-different-subdirectory-same-basename";
    EXPECT_EQ_U64(fci_write_file_atomic(f1, body1, strlen(body1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(f2, body2, strlen(body2), 0644U, &err), FCI_OK);

    fci_digest_t key;
    fci_blake3("action-key-1", 12U, &key);

    const char *outs[2] = {"out/a/hello.txt", "out/b/hello.txt"};
    uint64_t arch_bytes = 0;
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "build-job", ws, outs, 2U, 0, 123456ULL,
                              "stdout-ok", 9U, "", 0U, &arch_bytes, &err), FCI_OK);
    EXPECT_TRUE(arch_bytes > 0);

    /* Wipe workspace outputs completely */
    char out_dir[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(out_dir, sizeof(out_dir), ws, "out"), FCI_OK);
    EXPECT_EQ_U64(fci_remove_tree(out_dir, &err), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(f1));
    EXPECT_TRUE(!fci_file_exists(f2));

    /* Restore from CAS */
    fci_cas_restore_t rest;
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit);
    EXPECT_EQ_U64(rest.exit_code, 0);
    EXPECT_EQ_U64(rest.unpacked_files, 2U);
    EXPECT_STREQ(rest.stdout_buf, "stdout-ok");
    fci_cas_restore_free(&rest);

    /* Verify exact restored contents at exact relative paths */
    uint8_t *rd1 = NULL, *rd2 = NULL;
    size_t   rl1 = 0, rl2 = 0;
    EXPECT_EQ_U64(fci_read_file(f1, 1024U, &rd1, &rl1, &err), FCI_OK);
    EXPECT_EQ_U64(fci_read_file(f2, 1024U, &rd2, &rl2, &err), FCI_OK);
    EXPECT_EQ_U64(rl1, strlen(body1));
    EXPECT_EQ_U64(rl2, strlen(body2));
    EXPECT_TRUE(memcmp(rd1, body1, rl1) == 0);
    EXPECT_TRUE(memcmp(rd2, body2, rl2) == 0);
    free(rd1);
    free(rd2);

    /* Tampering with .slz archive must cause BLAKE3 verification to treat entry as miss */
    char hex[65];
    char obj_path[FCI_MAX_PATH + 128U];
    fci_digest_to_hex(&key, hex);
    (void)snprintf(obj_path, sizeof(obj_path), "%s/objects/%.2s/%s.slz", cdir, hex, hex);
    EXPECT_EQ_U64(fci_write_file_atomic(obj_path, "CORRUPT", 7U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(!rest.hit);
    fci_cas_restore_free(&rest);

    /* LRU GC with 0 byte budget evicts everything */
    fci_cas_stats_t gs;
    EXPECT_EQ_U64(fci_cas_gc(&cas, 0ULL, &gs, &err), FCI_OK);
    EXPECT_EQ_U64(gs.evicted_entries, 1U);
    EXPECT_EQ_U64(gs.entry_count, 0U);

    (void)fci_remove_tree(root, NULL);
}

/* ---- 7. End-to-end parallel DAG scheduler + warm CAS + reports ---- */
static void test_e2e_parallel_dag_and_cache(void) {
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

    /* Write JSON report, Chrome Trace, Markdown summary, and GHA workflow */
    char r_json[FCI_MAX_PATH], r_trace[FCI_MAX_PATH], r_md[FCI_MAX_PATH], r_gha[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(r_json, sizeof(r_json), root, "rep.json"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(r_trace, sizeof(r_trace), root, "trace.json"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(r_md, sizeof(r_md), root, "summary.md"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(r_gha, sizeof(r_gha), root, "gha.yml"), FCI_OK);
    EXPECT_EQ_U64(fci_report_write_json(r_json, &p, &s1, &err), FCI_OK);
    EXPECT_EQ_U64(fci_report_write_trace(r_trace, &p, &s1, &err), FCI_OK);
    EXPECT_EQ_U64(fci_report_write_markdown(r_md, &p, &s1, &err), FCI_OK);
    EXPECT_EQ_U64(fci_report_emit_gha(r_gha, &p, "fastci.json", &err), FCI_OK);
    EXPECT_TRUE(fci_file_exists(r_json) && fci_file_exists(r_trace) &&
                fci_file_exists(r_md) && fci_file_exists(r_gha));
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

/* ---- 8. Compiler cache wrapper (`fastci cc`) end-to-end test (POSIX hosts with cc) ---- */
static void test_ccache_wrapper(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') {
        cc = "cc";
    }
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

    (void)fci_remove_tree(root, NULL);
#endif
}

int main(void) {
    printf("Running FastCi %s test suite (%s | %s | ASM=%s)\n",
           FCI_VERSION_STR, fci_os_host_name(),
           FCI_IS_FILC ? "Fil-C" : "Native",
           FCI_HAS_ASM_KERNELS ? "on" : "off");

    RUN_TEST(test_blake3_vectors);
    RUN_TEST(test_asm_differential_kernels);
    RUN_TEST(test_arena_and_safety);
    RUN_TEST(test_manifest_and_dag);
    RUN_TEST(test_dep_scanner);
    RUN_TEST(test_cas_roundtrip_and_gc);
    RUN_TEST(test_e2e_parallel_dag_and_cache);
    RUN_TEST(test_ccache_wrapper);

    printf("FastCi tests finished: %d passed, %d failed (peak RSS = %llu KiB)\n",
           g_passed, g_failed, (unsigned long long)fci_os_self_peak_rss_kb());
    return (g_failed == 0) ? 0 : 1;
}
