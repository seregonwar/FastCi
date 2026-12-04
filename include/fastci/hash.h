/* FastCi - BLAKE3-256 (Merkle tree streaming), CRC32C, Mix64, and SIMD byte scan.
 * Copyright (c) 2026 Seregon. SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#ifndef FCI_HASH_H
#define FCI_HASH_H

#include "fastci/err.h"
#include "fastci/types.h"

#define FCI_BLAKE3_OUT_LEN   32U
#define FCI_BLAKE3_HEX_LEN   64U
#define FCI_BLAKE3_BLOCK_LEN 64U
#define FCI_BLAKE3_CHUNK_LEN 1024U
#define FCI_BLAKE3_MAX_DEPTH 54U

typedef struct {
    uint8_t bytes[FCI_BLAKE3_OUT_LEN];
} fci_digest_t;

typedef struct {
    uint32_t cv[8];
    uint64_t chunk_counter;
    uint8_t  buf[FCI_BLAKE3_BLOCK_LEN];
    uint8_t  buf_len;
    uint8_t  blocks_compressed;
    uint8_t  flags;
} fci_b3_chunk_state_t;

typedef struct {
    uint32_t             key[8];
    fci_b3_chunk_state_t chunk;
    uint8_t              cv_stack_len;
    uint8_t              cv_stack[(FCI_BLAKE3_MAX_DEPTH + 1U) * 32U];
} fci_blake3_t;

/* Streaming BLAKE3-256 (standard unkeyed mode and official KEYED_HASH MAC mode) */
void fci_blake3_init(fci_blake3_t *self);
void fci_blake3_init_keyed(fci_blake3_t *self, const uint8_t key[FCI_BLAKE3_OUT_LEN]);
void fci_blake3_update(fci_blake3_t *self, const void *input, size_t input_len);
void fci_blake3_final(const fci_blake3_t *self, fci_digest_t *out);

/* One-shot BLAKE3-256 (unkeyed and keyed MAC) over buffer or file */
void         fci_blake3_hash(const void *input, size_t input_len, fci_digest_t *out);
void         fci_blake3_keyed(const uint8_t key[FCI_BLAKE3_OUT_LEN],
                              const void *input, size_t input_len, fci_digest_t *out);
static inline void fci_blake3(const void *input, size_t input_len, fci_digest_t *out) {
    fci_blake3_hash(input, input_len, out);
}
fci_status_t fci_blake3_file(const char *path, fci_digest_t *out, uint64_t *bytes_out, fci_err_t *err);

/* Domain-separated length-prefixed helper for deterministic action-key hashing */
void fci_blake3_update_u64(fci_blake3_t *self, uint64_t v);
void fci_blake3_update_str(fci_blake3_t *self, const char *s);
void fci_blake3_update_bytes(fci_blake3_t *self, const void *data, size_t len);

/* Digest formatting & comparison */
void fci_digest_to_hex(const fci_digest_t *d, char out_hex[FCI_BLAKE3_HEX_LEN + 1]);
bool fci_digest_from_hex(const char *hex, fci_digest_t *out);
bool fci_digest_eq(const fci_digest_t *a, const fci_digest_t *b);
bool fci_is_hex64(const char *s);
bool fci_ct_str_eq(const char *a, const char *b);

/* Dispatched CRC32C (Castagnoli) - standard reflected init/final handled internally */
uint32_t fci_crc32c(const void *data, size_t len);
uint32_t fci_crc32c_update(uint32_t prev_crc, const void *data, size_t len);

/* Dispatched fast 64-bit hash & byte scanner */
uint64_t fci_mix64(const void *data, size_t len, uint64_t seed);
size_t   fci_find_byte(const uint8_t *buf, size_t len, uint8_t needle);

#endif /* FCI_HASH_H */
