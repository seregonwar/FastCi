/* FastCi - Persistent CRC32C-verified stat+BLAKE3 cache for ultra-fast NTFS/POSIX scans.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#ifndef FCI_STATCACHE_H
#define FCI_STATCACHE_H

#include "fastci/err.h"
#include "fastci/hash.h"
#include "fastci/types.h"

typedef struct fci_statcache fci_statcache_t;

typedef struct {
    uint64_t hits;
    uint64_t misses;
    size_t   entries;
} fci_statcache_stats_t;

/* Open (or create in-memory) a persistent stat+BLAKE3 cache backed by `file_path`.
 * Missing or corrupted cache files start clean without failing. Returns NULL only on OOM. */
fci_statcache_t *fci_statcache_open(const char *file_path);

/* Hash `file_path` using BLAKE3-256, consulting `sc` first via a single stat() call.
 * If (size, mtime_ns) matches, returns the cached digest without opening or reading the file
 * (avoiding NTFS open + antivirus minifilter latency on Windows).
 * Thread-safe. If `sc` is NULL, hashes directly via fci_blake3_file(). */
fci_status_t fci_statcache_hash_file(fci_statcache_t *sc,
                                     const char *file_path,
                                     fci_digest_t *out,
                                     uint64_t *bytes_out,
                                     bool *hit_out,
                                     fci_err_t *err);

/* Query hit/miss/entry counters (thread-safe). */
void fci_statcache_stats(fci_statcache_t *sc, fci_statcache_stats_t *out);

/* Atomically persist dirty entries to disk (CRC32C-protected binary format). */
fci_status_t fci_statcache_flush(fci_statcache_t *sc, fci_err_t *err);

/* Flush if dirty and destroy the cache. Safe on NULL. */
void fci_statcache_close(fci_statcache_t *sc);

#endif /* FCI_STATCACHE_H */
