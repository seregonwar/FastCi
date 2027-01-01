/* FastCi - Content-Addressable Store (CAS) backed by slibz (.slz) and sJson.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#if !defined(_WIN32) && !defined(_WIN64)
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif
#endif

#include "fastci/cas.h"
#include "fastci/os.h"

#include "json_pal.h"
#include "slz.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Local CAS action metadata contract (schema 1). All 11 fields written by
 * fci_cas_put() are required with exact JSON types; unknown fields and any
 * other schema version are rejected so malformed metadata becomes a clean miss
 * instead of a partially accepted restore. */
enum { CAS_META_V1_FIELDS = 11 };

typedef struct {
    int32_t     exit_code;
    uint64_t    duration_ns;
    uint64_t    archive_bytes;
    bool        has_archive;
    const char *archive_hex;
    const char *stdout_b64;
    uint32_t    stdout_b64_len;
    const char *stderr_b64;
    uint32_t    stderr_b64_len;
} cas_meta_v1_t;

static bool cas_meta_get_int(const JsonValue *root, const char *key, int64_t *out) {
    JsonValue *v = NULL;
    return json_obj_get(root, key, &v) == JSON_OK && json_is_integer(v) &&
           json_get_int(v, out) == JSON_OK;
}

static bool cas_meta_get_bool(const JsonValue *root, const char *key, bool *out) {
    JsonValue *v = NULL;
    return json_obj_get(root, key, &v) == JSON_OK && json_is_bool(v) &&
           json_get_bool(v, out) == JSON_OK;
}

static bool cas_meta_get_string(const JsonValue *root, const char *key,
                                const char **out, uint32_t *len_out) {
    JsonValue *v = NULL;
    return json_obj_get(root, key, &v) == JSON_OK && json_is_string(v) &&
           json_get_string(v, out, len_out) == JSON_OK;
}

static bool cas_b64_data_char(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '+' || c == '/';
}

/* Standard padded base64 as emitted by b64_encode(): length multiple of 4,
 * '=' only in the final one or two positions. */
static bool cas_b64_valid(const char *s, uint32_t len) {
    if (len == 0U) {
        return true;
    }
    if (s == NULL || (len & 3U) != 0U) {
        return false;
    }
    for (uint32_t i = 0U; i < len; i += 4U) {
        unsigned char a = (unsigned char)s[i + 0U];
        unsigned char b = (unsigned char)s[i + 1U];
        unsigned char c = (unsigned char)s[i + 2U];
        unsigned char d = (unsigned char)s[i + 3U];
        if (!cas_b64_data_char(a) || !cas_b64_data_char(b)) {
            return false;
        }
        bool c_pad = (c == '=');
        bool d_pad = (d == '=');
        if (c_pad) {
            if (!d_pad || i + 4U != len) {
                return false;
            }
        } else if (!cas_b64_data_char(c)) {
            return false;
        }
        if (d_pad) {
            if (i + 4U != len) {
                return false;
            }
        } else if (!cas_b64_data_char(d)) {
            return false;
        }
    }
    return true;
}

static bool cas_meta_validate_v1(const JsonValue *root, cas_meta_v1_t *out) {
    if (root == NULL || out == NULL || !json_is_object(root)) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    uint32_t field_count = 0U;
    if (json_get_obj_len(root, &field_count) != JSON_OK ||
        field_count != (uint32_t)CAS_META_V1_FIELDS) {
        return false;
    }
    int64_t schema = 0;
    if (!cas_meta_get_int(root, "schema", &schema) || schema != 1) {
        return false;
    }
    const char *str = NULL;
    uint32_t    slen = 0U;
    if (!cas_meta_get_string(root, "job_id", &str, &slen)) {
        return false;
    }
    int64_t exit_code = 0, duration_ns = 0, timestamp_ms = 0;
    int64_t archive_bytes = 0, logical_bytes = 0;
    if (!cas_meta_get_int(root, "exit_code", &exit_code) ||
        exit_code < (int64_t)INT32_MIN || exit_code > (int64_t)INT32_MAX ||
        !cas_meta_get_int(root, "duration_ns", &duration_ns) || duration_ns < 0 ||
        !cas_meta_get_int(root, "timestamp_ms", &timestamp_ms) || timestamp_ms < 0 ||
        !cas_meta_get_bool(root, "has_archive", &out->has_archive) ||
        !cas_meta_get_int(root, "archive_bytes", &archive_bytes) || archive_bytes < 0 ||
        !cas_meta_get_int(root, "logical_bytes", &logical_bytes) || logical_bytes < 0) {
        return false;
    }
    if (!cas_meta_get_string(root, "archive_blake3", &out->archive_hex, &slen)) {
        return false;
    }
    if (out->has_archive) {
        if (slen != 64U || archive_bytes <= 0) {
            return false;
        }
        char hex[65];
        memcpy(hex, out->archive_hex, 64U);
        hex[64] = '\0';
        if (!fci_is_hex64(hex)) {
            return false;
        }
    } else if (slen != 0U || archive_bytes != 0 || logical_bytes != 0) {
        return false;
    }
    if (!cas_meta_get_string(root, "stdout_b64", &out->stdout_b64, &out->stdout_b64_len) ||
        !cas_b64_valid(out->stdout_b64, out->stdout_b64_len) ||
        !cas_meta_get_string(root, "stderr_b64", &out->stderr_b64, &out->stderr_b64_len) ||
        !cas_b64_valid(out->stderr_b64, out->stderr_b64_len)) {
        return false;
    }
    out->exit_code     = (int32_t)exit_code;
    out->duration_ns   = (uint64_t)duration_ns;
    out->archive_bytes = (uint64_t)archive_bytes;
    return true;
}

#if defined(FCI_OS_WINDOWS)
#  include <windows.h>
#  include "../core/win_wide.h"
static volatile LONG64 g_cas_seq = 1;
static uint64_t cas_next_seq(void) {
    return (uint64_t)InterlockedIncrement64(&g_cas_seq);
}
static unsigned long cas_pid(void) {
    return (unsigned long)GetCurrentProcessId();
}
#else
#  include <dirent.h>
#  include <pthread.h>
#  include <sys/stat.h>
#  include <time.h>
#  include <unistd.h>
#  include <utime.h>
static uint64_t g_cas_seq = 1;
static uint64_t cas_next_seq(void) {
    return __atomic_fetch_add(&g_cas_seq, 1ULL, __ATOMIC_RELAXED);
}
static unsigned long cas_pid(void) {
    return (unsigned long)getpid();
}
#endif

/* Process-local serialization for quarantine mutations. A per-key file lock
 * serializes separate processes; this mutex also covers POSIX fcntl locks
 * (which are process-scoped) and keeps same-process threads from splitting a
 * metadata/archive pair across two quarantine events. */
#if defined(FCI_OS_WINDOWS)
static INIT_ONCE     g_cas_q_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION g_cas_q_cs;
static BOOL CALLBACK cas_q_init_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    InitializeCriticalSection(&g_cas_q_cs);
    return TRUE;
}
static void cas_q_lock(void) {
    (void)InitOnceExecuteOnce(&g_cas_q_once, cas_q_init_cb, NULL, NULL);
    EnterCriticalSection(&g_cas_q_cs);
}
static void cas_q_unlock(void) {
    LeaveCriticalSection(&g_cas_q_cs);
}
#else
static pthread_mutex_t g_cas_q_mu = PTHREAD_MUTEX_INITIALIZER;
static void cas_q_lock(void) {
    (void)pthread_mutex_lock(&g_cas_q_mu);
}
static void cas_q_unlock(void) {
    (void)pthread_mutex_unlock(&g_cas_q_mu);
}
#endif

static void cas_touch_mtime_known(const char *path, int64_t known_mtime_ns) {
    if (path == NULL || path[0] == '\0') return;
    if (known_mtime_ns > 0) {
        int64_t now_ns = fci_wall_time_ms() * 1000000LL;
        if (now_ns >= known_mtime_ns && (now_ns - known_mtime_ns) < 60000000000LL) {
            return;
        }
    }
#if defined(FCI_OS_WINDOWS)
    FILETIME now_ft;
    GetSystemTimeAsFileTime(&now_ft);
    if (known_mtime_ns <= 0) {
        /* Throttle LRU touch: skip writing mtime if the blob was touched < 60s ago. */
        WIN32_FILE_ATTRIBUTE_DATA fad;
        if (fci_win_file_attrs_ex(path, &fad)) {
            ULARGE_INTEGER mt, now_u;
            mt.LowPart     = fad.ftLastWriteTime.dwLowDateTime;
            mt.HighPart    = fad.ftLastWriteTime.dwHighDateTime;
            now_u.LowPart  = now_ft.dwLowDateTime;
            now_u.HighPart = now_ft.dwHighDateTime;
            if (now_u.QuadPart >= mt.QuadPart &&
                (now_u.QuadPart - mt.QuadPart) < 600000000ULL) {
                return;
            }
        }
    }
    HANDLE h = fci_win_open_file(path, FILE_WRITE_ATTRIBUTES,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL);
    if (h != INVALID_HANDLE_VALUE) {
        (void)SetFileTime(h, NULL, NULL, &now_ft);
        CloseHandle(h);
    }
#else
    if (known_mtime_ns <= 0) {
        /* Throttle LRU touch: avoid dirtying inode metadata on hot cache hits (< 60s old). */
        struct stat st;
        if (stat(path, &st) == 0) {
            time_t now = time(NULL);
            if (now >= st.st_mtime && (now - st.st_mtime) < 60) {
                return;
            }
        }
    }
    (void)utime(path, NULL);
#endif
}

static void cas_touch_mtime(const char *path) {
    cas_touch_mtime_known(path, 0);
}

/* ---- Compact Base64 encoder/decoder for lossless binary stdout/stderr inside sJson ---- */

static const char k_b64_enc[65] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static char *b64_encode(const uint8_t *in, size_t len, size_t *out_len) {
    size_t olen = ((len + 2U) / 3U) * 4U;
    char  *out  = (char *)malloc(olen + 1U);
    if (out == NULL) {
        return NULL;
    }
    size_t i = 0, o = 0;
    while (i + 3U <= len) {
        uint32_t v = ((uint32_t)in[i] << 16U) | ((uint32_t)in[i + 1U] << 8U) | (uint32_t)in[i + 2U];
        out[o++]   = k_b64_enc[(v >> 18U) & 63U];
        out[o++]   = k_b64_enc[(v >> 12U) & 63U];
        out[o++]   = k_b64_enc[(v >> 6U) & 63U];
        out[o++]   = k_b64_enc[v & 63U];
        i += 3U;
    }
    if (i < len) {
        uint32_t v = ((uint32_t)in[i] << 16U);
        if (i + 1U < len) {
            v |= ((uint32_t)in[i + 1U] << 8U);
        }
        out[o++] = k_b64_enc[(v >> 18U) & 63U];
        out[o++] = k_b64_enc[(v >> 12U) & 63U];
        out[o++] = (i + 1U < len) ? k_b64_enc[(v >> 6U) & 63U] : '=';
        out[o++] = '=';
    }
    out[o] = '\0';
    if (out_len != NULL) {
        *out_len = o;
    }
    return out;
}

static int b64_val(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return (int)(c - 'A');
    if (c >= 'a' && c <= 'z') return (int)(c - 'a' + 26);
    if (c >= '0' && c <= '9') return (int)(c - '0' + 52);
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static char *b64_decode(const char *in, size_t len, size_t *out_len) {
    if (len == 0) {
        char *empty = (char *)calloc(1U, 1U);
        if (out_len != NULL) *out_len = 0;
        return empty;
    }
    if ((len & 3U) != 0) {
        return NULL;
    }
    size_t cap = (len / 4U) * 3U;
    char  *out = (char *)malloc(cap + 1U);
    if (out == NULL) {
        return NULL;
    }
    size_t o = 0;
    for (size_t i = 0; i < len; i += 4U) {
        int a = b64_val((unsigned char)in[i]);
        int b = b64_val((unsigned char)in[i + 1U]);
        int c = (in[i + 2U] == '=') ? -2 : b64_val((unsigned char)in[i + 2U]);
        int d = (in[i + 3U] == '=') ? -2 : b64_val((unsigned char)in[i + 3U]);
        if (a < 0 || b < 0 || c == -1 || d == -1) {
            free(out);
            return NULL;
        }
        uint32_t v = ((uint32_t)a << 18U) | ((uint32_t)b << 12U);
        out[o++]   = (char)((v >> 16U) & 0xFFU);
        if (c >= 0) {
            v |= ((uint32_t)c << 6U);
            out[o++] = (char)((v >> 8U) & 0xFFU);
            if (d >= 0) {
                v |= (uint32_t)d;
                out[o++] = (char)(v & 0xFFU);
            }
        }
    }
    out[o] = '\0';
    if (out_len != NULL) {
        *out_len = o;
    }
    return out;
}

/* ---- Path builders ---- */

static fci_status_t cas_paths(const fci_cas_t *cas, const fci_digest_t *key,
                              char *obj_path, size_t obj_cap,
                              char *meta_path, size_t meta_cap,
                              fci_err_t *err) {
    char hex[65];
    fci_digest_to_hex(key, hex);
    char shard[3] = {hex[0], hex[1], '\0'};

    if (obj_path != NULL) {
        int n = snprintf(obj_path, obj_cap, "%s/objects/%s/%s.slz", cas->root_dir, shard, hex);
        if (n < 0 || (size_t)n >= obj_cap) {
            return fci_err_set(err, FCI_ERR_LIMIT, "CAS object path too long");
        }
    }
    if (meta_path != NULL) {
        int n = snprintf(meta_path, meta_cap, "%s/meta/%s/%s.json", cas->root_dir, shard, hex);
        if (n < 0 || (size_t)n >= meta_cap) {
            return fci_err_set(err, FCI_ERR_LIMIT, "CAS meta path too long");
        }
    }
    if ((obj_path != NULL && fci_path_has_parent_ref(obj_path)) ||
        (meta_path != NULL && fci_path_has_parent_ref(meta_path))) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid CAS action path");
    }
    return FCI_OK;
}

static fci_status_t cas_blob_path(const fci_cas_t *cas, const fci_digest_t *key,
                                  char *blob_path, size_t blob_cap, fci_err_t *err) {
    char hex[65];
    fci_digest_to_hex(key, hex);
    char shard[3] = {hex[0], hex[1], '\0'};
    int  n = snprintf(blob_path, blob_cap, "%s/blobs/%s/%s.blob", cas->root_dir, shard, hex);
    if (n < 0 || (size_t)n >= blob_cap) {
        return fci_err_set(err, FCI_ERR_LIMIT, "CAS blob path too long");
    }
    if (fci_path_has_parent_ref(blob_path)) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid CAS blob path");
    }
    return FCI_OK;
}

/* ---- Quarantine support ----
 * Layout: <root>/quarantine/<timestamp_ms>_<pid>_<seq>/{meta.json,archive.slz,reason.txt}
 * Event names use only numeric identifiers; caller-supplied reasons are stored
 * as sanitized text inside reason.txt and never become path components. */

#define CAS_Q_REASON_CAP 256U
#define CAS_Q_EVENT_NAME_CAP 128U

static fci_status_t cas_quarantine_root_path(const fci_cas_t *cas, char *out, size_t cap) {
    int n = snprintf(out, cap, "%s/quarantine", cas->root_dir);
    if (n < 0 || (size_t)n >= cap) {
        return FCI_ERR_LIMIT;
    }
    if (fci_path_has_parent_ref(out)) {
        return FCI_ERR_UNSAFE;
    }
    return FCI_OK;
}

static void cas_sanitize_reason(const char *reason, char *out, size_t cap) {
    if (out == NULL || cap == 0U) {
        return;
    }
    if (reason == NULL || reason[0] == '\0') {
        reason = "unspecified";
    }
    size_t o = 0U;
    for (const unsigned char *p = (const unsigned char *)reason;
         *p != 0U && o + 1U < cap; ++p) {
        unsigned char c = *p;
        if (c < 0x20U || c == 0x7FU) {
            out[o++] = ' ';
        } else {
            out[o++] = (char)c;
        }
    }
    out[o] = '\0';
}

/* Move one active file into quarantine. If the move fails (e.g. a transient
 * Windows sharing violation that outlasts internal retries), fall back to
 * deleting the active corrupt copy so it can never be served again. */
static bool cas_quarantine_relocate(const char *src, const char *dst, bool *moved_out) {
    if (moved_out != NULL) {
        *moved_out = false;
    }
    fci_stat_t st;
    if (fci_stat(src, &st) != FCI_OK || !st.exists) {
        return true; /* concurrent GC or another quarantiner already removed it */
    }
    if (fci_move_file(src, dst, NULL) == FCI_OK) {
        if (moved_out != NULL) {
            *moved_out = true;
        }
        return true;
    }
    fci_stat_t after;
    if (fci_stat(src, &after) != FCI_OK || !after.exists) {
        return true;
    }
    if (fci_remove_file(src) == FCI_OK) {
        return true;
    }
    if (after.is_dir && fci_remove_tree(src, NULL) == FCI_OK) {
        return true;
    }
    return false;
}

static fci_status_t cas_quarantine_locked(const fci_cas_t *cas, const char *hex,
                                          const char *obj_path, const char *meta_path,
                                          const char *reason, fci_err_t *err) {
    fci_stat_t mst;
    fci_stat_t ost;
    bool have_meta = (fci_stat(meta_path, &mst) == FCI_OK && mst.exists);
    bool have_obj  = (fci_stat(obj_path, &ost) == FCI_OK && ost.exists);
    if (!have_meta && !have_obj) {
        return FCI_OK; /* idempotent: already absent/quarantined */
    }

    char qroot[FCI_MAX_PATH];
    fci_status_t qst = cas_quarantine_root_path(cas, qroot, sizeof(qroot));
    if (qst != FCI_OK) {
        return fci_err_set(err, qst, "invalid CAS quarantine root path");
    }

    uint64_t ts      = (uint64_t)fci_wall_time_ms();
    char     qevent[FCI_MAX_PATH];
    bool     created = false;
    for (unsigned attempt = 0U; attempt < 64U; ++attempt) {
        uint64_t seq = cas_next_seq();
        int      en  = snprintf(qevent, sizeof(qevent), "%s/%llu_%lu_%llu",
                                qroot, (unsigned long long)ts, cas_pid(),
                                (unsigned long long)seq);
        if (en < 0 || (size_t)en >= sizeof(qevent)) {
            return fci_err_set(err, FCI_ERR_LIMIT, "CAS quarantine event path too long");
        }
        if (fci_path_has_parent_ref(qevent)) {
            return fci_err_set(err, FCI_ERR_UNSAFE, "unsafe CAS quarantine event path");
        }
        if (fci_file_exists(qevent) || fci_is_dir(qevent)) {
            continue;
        }
        if (fci_mkdir_p(qevent, NULL) == FCI_OK && fci_is_dir(qevent)) {
            created = true;
            break;
        }
    }
    if (!created) {
        /* Cannot preserve diagnostics; still remove active corrupt files so
         * they are not repeatedly parsed/served. */
        if (have_meta) {
            (void)fci_remove_file(meta_path);
        }
        if (have_obj) {
            (void)fci_remove_file(obj_path);
        }
        return fci_err_set(err, FCI_ERR_IO, "failed creating CAS quarantine event directory");
    }

    char qmeta[FCI_MAX_PATH];
    char qobj[FCI_MAX_PATH];
    char qreason[FCI_MAX_PATH];
    int  n1 = snprintf(qmeta, sizeof(qmeta), "%s/meta.json", qevent);
    int  n2 = snprintf(qobj, sizeof(qobj), "%s/archive.slz", qevent);
    int  n3 = snprintf(qreason, sizeof(qreason), "%s/reason.txt", qevent);
    if (n1 < 0 || (size_t)n1 >= sizeof(qmeta) ||
        n2 < 0 || (size_t)n2 >= sizeof(qobj) ||
        n3 < 0 || (size_t)n3 >= sizeof(qreason)) {
        (void)fci_remove_tree(qevent, NULL);
        return fci_err_set(err, FCI_ERR_LIMIT, "CAS quarantine file path too long");
    }

    bool moved_meta = false;
    bool moved_obj  = false;
    bool ok         = true;
    if (have_meta) {
        ok = cas_quarantine_relocate(meta_path, qmeta, &moved_meta) && ok;
    }
    if (have_obj) {
        ok = cas_quarantine_relocate(obj_path, qobj, &moved_obj) && ok;
    }
    if (moved_meta || moved_obj) {
        char safe_reason[CAS_Q_REASON_CAP];
        cas_sanitize_reason(reason, safe_reason, sizeof(safe_reason));
        char diag[1024];
        int  dn = snprintf(diag, sizeof(diag),
                           "timestamp_ms=%llu\nkey=%s\nreason=%s\n"
                           "meta=meta/%.2s/%s.json\narchive=objects/%.2s/%s.slz\n",
                           (unsigned long long)ts, hex, safe_reason,
                           hex, hex, hex, hex);
        if (dn > 0 && (size_t)dn < sizeof(diag)) {
            (void)fci_write_file_atomic(qreason, diag, (size_t)dn, 0644U, NULL);
        }
    } else {
        /* Nothing could be moved (e.g. fallback deletion or vanished files);
         * do not leave an empty event that would inflate quarantine stats. */
        (void)fci_remove_tree(qevent, NULL);
    }
    if (!ok) {
        return fci_err_set(err, FCI_ERR_IO, "failed moving CAS entry into quarantine");
    }
    return FCI_OK;
}

static fci_status_t cas_quarantine_entry(const fci_cas_t *cas, const fci_digest_t *key,
                                         const char *reason, fci_err_t *err) {
    if (cas == NULL || key == NULL || cas->root_dir[0] == '\0') {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid cas_quarantine_key arguments");
    }
    char obj_path[FCI_MAX_PATH];
    char meta_path[FCI_MAX_PATH];
    fci_status_t st = cas_paths(cas, key, obj_path, sizeof(obj_path),
                                meta_path, sizeof(meta_path), err);
    if (st != FCI_OK) {
        return st;
    }
    if (fci_path_has_parent_ref(obj_path) || fci_path_has_parent_ref(meta_path)) {
        return fci_err_set(err, FCI_ERR_UNSAFE, "unsafe CAS quarantine path");
    }
    char hex[65];
    fci_digest_to_hex(key, hex);

    char lock_path[FCI_MAX_PATH];
    int  ln = snprintf(lock_path, sizeof(lock_path), "%s/tmp/q_%s.lock",
                       cas->root_dir, hex);
    bool can_lock = (ln > 0 && (size_t)ln < sizeof(lock_path) &&
                     !fci_path_has_parent_ref(lock_path));

    cas_q_lock();
    fci_file_lock_t file_lock;
    memset(&file_lock, 0, sizeof(file_lock));
    bool have_file_lock = false;
    if (can_lock) {
        have_file_lock = fci_file_lock_acquire(lock_path, &file_lock);
    }
    fci_status_t rc = cas_quarantine_locked(cas, hex, obj_path, meta_path, reason, err);
    if (have_file_lock) {
        fci_file_lock_release(&file_lock);
    }
    cas_q_unlock();
    return rc;
}

fci_status_t fci_cas_quarantine_key(fci_cas_t *cas, const fci_digest_t *key,
                                    const char *reason, fci_err_t *err) {
    return cas_quarantine_entry(cas, key, reason, err);
}

static fci_status_t ensure_parent(const char *path, fci_err_t *err) {
    const char *sl1 = strrchr(path, '/');
    const char *sl2 = strrchr(path, '\\');
    const char *sl  = (sl1 > sl2) ? sl1 : sl2;
    if (sl == NULL || sl == path) {
        return FCI_OK;
    }
    size_t len = (size_t)(sl - path);
    if (len >= FCI_MAX_PATH) {
        return fci_err_set(err, FCI_ERR_LIMIT, "parent path too long");
    }
    char dir[FCI_MAX_PATH];
    memcpy(dir, path, len);
    dir[len] = '\0';
    return fci_mkdir_p(dir, err);
}

/* Recursively stage a file or directory tree via hardlinks (zero-copy, Defender-friendly) */
static fci_status_t copy_tree(const char *src, const char *dst, uint64_t *bytes_copied,
                              fci_err_t *err) {
    fci_stat_t st;
    if (fci_stat(src, &st) != FCI_OK || !st.exists) {
        return fci_err_set(err, FCI_ERR_NOTFOUND, "output path missing: %s", src);
    }
    /* The archive format stores regular files only and the tree walker skips
     * links. Silently dropping symlinks (for example versioned shared-library
     * links in build trees) would restore an incomplete output tree on cache
     * hits, so fail closed and leave the job uncached instead. */
    bool         has_link = false;
    fci_status_t link_st  = fci_path_tree_has_link(src, &has_link, err);
    if (link_st != FCI_OK) {
        return link_st;
    }
    if (has_link) {
        return fci_err_set(err, FCI_ERR_UNSUP,
                           "output contains a symlink or junction; refusing to "
                           "archive incomplete output: %s", src);
    }
    if (!st.is_dir) {
        fci_status_t rc = fci_link_or_copy_file(src, dst, err);
        if (rc == FCI_OK && bytes_copied != NULL) {
            *bytes_copied += st.size;
        }
        return rc;
    }

    fci_str_list_t files;
    memset(&files, 0, sizeof(files));
    fci_status_t rc = fci_walk_files_strict(src, false, false, &files, err);
    if (rc != FCI_OK) {
        fci_str_list_free(&files);
        return rc;
    }
    rc = fci_mkdir_p(dst, err);
    if (rc != FCI_OK) {
        fci_str_list_free(&files);
        return rc;
    }
    for (size_t i = 0; i < files.count; ++i) {
        char sfile[FCI_MAX_PATH];
        char dfile[FCI_MAX_PATH];
        rc = fci_path_join(sfile, sizeof(sfile), src, files.paths[i]);
        if (rc != FCI_OK) break;
        rc = fci_path_join(dfile, sizeof(dfile), dst, files.paths[i]);
        if (rc != FCI_OK) break;
        fci_stat_t fst;
        (void)fci_stat(sfile, &fst);
        rc = fci_link_or_copy_file(sfile, dfile, err);
        if (rc != FCI_OK) break;
        if (bytes_copied != NULL) {
            *bytes_copied += fst.size;
        }
    }
    fci_str_list_free(&files);
    return rc;
}

fci_status_t fci_cas_open(fci_cas_t *cas, const char *root_dir, uint32_t threads, fci_err_t *err) {
    if (cas == NULL || root_dir == NULL || root_dir[0] == '\0') {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid cas_open arguments");
    }
#if defined(FCI_OS_WINDOWS)
    /* '?' and '*' cannot appear in a Windows path outside the leading "\\?\"
     * extended-length prefix. Seeing them elsewhere normally means the CRT
     * converted a non-ACP Unicode path to '?'; reject before creating a
     * literal "??" directory. */
    const char *chk = (strncmp(root_dir, "\\\\?\\", 4U) == 0) ? (root_dir + 4U) : root_dir;
    if (strpbrk(chk, "?*") != NULL) {
        return fci_err_set(err, FCI_ERR_INVAL,
                           "invalid character in CAS root (non-ACP cache path?)");
    }
#endif
    if (fci_path_has_parent_ref(root_dir)) {
        return fci_err_set(err, FCI_ERR_UNSAFE, "unsafe CAS root path");
    }
    memset(cas, 0, sizeof(*cas));
    size_t len = strlen(root_dir);
    if (len >= sizeof(cas->root_dir) - 64U) {
        return fci_err_set(err, FCI_ERR_LIMIT, "CAS root path too long");
    }
    memcpy(cas->root_dir, root_dir, len + 1U);
    cas->threads = (threads > 0) ? threads : fci_os_cpu_count();
    if (cas->threads > 16U) {
        cas->threads = 16U;
    }
    cas->codec = SLZ_CODEC_LZ4;

    /* Fast path: `tmp` is created last during initialization, so when it already
     * exists on a warm cache we avoid 3 extra mkdir_p/stat calls per invocation. */
    char tmp_sub[FCI_MAX_PATH];
    fci_status_t st = fci_path_join(tmp_sub, sizeof(tmp_sub), cas->root_dir, "tmp");
    if (st != FCI_OK) return st;
    if (fci_is_dir(tmp_sub)) {
        return FCI_OK;
    }

    static const char *const k_dirs[] = {"objects", "meta", "blobs", "tmp", "quarantine"};
    for (size_t i = 0; i < sizeof(k_dirs) / sizeof(k_dirs[0]); ++i) {
        char sub[FCI_MAX_PATH];
        st = fci_path_join(sub, sizeof(sub), cas->root_dir, k_dirs[i]);
        if (st != FCI_OK) return st;
        st = fci_mkdir_p(sub, err);
        if (st != FCI_OK) return st;
    }
    return FCI_OK;
}

static fci_status_t archive_pack_staged(const char *out_slz_path,
                                        const char *const *inputs, size_t input_count,
                                        uint32_t threads, int codec,
                                        char *stage_path, size_t stage_cap,
                                        uint64_t *files_out, uint64_t *in_bytes_out,
                                        uint64_t *out_bytes_out, fci_err_t *err) {
    if (out_slz_path == NULL || inputs == NULL || input_count == 0) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid archive_pack arguments");
    }
    fci_status_t st = ensure_parent(out_slz_path, err);
    if (st != FCI_OK) {
        return st;
    }

    slz_create_opts opts;
    memset(&opts, 0, sizeof(opts));
    opts.codec      = (codec != 0) ? codec : SLZ_CODEC_LZ4;
    opts.threads    = threads;
    opts.block_size = 2U * 1024U * 1024U; /* 2 MiB blocks: low RAM & high parallelism */

    /* slibz writes to "<path>.part" before renaming. Packing straight to the
     * final object path makes concurrent puts of the same action key share and
     * truncate that .part file. Stage on a unique path in the same directory,
     * then let the caller publish it with an atomic replace. */
    int pn = snprintf(stage_path, stage_cap, "%s.tmp.%lu.%llu",
                      out_slz_path, cas_pid(), (unsigned long long)cas_next_seq());
    if (pn <= 0 || (size_t)pn >= stage_cap) {
        return fci_err_set(err, FCI_ERR_LIMIT, "archive staging path too long");
    }

    int r = slz_create(stage_path, inputs, input_count, &opts);
    if (r != SLZ_OK) {
        (void)fci_remove_file(stage_path);
        return fci_err_set(err, FCI_ERR_ARCHIVE, "slz_create failed (%s): %s",
                           slz_strerror(r), out_slz_path);
    }
    if (files_out != NULL)     *files_out     = opts.files;
    if (in_bytes_out != NULL)  *in_bytes_out  = opts.in_bytes;
    if (out_bytes_out != NULL) *out_bytes_out = opts.out_bytes;
    return FCI_OK;
}

fci_status_t fci_archive_pack(const char *out_slz_path,
                              const char *const *inputs, size_t input_count,
                              uint32_t threads, int codec,
                              uint64_t *files_out, uint64_t *in_bytes_out, uint64_t *out_bytes_out,
                              fci_err_t *err) {
    char stage_path[FCI_MAX_PATH + 40U];
    fci_status_t st = archive_pack_staged(out_slz_path, inputs, input_count, threads, codec,
                                          stage_path, sizeof(stage_path),
                                          files_out, in_bytes_out, out_bytes_out, err);
    if (st != FCI_OK) {
        return st;
    }
    st = fci_move_file(stage_path, out_slz_path, err);
    if (st != FCI_OK) {
        (void)fci_remove_file(stage_path);
    }
    return st;
}

fci_status_t fci_archive_unpack(const char *archive_path, const char *dest_dir,
                                uint32_t threads, uint64_t max_bytes,
                                uint64_t *files_out, fci_err_t *err) {
    if (archive_path == NULL || dest_dir == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid archive_unpack arguments");
    }
    fci_status_t st = fci_mkdir_p(dest_dir, err);
    if (st != FCI_OK) {
        return st;
    }
    int s_err = SLZ_OK;
    slz_archive *a = slz_open(archive_path, &s_err);
    if (a == NULL) {
        return fci_err_set(err, FCI_ERR_ARCHIVE, "slz_open failed (%s): %s",
                           slz_strerror(s_err), archive_path);
    }

    slz_opts opts;
    memset(&opts, 0, sizeof(opts));
    opts.flags     = SLZ_OVERWRITE;
    opts.threads   = threads;
    opts.max_total = (max_bytes > 0) ? max_bytes : FCI_MAX_ARCHIVE_BYTES;

    int r = slz_extract(a, dest_dir, &opts);
    slz_close(a);
    if (r != SLZ_OK) {
        return fci_err_set(err, FCI_ERR_ARCHIVE, "slz_extract failed (%s): %s",
                           slz_strerror(r), archive_path);
    }
    if (files_out != NULL) {
        *files_out = opts.files;
    }
    return FCI_OK;
}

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
                         fci_err_t *err) {
    if (cas == NULL || action_key == NULL || workspace_root == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid cas_put arguments");
    }

    char obj_path[FCI_MAX_PATH];
    char meta_path[FCI_MAX_PATH];
    fci_status_t st = cas_paths(cas, action_key, obj_path, sizeof(obj_path),
                                meta_path, sizeof(meta_path), err);
    if (st != FCI_OK) {
        return st;
    }

    bool     has_archive   = false;
    uint64_t archive_bytes = 0;
    uint64_t logical_bytes = 0;
    char     arch_hex[65];
    arch_hex[0] = '\0';

    if (output_count > 0 && rel_outputs != NULL) {
        /* Stage outputs under <cas>/tmp/stage_<ts>_<seq>/payload/<rel> so slibz preserves
         * exact workspace-relative hierarchy without basename collisions. */
        uint64_t seq = cas_next_seq();
        uint64_t ts  = fci_now_ns();
        char     stage_root[FCI_MAX_PATH];
        char     payload_dir[FCI_MAX_PATH];
        int n = snprintf(stage_root, sizeof(stage_root), "%s/tmp/st_%lu_%llu_%llu",
                         cas->root_dir, cas_pid(), (unsigned long long)ts, (unsigned long long)seq);
        if (n < 0 || (size_t)n >= sizeof(stage_root)) {
            return fci_err_set(err, FCI_ERR_LIMIT, "staging path too long");
        }
        st = fci_path_join(payload_dir, sizeof(payload_dir), stage_root, "payload");
        if (st != FCI_OK) return st;
        st = fci_mkdir_p(payload_dir, err);
        if (st != FCI_OK) return st;

        for (size_t i = 0; i < output_count; ++i) {
            if (!fci_path_is_safe_rel(rel_outputs[i])) {
                (void)fci_remove_tree(stage_root, NULL);
                return fci_err_set(err, FCI_ERR_UNSAFE, "unsafe output path: %s", rel_outputs[i]);
            }
            char src[FCI_MAX_PATH];
            char dst[FCI_MAX_PATH];
            st = fci_path_join(src, sizeof(src), workspace_root, rel_outputs[i]);
            if (st == FCI_OK) {
                st = fci_path_join(dst, sizeof(dst), payload_dir, rel_outputs[i]);
            }
            if (st == FCI_OK) {
                st = copy_tree(src, dst, &logical_bytes, err);
            }
            if (st != FCI_OK) {
                (void)fci_remove_tree(stage_root, NULL);
                return st;
            }
        }

        const char *pack_inputs[1] = {payload_dir};
        uint64_t    files_packed   = 0;
        uint64_t    in_b           = 0;
        char        staged[FCI_MAX_PATH + 40U];
        st = archive_pack_staged(obj_path, pack_inputs, 1U, cas->threads, cas->codec,
                                 staged, sizeof(staged),
                                 &files_packed, &in_b, &archive_bytes, err);
        (void)fci_remove_tree(stage_root, NULL);
        if (st != FCI_OK) {
            return st;
        }

        /* Hash the private staging file: the published object path can be
         * replaced concurrently by another put (DrvFs briefly removes it). */
        fci_digest_t adig;
        st = fci_blake3_file(staged, &adig, NULL, err);
        if (st == FCI_OK) {
            st = fci_move_file(staged, obj_path, err);
        }
        if (st != FCI_OK) {
            (void)fci_remove_file(staged);
            return st;
        }
        fci_digest_to_hex(&adig, arch_hex);
        has_archive = true;
    }

    if (archive_bytes_out != NULL) {
        *archive_bytes_out = archive_bytes;
    }

    /* Cap cached log sizes at 256 KiB per stream so metadata remains tiny & fast */
    size_t max_cap_log = 256U * 1024U;
    size_t so_len      = (stdout_buf != NULL) ? (stdout_len < max_cap_log ? stdout_len : max_cap_log) : 0;
    size_t se_len      = (stderr_buf != NULL) ? (stderr_len < max_cap_log ? stderr_len : max_cap_log) : 0;
    size_t b64_so_len  = 0;
    size_t b64_se_len  = 0;
    char  *b64_so      = (so_len > 0) ? b64_encode((const uint8_t *)stdout_buf, so_len, &b64_so_len) : NULL;
    char  *b64_se      = (se_len > 0) ? b64_encode((const uint8_t *)stderr_buf, se_len, &b64_se_len) : NULL;

    /* Serialize metadata JSON with sJson */
    JsonArena *ja = json_arena_create(NULL, 32U * 1024U);
    if (ja == NULL) {
        free(b64_so);
        free(b64_se);
        return fci_err_set(err, FCI_ERR_NOMEM, "failed creating sJson arena for CAS meta");
    }

    JsonValue *root = json_make_object(ja);
    (void)json_obj_setz(root, ja, "schema", json_make_int(ja, 1));
    (void)json_obj_setz(root, ja, "job_id", json_make_stringz(ja, job_id ? job_id : ""));
    (void)json_obj_setz(root, ja, "exit_code", json_make_int(ja, (int64_t)exit_code));
    (void)json_obj_setz(root, ja, "duration_ns", json_make_int(ja, (int64_t)duration_ns));
    (void)json_obj_setz(root, ja, "timestamp_ms", json_make_int(ja, fci_wall_time_ms()));
    (void)json_obj_setz(root, ja, "has_archive", json_make_bool(ja, has_archive));
    (void)json_obj_setz(root, ja, "archive_blake3", json_make_stringz(ja, arch_hex));
    (void)json_obj_setz(root, ja, "archive_bytes", json_make_int(ja, (int64_t)archive_bytes));
    (void)json_obj_setz(root, ja, "logical_bytes", json_make_int(ja, (int64_t)logical_bytes));
    (void)json_obj_setz(root, ja, "stdout_b64",
                        json_make_string(ja, b64_so ? b64_so : "", (uint32_t)b64_so_len));
    (void)json_obj_setz(root, ja, "stderr_b64",
                        json_make_string(ja, b64_se ? b64_se : "", (uint32_t)b64_se_len));

    char  *json_out = NULL;
    size_t json_len = 0;
    JsonWriteOpts wopts;
    memset(&wopts, 0, sizeof(wopts));
    wopts.trailing_nl = true;

    JsonError jerr = json_write_arena(root, ja, &json_out, &json_len, &wopts);
    free(b64_so);
    free(b64_se);

    if (jerr != JSON_OK || json_out == NULL) {
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_IO, "sJson serialization failed for CAS metadata");
    }

    st = fci_write_file_atomic(meta_path, json_out, json_len, 0644U, err);
    json_arena_destroy(ja);
    return st;
}

fci_status_t fci_cas_get_ex(const fci_cas_t *cas,
                            const fci_digest_t *action_key,
                            const char *workspace_root,
                            const char *const *declared_outputs,
                            size_t declared_output_count,
                            fci_cas_restore_t *out,
                            fci_err_t *err) {
    if (cas == NULL || action_key == NULL || workspace_root == NULL || out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid cas_get arguments");
    }
    memset(out, 0, sizeof(*out));
    if (declared_outputs != NULL) {
        for (size_t oi = 0; oi < declared_output_count; ++oi) {
            const char *rel = declared_outputs[oi];
            if (rel == NULL || strcmp(rel, ".") == 0) continue;
            if (!fci_path_is_safe_rel(rel)) {
                return fci_err_set(err, FCI_ERR_UNSAFE,
                                   "unsafe declared output path: %s", rel);
            }
        }
    }

    char obj_path[FCI_MAX_PATH];
    char meta_path[FCI_MAX_PATH];
    fci_status_t st = cas_paths(cas, action_key, obj_path, sizeof(obj_path),
                                meta_path, sizeof(meta_path), err);
    if (st != FCI_OK) {
        return st;
    }

    uint8_t   *mdata = NULL;
    size_t     mlen  = 0U;
    fci_stat_t mstat;
    memset(&mstat, 0, sizeof(mstat));
    if (fci_read_file_meta(meta_path, 4U * 1024U * 1024U, &mdata, &mlen, &mstat, NULL) != FCI_OK) {
        if (fci_file_exists(meta_path)) {
            (void)cas_quarantine_entry(cas, action_key, "metadata_unreadable", NULL);
        }
        out->hit = false;
        return FCI_OK;
    }

    JsonArena *ja = json_arena_create(NULL, 32U * 1024U);
    if (ja == NULL) {
        free(mdata);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM creating sJson arena for CAS lookup");
    }

    JsonError  jerr = JSON_OK;
    JsonValue *root = json_parse(ja, (const char *)mdata, mlen, &jerr);
    free(mdata);
    if (root == NULL || !json_is_object(root)) {
        json_arena_destroy(ja);
        (void)cas_quarantine_entry(cas, action_key, "metadata_json_invalid", NULL);
        out->hit = false;
        return FCI_OK;
    }

    cas_meta_v1_t meta;
    if (!cas_meta_validate_v1(root, &meta)) {
        json_arena_destroy(ja);
        (void)cas_quarantine_entry(cas, action_key, "metadata_schema_invalid", NULL);
        out->hit = false;
        return FCI_OK;
    }

    if (meta.has_archive) {
        if (!fci_is_regular_file(obj_path)) {
            json_arena_destroy(ja);
            (void)cas_quarantine_entry(cas, action_key, "archive_missing", NULL);
            out->hit = false;
            return FCI_OK;
        }
        /* Verify cryptographic integrity of the .slz archive before extracting */
        fci_digest_t actual_dig;
        if (fci_blake3_file(obj_path, &actual_dig, NULL, NULL) != FCI_OK) {
            json_arena_destroy(ja);
            (void)cas_quarantine_entry(cas, action_key, "archive_unreadable", NULL);
            out->hit = false;
            return FCI_OK;
        }
        char actual_hex[65];
        fci_digest_to_hex(&actual_dig, actual_hex);
        if (memcmp(actual_hex, meta.archive_hex, 64U) != 0) {
            json_arena_destroy(ja);
            (void)cas_quarantine_entry(cas, action_key, "archive_blake3_mismatch", NULL);
            out->hit = false;
            return FCI_OK;
        }

        /* Extract archive into temp dir, then restore payload/<rel> -> workspace/<rel> */
        uint64_t seq = cas_next_seq();
        uint64_t ts  = fci_now_ns();
        char     ext_root[FCI_MAX_PATH];
        char     payload_dir[FCI_MAX_PATH];
        int n = snprintf(ext_root, sizeof(ext_root), "%s/tmp/ex_%lu_%llu_%llu",
                         cas->root_dir, cas_pid(), (unsigned long long)ts, (unsigned long long)seq);
        if (n < 0 || (size_t)n >= sizeof(ext_root)) {
            json_arena_destroy(ja);
            return fci_err_set(err, FCI_ERR_LIMIT, "extract temp path too long");
        }

        uint64_t extracted_files = 0;
        st = fci_archive_unpack(obj_path, ext_root, cas->threads, FCI_MAX_ARCHIVE_BYTES,
                                &extracted_files, err);
        if (st != FCI_OK) {
            (void)fci_remove_tree(ext_root, NULL);
            json_arena_destroy(ja);
            (void)cas_quarantine_entry(cas, action_key, "archive_extract_failed", NULL);
            out->hit = false;
            return FCI_OK;
        }

        st = fci_path_join(payload_dir, sizeof(payload_dir), ext_root, "payload");
        if (st != FCI_OK || !fci_is_dir(payload_dir)) {
            /* Archive lacked expected payload/ root -> corrupted entry */
            (void)fci_remove_tree(ext_root, NULL);
            json_arena_destroy(ja);
            (void)cas_quarantine_entry(cas, action_key, "archive_payload_missing", NULL);
            out->hit = false;
            return FCI_OK;
        }
        bool unsafe = false;
        {
            fci_str_list_t files;
            memset(&files, 0, sizeof(files));
            st = fci_walk_files_strict(payload_dir, false, false, &files, err);
            if (st == FCI_OK) {
                for (size_t i = 0; i < files.count; ++i) {
                    if (!fci_path_is_safe_rel(files.paths[i])) {
                        unsafe = true;
                        break;
                    }
                }
            }
            /* Full snapshot restore: drop previous declared outputs before moving
             * archived files so stale outputs absent from the archive cannot
             * survive a cache hit. "." is the workspace root and is never pruned. */
            if (st == FCI_OK && !unsafe && declared_outputs != NULL) {
                for (size_t oi = 0; oi < declared_output_count; ++oi) {
                    const char *rel = declared_outputs[oi];
                    if (rel == NULL || rel[0] == '\0' || strcmp(rel, ".") == 0) {
                        continue;
                    }
                    char target[FCI_MAX_PATH];
                    st = fci_path_join(target, sizeof(target), workspace_root, rel);
                    if (st != FCI_OK) break;
                    st = fci_remove_tree(target, err);
                    if (st != FCI_OK) break;
                }
            }
            if (st == FCI_OK && !unsafe) {
                for (size_t i = 0; i < files.count; ++i) {
                    char sfile[FCI_MAX_PATH];
                    char dfile[FCI_MAX_PATH];
                    st = fci_path_join(sfile, sizeof(sfile), payload_dir, files.paths[i]);
                    if (st == FCI_OK) {
                        st = fci_path_join(dfile, sizeof(dfile), workspace_root, files.paths[i]);
                    }
                    if (st == FCI_OK) {
                        /* Move directly out of ephemeral extract dir -> zero-copy restore */
                        st = fci_move_file(sfile, dfile, err);
                    }
                    if (st != FCI_OK) {
                        break;
                    }
                }
                if (st == FCI_OK && !unsafe) {
                    out->unpacked_files = (uint64_t)files.count;
                }
            }
            fci_str_list_free(&files);
        }
        (void)fci_remove_tree(ext_root, NULL);
        if (unsafe) {
            json_arena_destroy(ja);
            (void)cas_quarantine_entry(cas, action_key, "archive_unsafe_path", NULL);
            return fci_err_set(err, FCI_ERR_UNSAFE, "unsafe path in CAS archive");
        }
        if (st != FCI_OK) {
            json_arena_destroy(ja);
            return st;
        }
    } else if (fci_file_exists(obj_path)) {
        /* Metadata says this entry has no archive but an object is present. */
        json_arena_destroy(ja);
        (void)cas_quarantine_entry(cas, action_key, "archive_unexpected", NULL);
        out->hit = false;
        return FCI_OK;
    }

    /* Refresh mtime on cache hit so GC evicts by LRU rather than creation time */
    cas_touch_mtime_known(meta_path, mstat.mtime_ns);
    if (meta.has_archive) {
        cas_touch_mtime(obj_path);
    }

    /* Decode cached stdout/stderr */
    if (meta.stdout_b64_len > 0U) {
        out->stdout_buf = b64_decode(meta.stdout_b64, (size_t)meta.stdout_b64_len,
                                     &out->stdout_len);
    }
    if (meta.stderr_b64_len > 0U) {
        out->stderr_buf = b64_decode(meta.stderr_b64, (size_t)meta.stderr_b64_len,
                                     &out->stderr_len);
    }

    out->hit                  = true;
    out->exit_code            = (int)meta.exit_code;
    out->original_duration_ns = meta.duration_ns;
    out->archive_bytes        = meta.archive_bytes;

    json_arena_destroy(ja);
    return FCI_OK;
}

fci_status_t fci_cas_get(const fci_cas_t *cas,
                         const fci_digest_t *action_key,
                         const char *workspace_root,
                         fci_cas_restore_t *out,
                         fci_err_t *err) {
    return fci_cas_get_ex(cas, action_key, workspace_root, NULL, 0U, out, err);
}

void fci_cas_restore_free(fci_cas_restore_t *r) {
    if (r == NULL) {
        return;
    }
    free(r->stdout_buf);
    free(r->stderr_buf);
    memset(r, 0, sizeof(*r));
}

fci_status_t fci_cas_put_blob(const fci_cas_t *cas, const fci_digest_t *key,
                              const char *file_path, fci_err_t *err) {
    if (cas == NULL || key == NULL || file_path == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid cas_put_blob arguments");
    }
    char bpath[FCI_MAX_PATH];
    fci_status_t st = cas_blob_path(cas, key, bpath, sizeof(bpath), err);
    if (st != FCI_OK) {
        return st;
    }
    if (fci_file_exists(bpath)) {
        return FCI_OK; /* Content-addressed deduplication: identical blob already stored */
    }
    return fci_copy_file_cow(file_path, bpath, err);
}

bool fci_cas_has_blob(const fci_cas_t *cas, const fci_digest_t *key) {
    if (cas == NULL || key == NULL) {
        return false;
    }
    char bpath[FCI_MAX_PATH];
    if (cas_blob_path(cas, key, bpath, sizeof(bpath), NULL) != FCI_OK) {
        return false;
    }
    return fci_is_regular_file(bpath);
}

fci_status_t fci_cas_get_blob(const fci_cas_t *cas, const fci_digest_t *key,
                              const char *dest_path, bool *hit_out, fci_err_t *err) {
    if (cas == NULL || key == NULL || dest_path == NULL || hit_out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid cas_get_blob arguments");
    }
    *hit_out = false;
    char bpath[FCI_MAX_PATH];
    fci_status_t st = cas_blob_path(cas, key, bpath, sizeof(bpath), err);
    if (st != FCI_OK) {
        return st;
    }
    fci_err_t rerr;
    fci_err_clear(&rerr);
    int64_t src_mtime_ns = 0;
    if (fci_path_has_parent_ref(bpath)) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid CAS blob path");
    }
    st = fci_restore_file_meta(bpath, dest_path, &src_mtime_ns, &rerr);
    if (st == FCI_OK) {
        cas_touch_mtime_known(bpath, src_mtime_ns);
        *hit_out = true;
        return FCI_OK;
    }
    if (st == FCI_ERR_NOTFOUND) {
        return FCI_OK;
    }
    if (err != NULL) {
        *err = rerr;
    }
    return st;
}

fci_status_t fci_cas_put_blob_mem(const fci_cas_t *cas, const fci_digest_t *key,
                                  const void *data, size_t len, fci_err_t *err) {
    if (cas == NULL || key == NULL || (data == NULL && len > 0U)) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid cas_put_blob_mem arguments");
    }
    char bpath[FCI_MAX_PATH];
    fci_status_t st = cas_blob_path(cas, key, bpath, sizeof(bpath), err);
    if (st != FCI_OK) {
        return st;
    }
    if (fci_file_exists(bpath)) {
        return FCI_OK;
    }
    return fci_write_file_atomic(bpath, data, len, 0644U, err);
}

fci_status_t fci_cas_read_blob(const fci_cas_t *cas, const fci_digest_t *key,
                               size_t max_bytes, uint8_t **out_data, size_t *out_len,
                               bool *hit_out, fci_err_t *err) {
    if (cas == NULL || key == NULL || out_data == NULL || out_len == NULL || hit_out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid cas_read_blob arguments");
    }
    *out_data = NULL;
    *out_len  = 0U;
    *hit_out  = false;
    char bpath[FCI_MAX_PATH];
    fci_status_t st = cas_blob_path(cas, key, bpath, sizeof(bpath), err);
    if (st != FCI_OK) {
        return st;
    }
    fci_err_t  rerr;
    fci_stat_t bmeta;
    fci_err_clear(&rerr);
    memset(&bmeta, 0, sizeof(bmeta));
    st = fci_read_file_meta(bpath, max_bytes, out_data, out_len, &bmeta, &rerr);
    if (st == FCI_OK) {
        cas_touch_mtime_known(bpath, bmeta.mtime_ns);
        *hit_out = true;
        return FCI_OK;
    }
    if (st == FCI_ERR_NOTFOUND) {
        return FCI_OK;
    }
    if (err != NULL) {
        *err = rerr;
    }
    return st;
}

typedef struct {
    char     meta_path[FCI_MAX_PATH];
    char     obj_path[FCI_MAX_PATH];
    int64_t  mtime_ns;
    uint64_t meta_bytes;
    uint64_t obj_bytes;
    bool     has_obj;
} gc_item_t;

static int cmp_gc_oldest(const void *a, const void *b) {
    const gc_item_t *x = (const gc_item_t *)a;
    const gc_item_t *y = (const gc_item_t *)b;
    if (x->mtime_ns < y->mtime_ns) return -1;
    if (x->mtime_ns > y->mtime_ns) return 1;
    return 0;
}

static bool cas_is_stale_stage_name(const char *rel) {
    const char *base = rel;
    for (const char *p = rel; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    if (strstr(base, ".tmp.") != NULL || strstr(base, ".cp.") != NULL) {
        return true;
    }
    size_t n = strlen(base);
    return n >= 5U && strcmp(base + n - 5U, ".part") == 0;
}

/* Count quarantine event directories (top-level segments under quarantine/)
 * and the bytes they occupy. Quarantine is intentionally outside the LRU/GC
 * budget; GC preserves it and reports it consistently. Missing or concurrently
 * removed files are skipped rather than failing stats/GC. */
static void scan_quarantine_stats(const fci_cas_t *cas, fci_cas_stats_t *stats) {
    char qroot[FCI_MAX_PATH];
    if (cas_quarantine_root_path(cas, qroot, sizeof(qroot)) != FCI_OK ||
        !fci_is_dir(qroot)) {
        return;
    }
    fci_str_list_t files;
    memset(&files, 0, sizeof(files));
    if (fci_walk_files(qroot, false, &files, NULL) != FCI_OK) {
        fci_str_list_free(&files);
        return;
    }
    char   prev[CAS_Q_EVENT_NAME_CAP];
    size_t prev_len = 0U;
    prev[0] = '\0';
    for (size_t i = 0U; i < files.count; ++i) {
        const char *rel = files.paths[i];
        if (rel == NULL || rel[0] == '\0') {
            continue;
        }
        char full[FCI_MAX_PATH];
        if (fci_path_join(full, sizeof(full), qroot, rel) != FCI_OK) {
            continue;
        }
        fci_stat_t st;
        if (fci_stat(full, &st) != FCI_OK || !st.exists || st.is_dir) {
            continue;
        }
        size_t seg = 0U;
        while (rel[seg] != '\0' && rel[seg] != '/' && rel[seg] != '\\') {
            seg++;
        }
        if (seg > 0U) {
            if (seg < sizeof(prev)) {
                if (!(seg == prev_len && memcmp(prev, rel, seg) == 0)) {
                    stats->quarantined_entries++;
                    memcpy(prev, rel, seg);
                    prev[seg] = '\0';
                    prev_len = seg;
                }
            } else {
                stats->quarantined_entries++;
            }
        }
        stats->quarantined_bytes += st.size;
    }
    fci_str_list_free(&files);
}

static fci_status_t scan_cas_entries(const fci_cas_t *cas,
                                     gc_item_t **items_out, size_t *count_out,
                                     fci_cas_stats_t *stats, fci_err_t *err) {
    memset(stats, 0, sizeof(*stats));
    *items_out = NULL;
    *count_out = 0;

    char meta_root[FCI_MAX_PATH];
    char blobs_root[FCI_MAX_PATH];
    fci_status_t st = fci_path_join(meta_root, sizeof(meta_root), cas->root_dir, "meta");
    if (st != FCI_OK) return st;
    st = fci_path_join(blobs_root, sizeof(blobs_root), cas->root_dir, "blobs");
    if (st != FCI_OK) return st;

    fci_str_list_t mfiles;
    memset(&mfiles, 0, sizeof(mfiles));
    if (fci_is_dir(meta_root)) {
        st = fci_walk_files_strict(meta_root, false, false, &mfiles, err);
        if (st != FCI_OK) {
            fci_str_list_free(&mfiles);
            return st;
        }
    }

    fci_str_list_t bfiles;
    memset(&bfiles, 0, sizeof(bfiles));
    if (fci_is_dir(blobs_root)) {
        st = fci_walk_files_strict(blobs_root, false, false, &bfiles, err);
        if (st != FCI_OK) {
            fci_str_list_free(&mfiles);
            fci_str_list_free(&bfiles);
            return st;
        }
    }

    size_t total_n = mfiles.count + bfiles.count;
    gc_item_t *items = NULL;
    if (total_n > 0) {
        items = (gc_item_t *)calloc(total_n, sizeof(gc_item_t));
        if (items == NULL) {
            fci_str_list_free(&mfiles);
            fci_str_list_free(&bfiles);
            return fci_err_set(err, FCI_ERR_NOMEM, "OOM scanning CAS entries");
        }
    }

    size_t idx = 0;
    for (size_t i = 0; i < mfiles.count; ++i) {
        if (cas_is_stale_stage_name(mfiles.paths[i])) {
            continue;
        }
        gc_item_t *it = &items[idx];
        if (fci_path_join(it->meta_path, sizeof(it->meta_path), meta_root, mfiles.paths[i]) != FCI_OK) {
            continue;
        }
        fci_stat_t mst;
        if (fci_stat(it->meta_path, &mst) != FCI_OK || !mst.exists) {
            continue;
        }
        it->mtime_ns   = mst.mtime_ns;
        it->meta_bytes = mst.size;
        it->obj_bytes  = 0ULL;
        it->has_obj    = false;
        stats->total_meta_bytes += mst.size;

        /* Derive matching .slz object path if name ends with .json */
        size_t rlen = strlen(mfiles.paths[i]);
        if (rlen > 5U && strcmp(mfiles.paths[i] + rlen - 5U, ".json") == 0) {
            char rel_slz[FCI_MAX_PATH];
            if (rlen + 4U < sizeof(rel_slz)) {
                memcpy(rel_slz, mfiles.paths[i], rlen - 5U);
                memcpy(rel_slz + rlen - 5U, ".slz", 5U);
                char obj_root[FCI_MAX_PATH];
                if (fci_path_join(obj_root, sizeof(obj_root), cas->root_dir, "objects") == FCI_OK &&
                    fci_path_join(it->obj_path, sizeof(it->obj_path), obj_root, rel_slz) == FCI_OK) {
                    fci_stat_t ost;
                    if (fci_stat(it->obj_path, &ost) == FCI_OK && ost.exists) {
                        it->has_obj   = true;
                        it->obj_bytes = ost.size;
                        stats->total_archive_bytes += ost.size;
                    }
                }
            }
        }
        stats->entry_count++;
        idx++;
    }

    for (size_t i = 0; i < bfiles.count; ++i) {
        if (cas_is_stale_stage_name(bfiles.paths[i])) {
            continue;
        }
        gc_item_t *it = &items[idx];
        if (fci_path_join(it->meta_path, sizeof(it->meta_path), blobs_root, bfiles.paths[i]) != FCI_OK) {
            continue;
        }
        fci_stat_t bst;
        if (fci_stat(it->meta_path, &bst) != FCI_OK || !bst.exists) {
            continue;
        }
        it->mtime_ns   = bst.mtime_ns;
        it->meta_bytes = bst.size;
        it->obj_bytes  = 0ULL;
        it->has_obj    = false;
        stats->total_archive_bytes += bst.size;
        stats->entry_count++;
        idx++;
    }

    fci_str_list_free(&mfiles);
    fci_str_list_free(&bfiles);

    scan_quarantine_stats(cas, stats);

    *items_out = items;
    *count_out = idx;
    return FCI_OK;
}

fci_status_t fci_cas_stats(const fci_cas_t *cas, fci_cas_stats_t *out, fci_err_t *err) {
    if (cas == NULL || out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid cas_stats arguments");
    }
    gc_item_t *items = NULL;
    size_t     count = 0;
    fci_status_t st = scan_cas_entries(cas, &items, &count, out, err);
    free(items);
    return st;
}

static void cas_cleanup_tree(const char *root, bool stage_only, fci_cas_stats_t *out) {
    fci_str_list_t files;
    memset(&files, 0, sizeof(files));
    if (fci_walk_files(root, true, &files, NULL) != FCI_OK) {
        return;
    }
    const int64_t max_age_ms = 24LL * 60LL * 60LL * 1000LL;
    int64_t       cutoff     = fci_wall_time_ms() - max_age_ms;
    for (size_t i = 0; i < files.count; ++i) {
        if (stage_only && !cas_is_stale_stage_name(files.paths[i])) {
            continue;
        }
        /* Cross-process quarantine locks live under tmp/ and may be held by a
         * running process for longer than the stale-file grace period; never
         * unlink them (a fresh process would recreate a different inode and
         * acquire an independent lock). */
        size_t rlen = strlen(files.paths[i]);
        if (rlen >= 5U && strcmp(files.paths[i] + rlen - 5U, ".lock") == 0) {
            continue;
        }
        char full[FCI_MAX_PATH];
        if (fci_path_join(full, sizeof(full), root, files.paths[i]) != FCI_OK) {
            continue;
        }
        fci_stat_t st;
        if (fci_stat(full, &st) != FCI_OK || !st.exists || st.is_dir) {
            continue;
        }
        if (st.mtime_ns / 1000000LL < cutoff && fci_remove_file(full) == FCI_OK) {
            out->reclaimed_bytes += st.size;
        }
    }
    fci_str_list_free(&files);
}

/* A put publishes objects/<shard>/<hex>.slz before writing the matching
 * meta/<shard>/<hex>.json. A crash in that window leaves an archive the LRU
 * scan never visits (it only enumerates meta/ and blobs/), so it leaks
 * forever. Reclaim such orphans after the same one-day grace period used for
 * staging temps: the publish-to-meta window is tiny, so a fresh orphan always
 * belongs to a put that may still complete. Old objects with metadata are
 * owned by the LRU and are left alone here. */
static void cas_cleanup_orphan_objects(const fci_cas_t *cas, fci_cas_stats_t *out) {
    char obj_root[FCI_MAX_PATH];
    char meta_root[FCI_MAX_PATH];
    if (fci_path_join(obj_root, sizeof(obj_root), cas->root_dir, "objects") != FCI_OK ||
        fci_path_join(meta_root, sizeof(meta_root), cas->root_dir, "meta") != FCI_OK) {
        return;
    }
    if (!fci_is_dir(obj_root)) {
        return;
    }
    fci_str_list_t files;
    memset(&files, 0, sizeof(files));
    if (fci_walk_files(obj_root, true, &files, NULL) != FCI_OK) {
        return;
    }
    const int64_t max_age_ms = 24LL * 60LL * 60LL * 1000LL;
    int64_t       cutoff     = fci_wall_time_ms() - max_age_ms;
    for (size_t i = 0; i < files.count; ++i) {
        const char *rel = files.paths[i];
        size_t      n   = strlen(rel);
        if (n < 6U || strcmp(rel + n - 4U, ".slz") != 0) {
            continue;
        }
        char full[FCI_MAX_PATH];
        if (fci_path_join(full, sizeof(full), obj_root, rel) != FCI_OK) {
            continue;
        }
        fci_stat_t st;
        if (fci_stat(full, &st) != FCI_OK || !st.exists || st.is_dir) {
            continue;
        }
        if (st.mtime_ns / 1000000LL >= cutoff) {
            continue;
        }
        char meta_rel[FCI_MAX_PATH];
        if (n + 1U > sizeof(meta_rel)) {
            continue;
        }
        memcpy(meta_rel, rel, n - 4U);
        memcpy(meta_rel + n - 4U, ".json", 6U);
        char meta_full[FCI_MAX_PATH];
        if (fci_path_join(meta_full, sizeof(meta_full), meta_root, meta_rel) != FCI_OK) {
            continue;
        }
        if (fci_file_exists(meta_full)) {
            continue;
        }
        if (fci_remove_file(full) == FCI_OK) {
            out->reclaimed_bytes += st.size;
        }
    }
    fci_str_list_free(&files);
}

/* Crashed or interrupted stages leave rc_*.part / st_* / ex_* entries under
 * <cas>/tmp forever: the LRU scan only looks at meta/ and blobs/. Clean files
 * older than a day so an active parallel build is never touched. Archive
 * staging files (*.tmp.<pid>.<seq>, *.part) can be orphaned directly in
 * objects/ by a killed put, and atomic metadata/blob temps can be orphaned in
 * meta/ and blobs/, so sweep those too. */
/* Remove stale st_* / ex_* staging/extract directories under <cas>/tmp once
 * the directory itself and every file inside it are older than max_age_ms. */
static void cas_cleanup_stale_tmp_dirs(const char *tmp_root, fci_cas_stats_t *out) {
    if (!fci_is_dir(tmp_root)) return;
    const int64_t max_age_ms = 24LL * 60LL * 60LL * 1000LL;
    int64_t       cutoff     = fci_wall_time_ms() - max_age_ms;

    fci_str_list_t dirs;
    memset(&dirs, 0, sizeof(dirs));
#if defined(FCI_OS_WINDOWS)
    {
        char pattern[FCI_MAX_PATH + 8U];
        if (fci_path_join(pattern, sizeof(pattern), tmp_root, "*") == FCI_OK) {
            fci_win_wstr_t wpat;
            if (fci_win_wpath_from_utf8(pattern, &wpat)) {
                WIN32_FIND_DATAW fd;
                HANDLE h = FindFirstFileW(wpat.ptr, &fd);
                fci_win_wstr_free(&wpat);
                if (h != INVALID_HANDLE_VALUE) {
                    do {
                        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 &&
                            (wcsncmp(fd.cFileName, L"st_", 3U) == 0 ||
                             wcsncmp(fd.cFileName, L"ex_", 3U) == 0)) {
                            char *name = fci_win_wide_to_utf8(fd.cFileName);
                            if (name != NULL) {
                                (void)fci_str_list_push(&dirs, name);
                                free(name);
                            }
                        }
                    } while (FindNextFileW(h, &fd));
                    FindClose(h);
                }
            }
        }
    }
#else
    DIR *dp = opendir(tmp_root);
    if (dp != NULL) {
        struct dirent *de;
        while ((de = readdir(dp)) != NULL) {
            const char *name = de->d_name;
            if (strncmp(name, "st_", 3U) == 0 || strncmp(name, "ex_", 3U) == 0) {
                (void)fci_str_list_push(&dirs, name);
            }
        }
        closedir(dp);
    }
#endif

    for (size_t i = 0U; i < dirs.count; ++i) {
        char dpath[FCI_MAX_PATH];
        if (fci_path_join(dpath, sizeof(dpath), tmp_root, dirs.paths[i]) != FCI_OK) {
            continue;
        }
        fci_stat_t dst;
        if (fci_stat(dpath, &dst) != FCI_OK || !dst.exists || !dst.is_dir) {
            continue;
        }
        if (dst.mtime_ns / 1000000LL >= cutoff) {
            continue;
        }
        fci_str_list_t inner;
        memset(&inner, 0, sizeof(inner));
        bool     all_stale = true;
        uint64_t bytes     = 0ULL;
        /* Cleanup is intentionally tolerant of unreadable/vanished staging
         * trees, but never treat a failed walk as an empty all-stale tree. */
        bool walked = (fci_walk_files(dpath, true, &inner, NULL) == FCI_OK);
        if (walked) {
            for (size_t k = 0U; k < inner.count; ++k) {
                char fpath[FCI_MAX_PATH];
                fci_stat_t fst;
                if (fci_path_join(fpath, sizeof(fpath), dpath, inner.paths[k]) != FCI_OK ||
                    fci_stat(fpath, &fst) != FCI_OK || !fst.exists ||
                    fst.mtime_ns / 1000000LL >= cutoff) {
                    all_stale = false;
                    break;
                }
                bytes += fst.size;
            }
        } else {
            all_stale = false;
        }
        fci_str_list_free(&inner);
        if (walked && all_stale && fci_remove_tree(dpath, NULL) == FCI_OK) {
            out->reclaimed_bytes += bytes;
        }
    }
    fci_str_list_free(&dirs);
}

static void cas_cleanup_stale_tmp(const fci_cas_t *cas, fci_cas_stats_t *out) {
    static const struct {
        const char *name;
        bool        stage_only;
    } dirs[] = {
        {"tmp", false},
        {"objects", true},
        {"meta", true},
        {"blobs", true}
    };
    char sub[FCI_MAX_PATH];
    for (size_t i = 0U; i < sizeof(dirs) / sizeof(dirs[0]); ++i) {
        if (fci_path_join(sub, sizeof(sub), cas->root_dir, dirs[i].name) == FCI_OK) {
            if (i == 0U) {
                cas_cleanup_stale_tmp_dirs(sub, out);
            }
            cas_cleanup_tree(sub, dirs[i].stage_only, out);
        }
    }
}

fci_status_t fci_cas_gc(const fci_cas_t *cas, uint64_t max_bytes,
                        fci_cas_stats_t *out, fci_err_t *err) {
    if (cas == NULL || out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid cas_gc arguments");
    }
    gc_item_t *items = NULL;
    size_t     count = 0;
    fci_status_t st = scan_cas_entries(cas, &items, &count, out, err);
    if (st != FCI_OK) {
        return st;
    }

    uint64_t reclaimed_before = out->reclaimed_bytes;
    cas_cleanup_stale_tmp(cas, out);
    cas_cleanup_orphan_objects(cas, out);
    uint64_t reclaimed_cleanup = out->reclaimed_bytes - reclaimed_before;

    uint64_t total = out->total_archive_bytes + out->total_meta_bytes;
    /* Staging/orphan cleanup already freed space outside the live LRU
     * entries; account for it so we do not evict live entries needlessly. */
    total = (total > reclaimed_cleanup) ? (total - reclaimed_cleanup) : 0U;
    if (total > max_bytes && count > 0) {
        qsort(items, count, sizeof(gc_item_t), cmp_gc_oldest);
        for (size_t i = 0; i < count && total > max_bytes; ++i) {
            uint64_t freed = 0ULL;
            bool     removed_meta = (fci_remove_file(items[i].meta_path) == FCI_OK);
            if (removed_meta) {
                freed += items[i].meta_bytes;
            }
            bool removed_obj = false;
            if (items[i].has_obj && fci_remove_file(items[i].obj_path) == FCI_OK) {
                removed_obj = true;
                freed += items[i].obj_bytes;
            }
            if (freed > 0ULL) {
                total = (total > freed) ? (total - freed) : 0ULL;
                out->reclaimed_bytes += freed;
            }
            if (removed_meta || removed_obj) {
                out->evicted_entries++;
                if (out->entry_count > 0) {
                    out->entry_count--;
                }
            }
        }
    }

    free(items);
    return FCI_OK;
}
