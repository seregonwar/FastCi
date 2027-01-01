/* FastCi - Content-Addressable Store (CAS) backed by slibz (.slz) and sJson.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef FCI_CAS_H
#define FCI_CAS_H

#include "fastci/err.h"
#include "fastci/hash.h"
#include "fastci/types.h"

typedef struct {
    char     root_dir[FCI_MAX_PATH];
    uint32_t threads;
    int      codec; /* SLZ_CODEC_LZ4 by default for minimal latency */
} fci_cas_t;

typedef struct {
    uint64_t entry_count;
    uint64_t total_archive_bytes;
    uint64_t total_meta_bytes;
    uint64_t total_logical_bytes;
    uint64_t evicted_entries;
    uint64_t reclaimed_bytes;
    /* Quarantine records currently preserved under <root>/quarantine (excluded
     * from live entry_count and from the GC byte budget). */
    uint64_t quarantined_entries;
    uint64_t quarantined_bytes;
} fci_cas_stats_t;

typedef struct {
    bool     hit;
    int      exit_code;
    uint64_t original_duration_ns;
    uint64_t archive_bytes;
    uint64_t unpacked_files;
    char    *stdout_buf;
    size_t   stdout_len;
    char    *stderr_buf;
    size_t   stderr_len;
} fci_cas_restore_t;

/* Initialize CAS directory layout (<root>/objects, <root>/meta, <root>/blobs,
 * <root>/tmp, <root>/quarantine). */
fci_status_t fci_cas_open(fci_cas_t *cas, const char *root_dir, uint32_t threads, fci_err_t *err);

/* Store a job's output paths (relative to workspace_root) plus metadata into CAS under action_key.
 * Uses slibz (.slz with LZ4 + deduplication + atomic .part commit) and sJson metadata. */
fci_status_t fci_cas_put(const fci_cas_t *cas,
                         const fci_digest_t *action_key,
                         const char *job_id,
                         const char *workspace_root,
                         const char *const *rel_outputs, size_t output_count,
                         int exit_code,
                         uint64_t duration_ns,
                         const char *stdout_buf, size_t stdout_len,
                         const char *stderr_buf, size_t stderr_len,
                         uint64_t *archive_bytes_out,
                         fci_err_t *err);

/* Check if action_key exists in CAS, verify integrity (metadata schema v1 + BLAKE3 of
 * archive), and extract outputs into workspace_root using slibz. Corrupted entries
 * (unreadable/invalid/schema-invalid metadata, missing/unexpected archive, BLAKE3
 * mismatch, extraction/payload failure) are moved to <root>/quarantine/<event>/
 * instead of being returned as a hit. A missing metadata file is an ordinary clean
 * miss and does not touch a possibly in-flight orphan archive. */
fci_status_t fci_cas_get(const fci_cas_t *cas,
                         const fci_digest_t *action_key,
                         const char *workspace_root,
                         fci_cas_restore_t *out,
                         fci_err_t *err);

/* Like fci_cas_get(), but on an archive cache hit removes each declared output
 * path before restoring the archived snapshot, so files left by earlier runs
 * that are absent from the archive cannot survive the hit. The workspace root
 * (".") is never pruned. */
fci_status_t fci_cas_get_ex(const fci_cas_t *cas,
                            const fci_digest_t *action_key,
                            const char *workspace_root,
                            const char *const *declared_outputs,
                            size_t declared_output_count,
                            fci_cas_restore_t *out,
                            fci_err_t *err);

/* Quarantine an action entry by key after a higher-layer restore/checksum/integrity
 * failure. Moves both metadata and archive (when present) into a unique diagnostic
 * event directory under <root>/quarantine and removes them from active CAS. The key
 * is digest-derived (no caller-controlled path components); reason is sanitized and
 * written to reason.txt. Idempotent and safe under concurrent calls: returns FCI_OK
 * when the key is already absent. */
fci_status_t fci_cas_quarantine_key(fci_cas_t *cas, const fci_digest_t *key,
                                    const char *reason, fci_err_t *err);

void fci_cas_restore_free(fci_cas_restore_t *r);

/* Store/restore a single raw blob (used by `fastci cc` compiler cache for zero-overhead .o hits). */
bool fci_cas_has_blob(const fci_cas_t *cas, const fci_digest_t *key);
fci_status_t fci_cas_put_blob(const fci_cas_t *cas, const fci_digest_t *key,
                              const char *file_path, fci_err_t *err);
fci_status_t fci_cas_get_blob(const fci_cas_t *cas, const fci_digest_t *key,
                              const char *dest_path, bool *hit_out, fci_err_t *err);
fci_status_t fci_cas_put_blob_mem(const fci_cas_t *cas, const fci_digest_t *key,
                                  const void *data, size_t len, fci_err_t *err);
fci_status_t fci_cas_read_blob(const fci_cas_t *cas, const fci_digest_t *key,
                               size_t max_bytes, uint8_t **out_data, size_t *out_len,
                               bool *hit_out, fci_err_t *err);

/* Inspect CAS statistics and optionally prune oldest entries until total size <= max_bytes. */
fci_status_t fci_cas_stats(const fci_cas_t *cas, fci_cas_stats_t *out, fci_err_t *err);
fci_status_t fci_cas_gc(const fci_cas_t *cas, uint64_t max_bytes, fci_cas_stats_t *out, fci_err_t *err);

/* General archive helpers exposing slibz (.slz creation & .slz/.zip/.tar/.tar.gz/.gz/.7z extraction). */
fci_status_t fci_archive_pack(const char *out_slz_path,
                              const char *const *inputs, size_t input_count,
                              uint32_t threads, int codec,
                              uint64_t *files_out, uint64_t *in_bytes_out, uint64_t *out_bytes_out,
                              fci_err_t *err);

fci_status_t fci_archive_unpack(const char *archive_path, const char *dest_dir,
                                uint32_t threads, uint64_t max_bytes,
                                uint64_t *files_out, fci_err_t *err);

#endif /* FCI_CAS_H */
