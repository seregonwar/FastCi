/* FastCi - Deterministic content-addressed input-tree archive for distributed builds.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 *
 * Binary format (little-endian, canonical sorted order, no OS metadata):
 *   Header (16 bytes):
 *     magic[4]      = "FCIA"
 *     version (u32) = 1
 *     count   (u32) = entry count (<= FCI_DIST_ARCHIVE_MAX_FILES)
 *     flags   (u32) = 0
 *   Entry (repeated `count` times, strictly ascending by rel_path):
 *     path_len (u16)  1 .. FCI_DIST_ARCHIVE_PATH_MAX - 1
 *     flags    (u16)  0 (regular file only)
 *     data_len (u64)
 *     path     [path_len]  UTF-8 relative path using '/'
 *     data     [data_len]
 *
 * Because entries are lexicographically sorted and carry no mtimes, uid/gid or
 * permissions, identical source trees produce byte-identical archives across
 * Linux, macOS and Windows. Unpacking validates every path component against
 * traversal, absolute paths, drive prefixes, control characters and symlinks.
 */
#ifndef FCI_DIST_ARCHIVE_H
#define FCI_DIST_ARCHIVE_H

#include "fastci/err.h"
#include "fastci/types.h"

#define FCI_DIST_ARCHIVE_MAX_FILES  4096U
#define FCI_DIST_ARCHIVE_PATH_MAX   256U
#define FCI_DIST_ARCHIVE_MAX_BYTES  (64ULL * 1024ULL * 1024ULL)

typedef struct {
    const char    *rel_path;
    const uint8_t *data;
    size_t         len;
} fci_dist_archive_entry_t;

/* True iff `rel_path` is a clean relative archive path using '/' separators
 * with safe printable components, no '.', '..', leading/trailing '/', '//',
 * '\\', ':', NUL or control bytes. */
bool fci_dist_archive_path_safe(const char *rel_path);

/* Validate and canonicalize `rel_path` into `out` (out_cap >= FCI_DIST_ARCHIVE_PATH_MAX).
 * Returns false if invalid. */
bool fci_dist_archive_canonical_path(const char *rel_path, char *out, size_t out_cap);

/* Deterministically pack in-memory entries into a newly malloc'ed archive buffer.
 * Entries may be supplied in any order; the output is canonically sorted by
 * rel_path and rejects duplicate or invalid paths. Caller frees *out_buf. */
fci_status_t fci_dist_archive_pack(const fci_dist_archive_entry_t *entries,
                                   size_t count,
                                   uint64_t max_total_bytes,
                                   uint8_t **out_buf, size_t *out_len,
                                   fci_err_t *err);

/* Read `rel_paths[0..count-1]` relative to `root_dir` (rejecting symlinks and
 * unsafe paths) and pack them deterministically into a newly malloc'ed archive. */
fci_status_t fci_dist_archive_pack_files(const char *root_dir,
                                         const char *const *rel_paths,
                                         size_t count,
                                         uint64_t max_total_bytes,
                                         uint8_t **out_buf, size_t *out_len,
                                         fci_err_t *err);

/* Verify and unpack an archive buffer into `dest_dir`. Strictly checks framing,
 * sorted uniqueness, total payload budget, safe paths, and refuses to write
 * through symlinks. `files_out` may be NULL. */
fci_status_t fci_dist_archive_unpack(const uint8_t *buf, size_t len,
                                     const char *dest_dir,
                                     uint64_t max_total_bytes,
                                     size_t *files_out,
                                     fci_err_t *err);

/* Callback invoked once per validated archive entry during in-memory inspection.
 * Return false to abort with FCI_ERR_INVAL. */
typedef bool (*fci_dist_archive_visit_fn)(const char *rel_path,
                                          const uint8_t *data, size_t len,
                                          void *ctx);

/* Verify an archive buffer in memory and invoke `cb` for each entry without
 * touching the filesystem. */
fci_status_t fci_dist_archive_visit(const uint8_t *buf, size_t len,
                                    uint64_t max_total_bytes,
                                    fci_dist_archive_visit_fn cb, void *ctx,
                                    fci_err_t *err);

#endif /* FCI_DIST_ARCHIVE_H */
