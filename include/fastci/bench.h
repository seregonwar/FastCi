/* FastCi - Built-in performance and memory footprint benchmark suite.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#ifndef FCI_BENCH_H
#define FCI_BENCH_H

#include "fastci/err.h"
#include "fastci/types.h"

typedef struct {
    double   blake3_asm_mbps;
    double   blake3_c_mbps;
    double   blake3_4x_asm_mbps;
    double   blake3_4x_c_mbps;
    double   crc32c_hw_mbps;
    double   crc32c_c_mbps;
    double   find_byte_asm_mbps;
    double   find_byte_c_mbps;
    double   mix64_asm_mbps;
    double   mix64_c_mbps;
    double   sjson_parse_us;
    double   slz_pack_mbps;
    double   slz_unpack_mbps;
    double   dep_scan_mbps;
    double   statcache_cold_us;
    double   statcache_hot_us;
    double   cas_pack_ms;
    double   cas_restore_ms;
    uint64_t peak_rss_kb;
} fci_bench_results_t;

fci_status_t fci_bench_run(uint32_t iterations, bool json_output,
                           fci_bench_results_t *out, fci_err_t *err);

#endif /* FCI_BENCH_H */
