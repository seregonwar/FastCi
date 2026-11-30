/* FastCi - Built-in performance and memory-footprint benchmark suite.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/bench.h"
#include "fastci/asm_kernels.h"
#include "fastci/cas.h"
#include "fastci/cpu.h"
#include "fastci/hash.h"
#include "fastci/os.h"

#include "json_pal.h"
#include "slz.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static double mbps(uint64_t bytes, uint64_t ns) {
    if (ns == 0) return 0.0;
    return ((double)bytes / (1024.0 * 1024.0)) / ((double)ns / 1e9);
}

fci_status_t fci_bench_run(uint32_t iterations, bool json_output,
                           fci_bench_results_t *out, fci_err_t *err) {
    if (iterations == 0) {
        iterations = 16U;
    }

    const size_t buf_sz = 1024U * 1024U; /* 1 MiB */
    uint8_t *buf = (uint8_t *)malloc(buf_sz);
    if (buf == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM allocating 1 MiB benchmark buffer");
    }

    /* Deterministic pseudo-compressible source-code-like pattern */
    for (size_t i = 0; i < buf_sz; ++i) {
        buf[i] = (uint8_t)('a' + ((i * 31U + (i >> 7U)) % 26U));
        if ((i & 63U) == 63U) {
            buf[i] = '\n';
        }
    }
    buf[buf_sz - 1U] = 0x7FU; /* needle at end for find_byte worst-case scan */

    fci_bench_results_t res;
    memset(&res, 0, sizeof(res));

    /* 1. BLAKE3 (ASM-accelerated vs C reference 7-round compression) */
    uint32_t cv[8]    = {0x6A09E667U, 0xBB67AE85U, 0x3C6EF372U, 0xA54FF53AU,
                         0x510E527FU, 0x9B05688CU, 0x1F83D9ABU, 0x5BE0CD19U};
    uint32_t state[16];
    uint32_t msg[16];
    for (size_t i = 0; i < 16U; ++i) {
        msg[i] = fci_load_le32(buf + i * 4U);
    }

    const uint32_t b3_blocks = iterations * 16384U; /* 16384 * 64B = 1 MiB per iter */
    uint64_t       t0        = fci_now_ns();
    for (uint32_t b = 0; b < b3_blocks; ++b) {
        memcpy(state, cv, sizeof(cv));
        state[8] = cv[0]; state[9] = cv[1]; state[10] = cv[2]; state[11] = cv[3];
        state[12] = b; state[13] = 0; state[14] = 64U; state[15] = 0;
        fci_c_blake3_rounds(state, msg);
        cv[0] ^= state[0];
    }
    uint64_t dt_c = fci_now_ns() - t0;
    res.blake3_c_mbps = mbps((uint64_t)b3_blocks * 64ULL, dt_c);

    t0 = fci_now_ns();
    for (uint32_t b = 0; b < b3_blocks; ++b) {
        memcpy(state, cv, sizeof(cv));
        state[8] = cv[0]; state[9] = cv[1]; state[10] = cv[2]; state[11] = cv[3];
        state[12] = b; state[13] = 0; state[14] = 64U; state[15] = 0;
#if FCI_HAS_ASM_KERNELS
        fci_asm_blake3_rounds(state, msg);
#else
        fci_c_blake3_rounds(state, msg);
#endif
        cv[0] ^= state[0];
    }
    uint64_t dt_asm = fci_now_ns() - t0;
    res.blake3_asm_mbps = mbps((uint64_t)b3_blocks * 64ULL, dt_asm);

    /* 2. CRC32C (HW ASM vs C reference) */
    volatile uint32_t sink32 = 0;
    t0 = fci_now_ns();
    uint32_t crc = 0;
    for (uint32_t it = 0; it < iterations; ++it) {
        crc = fci_c_crc32c(crc, buf, buf_sz);
    }
    dt_c = fci_now_ns() - t0;
    sink32 = crc;
    res.crc32c_c_mbps = mbps((uint64_t)iterations * buf_sz, dt_c);

    t0  = fci_now_ns();
    crc = 0;
    for (uint32_t it = 0; it < iterations; ++it) {
        crc = fci_crc32c_update(crc, buf, buf_sz);
    }
    dt_asm = fci_now_ns() - t0;
    sink32 ^= crc;
    res.crc32c_hw_mbps = mbps((uint64_t)iterations * buf_sz, dt_asm);

    /* 3. Byte scanner (SIMD/SWAR ASM vs C reference) */
    volatile size_t sink_sz = 0;
    t0 = fci_now_ns();
    size_t fpos = 0;
    for (uint32_t it = 0; it < iterations; ++it) {
        fpos += fci_c_find_byte(buf, buf_sz, 0x7FU);
    }
    dt_c = fci_now_ns() - t0;
    sink_sz = fpos;
    res.find_byte_c_mbps = mbps((uint64_t)iterations * buf_sz, dt_c);

    t0   = fci_now_ns();
    fpos = 0;
    for (uint32_t it = 0; it < iterations; ++it) {
        fpos += fci_find_byte(buf, buf_sz, 0x7FU);
    }
    dt_asm = fci_now_ns() - t0;
    sink_sz ^= fpos;
    res.find_byte_asm_mbps = mbps((uint64_t)iterations * buf_sz, dt_asm);

    /* 4. Mix64 (128-bit ASM vs C reference) */
    volatile uint64_t sink64 = 0;
    t0 = fci_now_ns();
    uint64_t mx = 0;
    for (uint32_t it = 0; it < iterations; ++it) {
        mx = fci_c_mix64(buf, buf_sz, mx);
    }
    dt_c = fci_now_ns() - t0;
    sink64 = mx;
    res.mix64_c_mbps = mbps((uint64_t)iterations * buf_sz, dt_c);

    t0 = fci_now_ns();
    mx = 0;
    for (uint32_t it = 0; it < iterations; ++it) {
        mx = fci_mix64(buf, buf_sz, mx);
    }
    dt_asm = fci_now_ns() - t0;
    sink64 ^= mx;
    res.mix64_asm_mbps = mbps((uint64_t)iterations * buf_sz, dt_asm);

    /* 5. sJson manifest parse latency */
    static const char k_sample_json[] =
        "{\"version\":\"1\",\"name\":\"bench\",\"jobs\":["
        "{\"id\":\"a\",\"cmd\":[\"cc\",\"-O2\",\"a.c\"],\"inputs\":[\"src\"],\"outputs\":[\"a.o\"]},"
        "{\"id\":\"b\",\"cmd\":[\"cc\",\"-O2\",\"b.c\"],\"needs\":[\"a\"],\"outputs\":[\"b.o\"]},"
        "{\"id\":\"link\",\"cmd\":[\"cc\",\"a.o\",\"b.o\",\"-o\",\"app\"],\"needs\":[\"b\"]}"
        "]}";
    JsonArena *ja = json_arena_create(NULL, 16U * 1024U);
    if (ja != NULL) {
        uint32_t parse_iters = iterations * 100U;
        t0 = fci_now_ns();
        for (uint32_t it = 0; it < parse_iters; ++it) {
            json_arena_reset(ja);
            JsonError je = JSON_OK;
            JsonValue *rv = json_parse(ja, k_sample_json, sizeof(k_sample_json) - 1U, &je);
            if (rv != NULL) {
                sink32 ^= (uint32_t)rv->type;
            }
        }
        uint64_t dt_json = fci_now_ns() - t0;
        res.sjson_parse_us = ((double)dt_json / 1e3) / (double)parse_iters;
        json_arena_destroy(ja);
    }

    /* 6. slibz (.slz LZ4) pack & unpack throughput on 1 MiB temp file */
    char tmp_dir[FCI_MAX_PATH];
    char tmp_in[FCI_MAX_PATH];
    char tmp_slz[FCI_MAX_PATH];
    char tmp_out[FCI_MAX_PATH];
    (void)snprintf(tmp_dir, sizeof(tmp_dir), ".fastci_bench_%llu",
                   (unsigned long long)fci_now_ns());
    if (fci_mkdir_p(tmp_dir, NULL) == FCI_OK &&
        fci_path_join(tmp_in, sizeof(tmp_in), tmp_dir, "payload.bin") == FCI_OK &&
        fci_path_join(tmp_slz, sizeof(tmp_slz), tmp_dir, "bench.slz") == FCI_OK &&
        fci_path_join(tmp_out, sizeof(tmp_out), tmp_dir, "out") == FCI_OK &&
        fci_write_file_atomic(tmp_in, buf, buf_sz, 0644U, NULL) == FCI_OK) {

        const char *ins[1] = {tmp_in};
        uint32_t slz_iters = (iterations > 4U) ? 4U : iterations;
        t0 = fci_now_ns();
        for (uint32_t it = 0; it < slz_iters; ++it) {
            (void)fci_archive_pack(tmp_slz, ins, 1U, fci_os_cpu_count(), SLZ_CODEC_LZ4,
                                   NULL, NULL, NULL, NULL);
        }
        res.slz_pack_mbps = mbps((uint64_t)slz_iters * buf_sz, fci_now_ns() - t0);

        t0 = fci_now_ns();
        for (uint32_t it = 0; it < slz_iters; ++it) {
            (void)fci_archive_unpack(tmp_slz, tmp_out, fci_os_cpu_count(), 0, NULL, NULL);
        }
        res.slz_unpack_mbps = mbps((uint64_t)slz_iters * buf_sz, fci_now_ns() - t0);
        (void)fci_remove_tree(tmp_dir, NULL);
    }

    (void)sink32;
    (void)sink_sz;
    (void)sink64;
    free(buf);

    res.peak_rss_kb = fci_os_self_peak_rss_kb();
    if (out != NULL) {
        *out = res;
    }

    const fci_cpu_caps_t *caps = fci_cpu_caps();
    if (json_output) {
        printf("{\n"
               "  \"version\": \"%s\",\n"
               "  \"host\": \"%s\",\n"
               "  \"filc\": %s,\n"
               "  \"asm_kernels\": %s,\n"
               "  \"blake3_asm_mbps\": %.2f,\n"
               "  \"blake3_c_mbps\": %.2f,\n"
               "  \"crc32c_hw_mbps\": %.2f,\n"
               "  \"crc32c_c_mbps\": %.2f,\n"
               "  \"find_byte_asm_mbps\": %.2f,\n"
               "  \"find_byte_c_mbps\": %.2f,\n"
               "  \"mix64_asm_mbps\": %.2f,\n"
               "  \"mix64_c_mbps\": %.2f,\n"
               "  \"sjson_parse_us\": %.3f,\n"
               "  \"slz_pack_mbps\": %.2f,\n"
               "  \"slz_unpack_mbps\": %.2f,\n"
               "  \"peak_rss_kb\": %llu\n"
               "}\n",
               FCI_VERSION_STR, fci_os_host_name(),
               FCI_IS_FILC ? "true" : "false",
               FCI_HAS_ASM_KERNELS ? "true" : "false",
               res.blake3_asm_mbps, res.blake3_c_mbps,
               res.crc32c_hw_mbps, res.crc32c_c_mbps,
               res.find_byte_asm_mbps, res.find_byte_c_mbps,
               res.mix64_asm_mbps, res.mix64_c_mbps,
               res.sjson_parse_us,
               res.slz_pack_mbps, res.slz_unpack_mbps,
               (unsigned long long)res.peak_rss_kb);
    } else {
        printf("FastCi %s Benchmark (%s | %s | ASM=%s | CRC32HW=%s | CPUs=%u)\n",
               FCI_VERSION_STR, fci_os_host_name(),
               FCI_IS_FILC ? "Fil-C" : "Native",
               FCI_HAS_ASM_KERNELS ? "on" : "off",
               (caps->has_sse42 || caps->has_arm_crc32) ? "on" : "off",
               fci_os_cpu_count());
        printf("  BLAKE3-7R   : ASM %8.1f MB/s | C %8.1f MB/s\n",
               res.blake3_asm_mbps, res.blake3_c_mbps);
        printf("  CRC32C      : HW  %8.1f MB/s | C %8.1f MB/s\n",
               res.crc32c_hw_mbps, res.crc32c_c_mbps);
        printf("  find_byte   : ASM %8.1f MB/s | C %8.1f MB/s\n",
               res.find_byte_asm_mbps, res.find_byte_c_mbps);
        printf("  Mix64       : ASM %8.1f MB/s | C %8.1f MB/s\n",
               res.mix64_asm_mbps, res.mix64_c_mbps);
        printf("  sJson parse : %8.3f us / manifest\n", res.sjson_parse_us);
        printf("  slibz .slz  : pack %7.1f MB/s | unpack %7.1f MB/s\n",
               res.slz_pack_mbps, res.slz_unpack_mbps);
        printf("  Peak RSS    : %llu KiB\n", (unsigned long long)res.peak_rss_kb);
    }

    return FCI_OK;
}
