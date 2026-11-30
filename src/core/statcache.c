/* FastCi - Persistent CRC32C-verified stat+BLAKE3 cache implementation.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/statcache.h"
#include "fastci/os.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SC_MAGIC       = 0x31534346U, /* "FCS1" */
    SC_VERSION     = 1U,
    SC_HEADER_SIZE = 16U,
    SC_MAX_ENTRIES = 65536U,
    SC_INIT_CAP    = 256U,
    SC_MAX_FILE    = 16U * 1024U * 1024U
};

#define SC_HASH_SEED 0x517CC1B727220A95ULL

typedef struct {
    char        *path;
    uint32_t     path_len;
    uint64_t     path_hash;
    uint64_t     size;
    int64_t      mtime_ns;
    fci_digest_t digest;
} sc_slot_t;

struct fci_statcache {
    char         file_path[FCI_MAX_PATH];
    sc_slot_t   *slots;
    size_t       cap;
    size_t       count;
    uint64_t     hits;
    uint64_t     misses;
    bool         dirty;
    fci_mutex_t *mu;
};

static bool sc_grow(fci_statcache_t *sc, size_t min_cap) {
    size_t new_cap = (sc->cap > 0) ? sc->cap : SC_INIT_CAP;
    while (new_cap < min_cap) {
        if (new_cap > SIZE_MAX / 2U) {
            return false;
        }
        new_cap *= 2U;
    }
    sc_slot_t *nslots = (sc_slot_t *)calloc(new_cap, sizeof(sc_slot_t));
    if (nslots == NULL) {
        return false;
    }
    size_t mask = new_cap - 1U;
    for (size_t i = 0; i < sc->cap; ++i) {
        if (sc->slots[i].path != NULL) {
            size_t pos = (size_t)(sc->slots[i].path_hash & mask);
            while (nslots[pos].path != NULL) {
                pos = (pos + 1U) & mask;
            }
            nslots[pos] = sc->slots[i];
        }
    }
    free(sc->slots);
    sc->slots = nslots;
    sc->cap   = new_cap;
    return true;
}

static sc_slot_t *sc_find_slot(const fci_statcache_t *sc, const char *path,
                               uint32_t path_len, uint64_t h) {
    if (sc->cap == 0 || sc->slots == NULL) {
        return NULL;
    }
    size_t mask = sc->cap - 1U;
    size_t pos  = (size_t)(h & mask);
    for (size_t probe = 0; probe < sc->cap; ++probe) {
        sc_slot_t *s = &sc->slots[pos];
        if (s->path == NULL) {
            return NULL;
        }
        if (s->path_hash == h && s->path_len == path_len &&
            memcmp(s->path, path, path_len) == 0) {
            return s;
        }
        pos = (pos + 1U) & mask;
    }
    return NULL;
}

static bool sc_upsert_unlocked(fci_statcache_t *sc, const char *path, uint32_t path_len,
                               uint64_t size, int64_t mtime_ns, const fci_digest_t *digest) {
    uint64_t   h = fci_mix64(path, path_len, SC_HASH_SEED);
    sc_slot_t *s = sc_find_slot(sc, path, path_len, h);
    if (s != NULL) {
        s->size     = size;
        s->mtime_ns = mtime_ns;
        s->digest   = *digest;
        return true;
    }
    if (sc->count >= SC_MAX_ENTRIES) {
        return false;
    }
    if ((sc->count + 1U) * 10U >= sc->cap * 7U) {
        if (!sc_grow(sc, (sc->cap == 0) ? SC_INIT_CAP : (sc->cap * 2U))) {
            return false;
        }
    }
    char *dup = (char *)malloc((size_t)path_len + 1U);
    if (dup == NULL) {
        return false;
    }
    memcpy(dup, path, path_len);
    dup[path_len] = '\0';

    size_t mask = sc->cap - 1U;
    size_t pos  = (size_t)(h & mask);
    while (sc->slots[pos].path != NULL) {
        pos = (pos + 1U) & mask;
    }
    sc->slots[pos].path      = dup;
    sc->slots[pos].path_len  = path_len;
    sc->slots[pos].path_hash = h;
    sc->slots[pos].size      = size;
    sc->slots[pos].mtime_ns  = mtime_ns;
    sc->slots[pos].digest    = *digest;
    sc->count++;
    return true;
}

static void sc_load_file(fci_statcache_t *sc) {
    if (sc->file_path[0] == '\0' || !fci_file_exists(sc->file_path)) {
        return;
    }
    uint8_t *data = NULL;
    size_t   len  = 0;
    if (fci_read_file(sc->file_path, SC_MAX_FILE, &data, &len, NULL) != FCI_OK) {
        return;
    }
    if (len < SC_HEADER_SIZE) {
        free(data);
        return;
    }
    uint32_t magic   = fci_load_le32(data + 0U);
    uint32_t version = fci_load_le32(data + 4U);
    uint32_t count   = fci_load_le32(data + 8U);
    uint32_t exp_crc = fci_load_le32(data + 12U);
    if (magic != SC_MAGIC || version != SC_VERSION || count > SC_MAX_ENTRIES) {
        free(data);
        return;
    }
    uint32_t got_crc = fci_crc32c(data + SC_HEADER_SIZE, len - SC_HEADER_SIZE);
    if (got_crc != exp_crc) {
        free(data);
        return;
    }

    size_t need_cap = SC_INIT_CAP;
    while (need_cap < (size_t)count * 2U) {
        need_cap *= 2U;
    }
    if (!sc_grow(sc, need_cap)) {
        free(data);
        return;
    }

    size_t off = SC_HEADER_SIZE;
    for (uint32_t i = 0; i < count; ++i) {
        /* Record: path_len(4) + size(8) + mtime_ns(8) + digest(32) + path(path_len) */
        if (off + 52U > len) {
            break;
        }
        uint32_t plen = fci_load_le32(data + off);
        uint64_t sz   = fci_load_le64(data + off + 4U);
        int64_t  mt   = (int64_t)fci_load_le64(data + off + 12U);
        fci_digest_t dig;
        memcpy(dig.bytes, data + off + 20U, 32U);
        off += 52U;
        if (plen == 0 || plen >= FCI_MAX_PATH || off + (size_t)plen > len) {
            break;
        }
        (void)sc_upsert_unlocked(sc, (const char *)(data + off), plen, sz, mt, &dig);
        off += (size_t)plen;
    }
    free(data);
}

fci_statcache_t *fci_statcache_open(const char *file_path) {
    fci_statcache_t *sc = (fci_statcache_t *)calloc(1U, sizeof(fci_statcache_t));
    if (sc == NULL) {
        return NULL;
    }
    sc->mu = fci_mutex_create();
    if (sc->mu == NULL) {
        free(sc);
        return NULL;
    }
    if (file_path != NULL && file_path[0] != '\0') {
        size_t len = strlen(file_path);
        if (len < sizeof(sc->file_path)) {
            memcpy(sc->file_path, file_path, len + 1U);
        }
    }
    sc_load_file(sc);
    return sc;
}

fci_status_t fci_statcache_hash_file(fci_statcache_t *sc,
                                     const char *file_path,
                                     fci_digest_t *out,
                                     uint64_t *bytes_out,
                                     bool *hit_out,
                                     fci_err_t *err) {
    if (hit_out != NULL) {
        *hit_out = false;
    }
    if (file_path == NULL || out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid statcache_hash_file arguments");
    }
    if (sc == NULL) {
        return fci_blake3_file(file_path, out, bytes_out, err);
    }

    fci_stat_t fst;
    fci_status_t st = fci_stat(file_path, &fst);
    if (st != FCI_OK || !fst.exists || fst.is_dir) {
        return fci_err_set(err, FCI_ERR_NOTFOUND, "file not found: %s", file_path);
    }

    size_t plen_sz = strlen(file_path);
    if (plen_sz > 0 && plen_sz < FCI_MAX_PATH) {
        uint32_t plen = (uint32_t)plen_sz;
        uint64_t h    = fci_mix64(file_path, plen, SC_HASH_SEED);

        fci_mutex_lock(sc->mu);
        sc_slot_t *slot = sc_find_slot(sc, file_path, plen, h);
        if (slot != NULL && slot->size == fst.size && slot->mtime_ns == fst.mtime_ns) {
            *out = slot->digest;
            sc->hits++;
            fci_mutex_unlock(sc->mu);
            if (bytes_out != NULL) *bytes_out = fst.size;
            if (hit_out != NULL)   *hit_out   = true;
            return FCI_OK;
        }
        sc->misses++;
        fci_mutex_unlock(sc->mu);
    }

    uint64_t     nb = 0;
    fci_digest_t dig;
    st = fci_blake3_file(file_path, &dig, &nb, err);
    if (st != FCI_OK) {
        return st;
    }

    if (plen_sz > 0 && plen_sz < FCI_MAX_PATH) {
        fci_mutex_lock(sc->mu);
        if (sc_upsert_unlocked(sc, file_path, (uint32_t)plen_sz, nb, fst.mtime_ns, &dig)) {
            sc->dirty = true;
        }
        fci_mutex_unlock(sc->mu);
    }

    *out = dig;
    if (bytes_out != NULL) {
        *bytes_out = nb;
    }
    return FCI_OK;
}

void fci_statcache_stats(fci_statcache_t *sc, fci_statcache_stats_t *out) {
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (sc == NULL) {
        return;
    }
    fci_mutex_lock(sc->mu);
    out->hits    = sc->hits;
    out->misses  = sc->misses;
    out->entries = sc->count;
    fci_mutex_unlock(sc->mu);
}

fci_status_t fci_statcache_flush(fci_statcache_t *sc, fci_err_t *err) {
    if (sc == NULL || sc->file_path[0] == '\0') {
        return FCI_OK;
    }
    fci_mutex_lock(sc->mu);
    if (!sc->dirty) {
        fci_mutex_unlock(sc->mu);
        return FCI_OK;
    }

    size_t total = SC_HEADER_SIZE;
    for (size_t i = 0; i < sc->cap; ++i) {
        if (sc->slots[i].path != NULL) {
            total += 52U + (size_t)sc->slots[i].path_len;
        }
    }
    if (total > SC_MAX_FILE) {
        fci_mutex_unlock(sc->mu);
        return FCI_OK; /* skip oversized flush gracefully */
    }

    uint8_t *buf = (uint8_t *)malloc(total);
    if (buf == NULL) {
        fci_mutex_unlock(sc->mu);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM serializing statcache");
    }

    size_t   off     = SC_HEADER_SIZE;
    uint32_t written = 0;
    for (size_t i = 0; i < sc->cap; ++i) {
        const sc_slot_t *s = &sc->slots[i];
        if (s->path == NULL) {
            continue;
        }
        fci_store_le32(buf + off, s->path_len);
        fci_store_le64(buf + off + 4U, s->size);
        fci_store_le64(buf + off + 12U, (uint64_t)s->mtime_ns);
        memcpy(buf + off + 20U, s->digest.bytes, 32U);
        memcpy(buf + off + 52U, s->path, s->path_len);
        off += 52U + (size_t)s->path_len;
        written++;
    }

    uint32_t crc = fci_crc32c(buf + SC_HEADER_SIZE, off - SC_HEADER_SIZE);
    fci_store_le32(buf + 0U, SC_MAGIC);
    fci_store_le32(buf + 4U, SC_VERSION);
    fci_store_le32(buf + 8U, written);
    fci_store_le32(buf + 12U, crc);
    sc->dirty = false;
    fci_mutex_unlock(sc->mu);

    fci_status_t st = fci_write_file_atomic(sc->file_path, buf, off, 0644U, err);
    free(buf);
    return st;
}

void fci_statcache_close(fci_statcache_t *sc) {
    if (sc == NULL) {
        return;
    }
    (void)fci_statcache_flush(sc, NULL);
    for (size_t i = 0; i < sc->cap; ++i) {
        free(sc->slots[i].path);
    }
    free(sc->slots);
    fci_mutex_destroy(sc->mu);
    free(sc);
}
