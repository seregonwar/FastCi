/* FastCi - Hardened 16-byte-aligned bump arena allocator.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/arena.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FCI_ARENA_ALIGN      16U
#define FCI_ARENA_MIN_BLOCK  4096U
#define FCI_ARENA_DEF_BLOCK  (64U * 1024U)

struct fci_arena_block {
    struct fci_arena_block *next;
    size_t                  cap;
    size_t                  used;
    size_t                  _pad; /* keeps header 32 bytes (multiple of 16) */
};

#if defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)
_Static_assert((sizeof(struct fci_arena_block) % FCI_ARENA_ALIGN) == 0,
               "arena block header must be 16-byte aligned");
#endif

static bool align_up_16(size_t n, size_t *out) {
    size_t tmp = 0;
    if (fci_add_overflow_sz(n, FCI_ARENA_ALIGN - 1U, &tmp)) {
        return false;
    }
    *out = tmp & ~(size_t)(FCI_ARENA_ALIGN - 1U);
    return true;
}

static fci_arena_block_t *block_new(fci_arena_t *arena, size_t min_cap) {
    size_t cap = arena->default_block_size;
    if (cap < FCI_ARENA_MIN_BLOCK) {
        cap = FCI_ARENA_DEF_BLOCK;
    }
    while (cap < min_cap) {
        if (cap > SIZE_MAX / 2U) {
            cap = min_cap;
            break;
        }
        cap *= 2U;
    }

    size_t aligned_cap = 0;
    if (!align_up_16(cap, &aligned_cap)) {
        return NULL;
    }

    size_t total = 0;
    if (fci_add_overflow_sz(sizeof(fci_arena_block_t), aligned_cap, &total)) {
        return NULL;
    }

    fci_arena_block_t *blk = (fci_arena_block_t *)malloc(total);
    if (blk == NULL) {
        return NULL;
    }

    blk->next = NULL;
    blk->cap  = aligned_cap;
    blk->used = 0;
    blk->_pad = 0;

    arena->bytes_reserved += total;
    if (arena->bytes_reserved > arena->peak_reserved) {
        arena->peak_reserved = arena->bytes_reserved;
    }
    return blk;
}

bool fci_arena_init(fci_arena_t *arena, size_t initial_block_size) {
    if (arena == NULL) {
        return false;
    }
    memset(arena, 0, sizeof(*arena));
    arena->default_block_size =
        (initial_block_size >= FCI_ARENA_MIN_BLOCK) ? initial_block_size : FCI_ARENA_DEF_BLOCK;

    fci_arena_block_t *first = block_new(arena, arena->default_block_size);
    if (first == NULL) {
        return false;
    }
    arena->head    = first;
    arena->current = first;
    return true;
}

void fci_arena_reset(fci_arena_t *arena) {
    if (arena == NULL) {
        return;
    }
    for (fci_arena_block_t *b = arena->head; b != NULL; b = b->next) {
        b->used = 0;
    }
    arena->current         = arena->head;
    arena->bytes_allocated = 0;
}

void fci_arena_destroy(fci_arena_t *arena) {
    if (arena == NULL) {
        return;
    }
    fci_arena_block_t *b = arena->head;
    while (b != NULL) {
        fci_arena_block_t *next = b->next;
        free(b);
        b = next;
    }
    memset(arena, 0, sizeof(*arena));
}

void *fci_arena_alloc(fci_arena_t *arena, size_t size) {
    if (arena == NULL) {
        return NULL;
    }
    if (size == 0) {
        size = 1U;
    }
    size_t aligned = 0;
    if (!align_up_16(size, &aligned)) {
        return NULL;
    }

    if (arena->head == NULL) {
        if (!fci_arena_init(arena, arena->default_block_size)) {
            return NULL;
        }
    }

    fci_arena_block_t *blk = arena->current;
    while (blk != NULL && (blk->cap - blk->used) < aligned) {
        blk = blk->next;
    }

    if (blk == NULL) {
        blk = block_new(arena, aligned);
        if (blk == NULL) {
            return NULL;
        }
        /* Append to tail of block list so reset reuses all blocks */
        fci_arena_block_t *tail = arena->current;
        while (tail->next != NULL) {
            tail = tail->next;
        }
        tail->next = blk;
    }

    arena->current = blk;
    uint8_t *base  = (uint8_t *)(blk + 1);
    void    *ptr   = base + blk->used;
    blk->used += aligned;
    arena->bytes_allocated += aligned;
    return ptr;
}

void *fci_arena_alloc_zero(fci_arena_t *arena, size_t size) {
    void *p = fci_arena_alloc(arena, size);
    if (p != NULL && size > 0) {
        memset(p, 0, size);
    }
    return p;
}

void *fci_arena_calloc(fci_arena_t *arena, size_t count, size_t elem_size) {
    size_t total = 0;
    if (fci_mul_overflow_sz(count, elem_size, &total)) {
        return NULL;
    }
    return fci_arena_alloc_zero(arena, total);
}

char *fci_arena_strndup(fci_arena_t *arena, const char *s, size_t len) {
    if (arena == NULL || s == NULL) {
        return NULL;
    }
    size_t alloc_sz = 0;
    if (fci_add_overflow_sz(len, 1U, &alloc_sz)) {
        return NULL;
    }
    char *dst = (char *)fci_arena_alloc(arena, alloc_sz);
    if (dst == NULL) {
        return NULL;
    }
    if (len > 0) {
        memcpy(dst, s, len);
    }
    dst[len] = '\0';
    return dst;
}

char *fci_arena_strdup(fci_arena_t *arena, const char *s) {
    if (s == NULL) {
        return NULL;
    }
    return fci_arena_strndup(arena, s, strlen(s));
}

char *fci_arena_sprintf(fci_arena_t *arena, const char *fmt, ...) {
    if (arena == NULL || fmt == NULL) {
        return NULL;
    }
    va_list ap1;
    va_list ap2;
    va_start(ap1, fmt);
    va_copy(ap2, ap1);
    int needed = vsnprintf(NULL, 0, fmt, ap1);
    va_end(ap1);
    if (needed < 0) {
        va_end(ap2);
        return NULL;
    }
    size_t len = (size_t)needed;
    char *buf  = (char *)fci_arena_alloc(arena, len + 1U);
    if (buf == NULL) {
        va_end(ap2);
        return NULL;
    }
    (void)vsnprintf(buf, len + 1U, fmt, ap2);
    va_end(ap2);
    return buf;
}
