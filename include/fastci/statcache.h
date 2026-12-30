/* FastCi - Persistent CRC32C-verified stat+BLAKE3 cache for ultra-fast NTFS/POSIX scans.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef FCI_STATCACHE_H
#define FCI_STATCACHE_H

#include "fastci/err.h"
#include "fastci/hash.h"
#include "fastci/os.h"
#include "fastci/types.h"

typedef struct fci_statcache fci_statcache_t;

/* Verification strength for cached stat->BLAKE3 entries:
 *   FAST   : matches (size, mtime_ns, ctime_ns, inode_id, change_id) in a single
 *            stat() call; recently modified files verify the stored sample MAC
 *            or re-hash before a metadata-only hit.
 *   SAMPLE : checks metadata AND a 128-bit keyed BLAKE3-256 sample MAC (full
 *            coverage up to 4 KiB; above that, 1 KiB head/middle/tail plus a
 *            1 KiB keyed interior window) to catch same-size/same-mtime edits.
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

typedef struct {
    uint64_t     size;
    int64_t      mtime_ns;
    int64_t      ctime_ns;
    uint64_t     inode_id;
    uint64_t     change_id;
    uint32_t     flags;
    uint8_t      sample_mac[16];
    fci_digest_t digest;
} fci_statcache_record_t;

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

/* Export the per-cache 32-byte sample key from an open statcache. */
void fci_statcache_get_sample_key(fci_statcache_t *sc, uint8_t key_out[FCI_BLAKE3_OUT_LEN]);

/* Copy the cached record for an already-hashed path (returns false if absent). */
bool fci_statcache_get_record(fci_statcache_t *sc, const char *file_path,
                              fci_statcache_record_t *rec_out);

/* Upper 16 bits of record.flags are reserved for caller-defined metadata
 * (e.g. cached per-file safety scan bits) and are automatically cleared when
 * the underlying file's digest is recomputed. */
#define FCI_SC_USER_FLAG_MASK 0xFFFF0000U
void fci_statcache_set_user_flags(fci_statcache_t *sc, const char *file_path,
                                  uint32_t user_flags);

/* Verify a single file directly against a stored record without loading statcache.bin. */
bool fci_statcache_verify_record(const char *file_path,
                                 const uint8_t sample_key[FCI_BLAKE3_OUT_LEN],
                                 fci_statcache_verify_t verify,
                                 const fci_statcache_record_t *rec);

/* Query hit/miss/entry counters (thread-safe). */
void fci_statcache_stats(fci_statcache_t *sc, fci_statcache_stats_t *out);

/* Atomically persist dirty entries to disk (CRC32C-protected binary format). */
fci_status_t fci_statcache_flush(fci_statcache_t *sc, fci_err_t *err);

/* Flush if dirty and destroy the cache. Safe on NULL. */
void fci_statcache_close(fci_statcache_t *sc);

#endif /* FCI_STATCACHE_H */
