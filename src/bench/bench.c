/* FastCi - Built-in performance and memory-footprint benchmark suite.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/bench.h"
#include "fastci/asm_kernels.h"
#include "fastci/cas.h"
#include "fastci/cpu.h"
#include "fastci/dep_scan.h"
#include "fastci/hash.h"
#include "fastci/os.h"
#include "fastci/statcache.h"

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
    /* Guard against 32-bit multiplication overflow in iterations * 16384U and
     * iterations * 100U (and absurdly large CLI values). */
    if (iterations > 100000U) {
        return fci_err_set(err, FCI_ERR_INVAL,
                           "bench iterations %u exceeds maximum (100000)",
                           (unsigned)iterations);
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

    /* 1b. BLAKE3 4-way SIMD streaming hash (full fci_blake3 over 1 MiB vs C 4-way) */
    uint32_t hash4_params[12];
    memcpy(hash4_params, cv, sizeof(cv));
    hash4_params[8]  = 0U;
    hash4_params[9]  = 0U;
    hash4_params[10] = 0U;
    hash4_params[11] = 0U;
    uint32_t hash4_out[32];
    uint32_t b3_4x_acc = 0U;
    t0 = fci_now_ns();
    for (uint32_t it = 0; it < iterations; ++it) {
        for (size_t off = 0; off + 4096U <= buf_sz; off += 4096U) {
            hash4_params[8] = (uint32_t)(off >> 10U);
            fci_c_blake3_hash4(hash4_out, buf + off, hash4_params);
            b3_4x_acc ^= hash4_out[0];
        }
    }
    dt_c = fci_now_ns() - t0;
    res.blake3_4x_c_mbps = mbps((uint64_t)iterations * buf_sz, dt_c);

    fci_digest_t b3_dig;
    t0 = fci_now_ns();
    for (uint32_t it = 0; it < iterations; ++it) {
        fci_blake3(buf, buf_sz, &b3_dig);
        b3_4x_acc ^= (uint32_t)b3_dig.bytes[0];
    }
    dt_asm = fci_now_ns() - t0;
    res.blake3_4x_asm_mbps = mbps((uint64_t)iterations * buf_sz, dt_asm);

    /* 2. CRC32C (HW ASM vs C reference) */
    volatile uint32_t sink32 = b3_4x_acc;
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

        /* 7. Statcache cold BLAKE3 vs warm mtime+size hit latency (32 files x 32 KiB) */
        char sc_dir[FCI_MAX_PATH];
        char sc_bin[FCI_MAX_PATH];
        if (fci_path_join(sc_dir, sizeof(sc_dir), tmp_dir, "sc_files") == FCI_OK &&
            fci_path_join(sc_bin, sizeof(sc_bin), tmp_dir, "statcache.bin") == FCI_OK &&
            fci_mkdir_p(sc_dir, NULL) == FCI_OK) {
            const size_t n_sc = 32U;
            char fpaths[32][FCI_MAX_PATH];
            bool all_ok = true;
            for (size_t i = 0; i < n_sc; ++i) {
                char fn[32];
                (void)snprintf(fn, sizeof(fn), "unit_%02zu.c", i);
                if (fci_path_join(fpaths[i], sizeof(fpaths[i]), sc_dir, fn) != FCI_OK ||
                    fci_write_file_atomic(fpaths[i], buf, 32768U, 0644U, NULL) != FCI_OK) {
                    all_ok = false;
                    break;
                }
            }
            fci_statcache_t *sc = all_ok ? fci_statcache_open(sc_bin) : NULL;
            if (sc != NULL) {
                fci_digest_t dig;
                t0 = fci_now_ns();
                for (size_t i = 0; i < n_sc; ++i) {
                    (void)fci_statcache_hash_file(sc, fpaths[i], &dig, NULL, NULL, NULL);
                }
                uint64_t dt_cold = fci_now_ns() - t0;
                res.statcache_cold_us = ((double)dt_cold / 1e3) / (double)n_sc;

                t0 = fci_now_ns();
                for (uint32_t r = 0; r < 4U; ++r) {
                    for (size_t i = 0; i < n_sc; ++i) {
                        (void)fci_statcache_hash_file(sc, fpaths[i], &dig, NULL, NULL, NULL);
                    }
                }
                uint64_t dt_hot = fci_now_ns() - t0;
                res.statcache_hot_us = ((double)dt_hot / 1e3) / (double)(n_sc * 4U);
                fci_statcache_close(sc);
            }
        }

        /* 8. Multi-language transitive dependency scanner throughput */
        char ds_dir[FCI_MAX_PATH];
        if (fci_path_join(ds_dir, sizeof(ds_dir), tmp_dir, "deps_src") == FCI_OK &&
            fci_mkdir_p(ds_dir, NULL) == FCI_OK) {
            static const char k_main_rs[] =
                "mod alpha;\nmod beta;\nfn main() { alpha::run(); beta::run(); }\n";
            static const char k_alpha_rs[] =
                "// synthetic rust module\npub fn run() {}\n";
            static const char k_beta_rs[] =
                "mod gamma;\npub fn run() { gamma::go(); }\n";
            static const char k_gamma_rs[] =
                "pub fn go() {}\n";
            char p1[FCI_MAX_PATH], p2[FCI_MAX_PATH], p3[FCI_MAX_PATH], p4[FCI_MAX_PATH];
            if (fci_path_join(p1, sizeof(p1), ds_dir, "main.rs") == FCI_OK &&
                fci_path_join(p2, sizeof(p2), ds_dir, "alpha.rs") == FCI_OK &&
                fci_path_join(p3, sizeof(p3), ds_dir, "beta.rs") == FCI_OK &&
                fci_path_join(p4, sizeof(p4), ds_dir, "gamma.rs") == FCI_OK &&
                fci_write_file_atomic(p1, k_main_rs, sizeof(k_main_rs) - 1U, 0644U, NULL) == FCI_OK &&
                fci_write_file_atomic(p2, k_alpha_rs, sizeof(k_alpha_rs) - 1U, 0644U, NULL) == FCI_OK &&
                fci_write_file_atomic(p3, k_beta_rs, sizeof(k_beta_rs) - 1U, 0644U, NULL) == FCI_OK &&
                fci_write_file_atomic(p4, k_gamma_rs, sizeof(k_gamma_rs) - 1U, 0644U, NULL) == FCI_OK) {
                /* Pad alpha.rs to ~64 KiB for realistic throughput measurement */
                size_t pad_sz = 65536U;
                char  *padded = (char *)malloc(pad_sz);
                if (padded != NULL) {
                    memcpy(padded, k_alpha_rs, sizeof(k_alpha_rs) - 1U);
                    memset(padded + sizeof(k_alpha_rs) - 1U, ' ',
                           pad_sz - (sizeof(k_alpha_rs) - 1U));
                    for (size_t off = 80U; off < pad_sz; off += 80U) {
                        padded[off - 1U] = '\n';
                    }
                    (void)fci_write_file_atomic(p2, padded, pad_sz, 0644U, NULL);
                    free(padded);
                }
                const char *entries[1] = {"main.rs"};
                uint64_t    total_b    = 0;
                uint32_t    ds_iters   = (iterations > 8U) ? 8U : iterations;
                t0 = fci_now_ns();
                for (uint32_t it = 0; it < ds_iters; ++it) {
                    fci_dep_scan_result_t dr;
                    if (fci_dep_scan(FCI_LANG_AUTO, ds_dir, entries, 1U, NULL, 0U,
                                     NULL, false, &dr, NULL) == FCI_OK) {
                        total_b += dr.bytes_scanned;
                        fci_dep_scan_result_free(&dr);
                    }
                }
                res.dep_scan_mbps = mbps(total_b, fci_now_ns() - t0);
            }
        }

        /* 9. End-to-end CAS put (hardlink staging) + get (zero-copy move restore) on 1 MiB artifact */
        char cas_root[FCI_MAX_PATH];
        char cas_ws[FCI_MAX_PATH];
        char cas_art[FCI_MAX_PATH];
        if (fci_path_join(cas_root, sizeof(cas_root), tmp_dir, "cas") == FCI_OK &&
            fci_path_join(cas_ws, sizeof(cas_ws), tmp_dir, "ws") == FCI_OK &&
            fci_path_join(cas_art, sizeof(cas_art), cas_ws, "artifact.bin") == FCI_OK &&
            fci_mkdir_p(cas_ws, NULL) == FCI_OK &&
            fci_write_file_atomic(cas_art, buf, buf_sz, 0644U, NULL) == FCI_OK) {
            fci_cas_t cas;
            if (fci_cas_open(&cas, cas_root, fci_os_cpu_count(), NULL) == FCI_OK) {
                fci_digest_t akey;
                fci_blake3("bench-cas-key", 13U, &akey);
                const char *outs[1] = {"artifact.bin"};
                t0 = fci_now_ns();
                (void)fci_cas_put(&cas, &akey, "bench", cas_ws, outs, 1U,
                                  0, 1000000ULL, NULL, 0, NULL, 0, NULL, NULL);
                res.cas_pack_ms = (double)(fci_now_ns() - t0) / 1e6;

                (void)fci_remove_file(cas_art);
                fci_cas_restore_t rest;
                memset(&rest, 0, sizeof(rest));
                t0 = fci_now_ns();
                (void)fci_cas_get(&cas, &akey, cas_ws, &rest, NULL);
                res.cas_restore_ms = (double)(fci_now_ns() - t0) / 1e6;
                fci_cas_restore_free(&rest);
            }
        }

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
               "  \"blake3_4x_asm_mbps\": %.2f,\n"
               "  \"blake3_4x_c_mbps\": %.2f,\n"
               "  \"crc32c_hw_mbps\": %.2f,\n"
               "  \"crc32c_c_mbps\": %.2f,\n"
               "  \"find_byte_asm_mbps\": %.2f,\n"
               "  \"find_byte_c_mbps\": %.2f,\n"
               "  \"mix64_asm_mbps\": %.2f,\n"
               "  \"mix64_c_mbps\": %.2f,\n"
               "  \"sjson_parse_us\": %.3f,\n"
               "  \"slz_pack_mbps\": %.2f,\n"
               "  \"slz_unpack_mbps\": %.2f,\n"
               "  \"dep_scan_mbps\": %.2f,\n"
               "  \"statcache_cold_us\": %.3f,\n"
               "  \"statcache_hot_us\": %.3f,\n"
               "  \"cas_pack_ms\": %.3f,\n"
               "  \"cas_restore_ms\": %.3f,\n"
               "  \"peak_rss_kb\": %llu\n"
               "}\n",
               FCI_VERSION_STR, fci_os_host_name(),
               FCI_IS_FILC ? "true" : "false",
               FCI_HAS_ASM_KERNELS ? "true" : "false",
               res.blake3_asm_mbps, res.blake3_c_mbps,
               res.blake3_4x_asm_mbps, res.blake3_4x_c_mbps,
               res.crc32c_hw_mbps, res.crc32c_c_mbps,
               res.find_byte_asm_mbps, res.find_byte_c_mbps,
               res.mix64_asm_mbps, res.mix64_c_mbps,
               res.sjson_parse_us,
               res.slz_pack_mbps, res.slz_unpack_mbps,
               res.dep_scan_mbps,
               res.statcache_cold_us, res.statcache_hot_us,
               res.cas_pack_ms, res.cas_restore_ms,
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
        printf("  BLAKE3-4x   : ASM %8.1f MB/s | C %8.1f MB/s\n",
               res.blake3_4x_asm_mbps, res.blake3_4x_c_mbps);
        printf("  CRC32C      : HW  %8.1f MB/s | C %8.1f MB/s\n",
               res.crc32c_hw_mbps, res.crc32c_c_mbps);
        printf("  find_byte   : ASM %8.1f MB/s | C %8.1f MB/s\n",
               res.find_byte_asm_mbps, res.find_byte_c_mbps);
        printf("  Mix64       : ASM %8.1f MB/s | C %8.1f MB/s\n",
               res.mix64_asm_mbps, res.mix64_c_mbps);
        printf("  sJson parse : %8.3f us / manifest\n", res.sjson_parse_us);
        printf("  slibz .slz  : pack %7.1f MB/s | unpack %7.1f MB/s\n",
               res.slz_pack_mbps, res.slz_unpack_mbps);
        printf("  dep_scan    : %8.1f MB/s (multi-lang SIMD)\n", res.dep_scan_mbps);
        printf("  statcache   : cold %7.2f us/file | hot %7.2f us/file\n",
               res.statcache_cold_us, res.statcache_hot_us);
        printf("  CAS 1 MiB   : pack %7.2f ms | restore %7.2f ms\n",
               res.cas_pack_ms, res.cas_restore_ms);
        printf("  Peak RSS    : %llu KiB\n", (unsigned long long)res.peak_rss_kb);
    }

    return FCI_OK;
}
