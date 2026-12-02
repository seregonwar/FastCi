/* FastCi - Persistent CRC32C-verified stat+BLAKE3 cache for ultra-fast NTFS/POSIX scans.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#ifndef FCI_STATCACHE_H
#define FCI_STATCACHE_H

#include "fastci/err.h"
#include "fastci/hash.h"
#include "fastci/os.h"
#include "fastci/types.h"

typedef struct fci_statcache fci_statcache_t;

/* Verification strength for cached stat->BLAKE3 entries:
 *   FAST   : matches (size, mtime_ns, ctime_ns, inode_id) in a single stat() call.
 *   SAMPLE : checks metadata AND hardware CRC32C of head/mid/tail slices (up to 12 KiB)
 *            to catch same-size + same-mtime in-place modifications.
 *   STRICT : always computes full BLAKE3-256 (0% trust on filesystem metadata).
 */
typedef enum {
    FCI_STATCACHE_FAST   = 0,
    FCI_STATCACHE_SAMPLE = 1,
    FCI_STATCACHE_STRICT = 2
} fci_statcache_verify_t;

typedef struct {
    uint64_t hits;
    uint64_t misses;
    uint64_t verified_hits;
    uint64_t tamper_detected;
    size_t   entries;
} fci_statcache_stats_t;

bool        fci_statcache_verify_from_name(const char *name, fci_statcache_verify_t *out);
const char *fci_statcache_verify_name(fci_statcache_verify_t mode);

/* Open (or create in-memory) a persistent stat+BLAKE3 cache backed by `file_path`.
 * Missing or corrupted cache files start clean without failing. Returns NULL only on OOM. */
fci_statcache_t *fci_statcache_open(const char *file_path);

/* Configure default verification policy for fci_statcache_hash_file(). */
void fci_statcache_set_verify(fci_statcache_t *sc, fci_statcache_verify_t mode);

/* Hash `file_path` with explicit verification policy (`fast`, `sample`, or `strict`). */
fci_status_t fci_statcache_hash_file_ex(fci_statcache_t *sc,
                                        const char *file_path,
                                        fci_statcache_verify_t verify,
                                        fci_digest_t *out,
                                        uint64_t *bytes_out,
                                        bool *hit_out,
                                        fci_err_t *err);

/* Hash `file_path` using BLAKE3-256 with the cache's default verification policy.
 * Thread-safe. If `sc` is NULL, hashes directly via fci_blake3_file(). */
fci_status_t fci_statcache_hash_file(fci_statcache_t *sc,
                                     const char *file_path,
                                     fci_digest_t *out,
                                     uint64_t *bytes_out,
                                     bool *hit_out,
                                     fci_err_t *err);

/* Compute or reuse a cached BLAKE3-256 digest for `file_path` whose complete contents
 * are already in memory (`data`, `len`). `meta` may carry the exact stat obtained
 * from the same open handle (avoids a second open/stat); pass NULL to stat again. */
void fci_statcache_hash_buffer_ex(fci_statcache_t *sc,
                                  const char *file_path,
                                  const uint8_t *data, size_t len,
                                  const fci_stat_t *meta,
                                  fci_digest_t *out,
                                  bool *hit_out);
void fci_statcache_hash_buffer(fci_statcache_t *sc,
                               const char *file_path,
                               const uint8_t *data, size_t len,
                               fci_digest_t *out,
                               bool *hit_out);

/* Query hit/miss/entry counters (thread-safe). */
void fci_statcache_stats(fci_statcache_t *sc, fci_statcache_stats_t *out);

/* Atomically persist dirty entries to disk (CRC32C-protected binary format). */
fci_status_t fci_statcache_flush(fci_statcache_t *sc, fci_err_t *err);

/* Flush if dirty and destroy the cache. Safe on NULL. */
void fci_statcache_close(fci_statcache_t *sc);

#endif /* FCI_STATCACHE_H */
