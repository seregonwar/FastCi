/* FastCi - Comprehensive unit, differential ASM, security, CAS & E2E test suite.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L
#endif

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
#include "fastci/net.h"
#include "fastci/os.h"
#include "fastci/remote_backend.h"
#include "fastci/remote_cas.h"
#include "fastci/report.h"
#include "fastci/sched.h"
#include "fastci/statcache.h"
#include "fastci/types.h"

#include "json_pal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(FCI_OS_WINDOWS)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  include <process.h>
#  include <windows.h>
#else
#  include <errno.h>
#  include <fcntl.h>
#  include <netdb.h>
#  include <netinet/in.h>
#  include <arpa/inet.h>
#  include <poll.h>
#  include <pthread.h>
#  include <signal.h>
#  include <sys/socket.h>
#  include <sys/stat.h>
#  include <sys/time.h>
#  include <sys/wait.h>
#  include <time.h>
#  include <unistd.h>
#endif

#ifndef FASTCI_TEST_CC
#  if defined(_MSC_VER)
#    define FASTCI_TEST_CC "cl"
#  else
#    define FASTCI_TEST_CC "cc"
#  endif
#endif

static int g_passed = 0;
static int g_failed = 0;

typedef struct {
    const char *name;
    bool        was_set;
    char       *orig_val;
} test_env_slot_t;

static void test_env_set_var(const char *name, const char *val);
static void test_env_save_all(test_env_slot_t *slots, size_t n);
static void test_env_restore_all(test_env_slot_t *slots, size_t n);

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

static const char *g_test_filter = NULL;

#define RUN_TEST(fn) do {                                                             \
    if (g_test_filter != NULL && strstr(#fn, g_test_filter) == NULL) {                \
        break;                                                                        \
    }                                                                                 \
    fprintf(stderr, "[RUN] %s\n", #fn);                                               \
    fflush(stderr);                                                                   \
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

/* ---- 1b. BLAKE3 accepts unaligned input (SIMD batch path must fall back) ---- */
static void test_blake3_unaligned_input(void) {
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

static bool test_buf_append(char *buf, size_t cap, size_t *pos, const char *s) {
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
static char *build_expansion_manifest(size_t big_len, size_t tag_count,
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

/* ---- 4b. Manifest expansion budgets reject amplification with FCI_ERR_LIMIT ---- */
static void test_manifest_expansion_limits(void) {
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
static void test_manifest_canonical_output_overlap(void) {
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
static void test_manifest_many_outputs_overlap(void) {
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

/* The metadata captured from the same handle as the data read must match a
 * subsequent exact stat, or the dep-scan statcache would silently miss. */
static void test_read_file_meta_matches_stat(void) {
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

/* ---- 6. slibz CAS round-trip, tamper rejection & LRU GC ---- */
static bool test_overwrite_preserve_mtime(const char *path, size_t offset, uint8_t new_byte,
                                          int64_t orig_mtime_ns);
static void test_sleep_ms(uint32_t ms);
static bool test_raw_http_exchange(uint16_t port, const char *req, size_t req_len,
                                   char *resp_out, size_t resp_cap, size_t *resp_len_out);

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

    /* Tampering with .slz archive must cause BLAKE3 verification to treat entry as miss
     * and quarantine both metadata and archive. */
    char hex[65];
    char obj_path[FCI_MAX_PATH + 128U];
    char meta_path[FCI_MAX_PATH + 128U];
    fci_digest_to_hex(&key, hex);
    (void)snprintf(obj_path, sizeof(obj_path), "%s/objects/%.2s/%s.slz", cdir, hex, hex);
    (void)snprintf(meta_path, sizeof(meta_path), "%s/meta/%.2s/%s.json", cdir, hex, hex);
    EXPECT_EQ_U64(fci_write_file_atomic(obj_path, "CORRUPT", 7U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(!rest.hit);
    fci_cas_restore_free(&rest);
    EXPECT_TRUE(!fci_file_exists(obj_path));
    EXPECT_TRUE(!fci_file_exists(meta_path));
    fci_cas_stats_t qst;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &qst, &err), FCI_OK);
    EXPECT_EQ_U64(qst.quarantined_entries, 1U);
    EXPECT_TRUE(qst.quarantined_bytes > 0U);

    /* LRU GC with 0 byte budget evicts everything. Stale tmp staging files are
     * also reclaimed; fresh in-flight temp files are preserved. */
    char tmp_stale[FCI_MAX_PATH], tmp_fresh[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(tmp_stale, sizeof(tmp_stale), cdir, "tmp/stale.part"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(tmp_fresh, sizeof(tmp_fresh), cdir, "tmp/fresh.part"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(tmp_stale, "XXXX", 4U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(tmp_fresh, "YYYY", 4U, 0644U, &err), FCI_OK);
    int64_t old_mtime_ms = fci_wall_time_ms() - 48LL * 60LL * 60LL * 1000LL;
    EXPECT_TRUE(test_overwrite_preserve_mtime(tmp_stale, 0U, (uint8_t)'X',
                                              old_mtime_ms * 1000000LL));
    fci_cas_stats_t gs;
    EXPECT_EQ_U64(fci_cas_gc(&cas, 0ULL, &gs, &err), FCI_OK);
    EXPECT_EQ_U64(gs.evicted_entries, 0U);
    EXPECT_EQ_U64(gs.entry_count, 0U);
    EXPECT_EQ_U64(gs.quarantined_entries, 1U);
    EXPECT_TRUE(!fci_file_exists(tmp_stale));
    EXPECT_TRUE(fci_file_exists(tmp_fresh));

    /* Orphaned archive staging files under objects/ are also reclaimed, but
     * only when older than a day (an active put must never be touched). */
    char obj_stale[FCI_MAX_PATH], obj_fresh[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(obj_stale, sizeof(obj_stale), cdir,
                                "objects/aa/dead.tmp.1.1"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj_fresh, sizeof(obj_fresh), cdir,
                                "objects/aa/live.tmp.2.2"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(obj_stale, "ZZZZ", 4U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(obj_fresh, "WWWW", 4U, 0644U, &err), FCI_OK);
    EXPECT_TRUE(test_overwrite_preserve_mtime(obj_stale, 0U, (uint8_t)'Z',
                                              old_mtime_ms * 1000000LL));
    EXPECT_EQ_U64(fci_cas_gc(&cas, 0ULL, &gs, &err), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(obj_stale));
    EXPECT_TRUE(fci_file_exists(obj_fresh));

    /* Atomic temp files in meta/ and blobs/ (fci_write_file_atomic /
     * fci_copy_file) can be orphaned by a crash too. They must be reclaimed
     * after a day, while fresh in-flight temps are preserved. */
    char meta_stale[FCI_MAX_PATH], meta_fresh[FCI_MAX_PATH];
    char blob_stale[FCI_MAX_PATH], blob_fresh[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(meta_stale, sizeof(meta_stale), cdir,
                                "meta/bb/dead.tmp.5.5"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(meta_fresh, sizeof(meta_fresh), cdir,
                                "meta/bb/live.tmp.6.6"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(blob_stale, sizeof(blob_stale), cdir,
                                "blobs/bb/dead.tmp.7.7"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(blob_fresh, sizeof(blob_fresh), cdir,
                                "blobs/bb/live.tmp.8.8"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(meta_stale, "MMMM", 4U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(meta_fresh, "NNNN", 4U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(blob_stale, "OOOO", 4U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(blob_fresh, "PPPP", 4U, 0644U, &err), FCI_OK);
    EXPECT_TRUE(test_overwrite_preserve_mtime(meta_stale, 0U, (uint8_t)'M',
                                              old_mtime_ms * 1000000LL));
    EXPECT_TRUE(test_overwrite_preserve_mtime(blob_stale, 0U, (uint8_t)'O',
                                              old_mtime_ms * 1000000LL));
    EXPECT_EQ_U64(fci_cas_gc(&cas, 1ULL << 30, &gs, &err), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(meta_stale));
    EXPECT_TRUE(fci_file_exists(meta_fresh));
    EXPECT_TRUE(!fci_file_exists(blob_stale));
    EXPECT_TRUE(fci_file_exists(blob_fresh));

    /* A crash between publishing objects/<shard>/<hex>.slz and writing
     * meta/<shard>/<hex>.json leaves an orphan archive that the LRU scan
     * never visits. Stale orphans must be reclaimed; a fresh orphan (a put
     * still in its publish window) and an object whose metadata exists must
     * survive even when old. */
    char orphan_stale[FCI_MAX_PATH], orphan_fresh[FCI_MAX_PATH];
    char paired_obj[FCI_MAX_PATH], paired_meta[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(orphan_stale, sizeof(orphan_stale), cdir,
                                "objects/cc/deadbeef.slz"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(orphan_fresh, sizeof(orphan_fresh), cdir,
                                "objects/cc/feedface.slz"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(paired_obj, sizeof(paired_obj), cdir,
                                "objects/cc/cafebabe.slz"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(paired_meta, sizeof(paired_meta), cdir,
                                "meta/cc/cafebabe.json"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(orphan_stale, "ORPHAN", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(orphan_fresh, "FLIGHT", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(paired_obj, "PAIRED", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(paired_meta, "{}", 2U, 0644U, &err), FCI_OK);
    EXPECT_TRUE(test_overwrite_preserve_mtime(orphan_stale, 0U, (uint8_t)'O',
                                              old_mtime_ms * 1000000LL));
    EXPECT_TRUE(test_overwrite_preserve_mtime(paired_obj, 0U, (uint8_t)'P',
                                              old_mtime_ms * 1000000LL));
    EXPECT_EQ_U64(fci_cas_gc(&cas, 1ULL << 30, &gs, &err), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(orphan_stale));
    EXPECT_TRUE(fci_file_exists(orphan_fresh));
    EXPECT_TRUE(fci_file_exists(paired_obj));
    EXPECT_TRUE(fci_file_exists(paired_meta));

    (void)fci_remove_tree(root, NULL);
}

/* Concurrent fci_cas_put() calls for the same action key must be idempotent:
 * slibz stages each archive as "<dest>.part", so packing directly to the final
 * object path makes two writers share (and truncate) that file. */
typedef struct {
    fci_cas_t   *cas;
    fci_digest_t *key;
    const char  *ws;
    const char  *out_rel;
    bool         ok;
} cas_same_key_worker_t;

static void cas_same_key_worker(void *arg) {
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

static void test_cas_concurrent_same_key(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH], cdir[FCI_MAX_PATH], out[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_caskey_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out, sizeof(out), ws, "out/artifact.bin"), FCI_OK);

    enum { PUTS = 8, BODY = 65536 };
    uint8_t *body = (uint8_t *)malloc(BODY);
    EXPECT_TRUE(body != NULL);
    if (body == NULL) return;
    for (size_t i = 0; i < BODY; ++i) {
        body[i] = (uint8_t)((i * 131U + 7U) & 0xFFU);
    }
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(out, body, BODY, 0644U, &err), FCI_OK);

    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 2U, &err), FCI_OK);
    fci_digest_t key;
    fci_blake3("shared-action-key", 17U, &key);

    cas_same_key_worker_t args[PUTS];
    fci_thread_t         *threads[PUTS];
    memset(args, 0, sizeof(args));
    memset(threads, 0, sizeof(threads));
    for (unsigned i = 0U; i < PUTS; ++i) {
        args[i].cas     = &cas;
        args[i].key     = &key;
        args[i].ws      = ws;
        args[i].out_rel = "out/artifact.bin";
        threads[i]      = fci_thread_create(cas_same_key_worker, &args[i]);
        EXPECT_TRUE(threads[i] != NULL);
    }
    for (unsigned i = 0U; i < PUTS; ++i) {
        fci_thread_join(threads[i]);
        EXPECT_TRUE(args[i].ok);
    }

    EXPECT_EQ_U64(fci_remove_tree(ws, &err), FCI_OK);
    fci_cas_restore_t rest;
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit);
    EXPECT_EQ_U64(rest.unpacked_files, 1U);
    fci_cas_restore_free(&rest);

    uint8_t *got = NULL;
    size_t   glen = 0U;
    EXPECT_EQ_U64(fci_read_file(out, BODY + 1U, &got, &glen, &err), FCI_OK);
    EXPECT_EQ_U64(glen, BODY);
    EXPECT_TRUE(got != NULL && memcmp(got, body, BODY) == 0);
    free(got);
    free(body);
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

/* ---- 8. Compiler cache wrapper (`fastci cc`) end-to-end test (GCC-compatible hosts) ---- */
static void test_ccache_wrapper(void) {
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
static void test_implicit_object_output_cached(void) {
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
static void test_implicit_depfile_cached(void) {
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

/* ---- 8b. Compiler parity: the `fastci` launcher must be indistinguishable from the compiler ----
 * Runs the real binary (FASTCI_TEST_BIN) as a launcher and compares, for a miss and a hit, the
 * exit code, stdout, stderr, object and depfile with a direct compiler run. POSIX hosts with cc. */
#if !defined(FCI_OS_WINDOWS) && defined(FASTCI_TEST_BIN)
typedef struct {
    int    exit_code;
    char  *out;
    size_t out_len;
    char  *errb;
    size_t err_len;
} parity_run_t;

static bool parity_exec(const char *cache_dir, const char *const *argv, size_t argc, parity_run_t *r) {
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

static void parity_free(parity_run_t *r) {
    free(r->out);
    free(r->errb);
    memset(r, 0, sizeof(*r));
}

static bool same_bytes(const char *a, size_t al, const char *b, size_t bl) {
    return al == bl && (al == 0U || memcmp(a, b, al) == 0);
}

static bool same_file(const char *a, const char *b) {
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

static void test_compiler_parity(void) {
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
static void test_time_macro_header_not_cached(void) {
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
static void test_time_macro_from_define_not_cached(void) {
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
static void test_preprocessed_computed_include_cache(void) {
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

/* ---- 8b. Link cache (`CMAKE_<LANG>_LINKER_LAUNCHER`) end-to-end (POSIX) ---- */
static bool link_test_run(const char *const *argv, size_t argc) {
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

#if !defined(FCI_OS_WINDOWS)
static bool link_test_exit(const char *const *argv, size_t argc, int *code) {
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

static void test_link_cache(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') {
        cc = "cc";
    }
    const char *probe_argv[2] = {cc, "--version"};
    if (!link_test_run(probe_argv, 2U)) {
        return; /* no system compiler in PATH */
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH];
    char src_a[FCI_MAX_PATH], src_b[FCI_MAX_PATH];
    char obj_a[FCI_MAX_PATH], obj_b[FCI_MAX_PATH], app[FCI_MAX_PATH];
    char other[FCI_MAX_PATH], other_a[FCI_MAX_PATH], other_b[FCI_MAX_PATH], other_app[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_link_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src_a, sizeof(src_a), root, "a.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src_b, sizeof(src_b), root, "b.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj_a, sizeof(obj_a), root, "a.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj_b, sizeof(obj_b), root, "b.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(other, sizeof(other), root, "other"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(other_a, sizeof(other_a), root, "other/a.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(other_b, sizeof(other_b), root, "other/b.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(other_app, sizeof(other_app), root, "other/app"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(other, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *a1 = "int a(void) { return 7; }\n";
    const char *b1 = "int a(void); int main(void) { return a() == 7 ? 0 : 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src_a, a1, strlen(a1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src_b, b1, strlen(b1), 0644U, &err), FCI_OK);

    const char *cc_a[6] = {cc, "-O2", "-c", src_a, "-o", obj_a};
    const char *cc_b[6] = {cc, "-O2", "-c", src_b, "-o", obj_b};
    EXPECT_TRUE(link_test_run(cc_a, 6U));
    EXPECT_TRUE(link_test_run(cc_b, 6U));

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;

    const char *link_argv[5] = {cc, obj_a, obj_b, "-o", app};
    fci_ccache_stats_t st1, st2, st3, st4;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(fci_file_exists(app));
    const char *run_app[2] = {app, NULL};
    EXPECT_TRUE(link_test_run(run_app, 1U));

    /* Same object contents from another build directory -> link cache hit. */
    EXPECT_EQ_U64(fci_copy_file(obj_a, other_a, &err), FCI_OK);
    EXPECT_EQ_U64(fci_copy_file(obj_b, other_b, &err), FCI_OK);
    const char *link_other[5] = {cc, other_a, other_b, "-o", other_app};
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_other, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(other_app));

    /* Remove the output and link again in place -> HIT restores it. */
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cache_hit && fci_file_exists(app));

    /* Changing one object invalidates the link key. */
    const char *a2 = "int a(void) { return 9; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src_a, a2, strlen(a2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_a, 6U));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st4, &err), FCI_OK);
    EXPECT_EQ_U64(st4.exit_code, 0);
    EXPECT_TRUE(st4.cacheable && !st4.cache_hit && fci_file_exists(app));

    (void)fci_remove_tree(root, NULL);
#endif
}

/* ---- 8b2. Linker file inputs in -Wl, segments and -Xlinker values ---- */
static void test_link_cache_linker_arg_inputs(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *ar = fci_getenv("AR");
    if (ar == NULL || ar[0] == '\0') ar = "ar";
    const char *probe_cc[2] = {cc, "--version"};
    const char *probe_ar[2] = {ar, "--version"};
    if (!link_test_run(probe_cc, 2U) || !link_test_run(probe_ar, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], dep_src[FCI_MAX_PATH];
    char dep_obj[FCI_MAX_PATH], main_src[FCI_MAX_PATH], main_obj[FCI_MAX_PATH];
    char lib[FCI_MAX_PATH], libimpl[FCI_MAX_PATH], script[FCI_MAX_PATH];
    char app[FCI_MAX_PATH], direct[FCI_MAX_PATH];
    char wl_whole[FCI_MAX_PATH * 2U], wl_plain[FCI_MAX_PATH + 16U];
    char wl_script[FCI_MAX_PATH + 16U];
    (void)snprintf(root, sizeof(root), ".fastci_t_linkargs_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lib, sizeof(lib), root, "libdep.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libimpl, sizeof(libimpl), root, "libimpl.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(script, sizeof(script), root, "dep.ld"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *dep1 = "int fci_dep(void) { return 17; }\n";
    const char *dep2 = "int fci_dep(void) { return 29; }\n";
    const char *main_text = "int fci_dep(void); int main(void) { return fci_dep(); }\n";
    const char *script_text = "GROUP ( \"libimpl.a\" )\n";
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_text, strlen(main_text),
                                        0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(script, script_text, strlen(script_text),
                                        0644U, &err), FCI_OK);
    const char *cc_dep[5] = {cc, "-c", dep_src, "-o", dep_obj};
    const char *cc_main[5] = {cc, "-c", main_src, "-o", main_obj};
    EXPECT_TRUE(link_test_run(cc_main, 5U));

    (void)snprintf(wl_whole, sizeof(wl_whole),
                   "-Wl,--whole-archive,%s,--no-whole-archive", lib);
    (void)snprintf(wl_plain, sizeof(wl_plain), "-Wl,%s", lib);
    (void)snprintf(wl_script, sizeof(wl_script), "-Wl,%s", script);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *run_app[1] = {app};
    int code = -1;

    for (unsigned form = 0U; form < 3U; ++form) {
        const char *extra[2];
        size_t      extra_n = 1U;
        if (form == 0U) {
            extra[0] = wl_whole;
        } else if (form == 1U) {
            extra[0] = wl_plain;
        } else {
            extra[0] = "-Xlinker";
            extra[1] = lib;
            extra_n  = 2U;
        }
        const char *link_argv[8];
        size_t      n = 0U;
        link_argv[n++] = cc;
        link_argv[n++] = main_obj;
        for (size_t i = 0U; i < extra_n; ++i) link_argv[n++] = extra[i];
        link_argv[n++] = "-o";
        link_argv[n++] = app;
        link_argv[n]   = NULL;

        EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err),
                      FCI_OK);
        EXPECT_TRUE(link_test_run(cc_dep, 5U));
        const char *ar_argv[5] = {ar, "rcs", lib, dep_obj};
        EXPECT_TRUE(link_test_run(ar_argv, 4U));

        const char *probe_argv[8];
        size_t      pn = 0U;
        probe_argv[pn++] = cc;
        probe_argv[pn++] = main_obj;
        for (size_t i = 0U; i < extra_n; ++i) probe_argv[pn++] = extra[i];
        probe_argv[pn++] = "-o";
        probe_argv[pn++] = direct;
        probe_argv[pn]   = NULL;
        if (!link_test_run(probe_argv, pn)) {
            continue;
        }

        (void)fci_remove_file(app);
        fci_ccache_stats_t st1, st2, st3;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, n, &st1, &err), FCI_OK);
        EXPECT_EQ_U64(st1.exit_code, 0);
        EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
        EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 17);

        EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep2, strlen(dep2), 0644U, &err),
                      FCI_OK);
        EXPECT_TRUE(link_test_run(cc_dep, 5U));
        EXPECT_TRUE(link_test_run(ar_argv, 4U));
        EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, n, &st2, &err), FCI_OK);
        EXPECT_EQ_U64(st2.exit_code, 0);
        EXPECT_TRUE(st2.cacheable && !st2.cache_hit);
        EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 29);

        EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, n, &st3, &err), FCI_OK);
        EXPECT_EQ_U64(st3.exit_code, 0);
        EXPECT_TRUE(st3.cacheable && st3.cache_hit);
        EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 29);
    }

    /* A GNU ld script passed through -Wl, must recurse into its archive. */
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err),
                  FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    const char *arl_argv[5] = {ar, "rcs", libimpl, dep_obj};
    EXPECT_TRUE(link_test_run(arl_argv, 4U));
    const char *script_probe[7] = {cc, main_obj, "-L", root, wl_script, "-o", direct};
    if (link_test_run(script_probe, 7U)) {
        const char *script_argv[7] = {cc, main_obj, "-L", root, wl_script, "-o", app};
        (void)fci_remove_file(app);
        fci_ccache_stats_t s1, s2;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, script_argv, 7U, &s1, &err), FCI_OK);
        EXPECT_EQ_U64(s1.exit_code, 0);
        EXPECT_TRUE(s1.cacheable && !s1.cache_hit);
        EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 17);

        EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep2, strlen(dep2), 0644U, &err),
                      FCI_OK);
        EXPECT_TRUE(link_test_run(cc_dep, 5U));
        EXPECT_TRUE(link_test_run(arl_argv, 4U));
        EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, script_argv, 7U, &s2, &err), FCI_OK);
        EXPECT_EQ_U64(s2.exit_code, 0);
        EXPECT_TRUE(s2.cacheable && !s2.cache_hit);
        EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 29);
    }

    (void)fci_remove_tree(root, NULL);
#endif
}

/* ---- 8b3. Link key includes LD_RUN_PATH and diagnostic/locale env ---- */
static void test_link_cache_env_key(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe_cc[2] = {cc, "--version"};
    if (!link_test_run(probe_cc, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    char app[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_linkenv_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int main(void) { return 0; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    const char *cc_src[5] = {cc, "-c", src, "-o", obj};
    EXPECT_TRUE(link_test_run(cc_src, 5U));

    test_env_slot_t slot[2];
    slot[0].name = "LD_RUN_PATH";
    slot[1].name = "LANG";
    test_env_save_all(slot, 2U);
    test_env_set_var("LD_RUN_PATH", "/opt/fastci_rpath_one");
    test_env_set_var("LANG", "C");

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[4] = {cc, obj, "-o", app};
    fci_ccache_stats_t st1, st2, st3, st4, st5;

    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 4U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit && fci_file_exists(app));

    test_env_set_var("LD_RUN_PATH", "/opt/fastci_rpath_two");
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 4U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && !st2.cache_hit && fci_file_exists(app));

    test_env_set_var("LD_RUN_PATH", "/opt/fastci_rpath_one");
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 4U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && st3.cache_hit && fci_file_exists(app));

    test_env_set_var("LANG", "it_IT.UTF-8");
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 4U, &st4, &err), FCI_OK);
    EXPECT_EQ_U64(st4.exit_code, 0);
    EXPECT_TRUE(st4.cacheable && !st4.cache_hit && fci_file_exists(app));

    test_env_set_var("LANG", "C");
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 4U, &st5, &err), FCI_OK);
    EXPECT_EQ_U64(st5.exit_code, 0);
    EXPECT_TRUE(st5.cacheable && st5.cache_hit && fci_file_exists(app));

    test_env_restore_all(slot, 2U);
    (void)fci_remove_tree(root, NULL);
#endif
}

#if defined(FCI_OS_WINDOWS) && !defined(_MSC_VER)
/* MinGW/clang64 shared-library link caching: both the DLL and the
 * --out-implib side output must be restored on a cache hit. */
static void test_link_cache_mingw_dll_implib(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    char dll[FCI_MAX_PATH], implib[FCI_MAX_PATH];
    char impl_arg[FCI_MAX_PATH + 32U];
    (void)snprintf(root, sizeof(root), ".fastci_t_mingwlink_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir,   sizeof(cdir),   root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src,    sizeof(src),    root, "foo.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj,    sizeof(obj),    root, "foo.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dll,    sizeof(dll),    root, "foo.dll"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(implib, sizeof(implib), root, "libfoo.dll.a"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "__declspec(dllexport) int fci_link_foo(void) { return 7; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    const char *cc = FASTCI_TEST_CC;
    const char *compile_argv[6] = {cc, "-O2", "-c", src, "-o", obj};
    EXPECT_TRUE(link_test_run(compile_argv, 6U));

    (void)snprintf(impl_arg, sizeof(impl_arg), "-Wl,--out-implib,%s", implib);
    const char *link_argv[6] = {cc, "-shared", obj, "-o", dll, impl_arg};
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(fci_file_exists(dll) && fci_file_exists(implib));

    EXPECT_EQ_U64(fci_remove_file(dll), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(implib), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 6U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(dll) && fci_file_exists(implib));

    (void)fci_remove_tree(root, NULL);
}
#endif

/* ---- 8f. Link cache must hash libraries resolved by -L plus -l (POSIX) ---- */
static void test_link_cache_library(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *ar = fci_getenv("AR");
    if (ar == NULL || ar[0] == '\0') ar = "ar";
    const char *probe_cc[2] = {cc, "--version"};
    const char *probe_ar[2] = {ar, "--version"};
    if (!link_test_run(probe_cc, 2U) || !link_test_run(probe_ar, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], dep_src[FCI_MAX_PATH], dep_obj[FCI_MAX_PATH];
    char lib[FCI_MAX_PATH], main_src[FCI_MAX_PATH], main_obj[FCI_MAX_PATH], app[FCI_MAX_PATH];
    char libdir[FCI_MAX_PATH], lib_env[FCI_MAX_PATH], app_env[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_linklib_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lib, sizeof(lib), root, "libdep.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libdir, sizeof(libdir), root, "libpath"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lib_env, sizeof(lib_env), root, "libpath/libdep.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app_env, sizeof(app_env), root, "app_env"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(libdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *dep1 = "int dep(void) { return 1; }\n";
    const char *main_src_text = "int dep(void); int main(void) { return dep() == 1 ? 0 : 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_src_text, strlen(main_src_text), 0644U, &err), FCI_OK);
    const char *cc_dep[5] = {cc, "-c", dep_src, "-o", dep_obj};
    const char *cc_main[5] = {cc, "-c", main_src, "-o", main_obj};
    const char *ar_argv[5] = {ar, "rcs", lib, dep_obj};
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(cc_main, 5U));
    EXPECT_TRUE(link_test_run(ar_argv, 4U));

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[7] = {cc, main_obj, "-L", root, "-ldep", "-o", app};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 7U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    const char *run_app[2] = {app, NULL};
    EXPECT_TRUE(link_test_run(run_app, 1U));

    /* Replace the archive without changing the command line. */
    const char *dep2 = "int dep(void) { return 2; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep2, strlen(dep2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(ar_argv, 4U));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 7U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(app));

    /* The same archive found through LIBRARY_PATH (no -L) must be hashed too. */
    EXPECT_EQ_U64(setenv("LIBRARY_PATH", libdir, 1), 0);
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    const char *ar_env_argv[5] = {ar, "rcs", lib_env, dep_obj};
    EXPECT_TRUE(link_test_run(ar_env_argv, 4U));
    const char *link_env_argv[5] = {cc, main_obj, "-ldep", "-o", app_env};
    fci_ccache_stats_t st3, st4;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_env_argv, 5U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && !st3.cache_hit);
    EXPECT_TRUE(fci_file_exists(app_env));
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep2, strlen(dep2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(ar_env_argv, 4U));
    EXPECT_EQ_U64(fci_remove_file(app_env), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_env_argv, 5U, &st4, &err), FCI_OK);
    EXPECT_EQ_U64(st4.exit_code, 0);
    EXPECT_TRUE(!st4.cache_hit);
    EXPECT_TRUE(fci_file_exists(app_env));
    EXPECT_EQ_U64(unsetenv("LIBRARY_PATH"), 0);

    (void)fci_remove_tree(root, NULL);
#endif
}

/* ---- 8g. GNU ld script inputs must hash relatively referenced archives ---- */
static void test_link_cache_ld_script(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *ar = fci_getenv("AR");
    if (ar == NULL || ar[0] == '\0') ar = "ar";
    const char *probe_cc[2] = {cc, "--version"};
    const char *probe_ar[2] = {ar, "--version"};
    if (!link_test_run(probe_cc, 2U) || !link_test_run(probe_ar, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], dep_src[FCI_MAX_PATH];
    char dep_obj[FCI_MAX_PATH], libimpl[FCI_MAX_PATH], libdep[FCI_MAX_PATH];
    char main_src[FCI_MAX_PATH], main_obj[FCI_MAX_PATH], app[FCI_MAX_PATH];
    char app2[FCI_MAX_PATH], direct[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_ldscript_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libimpl, sizeof(libimpl), root, "libimpl.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libdep, sizeof(libdep), root, "libdep.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app2, sizeof(app2), root, "app2"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *dep1 = "int dep(void) { return 1; }\n";
    const char *dep2 = "int dep(void) { return 2; }\n";
    const char *main_text = "int dep(void); int main(void) { return dep() == 1 ? 0 : 1; }\n";
    const char *script_text =
        "/* generated */\n"
        "GROUP ( AS_NEEDED ( \"libimpl.a\" ) )\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_text, strlen(main_text), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(libdep, script_text, strlen(script_text), 0644U, &err), FCI_OK);
    const char *cc_dep[5] = {cc, "-c", dep_src, "-o", dep_obj};
    const char *cc_main[5] = {cc, "-c", main_src, "-o", main_obj};
    const char *ar_argv[5] = {ar, "rcs", libimpl, dep_obj};
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(cc_main, 5U));
    EXPECT_TRUE(link_test_run(ar_argv, 4U));

    /* Linkers without GNU ld script support (e.g. Apple ld64) skip the test. */
    const char *probe_link[7] = {cc, main_obj, "-L", root, "-ldep", "-o", direct};
    if (!link_test_run(probe_link, 7U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[7] = {cc, main_obj, "-L", root, "-ldep", "-o", app};
    const char *run_app[2] = {app, NULL};
    fci_ccache_stats_t st1, st2, st3, st4, st5;
    int code = -1;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 7U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 0);

    /* Change only the archive named by the linker script, not the script. */
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep2, strlen(dep2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(ar_argv, 4U));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 7U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && !st2.cache_hit && fci_file_exists(app));
    EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 1);

    /* Re-linking the same inputs is still a cache hit. */
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 7U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && st3.cache_hit && fci_file_exists(app));

    /* Explicit script paths on the command line are modeled as well. */
    const char *explicit_argv[6] = {cc, main_obj, libdep, "-o", app2, NULL};
    const char *run_app2[2] = {app2, NULL};
    EXPECT_EQ_U64(fci_ccache_exec(&copts, explicit_argv, 5U, &st4, &err), FCI_OK);
    EXPECT_EQ_U64(st4.exit_code, 0);
    EXPECT_TRUE(st4.cacheable && !st4.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app2, 1U, &code) && code == 1);
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(ar_argv, 4U));
    EXPECT_EQ_U64(fci_remove_file(app2), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, explicit_argv, 5U, &st5, &err), FCI_OK);
    EXPECT_EQ_U64(st5.exit_code, 0);
    EXPECT_TRUE(st5.cacheable && !st5.cache_hit && fci_file_exists(app2));
    EXPECT_TRUE(link_test_exit(run_app2, 1U, &code) && code == 0);

    (void)fci_remove_tree(root, NULL);
#endif
}

/* ---- 8g2. Thin archives reference external members that must be hashed ---- */
static void test_link_cache_thin_archive(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *ar = fci_getenv("AR");
    if (ar == NULL || ar[0] == '\0') ar = "ar";
    const char *probe_cc[2] = {cc, "--version"};
    const char *probe_ar[2] = {ar, "--version"};
    if (!link_test_run(probe_cc, 2U) || !link_test_run(probe_ar, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], dep_src[FCI_MAX_PATH];
    char dep_obj[FCI_MAX_PATH], libthin[FCI_MAX_PATH], main_src[FCI_MAX_PATH];
    char main_obj[FCI_MAX_PATH], app[FCI_MAX_PATH], app2[FCI_MAX_PATH];
    char direct[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_thin_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libthin, sizeof(libthin), root, "libthin.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app2, sizeof(app2), root, "app2"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *dep1 = "int dep(void) { return 1; }\n";
    const char *dep2 = "int dep(void) { return 2; }\n";
    const char *main_text = "int dep(void); int main(void) { return dep() == 1 ? 0 : 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_text, strlen(main_text), 0644U, &err), FCI_OK);
    const char *cc_dep[5] = {cc, "-c", dep_src, "-o", dep_obj};
    const char *cc_main[5] = {cc, "-c", main_src, "-o", main_obj};
    const char *ar_argv[5] = {ar, "rcsT", libthin, dep_obj, NULL};
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(cc_main, 5U));
    if (!link_test_run(ar_argv, 4U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    /* Toolchains without thin-archive support skip the regression. */
    const char *probe_link[7] = {cc, main_obj, "-L", root, "-lthin", "-o", direct};
    if (!link_test_run(probe_link, 7U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[7] = {cc, main_obj, "-L", root, "-lthin", "-o", app};
    const char *run_app[2] = {app, NULL};
    fci_ccache_stats_t st1, st2, st3, st4, st5;
    int code = -1;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 7U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 0);

    /* Overwrite the object referenced by the thin archive without rebuilding
     * the archive: its bytes (and command line) stay unchanged. */
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep2, strlen(dep2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 7U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && !st2.cache_hit && fci_file_exists(app));
    EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 1);

    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 7U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && st3.cache_hit && fci_file_exists(app));

    /* Explicit thin archive inputs use the same transitive member hashing. */
    const char *explicit_argv[6] = {cc, main_obj, libthin, "-o", app2, NULL};
    const char *run_app2[2] = {app2, NULL};
    EXPECT_EQ_U64(fci_ccache_exec(&copts, explicit_argv, 5U, &st4, &err), FCI_OK);
    EXPECT_EQ_U64(st4.exit_code, 0);
    EXPECT_TRUE(st4.cacheable && !st4.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app2, 1U, &code) && code == 1);
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_EQ_U64(fci_remove_file(app2), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, explicit_argv, 5U, &st5, &err), FCI_OK);
    EXPECT_EQ_U64(st5.exit_code, 0);
    EXPECT_TRUE(st5.cacheable && !st5.cache_hit && fci_file_exists(app2));
    EXPECT_TRUE(link_test_exit(run_app2, 1U, &code) && code == 0);

    (void)fci_remove_tree(root, NULL);
#endif
}

/* ---- 8h. Compiler specs files are inputs: a content change must not hit ---- */
static void test_specs_file_change_not_cached(void) {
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
static void test_profile_use_flag_not_cached(void) {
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
static void test_wrapper_flag_not_cached(void) {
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
static void test_default_cc1_identity_not_stale(void) {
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
static void test_xclang_file_flag_not_cached(void) {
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
static void test_prefix_include_flags_not_cached(void) {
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
static void test_cxx_isystem_not_cached(void) {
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

/* ---- 8j. GAS resolves .include against cwd, not the source directory ---- */
static void test_asm_relative_include_not_stale(void) {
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

/* ---- 8k. Libraries in the driver's default search path are hashed ---- */
static void test_link_cache_default_library_dir(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *ar = fci_getenv("AR");
    if (ar == NULL || ar[0] == '\0') ar = "ar";
    const char *probe_cc[2] = {cc, "--version"};
    const char *probe_ar[2] = {ar, "--version"};
    if (!link_test_run(probe_cc, 2U) || !link_test_run(probe_ar, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], libdir[FCI_MAX_PATH];
    char dep_src[FCI_MAX_PATH], dep_obj[FCI_MAX_PATH], lib[FCI_MAX_PATH];
    char main_src[FCI_MAX_PATH], main_obj[FCI_MAX_PATH], app[FCI_MAX_PATH];
    char probe_app[FCI_MAX_PATH], bopt[FCI_MAX_PATH + 8U];
    (void)snprintf(root, sizeof(root), ".fastci_t_deflib_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libdir, sizeof(libdir), root, "lib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lib, sizeof(lib), root, "lib/libfci_dep.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(probe_app, sizeof(probe_app), root, "probe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(libdir, NULL), FCI_OK);
    (void)snprintf(bopt, sizeof(bopt), "-B%s/", libdir);

    fci_err_t err;
    fci_err_clear(&err);
    const char *dep_one = "int fci_dep(void) { return 1; }\n";
    const char *dep_two = "int fci_dep(void) { return 2; }\n";
    const char *main_text = "int fci_dep(void); int main(void) { return fci_dep() == 1 ? 0 : 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_one, strlen(dep_one), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_text, strlen(main_text), 0644U, &err), FCI_OK);
    const char *cc_dep[5] = {cc, "-c", dep_src, "-o", dep_obj};
    const char *cc_main[5] = {cc, "-c", main_src, "-o", main_obj};
    const char *ar_argv[5] = {ar, "rcs", lib, dep_obj};
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(cc_main, 5U));
    EXPECT_TRUE(link_test_run(ar_argv, 4U));

    /* Only drivers that accept -B (GCC/Clang-style) exercise this path. */
    const char *probe_link[7] = {cc, main_obj, bopt, "-lfci_dep", "-o", probe_app};
    if (!link_test_run(probe_link, 6U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }
    EXPECT_EQ_U64(fci_remove_file(probe_app), FCI_OK);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[7] = {cc, main_obj, bopt, "-lfci_dep", "-o", app};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit && fci_file_exists(app));

    /* Replace the archive reachable only through the default search path. */
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_two, strlen(dep_two), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(ar_argv, 4U));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 6U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit && fci_file_exists(app));

    (void)fci_remove_tree(root, NULL);
#endif
}

/* ---- 8l. -Wp,-include reaches the preprocessor outside argv parsing ---- */
static void test_wp_include_not_cached(void) {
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
static void test_preprocessed_asm_include_not_stale(void) {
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

/* ---- 8n. Inline asm .incbin/.include reads unmodeled files ---- */
static void test_inline_asm_file_directive_not_cached(void) {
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

/* ---- 8o. __has_include probes the file system during preprocessing ---- */
static void test_has_include_not_stale(void) {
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
static void test_embed_file_not_stale(void) {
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
static void test_implicit_system_include_not_stale(void) {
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

/* ---- 8r. MSVC /analyze and /doc write side outputs a HIT cannot recreate ---- */
static void test_msvc_side_output_flags_not_cached(void) {
#if defined(FCI_OS_WINDOWS)
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    char fo_arg[FCI_MAX_PATH + 8U], base[96], leaf[128], xdc[160];
    uint64_t stamp = (uint64_t)fci_now_ns();
    (void)snprintf(base, sizeof(base), "fci_msvc_side_%llu", (unsigned long long)stamp);
    (void)snprintf(leaf, sizeof(leaf), "%s.cpp", base);
    (void)snprintf(xdc, sizeof(xdc), "%s.xdc", base); /* cl writes it in cwd */
    (void)snprintf(root, sizeof(root), ".fastci_t_msvcside_%llu", (unsigned long long)stamp);
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, leaf), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);
    (void)snprintf(fo_arg, sizeof(fo_arg), "/Fo%s", obj);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int f(void) { return 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    const char *doc_argv[6] = {"cl", "/nologo", "/doc", "/c", src, fo_arg};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv       = doc_argv;
    pspec.argc       = 6U;
    pspec.timeout_ms = 120000U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    bool have_cl = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
    fci_proc_result_free(&pres);
    if (!have_cl) {
        (void)fci_remove_file(xdc);
        (void)fci_remove_tree(root, NULL);
        return; /* no MSVC toolchain on PATH */
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, doc_argv, 6U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(!st.cacheable && !st.cache_hit);
    EXPECT_TRUE(strstr(st.reason, "/doc") != NULL);

    const char *an_argv[6] = {"cl", "/nologo", "/analyze", "/c", src, fo_arg};
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv       = an_argv;
    pspec.argc       = 6U;
    pspec.timeout_ms = 120000U;
    memset(&pres, 0, sizeof(pres));
    bool have_analyze = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
    fci_proc_result_free(&pres);
    if (have_analyze) {
        EXPECT_EQ_U64(fci_ccache_exec(&copts, an_argv, 6U, &st, &err), FCI_OK);
        EXPECT_EQ_U64(st.exit_code, 0);
        EXPECT_TRUE(!st.cacheable && !st.cache_hit);
        EXPECT_TRUE(strstr(st.reason, "/analyze") != NULL);
    }

    (void)fci_remove_file(xdc);
    (void)fci_remove_tree(root, NULL);
#endif
}

/* ---- 8s. The main source path spelling feeds __FILE__ ---- */
static void test_source_path_spelling_not_stale(void) {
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
static void test_debug_info_cwd_not_stale(void) {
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
static void test_asm_listing_not_cached(void) {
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
static void test_cpp_modules_not_cached(void) {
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
static void test_toolchain_prefix_not_stale(void) {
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

/* ---- 8x. macOS linker -filelist embeds objects outside the key ---- */
static void test_link_filelist_not_cached(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], dep_src[FCI_MAX_PATH], dep_obj[FCI_MAX_PATH];
    char main_src[FCI_MAX_PATH], main_obj[FCI_MAX_PATH], list[FCI_MAX_PATH];
    char app[FCI_MAX_PATH], direct_app[FCI_MAX_PATH], wl[FCI_MAX_PATH + 24U], text[256];
    (void)snprintf(root, sizeof(root), ".fastci_t_filelist_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(list, sizeof(list), root, "objects.list"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct_app, sizeof(direct_app), root, "dapp"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);
    (void)snprintf(wl, sizeof(wl), "-Wl,-filelist,%.4000s", list);

    fci_err_t err;
    fci_err_clear(&err);
    const char *dep_text = "int fci_dep(void) { return 41; }\n";
    const char *main_text = "int fci_dep(void);\nint main(void) { return fci_dep(); }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_text, strlen(dep_text), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_text, strlen(main_text), 0644U, &err), FCI_OK);
    const char *cc_dep[5] = {cc, "-c", dep_src, "-o", dep_obj};
    const char *cc_main[5] = {cc, "-c", main_src, "-o", main_obj};
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(cc_main, 5U));
    int ln = snprintf(text, sizeof(text), "%s\n", dep_obj);
    EXPECT_TRUE(ln > 0 && (size_t)ln < sizeof(text));
    EXPECT_EQ_U64(fci_write_file_atomic(list, text, strlen(text), 0644U, &err), FCI_OK);

    /* GNU ld does not know -filelist; only ld64 (macOS) exercises this. */
    const char *probe_link[5] = {cc, main_obj, wl, "-o", direct_app};
    if (!link_test_run(probe_link, 5U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[5] = {cc, main_obj, wl, "-o", app};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(!st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(fci_file_exists(app));

    const char *dep_two = "int fci_dep(void) { return 51; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_two, strlen(dep_two), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cacheable && !st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(app));

    const char *run_argv[1] = {app};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv = run_argv;
    spec.argc = 1U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_TRUE(fci_proc_run(&spec, &res, NULL) == FCI_OK);
    EXPECT_EQ_U64((uint64_t)res.exit_code, 51U);
    fci_proc_result_free(&res);

    (void)fci_remove_tree(root, NULL);
#endif
}

/* ---- 8ab. Attached -T<script> is a linker input, not a flag ---- */
static void test_link_script_attached_not_cached(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    char script[FCI_MAX_PATH], app[FCI_MAX_PATH], dapp1[FCI_MAX_PATH], dapp2[FCI_MAX_PATH];
    char wl[FCI_MAX_PATH * 2U];
    (void)snprintf(root, sizeof(root), ".fastci_t_lscript_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(script, sizeof(script), root, "layout.ld"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dapp1, sizeof(dapp1), root, "dapp1"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dapp2, sizeof(dapp2), root, "dapp2"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);
    (void)snprintf(wl, sizeof(wl), "-Wl,-T%s", script);

    fci_err_t err;
    fci_err_clear(&err);
    const char *src_text = "void _start(void) { }\n";
    const char *script1 =
        "ENTRY(_start)\n"
        "SECTIONS { . = 0x400000; .text : { *(.text) } .data : { *(.data) } .bss : { *(.bss) } }\n";
    const char *script2 =
        "ENTRY(_start)\n"
        "SECTIONS { . = 0x500000; .text : { *(.text) } .data : { *(.data) } .bss : { *(.bss) } }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(script, script1, strlen(script1), 0644U, &err), FCI_OK);
    const char *cc_src[6] = {cc, "-fno-stack-protector", "-c", src, "-o", obj};
    EXPECT_TRUE(link_test_run(cc_src, 6U));

    const char *probe_link[6] = {cc, "-nostdlib", obj, wl, "-o", dapp1};
    if (!link_test_run(probe_link, 6U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[6] = {cc, "-nostdlib", obj, wl, "-o", app};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(!st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(fci_file_exists(app));

    EXPECT_EQ_U64(fci_write_file_atomic(script, script2, strlen(script2), 0644U, &err), FCI_OK);
    const char *probe2[6] = {cc, "-nostdlib", obj, wl, "-o", dapp2};
    EXPECT_TRUE(link_test_run(probe2, 6U));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 6U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cacheable && !st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(app));
    fci_digest_t d1, d2;
    EXPECT_EQ_U64(fci_blake3_file(app, &d1, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_blake3_file(dapp2, &d2, NULL, &err), FCI_OK);
    EXPECT_TRUE(fci_digest_eq(&d1, &d2));

    (void)fci_remove_tree(root, NULL);
#endif
}

/* ---- 8aa. Sanitizer links pull implicit runtimes and are not cached ---- */
static void test_link_sanitizer_not_cached(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    char app[FCI_MAX_PATH], dapp[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_asanlink_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dapp, sizeof(dapp), root, "dapp"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int main(void) { return 0; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    const char *cc_src[5] = {cc, "-c", src, "-o", obj};
    EXPECT_TRUE(link_test_run(cc_src, 5U));

    /* No sanitizer runtime on this toolchain: skip. */
    const char *probe_link[5] = {cc, obj, "-fsanitize=address", "-o", dapp};
    if (!link_test_run(probe_link, 5U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[5] = {cc, obj, "-fsanitize=address", "-o", app};
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(!st.cacheable && !st.cache_hit);
    EXPECT_TRUE(fci_file_exists(app));

    (void)fci_remove_tree(root, NULL);
#endif
}

/* ---- 8ac. Implicit startup files (crt1/Scrt1) are part of the link key ---- */
static void test_link_implicit_startfile_not_stale(void) {
#if !defined(FCI_OS_WINDOWS) && (defined(__x86_64__) || defined(__amd64__))
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], bdir[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], start[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    char scrt1[FCI_MAX_PATH], crt1[FCI_MAX_PATH];
    char app[FCI_MAX_PATH], d42[FCI_MAX_PATH], d43[FCI_MAX_PATH];
    char bopt[FCI_MAX_PATH + 4U];
    (void)snprintf(root, sizeof(root), ".fastci_t_implsf_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(bdir, sizeof(bdir), root, "b"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(start, sizeof(start), root, "start.s"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(scrt1, sizeof(scrt1), root, "b/Scrt1.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(crt1, sizeof(crt1), root, "b/crt1.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(d42, sizeof(d42), root, "direct42"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(d43, sizeof(d43), root, "direct43"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(bdir, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *unit = "int main(void) { return 0; }\n";
    const char *start42 =
        ".text\n.globl _start\n_start:\n mov $60, %eax\n mov $42, %edi\n syscall\n";
    const char *start43 =
        ".text\n.globl _start\n_start:\n mov $60, %eax\n mov $43, %edi\n syscall\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, unit, strlen(unit), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(start, start42, strlen(start42), 0644U, &err),
                  FCI_OK);

    const char *cc_unit[5] = {cc, "-c", src, "-o", obj};
    EXPECT_TRUE(link_test_run(cc_unit, 5U));
    const char *cc_start[5] = {cc, "-c", start, "-o", scrt1};
    EXPECT_TRUE(link_test_run(cc_start, 5U));
    EXPECT_EQ_U64(fci_copy_file(scrt1, crt1, &err), FCI_OK);
    int bwn = snprintf(bopt, sizeof(bopt), "-B%s/", bdir);
    EXPECT_TRUE(bwn > 0 && (size_t)bwn < sizeof(bopt));

    const char *direct42[5] = {cc, bopt, obj, "-o", d42};
    EXPECT_TRUE(link_test_run(direct42, 5U));
    int dcode = 0;
    const char *run_direct[1] = {d42};
    if (!link_test_exit(run_direct, 1U, &dcode) || dcode != 42) {
        (void)fci_remove_tree(root, NULL); /* toolchain ignores -B startfiles */
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[5] = {cc, bopt, obj, "-o", app};
    fci_ccache_stats_t st1, st2, st3;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    const char *run_app[1] = {app};
    EXPECT_TRUE(link_test_exit(run_app, 1U, &dcode) && dcode == 42);

    EXPECT_EQ_U64(fci_write_file_atomic(start, start43, strlen(start43), 0644U, &err),
                  FCI_OK);
    EXPECT_TRUE(link_test_run(cc_start, 5U));
    EXPECT_EQ_U64(fci_copy_file(scrt1, crt1, &err), FCI_OK);
    const char *direct43[5] = {cc, bopt, obj, "-o", d43};
    EXPECT_TRUE(link_test_run(direct43, 5U));
    const char *run_d43[1] = {d43};
    EXPECT_TRUE(link_test_exit(run_d43, 1U, &dcode) && dcode == 43);

    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app, 1U, &dcode) && dcode == 43);

    /* Identical relink is still a hit: the implicit hash is stable. */
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app, 1U, &dcode) && dcode == 43);

    (void)fci_remove_tree(root, NULL);
#endif
}

/* ---- 8ad. GCC implicit header.gch (PCH) is part of the compile key ---- */
static void test_implicit_gch_not_stale(void) {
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

/* ---- 8ae. -fuse-ld= linker identity is part of the link key ---- */
static void test_link_fuse_ld_not_stale(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], bdir[FCI_MAX_PATH], fake[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], app[FCI_MAX_PATH], direct[FCI_MAX_PATH];
    char marker[FCI_MAX_PATH], script[1024], script2[1200];
    (void)snprintf(root, sizeof(root), ".fastci_t_fuseld_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(bdir, sizeof(bdir), root, "bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fake, sizeof(fake), root, "bin/ld.lld"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(marker, sizeof(marker), root, "marker"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(bdir, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *src_text = "int main(void) { return 0; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err),
                  FCI_OK);
    const char *cc_obj[5] = {cc, "-c", src, "-o", obj};
    if (!link_test_run(cc_obj, 5U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    const char *old_path = fci_getenv("PATH");
    if (old_path == NULL) old_path = "";
    char old_copy[FCI_MAX_PATH];
    (void)snprintf(old_copy, sizeof(old_copy), "%s", old_path);
    char new_path[FCI_MAX_PATH * 2U];
    int  npn = snprintf(new_path, sizeof(new_path), "%s:%s", bdir, old_copy);
    if (npn <= 0 || (size_t)npn >= sizeof(new_path)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    int sn = snprintf(script, sizeof(script),
                      "#!/bin/sh\necho used >> \"%s\"\nexec ld \"$@\"\n", marker);
    int sn2 = snprintf(script2, sizeof(script2),
                       "#!/bin/sh\necho used >> \"%s\"\nexec ld \"$@\"\n# v2\n", marker);
    if (sn <= 0 || (size_t)sn >= sizeof(script) ||
        sn2 <= 0 || (size_t)sn2 >= sizeof(script2)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }
    EXPECT_EQ_U64(fci_write_file_atomic(fake, script, (size_t)sn, 0755U, &err), FCI_OK);
    EXPECT_EQ_U64(setenv("PATH", new_path, 1), 0);

    const char *direct_argv[5] = {cc, "-fuse-ld=lld", obj, "-o", direct};
    int dcode = 0;
    const char *run_direct[1] = {direct};
    if (!link_test_run(direct_argv, 5U) || !fci_file_exists(marker) ||
        !link_test_exit(run_direct, 1U, &dcode) || dcode != 0) {
        EXPECT_EQ_U64(setenv("PATH", old_copy, 1), 0);
        (void)fci_remove_tree(root, NULL);
        return; /* compiler ignores -fuse-ld or has no lld */
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[5] = {cc, "-fuse-ld=lld", obj, "-o", app};
    const char *run_app[1]   = {app};
    fci_ccache_stats_t st1, st2, st3;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app, 1U, &dcode) && dcode == 0);

    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cache_hit);

    /* Same flag and objects, different linker binary -> must miss. */
    EXPECT_EQ_U64(fci_write_file_atomic(fake, script2, (size_t)sn2, 0755U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(!st3.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app, 1U, &dcode) && dcode == 0);

    EXPECT_EQ_U64(setenv("PATH", old_copy, 1), 0);
    (void)fci_remove_tree(root, NULL);
#endif
}

/* ---- 8i2c. MSVC #import emits .tlh/.tli side outputs: compile directly ---- */
#if defined(FCI_OS_WINDOWS)
static bool test_win_proc_at(const char *cwd, const char *const *argv, size_t argc,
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

static bool test_win_proc(const char *const *argv, size_t argc, int *exit_code) {
    return test_win_proc_at(NULL, argv, argc, exit_code);
}
#endif

static void test_msvc_import_not_cached(void) {
#if defined(FCI_OS_WINDOWS)
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], idl[FCI_MAX_PATH], tlb[FCI_MAX_PATH];
    char hdr[FCI_MAX_PATH], src[FCI_MAX_PATH], outdir[FCI_MAX_PATH];
    char directdir[FCI_MAX_PATH], obj[FCI_MAX_PATH], dobj[FCI_MAX_PATH];
    char fo[FCI_MAX_PATH + 8U], dfo[FCI_MAX_PATH + 8U], inc[FCI_MAX_PATH + 8U];
    char tlh[FCI_MAX_PATH], tli[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_import_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(idl, sizeof(idl), root, "demo.idl"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(tlb, sizeof(tlb), root, "demo.tlb"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr, sizeof(hdr), root, "demo.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "test.cpp"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(outdir, sizeof(outdir), root, "out"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(directdir, sizeof(directdir), root, "direct"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "out/test.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dobj, sizeof(dobj), root, "direct/test.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(tlh, sizeof(tlh), root, "out/demo.tlh"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(tli, sizeof(tli), root, "out/demo.tli"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(outdir, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(directdir, NULL), FCI_OK);

    static const char k_idl[] =
        "import \"oaidl.idl\";\n"
        "[ uuid(12345678-1234-1234-1234-1234567890ab), version(1.0) ]\n"
        "library DemoLib\n"
        "{\n"
        "    [ uuid(12345678-1234-1234-1234-1234567890ac) ]\n"
        "    interface IDemo : IUnknown\n"
        "    {\n"
        "        HRESULT Ping(void);\n"
        "    };\n"
        "};\n";
    static const char k_src[] = "#import \"demo.tlb\"\nint main(void) { return 0; }\n";
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(idl, k_idl, sizeof(k_idl) - 1U, 0644U, &err),
                  FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, k_src, sizeof(k_src) - 1U, 0644U, &err),
                  FCI_OK);
    (void)snprintf(fo, sizeof(fo), "/Fo%s", obj);
    (void)snprintf(dfo, sizeof(dfo), "/Fo%s", dobj);
    (void)snprintf(inc, sizeof(inc), "/I%s", root);

    const char *midl_argv[7] = {"midl", "/nologo", "/tlb", tlb, "/h", hdr, idl};
    int code = 0;
    if (!test_win_proc_at(root, midl_argv, 7U, &code) || code != 0 ||
        !fci_file_exists(tlb)) {
        (void)fci_remove_tree(root, NULL); /* no midl/SDK on this runner */
        return;
    }

    const char *direct_argv[6] = {"cl", "/nologo", "/c", src, inc, dfo};
    if (!test_win_proc(direct_argv, 6U, &code) || code != 0) {
        fprintf(stderr, "DBG direct cl code=%d\n", code);
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *cl_argv[6] = {"cl", "/nologo", "/c", src, inc, fo};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(!st1.cacheable);
    EXPECT_TRUE(strstr(st1.reason, "#import") != NULL);
    EXPECT_TRUE(fci_file_exists(tlh) && fci_file_exists(tli));

    EXPECT_EQ_U64(fci_remove_file(tlh), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(tli), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 6U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(tlh) && fci_file_exists(tli));

    (void)fci_remove_tree(root, NULL);
#endif
}

/* ---- 8y. Apple framework include layouts resolve in the dep scanner ---- */
static void test_framework_include_resolution(void) {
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
static void test_framework_include_cache(void) {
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

/* ---- 9. Persistent statcache + zero-copy link/move fast I/O ---- */
static void test_statcache_and_fast_io(void) {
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

/* ---- 9b. Atomic writes remain whole under concurrent processes ---- */
static char g_test_self[FCI_MAX_PATH];

typedef struct {
    const char *self;
    const char *path;
    const char *text;
    bool        ok;
} atomic_writer_arg_t;

static void atomic_writer_worker(void *arg) {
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

static void test_atomic_write_cross_process(void) {
    if (g_test_self[0] == '\0') {
        return;
    }
    char root[FCI_MAX_PATH], path[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_atomic_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(path, sizeof(path), root, "target.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    const size_t len = 8192U;
    char *a_text = (char *)malloc(len + 1U);
    char *b_text = (char *)malloc(len + 1U);
    EXPECT_TRUE(a_text != NULL && b_text != NULL);
    if (a_text == NULL || b_text == NULL) {
        free(a_text);
        free(b_text);
        (void)fci_remove_tree(root, NULL);
        return;
    }
    memset(a_text, 'A', len);
    memset(b_text, 'B', len);
    a_text[len] = '\0';
    b_text[len] = '\0';

    fci_err_t err;
    for (unsigned round = 0U; round < 12U; ++round) {
        atomic_writer_arg_t a1 = {g_test_self, path, a_text, false};
        atomic_writer_arg_t a2 = {g_test_self, path, b_text, false};
        fci_thread_t *t1 = fci_thread_create(atomic_writer_worker, &a1);
        fci_thread_t *t2 = fci_thread_create(atomic_writer_worker, &a2);
        EXPECT_TRUE(t1 != NULL && t2 != NULL);
        if (t1 != NULL) fci_thread_join(t1);
        if (t2 != NULL) fci_thread_join(t2);
        EXPECT_TRUE(a1.ok && a2.ok);

        uint8_t *got_data = NULL;
        size_t   got_len  = 0U;
        fci_err_clear(&err);
        EXPECT_EQ_U64(fci_read_file(path, len + 1U, &got_data, &got_len, &err), FCI_OK);
        EXPECT_EQ_U64(got_len, len);
        bool is_a = (got_data != NULL && memcmp(got_data, a_text, len) == 0);
        bool is_b = (got_data != NULL && memcmp(got_data, b_text, len) == 0);
        EXPECT_TRUE(is_a || is_b);
        free(got_data);
    }
    free(a_text);
    free(b_text);
    (void)fci_remove_tree(root, NULL);
}

/* ---- 9c. Windows cache root longer than MAX_PATH ---- */
static void test_windows_long_cache_path(void) {
#if defined(FCI_OS_WINDOWS)
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache_prefix[FCI_MAX_PATH];
    char srcroot[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], probe[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_lp_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cache_prefix, sizeof(cache_prefix), cwd, rel), FCI_OK);
    (void)snprintf(root, sizeof(root), "%s", cache_prefix);
    size_t off = strlen(root);
    EXPECT_TRUE(off > 0 && off < sizeof(root));
    for (unsigned k = 0U; k < 3U; ++k) {
        char part[81];
        memset(part, (int)('a' + k), 80U);
        part[80] = '\0';
        int n = snprintf(root + off, sizeof(root) - off, "/%s", part);
        EXPECT_TRUE(n > 0 && ((size_t)n + off) < sizeof(root));
        off += (size_t)n;
    }
    EXPECT_TRUE(off > 260U);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);
    EXPECT_TRUE(fci_is_dir(root));

    EXPECT_EQ_U64(fci_path_join(probe, sizeof(probe), root, "probe.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(probe, "hello", 5U, 0644U, &err), FCI_OK);
    uint8_t *rd = NULL;
    size_t   rl = 0U;
    EXPECT_EQ_U64(fci_read_file(probe, 16U, &rd, &rl, &err), FCI_OK);
    EXPECT_EQ_U64(rl, 5U);
    EXPECT_TRUE(rd != NULL && memcmp(rd, "hello", 5U) == 0);
    free(rd);

    (void)snprintf(rel, sizeof(rel), ".fastci_t_lps_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(srcroot, sizeof(srcroot), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(srcroot, &err), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), srcroot, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), srcroot, "unit.obj"), FCI_OK);
    const char *unit = "int main(void) { return 0; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, unit, strlen(unit), 0644U, &err), FCI_OK);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = root;
    fci_ccache_stats_t st1, st2;
#if defined(_MSC_VER)
    char fo[FCI_MAX_PATH + 8U];
    (void)snprintf(fo, sizeof(fo), "/Fo%s", obj);
    const char *argv[5] = {FASTCI_TEST_CC, "/nologo", "/c", src, fo};
#else
    const char *argv[5] = {FASTCI_TEST_CC, "-c", src, "-o", obj};
#endif
    fci_status_t ccrc = fci_ccache_exec(&copts, argv, 5U, &st1, &err);
    if (ccrc != FCI_OK) {
        fprintf(stderr, "long cache compile failed: rc=%d msg=%s\n", (int)ccrc, err.msg);
    }
    EXPECT_EQ_U64(ccrc, FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));

    /* Action CAS through the same long root: pack/get a nested output. slibz
     * opens archives with CreateFileW + a \\?\ prefix, so no short staging is
     * needed; this covers the long object path end to end. */
    char ws[FCI_MAX_PATH], nested[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), srcroot, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(nested, sizeof(nested), ws, "nested/dir/out.txt"), FCI_OK);
    char nested_parent[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(nested_parent, sizeof(nested_parent), ws, "nested/dir"),
                  FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(nested_parent, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(nested, "nested-payload", 14U, 0644U, &err), FCI_OK);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, root, 1U, &err), FCI_OK);
    fci_digest_t akey;
    fci_blake3("long-cas-key", 12U, &akey);
    const char *outs[1] = {"nested/dir/out.txt"};
    EXPECT_EQ_U64(fci_cas_put(&cas, &akey, "j", ws, outs, 1U, 0, 1U,
                              "", 0U, "", 0U, NULL, &err), FCI_OK);
    {
        char nested_tree[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(nested_tree, sizeof(nested_tree), ws, "nested"), FCI_OK);
        EXPECT_EQ_U64(fci_remove_tree(nested_tree, &err), FCI_OK);
    }
    fci_cas_restore_t rest;
    EXPECT_EQ_U64(fci_cas_get(&cas, &akey, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit && rest.unpacked_files == 1U);
    fci_cas_restore_free(&rest);
    uint8_t *nd = NULL;
    size_t   nl = 0U;
    EXPECT_EQ_U64(fci_read_file(nested, 64U, &nd, &nl, &err), FCI_OK);
    EXPECT_EQ_U64(nl, 14U);
    EXPECT_TRUE(nd != NULL && memcmp(nd, "nested-payload", 14U) == 0);
    free(nd);

    fci_err_t rm_err;
    fci_err_clear(&rm_err);
    EXPECT_EQ_U64(fci_remove_tree(root, &rm_err), FCI_OK);
    /* root is the deepest component; remove the prefix so the empty 'a/b'
     * parents created by the long path do not leak into the repository. */
    EXPECT_EQ_U64(fci_remove_tree(cache_prefix, &rm_err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_tree(srcroot, &rm_err), FCI_OK);
#endif
}

/* ---- 9d. Shared cache: workers vs concurrent GC ---- */
typedef struct {
    const char *fastci;
    const char *cache_dir;
    const char *workspace;
    const char *input;
    const char *output;
    unsigned    id;
    bool        ok;
} cache_stress_worker_t;

typedef struct {
    const char *fastci;
    const char *cache_dir;
    const char *max_mb;
    volatile int *stop;
    unsigned     runs;
    bool         ok;
} cache_stress_gc_t;

static bool cache_stress_run(const char *fastci, const char *cache_dir,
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

static bool cache_stress_verify(const char *path, const uint8_t *expect, size_t expect_len,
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

static void cache_stress_worker(void *arg) {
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

static void cache_stress_gc(void *arg) {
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

static void test_cross_process_cache_gc_stress(void) {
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

/* ---- 9e. Compile cache: cross-process workers vs concurrent GC ----
 * Four processes run `fastci <cc>` on distinct sources against one cache while
 * `fastci cache gc` loops. Every phase links and runs the produced object, so a
 * stale/false hit or a partially restored object changes the process exit code.
 * Phase 3 rewrites each source with a different value while preserving size and
 * mtime: the shared statcache must rehash, not serve the old digest. */
typedef struct {
    const char *cache_dir;
    const char *src;
    const char *obj;
    const char *exe;
    int         expect;
    bool        ok;
} cc_stress_worker_t;

static bool cc_stress_spawn(const char *const *argv, size_t argc, const char *cache_dir,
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

static void cc_stress_dump_failure(const char *what, const fci_proc_result_t *res) {
    fprintf(stderr, "cc stress %s failed (exit=%d): %.*s\n", what, res->exit_code,
            (int)res->stderr_len, res->stderr_buf != NULL ? res->stderr_buf : "");
}

static void cc_stress_worker(void *arg) {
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

static bool cc_stress_batch(const char *cache_dir, cc_stress_worker_t *args, unsigned count,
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

static void test_compile_cache_cross_process_gc(void) {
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
static void test_compile_cache_missing_blob(void) {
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

/* ---- 9f. Link cache: cross-process linkers vs concurrent GC ----
 * Four processes link distinct objects through `fastci <cc> obj -o exe` into
 * one shared cache while `fastci cache gc` loops; every executable is run so a
 * stale/partial hit changes the exit code. This GCC-style driver invocation is
 * POSIX/MinGW-only; MSVC link caching is covered by test_msvc_link_cache_*. */
typedef struct {
    const char *cache_dir;
    const char *obj;
    const char *exe;
    int         expect;
    bool        ok;
} link_stress_worker_t;

static bool link_stress_compile(const char *src, const char *obj, fci_err_t *err) {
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

static void link_stress_worker(void *arg) {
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

static bool link_stress_batch(const char *cache_dir, link_stress_worker_t *args,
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

static void test_link_cache_cross_process_gc(void) {
#if !defined(_MSC_VER) && defined(FASTCI_TEST_BIN)
    int  failed_before = g_failed;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_lkc_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

#if defined(FCI_OS_WINDOWS)
    char cache_prefix[FCI_MAX_PATH];
    char long_rel[96];
    (void)snprintf(long_rel, sizeof(long_rel), ".fastci_t_lkc_cache_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cache_prefix, sizeof(cache_prefix), cwd, long_rel), FCI_OK);
    (void)snprintf(cache, sizeof(cache), "%s", cache_prefix);
    size_t off = strlen(cache);
    for (unsigned k = 0U; k < 3U; ++k) {
        char part[81];
        memset(part, (int)('n' + k), 80U);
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
    link_stress_worker_t args[WORKERS];
    memset(args, 0, sizeof(args));

    fci_err_t err;
    fci_err_clear(&err);
    for (unsigned i = 0U; i < WORKERS; ++i) {
        char wrel[32];
        (void)snprintf(wrel, sizeof(wrel), "w%u", i);
        EXPECT_EQ_U64(fci_path_join(s_wdir[i], FCI_MAX_PATH, root, wrel), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(s_wdir[i], NULL), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(s_src[i], FCI_MAX_PATH, s_wdir[i], "unit.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(s_obj[i], FCI_MAX_PATH, s_wdir[i], "unit.o"), FCI_OK);
#if defined(FCI_OS_WINDOWS)
        EXPECT_EQ_U64(fci_path_join(s_exe[i], FCI_MAX_PATH, s_wdir[i], "unit.exe"), FCI_OK);
#else
        EXPECT_EQ_U64(fci_path_join(s_exe[i], FCI_MAX_PATH, s_wdir[i], "unit.bin"), FCI_OK);
#endif
        char text[128];
        int  n = snprintf(text, sizeof(text), "int main(void) { return %d; }\n", 40 + (int)i);
        EXPECT_TRUE(n > 0 && (size_t)n < sizeof(text));
        EXPECT_EQ_U64(fci_write_file_atomic(s_src[i], text, (size_t)n, 0644U, &err), FCI_OK);
        EXPECT_TRUE(link_stress_compile(s_src[i], s_obj[i], &err));

        args[i].cache_dir = cache;
        args[i].obj       = s_obj[i];
        args[i].exe       = s_exe[i];
        args[i].expect    = 40 + (int)i;
    }

    /* Phase 1 seeds the cache; phase 2 deletes the executables and must hit. */
    EXPECT_TRUE(link_stress_batch(cache, args, WORKERS, "4096", 1U));
    EXPECT_TRUE(link_stress_batch(cache, args, WORKERS, "4096", 1U));

    fci_ccache_summary_t sum;
    memset(&sum, 0, sizeof(sum));
    EXPECT_EQ_U64(fci_ccache_summary(cache, &sum, &err), FCI_OK);
    EXPECT_TRUE(sum.hits >= WORKERS);
    EXPECT_EQ_U64(sum.failed, 0U);

    /* Phase 3: new object content -> the link key must change. A stale hit would
     * run the old executable (40+i instead of 50+i). */
    for (unsigned i = 0U; i < WORKERS; ++i) {
        char text[128];
        int  n = snprintf(text, sizeof(text), "int main(void) { return %d; }\n", 50 + (int)i);
        EXPECT_TRUE(n > 0 && (size_t)n < sizeof(text));
        EXPECT_EQ_U64(fci_write_file_atomic(s_src[i], text, (size_t)n, 0644U, &err), FCI_OK);
        EXPECT_TRUE(link_stress_compile(s_src[i], s_obj[i], &err));
        args[i].expect = 50 + (int)i;
    }

    /* Aggressive GC: hits and misses must both return the new executable. */
    EXPECT_TRUE(link_stress_batch(cache, args, WORKERS, "0", 1U));
    EXPECT_TRUE(link_stress_batch(cache, args, WORKERS, "0", 2U));

    if (g_failed != failed_before) {
        const char *keep = getenv("FASTCI_TEST_KEEP");
        if (keep != NULL && keep[0] != '\0') {
            fprintf(stderr, "KEEP link-cache stress workspace: %s (cache %s)\n", root, cache);
            return;
        }
    }
    (void)fci_remove_tree(root, NULL);
#if defined(FCI_OS_WINDOWS)
    (void)fci_remove_tree(cache_prefix, NULL);
#endif
#endif /* !_MSC_VER */
}

/* A link hit must never be reported when the executable blob is missing:
 * deleting it must force a relink, never leave the output absent. */
static void test_link_cache_missing_blob(void) {
#if !defined(_MSC_VER) && defined(FASTCI_TEST_BIN)
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], exe[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_lkblob_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
#if defined(FCI_OS_WINDOWS)
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "unit.exe"), FCI_OK);
#else
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "unit.bin"), FCI_OK);
#endif

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int main(void) { return 60; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_stress_compile(src, obj, &err));

    link_stress_worker_t w;
    memset(&w, 0, sizeof(w));
    w.cache_dir = cache;
    w.obj       = obj;
    w.exe       = exe;
    w.expect    = 60;
    link_stress_worker(&w);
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

    /* Metadata blob remains; the executable blob does not. Must relink. */
    link_stress_worker(&w);
    EXPECT_TRUE(w.ok);
    EXPECT_TRUE(fci_file_exists(exe));

    (void)fci_remove_tree(root, NULL);
#endif /* !_MSC_VER */
}

#if defined(_MSC_VER)
/* MSVC compile-side PDB and object-output side effects still bail directly;
 * link caching for link.exe / lld-link / cl link mode is covered above. */
#if defined(FCI_OS_WINDOWS)
/* /Zi + /Fd emit a sidecar PDB whose path is build-directory specific. The
 * wrapper intentionally bails (no cache): each invocation must run cl, and the
 * PDB must be recreated even after deleting it. */
static void test_msvc_pdb_side_output_passthrough(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], pdb[FCI_MAX_PATH];
    uint64_t stamp = (uint64_t)fci_now_ns();
    (void)snprintf(root, sizeof(root), ".fastci_t_msvcpdb_%llu", (unsigned long long)stamp);
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(pdb, sizeof(pdb), root, "unit.pdb"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    const char *cl_bin = FASTCI_TEST_CC;
    bool have_cl = fci_file_exists(cl_bin);
    if (!have_cl) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int f(void) { return 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    char fo[FCI_MAX_PATH + 8U];
    char fd[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    fn = snprintf(fd, sizeof(fd), "/Fd%s", pdb);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fd));
    const char *argv[7] = {cl_bin, "/nologo", "/Zi", fd, "/c", src, fo};

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(!st.cacheable);
    EXPECT_TRUE(!st.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));
    EXPECT_TRUE(fci_file_exists(pdb));
    fci_stat_t pst;
    EXPECT_EQ_U64(fci_stat(pdb, &pst), FCI_OK);
    EXPECT_TRUE(pst.size > 0U);

    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(pdb), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(!st.cacheable);
    EXPECT_TRUE(!st.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));
    EXPECT_TRUE(fci_file_exists(pdb));

    (void)fci_remove_tree(root, NULL);
}

/* CMake's Ninja generator passes /Fd<target>.pdb to every cl compile, even in
 * Release where /Zi is absent and cl produces no PDB. /Fd alone must not
 * disable caching (it made every CMake+MSVC build a pass-through). */
static void test_msvc_fd_without_zi_cached(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], pdb[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_msvcfd_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(pdb, sizeof(pdb), root, "unit.pdb"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    const char *cl_bin = FASTCI_TEST_CC;
    bool have_cl = fci_file_exists(cl_bin);
    if (!have_cl) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int fci_fd_only(int x) { return x + 3; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    char fo[FCI_MAX_PATH + 8U];
    char fd[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    fn = snprintf(fd, sizeof(fd), "/Fd%s", pdb);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fd));
    const char *argv[7] = {cl_bin, "/nologo", "/O2", fd, "/c", src, fo};

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(st.cacheable);
    EXPECT_TRUE(!st.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));
    EXPECT_TRUE(!fci_file_exists(pdb));

    uint8_t *obj1 = NULL;
    size_t   obj1_len = 0U;
    EXPECT_EQ_U64(fci_read_file(obj, 16U * 1024U * 1024U, &obj1, &obj1_len, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(st.cacheable && st.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));
    uint8_t *obj2 = NULL;
    size_t   obj2_len = 0U;
    EXPECT_EQ_U64(fci_read_file(obj, 16U * 1024U * 1024U, &obj2, &obj2_len, &err), FCI_OK);
    EXPECT_EQ_U64(obj2_len, obj1_len);
    EXPECT_TRUE(obj1 != NULL && obj2 != NULL && memcmp(obj1, obj2, obj1_len) == 0);
    free(obj1);
    free(obj2);

    (void)fci_remove_tree(root, NULL);
}

/* MSBuild/Visual Studio commonly pass /Fo$(IntDir)\ (a directory with a
 * trailing backslash). cl writes <dir>\<source>.obj; derive that output so
 * such projects are cacheable instead of treating the directory as a blob. */
static void test_msvc_fo_directory_cached(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char out_dir[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_msvcfo_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_dir, sizeof(out_dir), root, "obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), out_dir, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(out_dir, NULL), FCI_OK);

    const char *cl_bin = FASTCI_TEST_CC;
    if (!fci_file_exists(cl_bin)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int fci_fo_dir(int x) { return x + 5; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s\\", out_dir);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    const char *argv[6] = {cl_bin, "/nologo", "/O2", "/c", src, fo};

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(st.cacheable);
    EXPECT_TRUE(!st.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));

    uint8_t *obj1 = NULL;
    size_t   obj1_len = 0U;
    EXPECT_EQ_U64(fci_read_file(obj, 16U * 1024U * 1024U, &obj1, &obj1_len, &err), FCI_OK);
    EXPECT_TRUE(obj1 != NULL && obj1_len > 0U);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(st.cacheable && st.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));
    uint8_t *obj2 = NULL;
    size_t   obj2_len = 0U;
    EXPECT_EQ_U64(fci_read_file(obj, 16U * 1024U * 1024U, &obj2, &obj2_len, &err), FCI_OK);
    EXPECT_EQ_U64(obj2_len, obj1_len);
    EXPECT_TRUE(obj1 != NULL && obj2 != NULL && memcmp(obj1, obj2, obj1_len) == 0);
    free(obj1);
    free(obj2);

    (void)fci_remove_tree(root, NULL);
}
#endif

#if defined(FASTCI_TEST_BIN)
static bool msvc_link_test_run(const char *const *argv, size_t argc, int *code) {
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

static bool msvc_link_test_tool_available(const char *tool) {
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

static bool msvc_link_test_compile(const char *src, const char *obj) {
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    if (fn <= 0 || (size_t)fn >= sizeof(fo)) return false;
    const char *argv[5] = {FASTCI_TEST_CC, "/nologo", "/c", src, fo};
    int code = -1;
    return msvc_link_test_run(argv, 5U, &code) && code == 0;
}

static bool msvc_link_test_compile_bigobj(const char *src, const char *obj) {
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    if (fn <= 0 || (size_t)fn >= sizeof(fo)) return false;
    const char *argv[6] = {FASTCI_TEST_CC, "/nologo", "/bigobj", "/c", src, fo};
    int code = -1;
    return msvc_link_test_run(argv, 6U, &code) && code == 0;
}

static bool msvc_link_test_lib(const char *lib_path, const char *obj) {
    char outarg[FCI_MAX_PATH + 8U];
    int  fn = snprintf(outarg, sizeof(outarg), "/OUT:%s", lib_path);
    if (fn <= 0 || (size_t)fn >= sizeof(outarg)) return false;
    const char *argv[4] = {"lib", "/nologo", outarg, obj};
    int code = -1;
    return msvc_link_test_run(argv, 4U, &code) && code == 0;
}

static bool msvc_link_test_exit(const char *exe, int expect) {
    const char *argv[1] = {exe};
    int code = -1;
    return msvc_link_test_run(argv, 1U, &code) && code == expect;
}

static bool msvc_link_test_copy(const char *src, const char *dst) {
    fci_err_t err;
    fci_err_clear(&err);
    return fci_copy_file(src, dst, &err) == FCI_OK;
}

static bool msvc_link_test_same_file(const char *a, const char *b) {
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

static bool msvc_link_test_filename(char *out, size_t cap, const char *spec,
                                    const char *path) {
    int n = snprintf(out, cap, spec, path);
    return n > 0 && (size_t)n < cap;
}
#endif

/* Direct link.exe / lld-link link steps are cached: miss -> hit restores the
 * executable byte-for-byte, object changes invalidate, and `fastci link.exe`
 * works as a direct launcher too. */
static void test_msvc_link_cache_direct(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("link")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH], cache2[FCI_MAX_PATH];
    char cache3[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], exe[FCI_MAX_PATH], exe2[FCI_MAX_PATH];
    char exe3[FCI_MAX_PATH];
    char outarg[FCI_MAX_PATH + 16U], outarg2[FCI_MAX_PATH + 16U], outarg3[FCI_MAX_PATH + 16U];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvcl_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache2, sizeof(cache2), root, "cache2"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache3, sizeof(cache3), root, "cache3"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "unit.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe2, sizeof(exe2), root, "unit2.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe3, sizeof(exe3), root, "unit3.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text1 = "int main(void) { return 7; }\n";
    const char *text2 = "int main(void) { return 9; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text1, strlen(text1), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(src, obj));
    EXPECT_TRUE(msvc_link_test_filename(outarg, sizeof(outarg), "/OUT:%s", exe));
    EXPECT_TRUE(msvc_link_test_filename(outarg2, sizeof(outarg2), "/OUT:%s", exe2));

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    const char *largv[5] = {"link", "/nologo", "/INCREMENTAL:NO", outarg, obj};
    fci_ccache_stats_t st1, st2, st3, st4;

    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit && fci_file_exists(exe));
    EXPECT_TRUE(msvc_link_test_exit(exe, 7));
    char eq_copy[FCI_MAX_PATH], eq_orig[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(eq_orig, sizeof(eq_orig), root, "unit.orig.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(eq_copy, sizeof(eq_copy), root, "unit.hit.exe"), FCI_OK);
    EXPECT_TRUE(msvc_link_test_copy(exe, eq_orig));

    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && st2.cache_hit && fci_file_exists(exe));
    EXPECT_TRUE(msvc_link_test_exit(exe, 7));
    EXPECT_TRUE(msvc_link_test_same_file(eq_orig, exe));

    /* Recompiling the object changes its bytes -> link miss and new behavior. */
    EXPECT_EQ_U64(fci_write_file_atomic(src, text2, strlen(text2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(src, obj));
    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 5U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && !st3.cache_hit && fci_file_exists(exe));
    EXPECT_TRUE(msvc_link_test_exit(exe, 9));
    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 5U, &st4, &err), FCI_OK);
    EXPECT_TRUE(st4.cacheable && st4.cache_hit && fci_file_exists(exe));
    EXPECT_TRUE(msvc_link_test_exit(exe, 9));

    /* Direct `fastci link.exe ...` launcher path, using FASTCI_CACHE_DIR. */
    fci_env_kv_t env[1] = {{"FASTCI_CACHE_DIR", cache2}};
    const char *dargv[6] = {FASTCI_TEST_BIN, "link.exe", "/nologo", "/INCREMENTAL:NO",
                            outarg2, obj};
    fci_proc_spec_t spec;
    fci_proc_result_t res;
    for (unsigned i = 0U; i < 2U; ++i) {
        (void)fci_remove_file(exe2);
        memset(&spec, 0, sizeof(spec));
        spec.argv             = dargv;
        spec.argc             = 6U;
        spec.cwd              = root;
        spec.env              = env;
        spec.env_count        = 1U;
        spec.timeout_ms       = 180000U;
        spec.max_output_bytes = 1024U * 1024U;
        memset(&res, 0, sizeof(res));
        bool ran = (fci_proc_run(&spec, &res, &err) == FCI_OK && res.exit_code == 0);
        if (!ran) cc_stress_dump_failure("fastci link.exe", &res);
        fci_proc_result_free(&res);
        EXPECT_TRUE(ran);
        EXPECT_TRUE(fci_file_exists(exe2));
        EXPECT_TRUE(msvc_link_test_exit(exe2, 9));
    }
    fci_ccache_summary_t sum;
    memset(&sum, 0, sizeof(sum));
    EXPECT_EQ_U64(fci_ccache_summary(cache2, &sum, &err), FCI_OK);
    EXPECT_TRUE(sum.hits >= 1U && sum.misses >= 1U);

    /* `fastci wrap --cache-dir ... -- link ...` child invocation. */
    EXPECT_TRUE(msvc_link_test_filename(outarg3, sizeof(outarg3), "/OUT:%s", exe3));
    const char *wargv[10] = {FASTCI_TEST_BIN, "wrap", "--cache-dir", cache3, "--",
                             "link", "/nologo", "/INCREMENTAL:NO", outarg3, obj};
    for (unsigned i = 0U; i < 2U; ++i) {
        (void)fci_remove_file(exe3);
        memset(&spec, 0, sizeof(spec));
        spec.argv             = wargv;
        spec.argc             = 10U;
        spec.cwd              = root;
        spec.timeout_ms       = 180000U;
        spec.max_output_bytes = 1024U * 1024U;
        memset(&res, 0, sizeof(res));
        bool ran = (fci_proc_run(&spec, &res, &err) == FCI_OK && res.exit_code == 0);
        if (!ran) cc_stress_dump_failure("fastci wrap link", &res);
        fci_proc_result_free(&res);
        EXPECT_TRUE(ran);
        EXPECT_TRUE(fci_file_exists(exe3));
        EXPECT_TRUE(msvc_link_test_exit(exe3, 9));
    }
    memset(&sum, 0, sizeof(sum));
    EXPECT_EQ_U64(fci_ccache_summary(cache3, &sum, &err), FCI_OK);
    EXPECT_TRUE(sum.hits >= 1U && sum.misses >= 1U);

    (void)fci_remove_tree(root, NULL);
#endif
}

/* cl.exe link mode (`cl obj /Fe:out [/link ...]`) is cached through the same key. */
static void test_msvc_cl_link_mode_cached(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("cl")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], exe[FCI_MAX_PATH], exe2[FCI_MAX_PATH];
    char fe[FCI_MAX_PATH + 16U], fe2[FCI_MAX_PATH + 16U];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvccllink_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "unit.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe2, sizeof(exe2), root, "unit2.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text1 = "int main(void) { return 5; }\n";
    const char *text2 = "int main(void) { return 8; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text1, strlen(text1), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(src, obj));
    EXPECT_TRUE(msvc_link_test_filename(fe, sizeof(fe), "/Fe:%s", exe));
    EXPECT_TRUE(msvc_link_test_filename(fe2, sizeof(fe2), "/Fe:%s", exe2));

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    const char *largv[6] = {"cl", "/nologo", obj, fe, "/link", "/INCREMENTAL:NO"};
    fci_ccache_stats_t st1, st2, st3;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit && fci_file_exists(exe));
    EXPECT_TRUE(msvc_link_test_exit(exe, 5));

    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 6U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && st2.cache_hit && fci_file_exists(exe));
    EXPECT_TRUE(msvc_link_test_exit(exe, 5));

    /* Plain /Fe form without /link is cached as well. */
    const char *plain[4] = {"cl", "/nologo", obj, fe2};
    fci_ccache_stats_t sp1, sp2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, plain, 4U, &sp1, &err), FCI_OK);
    EXPECT_EQ_U64(sp1.exit_code, 0);
    EXPECT_TRUE(sp1.cacheable && !sp1.cache_hit && fci_file_exists(exe2));
    EXPECT_TRUE(msvc_link_test_exit(exe2, 5));
    EXPECT_EQ_U64(fci_remove_file(exe2), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, plain, 4U, &sp2, &err), FCI_OK);
    EXPECT_TRUE(sp2.cacheable && sp2.cache_hit && fci_file_exists(exe2));

    EXPECT_EQ_U64(fci_write_file_atomic(src, text2, strlen(text2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(src, obj));
    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 6U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && !st3.cache_hit && fci_file_exists(exe));
    EXPECT_TRUE(msvc_link_test_exit(exe, 8));

    (void)fci_remove_tree(root, NULL);
#endif
}

/* DLL links cache optional import library/export outputs; a no-export DLL
 * (no .lib/.exp created) still hits and restores the DLL. */
static void test_msvc_link_cache_dll_implib(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("link")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char foo_src[FCI_MAX_PATH], foo_obj[FCI_MAX_PATH], dll[FCI_MAX_PATH];
    char lib[FCI_MAX_PATH], exp[FCI_MAX_PATH], dll_orig[FCI_MAX_PATH];
    char lib_orig[FCI_MAX_PATH], exp_orig[FCI_MAX_PATH];
    char noexp_src[FCI_MAX_PATH], noexp_obj[FCI_MAX_PATH], noexp_dll[FCI_MAX_PATH];
    char noexp_lib[FCI_MAX_PATH], noexp_exp[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvcdll_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(foo_src, sizeof(foo_src), root, "foo.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(foo_obj, sizeof(foo_obj), root, "foo.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dll, sizeof(dll), root, "foo.dll"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lib, sizeof(lib), root, "foo_custom.lib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exp, sizeof(exp), root, "foo_custom.exp"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dll_orig, sizeof(dll_orig), root, "foo.orig.dll"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lib_orig, sizeof(lib_orig), root, "foo.orig.lib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exp_orig, sizeof(exp_orig), root, "foo.orig.exp"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(noexp_src, sizeof(noexp_src), root, "noexp.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(noexp_obj, sizeof(noexp_obj), root, "noexp.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(noexp_dll, sizeof(noexp_dll), root, "noexp.dll"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(noexp_lib, sizeof(noexp_lib), root, "noexp.lib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(noexp_exp, sizeof(noexp_exp), root, "noexp.exp"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *ft = "__declspec(dllexport) int fci_dll_fn(void) { return 3; }\n";
    const char *nt = "int fci_noexp_fn(void) { return 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(foo_src, ft, strlen(ft), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(noexp_src, nt, strlen(nt), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(foo_src, foo_obj));
    EXPECT_TRUE(msvc_link_test_compile(noexp_src, noexp_obj));

    char outarg[FCI_MAX_PATH + 16U], impurg[FCI_MAX_PATH + 16U];
    EXPECT_TRUE(msvc_link_test_filename(outarg, sizeof(outarg), "/OUT:%s", dll));
    EXPECT_TRUE(msvc_link_test_filename(impurg, sizeof(impurg), "/IMPLIB:%s", lib));
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    const char *dll_argv[8] = {"link", "/nologo", "/DLL", "/INCREMENTAL:NO",
                               outarg, impurg, "/NOENTRY", foo_obj};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, dll_argv, 8U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(fci_file_exists(dll) && fci_file_exists(lib) && fci_file_exists(exp));
    EXPECT_TRUE(msvc_link_test_copy(dll, dll_orig));
    EXPECT_TRUE(msvc_link_test_copy(lib, lib_orig));
    EXPECT_TRUE(msvc_link_test_copy(exp, exp_orig));

    (void)fci_remove_file(dll);
    (void)fci_remove_file(lib);
    (void)fci_remove_file(exp);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, dll_argv, 8U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(dll) && fci_file_exists(lib) && fci_file_exists(exp));
    EXPECT_TRUE(msvc_link_test_same_file(dll_orig, dll));
    EXPECT_TRUE(msvc_link_test_same_file(lib_orig, lib));
    EXPECT_TRUE(msvc_link_test_same_file(exp_orig, exp));

    EXPECT_TRUE(msvc_link_test_filename(outarg, sizeof(outarg), "/OUT:%s", noexp_dll));
    const char *noexp_argv[7] = {"link", "/nologo", "/DLL", "/NOENTRY",
                                 "/INCREMENTAL:NO", outarg, noexp_obj};
    fci_ccache_stats_t sn1, sn2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, noexp_argv, 7U, &sn1, &err), FCI_OK);
    EXPECT_EQ_U64(sn1.exit_code, 0);
    EXPECT_TRUE(sn1.cacheable && !sn1.cache_hit && fci_file_exists(noexp_dll));
    EXPECT_TRUE(!fci_file_exists(noexp_lib) && !fci_file_exists(noexp_exp));
    EXPECT_EQ_U64(fci_remove_file(noexp_dll), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, noexp_argv, 7U, &sn2, &err), FCI_OK);
    EXPECT_EQ_U64(sn2.exit_code, 0);
    EXPECT_TRUE(sn2.cacheable && sn2.cache_hit && fci_file_exists(noexp_dll));
    EXPECT_TRUE(!fci_file_exists(noexp_lib) && !fci_file_exists(noexp_exp));

    (void)fci_remove_tree(root, NULL);
#endif
}

/* .drectve /DEFAULTLIB from an object is followed into the fixture library;
 * mutating that library in place invalidates the cached link. */
static void test_msvc_link_cache_drectve_defaultlib(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("link") || !msvc_link_test_tool_available("lib")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH], libdir[FCI_MAX_PATH];
    char main_src[FCI_MAX_PATH], main_obj[FCI_MAX_PATH];
    char dep_src[FCI_MAX_PATH], dep_obj[FCI_MAX_PATH];
    char dep2_src[FCI_MAX_PATH], dep2_obj[FCI_MAX_PATH];
    char libpath[FCI_MAX_PATH], app[FCI_MAX_PATH], outarg[FCI_MAX_PATH + 16U];
    char libarg[FCI_MAX_PATH + 16U];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvcdir_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libdir, sizeof(libdir), root, "lib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep2_src, sizeof(dep2_src), root, "dep2.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep2_obj, sizeof(dep2_obj), root, "dep2.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libpath, sizeof(libpath), libdir, "fcimutlib.lib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(libdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *main_text =
        "#pragma comment(lib, \"fcimutlib\")\n"
        "int fci_dep(void);\n"
        "int main(void) { return fci_dep(); }\n";
    const char *dep_a = "int fci_dep(void) { return 5; }\n";
    const char *dep_b = "int fci_dep(void) { return 6; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_text, strlen(main_text), 0644U, &err),
                  FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_a, strlen(dep_a), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(dep2_src, dep_b, strlen(dep_b), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(main_src, main_obj));
    EXPECT_TRUE(msvc_link_test_compile(dep_src, dep_obj));
    EXPECT_TRUE(msvc_link_test_compile(dep2_src, dep2_obj));
    EXPECT_TRUE(msvc_link_test_lib(libpath, dep_obj));

    EXPECT_TRUE(msvc_link_test_filename(outarg, sizeof(outarg), "/OUT:%s", app));
    EXPECT_TRUE(msvc_link_test_filename(libarg, sizeof(libarg), "/LIBPATH:%s", libdir));
    const char *largv[6] = {"link", "/nologo", "/INCREMENTAL:NO", outarg, libarg, main_obj};
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st1, st2, st3, st4;

    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit && fci_file_exists(app));
    EXPECT_TRUE(msvc_link_test_exit(app, 5));

    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 6U, &st2, &err), FCI_OK);
    EXPECT_TRUE(st2.cacheable && st2.cache_hit && msvc_link_test_exit(app, 5));

    /* Replace the library blob in place (same path, same command line). */
    EXPECT_TRUE(msvc_link_test_lib(libpath, dep2_obj));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 6U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && !st3.cache_hit && fci_file_exists(app));
    EXPECT_TRUE(msvc_link_test_exit(app, 6));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 6U, &st4, &err), FCI_OK);
    EXPECT_TRUE(st4.cacheable && st4.cache_hit && msvc_link_test_exit(app, 6));

    (void)fci_remove_tree(root, NULL);
#endif
}

/* /LIBPATH and LIB environment changes invalidate the link key, and restoring
 * the earlier search path hits the original entry. */
static void test_msvc_link_cache_libpath_and_lib_env(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("link") || !msvc_link_test_tool_available("lib")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char lib1[FCI_MAX_PATH], lib2[FCI_MAX_PATH];
    char main_src[FCI_MAX_PATH], main_obj[FCI_MAX_PATH];
    char dep_src[FCI_MAX_PATH], dep_obj[FCI_MAX_PATH];
    char l1[FCI_MAX_PATH], l2[FCI_MAX_PATH], app[FCI_MAX_PATH], app_env[FCI_MAX_PATH];
    char outarg[FCI_MAX_PATH + 16U], outenv[FCI_MAX_PATH + 16U];
    char lparg1[FCI_MAX_PATH + 16U], lparg2[FCI_MAX_PATH + 16U];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvclibpath_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lib1, sizeof(lib1), root, "lib1"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lib2, sizeof(lib2), root, "lib2"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(l1, sizeof(l1), lib1, "fci_lp.lib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(l2, sizeof(l2), lib2, "fci_lp.lib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app_env, sizeof(app_env), root, "app_env.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(lib1, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(lib2, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *main_text =
        "#pragma comment(lib, \"fci_lp\")\n"
        "int fci_lp_dep(void);\n"
        "int main(void) { return fci_lp_dep(); }\n";
    const char *dep_1 = "int fci_lp_dep(void) { return 11; }\n";
    const char *dep_2 = "int fci_lp_dep(void) { return 22; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_text, strlen(main_text), 0644U, &err),
                  FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(main_src, main_obj));
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_1, strlen(dep_1), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(dep_src, dep_obj));
    EXPECT_TRUE(msvc_link_test_lib(l1, dep_obj));
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_2, strlen(dep_2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(dep_src, dep_obj));
    EXPECT_TRUE(msvc_link_test_lib(l2, dep_obj));

    EXPECT_TRUE(msvc_link_test_filename(outarg, sizeof(outarg), "/OUT:%s", app));
    EXPECT_TRUE(msvc_link_test_filename(lparg1, sizeof(lparg1), "/LIBPATH:%s", lib1));
    EXPECT_TRUE(msvc_link_test_filename(lparg2, sizeof(lparg2), "/LIBPATH:%s", lib2));
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;

    const char *lp1[6] = {"link", "/nologo", "/INCREMENTAL:NO", outarg, lparg1, main_obj};
    const char *lp2[6] = {"link", "/nologo", "/INCREMENTAL:NO", outarg, lparg2, main_obj};
    fci_ccache_stats_t st1, st2, st3;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, lp1, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit && msvc_link_test_exit(app, 11));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, lp1, 6U, &st2, &err), FCI_OK);
    EXPECT_TRUE(st2.cacheable && st2.cache_hit && msvc_link_test_exit(app, 11));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, lp2, 6U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && !st3.cache_hit && msvc_link_test_exit(app, 22));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, lp1, 6U, &st3, &err), FCI_OK);
    EXPECT_TRUE(st3.cacheable && st3.cache_hit && msvc_link_test_exit(app, 11));

    /* LIB env path change (no /LIBPATH on the command line). */
    test_env_slot_t slot[1];
    slot[0].name = "LIB";
    test_env_save_all(slot, 1U);
    const char *orig = (slot[0].was_set && slot[0].orig_val != NULL) ? slot[0].orig_val : "";
    char env_a[16384], env_b[16384];
    int  na = snprintf(env_a, sizeof(env_a), "%s%s%s", orig, orig[0] != '\0' ? ";" : "", lib1);
    int  nb = snprintf(env_b, sizeof(env_b), "%s%s%s", orig, orig[0] != '\0' ? ";" : "", lib2);
    EXPECT_TRUE(na > 0 && (size_t)na < sizeof(env_a));
    EXPECT_TRUE(nb > 0 && (size_t)nb < sizeof(env_b));
    EXPECT_TRUE(msvc_link_test_filename(outenv, sizeof(outenv), "/OUT:%s", app_env));
    const char *env_argv[5] = {"link", "/nologo", "/INCREMENTAL:NO", outenv, main_obj};
    fci_ccache_stats_t se1, se2, se3;
    test_env_set_var("LIB", env_a);
    EXPECT_EQ_U64(fci_remove_file(app_env), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, env_argv, 5U, &se1, &err), FCI_OK);
    EXPECT_EQ_U64(se1.exit_code, 0);
    EXPECT_TRUE(se1.cacheable && !se1.cache_hit && msvc_link_test_exit(app_env, 11));
    EXPECT_EQ_U64(fci_remove_file(app_env), FCI_OK);
    test_env_set_var("LIB", env_b);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, env_argv, 5U, &se2, &err), FCI_OK);
    EXPECT_EQ_U64(se2.exit_code, 0);
    EXPECT_TRUE(se2.cacheable && !se2.cache_hit && msvc_link_test_exit(app_env, 22));
    EXPECT_EQ_U64(fci_remove_file(app_env), FCI_OK);
    test_env_set_var("LIB", env_a);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, env_argv, 5U, &se3, &err), FCI_OK);
    EXPECT_TRUE(se3.cacheable && se3.cache_hit && msvc_link_test_exit(app_env, 11));
    test_env_restore_all(slot, 1U);

    (void)fci_remove_tree(root, NULL);
#endif
}

/* @response files are expanded for the key but executed verbatim; editing the
 * response file changes the key. */
static void test_msvc_link_cache_response_file(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("link")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], exe[FCI_MAX_PATH], rsp[FCI_MAX_PATH];
    char rsp_arg[FCI_MAX_PATH + 4U];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvcrsp_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "unit.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rsp, sizeof(rsp), root, "link.rsp"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int main(void) { return 13; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(src, obj));
    char body[FCI_MAX_PATH * 3U];
    int  b1 = snprintf(body, sizeof(body),
                       "/nologo /INCREMENTAL:NO /OUT:\"%s\" \"%s\"\n", exe, obj);
    EXPECT_TRUE(b1 > 0 && (size_t)b1 < sizeof(body));
    EXPECT_EQ_U64(fci_write_file_atomic(rsp, body, (size_t)b1, 0644U, &err), FCI_OK);
    int ra = snprintf(rsp_arg, sizeof(rsp_arg), "@%s", rsp);
    EXPECT_TRUE(ra > 0 && (size_t)ra < sizeof(rsp_arg));

    const char *argv[2] = {"link", rsp_arg};
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st1, st2, st3;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 2U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit && msvc_link_test_exit(exe, 13));
    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 2U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && st2.cache_hit && msvc_link_test_exit(exe, 13));

    int b2 = snprintf(body, sizeof(body),
                      "/nologo /INCREMENTAL:NO /OPT:REF /OUT:\"%s\" \"%s\"\n", exe, obj);
    EXPECT_TRUE(b2 > 0 && (size_t)b2 < sizeof(body));
    EXPECT_EQ_U64(fci_write_file_atomic(rsp, body, (size_t)b2, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 2U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && !st3.cache_hit && msvc_link_test_exit(exe, 13));

    (void)fci_remove_tree(root, NULL);
#endif
}

/* PDB and manifest side outputs are cached and restored; the debug PDB path is
 * part of the key so changing it cannot serve a stale debug binary. */
static void test_msvc_link_cache_side_outputs(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("link")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], exe[FCI_MAX_PATH], pdb[FCI_MAX_PATH];
    char pdb2[FCI_MAX_PATH], man_exe[FCI_MAX_PATH], man[FCI_MAX_PATH];
    char exe_orig[FCI_MAX_PATH], pdb_orig[FCI_MAX_PATH], man_orig[FCI_MAX_PATH], man_exe_orig[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvcside_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "app.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(pdb, sizeof(pdb), root, "app.pdb"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(pdb2, sizeof(pdb2), root, "other.pdb"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(man_exe, sizeof(man_exe), root, "man.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(man, sizeof(man), root, "man.exe.manifest"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe_orig, sizeof(exe_orig), root, "app.orig.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(pdb_orig, sizeof(pdb_orig), root, "app.orig.pdb"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(man_orig, sizeof(man_orig), root, "man.orig.manifest"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(man_exe_orig, sizeof(man_exe_orig), root, "man.orig.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int main(void) { return 0; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(src, obj));

    char outarg[FCI_MAX_PATH + 16U], pdbarg[FCI_MAX_PATH + 16U], pdbarg2[FCI_MAX_PATH + 16U];
    EXPECT_TRUE(msvc_link_test_filename(outarg, sizeof(outarg), "/OUT:%s", exe));
    EXPECT_TRUE(msvc_link_test_filename(pdbarg, sizeof(pdbarg), "/PDB:%s", pdb));
    EXPECT_TRUE(msvc_link_test_filename(pdbarg2, sizeof(pdbarg2), "/PDB:%s", pdb2));
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    const char *dargv[7] = {"link", "/nologo", "/DEBUG", "/INCREMENTAL:NO",
                            outarg, pdbarg, obj};
    fci_ccache_stats_t st1, st2, st3;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, dargv, 7U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(fci_file_exists(exe) && fci_file_exists(pdb));
    EXPECT_TRUE(msvc_link_test_copy(exe, exe_orig));
    EXPECT_TRUE(msvc_link_test_copy(pdb, pdb_orig));

    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(pdb), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, dargv, 7U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(exe) && fci_file_exists(pdb));
    EXPECT_TRUE(msvc_link_test_same_file(exe_orig, exe));
    EXPECT_TRUE(msvc_link_test_same_file(pdb_orig, pdb));

    /* Same executable path with a different PDB path embeds a different path. */
    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(pdb), FCI_OK);
    const char *dargv2[7] = {"link", "/nologo", "/DEBUG", "/INCREMENTAL:NO",
                             outarg, pdbarg2, obj};
    EXPECT_EQ_U64(fci_ccache_exec(&copts, dargv2, 7U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && !st3.cache_hit && fci_file_exists(pdb2));

    EXPECT_TRUE(msvc_link_test_filename(outarg, sizeof(outarg), "/OUT:%s", man_exe));
    const char *margv[6] = {"link", "/nologo", "/MANIFEST", "/INCREMENTAL:NO",
                            outarg, obj};
    fci_ccache_stats_t sm1, sm2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, margv, 6U, &sm1, &err), FCI_OK);
    EXPECT_EQ_U64(sm1.exit_code, 0);
    EXPECT_TRUE(sm1.cacheable && !sm1.cache_hit);
    EXPECT_TRUE(fci_file_exists(man_exe) && fci_file_exists(man));
    EXPECT_TRUE(msvc_link_test_copy(man_exe, man_exe_orig));
    EXPECT_TRUE(msvc_link_test_copy(man, man_orig));
    EXPECT_EQ_U64(fci_remove_file(man_exe), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(man), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, margv, 6U, &sm2, &err), FCI_OK);
    EXPECT_EQ_U64(sm2.exit_code, 0);
    EXPECT_TRUE(sm2.cacheable && sm2.cache_hit);
    EXPECT_TRUE(fci_file_exists(man_exe) && fci_file_exists(man));
    EXPECT_TRUE(msvc_link_test_same_file(man_exe_orig, man_exe));
    EXPECT_TRUE(msvc_link_test_same_file(man_orig, man));

    (void)fci_remove_tree(root, NULL);
#endif
}

/* Unsupported options, incremental links and unresolved default libraries are
 * transparent pass-throughs: no stale hit is served on a repeat run. */
static void test_msvc_link_cache_fallback_not_stale(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("link")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], missing_src[FCI_MAX_PATH], missing_obj[FCI_MAX_PATH];
    char map_exe[FCI_MAX_PATH], map_file[FCI_MAX_PATH];
    char inc_exe[FCI_MAX_PATH], inc_ilk[FCI_MAX_PATH];
    char fast_exe[FCI_MAX_PATH], fast_pdb[FCI_MAX_PATH];
    char unk_exe[FCI_MAX_PATH], missing_exe[FCI_MAX_PATH];
    char out[FCI_MAX_PATH + 16U];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvcfallback_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(missing_src, sizeof(missing_src), root, "missing.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(missing_obj, sizeof(missing_obj), root, "missing.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(map_exe, sizeof(map_exe), root, "map.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(map_file, sizeof(map_file), root, "map.map"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(inc_exe, sizeof(inc_exe), root, "inc.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(inc_ilk, sizeof(inc_ilk), root, "inc.ilk"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fast_exe, sizeof(fast_exe), root, "fast.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fast_pdb, sizeof(fast_pdb), root, "fast.pdb"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(unk_exe, sizeof(unk_exe), root, "unk.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(missing_exe, sizeof(missing_exe), root, "missing.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int main(void) { return 0; }\n";
    const char *missing_text =
        "#pragma comment(lib, \"fci_missing_lib\")\n"
        "int fci_missing_fn(void);\n"
        "int main(void) { return fci_missing_fn(); }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(missing_src, missing_text, strlen(missing_text), 0644U,
                                        &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(src, obj));
    EXPECT_TRUE(msvc_link_test_compile(missing_src, missing_obj));

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;

    /* /MAP creates a side output not modeled -> direct both times. */
    EXPECT_TRUE(msvc_link_test_filename(out, sizeof(out), "/OUT:%s", map_exe));
    const char *map_argv[6] = {"link", "/nologo", "/MAP", "/INCREMENTAL:NO", out, obj};
    fci_ccache_stats_t st;
    for (unsigned i = 0U; i < 2U; ++i) {
        (void)fci_remove_file(map_exe);
        (void)fci_remove_file(map_file);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, map_argv, 6U, &st, &err), FCI_OK);
        EXPECT_EQ_U64(st.exit_code, 0);
        EXPECT_TRUE(!st.cacheable && !st.cache_hit);
        EXPECT_TRUE(fci_file_exists(map_exe) && fci_file_exists(map_file));
    }

    /* Bare /INCREMENTAL produces an .ilk and is never cached. */
    EXPECT_TRUE(msvc_link_test_filename(out, sizeof(out), "/OUT:%s", inc_exe));
    const char *inc_argv[5] = {"link", "/nologo", "/INCREMENTAL", out, obj};
    for (unsigned i = 0U; i < 2U; ++i) {
        (void)fci_remove_file(inc_exe);
        (void)fci_remove_file(inc_ilk);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, inc_argv, 5U, &st, &err), FCI_OK);
        EXPECT_EQ_U64(st.exit_code, 0);
        EXPECT_TRUE(!st.cacheable && !st.cache_hit);
        EXPECT_TRUE(fci_file_exists(inc_exe) && fci_file_exists(inc_ilk));
    }

    /* /DEBUG:FASTLINK side outputs are not modeled. */
    EXPECT_TRUE(msvc_link_test_filename(out, sizeof(out), "/OUT:%s", fast_exe));
    const char *fast_argv[6] = {"link", "/nologo", "/DEBUG:FASTLINK", "/INCREMENTAL:NO",
                                out, obj};
    for (unsigned i = 0U; i < 2U; ++i) {
        (void)fci_remove_file(fast_exe);
        (void)fci_remove_file(fast_pdb);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, fast_argv, 6U, &st, &err), FCI_OK);
        EXPECT_EQ_U64(st.exit_code, 0);
        EXPECT_TRUE(!st.cacheable && !st.cache_hit);
        EXPECT_TRUE(fci_file_exists(fast_exe) && fci_file_exists(fast_pdb));
    }

    /* Unknown option: link succeeds with a warning, but is run every time. */
    EXPECT_TRUE(msvc_link_test_filename(out, sizeof(out), "/OUT:%s", unk_exe));
    const char *unk_argv[6] = {"link", "/nologo", "/INCREMENTAL:NO", out, "/FOOFLAG", obj};
    for (unsigned i = 0U; i < 2U; ++i) {
        (void)fci_remove_file(unk_exe);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, unk_argv, 6U, &st, &err), FCI_OK);
        EXPECT_EQ_U64(st.exit_code, 0);
        EXPECT_TRUE(!st.cacheable && !st.cache_hit);
        EXPECT_TRUE(fci_file_exists(unk_exe));
    }

    /* Unresolved .drectve default library falls back; link fails cleanly. */
    EXPECT_TRUE(msvc_link_test_filename(out, sizeof(out), "/OUT:%s", missing_exe));
    const char *miss_argv[5] = {"link", "/nologo", "/INCREMENTAL:NO", out, missing_obj};
    for (unsigned i = 0U; i < 2U; ++i) {
        EXPECT_EQ_U64(fci_ccache_exec(&copts, miss_argv, 5U, &st, &err), FCI_OK);
        EXPECT_TRUE(st.exit_code != 0);
        EXPECT_TRUE(!st.cacheable && !st.cache_hit);
    }

    (void)fci_remove_tree(root, NULL);
#endif
}

/* /bigobj objects are parsed for .drectve and link cache normally. */
static void test_msvc_link_cache_bigobj(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("link")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], exe[FCI_MAX_PATH];
    char outarg[FCI_MAX_PATH + 16U];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvcbig_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "big.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "big.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "big.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int main(void) { return 17; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile_bigobj(src, obj));
    EXPECT_TRUE(msvc_link_test_filename(outarg, sizeof(outarg), "/OUT:%s", exe));
    const char *argv[5] = {"link", "/nologo", "/INCREMENTAL:NO", outarg, obj};
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit && msvc_link_test_exit(exe, 17));
    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st2, &err), FCI_OK);
    EXPECT_TRUE(st2.exit_code == 0 && st2.cacheable && st2.cache_hit &&
                msvc_link_test_exit(exe, 17));

    (void)fci_remove_tree(root, NULL);
#endif
}
#endif /* _MSC_VER */

/* ---- 9g. Scheduler statcache: mtime/size-preserving header edit ----
 * Each fastci run is a separate process, so the digest must come back from
 * <cache>/statcache.bin. The header is edited in place (same size) and its
 * mtime restored: only ctime/USN/sample-CRC can tell the content changed.
 * ext4/NTFS store the restored timestamp exactly; WSL DrvFs rounds it, so
 * there the edit is detected by the mtime change instead (still a valid miss). */
static int statcache_test_report_field(const char *path, const char *field) {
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

static bool statcache_test_run(const char *ws, const char *cache, const char *report,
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

static bool statcache_test_out_is(const char *path, const char *expect, size_t expect_len) {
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

static void test_scheduler_statcache_mtime_preserved(void) {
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
static void test_action_store_error_does_not_fail_job(void) {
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

/* stats.log is append-only and bounded by FCI_STATS_MAX_BYTES; the summary
 * reads at most that many bytes. Once the file grows past the cap, appends keep
 * growing it and the newest lines are never read. A rollover must reset it
 * before appending. FASTCI_STATS_MAX_BYTES makes the cap testable. */
static void test_stats_log_rollover(void) {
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

/* Two statcache instances opened before either flush both start empty. The
 * second flush must merge the first instance's entries, not overwrite them:
 * concurrent processes lose each other's hashes with last-writer-wins. */
/* A truncated statcache record, wrong count or trailing garbage (even with a
 * recomputed CRC) must discard the whole cache file rather than loading a
 * partial table. */
static void test_statcache_reject_malformed_framing(void) {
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

static void test_statcache_flush_merge(void) {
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

/* Two flushes that start together must serialize through the inter-process
 * lock: without it both can load the empty file and the last writer discards
 * the other's entry. Repeat with a fresh statcache path so previous entries
 * cannot mask a loss. */
typedef struct {
    fci_mutex_t *mu;
    fci_cond_t  *cv;
    int          arrived;
    int          total;
    int          generation;
} statcache_barrier_t;

static void statcache_barrier_wait(statcache_barrier_t *b) {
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

typedef struct {
    const char             *scpath;
    const char             *file;
    statcache_barrier_t    *barrier;
    bool                    ok;
} statcache_flush_thread_arg_t;

static void statcache_flush_thread(void *arg) {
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

static void test_statcache_concurrent_flush(void) {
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

/* True cross-process version of the flush lock: two helper processes open the
 * same empty statcache, hash different files, wait for a shared gate, then
 * flush together. The inter-process lock must keep both entries. */
typedef struct {
    const char *scpath;
    const char *file;
    const char *gate;
    const char *ready;
    bool        ok;
} statcache_xproc_arg_t;

static void statcache_xproc_thread(void *arg) {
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

static void test_statcache_cross_process_flush(void) {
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

/* ---- 10. Multi-language SIMD dependency scanner (all 10 language families) ---- */
static void test_multilang_dep_scanner(void) {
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
static void test_rust_multiline_dep_tokens(void) {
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
static void test_direct_spawn_and_statcache_sched(void) {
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

/* ---- 12. Multi-language compiler wrapper (simulated rustc / RUSTC_WRAPPER & esbuild) ---- */
static void test_multilang_wrap_cache(void) {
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

    test_env_slot_t env_saved[1] = {{"FASTCI_RUST_ENV_PROBE", false, NULL}};
    test_env_save_all(env_saved, 1U);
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
    test_env_restore_all(env_saved, 1U);

    /* esbuild single-outfile caching + TS transitive dependency invalidation */
    char of_arg[FCI_MAX_PATH + 16U];
    (void)snprintf(of_arg, sizeof(of_arg), "--outfile=%s", js_out);
    const char *e_argv[4] = {fake_esb, ts_entry, "--bundle", of_arg};
    fci_ccache_stats_t e1, e2, e3;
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

    (void)fci_remove_tree(root, NULL);
#endif
}

/* ---- Helpers for Phase 3 tests ---- */
static void test_sleep_ms(uint32_t ms) {
#if defined(FCI_OS_WINDOWS)
    Sleep((DWORD)ms);
#else
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000U);
    ts.tv_nsec = (long)((ms % 1000U) * 1000000U);
    (void)nanosleep(&ts, NULL);
#endif
}

static bool test_overwrite_preserve_mtime(const char *path, size_t offset, uint8_t new_byte,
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

/* ---- 13. Statcache v5 same-mtime/same-size tamper detection & critical_inputs ---- */
static void test_statcache_v2_tamper_and_critical_inputs(void) {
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
static void test_statcache_recent_fast_guards(void) {
    char root[FCI_MAX_PATH], sc_path[FCI_MAX_PATH], fpath[FCI_MAX_PATH];
    char fpath2[FCI_MAX_PATH], fpath3[FCI_MAX_PATH], fpath4[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_scfast_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sc_path, sizeof(sc_path), root, "sc.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fpath,   sizeof(fpath),   root, "buf.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fpath2,  sizeof(fpath2),  root, "mac.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fpath3,  sizeof(fpath3),  root, "rec.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fpath4,  sizeof(fpath4),  root, "recok.bin"), FCI_OK);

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
    fci_statcache_close(sc2);
    fci_statcache_close(sc);
    (void)fci_remove_tree(root, NULL);
}

/* ---- 14. Remote CAS `file://` backend across isolated ephemeral runners + read-only ---- */
static void test_remote_cas_file_backend(void) {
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

/* ---- 14b. Remote CAS blob integrity + parallel file:// staging ---- */
typedef struct {
    const char         *url;
    const fci_digest_t *key;
    const char         *data;
    size_t              data_len;
    char                cas_dir[FCI_MAX_PATH];
    bool                push;
    bool                ok;
} mt_blob_arg_t;

static void mt_blob_worker(void *arg) {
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

static void test_remote_cas_blob_integrity_and_parallel(void) {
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

/* ---- 15. Built-in HTTP/1.1 Remote CAS server + Bearer auth + BLAKE3 tamper rejection ---- */
typedef struct {
    fci_remote_serve_opts_t opts;
    fci_status_t            status;
} test_srv_arg_t;

#if defined(FCI_OS_WINDOWS)
static unsigned __stdcall test_http_srv_thread(void *arg) {
    test_srv_arg_t *a = (test_srv_arg_t *)arg;
    a->status = fci_remote_cas_serve(&a->opts, NULL);
    return 0U;
}
#else
static void *test_http_srv_thread(void *arg) {
    test_srv_arg_t *a = (test_srv_arg_t *)arg;
    a->status = fci_remote_cas_serve(&a->opts, NULL);
    return NULL;
}
#endif

static void test_remote_cas_http_server_and_integrity(void) {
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

/* ---- 16. Compiler wrapper @file.rsp expansion + cached toolchain version fingerprint ---- */
static void test_ccache_rsp_and_toolchain_fingerprint(void) {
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

/* ---- 17. Multi-threaded HTTP/1.1 Keep-Alive Remote CAS + ping healthcheck ---- */
typedef struct {
    const char        *url;
    const char        *token;
    const fci_cas_t   *cas_src;
    const fci_cas_t   *cas_dst;
    fci_digest_t       key;
    bool               ok;
} mt_client_arg_t;

static void mt_remote_client_fn(void *arg) {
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

static void test_remote_cas_mt_keepalive_and_ping(void) {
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
static void test_remote_cas_prune_preserves_staging(void) {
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

/* Concurrent PUT/GET storm against a server that prunes aggressively. Every
 * confirmed PUT must later be either a byte-exact hit or a clean 404 (pruned);
 * a partial/corrupt body increments client errors and fails. A persistent
 * in-flight .part must survive the whole run. */
typedef struct {
    const char *url;
    unsigned    id;
    unsigned    iterations;
    fci_cas_t  *src;
    fci_cas_t  *dst;
    bool        ok;
} prune_storm_client_t;

static void prune_storm_client_fn(void *arg) {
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

static void test_remote_cas_concurrent_put_prune_stress(void) {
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

/* The remote client/server use fopen() for blob streams. On Windows fopen()
 * needs the \\?\ prefix above MAX_PATH; exercise a long storage dir, a long
 * local CAS source and a long fetch destination. */
#if defined(FCI_OS_WINDOWS)
static void test_remote_cas_long_storage_path(void) {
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

/* Malformed/pipelined HTTP framing storm: concurrent TE+CL, duplicate
 * Content-Length, invalid routes and truncated bodies. The server must stay
 * alive and serve a valid PUT/GET afterwards. Deterministic framing verdicts
 * are covered by test_remote_cas_http_framing_security. */
typedef struct {
    uint16_t port;
    unsigned id;
    bool     ok;
} framing_storm_arg_t;

static void framing_storm_thread(void *arg) {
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

static void test_remote_cas_http_framing_storm(void) {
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

/* Three helper processes push/fetch real action archives (CAS .slz + meta)
 * against a server pruning at 1 MiB. Every fetched action must restore the
 * exact 150 KiB output; every miss must be a clean 404. */
typedef struct {
    const char *url;
    const char *root;
    unsigned    id;
    bool        ok;
} action_storm_arg_t;

static void action_storm_thread(void *arg) {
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

static void test_remote_cas_action_prune_stress(void) {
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

/* ---- 18. Globs, !exclusions, and toolchain_cmd invalidation ---- */
static void test_globs_exclusions_and_toolchain_cmd(void) {
    /* Pure glob matcher unit assertions */
    EXPECT_TRUE(fci_glob_match("*.c", "main.c"));
    EXPECT_TRUE(!fci_glob_match("*.c", "src/main.c"));
    EXPECT_TRUE(fci_glob_match("src/**/*.c", "src/a/b/main.c"));
    EXPECT_TRUE(fci_glob_match("src/**/*.c", "src/main.c"));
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
static void test_security_route_and_exclusion_guards(void) {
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
static void test_blake3_hash4_and_multichunk(void) {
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

/* ---- 21. Phase 5: OS fast-paths, in-memory CAS blobs & dep_scan statcache integration ---- */
static void test_os_cas_blob_mem_and_depscan_statcache(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], sc_path[FCI_MAX_PATH];
    char sub[FCI_MAX_PATH], src_f[FCI_MAX_PATH], dst_f[FCI_MAX_PATH], missing_dst[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_p5_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir,        sizeof(cdir),        root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sc_path,     sizeof(sc_path),     root, "statcache.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sub,         sizeof(sub),         root, "sub"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src_f,       sizeof(src_f),       root, "sub/exec.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dst_f,       sizeof(dst_f),       root, "restored/exec.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(missing_dst, sizeof(missing_dst), root, "never_created/out.bin"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(sub, &err), FCI_OK);
    /* Second fci_mkdir_p on existing directory exercises fast-path */
    EXPECT_EQ_U64(fci_mkdir_p(sub, &err), FCI_OK);
    EXPECT_TRUE(!fci_is_regular_file(sub));
    EXPECT_TRUE(!fci_is_regular_file(src_f));

    const char *bin_payload = "#!/bin/sh\necho fastci-restore-ok\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src_f, bin_payload, strlen(bin_payload), 0755U, &err), FCI_OK);
    EXPECT_TRUE(fci_is_regular_file(src_f));

    /* fci_restore_file on missing src must return FCI_ERR_NOTFOUND without creating dst parent */
    EXPECT_EQ_U64(fci_restore_file(missing_dst, missing_dst, &err), FCI_ERR_NOTFOUND);
    {
        char never_dir[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(never_dir, sizeof(never_dir), root, "never_created"), FCI_OK);
        EXPECT_TRUE(!fci_is_dir(never_dir));
    }

    /* fci_restore_file copies payload and preserves executable mode bit on POSIX */
    EXPECT_EQ_U64(fci_restore_file(src_f, dst_f, &err), FCI_OK);
    EXPECT_TRUE(fci_is_regular_file(dst_f));
    uint8_t *got = NULL;
    size_t   glen = 0;
    EXPECT_EQ_U64(fci_read_file(dst_f, 4096U, &got, &glen, &err), FCI_OK);
    EXPECT_EQ_U64(glen, strlen(bin_payload));
    EXPECT_TRUE(memcmp(got, bin_payload, glen) == 0);
    free(got);
#if !defined(FCI_OS_WINDOWS)
    {
        fci_stat_t dst_st;
        EXPECT_EQ_U64(fci_stat(dst_f, &dst_st), FCI_OK);
        EXPECT_TRUE((dst_st.mode & 0111U) != 0U);
    }
#endif

    /* In-memory CAS blob put/read (including 0-byte blob) */
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 1U, &err), FCI_OK);
    fci_digest_t bk, bk_empty;
    fci_blake3("blob-mem-key", 12U, &bk);
    fci_blake3("blob-empty-key", 14U, &bk_empty);

    bool hit = true;
    uint8_t *bdata = NULL;
    size_t   blen  = 99U;
    EXPECT_EQ_U64(fci_cas_read_blob(&cas, &bk, 4096U, &bdata, &blen, &hit, &err), FCI_OK);
    EXPECT_TRUE(!hit && bdata == NULL && blen == 0U);

    const char *stdout_msg = "compiler warning: unused variable\n";
    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas, &bk, stdout_msg, strlen(stdout_msg), &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_read_blob(&cas, &bk, 4096U, &bdata, &blen, &hit, &err), FCI_OK);
    EXPECT_TRUE(hit && bdata != NULL && blen == strlen(stdout_msg));
    EXPECT_TRUE(memcmp(bdata, stdout_msg, blen) == 0);
    free(bdata);
    bdata = NULL;

    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas, &bk_empty, "", 0U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_read_blob(&cas, &bk_empty, 4096U, &bdata, &blen, &hit, &err), FCI_OK);
    EXPECT_TRUE(hit && blen == 0U);
    free(bdata);
    bdata = NULL;

    /* dep_scan + statcache integration (FAST / SAMPLE / tamper + multi-line block comments) */
    char ws[FCI_MAX_PATH], c_main[FCI_MAX_PATH], c_hdr[FCI_MAX_PATH];
    char rs_main[FCI_MAX_PATH], rs_sub[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(ws,      sizeof(ws),      root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(c_main,  sizeof(c_main),  ws, "src/main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(c_hdr,   sizeof(c_hdr),   ws, "inc/defs.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rs_main, sizeof(rs_main), ws, "rs/lib.rs"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rs_sub,  sizeof(rs_sub),  ws, "rs/util.rs"), FCI_OK);

    const char *c_src =
        "/* multi-line block\n"
        "   #include \"fake1.h\"\n"
        "*/ /* immediate second block\n"
        "#include \"fake2.h\"\n"
        "*/\n"
        "#include \"defs.h\"\n"
        "int f(void) { return DEF_VAL; }\n";
    const char *h_src = "#define DEF_VAL 1001\n";
    const char *r_src =
        "/* block\nmod fake_mod;\n*/\n"
        "pub mod util; // inline comment\n"
        "pub fn clean_line_no_slash() -> i32 { 42 }\n";
    const char *r_sub = "pub fn helper() -> i32 { 7 }\n";

    EXPECT_EQ_U64(fci_write_file_atomic(c_main,  c_src, strlen(c_src), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(c_hdr,   h_src, strlen(h_src), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(rs_main, r_src, strlen(r_src), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(rs_sub,  r_sub, strlen(r_sub), 0644U, &err), FCI_OK);

    fci_stat_t hdr_st_orig;
    EXPECT_EQ_U64(fci_stat(c_hdr, &hdr_st_orig), FCI_OK);

    fci_statcache_t *sc = fci_statcache_open(sc_path);
    EXPECT_TRUE(sc != NULL);
    fci_statcache_set_verify(sc, FCI_STATCACHE_SAMPLE);

    const char *c_entries[1] = {"src/main.c"};
    const char *c_idirs[1]   = {"inc"};
    fci_dep_scan_result_t dr1, dr2, dr3, dr4;

    /* Scan 1: cold misses populate statcache */
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_C, ws, c_entries, 1U, c_idirs, 1U, sc, false, &dr1, &err), FCI_OK);
    EXPECT_EQ_U64(dr1.files_scanned, 2U);
    fci_statcache_stats_t scs;
    fci_statcache_stats(sc, &scs);
    EXPECT_EQ_U64(scs.misses, 2U);
    EXPECT_EQ_U64(scs.hits, 0U);
    EXPECT_EQ_U64(scs.entries, 2U);

    /* Scan 2: warm SAMPLE verified hits without re-hashing BLAKE3 */
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_C, ws, c_entries, 1U, c_idirs, 1U, sc, false, &dr2, &err), FCI_OK);
    EXPECT_TRUE(fci_digest_eq(&dr1.combined_digest, &dr2.combined_digest));
    fci_statcache_stats(sc, &scs);
    EXPECT_EQ_U64(scs.hits, 2U);
    EXPECT_EQ_U64(scs.verified_hits, 2U);

    /* Mutate header in-place preserving exact size & mtime -> SAMPLE MUST detect tamper! */
    uint64_t misses_before = scs.misses;
    EXPECT_TRUE(test_overwrite_preserve_mtime(c_hdr, 19U, '9', hdr_st_orig.mtime_ns));
    fci_stat_t hdr_st_after;
    EXPECT_EQ_U64(fci_stat(c_hdr, &hdr_st_after), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_C, ws, c_entries, 1U, c_idirs, 1U, sc, false, &dr3, &err), FCI_OK);
    EXPECT_TRUE(!fci_digest_eq(&dr1.combined_digest, &dr3.combined_digest));
    fci_statcache_stats(sc, &scs);
    if (hdr_st_after.mtime_ns == hdr_st_orig.mtime_ns) {
        EXPECT_TRUE(scs.tamper_detected >= 1U);
    } else {
        /* Some filesystems (e.g. WSL's /mnt drives) cannot restore the exact mtime: the edit
         * is then an ordinary metadata miss, which must still be re-hashed. */
        EXPECT_TRUE(scs.misses > misses_before);
    }

    /* Switch to FAST mode -> immediate hits on both files */
    fci_statcache_set_verify(sc, FCI_STATCACHE_FAST);
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_C, ws, c_entries, 1U, c_idirs, 1U, sc, false, &dr4, &err), FCI_OK);
    EXPECT_TRUE(fci_digest_eq(&dr3.combined_digest, &dr4.combined_digest));
    fci_statcache_stats(sc, &scs);
    EXPECT_EQ_U64(scs.hits, 5U); /* 2 from scan2 + 1 clean file from scan3 + 2 from scan4 */

    /* Rust scanner with block comments + inline // + comment-free lines */
    const char *rs_entries[1] = {"rs/lib.rs"};
    fci_dep_scan_result_t rdr;
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, ws, rs_entries, 1U, NULL, 0U, sc, false, &rdr, &err), FCI_OK);
    EXPECT_EQ_U64(rdr.files_scanned, 2U);

    fci_dep_scan_result_free(&dr1);
    fci_dep_scan_result_free(&dr2);
    fci_dep_scan_result_free(&dr3);
    fci_dep_scan_result_free(&dr4);
    fci_dep_scan_result_free(&rdr);
    fci_statcache_close(sc);
    (void)fci_remove_tree(root, NULL);
}

/* ---- 22. Remote CAS HTTP/1.1 framing & request smuggling security regression (#2) ---- */
static bool test_raw_http_exchange(uint16_t port, const char *req, size_t req_len,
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

static void test_remote_cas_http_framing_security(void) {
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

/* ---- 22b. Remote CAS wall-clock deadlines & out-of-band file limits (#212) ---- */
static bool test_rc_make_parent_dirs(const char *file_path) {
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

static void test_remote_cas_file_limits(void) {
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

typedef struct {
    uint16_t     port;
    bool         body_mode;
    volatile int ready;
    bool         closed;
    bool         saw_http;
    uint64_t     elapsed_ms;
} test_slowloris_arg_t;

static void test_slowloris_thread(void *arg) {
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

static void test_remote_cas_http_slowloris_deadline(void) {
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

typedef struct {
    fci_sock_t listen_sock;
    bool       body_mode;
    bool       accepted;
} test_trickle_srv_t;

static bool test_trickle_listener_open(test_trickle_srv_t *s, uint16_t *port_out) {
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

static void test_trickle_srv_thread(void *arg) {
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

static void test_remote_cas_client_io_deadlines(void) {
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

/* ---- 22a. Concurrent PUT/GET: headers must match the body version ---- */
static bool test_http_ieq_n(const char *a, const char *b, size_t n) {
    for (size_t i = 0U; i < n; ++i) {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

static int test_http_status(const char *resp, size_t len) {
    if (len < 12U || memcmp(resp, "HTTP/1.1 ", 9U) != 0) {
        return -1;
    }
    return atoi(resp + 9);
}

static bool test_http_header(const char *hdr, size_t len, const char *name,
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

static bool test_http_raw_put(uint16_t port, const char *hexkey,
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

static bool test_http_raw_get(uint16_t port, const char *hexkey,
                              char *resp, size_t cap, size_t *rlen) {
    char req[256];
    int  rn = snprintf(req, sizeof(req),
                       "GET /cas/%s HTTP/1.1\r\n"
                       "Host: 127.0.0.1\r\n"
                       "Connection: close\r\n\r\n", hexkey);
    if (rn <= 0 || (size_t)rn >= sizeof(req)) return false;
    return test_raw_http_exchange(port, req, (size_t)rn, resp, cap, rlen);
}

typedef struct {
    uint16_t port;
    const char *hexkey;
    const char *data;
    size_t      len;
    const char *hash_hex;
    unsigned    iters;
    unsigned    ok;
} http_put_arg_t;

static void http_put_worker(void *arg) {
    http_put_arg_t *a = (http_put_arg_t *)arg;
    for (unsigned i = 0U; i < a->iters; ++i) {
        int st = 0;
        if (test_http_raw_put(a->port, a->hexkey, a->data, a->len, a->hash_hex, &st) &&
            st == 201) {
            a->ok++;
        }
    }
}

typedef struct {
    uint16_t port;
    const char *hexkey;
    const char *hash_a;
    const char *hash_b;
    unsigned    iters;
    unsigned    ok;
    unsigned    mismatch;
    unsigned    missed;
} http_get_arg_t;

static void http_get_worker(void *arg) {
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

static void test_remote_cas_http_concurrent_consistency(void) {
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

/* ---- 23. Environment include paths in dep_scan & C/C++ ccache regression (#1) ---- */
static void test_env_set_var(const char *name, const char *val) {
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

static void test_env_save_all(test_env_slot_t *slots, size_t n) {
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

static void test_env_restore_all(test_env_slot_t *slots, size_t n) {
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

/* ccache 4.14.4: MSVC /showIncludes is localized (VSLANG), so matching only
 * "Note: including file:" silently drops every header from the key and returns
 * a stale object after a header change. The parser must recognize the path
 * independently of the localized text and strip injected lines from stdout. */
static void test_ccache_msvc_show_includes_localized(void) {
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

/* `CMAKE_<LANG>_LINKER_LAUNCHER=fastci` with MSVC or clang-cl runs `fastci link.exe ...` /
 * `fastci lld-link.exe ...`: the launcher must run the linker, not reject it as an unknown
 * command (which failed CMake's compiler check). Other names are still rejected. */
static void test_launcher_runs_msvc_linkers(void) {
#if defined(FASTCI_FAKE_CC) && defined(FASTCI_TEST_BIN)
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH], tool[FCI_MAX_PATH];
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_linkers_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);

    static const struct { const char *name; int exit_code; } k_tools[] = {
#if defined(FCI_OS_WINDOWS)
        {"link.exe", 0}, {"LLD-LINK.EXE", 0}, {"notatool.exe", 2},
#else
        {"link", 0}, {"lld-link", 0}, {"notatool", 2},
#endif
    };
    fci_env_kv_t env[1] = {{"FASTCI_CACHE_DIR", cache}};
    for (size_t i = 0; i < sizeof(k_tools) / sizeof(k_tools[0]); ++i) {
        EXPECT_EQ_U64(fci_path_join(tool, sizeof(tool), root, k_tools[i].name), FCI_OK);
        EXPECT_EQ_U64(fci_copy_file(FASTCI_FAKE_CC, tool, &err), FCI_OK);
        const char *argv[3] = {FASTCI_TEST_BIN, tool, "--version"};
        fci_proc_spec_t spec;
        memset(&spec, 0, sizeof(spec));
        spec.argv             = argv;
        spec.argc             = 3U;
        spec.cwd              = root;
        spec.env              = env;
        spec.env_count        = 1U;
        spec.timeout_ms       = 60000U;
        spec.max_output_bytes = 64U * 1024U;
        fci_proc_result_t res;
        memset(&res, 0, sizeof(res));
        EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
        EXPECT_EQ_U64((uint64_t)res.exit_code, (uint64_t)k_tools[i].exit_code);
        if (k_tools[i].exit_code == 0) {
            EXPECT_TRUE(res.stdout_buf != NULL && strstr(res.stdout_buf, "fastci-fake-cc 1.0") != NULL);
        }
        fci_proc_result_free(&res);
    }
    (void)fci_remove_tree(root, NULL);
#endif
}

/* ccache 4.14.1/4.14.4 and the Clang/ICC file-input fixes: options that read
 * unmodeled files or smuggle driver flags must compile directly, never cache. */
static void test_ccache_unmodeled_file_flags_not_cached(void) {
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
        "-fprofile-generate"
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
static void test_ccache_input_modified_during_compile_not_cached(void) {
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
static void test_ccache_clock_skew_not_false_positive(void) {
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
static void test_locale_env_cache_key(void) {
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
static void test_clang_config_env_not_cached(void) {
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
static void test_deployment_target_env_cache_key(void) {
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
static void test_dependencies_output_not_cached(void) {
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

/* ---- 22c. cl.exe reads CL/_CL_ environment options ---- */
static void test_msvc_cl_env_not_cached(void) {
#if defined(FCI_OS_WINDOWS)
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    char fo_arg[FCI_MAX_PATH + 8U];
    (void)snprintf(root, sizeof(root), ".fastci_t_clenv_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);
    (void)snprintf(fo_arg, sizeof(fo_arg), "/Fo%s", obj);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int f(void) { return VAL; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    test_env_slot_t saved[2] = {{"CL", false, NULL}, {"_CL_", false, NULL}};
    test_env_save_all(saved, 2U);
    test_env_set_var("CL", "/DVAL=9");

    const char *argv[5] = {"cl", "/nologo", "/c", src, fo_arg};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = argv;
    pspec.argc = 5U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    bool probe_ok = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
    fci_proc_result_free(&pres);
    if (!probe_ok) {
        test_env_restore_all(saved, 2U);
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
    EXPECT_TRUE(strstr(st.reason, "CL") != NULL);

    test_env_restore_all(saved, 2U);
    (void)fci_remove_tree(root, NULL);
#endif
}

/* ---- 22d. Cargo package metadata env vars are rustc inputs ---- */
/* ---- 9h. Rust compiler cache: cross-process workers vs concurrent GC ----
 * rustc is optional in the environment; the test probes it and returns when
 * absent. Each worker compiles a tiny binary through `fastci wrap`, then runs
 * it: a stale/false hit or a partial restore changes the exit code. */
typedef struct {
    const char *rustc;
    const char *cache_dir;
    const char *src;
    const char *exe;
    int         expect;
    bool        ok;
} rust_stress_worker_t;

static void rust_stress_worker(void *arg) {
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

static bool rust_stress_batch(const char *cache_dir, rust_stress_worker_t *args,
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

static const char *rust_test_toolchain(void) {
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

static void test_rust_cache_cross_process_gc(void) {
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
static void test_rust_cache_missing_blob(void) {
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

static const char *cargo_test_toolchain(void) {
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

static bool cargo_build(const char *cargo, const char *crate_dir, const char *manifest,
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

static bool cargo_run_exe(const char *exe, int expect) {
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

/* Cargo invokes rustc with its own flag set. RUSTC_WRAPPER=fastci must cache
 * that invocation; a touch (same content) must hit, a content change must miss
 * and produce the new exit code. */
static void test_cargo_wrapper_cache_hits(void) {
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

static void test_rust_cargo_env_not_stale(void) {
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

static void test_env_include_paths_depscan_and_ccache(void) {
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
static void test_long_include_paths_depscan_and_ccache(void) {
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

/* Relative include dirs must resolve against the job cwd, like the compiler. */
static void test_dep_scan_relative_base(void) {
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

static bool test_res_has_suffix(const fci_dep_scan_result_t *r, const char *suffix) {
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

static void test_write_rel(const char *root, const char *rel, const char *body) {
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

/* MSVC / clang-cl: #include "..." that misses the including file's directory is
 * searched in the directories of the open includers (parent, grandparent, ...)
 * before /I. src/sub/a.h's "b.h" is src/b.h: it must be in the key. */
static void test_dep_scan_msvc_includer_dirs(void) {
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
static void test_dep_scan_msvc_includer_dirs_per_chain(void) {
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

static void test_dep_scan_one(const char *root, const char *entry,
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

/* Directive introducers other than '#': digraph %: and trigraph ??=. The compiler
 * reads these headers, so they must be in the key. */
static void test_dep_scan_digraph_trigraph_directives(void) {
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
static void test_dep_scan_incbin_variants(void) {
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

/* -I pointing at a Clang header map (.hmap file): the scanner cannot model it. */
static void test_ccache_header_map_not_cached(void) {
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

#if defined(_MSC_VER)
/* End to end with cl.exe: the bug report repro. b.h changes, the object must too. */
static void test_ccache_msvc_includer_dir_header_change(void) {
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

/* clang-cl's /showIncludes does not list #embed files: a changed blob (same size)
 * must still be a miss. Skipped when clang-cl is not on PATH. */
static void test_ccache_clang_cl_embed_change(void) {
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
static void test_ccache_dir_change_probe_reuse(void) {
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

#if defined(_MSC_VER)
#else
/* -frecord-gcc-switches stores -o in the object: x.o built into a.dir and b.dir
 * must not share a cache entry. Without the flag they still do. */
static void test_ccache_record_command_line_output_key(void) {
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

/* A timeout must kill descendants or stop draining inherited capture pipes. */
static void test_job_timeout_background_children(void) {
#if defined(FCI_OS_WINDOWS)
    const char *argv[3] = {"cmd", "/c", "start /b ping -n 10 127.0.0.1 & echo done"};
#else
    const char *argv[3] = {"/bin/sh", "-c", "sleep 5 & echo done"};
#endif
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 3U;
    spec.timeout_ms       = 300U;
    spec.max_output_bytes = 4096U;

    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_err_t err;
    fci_err_clear(&err);
    uint64_t t0 = fci_now_ns();
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    uint64_t elapsed_ns = fci_now_ns() - t0;
    EXPECT_TRUE(res.timed_out);
    EXPECT_TRUE(elapsed_ns < 4000000000ULL);
    fci_proc_result_free(&res);
}

#if !defined(FCI_OS_WINDOWS)
/* POSIX spawn setup failures (chdir/execve) must surface as FCI_ERR_SPAWN
 * rather than FCI_OK with exit code 126/127; sandbox timeout stays bounded. */
static void test_posix_proc_spawn_errors(void) {
    char root[FCI_MAX_PATH], missing_cwd[FCI_MAX_PATH], script[FCI_MAX_PATH];
    char missing_exe[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_posixspawn_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(missing_cwd, sizeof(missing_cwd), root, "no_such_dir"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(script, sizeof(script), root, "bad_interp.sh"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(missing_exe, sizeof(missing_exe), root, "missing_exe"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);

    /* Executable resolves (/bin/sh), but child chdir fails. */
    const char *argv_sh[3] = {"/bin/sh", "-c", "exit 0"};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv = argv_sh;
    spec.argc = 3U;
    spec.cwd  = missing_cwd;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_ERR_SPAWN);
    fci_proc_result_free(&res);

    /* Same failure with sandbox enabled exercises the sandbox handshake path. */
    memset(&spec, 0, sizeof(spec));
    spec.argv                = argv_sh;
    spec.argc                = 3U;
    spec.cwd                 = missing_cwd;
    spec.sandbox.enable      = true;
    spec.sandbox.disable_core = true;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_ERR_SPAWN);
    fci_proc_result_free(&res);

    /* Nonexistent executable. */
    const char *argv_missing[1] = {missing_exe};
    memset(&spec, 0, sizeof(spec));
    spec.argv = argv_missing;
    spec.argc = 1U;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_ERR_SPAWN);
    fci_proc_result_free(&res);

    /* File exists and is executable at resolve time, but execve fails with
     * ENOENT due to a missing shebang interpreter. Must not become exit 127. */
    const char *bad_script = "#!/nonexistent/fastci-test-interpreter\n";
    EXPECT_EQ_U64(fci_write_file_atomic(script, bad_script, strlen(bad_script), 0755U, &err), FCI_OK);
    const char *argv_script[1] = {"./bad_interp.sh"};
    memset(&spec, 0, sizeof(spec));
    spec.argv = argv_script;
    spec.argc = 1U;
    spec.cwd  = root;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_ERR_SPAWN);
    fci_proc_result_free(&res);

    /* Sandbox status handshake must honor the spawn deadline. */
    const char *argv_sleep[3] = {"/bin/sh", "-c", "exec sleep 5"};
    memset(&spec, 0, sizeof(spec));
    spec.argv                 = argv_sleep;
    spec.argc                 = 3U;
    spec.timeout_ms           = 250U;
    spec.sandbox.enable       = true;
    spec.sandbox.disable_core = true;
    memset(&res, 0, sizeof(res));
    uint64_t t0 = fci_now_ns();
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_TRUE(res.timed_out);
    EXPECT_TRUE(fci_now_ns() - t0 < 3000000000ULL);
    fci_proc_result_free(&res);

    (void)fci_remove_tree(root, NULL);
}

/* With SIGCHLD ignored (or SA_NOCLDWAIT) the child is auto-reaped and its
 * status cannot be collected; fci_proc_run must never silently report 0. */
static void test_posix_proc_sigchld_ignored(void) {
    for (int mode = 0; mode < 2; ++mode) {
#if !defined(SA_NOCLDWAIT)
        if (mode == 1) break;
#endif
        pid_t child = fork();
        EXPECT_TRUE(child >= 0);
        if (child == 0) {
            struct sigaction sa;
            memset(&sa, 0, sizeof(sa));
            if (sigemptyset(&sa.sa_mask) != 0) _exit(2);
            if (mode == 0) {
                sa.sa_handler = SIG_IGN;
            } else {
                sa.sa_handler = SIG_DFL;
#if defined(SA_NOCLDWAIT)
                sa.sa_flags = SA_NOCLDWAIT;
#endif
            }
            if (sigaction(SIGCHLD, &sa, NULL) != 0) _exit(3);

            const char *argv[3] = {"/bin/sh", "-c", "exit 7"};
            fci_proc_spec_t spec;
            memset(&spec, 0, sizeof(spec));
            spec.argv       = argv;
            spec.argc       = 3U;
            spec.timeout_ms = 5000U;
            fci_proc_result_t res;
            memset(&res, 0, sizeof(res));
            fci_err_t err;
            fci_err_clear(&err);
            fci_status_t st = fci_proc_run(&spec, &res, &err);
            bool ok = (st == FCI_ERR_SPAWN);
            if (!ok && st == FCI_OK && res.exit_code == 7) {
                ok = true; /* acceptable if waitability was safely preserved */
            }
            if (st == FCI_OK && res.exit_code == 0) {
                ok = false;
            }
            fci_proc_result_free(&res);
            _exit(ok ? 0 : 1);
        }
        int wst = 0;
        pid_t w = -1;
        do {
            w = waitpid(child, &wst, 0);
        } while (w < 0 && errno == EINTR);
        EXPECT_TRUE(w == child);
        EXPECT_TRUE(WIFEXITED(wst) && WEXITSTATUS(wst) == 0);
    }
}

static bool posix_read_pid_pgrp(const char *path, long *pid_out, long *pgrp_out) {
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

/* inherit_stdio children must stay in the caller's process group; capture
 * children stay in their own group so timeouts can kill descendants. */
static void test_posix_proc_inherit_stdio_pgrp(void) {
    if (g_test_self[0] == '\0') return;
    char root[FCI_MAX_PATH], out_inh[FCI_MAX_PATH], out_cap[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_posixpgrp_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_inh, sizeof(out_inh), root, "pgrp_inherit.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_cap, sizeof(out_cap), root, "pgrp_capture.txt"), FCI_OK);

    const char *argv_inh[3] = {g_test_self, "--proc-pgrp-file", out_inh};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv          = argv_inh;
    spec.argc          = 3U;
    spec.inherit_stdio = true;
    spec.timeout_ms    = 10000U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, NULL), FCI_OK);
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    fci_proc_result_free(&res);

    long pid_inh = 0, pgrp_inh = 0;
    EXPECT_TRUE(posix_read_pid_pgrp(out_inh, &pid_inh, &pgrp_inh));
    EXPECT_EQ_U64((uint64_t)pgrp_inh, (uint64_t)getpgrp());
    EXPECT_TRUE(pid_inh != (long)getpid());

    const char *argv_cap[3] = {g_test_self, "--proc-pgrp-file", out_cap};
    memset(&spec, 0, sizeof(spec));
    spec.argv          = argv_cap;
    spec.argc          = 3U;
    spec.inherit_stdio = false;
    spec.timeout_ms    = 10000U;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, NULL), FCI_OK);
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    fci_proc_result_free(&res);

    long pid_cap = 0, pgrp_cap = 0;
    EXPECT_TRUE(posix_read_pid_pgrp(out_cap, &pid_cap, &pgrp_cap));
    EXPECT_EQ_U64((uint64_t)pid_cap, (uint64_t)pgrp_cap);
    EXPECT_TRUE(pid_cap != (long)getpid());

    /* inherit_stdio timeout kills the child directly without group signals. */
    const char *argv_to[3] = {"/bin/sh", "-c", "exec sleep 5"};
    memset(&spec, 0, sizeof(spec));
    spec.argv          = argv_to;
    spec.argc          = 3U;
    spec.inherit_stdio = true;
    spec.timeout_ms    = 250U;
    memset(&res, 0, sizeof(res));
    uint64_t t0 = fci_now_ns();
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, NULL), FCI_OK);
    EXPECT_TRUE(res.timed_out);
    EXPECT_TRUE(fci_now_ns() - t0 < 3000000000ULL);
    fci_proc_result_free(&res);

    (void)fci_remove_tree(root, NULL);
}
#endif

/* Clang -MJ produces a side file that must be restored on a cache hit. */
static void test_ccache_mj_side_output(void) {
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

#if defined(FCI_OS_WINDOWS)
/* A bare command must be resolved against the manifest env.PATH, not the parent PATH. */
static void test_windows_child_path_resolution(void) {
    char root[FCI_MAX_PATH];
    char bin[FCI_MAX_PATH];
    char probe[FCI_MAX_PATH];
    char system_dir[FCI_MAX_PATH];
    char system_cmd[FCI_MAX_PATH];

    (void)snprintf(root, sizeof(root), ".fastci_t_winpath_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(bin, sizeof(bin), root, "bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(probe, sizeof(probe), bin, "fastci_path_probe.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(bin, NULL), FCI_OK);

    UINT sd = GetSystemDirectoryA(system_dir, (UINT)sizeof(system_dir));
    EXPECT_TRUE(sd > 0U && (size_t)sd < sizeof(system_dir));
    EXPECT_EQ_U64(fci_path_join(system_cmd, sizeof(system_cmd), system_dir, "cmd.exe"), FCI_OK);
    EXPECT_TRUE(CopyFileA(system_cmd, probe, FALSE) != 0);

    fci_env_kv_t env[1];
    env[0].key = "PATH";
    env[0].val = bin;

    const char *argv[4] = {"fastci_path_probe", "/c", "exit", "0"};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 4U;
    spec.env              = env;
    spec.env_count        = 1U;
    spec.max_output_bytes = 4096U;

    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64(res.exit_code, 0);
    fci_proc_result_free(&res);

    /* Also verify quoted PATH entries with spaces and dotted executable basenames. */
    char qbin[FCI_MAX_PATH], qprobe[FCI_MAX_PATH], qpath[FCI_MAX_PATH + 8U];
    EXPECT_EQ_U64(fci_path_join(qbin, sizeof(qbin), root, "bin dir"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(qprobe, sizeof(qprobe), qbin, "fastci.probe.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(qbin, NULL), FCI_OK);
    EXPECT_TRUE(CopyFileA(system_cmd, qprobe, FALSE) != 0);
    (void)snprintf(qpath, sizeof(qpath), "\"%s\"", qbin);

    fci_env_kv_t qenv[2];
    qenv[0].key = "PATH";
    qenv[0].val = bin;
    qenv[1].key = "PATH";
    qenv[1].val = qpath; /* last override must win */

    const char *qargv[4] = {"fastci.probe", "/c", "exit", "0"};
    memset(&spec, 0, sizeof(spec));
    spec.argv             = qargv;
    spec.argc             = 4U;
    spec.env              = qenv;
    spec.env_count        = 2U;
    spec.max_output_bytes = 4096U;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64(res.exit_code, 0);
    fci_proc_result_free(&res);

    (void)fci_remove_tree(root, NULL);
}

typedef struct {
    const char  *path;
    fci_status_t status;
    volatile int started;
} remove_tree_locked_arg_t;

static void remove_tree_locked_thread(void *arg) {
    remove_tree_locked_arg_t *a = (remove_tree_locked_arg_t *)arg;
    fci_err_t err;
    fci_err_clear(&err);
    a->started = 1;
    a->status  = fci_remove_tree(a->path, &err);
}

/* A file held without FILE_SHARE_DELETE makes DeleteFile fail with a sharing
 * violation. Cache clears can race with an antivirus scan or a just-closed
 * mapping, so removal retries briefly instead of leaving the tree behind. */
static void test_windows_remove_tree_retries_transient_locks(void) {
    char root[FCI_MAX_PATH], dir[FCI_MAX_PATH], file[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rmlock_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(dir, sizeof(dir), root, "sub"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(file, sizeof(file), dir, "held.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(dir, NULL), FCI_OK);
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(file, "LOCK", 4U, 0644U, &err), FCI_OK);

    HANDLE h = CreateFileA(file, GENERIC_READ, 0, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    EXPECT_TRUE(h != INVALID_HANDLE_VALUE);

    remove_tree_locked_arg_t arg;
    arg.path    = root;
    arg.status  = FCI_ERR_IO;
    arg.started = 0;
    fci_thread_t *t = fci_thread_create(remove_tree_locked_thread, &arg);
    EXPECT_TRUE(t != NULL);
    for (unsigned w = 0U; w < 2000U && !arg.started; ++w) {
        test_sleep_ms(1U);
    }
    EXPECT_TRUE(arg.started != 0);
    test_sleep_ms(60U);
    EXPECT_TRUE(h != INVALID_HANDLE_VALUE && CloseHandle(h) != 0);
    fci_thread_join(t);

    EXPECT_EQ_U64(arg.status, FCI_OK);
    EXPECT_TRUE(GetFileAttributesA(root) == INVALID_FILE_ATTRIBUTES);
}
/* Non-ACP paths must survive argv/env and file APIs once the UTF-8 manifest
 * sets the Windows active code page. Includes a child CLI and an MSVC compile
 * through the wrapper; MinGW GCC's assembler still rejects Unicode output
 * paths, so the compile part is MSVC-only. */
static void test_windows_utf8_paths(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], uni[FCI_MAX_PATH], file[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_utf8_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    const char *uni_name = "\xE6\xB8\xAC\xE8\xA9\xA6" "-" "\xF0\x9F\x98\x80";
    EXPECT_EQ_U64(fci_path_join(uni, sizeof(uni), root, uni_name), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(uni, NULL), FCI_OK);
    EXPECT_TRUE(fci_is_dir(uni));
    /* The same bytes interpreted as UTF-8 must be the real directory name;
     * a mojibake ANSI directory would fail this wide-path check. */
    wchar_t wuni[FCI_MAX_PATH];
    int     wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, uni, -1,
                                       wuni, (int)(sizeof(wuni) / sizeof(wuni[0])));
    EXPECT_TRUE(wlen > 0);
    EXPECT_TRUE(wlen > 0 && GetFileAttributesW(wuni) != INVALID_FILE_ATTRIBUTES);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_path_join(file, sizeof(file), uni, "data.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(file, "unicode", 7U, 0644U, &err), FCI_OK);
    uint8_t *data = NULL;
    size_t   len  = 0U;
    EXPECT_EQ_U64(fci_read_file(file, 32U, &data, &len, &err), FCI_OK);
    EXPECT_EQ_U64(len, 7U);
    EXPECT_TRUE(data != NULL && memcmp(data, "unicode", 7U) == 0);
    free(data);

    char cache[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), uni, "cache"), FCI_OK);
    fci_cas_t cas;
    EXPECT_EQ_U64((uint64_t)fci_cas_open(&cas, cache, 1U, &err), (uint64_t)FCI_OK);
    fci_cas_stats_t cst;
    EXPECT_EQ_U64((uint64_t)fci_cas_stats(&cas, &cst, &err), (uint64_t)FCI_OK);

    char child_cache[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(child_cache, sizeof(child_cache), uni, "childcache"), FCI_OK);
    fci_env_kv_t env[1];
    env[0].key = "FASTCI_CACHE_DIR";
    env[0].val = child_cache;
    const char *argv[3] = {FASTCI_TEST_BIN, "cache", "stats"};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 3U;
    spec.env              = env;
    spec.env_count        = 1U;
    spec.timeout_ms       = 120000U;
    spec.max_output_bytes = 256U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64(res.exit_code, 0);
    fci_proc_result_free(&res);
    EXPECT_TRUE(fci_is_dir(child_cache));
    wchar_t wchild[FCI_MAX_PATH];
    int     wclen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, child_cache, -1,
                                        wchild, (int)(sizeof(wchild) / sizeof(wchild[0])));
    EXPECT_TRUE(wclen > 0);
    EXPECT_TRUE(wclen > 0 && GetFileAttributesW(wchild) != INVALID_FILE_ATTRIBUTES);

#if defined(_MSC_VER)
    char src_dir[FCI_MAX_PATH], src[FCI_MAX_PATH], out_dir[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(src_dir, sizeof(src_dir), uni, "src"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_dir, sizeof(out_dir), uni, "out"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(src_dir, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(out_dir, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), src_dir, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), out_dir, "unit.obj"), FCI_OK);
    const char *text = "int fci_utf8_path(void) { return 4; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    const char *cargv[6] = {FASTCI_TEST_CC, "/nologo", "/O2", "/c", src, fo};
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, cargv, 6U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(st.cacheable && !st.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, cargv, 6U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));
#endif

    (void)fci_remove_tree(root, NULL);
}

/* A non-ACP Unicode cache path reaches the ANSI layer as '?'. Reject it
 * before a literal "??" directory is created. */
static void test_windows_non_ansi_cache_path_rejected(void) {
    char root[FCI_MAX_PATH], bad[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_badpath_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(bad, sizeof(bad), root, "bad?dir"), FCI_OK);
    fci_cas_t cas;
    fci_err_t err;
    fci_err_clear(&err);
    fci_status_t rc = fci_cas_open(&cas, bad, 1U, &err);
    EXPECT_EQ_U64((uint64_t)rc, (uint64_t)FCI_ERR_INVAL);
    EXPECT_TRUE(!fci_is_dir(bad));
    EXPECT_TRUE(strstr(err.msg, "non-ACP") != NULL);
    (void)fci_remove_tree(root, NULL);
}

/* A short relative path can still exceed MAX_PATH once the (legal, <260)
 * current directory is prepended. The long-path helper must resolve relative
 * paths before deciding whether the \\?\ prefix is needed. */
static void test_windows_relative_path_with_long_cwd(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], dir[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    (void)snprintf(root, sizeof(root), ".fastci_t_longcwd_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(dir, sizeof(dir), cwd, root), FCI_OK);
    if (strlen(dir) < 240U) {
        size_t need = 244U - strlen(dir) - 1U;
        if (need < 200U) {
            char pad[201];
            memset(pad, 'w', need);
            pad[need] = '\0';
            size_t off = strlen(dir);
            (void)snprintf(dir + off, sizeof(dir) - off, "/%s", pad);
        }
    }
    EXPECT_TRUE(strlen(dir) >= 240U && strlen(dir) < 251U);
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(dir, &err), FCI_OK);

    /* Do not use EXPECT before restoring the cwd: a failed assertion aborts
     * the test and would leave every later relative-path test in this long
     * directory. */
    const char *rel = "relative_probe_unit.bin";
    bool chdir_ok = SetCurrentDirectoryA(dir) != 0;
    bool write_ok = false;
    bool exists_ok = false;
    bool read_ok = false;
    uint8_t *data = NULL;
    size_t   len  = 0U;
    if (chdir_ok) {
        write_ok  = fci_write_file_atomic(rel, "longcwd", 7U, 0644U, &err) == FCI_OK;
        exists_ok = fci_file_exists(rel);
        read_ok   = fci_read_file(rel, 32U, &data, &len, &err) == FCI_OK &&
                    data != NULL && len == 7U && memcmp(data, "longcwd", 7U) == 0;
    }
    free(data);
    bool restore_ok = SetCurrentDirectoryA(cwd) != 0;
    EXPECT_TRUE(strlen(dir) + 1U + strlen(rel) > 260U);
    EXPECT_TRUE(restore_ok);
    EXPECT_TRUE(chdir_ok);
    EXPECT_TRUE(write_ok);
    EXPECT_TRUE(exists_ok);
    EXPECT_TRUE(read_ok);

    (void)fci_remove_tree(dir, NULL);
}
#endif
static void test_line_continued_include_depscan_and_ccache(void) {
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

/* ---- 26. Path normalization with > 256 components (#6) ---- */
static void test_deep_path_normalization_over_256_components(void) {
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
static void test_arch_identity_and_native_cpu_guard(void) {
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

/* ---- 28. DAG action keys track inherited process environment (#8) ---- */
static void test_dag_inherited_env_cache_invalidation(void) {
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

/* ---- 28b. Workspace walks skip Rust target/ and other build/cache dirs ---- */
static void test_walk_skips_build_cache_dirs(void) {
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

/* ---- 29. Input directory/glob hashing follows symlinks & Windows junctions (#9) ---- */
static void test_symlink_and_junction_input_hashing(void) {
    char root[FCI_MAX_PATH], src_dir[FCI_MAX_PATH], real_dir[FCI_MAX_PATH], real_item[FCI_MAX_PATH];
    char cyc_dir[FCI_MAX_PATH], cyc_file[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_links_%llu", (unsigned long long)fci_now_ns());

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_path_join(src_dir,   sizeof(src_dir),   root, "src"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(real_dir,  sizeof(real_dir),  root, "real_dir"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(real_item, sizeof(real_item), real_dir, "item.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cyc_dir,   sizeof(cyc_dir),   root, "cyc"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cyc_file,  sizeof(cyc_file),  cyc_dir, "seed.txt"), FCI_OK);

    EXPECT_EQ_U64(fci_mkdir_p(src_dir, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(real_item, "dir-v1\n", 7U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(cyc_file,  "seed\n",   5U, 0644U, &err), FCI_OK);

#if !defined(FCI_OS_WINDOWS)
    char real_file[FCI_MAX_PATH], link_file[FCI_MAX_PATH], link_dir[FCI_MAX_PATH], cyc_link[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(real_file, sizeof(real_file), root, "real_file.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(link_file, sizeof(link_file), src_dir, "alias.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(link_dir,  sizeof(link_dir),  src_dir, "linked_dir"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cyc_link,  sizeof(cyc_link),  cyc_dir, "loop"), FCI_OK);

    EXPECT_EQ_U64(fci_write_file_atomic(real_file, "file-v1\n", 8U, 0644U, &err), FCI_OK);
    EXPECT_TRUE(symlink("../real_file.txt", link_file) == 0);
    EXPECT_TRUE(symlink("../real_dir",      link_dir)  == 0);
    EXPECT_TRUE(symlink("..",               cyc_link)  == 0);

    static const char k_dir_json[] =
        "{"
        "  \"name\": \"symlink-dir-test\","
        "  \"cache_dir\": \".cache_dir\","
        "  \"jobs\": [{"
        "    \"id\": \"bundle\","
        "    \"shell\": \"cat src/alias.txt src/linked_dir/item.txt > out_dir.txt\","
        "    \"inputs\": [\"src\"],"
        "    \"outputs\": [\"out_dir.txt\"]"
        "  }]"
        "}";
    static const char k_glob_json[] =
        "{"
        "  \"name\": \"symlink-glob-test\","
        "  \"cache_dir\": \".cache_glob\","
        "  \"jobs\": [{"
        "    \"id\": \"bundle\","
        "    \"shell\": \"cat src/alias.txt src/linked_dir/item.txt > out_glob.txt\","
        "    \"inputs\": [\"src/**/*.txt\"],"
        "    \"outputs\": [\"out_glob.txt\"]"
        "  }]"
        "}";
    static const char k_cyc_json[] =
        "{"
        "  \"name\": \"symlink-cyc-test\","
        "  \"cache_dir\": \".cache_cyc\","
        "  \"jobs\": [{"
        "    \"id\": \"cycjob\","
        "    \"shell\": \"cp cyc/seed.txt out_cyc.txt\","
        "    \"inputs\": [\"cyc\"],"
        "    \"outputs\": [\"out_cyc.txt\"]"
        "  }]"
        "}";
#else
    char cwd[FCI_MAX_PATH], abs_real_dir[FCI_MAX_PATH], abs_link_dir[FCI_MAX_PATH];
    char abs_cyc_dir[FCI_MAX_PATH], abs_cyc_link[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), &err), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(abs_real_dir, sizeof(abs_real_dir), cwd, real_dir), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(abs_link_dir, sizeof(abs_link_dir), cwd, src_dir), FCI_OK);
    char abs_link_sub[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(abs_link_sub, sizeof(abs_link_sub), abs_link_dir, "linked_dir"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(abs_cyc_dir,  sizeof(abs_cyc_dir),  cwd, cyc_dir), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(abs_cyc_link, sizeof(abs_cyc_link), abs_cyc_dir, "loop"), FCI_OK);

    /* Create NTFS directory junctions (no admin elevation required on Windows) */
    {
        for (char *p = abs_link_sub; *p != '\0'; ++p) if (*p == '/') *p = '\\';
        for (char *p = abs_real_dir; *p != '\0'; ++p) if (*p == '/') *p = '\\';
        for (char *p = abs_cyc_link; *p != '\0'; ++p) if (*p == '/') *p = '\\';
        for (char *p = abs_cyc_dir;  *p != '\0'; ++p) if (*p == '/') *p = '\\';
        const char *a1[6] = {"cmd", "/c", "mklink", "/J", abs_link_sub, abs_real_dir};
        const char *a2[6] = {"cmd", "/c", "mklink", "/J", abs_cyc_link, abs_cyc_dir};
        fci_proc_spec_t ps; fci_proc_result_t pr;
        memset(&ps, 0, sizeof(ps)); ps.argv = a1; ps.argc = 6U;
        EXPECT_EQ_U64(fci_proc_run(&ps, &pr, &err), FCI_OK);
        EXPECT_EQ_U64((uint64_t)pr.exit_code, 0U);
        fci_proc_result_free(&pr);
        memset(&ps, 0, sizeof(ps)); ps.argv = a2; ps.argc = 6U;
        EXPECT_EQ_U64(fci_proc_run(&ps, &pr, &err), FCI_OK);
        EXPECT_EQ_U64((uint64_t)pr.exit_code, 0U);
        fci_proc_result_free(&pr);
    }

    static const char k_dir_json[] =
        "{"
        "  \"name\": \"junction-dir-test\","
        "  \"cache_dir\": \".cache_dir\","
        "  \"jobs\": [{"
        "    \"id\": \"bundle\","
        "    \"shell\": \"copy /y src\\\\linked_dir\\\\item.txt out_dir.txt >nul\","
        "    \"inputs\": [\"src\"],"
        "    \"outputs\": [\"out_dir.txt\"]"
        "  }]"
        "}";
    static const char k_glob_json[] =
        "{"
        "  \"name\": \"junction-glob-test\","
        "  \"cache_dir\": \".cache_glob\","
        "  \"jobs\": [{"
        "    \"id\": \"bundle\","
        "    \"shell\": \"copy /y src\\\\linked_dir\\\\item.txt out_glob.txt >nul\","
        "    \"inputs\": [\"src/**/*.txt\"],"
        "    \"outputs\": [\"out_glob.txt\"]"
        "  }]"
        "}";
    static const char k_cyc_json[] =
        "{"
        "  \"name\": \"junction-cyc-test\","
        "  \"cache_dir\": \".cache_cyc\","
        "  \"jobs\": [{"
        "    \"id\": \"cycjob\","
        "    \"shell\": \"copy /y cyc\\\\seed.txt out_cyc.txt >nul\","
        "    \"inputs\": [\"cyc\"],"
        "    \"outputs\": [\"out_cyc.txt\"]"
        "  }]"
        "}";
#endif

    /* Verify fci_walk_files_ex follows links and detects cycles */
    fci_str_list_t wlist;
    memset(&wlist, 0, sizeof(wlist));
    EXPECT_EQ_U64(fci_walk_files_ex(src_dir, true, true, &wlist, &err), FCI_OK);
    EXPECT_TRUE(wlist.count >= 1U);
    fci_str_list_free(&wlist);

    fci_str_list_t cyc_list;
    memset(&cyc_list, 0, sizeof(cyc_list));
    EXPECT_EQ_U64(fci_walk_files_ex(cyc_dir, true, true, &cyc_list, &err), FCI_ERR_LIMIT);
    fci_str_list_free(&cyc_list);

    fci_sched_opts_t sopts;
    memset(&sopts, 0, sizeof(sopts));
    sopts.max_workers = 1U;
    sopts.use_cache   = true;
    sopts.fail_fast   = true;

    /* Test directory input AND glob input cache invalidation through symlinks/junctions */
    const char *manifests[2] = {k_dir_json, k_glob_json};
    for (size_t m = 0; m < 2U; ++m) {
        EXPECT_EQ_U64(fci_write_file_atomic(real_item, "dir-v1\n", 7U, 0644U, &err), FCI_OK);
#if !defined(FCI_OS_WINDOWS)
        EXPECT_EQ_U64(fci_write_file_atomic(real_file, "file-v1\n", 8U, 0644U, &err), FCI_OK);
#endif
        fci_pipeline_t p;
        EXPECT_EQ_U64(fci_manifest_parse_mem(manifests[m], strlen(manifests[m]), root, &p, &err), FCI_OK);

        fci_run_summary_t s1, s2, s3;
        EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s1, &err), FCI_OK);
        EXPECT_TRUE(s1.success && s1.jobs_passed == 1U && s1.jobs_cached == 0U);
        fci_run_summary_free(&s1);

        /* Warm hit */
        EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s2, &err), FCI_OK);
        EXPECT_TRUE(s2.success && s2.jobs_cached == 1U && s2.jobs_passed == 0U);
        fci_run_summary_free(&s2);

        /* Mutate target behind directory symlink / Windows junction -> MUST MISS! */
        EXPECT_EQ_U64(fci_write_file_atomic(real_item, "dir-v2-modified\n", 16U, 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s3, &err), FCI_OK);
        EXPECT_TRUE(s3.success && s3.jobs_passed == 1U && s3.jobs_cached == 0U);
        fci_run_summary_free(&s3);

#if !defined(FCI_OS_WINDOWS)
        /* Mutate target behind file symlink -> MUST MISS! */
        fci_run_summary_t s4;
        EXPECT_EQ_U64(fci_write_file_atomic(real_file, "file-v2-modified\n", 17U, 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s4, &err), FCI_OK);
        EXPECT_TRUE(s4.success && s4.jobs_passed == 1U && s4.jobs_cached == 0U);
        fci_run_summary_free(&s4);
#endif
        fci_pipeline_destroy(&p);
    }

    /* Cyclic symlink/junction tree: must NOT hang or serve stale cache (executes uncached) */
    {
        fci_pipeline_t p_cyc;
        EXPECT_EQ_U64(fci_manifest_parse_mem(k_cyc_json, sizeof(k_cyc_json) - 1U, root, &p_cyc, &err), FCI_OK);
        fci_run_summary_t c1, c2;
        EXPECT_EQ_U64(fci_sched_run(&p_cyc, &sopts, &c1, &err), FCI_OK);
        EXPECT_TRUE(c1.success && c1.jobs_passed == 1U && c1.jobs_cached == 0U);
        fci_run_summary_free(&c1);
        EXPECT_EQ_U64(fci_sched_run(&p_cyc, &sopts, &c2, &err), FCI_OK);
        EXPECT_TRUE(c2.success && c2.jobs_passed == 1U && c2.jobs_cached == 0U);
        fci_run_summary_free(&c2);
        fci_pipeline_destroy(&p_cyc);
    }

    (void)fci_remove_tree(root, NULL);
}

/* ---- 30. Forced includes (-include/-imacros//FI), #import, #include_next, macro #include (#10) ---- */
static void test_forced_includes_import_include_next_and_macro_include(void) {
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

/* ---- 25. Regression suite for #120 post-hardening bug hunt ---- */

typedef struct {
    fci_statcache_t *sc;
    char           (*paths)[FCI_MAX_PATH];
    uint8_t        (*data)[64];
    size_t           file_count;
    volatile int     errors;
} sc_mt_buf_ctx_t;

static void sc_mt_buf_worker(void *arg) {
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

/* #120 bugs #1 & #10: statcache hash_buffer locking + flush dirty preservation */
static void test_statcache_hash_buffer_mt_and_flush_dirty(void) {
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

#if defined(FCI_OS_WINDOWS)
/* #120 bug #2: Windows extended path normalization, fci_mkdir_p, and fci_cas_open */
static void test_windows_path_long_normalize_and_cas_open(void) {
    char buf[FCI_MAX_PATH + 16U];
    const char *r = NULL;

    r = fci_path_long("C:\\a\\b\\..\\c\\.\\d//e", buf, sizeof(buf));
    EXPECT_STREQ(r, "\\\\?\\C:\\a\\c\\d\\e");

    r = fci_path_long("\\\\?\\C:\\a\\b\\..\\c", buf, sizeof(buf));
    EXPECT_STREQ(r, "\\\\?\\C:\\a\\c");

    r = fci_path_long("\\\\server\\share\\a\\..\\b", buf, sizeof(buf));
    EXPECT_STREQ(r, "\\\\?\\UNC\\server\\share\\b");

    r = fci_path_long("\\\\server\\share\\..\\..\\x", buf, sizeof(buf));
    EXPECT_STREQ(r, "\\\\?\\UNC\\server\\share\\x");

    r = fci_path_long("C:\\..\\..\\foo", buf, sizeof(buf));
    EXPECT_STREQ(r, "\\\\?\\C:\\foo");

    /* fci_cas_open must accept leading \\?\ prefix while still rejecting '?' elsewhere */
    char root[FCI_MAX_PATH], long_root[FCI_MAX_PATH + 16U], nested[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_winlong120_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    const char *lp = fci_path_long(root, long_root, sizeof(long_root));
    EXPECT_TRUE(strncmp(lp, "\\\\?\\", 4U) == 0);

    fci_cas_t cas;
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_cas_open(&cas, lp, 1U, &err), FCI_OK);

    EXPECT_EQ_U64(fci_cas_open(&cas, "C:\\bad?dir", 1U, &err), FCI_ERR_INVAL);
    EXPECT_EQ_U64(fci_cas_open(&cas, "\\\\?\\C:\\bad?dir", 1U, &err), FCI_ERR_INVAL);

    /* fci_mkdir_p with unnormalized ".." segments must normalize and succeed */
    EXPECT_EQ_U64(fci_path_join(nested, sizeof(nested), root, "sub1\\..\\sub2/leaf"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(nested, &err), FCI_OK);
    char expect_leaf[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(expect_leaf, sizeof(expect_leaf), root, "sub2\\leaf"), FCI_OK);
    EXPECT_TRUE(fci_is_dir(expect_leaf));

    (void)fci_remove_tree(root, NULL);
}
#endif

/* #120 bug #9: CAS GC preserves fresh staging files and accounts reclaimed_bytes accurately */
static void test_cas_gc_staging_and_reclaimed_bytes(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], ws[FCI_MAX_PATH], outf[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_gc120_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(outf, sizeof(outf), ws, "a.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(ws, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 1U, &err), FCI_OK);

    uint8_t data[4096];
    for (size_t k = 0U; k < sizeof(data); ++k) {
        data[k] = (uint8_t)(k & 0xFFU);
    }
    EXPECT_EQ_U64(fci_write_file_atomic(outf, data, sizeof(data), 0644U, &err), FCI_OK);

    const char *outs[1] = {"a.bin"};
    fci_digest_t k1, k2;
    fci_blake3("gc120_k1", 8U, &k1);
    fci_blake3("gc120_k2", 8U, &k2);
    EXPECT_EQ_U64(fci_cas_put(&cas, &k1, "j1", ws, outs, 1U, 0, 1ULL, "", 0U, "", 0U, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &k2, "j2", ws, outs, 1U, 0, 1ULL, "", 0U, "", 0U, NULL, &err), FCI_OK);

    /* Fresh staging files (.tmp., .cp., .part) must NOT be evicted or counted as CAS entries */
    char st_tmp[FCI_MAX_PATH], st_cp[FCI_MAX_PATH], st_part[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(st_tmp, sizeof(st_tmp), cdir, "blobs/00/active.tmp.123"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(st_cp, sizeof(st_cp), cdir, "blobs/00/active.cp.123"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(st_part, sizeof(st_part), cdir, "meta/00/active.part"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(st_tmp, "stage1", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(st_cp, "stage2", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(st_part, "stage3", 6U, 0644U, &err), FCI_OK);

    fci_cas_stats_t before, gc1, gc2;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &before, &err), FCI_OK);
    EXPECT_EQ_U64(before.entry_count, 2U);

    EXPECT_EQ_U64(fci_cas_gc(&cas, 1U, &gc1, &err), FCI_OK);
    EXPECT_EQ_U64(gc1.evicted_entries, 2U);
    EXPECT_EQ_U64(gc1.reclaimed_bytes, before.total_meta_bytes + before.total_archive_bytes);
    EXPECT_TRUE(fci_file_exists(st_tmp));
    EXPECT_TRUE(fci_file_exists(st_cp));
    EXPECT_TRUE(fci_file_exists(st_part));

    /* Second GC pass over empty CAS must report 0 evicted and 0 reclaimed */
    EXPECT_EQ_U64(fci_cas_gc(&cas, 1U, &gc2, &err), FCI_OK);
    EXPECT_EQ_U64(gc2.evicted_entries, 0U);
    EXPECT_EQ_U64(gc2.reclaimed_bytes, 0U);

    (void)fci_remove_tree(root, NULL);
}

/* ---- Issue #223: CAS quarantine + self-healing ---- */
static void test_cas_active_paths(const char *cdir, const fci_digest_t *key,
                                  char *obj_path, size_t obj_cap,
                                  char *meta_path, size_t meta_cap) {
    char hex[65];
    fci_digest_to_hex(key, hex);
    (void)snprintf(obj_path, obj_cap, "%s/objects/%.2s/%s.slz", cdir, hex, hex);
    (void)snprintf(meta_path, meta_cap, "%s/meta/%.2s/%s.json", cdir, hex, hex);
}

static size_t test_quarantine_file_count(const char *cdir) {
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

static bool test_quarantine_file_contains(const char *cdir, const char *suffix,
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

static size_t test_cas_make_meta_json(char *buf, size_t cap, int schema,
                                      bool has_archive, const char *blake_hex) {
    int n = snprintf(buf, cap,
                     "{\"schema\":%d,\"exit_code\":0,\"duration_ns\":1,"
                     "\"has_archive\":%s,\"archive_bytes\":1,\"logical_bytes\":1,"
                     "\"archive_blake3\":\"%s\",\"stdout_b64\":\"\",\"stderr_b64\":\"\"}",
                     schema, has_archive ? "true" : "false", blake_hex);
    return (n > 0 && (size_t)n < cap) ? (size_t)n : 0U;
}

static void test_cas_quarantine_corrupt_archive_and_self_heal(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], ws[FCI_MAX_PATH], out[FCI_MAX_PATH];
    char out_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_qarch_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out, sizeof(out), ws, "out/a.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_dir, sizeof(out_dir), ws, "out"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 2U, &err), FCI_OK);

    const char *body_v1 = "quarantine-archive-v1-payload";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body_v1, strlen(body_v1), 0644U, &err), FCI_OK);
    const char *key_text = "quarantine-archive-key";
    fci_digest_t key;
    fci_blake3(key_text, strlen(key_text), &key);
    const char *outs[1] = {"out/a.txt"};
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job", ws, outs, 1U, 0, 100ULL,
                              "stdout-v1", 9U, "", 0U, NULL, &err), FCI_OK);

    char obj_path[FCI_MAX_PATH + 128U];
    char meta_path[FCI_MAX_PATH + 128U];
    test_cas_active_paths(cdir, &key, obj_path, sizeof(obj_path),
                          meta_path, sizeof(meta_path));
    EXPECT_TRUE(fci_is_regular_file(obj_path));
    EXPECT_TRUE(fci_is_regular_file(meta_path));

    fci_cas_stats_t before;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &before, &err), FCI_OK);
    EXPECT_EQ_U64(before.entry_count, 1U);
    EXPECT_EQ_U64(before.quarantined_entries, 0U);
    EXPECT_EQ_U64(before.quarantined_bytes, 0U);

    /* Corrupt the .slz archive (BLAKE3 mismatch) and remove workspace outputs. */
    EXPECT_EQ_U64(fci_write_file_atomic(obj_path, "CORRUPT", 7U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_tree(out_dir, &err), FCI_OK);
    fci_cas_restore_t rest;
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(!rest.hit);
    fci_cas_restore_free(&rest);
    EXPECT_TRUE(!fci_file_exists(out));
    EXPECT_TRUE(!fci_file_exists(obj_path));
    EXPECT_TRUE(!fci_file_exists(meta_path));

    fci_cas_stats_t after;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &after, &err), FCI_OK);
    EXPECT_EQ_U64(after.entry_count, 0U);
    EXPECT_EQ_U64(after.quarantined_entries, before.quarantined_entries + 1U);
    EXPECT_TRUE(after.quarantined_bytes > before.quarantined_bytes);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "archive.slz", "CORRUPT"));
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "meta.json", "\"schema\""));
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "archive_blake3_mismatch"));
    size_t qfiles = test_quarantine_file_count(cdir);
    EXPECT_TRUE(qfiles >= 3U);

    /* Self-heal: a subsequent valid put with the same key must hit cleanly. */
    const char *body_v2 = "quarantine-archive-healed-v2";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body_v2, strlen(body_v2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job2", ws, outs, 1U, 0, 200ULL,
                              "stdout-v2", 9U, "err-v2", 6U, NULL, &err), FCI_OK);
    EXPECT_TRUE(fci_is_regular_file(obj_path));
    EXPECT_TRUE(fci_is_regular_file(meta_path));
    EXPECT_EQ_U64(fci_remove_tree(out_dir, &err), FCI_OK);

    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit);
    EXPECT_EQ_U64(rest.unpacked_files, 1U);
    EXPECT_STREQ(rest.stdout_buf, "stdout-v2");
    EXPECT_STREQ(rest.stderr_buf, "err-v2");
    fci_cas_restore_free(&rest);

    uint8_t *got = NULL;
    size_t   glen = 0U;
    EXPECT_EQ_U64(fci_read_file(out, 1024U, &got, &glen, &err), FCI_OK);
    EXPECT_EQ_U64(glen, strlen(body_v2));
    EXPECT_TRUE(got != NULL && memcmp(got, body_v2, strlen(body_v2)) == 0);
    free(got);

    fci_cas_stats_t healed;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &healed, &err), FCI_OK);
    EXPECT_EQ_U64(healed.entry_count, 1U);
    EXPECT_EQ_U64(healed.quarantined_entries, after.quarantined_entries);
    (void)fci_remove_tree(root, NULL);
}

static void test_cas_quarantine_corrupt_metadata_and_mismatch(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], ws[FCI_MAX_PATH], out[FCI_MAX_PATH];
    char out_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_qmeta_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out, sizeof(out), ws, "out/a.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_dir, sizeof(out_dir), ws, "out"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 2U, &err), FCI_OK);

    const char *key_text = "quarantine-metadata-key";
    fci_digest_t key;
    fci_blake3(key_text, strlen(key_text), &key);
    const char *outs[1] = {"out/a.txt"};
    char obj_path[FCI_MAX_PATH + 128U];
    char meta_path[FCI_MAX_PATH + 128U];
    test_cas_active_paths(cdir, &key, obj_path, sizeof(obj_path),
                          meta_path, sizeof(meta_path));

    const char *body = "metadata-body-v1";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body, strlen(body), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job", ws, outs, 1U, 0, 10ULL,
                              "out-v1", 6U, "", 0U, NULL, &err), FCI_OK);
    fci_cas_stats_t st;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.quarantined_entries, 0U);

    /* 1. Invalid JSON metadata -> quarantine both files, clean miss. */
    const char *bad_json = "{ broken metadata";
    EXPECT_EQ_U64(fci_write_file_atomic(meta_path, bad_json, strlen(bad_json), 0644U, &err),
                  FCI_OK);
    fci_cas_restore_t rest;
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(!rest.hit);
    fci_cas_restore_free(&rest);
    EXPECT_TRUE(!fci_file_exists(meta_path));
    EXPECT_TRUE(!fci_file_exists(obj_path));
    EXPECT_EQ_U64(fci_cas_stats(&cas, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.quarantined_entries, 1U);
    EXPECT_EQ_U64(st.entry_count, 0U);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "metadata_json_invalid"));

    /* Heal after corrupt JSON. */
    const char *body2 = "metadata-body-v2";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body2, strlen(body2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job2", ws, outs, 1U, 0, 20ULL,
                              "out-v2", 6U, "", 0U, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_tree(out_dir, &err), FCI_OK);
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit && rest.unpacked_files == 1U);
    fci_cas_restore_free(&rest);

    /* 2. Valid JSON but unsupported schema -> quarantine. */
    char meta_buf[1024];
    char zero64[65];
    memset(zero64, '0', 64U);
    zero64[64] = '\0';
    size_t mlen = test_cas_make_meta_json(meta_buf, sizeof(meta_buf), 2, true, zero64);
    EXPECT_TRUE(mlen > 0U);
    EXPECT_EQ_U64(fci_write_file_atomic(meta_path, meta_buf, mlen, 0644U, &err), FCI_OK);
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(!rest.hit);
    fci_cas_restore_free(&rest);
    EXPECT_TRUE(!fci_file_exists(meta_path));
    EXPECT_TRUE(!fci_file_exists(obj_path));
    EXPECT_EQ_U64(fci_cas_stats(&cas, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.quarantined_entries, 2U);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "metadata_schema_invalid"));

    /* 3. Metadata/object mismatch: metadata expects archive but .slz is missing. */
    const char *body3 = "metadata-body-v3";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body3, strlen(body3), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job3", ws, outs, 1U, 0, 30ULL,
                              "out-v3", 6U, "", 0U, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(obj_path), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(obj_path));
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(!rest.hit);
    fci_cas_restore_free(&rest);
    EXPECT_TRUE(!fci_file_exists(meta_path));
    EXPECT_EQ_U64(fci_cas_stats(&cas, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.quarantined_entries, 3U);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "archive_missing"));

    /* 4. Metadata/object mismatch: metadata says no archive but .slz exists. */
    const char *body4 = "metadata-body-v4";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body4, strlen(body4), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job4", ws, outs, 1U, 0, 40ULL,
                              "out-v4", 6U, "", 0U, NULL, &err), FCI_OK);
    mlen = test_cas_make_meta_json(meta_buf, sizeof(meta_buf), 1, false, "");
    EXPECT_TRUE(mlen > 0U);
    EXPECT_EQ_U64(fci_write_file_atomic(meta_path, meta_buf, mlen, 0644U, &err), FCI_OK);
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(!rest.hit);
    fci_cas_restore_free(&rest);
    EXPECT_TRUE(!fci_file_exists(meta_path));
    EXPECT_TRUE(!fci_file_exists(obj_path));
    EXPECT_EQ_U64(fci_cas_stats(&cas, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.quarantined_entries, 4U);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "archive_unexpected"));

    /* Final heal after all corruption modes. */
    const char *body5 = "metadata-body-healed";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body5, strlen(body5), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job5", ws, outs, 1U, 0, 50ULL,
                              "out-v5", 6U, "", 0U, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_tree(out_dir, &err), FCI_OK);
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit && rest.unpacked_files == 1U);
    fci_cas_restore_free(&rest);
    uint8_t *got = NULL;
    size_t   glen = 0U;
    EXPECT_EQ_U64(fci_read_file(out, 1024U, &got, &glen, &err), FCI_OK);
    EXPECT_EQ_U64(glen, strlen(body5));
    EXPECT_TRUE(got != NULL && memcmp(got, body5, strlen(body5)) == 0);
    free(got);
    (void)fci_remove_tree(root, NULL);
}

typedef struct {
    fci_cas_t          *cas;
    const fci_digest_t *key;
    const char         *reason;
    bool                ok;
} test_cas_q_worker_t;

static void test_cas_q_worker(void *arg) {
    test_cas_q_worker_t *w = (test_cas_q_worker_t *)arg;
    fci_err_t err;
    fci_err_clear(&err);
    w->ok = (fci_cas_quarantine_key(w->cas, w->key, w->reason, &err) == FCI_OK);
}

static void test_cas_quarantine_explicit_and_idempotent(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], ws[FCI_MAX_PATH], out[FCI_MAX_PATH];
    char out_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_qkey_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out, sizeof(out), ws, "out/a.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_dir, sizeof(out_dir), ws, "out"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 2U, &err), FCI_OK);
    const char *body = "explicit-quarantine-body";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body, strlen(body), 0644U, &err), FCI_OK);
    const char *key_text = "explicit-quarantine-key";
    fci_digest_t key;
    fci_blake3(key_text, strlen(key_text), &key);
    const char *outs[1] = {"out/a.txt"};
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job", ws, outs, 1U, 0, 1ULL,
                              "", 0U, "", 0U, NULL, &err), FCI_OK);

    char obj_path[FCI_MAX_PATH + 128U];
    char meta_path[FCI_MAX_PATH + 128U];
    test_cas_active_paths(cdir, &key, obj_path, sizeof(obj_path),
                          meta_path, sizeof(meta_path));
    EXPECT_TRUE(fci_is_regular_file(obj_path));
    EXPECT_TRUE(fci_is_regular_file(meta_path));
    fci_cas_stats_t before;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &before, &err), FCI_OK);
    EXPECT_EQ_U64(before.quarantined_entries, 0U);

    /* Concurrent explicit quarantines must produce one event, not split the pair. */
    const char *reason = "restore-integrity-failed\n../escape";
    enum { QTHREADS = 4 };
    test_cas_q_worker_t args[QTHREADS];
    fci_thread_t       *threads[QTHREADS];
    memset(args, 0, sizeof(args));
    memset(threads, 0, sizeof(threads));
    for (unsigned i = 0U; i < QTHREADS; ++i) {
        args[i].cas    = &cas;
        args[i].key    = &key;
        args[i].reason = reason;
        threads[i]     = fci_thread_create(test_cas_q_worker, &args[i]);
        EXPECT_TRUE(threads[i] != NULL);
    }
    for (unsigned i = 0U; i < QTHREADS; ++i) {
        fci_thread_join(threads[i]);
        EXPECT_TRUE(args[i].ok);
    }
    EXPECT_TRUE(!fci_file_exists(obj_path));
    EXPECT_TRUE(!fci_file_exists(meta_path));
    fci_cas_stats_t once;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &once, &err), FCI_OK);
    EXPECT_EQ_U64(once.entry_count, 0U);
    EXPECT_EQ_U64(once.quarantined_entries, before.quarantined_entries + 1U);
    EXPECT_TRUE(once.quarantined_bytes > before.quarantined_bytes);
    size_t qfiles = test_quarantine_file_count(cdir);
    EXPECT_TRUE(qfiles >= 3U);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "restore-integrity-failed"));
    char key_hex[65];
    fci_digest_to_hex(&key, key_hex);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", key_hex));

    /* Repeated call is idempotent: no new event/bytes/files. */
    EXPECT_EQ_U64(fci_cas_quarantine_key(&cas, &key, "second-call", &err), FCI_OK);
    fci_cas_stats_t twice;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &twice, &err), FCI_OK);
    EXPECT_EQ_U64(twice.quarantined_entries, once.quarantined_entries);
    EXPECT_EQ_U64(twice.quarantined_bytes, once.quarantined_bytes);
    EXPECT_EQ_U64(test_quarantine_file_count(cdir), qfiles);

    /* Unknown key is a safe no-op; NULL arguments are rejected. */
    const char *missing_text = "never-stored-key";
    fci_digest_t missing_key;
    fci_blake3(missing_text, strlen(missing_text), &missing_key);
    EXPECT_EQ_U64(fci_cas_quarantine_key(&cas, &missing_key, "absent", &err), FCI_OK);
    fci_cas_stats_t after_missing;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &after_missing, &err), FCI_OK);
    EXPECT_EQ_U64(after_missing.quarantined_entries, once.quarantined_entries);
    EXPECT_EQ_U64(after_missing.quarantined_bytes, once.quarantined_bytes);
    EXPECT_EQ_U64((uint64_t)fci_cas_quarantine_key(NULL, &key, "x", &err),
                  (uint64_t)FCI_ERR_INVAL);
    EXPECT_EQ_U64((uint64_t)fci_cas_quarantine_key(&cas, NULL, "x", &err),
                  (uint64_t)FCI_ERR_INVAL);

    /* Quarantined key misses; a fresh valid put heals it. */
    fci_cas_restore_t rest;
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(!rest.hit);
    fci_cas_restore_free(&rest);

    const char *body2 = "explicit-quarantine-healed";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body2, strlen(body2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job2", ws, outs, 1U, 0, 2ULL,
                              "", 0U, "", 0U, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_tree(out_dir, &err), FCI_OK);
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit && rest.unpacked_files == 1U);
    fci_cas_restore_free(&rest);
    uint8_t *got = NULL;
    size_t   glen = 0U;
    EXPECT_EQ_U64(fci_read_file(out, 1024U, &got, &glen, &err), FCI_OK);
    EXPECT_EQ_U64(glen, strlen(body2));
    EXPECT_TRUE(got != NULL && memcmp(got, body2, strlen(body2)) == 0);
    free(got);
    (void)fci_remove_tree(root, NULL);
}

static void test_cas_gc_preserves_quarantine(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], ws[FCI_MAX_PATH], out[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_qgc_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out, sizeof(out), ws, "a.bin"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 1U, &err), FCI_OK);
    const char *body = "gc-quarantine-live-body";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body, strlen(body), 0644U, &err), FCI_OK);
    const char *outs[1] = {"a.bin"};
    const char *k1t = "qgc-key-one";
    const char *k2t = "qgc-key-two";
    fci_digest_t k1, k2;
    fci_blake3(k1t, strlen(k1t), &k1);
    fci_blake3(k2t, strlen(k2t), &k2);
    EXPECT_EQ_U64(fci_cas_put(&cas, &k1, "j1", ws, outs, 1U, 0, 1ULL,
                              "", 0U, "", 0U, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &k2, "j2", ws, outs, 1U, 0, 1ULL,
                              "", 0U, "", 0U, NULL, &err), FCI_OK);

    /* Explicitly quarantine k1 while k2 remains live. */
    EXPECT_EQ_U64(fci_cas_quarantine_key(&cas, &k1, "gc-quarantine-test", &err), FCI_OK);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "gc-quarantine-test"));
    fci_cas_stats_t before;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &before, &err), FCI_OK);
    EXPECT_EQ_U64(before.entry_count, 1U);
    EXPECT_EQ_U64(before.quarantined_entries, 1U);
    EXPECT_TRUE(before.quarantined_bytes > 0U);
    size_t qfiles = test_quarantine_file_count(cdir);
    EXPECT_TRUE(qfiles >= 3U);

    /* Delete k2's archive before GC to also cover a missing active object file. */
    char k2_obj[FCI_MAX_PATH + 128U];
    char k2_meta[FCI_MAX_PATH + 128U];
    test_cas_active_paths(cdir, &k2, k2_obj, sizeof(k2_obj), k2_meta, sizeof(k2_meta));
    EXPECT_TRUE(fci_is_regular_file(k2_obj));
    EXPECT_EQ_U64(fci_remove_file(k2_obj), FCI_OK);

    fci_cas_stats_t gs;
    EXPECT_EQ_U64(fci_cas_gc(&cas, 0ULL, &gs, &err), FCI_OK);
    EXPECT_EQ_U64(gs.evicted_entries, 1U);
    EXPECT_EQ_U64(gs.entry_count, 0U);
    EXPECT_EQ_U64(gs.quarantined_entries, before.quarantined_entries);
    EXPECT_EQ_U64(gs.quarantined_bytes, before.quarantined_bytes);
    EXPECT_TRUE(!fci_file_exists(k2_meta));
    EXPECT_EQ_U64(test_quarantine_file_count(cdir), qfiles);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "meta.json", "\"schema\""));
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "gc-quarantine-test"));

    /* Second GC over empty active CAS keeps quarantine intact and does not crash. */
    fci_cas_stats_t gs2;
    EXPECT_EQ_U64(fci_cas_gc(&cas, 0ULL, &gs2, &err), FCI_OK);
    EXPECT_EQ_U64(gs2.evicted_entries, 0U);
    EXPECT_EQ_U64(gs2.entry_count, 0U);
    EXPECT_EQ_U64(gs2.quarantined_entries, before.quarantined_entries);
    EXPECT_EQ_U64(gs2.quarantined_bytes, before.quarantined_bytes);
    EXPECT_EQ_U64(test_quarantine_file_count(cdir), qfiles);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "gc-quarantine-test"));
    (void)fci_remove_tree(root, NULL);
}

/* #120 bug #12: fci_restore_file must atomically replace dst without mutating hardlinks */
static void test_restore_file_atomic_preserves_hardlink(void) {
    char root[FCI_MAX_PATH], src1[FCI_MAX_PATH], src2[FCI_MAX_PATH];
    char dst[FCI_MAX_PATH], alias[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rest120_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src1, sizeof(src1), root, "src1.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src2, sizeof(src2), root, "src2.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dst, sizeof(dst), root, "dst.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(alias, sizeof(alias), root, "alias.bin"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(src1, "PAYLOAD_V1", 10U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src2, "PAYLOAD_V2_LONGER", 17U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(dst, "ORIGINAL", 8U, 0644U, &err), FCI_OK);

#if defined(FCI_OS_WINDOWS)
    bool linked = (CreateHardLinkA(alias, dst, NULL) != 0);
#else
    bool linked = (link(dst, alias) == 0);
#endif
    EXPECT_TRUE(linked);

    EXPECT_EQ_U64(fci_restore_file(src1, dst, &err), FCI_OK);
    uint8_t *got_dst = NULL, *got_alias = NULL;
    size_t   len_dst = 0U, len_alias = 0U;
    EXPECT_EQ_U64(fci_read_file(dst, 1024U, &got_dst, &len_dst, &err), FCI_OK);
    EXPECT_EQ_U64(fci_read_file(alias, 1024U, &got_alias, &len_alias, &err), FCI_OK);
    EXPECT_EQ_U64(len_dst, 10U);
    EXPECT_TRUE(memcmp(got_dst, "PAYLOAD_V1", 10U) == 0);
    EXPECT_EQ_U64(len_alias, 8U);
    EXPECT_TRUE(memcmp(got_alias, "ORIGINAL", 8U) == 0);
    free(got_dst);
    free(got_alias);

    EXPECT_EQ_U64(fci_restore_file(src2, dst, &err), FCI_OK);
    got_dst = NULL; got_alias = NULL;
    EXPECT_EQ_U64(fci_read_file(dst, 1024U, &got_dst, &len_dst, &err), FCI_OK);
    EXPECT_EQ_U64(fci_read_file(alias, 1024U, &got_alias, &len_alias, &err), FCI_OK);
    EXPECT_EQ_U64(len_dst, 17U);
    EXPECT_TRUE(memcmp(got_dst, "PAYLOAD_V2_LONGER", 17U) == 0);
    EXPECT_EQ_U64(len_alias, 8U);
    EXPECT_TRUE(memcmp(got_alias, "ORIGINAL", 8U) == 0);
    free(got_dst);
    free(got_alias);

    (void)fci_remove_tree(root, NULL);
}

/* #120 bug #14: Windows child PATH override isolation; POSIX cwd-relative exec & env dedup */
static void test_proc_run_env_path_and_cwd_resolution(void) {
    char root[FCI_MAX_PATH], sub[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_proc120_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(sub, sizeof(sub), root, "sub"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(sub, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);

#if defined(FCI_OS_WINDOWS)
    /* Overriding PATH to an empty directory or "" must NOT fall back to parent PATH */
    const char *argv[4] = {"cmd", "/c", "exit", "0"};
    fci_env_kv_t env1[1] = {{"PATH", sub}};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv      = argv;
    spec.argc      = 4U;
    spec.env       = env1;
    spec.env_count = 1U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_ERR_SPAWN);
    fci_proc_result_free(&res);

    fci_env_kv_t env2[1] = {{"PATH", ""}};
    spec.env = env2;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_ERR_SPAWN);
    fci_proc_result_free(&res);
#else
    /* POSIX: ./mytool resolved against spec->cwd, and duplicate env keys keep last value */
    char tool[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(tool, sizeof(tool), sub, "mytool"), FCI_OK);
    const char *script = "#!/bin/sh\nprintf '%s' \"$DUP_KEY\"\n";
    EXPECT_EQ_U64(fci_write_file_atomic(tool, script, strlen(script), 0755U, &err), FCI_OK);

    const char *argv_rel[1] = {"./mytool"};
    fci_env_kv_t env_dup[2] = {
        {"DUP_KEY", "first"},
        {"DUP_KEY", "second"}
    };
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv      = argv_rel;
    spec.argc      = 1U;
    spec.cwd       = sub;
    spec.env       = env_dup;
    spec.env_count = 2U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    EXPECT_TRUE(res.stdout_buf != NULL && res.stdout_len == 6U &&
                memcmp(res.stdout_buf, "second", 6U) == 0);
    fci_proc_result_free(&res);

    /* Relative PATH="." entry must also resolve relative to spec->cwd */
    const char *argv_bare[1] = {"mytool"};
    fci_env_kv_t env_path[2] = {
        {"PATH", "."},
        {"DUP_KEY", "via_cwd_path"}
    };
    memset(&spec, 0, sizeof(spec));
    spec.argv      = argv_bare;
    spec.argc      = 1U;
    spec.cwd       = sub;
    spec.env       = env_path;
    spec.env_count = 2U;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    EXPECT_TRUE(res.stdout_buf != NULL && res.stdout_len == 12U &&
                memcmp(res.stdout_buf, "via_cwd_path", 12U) == 0);
    fci_proc_result_free(&res);
#endif

    (void)fci_remove_tree(root, NULL);
}

/* #120 bug #5: transitive headers & included .inc fragments from preprocessed .S assembly */
static void test_dep_scan_asm_transitive_headers(void) {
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

/* #120 bugs #4, #6, #7, #8: compile+link bypass, PP cache linemarkers/obj_file,
 * standalone -T / -Xlinker -T / -fuse-ld last-wins, and "--" with FASTCI_COLORS */
static void test_ccache_compile_link_linker_flags_and_pp_cache(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_cc120_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;

    /* (A) Bug #4: mixed compile+link ("cc main.c helper.o -o app") MUST NOT hit link cache */
    {
        char vh[FCI_MAX_PATH], mc[FCI_MAX_PATH], hc[FCI_MAX_PATH], ho[FCI_MAX_PATH], app[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(vh, sizeof(vh), root, "val.h"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(mc, sizeof(mc), root, "main.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(hc, sizeof(hc), root, "helper.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(ho, sizeof(ho), root, "helper.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);

        const char *vh1 = "#define VAL 11\n";
        const char *vh2 = "#define VAL 22\n";
        const char *mtxt = "#include \"val.h\"\nint helper(void);\nint main(void){return VAL + helper();}\n";
        const char *htxt = "int helper(void){return 1;}\n";
        EXPECT_EQ_U64(fci_write_file_atomic(vh, vh1, strlen(vh1), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(mc, mtxt, strlen(mtxt), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(hc, htxt, strlen(htxt), 0644U, &err), FCI_OK);

        const char *cc_h[5] = {cc, "-c", hc, "-o", ho};
        EXPECT_TRUE(link_test_run(cc_h, 5U));

        const char *cl_argv[7] = {cc, "-I", root, mc, ho, "-o", app};
        const char *run_app[1] = {app};
        fci_ccache_stats_t s1, s2;
        int code = 0;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 7U, &s1, &err), FCI_OK);
        EXPECT_TRUE(!s1.cacheable && !s1.cache_hit && s1.exit_code == 0);
        EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 12);

        EXPECT_EQ_U64(fci_write_file_atomic(vh, vh2, strlen(vh2), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 7U, &s2, &err), FCI_OK);
        EXPECT_TRUE(!s2.cacheable && !s2.cache_hit && s2.exit_code == 0);
        EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 23);
    }

    /* (B) Bug #7: standalone -T and -Xlinker -T must NOT be cached by link cache */
    {
        char sc[FCI_MAX_PATH], so[FCI_MAX_PATH], lds[FCI_MAX_PATH], dapp[FCI_MAX_PATH], lapp[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(sc, sizeof(sc), root, "ns.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(so, sizeof(so), root, "ns.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(lds, sizeof(lds), root, "t.ld"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(dapp, sizeof(dapp), root, "dapp"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(lapp, sizeof(lapp), root, "lapp"), FCI_OK);

        const char *ntxt = "void _start(void) { }\n";
        const char *ld1  = "ENTRY(_start)\nSECTIONS { . = 0x400000; .text : { *(.text) } .data : { *(.data) } .bss : { *(.bss) } }\n";
        EXPECT_EQ_U64(fci_write_file_atomic(sc, ntxt, strlen(ntxt), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(lds, ld1, strlen(ld1), 0644U, &err), FCI_OK);
        const char *cc_ns[6] = {cc, "-fno-stack-protector", "-c", sc, "-o", so};
        if (link_test_run(cc_ns, 6U)) {
            const char *probe_t[7] = {cc, "-nostdlib", so, "-T", lds, "-o", dapp};
            if (link_test_run(probe_t, 7U)) {
                const char *argv_t[7] = {cc, "-nostdlib", so, "-T", lds, "-o", lapp};
                fci_ccache_stats_t st;
                EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_t, 7U, &st, &err), FCI_OK);
                EXPECT_TRUE(!st.cacheable && !st.cache_hit && st.exit_code == 0);

                const char *argv_xl[9] = {cc, "-nostdlib", so, "-Xlinker", "-T", "-Xlinker", lds, "-o", lapp};
                EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_xl, 9U, &st, &err), FCI_OK);
                EXPECT_TRUE(!st.cacheable && !st.cache_hit && st.exit_code == 0);
            }
        }
    }

    /* (B2) Bug #7: last -fuse-ld wins when multiple -fuse-ld flags are passed */
    {
        char bdir[FCI_MAX_PATH], fake[FCI_MAX_PATH], marker[FCI_MAX_PATH];
        char lc[FCI_MAX_PATH], lo[FCI_MAX_PATH], ldirect[FCI_MAX_PATH], lapp[FCI_MAX_PATH];
        char scr1[1024], scr2[1024];
        EXPECT_EQ_U64(fci_path_join(bdir, sizeof(bdir), root, "ldbin"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(fake, sizeof(fake), root, "ldbin/ld.lld"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(marker, sizeof(marker), root, "ldmarker"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(lc, sizeof(lc), root, "ldm.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(lo, sizeof(lo), root, "ldm.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(ldirect, sizeof(ldirect), root, "lddirect"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(lapp, sizeof(lapp), root, "ldapp"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(bdir, NULL), FCI_OK);

        const char *lsrc = "int main(void) { return 0; }\n";
        EXPECT_EQ_U64(fci_write_file_atomic(lc, lsrc, strlen(lsrc), 0644U, &err), FCI_OK);
        const char *cc_lo[5] = {cc, "-c", lc, "-o", lo};
        if (link_test_run(cc_lo, 5U)) {
            int n1 = snprintf(scr1, sizeof(scr1), "#!/bin/sh\necho x >> \"%s\"\nexec ld \"$@\"\n", marker);
            int n2 = snprintf(scr2, sizeof(scr2), "#!/bin/sh\necho x >> \"%s\"\nexec ld \"$@\"\n# v2\n", marker);
            if (n1 > 0 && (size_t)n1 < sizeof(scr1) && n2 > 0 && (size_t)n2 < sizeof(scr2)) {
                EXPECT_EQ_U64(fci_write_file_atomic(fake, scr1, (size_t)n1, 0755U, &err), FCI_OK);
                test_env_slot_t pslot[1] = {{"PATH", false, NULL}};
                test_env_save_all(pslot, 1U);
                const char *old_p = fci_getenv("PATH");
                char new_p[FCI_MAX_PATH * 2U];
                int npn = snprintf(new_p, sizeof(new_p), "%s:%s", bdir, old_p != NULL ? old_p : "");
                if (npn > 0 && (size_t)npn < sizeof(new_p)) {
                    test_env_set_var("PATH", new_p);
                    const char *probe_ld[6] = {cc, "-fuse-ld=bfd", "-fuse-ld=lld", lo, "-o", ldirect};
                    if (link_test_run(probe_ld, 6U) && fci_file_exists(marker)) {
                        const char *ld_argv[6] = {cc, "-fuse-ld=bfd", "-fuse-ld=lld", lo, "-o", lapp};
                        fci_ccache_stats_t s1, s2;
                        EXPECT_EQ_U64(fci_ccache_exec(&copts, ld_argv, 6U, &s1, &err), FCI_OK);
                        EXPECT_TRUE(s1.cacheable && !s1.cache_hit && s1.exit_code == 0);
                        /* Updating ld.lld (the LAST -fuse-ld) must invalidate the link cache */
                        EXPECT_EQ_U64(fci_write_file_atomic(fake, scr2, (size_t)n2, 0755U, &err), FCI_OK);
                        EXPECT_EQ_U64(fci_remove_file(lapp), FCI_OK);
                        EXPECT_EQ_U64(fci_ccache_exec(&copts, ld_argv, 6U, &s2, &err), FCI_OK);
                        EXPECT_TRUE(!s2.cache_hit && s2.exit_code == 0);
                    }
                }
                test_env_restore_all(pslot, 1U);
            }
        }
    }

    /* (C) Bug #6: FASTCI_PP_CACHE=1 preserves linemarkers and keys obj_file for depfiles */
    {
        char eh[FCI_MAX_PATH], xh[FCI_MAX_PATH], uc[FCI_MAX_PATH];
        char o1[FCI_MAX_PATH], o2[FCI_MAX_PATH], d1[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(eh, sizeof(eh), root, "empty.h"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(xh, sizeof(xh), root, "extra.h"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(uc, sizeof(uc), root, "ppu.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(o1, sizeof(o1), root, "o1.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(o2, sizeof(o2), root, "o2.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(d1, sizeof(d1), root, "dep.d"), FCI_OK);

        const char *eh1 = "/* empty */\n";
        const char *xh1 = "/* extra */\n";
        const char *utxt = "#define H \"empty.h\"\n#include H\nint ppu_fn(void) { return 42; }\n";
        EXPECT_EQ_U64(fci_write_file_atomic(eh, eh1, strlen(eh1), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(xh, xh1, strlen(xh1), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(uc, utxt, strlen(utxt), 0644U, &err), FCI_OK);

        test_env_slot_t env_slots[1] = {{"FASTCI_PP_CACHE", false, NULL}};
        test_env_save_all(env_slots, 1U);
        test_env_set_var("FASTCI_PP_CACHE", "1");

        const char *a1[10] = {cc, "-I", root, "-MD", "-MF", d1, "-c", uc, "-o", o1};
        const char *a2[10] = {cc, "-I", root, "-MD", "-MF", d1, "-c", uc, "-o", o2};
        fci_ccache_stats_t p1, p2, p3;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, a1, 10U, &p1, &err), FCI_OK);
        EXPECT_TRUE(p1.cacheable && !p1.cache_hit && p1.exit_code == 0);

        /* Different -o with identical -MF MUST miss so depfile target names o2.o */
        EXPECT_EQ_U64(fci_ccache_exec(&copts, a2, 10U, &p2, &err), FCI_OK);
        EXPECT_TRUE(p2.cacheable && !p2.cache_hit && p2.exit_code == 0);
        uint8_t *dbuf = NULL;
        size_t   dlen = 0U;
        EXPECT_EQ_U64(fci_read_file(d1, 65536U, &dbuf, &dlen, &err), FCI_OK);
        EXPECT_TRUE(dbuf != NULL && strstr((const char *)dbuf, "o2.o") != NULL);
        free(dbuf);

        /* Empty header now includes extra.h (zero token change, linemarker change only) -> MUST miss */
        const char *eh2 = "#include \"extra.h\"\n";
        EXPECT_EQ_U64(fci_write_file_atomic(eh, eh2, strlen(eh2), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, a1, 10U, &p3, &err), FCI_OK);
        EXPECT_TRUE(!p3.cache_hit && p3.exit_code == 0);
        dbuf = NULL;
        EXPECT_EQ_U64(fci_read_file(d1, 65536U, &dbuf, &dlen, &err), FCI_OK);
        EXPECT_TRUE(dbuf != NULL && strstr((const char *)dbuf, "extra.h") != NULL);
        free(dbuf);

        test_env_restore_all(env_slots, 1U);
    }

    /* (D) Bug #8: FASTCI_COLORS=1 must insert color flag before "--" */
    {
        char ps[FCI_MAX_PATH], po_probe[FCI_MAX_PATH], po[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(ps, sizeof(ps), root, "plain.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(po_probe, sizeof(po_probe), root, "plain_p.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(po, sizeof(po), root, "plain.o"), FCI_OK);
        const char *ptxt = "int fci_dd(void) { return 7; }\n";
        EXPECT_EQ_U64(fci_write_file_atomic(ps, ptxt, strlen(ptxt), 0644U, &err), FCI_OK);

        const char *probe_dd[6] = {cc, "-c", "-o", po_probe, "--", ps};
        if (link_test_run(probe_dd, 6U)) {
            test_env_slot_t env_slots[1] = {{"FASTCI_COLORS", false, NULL}};
            test_env_save_all(env_slots, 1U);
            test_env_set_var("FASTCI_COLORS", "1");

            const char *dd_argv[6] = {cc, "-c", "-o", po, "--", ps};
            fci_ccache_stats_t d1, d2;
            EXPECT_EQ_U64(fci_ccache_exec(&copts, dd_argv, 6U, &d1, &err), FCI_OK);
            EXPECT_TRUE(d1.cacheable && !d1.cache_hit && d1.exit_code == 0 && fci_file_exists(po));
            EXPECT_EQ_U64(fci_remove_file(po), FCI_OK);
            EXPECT_EQ_U64(fci_ccache_exec(&copts, dd_argv, 6U, &d2, &err), FCI_OK);
            EXPECT_TRUE(d2.cache_hit && d2.exit_code == 0 && fci_file_exists(po));

            test_env_restore_all(env_slots, 1U);
        }
    }

    (void)fci_remove_tree(root, NULL);
#endif
}

typedef struct {
#if defined(FCI_OS_WINDOWS)
    SOCKET listen_fd;
#else
    int    listen_fd;
#endif
    volatile int ok;
} frag_ping_srv_t;

static void frag_ping_srv_worker(void *arg) {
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

typedef struct {
    volatile int bad;
} mt_init_ctx_t;

static void mt_init_once_worker(void *arg) {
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

/* #120 bug #13: token control-char validation, fragmented ping response, thread-safe init */
static void test_remote_cas_token_and_fragmented_ping(void) {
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

/* #120 bug #15: CLI JSON control-char escaping and cache gc --max-mb overflow clamp */
static void test_cli_json_escape_and_gc_max_mb_overflow(void) {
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

/* ---- 36. Issue #121 regressions: OS PAL, dep_scan, ccache, sched, remote CAS, report, bench ---- */
static void test_os_pal_edge_cases_audit(void) {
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

static void test_dep_write_rel(const char *root, const char *rel, const char *body,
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

/* Regression coverage for language-specific import/embed forms that previously
 * left pipeline scan_deps digests unchanged after editing a dependency. */
static void test_dep_scanner_language_forms(void) {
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
    test_dep_write_rel(root, "Sources/Other/O.swift", "public struct O {}\n", &err);
    test_dep_write_rel(root, "Sources/Third/T.swift", "public struct T {}\n", &err);
    {
        const char *sw_ent[1] = {"Sources/App/App.swift"};
        fci_dep_scan_result_t s1, s2;
        EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_SWIFT, root, sw_ent, 1U, NULL, 0U,
                                   NULL, false, &s1, &err), FCI_OK);
        EXPECT_EQ_U64(s1.files_scanned, 4U);
        test_dep_write_rel(root, "Sources/Lib/Lib.swift",
            "public struct Thing { var v = 1 }\n", &err);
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
static void test_dep_scan_issue211_stale_cache_fixes(void) {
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

static void test_dep_scan_audit_regressions(void) {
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

static void test_ccache_audit_regressions(void) {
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

static void test_sched_remote_report_bench_audit(void) {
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
static void test_ccache_remote_cache_hit_and_integrity(void) {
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

/* ---- Regression (#127): fci_proc_spec_t.clear_env scrubs parent secrets ---- */
static void test_proc_clear_env(void) {
#if defined(FCI_OS_WINDOWS)
    EXPECT_EQ_U64((uint64_t)_putenv_s("FCI_CLEAR_ENV_SECRET", "top-secret-42"), 0U);
#else
    EXPECT_EQ_U64((uint64_t)setenv("FCI_CLEAR_ENV_SECRET", "top-secret-42", 1), 0U);
#endif
    fci_err_t err;
    fci_err_clear(&err);

    fci_env_kv_t kvs[6];
    size_t nkv = 0U;
    const char *path_v = fci_getenv("PATH");
    if (path_v != NULL) { kvs[nkv].key = "PATH"; kvs[nkv].val = path_v; nkv++; }
#if defined(FCI_OS_WINDOWS)
    const char *sr = fci_getenv("SYSTEMROOT");
    if (sr != NULL) { kvs[nkv].key = "SYSTEMROOT"; kvs[nkv].val = sr; nkv++; }
    const char *cs = fci_getenv("COMSPEC");
    if (cs != NULL) { kvs[nkv].key = "COMSPEC"; kvs[nkv].val = cs; nkv++; }
#endif
    kvs[nkv].key = "FCI_CLEAR_ENV_KEEP";
    kvs[nkv].val = "yes";
    nkv++;

    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.env        = kvs;
    spec.env_count  = nkv;
    spec.clear_env  = true;
    spec.timeout_ms = 10000U;
#if defined(FCI_OS_WINDOWS)
    const char *argv_clear[3] = {
        "cmd.exe", "/c",
        "if defined FCI_CLEAR_ENV_SECRET (exit /b 11) else if [%FCI_CLEAR_ENV_KEEP%]==[yes] (exit /b 0) else (exit /b 12)"
    };
#else
    const char *argv_clear[3] = {
        "/bin/sh", "-c",
        "test -z \"$FCI_CLEAR_ENV_SECRET\" && test \"$FCI_CLEAR_ENV_KEEP\" = \"yes\""
    };
#endif
    spec.argv = argv_clear;
    spec.argc = 3U;

    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    fci_proc_result_free(&res);

    /* Control check: clear_env == false still inherits parent env. */
    spec.clear_env = false;
#if defined(FCI_OS_WINDOWS)
    const char *argv_keep[3] = {
        "cmd.exe", "/c",
        "if [%FCI_CLEAR_ENV_SECRET%]==[top-secret-42] (exit /b 0) else (exit /b 13)"
    };
#else
    const char *argv_keep[3] = {
        "/bin/sh", "-c",
        "test \"$FCI_CLEAR_ENV_SECRET\" = \"top-secret-42\""
    };
#endif
    spec.argv = argv_keep;
    spec.argc = 3U;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    fci_proc_result_free(&res);

#if defined(FCI_OS_WINDOWS)
    (void)_putenv_s("FCI_CLEAR_ENV_SECRET", "");
#else
    (void)unsetenv("FCI_CLEAR_ENV_SECRET");
#endif
}

/* ---- Regression (#127): concurrent fci_proc_run must not leak pipe handles ---- */
typedef struct {
    const char *self_exe;
    const char *ready_path;
    const char *stop_path;
    unsigned    delay_ms;
    bool        ok;
} proc_leak_slow_t;

static void proc_leak_slow_worker(void *arg) {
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

typedef struct {
    const char *self_exe;
    unsigned    tid;
    unsigned    iters;
    unsigned    ok_count;
    int         last_status;
    int         last_exit;
    bool        last_timeout;
    bool        last_stdout_match;
} proc_leak_fast_t;

static void proc_leak_fast_worker(void *arg) {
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

static void test_proc_run_concurrent_no_pipe_leak(void) {
    if (g_test_self[0] == '\0') return;
    char root[FCI_MAX_PATH], stop_path[FCI_MAX_PATH];
    char ready_paths[3][FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_procleak_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(stop_path, sizeof(stop_path), root, "stop.flag"), FCI_OK);

    proc_leak_slow_t slow_args[3];
    fci_thread_t    *slow_th[3];
    for (unsigned i = 0U; i < 3U; ++i) {
        char rname[32];
        (void)snprintf(rname, sizeof(rname), "ready_%u.flag", i);
        EXPECT_EQ_U64(fci_path_join(ready_paths[i], sizeof(ready_paths[i]), root, rname), FCI_OK);
        slow_args[i].self_exe   = g_test_self;
        slow_args[i].ready_path = ready_paths[i];
        slow_args[i].stop_path  = stop_path;
        slow_args[i].delay_ms   = i * 15U;
        slow_args[i].ok         = false;
        slow_th[i] = fci_thread_create(proc_leak_slow_worker, &slow_args[i]);
        EXPECT_TRUE(slow_th[i] != NULL);
    }

    proc_leak_fast_t fast_args[4];
    fci_thread_t    *fast_th[4];
    for (unsigned i = 0U; i < 4U; ++i) {
        fast_args[i].self_exe          = g_test_self;
        fast_args[i].tid               = i;
        fast_args[i].iters             = 10U;
        fast_args[i].ok_count          = 0U;
        fast_args[i].last_status       = 0;
        fast_args[i].last_exit         = 0;
        fast_args[i].last_timeout      = false;
        fast_args[i].last_stdout_match = false;
        fast_th[i] = fci_thread_create(proc_leak_fast_worker, &fast_args[i]);
        EXPECT_TRUE(fast_th[i] != NULL);
    }

    /* All fast children MUST finish BEFORE we release the long-lived slow children. */
    for (unsigned i = 0U; i < 4U; ++i) {
        if (fast_th[i] != NULL) fci_thread_join(fast_th[i]);
    }
    (void)fci_write_file_atomic(stop_path, "1", 1U, 0644U, NULL);
    for (unsigned i = 0U; i < 3U; ++i) {
        if (slow_th[i] != NULL) fci_thread_join(slow_th[i]);
    }

    for (unsigned i = 0U; i < 4U; ++i) {
        if (fast_args[i].ok_count != fast_args[i].iters) {
            (void)fprintf(stderr,
                          "  [INFO] fast worker %u: %u/%u ok; last status=%d exit=%d "
                          "timeout=%d stdout_match=%d\n",
                          i, fast_args[i].ok_count, fast_args[i].iters,
                          fast_args[i].last_status, fast_args[i].last_exit,
                          fast_args[i].last_timeout ? 1 : 0,
                          fast_args[i].last_stdout_match ? 1 : 0);
        }
        EXPECT_EQ_U64((uint64_t)fast_args[i].ok_count, (uint64_t)fast_args[i].iters);
    }
    for (unsigned i = 0U; i < 3U; ++i) {
        EXPECT_TRUE(slow_args[i].ok);
    }
    (void)fci_remove_tree(root, NULL);
}

/* ---- Regression (#127): /blobs/<hex> BLAKE3 + immutability, trailing keep-alive, connect timeout ---- */
typedef struct {
#if defined(FCI_OS_WINDOWS)
    SOCKET      listen_fd;
#else
    int         listen_fd;
#endif
    const char *body1;
    const char *body2;
    unsigned    accepted_count;
} ka_trailing_srv_t;

static void ka_read_req_hdrs(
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

static void ka_trailing_srv_worker(void *arg) {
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

static void test_remote_cas_blob_integrity_immutability_and_keepalive(void) {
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

/* ---- 128. Audit regressions: DAG overlapping outputs, Rust dep_scan, remote CAS prune ---- */
static void test_audit_regressions_128_core(void) {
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

/* Corrupting covered FCDM header fields (combined_digest or version) must
 * invalidate the direct-mode manifest and force a recompile; a fresh compile
 * rewrites a valid manifest that hits again. */
static bool test_direct_manifest_crc_roundtrip(const fci_ccache_opts_t *copts,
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
    if (fci_read_file(mpath, 1024U * 1024U, &raw, &raw_len, &err) != FCI_OK ||
        raw == NULL || raw_len < 88U) {
        free(raw);
        return false;
    }
    /* New manifests carry FCDM v3 with CRC over the full header. */
    if (raw[0] != 'F' || raw[1] != 'C' || raw[2] != 'D' || raw[3] != 'M' ||
        raw[4] != 3U || raw[5] != 0U || raw[6] != 0U || raw[7] != 0U) {
        free(raw);
        return false;
    }
    /* Tamper with combined_digest without updating the CRC. A loader that
     * accepted it would use the corrupted digest and miss the object cache;
     * CRC rejection falls back to compiler scanning and still hits. */
    raw[16] ^= 0xFFU;
    if (fci_write_file_atomic(mpath, raw, raw_len, 0644U, &err) != FCI_OK) {
        free(raw);
        return false;
    }
    free(raw);
    (void)fci_remove_file(obj);
    fci_ccache_stats_t st;
    if (fci_ccache_exec(copts, argv, argc, &st, &err) != FCI_OK ||
        st.exit_code != 0 || !st.cache_hit) {
        return false;
    }
    (void)fci_remove_file(obj);
    if (fci_ccache_exec(copts, argv, argc, &st, &err) != FCI_OK ||
        st.exit_code != 0 || !st.cache_hit) {
        return false;
    }
    return true;
}

static void test_perf_hotpath_manifest_statcache_and_simd(void) {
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

typedef struct {
    fci_mutex_t *mu;
    fci_cond_t  *cv;
    bool         ready;
} cond_wake_arg_t;

static void cond_wake_thread(void *arg) {
    cond_wake_arg_t *a = (cond_wake_arg_t *)arg;
    fci_sleep_ms(20U);
    fci_mutex_lock(a->mu);
    a->ready = true;
    fci_cond_signal(a->cv);
    fci_mutex_unlock(a->mu);
}

static void test_perf_bottlenecks_dag_cond_and_remote_pool(void) {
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

static void test_arch_security_hardening_all_five(void) {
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

static void test_compiler_exact_deps_kbuild_and_cow(void) {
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

#if !defined(FCI_OS_WINDOWS)
/* Issue #216: FIFOs/sockets/devices must be rejected promptly by hashing and
 * copy instead of blocking on open or streaming forever. */
static void test_posix_nonregular_file_guard(void) {
    char root[FCI_MAX_PATH], fifo[FCI_MAX_PATH], dst[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_nonreg_%llu",
                   (unsigned long long)fci_now_ns());
    if (fci_mkdir_p(root, NULL) != FCI_OK) {
        return;
    }
    if (fci_path_join(fifo, sizeof(fifo), root, "pipe") != FCI_OK ||
        fci_path_join(dst, sizeof(dst), root, "copy.out") != FCI_OK) {
        (void)fci_remove_tree(root, NULL);
        return;
    }
    if (mkfifo(fifo, 0600) != 0) {
        (void)fci_remove_tree(root, NULL);
        return; /* mkfifo unavailable on this filesystem/platform */
    }

    fci_err_t err;
    fci_err_clear(&err);
    fci_digest_t dig;
    memset(&dig, 0, sizeof(dig));
    uint64_t t0 = fci_now_ns();
    fci_status_t hst = fci_blake3_file(fifo, &dig, NULL, &err);
    uint64_t hel = fci_now_ns() - t0;

    fci_err_clear(&err);
    t0 = fci_now_ns();
    fci_status_t cst = fci_copy_file(fifo, dst, &err);
    uint64_t cel = fci_now_ns() - t0;
    bool dst_exists = fci_file_exists(dst);

    /* read_file_meta already rejected non-regular files; keep that behavior. */
    uint8_t *buf = NULL;
    size_t   blen = 0U;
    fci_err_clear(&err);
    fci_status_t rst = fci_read_file_meta(fifo, 4096U, &buf, &blen, NULL, &err);
    free(buf);

    (void)unlink(fifo);
    (void)fci_remove_tree(root, NULL);

    EXPECT_TRUE(hst == FCI_ERR_INVAL || hst == FCI_ERR_NOTFOUND);
    EXPECT_TRUE(hel < 2000000000ULL);
    EXPECT_TRUE(cst == FCI_ERR_INVAL || cst == FCI_ERR_NOTFOUND);
    EXPECT_TRUE(cel < 2000000000ULL);
    EXPECT_TRUE(!dst_exists);
    EXPECT_TRUE(rst == FCI_ERR_INVAL || rst == FCI_ERR_NOTFOUND || rst == FCI_ERR_IO);
}

typedef struct {
    const char   *path;
    fci_mutex_t  *mu;
    int           acquired;
} test_file_lock_arg_t;

static void test_file_lock_worker(void *arg) {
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

/* Issue #216: flock-based locks serialize threads in the same process and
 * survive closing an unrelated descriptor to the same lock path. */
static void test_posix_file_lock_serializes_threads(void) {
    char root[FCI_MAX_PATH], lock_path[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_flock_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lock_path, sizeof(lock_path), root, "probe.lock"), FCI_OK);

    fci_file_lock_t first;
    memset(&first, 0, sizeof(first));
    bool got_first = fci_file_lock_acquire(lock_path, &first);
    bool unrelated_ok = false;
    if (got_first) {
        int other = open(lock_path, O_RDONLY | O_CLOEXEC);
        if (other >= 0) {
            (void)close(other);
            unrelated_ok = true;
        }
    }

    fci_mutex_t *mu = fci_mutex_create();
    test_file_lock_arg_t arg;
    memset(&arg, 0, sizeof(arg));
    arg.path = lock_path;
    arg.mu   = mu;
    fci_thread_t *th = NULL;
    if (got_first && mu != NULL) {
        th = fci_thread_create(test_file_lock_worker, &arg);
    }

    bool early_acquired = false;
    if (th != NULL) {
        test_sleep_ms(150U);
        fci_mutex_lock(mu);
        early_acquired = arg.acquired != 0;
        fci_mutex_unlock(mu);
    }
    if (got_first) {
        fci_file_lock_release(&first);
    }
    bool worker_acquired = false;
    if (th != NULL) {
        fci_thread_join(th);
        fci_mutex_lock(mu);
        worker_acquired = arg.acquired != 0;
        fci_mutex_unlock(mu);
    }
    if (mu != NULL) {
        fci_mutex_destroy(mu);
    }
    (void)fci_remove_file(lock_path);
    (void)fci_remove_tree(root, NULL);

    EXPECT_TRUE(got_first);
    EXPECT_TRUE(unrelated_ok);
    EXPECT_TRUE(th != NULL);
    EXPECT_TRUE(!early_acquired);
    EXPECT_TRUE(worker_acquired);
}

/* Issue #216: if fdopen fails after O_CREAT|O_EXCL, do not leak the file. */
static void test_posix_fopen_exclusive_fdopen_failure_cleanup(void) {
    char root[FCI_MAX_PATH], path[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_excl_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(path, sizeof(path), root, "exclusive.tmp"), FCI_OK);

    FILE *fp = fci_fopen_exclusive(path, "invalid-mode", 0644U, false);
    bool exists = fci_file_exists(path);
    if (fp != NULL) {
        (void)fclose(fp);
    }
    (void)fci_remove_file(path);
    (void)fci_remove_tree(root, NULL);

    EXPECT_TRUE(fp == NULL);
    EXPECT_TRUE(!exists);
}

/* Issue #228 (CodeQL alert 879): remove_tree must operate relative to opened
 * directory descriptors and never follow symlinks or escape the tree. */
static void test_posix_remove_tree_symlink_safety(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], ext[FCI_MAX_PATH];
    char ext_sub[FCI_MAX_PATH], ext_file[FCI_MAX_PATH], ext_link_target[FCI_MAX_PATH];
    char child_dir[FCI_MAX_PATH], child_sub[FCI_MAX_PATH], child_file[FCI_MAX_PATH];
    char link_dir[FCI_MAX_PATH], link_file[FCI_MAX_PATH], root_link[FCI_MAX_PATH];
    char missing[FCI_MAX_PATH];
    char abs_ext[FCI_MAX_PATH];
    bool have_cwd = getcwd(cwd, sizeof(cwd)) != NULL;
    EXPECT_TRUE(have_cwd);

    uint64_t stamp = (uint64_t)fci_now_ns();
    (void)snprintf(root, sizeof(root), ".fastci_t_rmtree_%llu", (unsigned long long)stamp);
    (void)snprintf(ext, sizeof(ext), ".fastci_t_rmtree_ext_%llu", (unsigned long long)stamp);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(ext, NULL), FCI_OK);

    EXPECT_EQ_U64(fci_path_join(ext_file, sizeof(ext_file), ext, "sentinel"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(ext_file, "keep-me", 7U, 0644U, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ext_sub, sizeof(ext_sub), ext, "sub"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(ext_sub, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ext_link_target, sizeof(ext_link_target), ext_sub, "keep"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(ext_link_target, "still-here", 10U, 0644U, NULL), FCI_OK);

    /* Nested real directory to remove, plus symlinks to external directory/file
     * stored inside it (targets are absolute so a following bug would escape). */
    EXPECT_EQ_U64(fci_path_join(child_dir, sizeof(child_dir), root, "dir"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(child_sub, sizeof(child_sub), child_dir, "nested"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(child_sub, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(child_file, sizeof(child_file), child_sub, "data.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(child_file, "payload", 7U, 0644U, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(abs_ext, sizeof(abs_ext), cwd, ext), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(link_dir, sizeof(link_dir), child_dir, "outlink"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(link_file, sizeof(link_file), child_dir, "filelink"), FCI_OK);
    EXPECT_TRUE(symlink(abs_ext, link_dir) == 0);
    EXPECT_TRUE(symlink(ext_file, link_file) == 0);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_remove_tree(root, &err), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(root));
    EXPECT_TRUE(fci_is_dir(ext));
    EXPECT_TRUE(fci_file_exists(ext_file));
    EXPECT_TRUE(fci_is_dir(ext_sub));
    EXPECT_TRUE(fci_file_exists(ext_link_target));
    uint8_t *buf = NULL;
    size_t blen = 0U;
    EXPECT_EQ_U64(fci_read_file(ext_file, 64U, &buf, &blen, NULL), FCI_OK);
    EXPECT_EQ_U64(blen, 7U);
    EXPECT_TRUE(buf != NULL && memcmp(buf, "keep-me", 7U) == 0);
    free(buf);

    /* A root argument that is itself a symlink to a directory must remove only
     * the link, never the target directory or its contents. */
    (void)snprintf(root_link, sizeof(root_link), ".fastci_t_rmtree_link_%llu",
                   (unsigned long long)stamp);
    EXPECT_TRUE(symlink(abs_ext, root_link) == 0);
    EXPECT_EQ_U64(fci_remove_tree(root_link, &err), FCI_OK);
    struct stat lst;
    EXPECT_TRUE(lstat(root_link, &lst) != 0 && errno == ENOENT);
    EXPECT_TRUE(fci_file_exists(ext_file));
    EXPECT_TRUE(fci_file_exists(ext_link_target));

    /* Missing paths are a successful no-op. */
    EXPECT_EQ_U64(fci_path_join(missing, sizeof(missing), root, "never-existed"), FCI_OK);
    EXPECT_EQ_U64(fci_remove_tree(missing, &err), FCI_OK);

    (void)fci_remove_tree(ext, NULL);
}
#endif

/* ---- Issue #224: native Prometheus & OpenTelemetry-friendly metrics export ---- */
static JsonValue *metrics_test_obj(JsonValue *obj, const char *key) {
    JsonValue *v = NULL;
    if (obj == NULL || json_obj_get(obj, key, &v) != JSON_OK) return NULL;
    return v;
}

static bool metrics_test_json_string_eq(JsonValue *v, const char *expect) {
    const char *s = NULL;
    uint32_t    slen = 0U;
    if (v == NULL || json_get_string(v, &s, &slen) != JSON_OK) return false;
    size_t elen = strlen(expect);
    return (size_t)slen == elen && memcmp(s, expect, elen) == 0;
}

static JsonValue *metrics_test_find_metric(JsonValue *metrics, const char *name) {
    uint32_t count = 0U;
    if (metrics == NULL || json_get_arr_len(metrics, &count) != JSON_OK) return NULL;
    for (uint32_t i = 0U; i < count; ++i) {
        JsonValue *m = NULL;
        if (json_arr_get(metrics, i, &m) != JSON_OK) continue;
        if (metrics_test_json_string_eq(metrics_test_obj(m, "name"), name)) return m;
    }
    return NULL;
}

static bool metrics_test_otel_as_int(JsonValue *metric, bool gauge, const char *expect) {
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

static bool metrics_test_otel_unit(JsonValue *metric, const char *expect) {
    return metric != NULL && metrics_test_json_string_eq(metrics_test_obj(metric, "unit"), expect);
}

static bool metrics_test_otel_attr(JsonValue *attrs, const char *key, const char *expect) {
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

#if defined(FASTCI_TEST_BIN)
static void metrics_test_prom_escape(const char *s, char *out, size_t cap) {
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

static bool metrics_test_prom_line(const char *text, const char *name,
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

static bool metrics_test_run_cli(const char *const *argv, size_t argc,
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
#endif /* FASTCI_TEST_BIN */

static void test_metrics_native_export_render(void) {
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

static void test_metrics_cli_export(void) {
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

/* ---- Pluggable remote cache backends (#221): mock Redis/S3 servers and tests ---- */
enum {
    TEST_RB_READER_BUF = 16384,
    TEST_RB_MAX_KV     = 32,
    TEST_RB_MAX_OBJ    = 32,
    TEST_RB_MAX_LOG    = 256
};

typedef struct {
    fci_sock_t s;
    uint8_t    buf[TEST_RB_READER_BUF];
    size_t     pos;
    size_t     len;
    uint64_t   deadline_ns;
} test_rb_reader_t;

static bool test_rb_reader_fill(test_rb_reader_t *r) {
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

static bool test_rb_reader_line(test_rb_reader_t *r, char *line, size_t cap, size_t *len_out) {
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

static bool test_rb_reader_exact(test_rb_reader_t *r, uint8_t *out, size_t n) {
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

static bool test_rb_send(fci_sock_t s, const void *data, size_t len) {
    if (len == 0U) return true;
    uint64_t deadline = fci_now_ns() + 3000ULL * 1000000ULL;
    return fci_sock_send_all_deadline(s, (const uint8_t *)data, len, deadline) == FCI_NET_IO_OK;
}

static fci_sock_t test_rb_accept(fci_sock_t listen_fd, volatile int *stop_flag) {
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

static bool test_rb_listener_open(fci_sock_t *fd_out, uint16_t *port_out) {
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

static size_t test_rb_fill_payload(uint8_t *buf, size_t len, uint32_t seed) {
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

/* ---- Mock Redis RESP2 server ---- */
typedef struct {
    char     key[512];
    uint8_t *data;
    size_t   len;
    bool     used;
} test_rb_kv_t;

typedef struct {
    fci_sock_t   listen_sock;
    volatile int stop;
    volatile int ready;
    char         require_user[64];
    char         require_pass[64];
    bool         require_auth;
    char         expected_prefix[128];
    volatile int error_mode;
    volatile int hang_once;
    volatile int oversize_once;
    uint64_t     oversize_len;
    volatile int connections;
    volatile int auths;
    volatile int auth_failures;
    volatile int pings;
    volatile int gets;
    volatile int sets;
    volatile int exists_cmds;
    volatile int del_cmds;
    volatile int bad_prefix;
    volatile int server_errors;
    volatile int key_count;
    char         keys[64][512];
    test_rb_kv_t kv[TEST_RB_MAX_KV];
} test_rb_redis_t;

static void test_rb_redis_log_key(test_rb_redis_t *srv, const char *key, size_t klen) {
    int idx = srv->key_count;
    if (idx < 0 || idx >= 64) return;
    size_t copy = (klen < sizeof(srv->keys[0]) - 1U) ? klen : (sizeof(srv->keys[0]) - 1U);
    memcpy(srv->keys[idx], key, copy);
    srv->keys[idx][copy] = '\0';
    srv->key_count = idx + 1;
}

static bool test_rb_redis_prefix_ok(test_rb_redis_t *srv, const char *key, size_t klen) {
    if (srv->expected_prefix[0] == '\0') return true;
    size_t plen = strlen(srv->expected_prefix);
    return klen > plen && memcmp(key, srv->expected_prefix, plen) == 0 && key[plen] == '/';
}

static int test_rb_redis_find(test_rb_redis_t *srv, const char *key, size_t klen) {
    for (int i = 0; i < TEST_RB_MAX_KV; ++i) {
        if (srv->kv[i].used && strlen(srv->kv[i].key) == klen &&
            memcmp(srv->kv[i].key, key, klen) == 0) {
            return i;
        }
    }
    return -1;
}

static bool test_rb_redis_store(test_rb_redis_t *srv, const char *key, size_t klen,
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

static bool test_rb_redis_del(test_rb_redis_t *srv, const char *key, size_t klen) {
    int idx = test_rb_redis_find(srv, key, klen);
    if (idx < 0) return false;
    free(srv->kv[idx].data);
    srv->kv[idx].data = NULL;
    srv->kv[idx].len  = 0U;
    srv->kv[idx].used = false;
    srv->kv[idx].key[0] = '\0';
    return true;
}

static void test_rb_redis_reply_bulk(fci_sock_t s, const uint8_t *data, size_t len) {
    char hdr[64];
    int  n = snprintf(hdr, sizeof(hdr), "$%llu\r\n", (unsigned long long)len);
    if (n <= 0 || (size_t)n >= sizeof(hdr)) return;
    (void)test_rb_send(s, hdr, (size_t)n);
    if (len > 0U) (void)test_rb_send(s, data, len);
    (void)test_rb_send(s, "\r\n", 2U);
}

static bool test_rb_redis_read_cmd(test_rb_reader_t *r, char **args, size_t *lens,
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

static void test_rb_redis_thread(void *arg) {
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
                    (void)test_rb_send(c, "-WRONGPASS invalid username-password pair\r\n", 47U);
                }
            } else if (!authed) {
                (void)test_rb_send(c, "-NOAUTH Authentication required.\r\n", 35U);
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

static void test_remote_backend_redis_mock(void) {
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

/* ---- Mock S3-compatible HTTP gateway ---- */
static void test_rb_copy_str(char *dst, size_t cap, const char *src) {
    if (cap == 0U) return;
    size_t n = (src != NULL) ? strlen(src) : 0U;
    if (n >= cap) n = cap - 1U;
    if (n > 0U) memcpy(dst, src, n);
    dst[n] = '\0';
}

typedef struct {
    bool     used;
    char     path[512];
    uint8_t *data;
    size_t   len;
    char     blake3[65];
    char     mac[65];
} test_rb_s3_obj_t;

typedef struct {
    char method[16];
    char path[512];
    char auth[256];
    char blake3[65];
    char mac[65];
    int  status;
} test_rb_s3_req_t;

typedef struct {
    fci_sock_t   listen_sock;
    volatile int stop;
    volatile int ready;
    char         require_token[128];
    volatile int error_status;
    volatile int hang_once;
    volatile int oversize_header_once;
    volatile int oversize_stream_once;
    uint64_t     oversize_len;
    volatile int requests;
    volatile int gets;
    volatile int puts;
    volatile int heads;
    volatile int deletes;
    volatile int auth_failures;
    volatile int missing;
    volatile int log_count;
    test_rb_s3_req_t log[64];
    test_rb_s3_obj_t objs[TEST_RB_MAX_OBJ];
} test_rb_s3_t;

static int test_rb_s3_log(test_rb_s3_t *srv, const char *method, const char *path,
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

static void test_rb_s3_set_status(test_rb_s3_t *srv, int idx, int status) {
    if (idx >= 0 && idx < srv->log_count) srv->log[idx].status = status;
}

static int test_rb_s3_find(test_rb_s3_t *srv, const char *path) {
    for (int i = 0; i < TEST_RB_MAX_OBJ; ++i) {
        if (srv->objs[i].used && strcmp(srv->objs[i].path, path) == 0) return i;
    }
    return -1;
}

static bool test_rb_s3_store(test_rb_s3_t *srv, const char *path, const uint8_t *data,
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

static bool test_rb_s3_del(test_rb_s3_t *srv, const char *path) {
    int idx = test_rb_s3_find(srv, path);
    if (idx < 0) return false;
    free(srv->objs[idx].data);
    srv->objs[idx].data = NULL;
    srv->objs[idx].len  = 0U;
    srv->objs[idx].used = false;
    srv->objs[idx].path[0] = '\0';
    return true;
}

static bool test_rb_s3_is_bucket_path(const char *path) {
    if (path[0] != '/' || path[1] == '\0') return false;
    size_t slashes = 0U;
    for (const char *p = path; *p != '\0'; ++p) {
        if (*p == '/') slashes++;
    }
    return slashes == 1U;
}

static void test_rb_s3_respond(fci_sock_t c, int status, const char *reason,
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

static void test_rb_s3_handle(test_rb_s3_t *srv, fci_sock_t c) {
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

static void test_rb_s3_thread(void *arg) {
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

static void test_remote_backend_s3_mock(void) {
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

/* ---- Registry dispatch and URL/config validation ---- */
static bool test_rb_cas_open_fails(const char *url, const char *needle) {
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

static void test_remote_backend_registry_and_url_validation(void) {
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

int main(int argc, char **argv) {
    if (argc == 3 && strcmp(argv[1], "--proc-echo-tag") == 0) {
        (void)printf("%s\n", argv[2]);
        (void)fflush(stdout);
        return 0;
    }
    if (argc == 4 && strcmp(argv[1], "--proc-wait-file") == 0) {
        (void)fci_write_file_atomic(argv[2], "1", 1U, 0644U, NULL);
        for (unsigned i = 0U; i < 12000U && !fci_file_exists(argv[3]); ++i) {
            test_sleep_ms(5U);
        }
        (void)printf("slow\n");
        (void)fflush(stdout);
        return 0;
    }
#if !defined(FCI_OS_WINDOWS)
    if (argc == 3 && strcmp(argv[1], "--proc-pgrp-file") == 0) {
        char buf[128];
        int  n = snprintf(buf, sizeof(buf), "%ld %ld\n",
                          (long)getpid(), (long)getpgrp());
        if (n <= 0 || (size_t)n >= sizeof(buf)) return 1;
        if (fci_write_file_atomic(argv[2], buf, (size_t)n, 0644U, NULL) != FCI_OK) return 1;
        return 0;
    }
#endif
    if (argc == 4 && strcmp(argv[1], "--atomic-writer") == 0) {
        size_t len = strlen(argv[3]);
        for (unsigned i = 0U; i < 200U; ++i) {
            if (fci_write_file_atomic(argv[2], argv[3], len, 0644U, NULL) != FCI_OK) {
                return 1;
            }
        }
        return 0;
    }
    if (argc == 6 && strcmp(argv[1], "--statcache-flush") == 0) {
        fci_statcache_t *sc = fci_statcache_open(argv[2]);
        if (sc == NULL) {
            return 1;
        }
        fci_digest_t dig;
        bool hit = false;
        if (fci_statcache_hash_file(sc, argv[3], &dig, NULL, &hit, NULL) != FCI_OK) {
            fci_statcache_close(sc);
            return 1;
        }
        if (fci_write_file_atomic(argv[5], "1", 1U, 0644U, NULL) != FCI_OK) {
            fci_statcache_close(sc);
            return 1;
        }
        for (unsigned i = 0U; i < 2000U && !fci_file_exists(argv[4]); ++i) {
            test_sleep_ms(5U);
        }
        int rc = (fci_statcache_flush(sc, NULL) == FCI_OK) ? 0 : 1;
        fci_statcache_close(sc);
        return rc;
    }
    if (argc == 6 && strcmp(argv[1], "--remote-action-worker") == 0) {
        const char *url  = argv[2];
        const char *root = argv[3];
        unsigned    id   = (unsigned)strtoul(argv[4], NULL, 10);
        unsigned    iters = (unsigned)strtoul(argv[5], NULL, 10);
        fci_err_t   err;
        fci_err_clear(&err);
        fci_remote_cas_opts_t ropts;
        memset(&ropts, 0, sizeof(ropts));
        ropts.url        = url;
        ropts.timeout_ms = 10000U;
        fci_remote_cas_t *rc = fci_remote_cas_open(&ropts, &err);
        if (rc == NULL) {
            return 1;
        }
        const size_t bsz = 150U * 1024U;
        uint8_t *buf = (uint8_t *)malloc(bsz);
        if (buf == NULL) {
            fci_remote_cas_close(rc);
            return 1;
        }
        unsigned hits = 0U, misses = 0U;
        bool     ok   = true;
        for (unsigned i = 0U; i < iters && ok; ++i) {
            char ws[FCI_MAX_PATH], ws2[FCI_MAX_PATH], src[FCI_MAX_PATH], dst[FCI_MAX_PATH];
            char out1[FCI_MAX_PATH], out2[FCI_MAX_PATH], nm[64], ktxt[64];
            (void)snprintf(nm, sizeof(nm), "aws_%u_%u", id, i);
            if (fci_path_join(ws, sizeof(ws), root, nm) != FCI_OK) { ok = false; break; }
            (void)snprintf(nm, sizeof(nm), "aws2_%u_%u", id, i);
            if (fci_path_join(ws2, sizeof(ws2), root, nm) != FCI_OK) { ok = false; break; }
            (void)snprintf(nm, sizeof(nm), "asrc_%u_%u", id, i);
            if (fci_path_join(src, sizeof(src), root, nm) != FCI_OK) { ok = false; break; }
            (void)snprintf(nm, sizeof(nm), "adst_%u_%u", id, i);
            if (fci_path_join(dst, sizeof(dst), root, nm) != FCI_OK) { ok = false; break; }
            if (fci_path_join(out1, sizeof(out1), ws, "out.bin") != FCI_OK) { ok = false; break; }
            if (fci_path_join(out2, sizeof(out2), ws2, "out.bin") != FCI_OK) { ok = false; break; }
            if (fci_mkdir_p(ws, &err) != FCI_OK) { ok = false; break; }
            if (fci_mkdir_p(ws2, &err) != FCI_OK) { ok = false; break; }

            uint32_t state = id * 2654435761U + i * 40503U + 1U;
            for (size_t j = 0U; j < bsz; ++j) {
                state ^= state << 13U;
                state ^= state >> 17U;
                state ^= state << 5U;
                buf[j] = (uint8_t)(state & 0xFFU);
            }
            if (fci_write_file_atomic(out1, buf, bsz, 0644U, &err) != FCI_OK) { ok = false; break; }

            (void)snprintf(ktxt, sizeof(ktxt), "remote-action-%u-%u", id, i);
            fci_digest_t key;
            fci_blake3(ktxt, strlen(ktxt), &key);
            fci_cas_t cas_src, cas_dst;
            if (fci_cas_open(&cas_src, src, 1U, &err) != FCI_OK ||
                fci_cas_open(&cas_dst, dst, 1U, &err) != FCI_OK) {
                ok = false;
                break;
            }
            const char *outs[1] = {"out.bin"};
            if (fci_cas_put(&cas_src, &key, "job", ws, outs, 1U, 0, 1ULL,
                            "", 0U, "", 0U, NULL, &err) != FCI_OK) {
                ok = false;
                break;
            }
            fci_remote_cas_push_action(rc, &cas_src, &key);
            bool hit = false;
            if (fci_remote_cas_fetch_action(rc, &cas_dst, &key, &hit) != FCI_OK) {
                ok = false;
                break;
            }
            if (hit) {
                fci_cas_restore_t rest;
                if (fci_cas_get(&cas_dst, &key, ws2, &rest, &err) != FCI_OK || !rest.hit) {
                    fci_cas_restore_free(&rest);
                    ok = false;
                    break;
                }
                fci_cas_restore_free(&rest);
                uint8_t *got = NULL;
                size_t   glen = 0U;
                if (fci_read_file(out2, bsz + 1U, &got, &glen, &err) != FCI_OK ||
                    got == NULL || glen != bsz || memcmp(got, buf, bsz) != 0) {
                    free(got);
                    ok = false;
                    break;
                }
                free(got);
                hits++;
            } else {
                misses++;
            }
        }
        free(buf);
        fci_remote_cas_stats_t st;
        fci_remote_cas_stats(rc, &st);
        if (st.errors != 0U) {
            ok = false;
        }
        char result[128];
        int  rn = snprintf(result, sizeof(result), "%u %u %u", hits, misses,
                           (unsigned)st.errors);
        char rpath[FCI_MAX_PATH], rname[64];
        (void)snprintf(rname, sizeof(rname), "result_%u.txt", id);
        if (fci_path_join(rpath, sizeof(rpath), root, rname) != FCI_OK) { ok = false; }
        if (rn > 0 && (size_t)rn < sizeof(result)) {
            (void)fci_write_file_atomic(rpath, result, (size_t)rn, 0644U, NULL);
        }
        fci_remote_cas_close(rc);
        return ok ? 0 : 1;
    }
    if (argc > 0 && argv[0] != NULL) {
        (void)snprintf(g_test_self, sizeof(g_test_self), "%s", argv[0]);
    }
    g_test_filter = getenv("FASTCI_TEST_FILTER");
    if (g_test_filter != NULL && g_test_filter[0] == '\0') {
        g_test_filter = NULL;
    }

    printf("Running FastCi %s test suite (%s | %s | ASM=%s)\n",
           FCI_VERSION_STR, fci_os_host_name(),
           FCI_IS_FILC ? "Fil-C" : "Native",
           FCI_HAS_ASM_KERNELS ? "on" : "off");

    RUN_TEST(test_blake3_vectors);
    RUN_TEST(test_blake3_unaligned_input);
    RUN_TEST(test_asm_differential_kernels);
    RUN_TEST(test_arena_and_safety);
    RUN_TEST(test_manifest_and_dag);
    RUN_TEST(test_manifest_expansion_limits);
    RUN_TEST(test_manifest_canonical_output_overlap);
    RUN_TEST(test_manifest_many_outputs_overlap);
    RUN_TEST(test_dep_scanner);
    RUN_TEST(test_dep_scan_relative_base);
    RUN_TEST(test_dep_scan_msvc_includer_dirs);
    RUN_TEST(test_dep_scan_msvc_includer_dirs_per_chain);
    RUN_TEST(test_dep_scan_digraph_trigraph_directives);
    RUN_TEST(test_dep_scan_incbin_variants);
    RUN_TEST(test_cas_roundtrip_and_gc);
    RUN_TEST(test_read_file_meta_matches_stat);
    RUN_TEST(test_cas_concurrent_same_key);
    RUN_TEST(test_e2e_parallel_dag_and_cache);
    RUN_TEST(test_ccache_wrapper);
    RUN_TEST(test_implicit_object_output_cached);
    RUN_TEST(test_implicit_depfile_cached);
    RUN_TEST(test_compiler_parity);
    RUN_TEST(test_time_macro_header_not_cached);
    RUN_TEST(test_time_macro_from_define_not_cached);
    RUN_TEST(test_ccache_mj_side_output);
    RUN_TEST(test_preprocessed_computed_include_cache);
    RUN_TEST(test_link_cache);
    RUN_TEST(test_link_cache_linker_arg_inputs);
    RUN_TEST(test_link_cache_env_key);
#if defined(FCI_OS_WINDOWS) && !defined(_MSC_VER)
    RUN_TEST(test_link_cache_mingw_dll_implib);
#endif
    RUN_TEST(test_link_cache_library);
    RUN_TEST(test_link_cache_ld_script);
    RUN_TEST(test_link_cache_thin_archive);
    RUN_TEST(test_link_filelist_not_cached);
    RUN_TEST(test_link_sanitizer_not_cached);
    RUN_TEST(test_link_script_attached_not_cached);
    RUN_TEST(test_link_implicit_startfile_not_stale);
    RUN_TEST(test_implicit_gch_not_stale);
    RUN_TEST(test_link_fuse_ld_not_stale);
    RUN_TEST(test_framework_include_resolution);
    RUN_TEST(test_framework_include_cache);
    RUN_TEST(test_specs_file_change_not_cached);
    RUN_TEST(test_profile_use_flag_not_cached);
    RUN_TEST(test_msvc_import_not_cached);
    RUN_TEST(test_wrapper_flag_not_cached);
    RUN_TEST(test_default_cc1_identity_not_stale);
    RUN_TEST(test_xclang_file_flag_not_cached);
    RUN_TEST(test_prefix_include_flags_not_cached);
    RUN_TEST(test_cxx_isystem_not_cached);
    RUN_TEST(test_asm_relative_include_not_stale);
    RUN_TEST(test_link_cache_default_library_dir);
    RUN_TEST(test_wp_include_not_cached);
    RUN_TEST(test_preprocessed_asm_include_not_stale);
    RUN_TEST(test_inline_asm_file_directive_not_cached);
    RUN_TEST(test_has_include_not_stale);
    RUN_TEST(test_embed_file_not_stale);
    RUN_TEST(test_implicit_system_include_not_stale);
    RUN_TEST(test_msvc_side_output_flags_not_cached);
    RUN_TEST(test_source_path_spelling_not_stale);
    RUN_TEST(test_debug_info_cwd_not_stale);
    RUN_TEST(test_asm_listing_not_cached);
    RUN_TEST(test_cpp_modules_not_cached);
    RUN_TEST(test_toolchain_prefix_not_stale);
    RUN_TEST(test_statcache_and_fast_io);
    RUN_TEST(test_statcache_reject_malformed_framing);
    RUN_TEST(test_windows_long_cache_path);
    RUN_TEST(test_cross_process_cache_gc_stress);
    RUN_TEST(test_compile_cache_cross_process_gc);
    RUN_TEST(test_compile_cache_missing_blob);
    RUN_TEST(test_link_cache_cross_process_gc);
    RUN_TEST(test_link_cache_missing_blob);
#if defined(_MSC_VER)
    RUN_TEST(test_msvc_link_cache_direct);
    RUN_TEST(test_msvc_cl_link_mode_cached);
    RUN_TEST(test_msvc_link_cache_dll_implib);
    RUN_TEST(test_msvc_link_cache_drectve_defaultlib);
    RUN_TEST(test_msvc_link_cache_libpath_and_lib_env);
    RUN_TEST(test_msvc_link_cache_response_file);
    RUN_TEST(test_msvc_link_cache_side_outputs);
    RUN_TEST(test_msvc_link_cache_fallback_not_stale);
    RUN_TEST(test_msvc_link_cache_bigobj);
    RUN_TEST(test_msvc_pdb_side_output_passthrough);
    RUN_TEST(test_msvc_fd_without_zi_cached);
    RUN_TEST(test_msvc_fo_directory_cached);
#endif
    RUN_TEST(test_scheduler_statcache_mtime_preserved);
    RUN_TEST(test_action_store_error_does_not_fail_job);
    RUN_TEST(test_stats_log_rollover);
    RUN_TEST(test_statcache_flush_merge);
    RUN_TEST(test_statcache_concurrent_flush);
    RUN_TEST(test_statcache_cross_process_flush);
    RUN_TEST(test_atomic_write_cross_process);
    RUN_TEST(test_multilang_dep_scanner);
    RUN_TEST(test_rust_multiline_dep_tokens);
    RUN_TEST(test_direct_spawn_and_statcache_sched);
#if defined(FCI_OS_WINDOWS)
    RUN_TEST(test_windows_child_path_resolution);
    RUN_TEST(test_windows_remove_tree_retries_transient_locks);
    RUN_TEST(test_windows_utf8_paths);
    RUN_TEST(test_windows_non_ansi_cache_path_rejected);
    RUN_TEST(test_windows_relative_path_with_long_cwd);
#endif
    RUN_TEST(test_job_timeout_background_children);
#if !defined(FCI_OS_WINDOWS)
    RUN_TEST(test_posix_proc_spawn_errors);
    RUN_TEST(test_posix_proc_sigchld_ignored);
    RUN_TEST(test_posix_proc_inherit_stdio_pgrp);
    RUN_TEST(test_posix_nonregular_file_guard);
    RUN_TEST(test_posix_file_lock_serializes_threads);
    RUN_TEST(test_posix_fopen_exclusive_fdopen_failure_cleanup);
    RUN_TEST(test_posix_remove_tree_symlink_safety);
#endif
    RUN_TEST(test_multilang_wrap_cache);
    RUN_TEST(test_statcache_v2_tamper_and_critical_inputs);
    RUN_TEST(test_statcache_recent_fast_guards);
    RUN_TEST(test_remote_cas_file_backend);
    RUN_TEST(test_remote_cas_blob_integrity_and_parallel);
    RUN_TEST(test_remote_cas_http_server_and_integrity);
    RUN_TEST(test_ccache_rsp_and_toolchain_fingerprint);
    RUN_TEST(test_remote_cas_mt_keepalive_and_ping);
    RUN_TEST(test_remote_cas_prune_preserves_staging);
    RUN_TEST(test_remote_cas_concurrent_put_prune_stress);
    RUN_TEST(test_remote_cas_http_framing_storm);
    RUN_TEST(test_remote_cas_action_prune_stress);
    RUN_TEST(test_remote_cas_file_limits);
    RUN_TEST(test_remote_cas_http_slowloris_deadline);
    RUN_TEST(test_remote_cas_client_io_deadlines);
#if defined(FCI_OS_WINDOWS)
    RUN_TEST(test_remote_cas_long_storage_path);
#endif
    RUN_TEST(test_remote_cas_http_concurrent_consistency);
    RUN_TEST(test_globs_exclusions_and_toolchain_cmd);
    RUN_TEST(test_security_route_and_exclusion_guards);
    RUN_TEST(test_blake3_hash4_and_multichunk);
    RUN_TEST(test_os_cas_blob_mem_and_depscan_statcache);
    RUN_TEST(test_remote_cas_http_framing_security);
    RUN_TEST(test_env_include_paths_depscan_and_ccache);
    RUN_TEST(test_dependencies_output_not_cached);
    RUN_TEST(test_locale_env_cache_key);
    RUN_TEST(test_clang_config_env_not_cached);
    RUN_TEST(test_deployment_target_env_cache_key);
    RUN_TEST(test_ccache_header_map_not_cached);
    RUN_TEST(test_ccache_msvc_show_includes_localized);
    RUN_TEST(test_launcher_runs_msvc_linkers);
    RUN_TEST(test_ccache_unmodeled_file_flags_not_cached);
    RUN_TEST(test_ccache_input_modified_during_compile_not_cached);
    RUN_TEST(test_ccache_clock_skew_not_false_positive);
#if defined(_MSC_VER)
    RUN_TEST(test_ccache_msvc_includer_dir_header_change);
    RUN_TEST(test_ccache_clang_cl_embed_change);
#else
    RUN_TEST(test_ccache_record_command_line_output_key);
#endif
    RUN_TEST(test_ccache_dir_change_probe_reuse);
    RUN_TEST(test_msvc_cl_env_not_cached);
    RUN_TEST(test_rust_cargo_env_not_stale);
    RUN_TEST(test_rust_cache_cross_process_gc);
    RUN_TEST(test_rust_cache_missing_blob);
    RUN_TEST(test_cargo_wrapper_cache_hits);
    RUN_TEST(test_long_include_paths_depscan_and_ccache);
    RUN_TEST(test_line_continued_include_depscan_and_ccache);
    RUN_TEST(test_deep_path_normalization_over_256_components);
    RUN_TEST(test_arch_identity_and_native_cpu_guard);
    RUN_TEST(test_dag_inherited_env_cache_invalidation);
    RUN_TEST(test_symlink_and_junction_input_hashing);
    RUN_TEST(test_walk_skips_build_cache_dirs);
    RUN_TEST(test_forced_includes_import_include_next_and_macro_include);
    RUN_TEST(test_statcache_hash_buffer_mt_and_flush_dirty);
#if defined(FCI_OS_WINDOWS)
    RUN_TEST(test_windows_path_long_normalize_and_cas_open);
#endif
    RUN_TEST(test_cas_gc_staging_and_reclaimed_bytes);
    RUN_TEST(test_cas_quarantine_corrupt_archive_and_self_heal);
    RUN_TEST(test_cas_quarantine_corrupt_metadata_and_mismatch);
    RUN_TEST(test_cas_quarantine_explicit_and_idempotent);
    RUN_TEST(test_cas_gc_preserves_quarantine);
    RUN_TEST(test_restore_file_atomic_preserves_hardlink);
    RUN_TEST(test_proc_run_env_path_and_cwd_resolution);
    RUN_TEST(test_dep_scan_asm_transitive_headers);
    RUN_TEST(test_ccache_compile_link_linker_flags_and_pp_cache);
    RUN_TEST(test_remote_cas_token_and_fragmented_ping);
    RUN_TEST(test_cli_json_escape_and_gc_max_mb_overflow);
    RUN_TEST(test_os_pal_edge_cases_audit);
    RUN_TEST(test_dep_scanner_language_forms);
    RUN_TEST(test_dep_scan_issue211_stale_cache_fixes);
    RUN_TEST(test_dep_scan_audit_regressions);
    RUN_TEST(test_ccache_audit_regressions);
    RUN_TEST(test_sched_remote_report_bench_audit);
    RUN_TEST(test_metrics_native_export_render);
    RUN_TEST(test_metrics_cli_export);
    RUN_TEST(test_ccache_remote_cache_hit_and_integrity);
    RUN_TEST(test_proc_clear_env);
    RUN_TEST(test_proc_run_concurrent_no_pipe_leak);
    RUN_TEST(test_remote_cas_blob_integrity_immutability_and_keepalive);
    RUN_TEST(test_audit_regressions_128_core);
    RUN_TEST(test_perf_hotpath_manifest_statcache_and_simd);
    RUN_TEST(test_perf_bottlenecks_dag_cond_and_remote_pool);
    RUN_TEST(test_arch_security_hardening_all_five);
    RUN_TEST(test_compiler_exact_deps_kbuild_and_cow);
    RUN_TEST(test_remote_backend_redis_mock);
    RUN_TEST(test_remote_backend_s3_mock);
    RUN_TEST(test_remote_backend_registry_and_url_validation);

    printf("FastCi tests finished: %d passed, %d failed (peak RSS = %llu KiB)\n",
           g_passed, g_failed, (unsigned long long)fci_os_self_peak_rss_kb());
    return (g_failed == 0) ? 0 : 1;
}
