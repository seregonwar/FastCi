/* FastCi - ASM-accelerated C/C++ #include dependency scanner.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#ifndef FCI_DEP_SCAN_H
#define FCI_DEP_SCAN_H

#include "fastci/err.h"
#include "fastci/hash.h"
#include "fastci/os.h"
#include "fastci/types.h"

typedef struct {
    fci_digest_t combined_digest;  /* deterministic BLAKE3 over sorted file paths + contents */
    size_t       files_scanned;
    uint64_t     bytes_scanned;
    size_t       unresolved_system_includes;
    fci_str_list_t resolved_files; /* optional sorted list of resolved files (caller frees) */
} fci_dep_scan_result_t;

/* Scans entry_files[0..entry_count) transitively for #include "..." and #include <...>
 * directives using fci_find_byte() (SSE2 / ARM64 SWAR), resolving headers relative to
 * each source directory and include_dirs[0..include_dir_count).
 * Produces a deterministic combined BLAKE3-256 digest over all reachable files. */
fci_status_t fci_dep_scan_c(const char *workspace_root,
                            const char *const *entry_files, size_t entry_count,
                            const char *const *include_dirs, size_t include_dir_count,
                            bool record_paths,
                            fci_dep_scan_result_t *out,
                            fci_err_t *err);

void fci_dep_scan_result_free(fci_dep_scan_result_t *res);

#endif /* FCI_DEP_SCAN_H */
