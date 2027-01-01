/* FastCi - Deterministic content-addressed input-tree archive.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "fastci/dist_archive.h"

#include "fastci/os.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FCIA_HEADER_LEN 16U
#define FCIA_ENTRY_HDR  12U
#define FCIA_VERSION    1U

static const char k_archive_safe_chars[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._+-/";

static int archive_safe_char_index(unsigned char c) {
    for (size_t i = 0U; i < sizeof(k_archive_safe_chars) - 1U; ++i) {
        if ((unsigned char)k_archive_safe_chars[i] == c) {
            return (int)i;
        }
    }
    return -1;
}

static void put_u16_le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8U) & 0xFFU);
}

static void put_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8U) & 0xFFU);
    p[2] = (uint8_t)((v >> 16U) & 0xFFU);
    p[3] = (uint8_t)((v >> 24U) & 0xFFU);
}

static void put_u64_le(uint8_t *p, uint64_t v) {
    for (size_t i = 0U; i < 8U; ++i) {
        p[i] = (uint8_t)((v >> (i * 8U)) & 0xFFU);
    }
}

static uint16_t get_u16_le(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8U));
}

static uint32_t get_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8U) |
           ((uint32_t)p[2] << 16U) |
           ((uint32_t)p[3] << 24U);
}

static uint64_t get_u64_le(const uint8_t *p) {
    uint64_t v = 0U;
    for (size_t i = 0U; i < 8U; ++i) {
        v |= ((uint64_t)p[i]) << (i * 8U);
    }
    return v;
}

static bool archive_is_win_reserved(const char *seg, size_t seg_len) {
    /* Compare base name (up to first '.') case-insensitively against DOS device names. */
    size_t base_len = 0U;
    while (base_len < seg_len && seg[base_len] != '.') {
        base_len++;
    }
    if (base_len < 3U || base_len > 4U) return false;
    char up[5];
    for (size_t i = 0U; i < base_len; ++i) {
        unsigned char c = (unsigned char)seg[i];
        up[i] = (c >= 'a' && c <= 'z') ? (char)(c - ('a' - 'A')) : (char)c;
    }
    up[base_len] = '\0';
    if (base_len == 3U) {
        return strcmp(up, "CON") == 0 || strcmp(up, "PRN") == 0 ||
               strcmp(up, "AUX") == 0 || strcmp(up, "NUL") == 0;
    }
    return (memcmp(up, "COM", 3U) == 0 || memcmp(up, "LPT", 3U) == 0) &&
           up[3] >= '1' && up[3] <= '9';
}

bool fci_dist_archive_canonical_path(const char *rel_path, char *out, size_t out_cap) {
    if (rel_path == NULL || out == NULL || out_cap < 2U) return false;
    size_t len = strlen(rel_path);
    if (len == 0U || len >= FCI_DIST_ARCHIVE_PATH_MAX || len >= out_cap) return false;
    if (rel_path[0] == '/' || rel_path[len - 1U] == '/') return false;

    size_t seg_start = 0U;
    for (size_t i = 0U; i <= len; ++i) {
        if (i == len || rel_path[i] == '/') {
            size_t seg_len = i - seg_start;
            if (seg_len == 0U) return false;
            if (seg_len == 1U && rel_path[seg_start] == '.') return false;
            if (seg_len == 2U && rel_path[seg_start] == '.' &&
                rel_path[seg_start + 1U] == '.') {
                return false;
            }
            /* Reject trailing dot or space (invalid on Windows) and DOS reserved names. */
            if (rel_path[i - 1U] == '.' || rel_path[i - 1U] == ' ') return false;
            if (archive_is_win_reserved(rel_path + seg_start, seg_len)) return false;
            if (i < len) {
                out[i] = '/';
            }
            seg_start = i + 1U;
            continue;
        }
        int idx = archive_safe_char_index((unsigned char)rel_path[i]);
        if (idx < 0 || (size_t)idx >= sizeof(k_archive_safe_chars) - 1U) {
            return false;
        }
        out[i] = k_archive_safe_chars[(size_t)idx];
    }
    out[len] = '\0';
    return true;
}

static int cmp_lower_path(const void *a, const void *b) {
    return strcmp((const char *)a, (const char *)b);
}

/* Reject case-insensitive duplicate paths ("A.h" vs "a.h") and file-vs-directory
 * prefix collisions ("a" vs "a/b" or "A" vs "a/b") so cross-platform extraction
 * onto Windows/macOS filesystems is always deterministic and conflict-free. */
static bool archive_paths_conflict_free(char (*lower_paths)[FCI_DIST_ARCHIVE_PATH_MAX],
                                        size_t count) {
    if (count < 2U) return true;
    qsort(lower_paths, count, FCI_DIST_ARCHIVE_PATH_MAX, cmp_lower_path);
    for (size_t i = 0U; i < count; ++i) {
        size_t li = strlen(lower_paths[i]);
        for (size_t j = i + 1U; j < count; ++j) {
            if (strncmp(lower_paths[j], lower_paths[i], li) != 0) break;
            if (lower_paths[j][li] == '\0' || lower_paths[j][li] == '/') {
                return false;
            }
        }
    }
    return true;
}

static void archive_ascii_lower(const char *src, char out[FCI_DIST_ARCHIVE_PATH_MAX]) {
    size_t i = 0U;
    for (; src[i] != '\0' && i + 1U < FCI_DIST_ARCHIVE_PATH_MAX; ++i) {
        unsigned char c = (unsigned char)src[i];
        out[i] = (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : (char)c;
    }
    out[i] = '\0';
}

bool fci_dist_archive_path_safe(const char *rel_path) {
    char tmp[FCI_DIST_ARCHIVE_PATH_MAX];
    return fci_dist_archive_canonical_path(rel_path, tmp, sizeof(tmp));
}

typedef struct {
    const fci_dist_archive_entry_t *entry;
    char                            path[FCI_DIST_ARCHIVE_PATH_MAX];
    size_t                          path_len;
} pack_item_t;

static int cmp_pack_item(const void *a, const void *b) {
    const pack_item_t *ia = (const pack_item_t *)a;
    const pack_item_t *ib = (const pack_item_t *)b;
    return strcmp(ia->path, ib->path);
}

fci_status_t fci_dist_archive_pack(const fci_dist_archive_entry_t *entries,
                                   size_t count,
                                   uint64_t max_total_bytes,
                                   uint8_t **out_buf, size_t *out_len,
                                   fci_err_t *err) {
    if (out_buf == NULL || out_len == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "archive pack: NULL output");
    }
    *out_buf = NULL;
    *out_len = 0U;

    if (count == 0U || entries == NULL || count > FCI_DIST_ARCHIVE_MAX_FILES) {
        return fci_err_set(err, FCI_ERR_INVAL, "archive pack: invalid entry count");
    }
    uint64_t budget = (max_total_bytes > 0U && max_total_bytes <= FCI_DIST_ARCHIVE_MAX_BYTES)
                      ? max_total_bytes
                      : FCI_DIST_ARCHIVE_MAX_BYTES;

    pack_item_t *items = (pack_item_t *)calloc(count, sizeof(pack_item_t));
    if (items == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "archive pack: out of memory");
    }

    uint64_t payload_total = 0U;
    uint64_t wire_total    = FCIA_HEADER_LEN;
    for (size_t i = 0U; i < count; ++i) {
        if (!fci_dist_archive_canonical_path(entries[i].rel_path,
                                             items[i].path, sizeof(items[i].path))) {
            free(items);
            return fci_err_set(err, FCI_ERR_INVAL, "archive pack: unsafe relative path");
        }
        if (entries[i].len > 0U && entries[i].data == NULL) {
            free(items);
            return fci_err_set(err, FCI_ERR_INVAL, "archive pack: NULL data");
        }
        items[i].entry    = &entries[i];
        items[i].path_len = strlen(items[i].path);

        if (entries[i].len > budget || payload_total > budget - (uint64_t)entries[i].len) {
            free(items);
            return fci_err_set(err, FCI_ERR_LIMIT, "archive pack: payload exceeds limit");
        }
        payload_total += (uint64_t)entries[i].len;
        uint64_t add = (uint64_t)FCIA_ENTRY_HDR + (uint64_t)items[i].path_len +
                       (uint64_t)entries[i].len;
        if (wire_total > UINT64_MAX - add) {
            free(items);
            return fci_err_set(err, FCI_ERR_LIMIT, "archive pack: size overflow");
        }
        wire_total += add;
    }

    qsort(items, count, sizeof(pack_item_t), cmp_pack_item);
    char (*low_paths)[FCI_DIST_ARCHIVE_PATH_MAX] =
        (char (*)[FCI_DIST_ARCHIVE_PATH_MAX])calloc(count, FCI_DIST_ARCHIVE_PATH_MAX);
    if (low_paths == NULL) {
        free(items);
        return fci_err_set(err, FCI_ERR_NOMEM, "archive pack: out of memory");
    }
    for (size_t i = 0U; i < count; ++i) {
        if (i > 0U && strcmp(items[i - 1U].path, items[i].path) == 0) {
            free(low_paths);
            free(items);
            return fci_err_set(err, FCI_ERR_INVAL, "archive pack: duplicate path");
        }
        archive_ascii_lower(items[i].path, low_paths[i]);
    }
    if (!archive_paths_conflict_free(low_paths, count)) {
        free(low_paths);
        free(items);
        return fci_err_set(err, FCI_ERR_INVAL,
                           "archive pack: case-insensitive or file/dir path collision");
    }
    free(low_paths);

    if (wire_total > (uint64_t)SIZE_MAX) {
        free(items);
        return fci_err_set(err, FCI_ERR_LIMIT, "archive pack: exceeds addressable size");
    }

    uint8_t *buf = (uint8_t *)malloc((size_t)wire_total);
    if (buf == NULL) {
        free(items);
        return fci_err_set(err, FCI_ERR_NOMEM, "archive pack: out of memory");
    }

    buf[0] = 'F';
    buf[1] = 'C';
    buf[2] = 'I';
    buf[3] = 'A';
    put_u32_le(buf + 4U, FCIA_VERSION);
    put_u32_le(buf + 8U, (uint32_t)count);
    put_u32_le(buf + 12U, 0U);

    size_t pos = FCIA_HEADER_LEN;
    for (size_t i = 0U; i < count; ++i) {
        put_u16_le(buf + pos, (uint16_t)items[i].path_len);
        put_u16_le(buf + pos + 2U, 0U);
        put_u64_le(buf + pos + 4U, (uint64_t)items[i].entry->len);
        pos += FCIA_ENTRY_HDR;
        memcpy(buf + pos, items[i].path, items[i].path_len);
        pos += items[i].path_len;
        if (items[i].entry->len > 0U) {
            memcpy(buf + pos, items[i].entry->data, items[i].entry->len);
            pos += items[i].entry->len;
        }
    }

    free(items);
    *out_buf = buf;
    *out_len = pos;
    return FCI_OK;
}

typedef struct {
    char     canon_path[FCI_DIST_ARCHIVE_PATH_MAX];
    char     full_path[FCI_MAX_PATH];
    size_t   path_len;
    uint64_t size;
} pack_file_item_t;

static int cmp_pack_file_item(const void *a, const void *b) {
    const pack_file_item_t *ia = (const pack_file_item_t *)a;
    const pack_file_item_t *ib = (const pack_file_item_t *)b;
    return strcmp(ia->canon_path, ib->canon_path);
}

/* Every existing parent directory must be a real directory under root_dir,
 * not a symlink/junction that could redirect reads outside the archive root. */
static bool pack_parent_dirs_safe(const char *root_dir, const char *canon_rel) {
    char cur[FCI_MAX_PATH];
    size_t rlen = strlen(root_dir);
    if (rlen == 0U || rlen >= sizeof(cur) - 2U) return false;
    memcpy(cur, root_dir, rlen + 1U);
    const char *p = canon_rel;
    while (*p != '\0') {
        const char *slash = strchr(p, '/');
        if (slash == NULL) break; /* final component checked by caller */
        size_t seg_len = (size_t)(slash - p);
        if (rlen + 1U + seg_len >= sizeof(cur)) return false;
        cur[rlen++] = '/';
        memcpy(cur + rlen, p, seg_len);
        rlen += seg_len;
        cur[rlen] = '\0';
        fci_stat_t pst;
        if (fci_stat(cur, &pst) != FCI_OK || !pst.exists || pst.is_symlink ||
            !pst.is_dir) {
            return false;
        }
        p = slash + 1;
    }
    return true;
}

fci_status_t fci_dist_archive_pack_files(const char *root_dir,
                                         const char *const *rel_paths,
                                         size_t count,
                                         uint64_t max_total_bytes,
                                         uint8_t **out_buf, size_t *out_len,
                                         fci_err_t *err) {
    if (root_dir == NULL || root_dir[0] == '\0' || rel_paths == NULL ||
        count == 0U || count > FCI_DIST_ARCHIVE_MAX_FILES ||
        out_buf == NULL || out_len == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "archive pack_files: invalid arguments");
    }
    *out_buf = NULL;
    *out_len = 0U;

    uint64_t budget = (max_total_bytes > 0U && max_total_bytes <= FCI_DIST_ARCHIVE_MAX_BYTES)
                      ? max_total_bytes
                      : FCI_DIST_ARCHIVE_MAX_BYTES;

    pack_file_item_t *items =
        (pack_file_item_t *)calloc(count, sizeof(pack_file_item_t));
    if (items == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "archive pack_files: out of memory");
    }

    uint64_t payload_total = 0U;
    uint64_t wire_total    = FCIA_HEADER_LEN;
    for (size_t i = 0U; i < count; ++i) {
        if (!fci_dist_archive_canonical_path(rel_paths[i], items[i].canon_path,
                                             sizeof(items[i].canon_path))) {
            free(items);
            return fci_err_set(err, FCI_ERR_INVAL, "archive pack_files: unsafe path");
        }
        fci_status_t st = fci_path_join(items[i].full_path, sizeof(items[i].full_path),
                                        root_dir, items[i].canon_path);
        if (st != FCI_OK || fci_path_has_parent_ref(items[i].full_path) ||
            !pack_parent_dirs_safe(root_dir, items[i].canon_path)) {
            free(items);
            return fci_err_set(err, FCI_ERR_INVAL, "archive pack_files: invalid path");
        }
        fci_stat_t fst;
        if (fci_stat(items[i].full_path, &fst) != FCI_OK ||
            !fst.exists || fst.is_dir || fst.is_symlink) {
            free(items);
            return fci_err_set(err, FCI_ERR_INVAL, "archive pack_files: non-regular input file");
        }
        if (fst.size > budget || payload_total > budget - fst.size) {
            free(items);
            return fci_err_set(err, FCI_ERR_LIMIT, "archive pack_files: exceeds byte limit");
        }
        items[i].path_len = strlen(items[i].canon_path);
        items[i].size     = fst.size;
        payload_total    += fst.size;

        uint64_t add = (uint64_t)FCIA_ENTRY_HDR + (uint64_t)items[i].path_len + fst.size;
        if (wire_total > UINT64_MAX - add) {
            free(items);
            return fci_err_set(err, FCI_ERR_LIMIT, "archive pack_files: size overflow");
        }
        wire_total += add;
    }

    qsort(items, count, sizeof(pack_file_item_t), cmp_pack_file_item);

    char (*low_paths)[FCI_DIST_ARCHIVE_PATH_MAX] =
        (char (*)[FCI_DIST_ARCHIVE_PATH_MAX])calloc(count, FCI_DIST_ARCHIVE_PATH_MAX);
    if (low_paths == NULL) {
        free(items);
        return fci_err_set(err, FCI_ERR_NOMEM, "archive pack_files: out of memory");
    }
    for (size_t i = 0U; i < count; ++i) {
        if (i > 0U && strcmp(items[i - 1U].canon_path, items[i].canon_path) == 0) {
            free(low_paths);
            free(items);
            return fci_err_set(err, FCI_ERR_INVAL, "archive pack: duplicate path");
        }
        archive_ascii_lower(items[i].canon_path, low_paths[i]);
    }
    if (!archive_paths_conflict_free(low_paths, count)) {
        free(low_paths);
        free(items);
        return fci_err_set(err, FCI_ERR_INVAL,
                           "archive pack: case-insensitive or file/dir path collision");
    }
    free(low_paths);

    if (wire_total > (uint64_t)SIZE_MAX) {
        free(items);
        return fci_err_set(err, FCI_ERR_LIMIT, "archive pack: exceeds addressable size");
    }

    /* Single allocation: stream every file directly into its wire slot without
     * intermediate per-file heap buffers or a second memcpy pass. */
    uint8_t *buf = (uint8_t *)malloc((size_t)wire_total);
    if (buf == NULL) {
        free(items);
        return fci_err_set(err, FCI_ERR_NOMEM, "archive pack_files: out of memory");
    }

    buf[0] = 'F';
    buf[1] = 'C';
    buf[2] = 'I';
    buf[3] = 'A';
    put_u32_le(buf + 4U, FCIA_VERSION);
    put_u32_le(buf + 8U, (uint32_t)count);
    put_u32_le(buf + 12U, 0U);

    size_t pos = FCIA_HEADER_LEN;
    for (size_t i = 0U; i < count; ++i) {
        put_u16_le(buf + pos, (uint16_t)items[i].path_len);
        put_u16_le(buf + pos + 2U, 0U);
        put_u64_le(buf + pos + 4U, items[i].size);
        pos += FCIA_ENTRY_HDR;
        memcpy(buf + pos, items[i].canon_path, items[i].path_len);
        pos += items[i].path_len;

        if (items[i].size > 0U) {
            char lbuf[FCI_MAX_PATH + 8U];
            const char *open_path = fci_path_long(items[i].full_path, lbuf, sizeof(lbuf));
            if (open_path == NULL || fci_path_has_parent_ref(open_path)) {
                free(buf);
                free(items);
                return fci_err_set(err, FCI_ERR_INVAL, "archive pack_files: invalid path");
            }
            FILE *fp = fci_fopen_utf8(open_path, "rb");
            if (fp == NULL) {
                free(buf);
                free(items);
                return fci_err_set(err, FCI_ERR_IO, "archive pack_files: cannot open input file");
            }
            size_t want = (size_t)items[i].size;
            size_t got  = fread(buf + pos, 1U, want, fp);
            uint8_t extra = 0U;
            bool has_more = (got == want && fread(&extra, 1U, 1U, fp) != 0U);
            bool io_err   = (ferror(fp) != 0);
            (void)fclose(fp);
            if (got != want || has_more || io_err) {
                free(buf);
                free(items);
                return fci_err_set(err, FCI_ERR_IO,
                                   "archive pack_files: input file size changed or read failed");
            }
            pos += want;
        }
    }

    free(items);
    *out_buf = buf;
    *out_len = pos;
    return FCI_OK;
}

static fci_status_t ensure_safe_parent_dirs(const char *dest_dir, const char *canon_rel,
                                            fci_err_t *err) {
    char cur[FCI_MAX_PATH];
    size_t dlen = strlen(dest_dir);
    if (dlen == 0U || dlen >= sizeof(cur) - 2U) {
        return fci_err_set(err, FCI_ERR_INVAL, "archive unpack: dest_dir too long");
    }
    memcpy(cur, dest_dir, dlen + 1U);

    const char *p = canon_rel;
    while (*p != '\0') {
        const char *slash = strchr(p, '/');
        if (slash == NULL) break; /* last component is the filename */
        size_t seg_len = (size_t)(slash - p);
        if (dlen + 1U + seg_len >= sizeof(cur)) {
            return fci_err_set(err, FCI_ERR_INVAL, "archive unpack: path too long");
        }
        cur[dlen++] = '/';
        memcpy(cur + dlen, p, seg_len);
        dlen += seg_len;
        cur[dlen] = '\0';

        fci_stat_t st;
        if (fci_stat(cur, &st) == FCI_OK && st.exists) {
            if (st.is_symlink || !st.is_dir) {
                return fci_err_set(err, FCI_ERR_INVAL,
                                   "archive unpack: parent is symlink or non-directory");
            }
        } else {
            fci_status_t mk = fci_mkdir_p(cur, err);
            if (mk != FCI_OK) return mk;
        }
        p = slash + 1;
    }
    return FCI_OK;
}

fci_status_t fci_dist_archive_unpack(const uint8_t *buf, size_t len,
                                     const char *dest_dir,
                                     uint64_t max_total_bytes,
                                     size_t *files_out,
                                     fci_err_t *err) {
    if (files_out != NULL) *files_out = 0U;
    if (buf == NULL || len < FCIA_HEADER_LEN || dest_dir == NULL || dest_dir[0] == '\0') {
        return fci_err_set(err, FCI_ERR_INVAL, "archive unpack: invalid arguments");
    }

    if (buf[0] != 'F' || buf[1] != 'C' || buf[2] != 'I' || buf[3] != 'A') {
        return fci_err_set(err, FCI_ERR_INVAL, "archive unpack: bad magic");
    }
    uint32_t version = get_u32_le(buf + 4U);
    uint32_t count   = get_u32_le(buf + 8U);
    uint32_t flags   = get_u32_le(buf + 12U);
    if (version != FCIA_VERSION || flags != 0U ||
        count == 0U || count > FCI_DIST_ARCHIVE_MAX_FILES) {
        return fci_err_set(err, FCI_ERR_INVAL, "archive unpack: unsupported header");
    }

    uint64_t budget = (max_total_bytes > 0U && max_total_bytes <= FCI_DIST_ARCHIVE_MAX_BYTES)
                      ? max_total_bytes
                      : FCI_DIST_ARCHIVE_MAX_BYTES;

    fci_status_t mk = fci_mkdir_p(dest_dir, err);
    if (mk != FCI_OK) return mk;

    /* Two-pass unpack: pass 1 validates framing, canonical paths, strict sort
     * order (no duplicates), case-insensitive & file/dir conflict freedom,
     * and byte budget before creating any file on disk. */
    size_t   pos = FCIA_HEADER_LEN;
    uint64_t payload_total = 0U;
    char     prev_path[FCI_DIST_ARCHIVE_PATH_MAX];
    prev_path[0] = '\0';
    char (*low_paths)[FCI_DIST_ARCHIVE_PATH_MAX] =
        (char (*)[FCI_DIST_ARCHIVE_PATH_MAX])calloc(count, FCI_DIST_ARCHIVE_PATH_MAX);
    if (low_paths == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "archive unpack: out of memory");
    }

    for (uint32_t i = 0U; i < count; ++i) {
        if (len - pos < FCIA_ENTRY_HDR) {
            free(low_paths);
            return fci_err_set(err, FCI_ERR_INVAL, "archive unpack: truncated entry header");
        }
        uint16_t plen   = get_u16_le(buf + pos);
        uint16_t eflags = get_u16_le(buf + pos + 2U);
        uint64_t dlen   = get_u64_le(buf + pos + 4U);
        pos += FCIA_ENTRY_HDR;

        if (eflags != 0U || plen == 0U || plen >= FCI_DIST_ARCHIVE_PATH_MAX) {
            free(low_paths);
            return fci_err_set(err, FCI_ERR_INVAL, "archive unpack: invalid entry metadata");
        }
        if (len - pos < (size_t)plen) {
            free(low_paths);
            return fci_err_set(err, FCI_ERR_INVAL, "archive unpack: truncated path");
        }
        char raw_path[FCI_DIST_ARCHIVE_PATH_MAX];
        memcpy(raw_path, buf + pos, plen);
        raw_path[plen] = '\0';
        if (strlen(raw_path) != (size_t)plen) {
            free(low_paths);
            return fci_err_set(err, FCI_ERR_INVAL, "archive unpack: embedded NUL in path");
        }
        char canon[FCI_DIST_ARCHIVE_PATH_MAX];
        if (!fci_dist_archive_canonical_path(raw_path, canon, sizeof(canon))) {
            free(low_paths);
            return fci_err_set(err, FCI_ERR_INVAL, "archive unpack: unsafe path");
        }
        if (i > 0U && strcmp(prev_path, canon) >= 0) {
            free(low_paths);
            return fci_err_set(err, FCI_ERR_INVAL, "archive unpack: unsorted or duplicate path");
        }
        memcpy(prev_path, canon, (size_t)plen + 1U);
        archive_ascii_lower(canon, low_paths[i]);
        pos += (size_t)plen;

        if (dlen > budget || payload_total > budget - dlen ||
            dlen > (uint64_t)(len - pos)) {
            free(low_paths);
            return fci_err_set(err, FCI_ERR_LIMIT, "archive unpack: entry exceeds bounds");
        }
        payload_total += dlen;
        pos += (size_t)dlen;
    }
    if (pos != len) {
        free(low_paths);
        return fci_err_set(err, FCI_ERR_INVAL, "archive unpack: trailing bytes");
    }
    if (!archive_paths_conflict_free(low_paths, count)) {
        free(low_paths);
        return fci_err_set(err, FCI_ERR_INVAL,
                           "archive unpack: case-insensitive or file/dir path collision");
    }
    free(low_paths);

    /* Pass 2: materialize validated files strictly inside dest_dir. */
    pos = FCIA_HEADER_LEN;
    for (uint32_t i = 0U; i < count; ++i) {
        uint16_t plen = get_u16_le(buf + pos);
        uint64_t dlen = get_u64_le(buf + pos + 4U);
        pos += FCIA_ENTRY_HDR;

        char raw_path[FCI_DIST_ARCHIVE_PATH_MAX];
        memcpy(raw_path, buf + pos, plen);
        raw_path[plen] = '\0';
        pos += (size_t)plen;

        char canon[FCI_DIST_ARCHIVE_PATH_MAX];
        if (!fci_dist_archive_canonical_path(raw_path, canon, sizeof(canon))) {
            return fci_err_set(err, FCI_ERR_INVAL, "archive unpack: unsafe path");
        }
        fci_status_t ps = ensure_safe_parent_dirs(dest_dir, canon, err);
        if (ps != FCI_OK) return ps;

        char out_path[FCI_MAX_PATH];
        if (fci_path_join(out_path, sizeof(out_path), dest_dir, canon) != FCI_OK) {
            return fci_err_set(err, FCI_ERR_INVAL, "archive unpack: output path too long");
        }
        fci_stat_t ost;
        if (fci_stat(out_path, &ost) == FCI_OK && ost.exists &&
            (ost.is_symlink || ost.is_dir)) {
            return fci_err_set(err, FCI_ERR_INVAL,
                               "archive unpack: target is symlink or directory");
        }
        fci_status_t ws = fci_write_file_atomic(out_path, buf + pos, (size_t)dlen, 0644U, err);
        if (ws != FCI_OK) return ws;
        pos += (size_t)dlen;
    }

    if (files_out != NULL) *files_out = (size_t)count;
    return FCI_OK;
}

fci_status_t fci_dist_archive_visit(const uint8_t *buf, size_t len,
                                    uint64_t max_total_bytes,
                                    fci_dist_archive_visit_fn cb, void *ctx,
                                    fci_err_t *err) {
    if (buf == NULL || cb == NULL || len < FCIA_HEADER_LEN) {
        return fci_err_set(err, FCI_ERR_INVAL, "archive visit: invalid input");
    }
    if (memcmp(buf, "FCIA", 4U) != 0) {
        return fci_err_set(err, FCI_ERR_INVAL, "archive visit: bad magic");
    }
    uint32_t version = get_u32_le(buf + 4U);
    uint32_t count   = get_u32_le(buf + 8U);
    uint32_t flags   = get_u32_le(buf + 12U);
    if (version != FCIA_VERSION || flags != 0U ||
        count == 0U || count > FCI_DIST_ARCHIVE_MAX_FILES) {
        return fci_err_set(err, FCI_ERR_INVAL, "archive visit: unsupported header");
    }

    uint64_t budget = (max_total_bytes > 0U && max_total_bytes <= FCI_DIST_ARCHIVE_MAX_BYTES)
                      ? max_total_bytes
                      : FCI_DIST_ARCHIVE_MAX_BYTES;
    size_t   pos = FCIA_HEADER_LEN;
    uint64_t payload_total = 0U;
    char     prev_path[FCI_DIST_ARCHIVE_PATH_MAX];
    prev_path[0] = '\0';
    char (*low_paths)[FCI_DIST_ARCHIVE_PATH_MAX] =
        (char (*)[FCI_DIST_ARCHIVE_PATH_MAX])calloc(count, FCI_DIST_ARCHIVE_PATH_MAX);
    if (low_paths == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "archive visit: out of memory");
    }

    for (uint32_t i = 0U; i < count; ++i) {
        if (len - pos < FCIA_ENTRY_HDR) {
            free(low_paths);
            return fci_err_set(err, FCI_ERR_INVAL, "archive visit: truncated entry header");
        }
        uint16_t plen   = get_u16_le(buf + pos);
        uint16_t eflags = get_u16_le(buf + pos + 2U);
        uint64_t dlen   = get_u64_le(buf + pos + 4U);
        pos += FCIA_ENTRY_HDR;

        if (eflags != 0U || plen == 0U || plen >= FCI_DIST_ARCHIVE_PATH_MAX) {
            free(low_paths);
            return fci_err_set(err, FCI_ERR_INVAL, "archive visit: invalid entry metadata");
        }
        if (len - pos < (size_t)plen) {
            free(low_paths);
            return fci_err_set(err, FCI_ERR_INVAL, "archive visit: truncated path");
        }
        char raw_path[FCI_DIST_ARCHIVE_PATH_MAX];
        memcpy(raw_path, buf + pos, plen);
        raw_path[plen] = '\0';
        if (strlen(raw_path) != (size_t)plen) {
            free(low_paths);
            return fci_err_set(err, FCI_ERR_INVAL, "archive visit: embedded NUL in path");
        }
        char canon[FCI_DIST_ARCHIVE_PATH_MAX];
        if (!fci_dist_archive_canonical_path(raw_path, canon, sizeof(canon))) {
            free(low_paths);
            return fci_err_set(err, FCI_ERR_INVAL, "archive visit: unsafe path");
        }
        if (i > 0U && strcmp(prev_path, canon) >= 0) {
            free(low_paths);
            return fci_err_set(err, FCI_ERR_INVAL, "archive visit: unsorted or duplicate path");
        }
        memcpy(prev_path, canon, (size_t)plen + 1U);
        archive_ascii_lower(canon, low_paths[i]);
        pos += (size_t)plen;

        if (dlen > budget || payload_total > budget - dlen ||
            dlen > (uint64_t)(len - pos)) {
            free(low_paths);
            return fci_err_set(err, FCI_ERR_LIMIT, "archive visit: entry exceeds bounds");
        }
        if (!cb(canon, buf + pos, (size_t)dlen, ctx)) {
            free(low_paths);
            return fci_err_set(err, FCI_ERR_INVAL, "archive visit: entry rejected");
        }
        payload_total += dlen;
        pos += (size_t)dlen;
    }
    if (pos != len) {
        free(low_paths);
        return fci_err_set(err, FCI_ERR_INVAL, "archive visit: trailing bytes");
    }
    if (!archive_paths_conflict_free(low_paths, count)) {
        free(low_paths);
        return fci_err_set(err, FCI_ERR_INVAL,
                           "archive visit: case-insensitive or file/dir path collision");
    }
    free(low_paths);
    return FCI_OK;
}
