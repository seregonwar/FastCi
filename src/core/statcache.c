/* FastCi - Persistent keyed-BLAKE3 stat+content cache implementation.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#  define _DARWIN_C_SOURCE 1 /* expose flock(2)/LOCK_EX hidden by strict POSIX */
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L
#endif
#include "fastci/statcache.h"
#include "fastci/os.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#if defined(FCI_OS_WINDOWS)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <winioctl.h>
#  include "win_wide.h"
#else
#  include <sys/types.h>
#  include <sys/stat.h>
#  include <sys/file.h>
#  include <fcntl.h>
#  include <unistd.h>
#endif

#define SC_SAMPLE_TAG "fci-sc-mac-v1"

enum {
    SC_MAGIC           = 0x32534346U, /* "FCS2" */
    SC_VERSION         = 5U,
    SC_HEADER_SIZE     = 48U, /* magic(4)+ver(4)+count(4)+crc(4)+sample_key(32) */
    SC_RECORD_FIXED    = 96U, /* plen(4)+size(8)+mt(8)+ct(8)+ino(8)+chg(8)+flags(4)+mac(16)+dig(32) */
    SC_MAC_LEN         = 16U,
    SC_FLAG_HAS_MAC    = 1U,
    SC_FLAG_EXACT_META = 2U,
    SC_SAMPLE_SLICE    = 1024U,
    SC_SAMPLE_MAX      = 4096U, /* <= 4 KiB hashed in full; > 4 KiB: head+mid+tail+secret 1 KiB (1x 4-way SIMD batch) */
    SC_SAMPLE_TRAILER  = (unsigned)(sizeof(SC_SAMPLE_TAG) - 1U) + 8U, /* domain tag + le64 file_size */
    SC_MAX_ENTRIES     = 65536U,
    SC_INIT_CAP        = 256U,
    SC_MAX_FILE        = 16U * 1024U * 1024U
};

#define SC_HASH_SEED 0x517CC1B727220A95ULL

typedef struct {
    char        *path;
    uint32_t     path_len;
    uint8_t      path_owned; /* 1 = individual malloc, 0 = points into sc->path_arena */
    uint64_t     path_hash;
    uint64_t     size;
    int64_t      mtime_ns;
    int64_t      ctime_ns;
    uint64_t     inode_id;
    uint64_t     change_id;
    uint32_t     flags;
    uint8_t      sample_mac[SC_MAC_LEN];
    fci_digest_t digest;
} sc_slot_t;

struct fci_statcache {
    char                   file_path[FCI_MAX_PATH];
    uint8_t                sample_key[FCI_BLAKE3_OUT_LEN]; /* immutable after open */
    bool                   has_sample_key;
    sc_slot_t             *slots;
    char                  *path_arena;
    size_t                 cap;
    size_t                 count;
    uint64_t               hits;
    uint64_t               misses;
    uint64_t               verified_hits;
    uint64_t               tamper_detected;
    fci_statcache_verify_t default_verify;
    bool                   dirty;
    bool                   loaded_checked;
    bool                   loaded_exists;
    uint64_t               loaded_size;
    int64_t                loaded_mtime_ns;
    int64_t                loaded_ctime_ns;
    uint64_t               loaded_inode_id;
    fci_mutex_t           *mu;
};

bool fci_statcache_verify_from_name(const char *name, fci_statcache_verify_t *out) {
    if (name == NULL || out == NULL || name[0] == '\0') {
        return false;
    }
    if (strcmp(name, "fast") == 0 || strcmp(name, "stat") == 0) {
        *out = FCI_STATCACHE_FAST;
        return true;
    }
    if (strcmp(name, "sample") == 0 || strcmp(name, "crc") == 0 || strcmp(name, "sampled") == 0) {
        *out = FCI_STATCACHE_SAMPLE;
        return true;
    }
    if (strcmp(name, "strict") == 0 || strcmp(name, "full") == 0 || strcmp(name, "blake3") == 0) {
        *out = FCI_STATCACHE_STRICT;
        return true;
    }
    return false;
}

const char *fci_statcache_verify_name(fci_statcache_verify_t mode) {
    switch (mode) {
    case FCI_STATCACHE_SAMPLE: return "sample";
    case FCI_STATCACHE_STRICT: return "strict";
    case FCI_STATCACHE_FAST:
    default:                   return "fast";
    }
}

static bool sc_mac_eq(const uint8_t a[SC_MAC_LEN], const uint8_t b[SC_MAC_LEN]) {
    uint8_t diff = 0U;
    for (size_t i = 0U; i < (size_t)SC_MAC_LEN; ++i) {
        diff |= (uint8_t)(a[i] ^ b[i]);
    }
    return diff == 0U;
}

/* Files written twice within one filesystem clock tick can keep an identical
 * (size, mtime, ctime, inode, change_id) tuple; ccache refuses its metadata-only
 * fast path for freshly created headers for the same race. Treat recently
 * timestamped files conservatively on every FAST verification path. */
static bool sc_meta_is_recent(const fci_stat_t *fst) {
    if (fst == NULL) {
        return true;
    }
    int64_t now_ns = fci_wall_time_ms() * 1000000LL;
    int64_t newest = (fst->mtime_ns > fst->ctime_ns) ? fst->mtime_ns : fst->ctime_ns;
    return newest <= 0 || newest > now_ns || (now_ns - newest) < 2000000000LL;
}

static uint64_t sc_secret_interior_offset(const uint8_t sample_key[FCI_BLAKE3_OUT_LEN],
                                          const char *path, size_t path_len,
                                          uint64_t file_size, int64_t mtime_ns) {
    uint64_t lo   = (uint64_t)SC_SAMPLE_SLICE;
    uint64_t span = (file_size > 2U * (uint64_t)SC_SAMPLE_SLICE)
                    ? (file_size - 2U * (uint64_t)SC_SAMPLE_SLICE) : 1U;
    uint64_t k0   = fci_load_le64(sample_key + 0U) ^ file_size;
    uint64_t k1   = fci_load_le64(sample_key + 8U) ^ (uint64_t)mtime_ns;
    uint64_t k2   = fci_load_le64(sample_key + 16U);
    uint64_t h    = fci_mix64(path, path_len, k0 ^ (k1 * 0x9E3779B97F4A7C15ULL));
    h ^= k2;
    h ^= (h >> 30);
    h *= 0xBF58476D1CE4E5B9ULL;
    h ^= (h >> 27);
    h *= 0x94D049BB133111EBULL;
    h ^= (h >> 31);
    return lo + (h % span);
}

/* Authenticate sample bytes with official keyed BLAKE3-256 (128-bit truncated MAC).
 * Appending the 21-byte domain+size trailer after sample_len bytes guarantees that
 * when sample_len == 4096 (4 full BLAKE3 chunks) on an 8-byte aligned buffer, the
 * single fci_blake3_keyed call (4117 > 4096 bytes) hits the 4-way SIMD kernel in
 * one parallel batch. */
static void sc_compute_sample_mac_aligned(const uint8_t sample_key[FCI_BLAKE3_OUT_LEN],
                                          uint64_t file_size,
                                          uint8_t *buf_with_room, size_t sample_len,
                                          uint8_t mac_out[SC_MAC_LEN]) {
    static const char k_tag[] = SC_SAMPLE_TAG;
    const size_t      tag_len = sizeof(k_tag) - 1U;
    memcpy(buf_with_room + sample_len, k_tag, tag_len);
    fci_store_le64(buf_with_room + sample_len + tag_len, file_size);
    fci_digest_t d;
    fci_blake3_keyed(sample_key, buf_with_room, sample_len + tag_len + 8U, &d);
    memcpy(mac_out, d.bytes, (size_t)SC_MAC_LEN);
}

static void sc_compute_empty_sample_mac(const uint8_t sample_key[FCI_BLAKE3_OUT_LEN],
                                        uint8_t mac_out[SC_MAC_LEN]) {
    uint64_t z[4];
    sc_compute_sample_mac_aligned(sample_key, 0U, (uint8_t *)z, 0U, mac_out);
}

/* Sample entire file when <= 4 KiB, or head + middle + tail + per-cache secret
 * interior 1 KiB window when > 4 KiB, and authenticate with 4-way SIMD keyed BLAKE3.
 * Eliminates linear CRC32C collision forgery and predictable interior-hole gaps. */
#if defined(FCI_OS_WINDOWS)
static bool sc_sample_handle_mac(HANDLE h, const uint8_t sample_key[FCI_BLAKE3_OUT_LEN],
                                 const char *path, size_t path_len,
                                 uint64_t file_size, int64_t mtime_ns,
                                 uint8_t mac_out[SC_MAC_LEN]) {
    if (mac_out == NULL) {
        return false;
    }
    if (file_size == 0U) {
        sc_compute_empty_sample_mac(sample_key, mac_out);
        return true;
    }
    uint64_t buf_storage[(SC_SAMPLE_MAX + SC_SAMPLE_TRAILER + 8U) / 8U];
    uint8_t *buf        = (uint8_t *)buf_storage;
    size_t   total_read = 0U;
    if (file_size <= (uint64_t)SC_SAMPLE_MAX) {
        LARGE_INTEGER zero;
        zero.QuadPart = 0;
        if (!SetFilePointerEx(h, zero, NULL, FILE_BEGIN)) {
            return false;
        }
        while (total_read < (size_t)file_size) {
            DWORD got  = 0;
            DWORD want = (DWORD)((size_t)file_size - total_read);
            if (!ReadFile(h, buf + total_read, want, &got, NULL) || got == 0U) {
                return false;
            }
            total_read += (size_t)got;
        }
    } else {
        uint64_t offsets[4];
        offsets[0] = 0U;
        offsets[1] = (file_size / 2U) - ((uint64_t)SC_SAMPLE_SLICE / 2U);
        offsets[2] = file_size - (uint64_t)SC_SAMPLE_SLICE;
        offsets[3] = sc_secret_interior_offset(sample_key, path, path_len, file_size, mtime_ns);
        for (size_t s = 0; s < 4U; ++s) {
            LARGE_INTEGER li;
            li.QuadPart = (LONGLONG)offsets[s];
            if (!SetFilePointerEx(h, li, NULL, FILE_BEGIN)) {
                return false;
            }
            size_t slice_read = 0U;
            while (slice_read < (size_t)SC_SAMPLE_SLICE) {
                DWORD got  = 0;
                DWORD want = (DWORD)((size_t)SC_SAMPLE_SLICE - slice_read);
                if (!ReadFile(h, buf + total_read + slice_read, want, &got, NULL) || got == 0U) {
                    return false;
                }
                slice_read += (size_t)got;
            }
            total_read += slice_read;
        }
    }
    sc_compute_sample_mac_aligned(sample_key, file_size, buf, total_read, mac_out);
    return true;
}

static bool sc_stat_win_handle(HANDLE h, fci_stat_t *out) {
    memset(out, 0, sizeof(*out));
    BY_HANDLE_FILE_INFORMATION bhfi;
    if (!GetFileInformationByHandle(h, &bhfi)) {
        return false;
    }
    const uint64_t epoch_diff = 116444736000000000ULL;
    ULARGE_INTEGER sz, mt, ct;
    sz.LowPart   = bhfi.nFileSizeLow;
    sz.HighPart  = bhfi.nFileSizeHigh;
    mt.LowPart   = bhfi.ftLastWriteTime.dwLowDateTime;
    mt.HighPart  = bhfi.ftLastWriteTime.dwHighDateTime;
    ct.LowPart   = bhfi.ftCreationTime.dwLowDateTime;
    ct.HighPart  = bhfi.ftCreationTime.dwHighDateTime;
    out->exists   = true;
    out->is_dir   = (bhfi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    out->size     = (uint64_t)sz.QuadPart;
    out->mtime_ns = (mt.QuadPart > epoch_diff)
                    ? (int64_t)((mt.QuadPart - epoch_diff) * 100ULL) : 0;
    out->ctime_ns = (ct.QuadPart > epoch_diff)
                    ? (int64_t)((ct.QuadPart - epoch_diff) * 100ULL) : 0;
    out->inode_id = (((uint64_t)bhfi.dwVolumeSerialNumber) << 32) ^
                    ((((uint64_t)bhfi.nFileIndexHigh) << 32) |
                     (uint64_t)bhfi.nFileIndexLow);
    out->mode     = out->is_dir ? 0755U : 0644U;

    unsigned char usn_buf[1024];
    DWORD         usn_bytes = 0;
    if (DeviceIoControl(h, FSCTL_READ_FILE_USN_DATA, NULL, 0U,
                        usn_buf, (DWORD)sizeof(usn_buf), &usn_bytes, NULL) &&
        usn_bytes >= 32U) {
        uint64_t usn = 0U;
        memcpy(&usn, usn_buf + 24U, 8U);
        if (usn != 0U) {
            out->change_id      = usn;
            out->identity_exact = true;
        }
    }
    return true;
}
#else
static bool sc_pread_exact(int fd, uint8_t *dst, size_t need, off_t off) {
    size_t done = 0U;
    while (done < need) {
        ssize_t r = pread(fd, dst + done, need - done, off + (off_t)done);
        if (r < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (r == 0) {
            return false;
        }
        done += (size_t)r;
    }
    return true;
}

static bool sc_sample_fd_mac(int fd, const uint8_t sample_key[FCI_BLAKE3_OUT_LEN],
                             const char *path, size_t path_len,
                             uint64_t file_size, int64_t mtime_ns,
                             uint8_t mac_out[SC_MAC_LEN]) {
    if (mac_out == NULL) {
        return false;
    }
    if (file_size == 0U) {
        sc_compute_empty_sample_mac(sample_key, mac_out);
        return true;
    }
    uint64_t buf_storage[(SC_SAMPLE_MAX + SC_SAMPLE_TRAILER + 8U) / 8U];
    uint8_t *buf        = (uint8_t *)buf_storage;
    size_t   total_read = 0U;
    if (file_size <= (uint64_t)SC_SAMPLE_MAX) {
        if (!sc_pread_exact(fd, buf, (size_t)file_size, 0)) {
            return false;
        }
        total_read = (size_t)file_size;
    } else {
        off_t offsets[4];
        offsets[0] = 0;
        offsets[1] = (off_t)((file_size / 2U) - ((uint64_t)SC_SAMPLE_SLICE / 2U));
        offsets[2] = (off_t)(file_size - (uint64_t)SC_SAMPLE_SLICE);
        offsets[3] = (off_t)sc_secret_interior_offset(sample_key, path, path_len,
                                                      file_size, mtime_ns);
        for (size_t s = 0; s < 4U; ++s) {
            if (!sc_pread_exact(fd, buf + total_read, (size_t)SC_SAMPLE_SLICE, offsets[s])) {
                return false;
            }
            total_read += (size_t)SC_SAMPLE_SLICE;
        }
    }
    sc_compute_sample_mac_aligned(sample_key, file_size, buf, total_read, mac_out);
    return true;
}

static bool sc_stat_posix_fd(int fd, fci_stat_t *out) {
    memset(out, 0, sizeof(*out));
    struct stat sb;
    if (fstat(fd, &sb) != 0) {
        return false;
    }
    out->exists   = true;
    out->is_dir   = S_ISDIR(sb.st_mode);
    out->size     = (uint64_t)sb.st_size;
    out->mode     = (uint32_t)(sb.st_mode & 07777U);
    out->inode_id = (((uint64_t)sb.st_dev) << 32) ^ (uint64_t)sb.st_ino;
#  if defined(FCI_OS_MACOS)
    out->mtime_ns = (int64_t)sb.st_mtimespec.tv_sec * 1000000000LL + (int64_t)sb.st_mtimespec.tv_nsec;
    out->ctime_ns = (int64_t)sb.st_ctimespec.tv_sec * 1000000000LL + (int64_t)sb.st_ctimespec.tv_nsec;
#  else
    out->mtime_ns = (int64_t)sb.st_mtim.tv_sec * 1000000000LL + (int64_t)sb.st_mtim.tv_nsec;
    out->ctime_ns = (int64_t)sb.st_ctim.tv_sec * 1000000000LL + (int64_t)sb.st_ctim.tv_nsec;
#  endif
    out->identity_exact = true;
    return S_ISREG(sb.st_mode);
}
#endif

static bool sc_sample_file_mac(const uint8_t sample_key[FCI_BLAKE3_OUT_LEN],
                               const char *path, size_t path_len,
                               uint64_t file_size, int64_t mtime_ns,
                               uint8_t mac_out[SC_MAC_LEN]) {
    if (mac_out == NULL) {
        return false;
    }
    if (file_size == 0U) {
        sc_compute_empty_sample_mac(sample_key, mac_out);
        return true;
    }

#if defined(FCI_OS_WINDOWS)
    HANDLE h = fci_win_open_file(path, GENERIC_READ,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 OPEN_EXISTING,
                                 FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    bool ok = sc_sample_handle_mac(h, sample_key, path, path_len, file_size, mtime_ns, mac_out);
    CloseHandle(h);
    return ok;
#else
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    bool ok = sc_sample_fd_mac(fd, sample_key, path, path_len, file_size, mtime_ns, mac_out);
    (void)close(fd);
    return ok;
#endif
}

/* Identical keyed-BLAKE3 sample MAC computed directly from an in-memory buffer. */
static void sc_sample_buf_mac(const uint8_t sample_key[FCI_BLAKE3_OUT_LEN],
                              const char *path, size_t path_len,
                              int64_t mtime_ns,
                              const uint8_t *data, size_t len,
                              uint8_t mac_out[SC_MAC_LEN]) {
    if (len == 0U || data == NULL) {
        sc_compute_empty_sample_mac(sample_key, mac_out);
        return;
    }
    uint64_t buf_storage[(SC_SAMPLE_MAX + SC_SAMPLE_TRAILER + 8U) / 8U];
    uint8_t *buf = (uint8_t *)buf_storage;
    if (len <= (size_t)SC_SAMPLE_MAX) {
        memcpy(buf, data, len);
        sc_compute_sample_mac_aligned(sample_key, (uint64_t)len, buf, len, mac_out);
        return;
    }
    size_t   mid = (len / 2U) - ((size_t)SC_SAMPLE_SLICE / 2U);
    uint64_t sec = sc_secret_interior_offset(sample_key, path, path_len, (uint64_t)len, mtime_ns);
    memcpy(buf + 0U * (size_t)SC_SAMPLE_SLICE, data, (size_t)SC_SAMPLE_SLICE);
    memcpy(buf + 1U * (size_t)SC_SAMPLE_SLICE, data + mid, (size_t)SC_SAMPLE_SLICE);
    memcpy(buf + 2U * (size_t)SC_SAMPLE_SLICE,
           data + (len - (size_t)SC_SAMPLE_SLICE), (size_t)SC_SAMPLE_SLICE);
    memcpy(buf + 3U * (size_t)SC_SAMPLE_SLICE, data + (size_t)sec, (size_t)SC_SAMPLE_SLICE);
    sc_compute_sample_mac_aligned(sample_key, (uint64_t)len, buf, (size_t)SC_SAMPLE_MAX, mac_out);
}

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
                               uint64_t size, int64_t mtime_ns, int64_t ctime_ns,
                               uint64_t inode_id, uint64_t change_id,
                               const uint8_t sample_mac[SC_MAC_LEN], uint32_t flags,
                               const fci_digest_t *digest) {
    uint64_t   h = fci_mix64(path, path_len, SC_HASH_SEED);
    sc_slot_t *s = sc_find_slot(sc, path, path_len, h);
    if (s != NULL) {
        s->size      = size;
        s->mtime_ns  = mtime_ns;
        s->ctime_ns  = ctime_ns;
        s->inode_id  = inode_id;
        s->change_id = change_id;
        s->flags     = flags;
        if (sample_mac != NULL) {
            memcpy(s->sample_mac, sample_mac, (size_t)SC_MAC_LEN);
        } else {
            memset(s->sample_mac, 0, (size_t)SC_MAC_LEN);
        }
        s->digest = *digest;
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
    sc->slots[pos].path       = dup;
    sc->slots[pos].path_len   = path_len;
    sc->slots[pos].path_owned = 1U;
    sc->slots[pos].path_hash  = h;
    sc->slots[pos].size       = size;
    sc->slots[pos].mtime_ns   = mtime_ns;
    sc->slots[pos].ctime_ns   = ctime_ns;
    sc->slots[pos].inode_id   = inode_id;
    sc->slots[pos].change_id  = change_id;
    sc->slots[pos].flags      = flags;
    if (sample_mac != NULL) {
        memcpy(sc->slots[pos].sample_mac, sample_mac, (size_t)SC_MAC_LEN);
    } else {
        memset(sc->slots[pos].sample_mac, 0, (size_t)SC_MAC_LEN);
    }
    sc->slots[pos].digest = *digest;
    sc->count++;
    return true;
}

static bool sc_insert_arena_unlocked(fci_statcache_t *sc, char *arena_path, uint32_t path_len,
                                     uint64_t size, int64_t mtime_ns, int64_t ctime_ns,
                                     uint64_t inode_id, uint64_t change_id,
                                     const uint8_t sample_mac[SC_MAC_LEN], uint32_t flags,
                                     const fci_digest_t *digest) {
    uint64_t   h = fci_mix64(arena_path, path_len, SC_HASH_SEED);
    sc_slot_t *s = sc_find_slot(sc, arena_path, path_len, h);
    if (s != NULL) {
        s->size      = size;
        s->mtime_ns  = mtime_ns;
        s->ctime_ns  = ctime_ns;
        s->inode_id  = inode_id;
        s->change_id = change_id;
        s->flags     = flags;
        if (sample_mac != NULL) {
            memcpy(s->sample_mac, sample_mac, (size_t)SC_MAC_LEN);
        } else {
            memset(s->sample_mac, 0, (size_t)SC_MAC_LEN);
        }
        s->digest = *digest;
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
    size_t mask = sc->cap - 1U;
    size_t pos  = (size_t)(h & mask);
    while (sc->slots[pos].path != NULL) {
        pos = (pos + 1U) & mask;
    }
    sc->slots[pos].path       = arena_path;
    sc->slots[pos].path_len   = path_len;
    sc->slots[pos].path_owned = 0U;
    sc->slots[pos].path_hash  = h;
    sc->slots[pos].size       = size;
    sc->slots[pos].mtime_ns   = mtime_ns;
    sc->slots[pos].ctime_ns   = ctime_ns;
    sc->slots[pos].inode_id   = inode_id;
    sc->slots[pos].change_id  = change_id;
    sc->slots[pos].flags      = flags;
    if (sample_mac != NULL) {
        memcpy(sc->slots[pos].sample_mac, sample_mac, (size_t)SC_MAC_LEN);
    } else {
        memset(sc->slots[pos].sample_mac, 0, (size_t)SC_MAC_LEN);
    }
    sc->slots[pos].digest = *digest;
    sc->count++;
    return true;
}

static void sc_load_file(fci_statcache_t *sc) {
    if (sc->file_path[0] == '\0') {
        return;
    }
    uint8_t   *data = NULL;
    size_t     len  = 0;
    fci_stat_t lmeta;
    memset(&lmeta, 0, sizeof(lmeta));
    fci_status_t rst = fci_read_file_meta(sc->file_path, SC_MAX_FILE, &data, &len, &lmeta, NULL);
    if (rst != FCI_OK) {
        if (rst == FCI_ERR_NOTFOUND) {
            sc->loaded_checked = true;
            sc->loaded_exists  = false;
        }
        return;
    }
    if (lmeta.exists && !lmeta.is_dir) {
        sc->loaded_checked  = true;
        sc->loaded_exists   = true;
        sc->loaded_size     = lmeta.size;
        sc->loaded_mtime_ns = lmeta.mtime_ns;
        sc->loaded_ctime_ns = lmeta.ctime_ns;
        sc->loaded_inode_id = lmeta.inode_id;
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
    uint32_t got_crc = fci_crc32c(data + 16U, len - 16U);
    if (got_crc != exp_crc) {
        free(data);
        return;
    }
    memcpy(sc->sample_key, data + 16U, FCI_BLAKE3_OUT_LEN);
    sc->has_sample_key = true;

    /* Pre-scan total path bytes to pack all loaded paths into one contiguous arena. */
    size_t   arena_bytes = 0U;
    uint32_t valid_count = 0U;
    size_t   scan_off    = SC_HEADER_SIZE;
    for (uint32_t i = 0; i < count; ++i) {
        if (len - scan_off < SC_RECORD_FIXED) {
            break;
        }
        uint32_t plen  = fci_load_le32(data + scan_off);
        uint32_t flags = fci_load_le32(data + scan_off + 44U);
        scan_off += SC_RECORD_FIXED;
        if (plen == 0 || plen >= FCI_MAX_PATH ||
            (size_t)plen > len - scan_off ||
            (flags & 0x0000FFFCU) != 0U ||
            memchr(data + scan_off, '\0', (size_t)plen) != NULL) {
            break;
        }
        arena_bytes += (size_t)plen + 1U;
        scan_off += (size_t)plen;
        valid_count++;
    }
    /* Reject truncated/partial tail records and trailing garbage instead of
     * performing a best-effort partial load. */
    if (valid_count != count || scan_off != len) {
        free(data);
        return;
    }
    if (valid_count == 0U) {
        free(data);
        return;
    }

    size_t need_cap = SC_INIT_CAP;
    while (need_cap < (size_t)valid_count * 2U) {
        need_cap *= 2U;
    }
    if (!sc_grow(sc, need_cap)) {
        free(data);
        return;
    }
    char *arena = (char *)malloc(arena_bytes);
    if (arena == NULL) {
        free(data);
        return;
    }
    sc->path_arena = arena;

    size_t off   = SC_HEADER_SIZE;
    size_t a_off = 0U;
    for (uint32_t i = 0; i < valid_count; ++i) {
        uint32_t plen  = fci_load_le32(data + off + 0U);
        uint64_t sz    = fci_load_le64(data + off + 4U);
        int64_t  mt    = (int64_t)fci_load_le64(data + off + 12U);
        int64_t  ct    = (int64_t)fci_load_le64(data + off + 20U);
        uint64_t ino   = fci_load_le64(data + off + 28U);
        uint64_t chg   = fci_load_le64(data + off + 36U);
        uint32_t flags = fci_load_le32(data + off + 44U);
        uint8_t  smac[SC_MAC_LEN];
        memcpy(smac, data + off + 48U, (size_t)SC_MAC_LEN);
        fci_digest_t dig;
        memcpy(dig.bytes, data + off + 64U, 32U);
        off += SC_RECORD_FIXED;
        char *dst = arena + a_off;
        memcpy(dst, data + off, (size_t)plen);
        dst[plen] = '\0';
        a_off += (size_t)plen + 1U;
        (void)sc_insert_arena_unlocked(sc, dst, plen,
                                       sz, mt, ct, ino, chg, smac, flags, &dig);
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
    sc->default_verify = FCI_STATCACHE_SAMPLE;
    if (file_path != NULL && file_path[0] != '\0') {
        size_t len = strlen(file_path);
        if (len < sizeof(sc->file_path)) {
            memcpy(sc->file_path, file_path, len + 1U);
        }
    }
    sc_load_file(sc);
    if (!sc->has_sample_key) {
        fci_random_bytes(sc->sample_key, FCI_BLAKE3_OUT_LEN);
        sc->has_sample_key = true;
    }
    return sc;
}

void fci_statcache_set_verify(fci_statcache_t *sc, fci_statcache_verify_t mode) {
    if (sc == NULL) {
        return;
    }
    fci_mutex_lock(sc->mu);
    sc->default_verify = mode;
    fci_mutex_unlock(sc->mu);
}

fci_status_t fci_statcache_hash_file_ex(fci_statcache_t *sc,
                                        const char *file_path,
                                        fci_statcache_verify_t verify,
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
#if defined(FCI_OS_WINDOWS)
    /* Some Windows filesystems expose no reliable monotonic file id (USN can
     * be constant or unavailable). Never do a metadata-only hit there: sample
     * content as well. POSIX keeps the cheaper exact-ctime fast path. */
    if (verify == FCI_STATCACHE_FAST) {
        verify = FCI_STATCACHE_SAMPLE;
    }
#endif
    if (sc == NULL) {
        return fci_blake3_file(file_path, out, bytes_out, err);
    }

    fci_stat_t fst;
    memset(&fst, 0, sizeof(fst));
#if defined(FCI_OS_WINDOWS)
    HANDLE sample_h = INVALID_HANDLE_VALUE;
#else
    int sample_fd = -1;
#endif
    if (verify == FCI_STATCACHE_SAMPLE) {
        /* Single-open stat + sample fast path: avoids opening the file twice. */
#if defined(FCI_OS_WINDOWS)
        sample_h = fci_win_open_file(file_path, GENERIC_READ,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                     OPEN_EXISTING,
                                     FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN);
        if (sample_h == INVALID_HANDLE_VALUE || !sc_stat_win_handle(sample_h, &fst) ||
            !fst.exists || fst.is_dir) {
            if (sample_h != INVALID_HANDLE_VALUE) {
                CloseHandle(sample_h);
            }
            return fci_err_set(err, FCI_ERR_NOTFOUND, "file not found: %s", file_path);
        }
#else
        sample_fd = open(file_path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (sample_fd < 0 || !sc_stat_posix_fd(sample_fd, &fst) || !fst.exists || fst.is_dir) {
            if (sample_fd >= 0) {
                (void)close(sample_fd);
            }
            return fci_err_set(err, FCI_ERR_NOTFOUND, "file not found: %s", file_path);
        }
#endif
    } else {
        fci_status_t st = fci_stat_exact(file_path, &fst);
        if (st != FCI_OK || !fst.exists || fst.is_dir) {
            return fci_err_set(err, FCI_ERR_NOTFOUND, "file not found: %s", file_path);
        }
    }

    size_t   plen_sz       = strlen(file_path);
    bool     have_prev     = false;
    bool     have_cur_key  = false;
    bool     meta_same_mt  = false;
    /* FAST still records a sample MAC for recent files: a subsequent FAST
     * verification must sample-verify them until they age past the same-tick
     * guard instead of falling back to a rehash on every hit. */
    bool     need_sample   = (verify == FCI_STATCACHE_SAMPLE) ||
                             (verify == FCI_STATCACHE_FAST && sc_meta_is_recent(&fst));
    uint8_t  cur_key[FCI_BLAKE3_OUT_LEN];
    memset(cur_key, 0, sizeof(cur_key));
    uint8_t  sample_mac[SC_MAC_LEN];
    memset(sample_mac, 0, sizeof(sample_mac));
    uint32_t sample_flags  = 0U;
    fci_digest_t prev_dig;
    memset(&prev_dig, 0, sizeof(prev_dig));

    if (plen_sz > 0 && plen_sz < FCI_MAX_PATH) {
        uint32_t plen = (uint32_t)plen_sz;
        uint64_t h    = fci_mix64(file_path, plen, SC_HASH_SEED);

        fci_mutex_lock(sc->mu);
        memcpy(cur_key, sc->sample_key, sizeof(cur_key));
        have_cur_key = true;
        sc_slot_t *slot = sc_find_slot(sc, file_path, plen, h);
        if (slot != NULL) {
            have_prev    = true;
            prev_dig     = slot->digest;
            meta_same_mt = (slot->size == fst.size && slot->mtime_ns == fst.mtime_ns);

            bool meta_ok = meta_same_mt &&
                           slot->ctime_ns == fst.ctime_ns &&
                           slot->inode_id == fst.inode_id &&
                           slot->change_id == fst.change_id;
            bool exact_ok = meta_ok &&
                            (slot->flags & SC_FLAG_EXACT_META) != 0U &&
                            fst.identity_exact;

            if (verify == FCI_STATCACHE_FAST && exact_ok) {
                /* Recent files must verify the stored head/mid/tail MAC before
                 * trusting metadata alone; older files keep the zero-I/O fast path. */
                if (!sc_meta_is_recent(&fst)) {
                    *out = slot->digest;
                    sc->hits++;
                    fci_mutex_unlock(sc->mu);
                    if (bytes_out != NULL) *bytes_out = fst.size;
                    if (hit_out != NULL)   *hit_out   = true;
                    return FCI_OK;
                }
                if ((slot->flags & SC_FLAG_HAS_MAC) != 0U) {
                    uint8_t      exp_mac[SC_MAC_LEN];
                    fci_digest_t cand = slot->digest;
                    memcpy(exp_mac, slot->sample_mac, sizeof(exp_mac));
                    fci_mutex_unlock(sc->mu);

                    uint8_t got_mac[SC_MAC_LEN];
                    memset(got_mac, 0, sizeof(got_mac));
                    bool sampled = sc_sample_file_mac(cur_key, file_path, plen_sz,
                                                       fst.size, fst.mtime_ns, got_mac);
                    if (sampled && sc_mac_eq(got_mac, exp_mac)) {
                        fci_mutex_lock(sc->mu);
                        sc->hits++;
                        sc->verified_hits++;
                        fci_mutex_unlock(sc->mu);
                        *out = cand;
                        if (bytes_out != NULL) *bytes_out = fst.size;
                        if (hit_out != NULL)   *hit_out   = true;
                        return FCI_OK;
                    }
                    if (sampled) {
                        fci_mutex_lock(sc->mu);
                        sc->tamper_detected++;
                        fci_mutex_unlock(sc->mu);
                    }
                    fci_mutex_lock(sc->mu);
                }
            }
            if (verify == FCI_STATCACHE_SAMPLE && meta_ok &&
                (slot->flags & SC_FLAG_HAS_MAC) != 0U) {
                uint8_t      exp_mac[SC_MAC_LEN];
                memcpy(exp_mac, slot->sample_mac, sizeof(exp_mac));
                fci_digest_t cand = slot->digest;
                fci_mutex_unlock(sc->mu);

                uint8_t got_mac[SC_MAC_LEN];
                memset(got_mac, 0, sizeof(got_mac));
#if defined(FCI_OS_WINDOWS)
                bool sampled = sc_sample_handle_mac(sample_h, cur_key,
                                                    file_path, plen_sz,
                                                    fst.size, fst.mtime_ns, got_mac);
                CloseHandle(sample_h);
                sample_h = INVALID_HANDLE_VALUE;
#else
                bool sampled = sc_sample_fd_mac(sample_fd, cur_key,
                                                file_path, plen_sz,
                                                fst.size, fst.mtime_ns, got_mac);
                (void)close(sample_fd);
                sample_fd = -1;
#endif
                if (sampled && sc_mac_eq(got_mac, exp_mac)) {
                    fci_mutex_lock(sc->mu);
                    sc->hits++;
                    sc->verified_hits++;
                    fci_mutex_unlock(sc->mu);
                    *out = cand;
                    if (bytes_out != NULL) *bytes_out = fst.size;
                    if (hit_out != NULL)   *hit_out   = true;
                    return FCI_OK;
                }
                /* Sample mismatch (or transient sample failure) on matching mtime+size.
                 * Only count tamper and cache got_mac when sampling succeeded. */
                fci_mutex_lock(sc->mu);
                sc->misses++;
                if (sampled) {
                    sc->tamper_detected++;
                }
                fci_mutex_unlock(sc->mu);
                if (sampled) {
                    memcpy(sample_mac, got_mac, sizeof(sample_mac));
                    sample_flags = SC_FLAG_HAS_MAC;
                }
                goto do_rehash;
            }
            if (meta_same_mt && !meta_ok) {
                sc->tamper_detected++;
            }
        }
        sc->misses++;
        fci_mutex_unlock(sc->mu);
    }

do_rehash:
    {
#if defined(FCI_OS_WINDOWS)
        if (sample_h != INVALID_HANDLE_VALUE) {
            if (need_sample && have_cur_key && sample_flags == 0U &&
                sc_sample_handle_mac(sample_h, cur_key,
                                     file_path, plen_sz,
                                     fst.size, fst.mtime_ns, sample_mac)) {
                sample_flags = SC_FLAG_HAS_MAC;
            }
            CloseHandle(sample_h);
            sample_h = INVALID_HANDLE_VALUE;
        }
#else
        if (sample_fd >= 0) {
            if (need_sample && have_cur_key && sample_flags == 0U &&
                sc_sample_fd_mac(sample_fd, cur_key,
                                 file_path, plen_sz,
                                 fst.size, fst.mtime_ns, sample_mac)) {
                sample_flags = SC_FLAG_HAS_MAC;
            }
            (void)close(sample_fd);
            sample_fd = -1;
        }
#endif
        uint64_t     nb = 0;
        fci_digest_t dig;
        fci_status_t st = fci_blake3_file(file_path, &dig, &nb, err);
        if (st != FCI_OK) {
            return st;
        }

        if (have_prev && meta_same_mt && verify == FCI_STATCACHE_STRICT &&
            !fci_digest_eq(&prev_dig, &dig)) {
            fci_mutex_lock(sc->mu);
            sc->tamper_detected++;
            fci_mutex_unlock(sc->mu);
        }

        if (need_sample && have_cur_key && sample_flags == 0U) {
            if (sc_sample_file_mac(cur_key, file_path, plen_sz,
                                   nb, fst.mtime_ns, sample_mac)) {
                sample_flags = SC_FLAG_HAS_MAC;
            }
        } else if (have_cur_key && sample_flags != 0U && nb != fst.size) {
            sample_flags = 0U;
            if (sc_sample_file_mac(cur_key, file_path, plen_sz,
                                   nb, fst.mtime_ns, sample_mac)) {
                sample_flags = SC_FLAG_HAS_MAC;
            }
        }

        if (plen_sz > 0 && plen_sz < FCI_MAX_PATH) {
            fci_mutex_lock(sc->mu);
            if ((sample_flags & SC_FLAG_HAS_MAC) != 0U &&
                memcmp(cur_key, sc->sample_key, sizeof(cur_key)) != 0) {
                /* A concurrent flush adopted a new key while we hashed; drop the
                 * stale-key MAC so the next lookup recomputes it cleanly. */
                sample_flags &= ~(uint32_t)SC_FLAG_HAS_MAC;
                memset(sample_mac, 0, sizeof(sample_mac));
            }
            uint32_t meta_flags = sample_flags |
                                  (fst.identity_exact ? SC_FLAG_EXACT_META : 0U);
            if (sc_upsert_unlocked(sc, file_path, (uint32_t)plen_sz,
                                   nb, fst.mtime_ns, fst.ctime_ns, fst.inode_id,
                                   fst.change_id, sample_mac, meta_flags, &dig)) {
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
}

fci_status_t fci_statcache_hash_file(fci_statcache_t *sc,
                                     const char *file_path,
                                     fci_digest_t *out,
                                     uint64_t *bytes_out,
                                     bool *hit_out,
                                     fci_err_t *err) {
    fci_statcache_verify_t mode = FCI_STATCACHE_FAST;
    if (sc != NULL) {
        fci_mutex_lock(sc->mu);
        mode = sc->default_verify;
        fci_mutex_unlock(sc->mu);
    }
    return fci_statcache_hash_file_ex(sc, file_path, mode, out, bytes_out, hit_out, err);
}

void fci_statcache_hash_buffer_ex(fci_statcache_t *sc,
                                  const char *file_path,
                                  const uint8_t *data, size_t len,
                                  const fci_stat_t *meta,
                                  fci_digest_t *out,
                                  bool *hit_out) {
    if (hit_out != NULL) {
        *hit_out = false;
    }
    if (out == NULL) {
        return;
    }
    if (sc == NULL || file_path == NULL || file_path[0] == '\0') {
        fci_blake3(data, len, out);
        return;
    }

    size_t plen_sz = strlen(file_path);
    if (plen_sz == 0U || plen_sz >= FCI_MAX_PATH) {
        fci_blake3(data, len, out);
        return;
    }

    fci_stat_t fst;
    if (meta != NULL) {
        fst = *meta;
    } else if (fci_stat_exact(file_path, &fst) != FCI_OK) {
        memset(&fst, 0, sizeof(fst));
    }
    if (!fst.exists || fst.is_dir || fst.size != (uint64_t)len) {
        fci_blake3(data, len, out);
        return;
    }

    uint32_t               plen         = (uint32_t)plen_sz;
    uint64_t               h            = fci_mix64(file_path, plen, SC_HASH_SEED);
    bool                   have_prev    = false;
    bool                   meta_same_mt = false;
    uint8_t                sample_mac[SC_MAC_LEN];
    memset(sample_mac, 0, sizeof(sample_mac));
    uint32_t               sample_flags = 0U;
    fci_statcache_verify_t verify       = FCI_STATCACHE_FAST;
    uint8_t                cur_key[FCI_BLAKE3_OUT_LEN];
    fci_digest_t           prev_dig;
    memset(&prev_dig, 0, sizeof(prev_dig));

    fci_mutex_lock(sc->mu);
    memcpy(cur_key, sc->sample_key, sizeof(cur_key));
    verify = sc->default_verify;
#if defined(FCI_OS_WINDOWS)
    if (verify == FCI_STATCACHE_FAST) {
        verify = FCI_STATCACHE_SAMPLE;
    }
#endif
    sc_slot_t *slot = sc_find_slot(sc, file_path, plen, h);
    if (slot != NULL) {
        have_prev    = true;
        prev_dig     = slot->digest;
        meta_same_mt = (slot->size == fst.size && slot->mtime_ns == fst.mtime_ns);

        bool meta_ok = meta_same_mt &&
                       slot->ctime_ns == fst.ctime_ns &&
                       slot->inode_id == fst.inode_id &&
                       slot->change_id == fst.change_id;
        bool exact_ok = meta_ok &&
                        (slot->flags & SC_FLAG_EXACT_META) != 0U &&
                        fst.identity_exact;

        if (verify == FCI_STATCACHE_FAST && exact_ok) {
            if (!sc_meta_is_recent(&fst)) {
                *out = slot->digest;
                sc->hits++;
                fci_mutex_unlock(sc->mu);
                if (hit_out != NULL) {
                    *hit_out = true;
                }
                return;
            }
            if ((slot->flags & SC_FLAG_HAS_MAC) != 0U) {
                uint8_t      exp_mac[SC_MAC_LEN];
                fci_digest_t cand = slot->digest;
                memcpy(exp_mac, slot->sample_mac, sizeof(exp_mac));
                fci_mutex_unlock(sc->mu);

                uint8_t got_mac[SC_MAC_LEN];
                sc_sample_buf_mac(cur_key, file_path, plen_sz, fst.mtime_ns,
                                  data, len, got_mac);
                if (sc_mac_eq(got_mac, exp_mac)) {
                    fci_mutex_lock(sc->mu);
                    sc->hits++;
                    sc->verified_hits++;
                    fci_mutex_unlock(sc->mu);
                    *out = cand;
                    if (hit_out != NULL) {
                        *hit_out = true;
                    }
                    return;
                }
                fci_mutex_lock(sc->mu);
                sc->misses++;
                sc->tamper_detected++;
                fci_mutex_unlock(sc->mu);
                memcpy(sample_mac, got_mac, sizeof(sample_mac));
                sample_flags = SC_FLAG_HAS_MAC;
                goto do_hash;
            }
            /* Recent file without a stored MAC: rehash instead of trusting
             * metadata that can be identical across same-tick rewrites. The
             * mutex is still held and falls through to the miss path below. */
        }
        if (verify == FCI_STATCACHE_SAMPLE && meta_ok &&
            (slot->flags & SC_FLAG_HAS_MAC) != 0U) {
            uint8_t      exp_mac[SC_MAC_LEN];
            memcpy(exp_mac, slot->sample_mac, sizeof(exp_mac));
            fci_digest_t cand = slot->digest;
            fci_mutex_unlock(sc->mu);

            uint8_t got_mac[SC_MAC_LEN];
            sc_sample_buf_mac(cur_key, file_path, plen_sz, fst.mtime_ns,
                              data, len, got_mac);
            if (sc_mac_eq(got_mac, exp_mac)) {
                fci_mutex_lock(sc->mu);
                sc->hits++;
                sc->verified_hits++;
                fci_mutex_unlock(sc->mu);
                *out = cand;
                if (hit_out != NULL) {
                    *hit_out = true;
                }
                return;
            }
            fci_mutex_lock(sc->mu);
            sc->misses++;
            sc->tamper_detected++;
            fci_mutex_unlock(sc->mu);
            memcpy(sample_mac, got_mac, sizeof(sample_mac));
            sample_flags = SC_FLAG_HAS_MAC;
            goto do_hash;
        }
        if (meta_same_mt && !meta_ok) {
            sc->tamper_detected++;
        }
    }
    sc->misses++;
    fci_mutex_unlock(sc->mu);

do_hash:
    {
        fci_digest_t dig;
        fci_blake3(data, len, &dig);

        if (have_prev && meta_same_mt && verify == FCI_STATCACHE_STRICT &&
            !fci_digest_eq(&prev_dig, &dig)) {
            fci_mutex_lock(sc->mu);
            sc->tamper_detected++;
            fci_mutex_unlock(sc->mu);
        }

        if ((verify == FCI_STATCACHE_SAMPLE ||
             (verify == FCI_STATCACHE_FAST && sc_meta_is_recent(&fst))) &&
            sample_flags == 0U) {
            sc_sample_buf_mac(cur_key, file_path, plen_sz, fst.mtime_ns,
                              data, len, sample_mac);
            sample_flags = SC_FLAG_HAS_MAC;
        }

        fci_mutex_lock(sc->mu);
        if ((sample_flags & SC_FLAG_HAS_MAC) != 0U &&
            memcmp(cur_key, sc->sample_key, sizeof(cur_key)) != 0) {
            sc_sample_buf_mac(sc->sample_key, file_path, plen_sz, fst.mtime_ns,
                              data, len, sample_mac);
        }
        uint32_t meta_flags = sample_flags |
                              (fst.identity_exact ? SC_FLAG_EXACT_META : 0U);
        if (sc_upsert_unlocked(sc, file_path, plen,
                               fst.size, fst.mtime_ns, fst.ctime_ns, fst.inode_id,
                               fst.change_id, sample_mac, meta_flags, &dig)) {
            sc->dirty = true;
        }
        fci_mutex_unlock(sc->mu);

        *out = dig;
    }
}

void fci_statcache_hash_buffer(fci_statcache_t *sc,
                               const char *file_path,
                               const uint8_t *data, size_t len,
                               fci_digest_t *out,
                               bool *hit_out) {
    fci_statcache_hash_buffer_ex(sc, file_path, data, len, NULL, out, hit_out);
}

void fci_statcache_get_sample_key(fci_statcache_t *sc, uint8_t key_out[FCI_BLAKE3_OUT_LEN]) {
    if (key_out == NULL) {
        return;
    }
    if (sc == NULL) {
        memset(key_out, 0, FCI_BLAKE3_OUT_LEN);
        return;
    }
    fci_mutex_lock(sc->mu);
    memcpy(key_out, sc->sample_key, FCI_BLAKE3_OUT_LEN);
    fci_mutex_unlock(sc->mu);
}

bool fci_statcache_get_record(fci_statcache_t *sc, const char *file_path,
                              fci_statcache_record_t *rec_out) {
    if (sc == NULL || file_path == NULL || file_path[0] == '\0' || rec_out == NULL) {
        return false;
    }
    size_t plen_sz = strlen(file_path);
    if (plen_sz == 0U || plen_sz >= FCI_MAX_PATH) {
        return false;
    }
    uint32_t plen = (uint32_t)plen_sz;
    uint64_t h    = fci_mix64(file_path, plen, SC_HASH_SEED);

    fci_mutex_lock(sc->mu);
    sc_slot_t *slot = sc_find_slot(sc, file_path, plen, h);
    if (slot == NULL) {
        fci_mutex_unlock(sc->mu);
        return false;
    }
    rec_out->size      = slot->size;
    rec_out->mtime_ns  = slot->mtime_ns;
    rec_out->ctime_ns  = slot->ctime_ns;
    rec_out->inode_id  = slot->inode_id;
    rec_out->change_id = slot->change_id;
    rec_out->flags     = slot->flags;
    memcpy(rec_out->sample_mac, slot->sample_mac, (size_t)SC_MAC_LEN);
    rec_out->digest = slot->digest;
    fci_mutex_unlock(sc->mu);
    return true;
}

void fci_statcache_set_user_flags(fci_statcache_t *sc, const char *file_path,
                                  uint32_t user_flags) {
    if (sc == NULL || file_path == NULL || file_path[0] == '\0') {
        return;
    }
    size_t plen_sz = strlen(file_path);
    if (plen_sz == 0U || plen_sz >= FCI_MAX_PATH) {
        return;
    }
    uint32_t plen  = (uint32_t)plen_sz;
    uint64_t h     = fci_mix64(file_path, plen, SC_HASH_SEED);
    uint32_t umask = user_flags & FCI_SC_USER_FLAG_MASK;

    fci_mutex_lock(sc->mu);
    sc_slot_t *slot = sc_find_slot(sc, file_path, plen, h);
    if (slot != NULL) {
        uint32_t nflags = (slot->flags & ~FCI_SC_USER_FLAG_MASK) | umask;
        if (nflags != slot->flags) {
            slot->flags = nflags;
            sc->dirty   = true;
        }
    }
    fci_mutex_unlock(sc->mu);
}

bool fci_statcache_verify_record(const char *file_path,
                                 const uint8_t sample_key[FCI_BLAKE3_OUT_LEN],
                                 fci_statcache_verify_t verify,
                                 const fci_statcache_record_t *rec) {
    if (file_path == NULL || file_path[0] == '\0' || rec == NULL ||
        fci_path_has_parent_ref(file_path)) {
        return false;
    }
    size_t plen_sz = strlen(file_path);
    if (plen_sz == 0U || plen_sz >= FCI_MAX_PATH) {
        return false;
    }
#if defined(FCI_OS_WINDOWS)
    if (verify == FCI_STATCACHE_FAST) {
        verify = FCI_STATCACHE_SAMPLE;
    }
#endif
    if (verify == FCI_STATCACHE_STRICT) {
        fci_digest_t cur;
        if (fci_blake3_file(file_path, &cur, NULL, NULL) != FCI_OK) {
            return false;
        }
        return fci_digest_eq(&cur, &rec->digest);
    }

    fci_stat_t fst;
    memset(&fst, 0, sizeof(fst));
    if (verify == FCI_STATCACHE_FAST) {
        if ((rec->flags & SC_FLAG_EXACT_META) == 0U) {
            return false;
        }
        if (fci_stat_exact(file_path, &fst) != FCI_OK ||
            !fst.exists || fst.is_dir || !fst.identity_exact) {
            return false;
        }
        if (fst.size != rec->size ||
            fst.mtime_ns != rec->mtime_ns ||
            fst.ctime_ns != rec->ctime_ns ||
            fst.inode_id != rec->inode_id ||
            fst.change_id != rec->change_id) {
            return false;
        }
        if (!sc_meta_is_recent(&fst)) {
            return true;
        }
        /* Recent FAST record: fall through and verify the stored sample MAC. */
    }

    if (sample_key == NULL || (rec->flags & SC_FLAG_HAS_MAC) == 0U) {
        return false;
    }
    uint8_t got_mac[SC_MAC_LEN];
    memset(got_mac, 0, sizeof(got_mac));
    bool ok = false;
#if defined(FCI_OS_WINDOWS)
    HANDLE h = fci_win_open_file(file_path, GENERIC_READ,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 OPEN_EXISTING,
                                 FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN);
    if (h != INVALID_HANDLE_VALUE) {
        if (sc_stat_win_handle(h, &fst) && fst.exists && !fst.is_dir &&
            fst.size == rec->size && fst.mtime_ns == rec->mtime_ns &&
            fst.ctime_ns == rec->ctime_ns && fst.inode_id == rec->inode_id &&
            fst.change_id == rec->change_id &&
            sc_sample_handle_mac(h, sample_key, file_path, plen_sz,
                                 fst.size, fst.mtime_ns, got_mac) &&
            sc_mac_eq(got_mac, rec->sample_mac)) {
            ok = true;
        }
        CloseHandle(h);
    }
#else
#  if defined(O_CLOEXEC)
    int fd = open(file_path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
#  else
    int fd = open(file_path, O_RDONLY | O_NONBLOCK);
#  endif
    if (fd >= 0) {
        if (sc_stat_posix_fd(fd, &fst) && fst.exists && !fst.is_dir &&
            fst.size == rec->size && fst.mtime_ns == rec->mtime_ns &&
            fst.ctime_ns == rec->ctime_ns && fst.inode_id == rec->inode_id &&
            fst.change_id == rec->change_id &&
            sc_sample_fd_mac(fd, sample_key, file_path, plen_sz,
                             fst.size, fst.mtime_ns, got_mac) &&
            sc_mac_eq(got_mac, rec->sample_mac)) {
            ok = true;
        }
        (void)close(fd);
    }
#endif
    return ok;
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
    out->hits            = sc->hits;
    out->misses          = sc->misses;
    out->verified_hits   = sc->verified_hits;
    out->tamper_detected = sc->tamper_detected;
    out->entries         = sc->count;
    fci_mutex_unlock(sc->mu);
}

#if defined(FCI_OS_WINDOWS)
typedef HANDLE sc_file_lock_t;
#define SC_FILE_LOCK_INVALID INVALID_HANDLE_VALUE
static sc_file_lock_t sc_file_lock_acquire(const char *path) {
    HANDLE h = fci_win_open_file(path, GENERIC_READ | GENERIC_WRITE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL);
    if (h == INVALID_HANDLE_VALUE) {
        return SC_FILE_LOCK_INVALID;
    }
    OVERLAPPED ov;
    memset(&ov, 0, sizeof(ov));
    if (!LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &ov)) {
        CloseHandle(h);
        return SC_FILE_LOCK_INVALID;
    }
    return h;
}
static void sc_file_lock_release(sc_file_lock_t h) {
    if (h == SC_FILE_LOCK_INVALID) {
        return;
    }
    OVERLAPPED ov;
    memset(&ov, 0, sizeof(ov));
    (void)UnlockFileEx(h, 0, 1, 0, &ov);
    CloseHandle(h);
}
#else
typedef int sc_file_lock_t;
#define SC_FILE_LOCK_INVALID (-1)
static sc_file_lock_t sc_file_lock_acquire(const char *path) {
    int fd = open(path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0) {
        return SC_FILE_LOCK_INVALID;
    }
    while (flock(fd, LOCK_EX) != 0) {
        if (errno == EINTR) {
            continue;
        }
        (void)close(fd);
        return SC_FILE_LOCK_INVALID;
    }
    return fd;
}
static void sc_file_lock_release(sc_file_lock_t fd) {
    if (fd == SC_FILE_LOCK_INVALID) {
        return;
    }
    (void)flock(fd, LOCK_UN);
    (void)close(fd);
}
#endif

/* Re-key one in-memory slot from old_key to new_key during a cold-start merge
 * when two processes opened an empty statcache independently and generated
 * distinct per-cache keys. Re-verifies both exact file metadata and the old
 * keyed MAC on a single open handle before computing the new MAC; fails closed
 * by clearing SC_FLAG_HAS_MAC if the file changed or cannot be read. */
static void sc_rekey_slot(sc_slot_t *s,
                          const uint8_t old_key[FCI_BLAKE3_OUT_LEN],
                          const uint8_t new_key[FCI_BLAKE3_OUT_LEN]) {
    if (s == NULL || s->path == NULL || (s->flags & SC_FLAG_HAS_MAC) == 0U) {
        return;
    }
    if (s->path[0] == '\0' || fci_path_has_parent_ref(s->path)) {
        memset(s->sample_mac, 0, (size_t)SC_MAC_LEN);
        s->flags &= ~(uint32_t)SC_FLAG_HAS_MAC;
        return;
    }
    if (s->size == 0U) {
        sc_compute_empty_sample_mac(new_key, s->sample_mac);
        return;
    }
    fci_stat_t fst;
    memset(&fst, 0, sizeof(fst));
    uint8_t old_mac[SC_MAC_LEN];
    uint8_t new_mac[SC_MAC_LEN];
    bool    ok = false;
#if defined(FCI_OS_WINDOWS)
    HANDLE h = fci_win_open_file(s->path, GENERIC_READ,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 OPEN_EXISTING,
                                 FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN);
    if (h != INVALID_HANDLE_VALUE) {
        if (sc_stat_win_handle(h, &fst) && fst.exists && !fst.is_dir &&
            fst.size == s->size && fst.mtime_ns == s->mtime_ns &&
            fst.ctime_ns == s->ctime_ns && fst.inode_id == s->inode_id &&
            fst.change_id == s->change_id &&
            sc_sample_handle_mac(h, old_key, s->path, (size_t)s->path_len,
                                 s->size, s->mtime_ns, old_mac) &&
            sc_mac_eq(old_mac, s->sample_mac) &&
            sc_sample_handle_mac(h, new_key, s->path, (size_t)s->path_len,
                                 s->size, s->mtime_ns, new_mac)) {
            ok = true;
        }
        CloseHandle(h);
    }
#else
    int fd = open(s->path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd >= 0) {
        if (sc_stat_posix_fd(fd, &fst) && fst.exists && !fst.is_dir &&
            fst.size == s->size && fst.mtime_ns == s->mtime_ns &&
            fst.ctime_ns == s->ctime_ns && fst.inode_id == s->inode_id &&
            fst.change_id == s->change_id &&
            sc_sample_fd_mac(fd, old_key, s->path, (size_t)s->path_len,
                             s->size, s->mtime_ns, old_mac) &&
            sc_mac_eq(old_mac, s->sample_mac) &&
            sc_sample_fd_mac(fd, new_key, s->path, (size_t)s->path_len,
                             s->size, s->mtime_ns, new_mac)) {
            ok = true;
        }
        (void)close(fd);
    }
#endif
    if (ok) {
        memcpy(s->sample_mac, new_mac, (size_t)SC_MAC_LEN);
    } else {
        memset(s->sample_mac, 0, (size_t)SC_MAC_LEN);
        s->flags &= ~(uint32_t)SC_FLAG_HAS_MAC;
    }
}

/* Best-effort merge of entries another process flushed after this instance
 * loaded. Keep our entry when both describe the same path; a later run
 * revalidates identity anyway. Without this, concurrent flushes overwrite
 * each other's hashes (last writer wins) and the statcache loses its value. */
static void sc_merge_disk_entries(fci_statcache_t *sc) {
    if (sc->file_path[0] == '\0') {
        return;
    }
    if (sc->loaded_checked) {
        fci_stat_t cur;
        memset(&cur, 0, sizeof(cur));
        if (fci_stat_exact(sc->file_path, &cur) == FCI_OK) {
            if (!cur.exists) {
                return;
            }
            if (sc->loaded_exists && !cur.is_dir &&
                cur.size == sc->loaded_size &&
                cur.mtime_ns == sc->loaded_mtime_ns &&
                cur.ctime_ns == sc->loaded_ctime_ns &&
                cur.inode_id != 0U && cur.inode_id == sc->loaded_inode_id) {
                return; /* On-disk file is identical to the snapshot we already loaded. */
            }
        }
    }
    fci_statcache_t *disk = fci_statcache_open(sc->file_path);
    if (disk == NULL) {
        return;
    }
    if (disk->count == 0U) {
        fci_statcache_close(disk);
        return;
    }
    bool same_key = (memcmp(disk->sample_key, sc->sample_key, FCI_BLAKE3_OUT_LEN) == 0);
    if (!same_key) {
        /* Adopt the already-persisted key on disk so all concurrent flushers
         * converge onto one canonical key with zero I/O for disk entries. */
        uint8_t old_key[FCI_BLAKE3_OUT_LEN];
        memcpy(old_key, sc->sample_key, sizeof(old_key));
        memcpy(sc->sample_key, disk->sample_key, FCI_BLAKE3_OUT_LEN);
        sc->has_sample_key = true;
        for (size_t i = 0; i < sc->cap; ++i) {
            if (sc->slots[i].path != NULL) {
                sc_rekey_slot(&sc->slots[i], old_key, sc->sample_key);
            }
        }
    }
    for (size_t i = 0; i < disk->cap; ++i) {
        const sc_slot_t *d = &disk->slots[i];
        if (d->path == NULL) {
            continue;
        }
        if (sc_find_slot(sc, d->path, d->path_len, d->path_hash) == NULL) {
            (void)sc_upsert_unlocked(sc, d->path, d->path_len, d->size, d->mtime_ns,
                                     d->ctime_ns, d->inode_id, d->change_id,
                                     d->sample_mac, d->flags, &d->digest);
        }
    }
    fci_statcache_close(disk);
}

fci_status_t fci_statcache_flush(fci_statcache_t *sc, fci_err_t *err) {
    if (sc == NULL || sc->file_path[0] == '\0') {
        return FCI_OK;
    }
    fci_mutex_lock(sc->mu);
    bool dirty = sc->dirty;
    fci_mutex_unlock(sc->mu);
    if (!dirty) {
        return FCI_OK;
    }

    /* Serialize merge+write across processes BEFORE acquiring sc->mu so lock
     * ordering is strictly file_lock -> sc->mu everywhere (prevents ABBA
     * deadlock if fci_write_file_atomic fails and re-marks sc->dirty). */
    sc_file_lock_t file_lock = SC_FILE_LOCK_INVALID;
    char           lock_path[FCI_MAX_PATH + 8U];
    int            lock_n = snprintf(lock_path, sizeof(lock_path), "%s.lock", sc->file_path);
    if (lock_n > 0 && (size_t)lock_n < sizeof(lock_path)) {
        file_lock = sc_file_lock_acquire(lock_path);
    }

    fci_mutex_lock(sc->mu);
    if (!sc->dirty) {
        fci_mutex_unlock(sc->mu);
        sc_file_lock_release(file_lock);
        return FCI_OK;
    }
    sc_merge_disk_entries(sc);

    size_t total = SC_HEADER_SIZE;
    for (size_t i = 0; i < sc->cap; ++i) {
        if (sc->slots[i].path != NULL) {
            total += SC_RECORD_FIXED + (size_t)sc->slots[i].path_len;
        }
    }
    if (total > SC_MAX_FILE) {
        fci_mutex_unlock(sc->mu);
        sc_file_lock_release(file_lock);
        return FCI_OK; /* skip oversized flush gracefully */
    }

    uint8_t *buf = (uint8_t *)malloc(total);
    if (buf == NULL) {
        fci_mutex_unlock(sc->mu);
        sc_file_lock_release(file_lock);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM serializing statcache");
    }

    size_t   off     = SC_HEADER_SIZE;
    uint32_t written = 0;
    for (size_t i = 0; i < sc->cap; ++i) {
        const sc_slot_t *s = &sc->slots[i];
        if (s->path == NULL) {
            continue;
        }
        fci_store_le32(buf + off + 0U, s->path_len);
        fci_store_le64(buf + off + 4U, s->size);
        fci_store_le64(buf + off + 12U, (uint64_t)s->mtime_ns);
        fci_store_le64(buf + off + 20U, (uint64_t)s->ctime_ns);
        fci_store_le64(buf + off + 28U, s->inode_id);
        fci_store_le64(buf + off + 36U, s->change_id);
        fci_store_le32(buf + off + 44U, s->flags);
        memcpy(buf + off + 48U, s->sample_mac, (size_t)SC_MAC_LEN);
        memcpy(buf + off + 64U, s->digest.bytes, 32U);
        memcpy(buf + off + SC_RECORD_FIXED, s->path, s->path_len);
        off += SC_RECORD_FIXED + (size_t)s->path_len;
        written++;
    }

    memcpy(buf + 16U, sc->sample_key, FCI_BLAKE3_OUT_LEN);
    uint32_t crc = fci_crc32c(buf + 16U, off - 16U);
    fci_store_le32(buf + 0U, SC_MAGIC);
    fci_store_le32(buf + 4U, SC_VERSION);
    fci_store_le32(buf + 8U, written);
    fci_store_le32(buf + 12U, crc);
    sc->dirty = false;
    fci_mutex_unlock(sc->mu);

    fci_status_t st = fci_write_file_atomic(sc->file_path, buf, off, 0600U, err);
    if (st != FCI_OK) {
        fci_mutex_lock(sc->mu);
        sc->dirty = true;
        fci_mutex_unlock(sc->mu);
    } else {
        fci_stat_t after;
        memset(&after, 0, sizeof(after));
        bool have_after = (fci_stat_exact(sc->file_path, &after) == FCI_OK &&
                           after.exists && !after.is_dir);
        fci_mutex_lock(sc->mu);
        if (have_after) {
            sc->loaded_checked  = true;
            sc->loaded_exists   = true;
            sc->loaded_size     = after.size;
            sc->loaded_mtime_ns = after.mtime_ns;
            sc->loaded_ctime_ns = after.ctime_ns;
            sc->loaded_inode_id = after.inode_id;
        } else {
            sc->loaded_checked = false;
        }
        fci_mutex_unlock(sc->mu);
    }
    sc_file_lock_release(file_lock);
    free(buf);
    return st;
}

void fci_statcache_close(fci_statcache_t *sc) {
    if (sc == NULL) {
        return;
    }
    (void)fci_statcache_flush(sc, NULL);
    for (size_t i = 0; i < sc->cap; ++i) {
        if (sc->slots[i].path_owned) {
            free(sc->slots[i].path);
        }
    }
    free(sc->slots);
    free(sc->path_arena);
    fci_mutex_destroy(sc->mu);
    free(sc);
}
