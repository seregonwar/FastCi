/* FastCi - Hardened 16-byte-aligned bump arena allocator with footprint telemetry.
 * Copyright (c) 2026 Seregon. SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#ifndef FCI_ARENA_H
#define FCI_ARENA_H

#include "fastci/types.h"

#define FCI_ARENA_ALIGN 16U

typedef struct fci_arena_block fci_arena_block_t;

typedef struct {
    fci_arena_block_t *head;
    fci_arena_block_t *current;
    size_t             default_block_size;
    size_t             bytes_allocated;
    size_t             bytes_reserved;
    size_t             peak_reserved;
} fci_arena_t;

FCI_NODISCARD bool fci_arena_init(fci_arena_t *arena, size_t initial_block_size);
void               fci_arena_reset(fci_arena_t *arena);
void               fci_arena_destroy(fci_arena_t *arena);

FCI_NODISCARD void *fci_arena_alloc(fci_arena_t *arena, size_t size);
FCI_NODISCARD void *fci_arena_alloc_zero(fci_arena_t *arena, size_t size);
FCI_NODISCARD void *fci_arena_calloc(fci_arena_t *arena, size_t count, size_t elem_size);
FCI_NODISCARD char *fci_arena_strdup(fci_arena_t *arena, const char *s);
FCI_NODISCARD char *fci_arena_strndup(fci_arena_t *arena, const char *s, size_t len);

FCI_PRINTF(2, 3)
FCI_NODISCARD char *fci_arena_sprintf(fci_arena_t *arena, const char *fmt, ...);

#endif /* FCI_ARENA_H */
