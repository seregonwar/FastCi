/* FastCi - Cross-platform OS PAL (POSIX & Windows): spawn, threads, atomic FS, telemetry.
 * Copyright (c) 2026 Seregon. SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef FCI_OS_H
#define FCI_OS_H

#include "fastci/arena.h"
#include "fastci/err.h"
#include "fastci/types.h"

#include <stdio.h>

/* High-resolution monotonic clock (nanoseconds) and wall clock (milliseconds since epoch) */
uint64_t fci_now_ns(void);
int64_t  fci_wall_time_ms(void);
/* Sleep for at least `ms` milliseconds (interruptible retry on POSIX). */
void     fci_sleep_ms(uint32_t ms);
/* Fill `out[0..len)` with OS CSPRNG bytes (BCryptGenRandom / /dev/urandom). */
void     fci_random_bytes(uint8_t *out, size_t len);

/* System & self resource telemetry */
uint32_t fci_os_cpu_count(void);
uint64_t fci_os_total_ram_mb(void);
uint64_t fci_os_self_peak_rss_kb(void);
const char *fci_os_host_name(void);
const char *fci_os_arch_name(void);

/* Path validation & manipulation */
/* True iff `path` contains an exact ".." path segment separated by '/' or '\\'.
 * Names merely containing ".." as a substring (e.g. "libfoo..a", "....")
 * are not parent references. NULL/empty paths return false. */
bool         fci_path_has_parent_ref(const char *path);
bool         fci_path_is_safe_rel(const char *rel);
bool         fci_glob_match(const char *pattern, const char *path);
fci_status_t fci_path_join(char *out, size_t out_cap, const char *base, const char *rel);
fci_status_t fci_getcwd(char *out, size_t out_cap, fci_err_t *err);
/* Absolute path of the currently running executable (UTF-8), with '/' separators. */
fci_status_t fci_executable_path(char *out, size_t out_cap, fci_err_t *err);
/* Windows: return a \\?\ prefixed absolute path in buf for long-path aware
 * Win32A/CRT calls. Relative paths and non-Windows are returned unchanged. */
const char  *fci_path_long(const char *path, char *buf, size_t cap);
const char  *fci_getenv(const char *name);

/* File & directory metadata */
typedef struct {
    bool     exists;
    bool     is_dir;
    bool     is_symlink;
    bool     identity_exact; /* ctime/inode identify the current file version */
    uint64_t size;
    int64_t  mtime_ns;
    int64_t  ctime_ns;
    uint64_t inode_id;
    uint64_t change_id; /* monotonic per-file change counter (NTFS USN) */
    uint32_t mode;
} fci_stat_t;

fci_status_t fci_stat(const char *path, fci_stat_t *out);
/* Like fci_stat, but guarantees identity_exact when possible: on Windows it
 * reads the NTFS change time and the real file id through a handle, so
 * same-size/same-mtime rewrites are still detected. Use for cache validation. */
fci_status_t fci_stat_exact(const char *path, fci_stat_t *out);
bool         fci_file_exists(const char *path);
bool         fci_is_dir(const char *path);
bool         fci_is_regular_file(const char *path);

/* Hardened filesystem operations */
/* Open a path as UTF-8: Windows converts to UTF-16 before _wfopen/_wsopen_s. */
FILE        *fci_fopen_utf8(const char *path, const char *mode);
/* Create a new file exclusively (O_CREAT|O_EXCL) by UTF-8 path. On POSIX
 * exact_mode forces create_mode with fchmod (ignoring umask); false keeps the
 * normal umask-filtered open() permissions. */
FILE        *fci_fopen_exclusive(const char *path, const char *mode, uint32_t create_mode,
                                 bool exact_mode);
fci_status_t fci_mkdir_p(const char *path, fci_err_t *err);
fci_status_t fci_read_file(const char *path, size_t max_bytes, uint8_t **out_data,
                           size_t *out_len, fci_err_t *err);
/* Same, also returning the exact stat metadata from the same open handle/file
 * (avoiding a second stat/open in dep scanning). */
fci_status_t fci_read_file_meta(const char *path, size_t max_bytes,
                                uint8_t **out_data, size_t *out_len,
                                fci_stat_t *meta_out, fci_err_t *err);
fci_status_t fci_write_file_atomic(const char *path, const void *data, size_t len,
                                   uint32_t mode, fci_err_t *err);
/* Appends `data` with one OS write in append mode, so concurrent processes appending
 * short records (< 4 KiB) never interleave or overwrite each other. Creates the file. */
fci_status_t fci_append_file(const char *path, const void *data, size_t len, fci_err_t *err);
/* Same as fci_append_file, but checks the file size via the already-open handle and
 * resets the file if its current size is >= `max_bytes` (when max_bytes > 0).
 * Eliminates a separate stat() path lookup on every append. */
fci_status_t fci_append_file_bounded(const char *path, const void *data, size_t len,
                                     uint64_t max_bytes, fci_err_t *err);
/* True when this process's stderr is an interactive terminal (console or pty). */
bool fci_stderr_is_tty(void);
fci_status_t fci_copy_file(const char *src, const char *dst, fci_err_t *err);
fci_status_t fci_copy_file_cow(const char *src, const char *dst, fci_err_t *err);
fci_status_t fci_restore_file(const char *src, const char *dst, fci_err_t *err);
fci_status_t fci_restore_file_meta(const char *src, const char *dst,
                                   int64_t *src_mtime_ns_out, fci_err_t *err);
fci_status_t fci_link_or_copy_file(const char *src, const char *dst, fci_err_t *err);
fci_status_t fci_move_file(const char *src, const char *dst, fci_err_t *err);
fci_status_t fci_remove_file(const char *path);
fci_status_t fci_remove_tree(const char *path, fci_err_t *err);

/* Deterministic recursive directory walker (sorted lexicographically by relative path) */
typedef struct {
    char   **paths; /* relative paths using '/' separator */
    size_t   count;
    size_t   cap;
} fci_str_list_t;

void         fci_str_list_free(fci_str_list_t *list);
fci_status_t fci_str_list_push(fci_str_list_t *list, const char *s);
void         fci_str_list_sort(fci_str_list_t *list);

/* Collects regular files under root. With skip_vcs, symlinks and well-known
 * build/cache directories (.git, .fastci, target, node_modules, ...) are skipped;
 * set FASTCI_WALK_CACHE_DIRS=1 to include them again. A non-directory root
 * yields a single empty relative entry; a missing root returns FCI_ERR_NOTFOUND.
 *
 * fci_walk_files() and fci_walk_files_ex() are the legacy tolerant walkers:
 * unreadable/unenumerable child directories and stat/readdir failures are
 * skipped so the caller gets whatever portion of the tree is accessible.
 * Use them only for best-effort cleanup, GC sweeps, reporting or probes where a
 * partial list is acceptable. Correctness-critical callers (dependency
 * discovery, input hashing/cache keys, manifest/archive packing, cache restore)
 * must use fci_walk_files_strict() instead. */
fci_status_t fci_walk_files(const char *root, bool skip_vcs, fci_str_list_t *out, fci_err_t *err);

/* Extended tolerant directory walker. When follow_links is true, follows
 * symlinks and Windows junctions with ancestor cycle detection (returns
 * FCI_ERR_LIMIT on cycles). See fci_walk_files() for the tolerant semantics. */
fci_status_t fci_walk_files_ex(const char *root, bool skip_vcs, bool follow_links,
                               fci_str_list_t *out, fci_err_t *err);

/* Strict error-propagating directory walker with the same sorting, skip and
 * follow_links/cycle-detection semantics as fci_walk_files_ex(), but never
 * returns a silently-truncated list:
 *   - missing root returns FCI_ERR_NOTFOUND (non-directory root still yields
 *     the single empty relative entry);
 *   - POSIX opendir/readdir/stat/lstat failures (EACCES, EMFILE, EIO, ...)
 *     return FCI_ERR_IO;
 *   - Windows UTF-16 path conversion, FindFirstFileW, FindNextFileW (anything
 *     other than ERROR_NO_MORE_FILES) and stat failures return FCI_ERR_IO;
 *   - only raced disappearance of a child entry is skipped (ENOENT/ENOTDIR on
 *     POSIX; ERROR_FILE_NOT_FOUND/ERROR_PATH_NOT_FOUND/ERROR_DIRECTORY on
 *     Windows), and dangling symlinks/junctions retain their skip semantics;
 *   - follow_links cycles, excessive depth and overlong paths return
 *     FCI_ERR_LIMIT. */
fci_status_t fci_walk_files_strict(const char *root, bool skip_vcs, bool follow_links,
                                   fci_str_list_t *out, fci_err_t *err);

/* Reports whether `root` is, or its directory tree contains, a symbolic link
 * or Windows reparse point (symlink/junction). Never follows links; strict
 * traversal errors (unreadable directories, excessive depth) propagate. A
 * missing root returns FCI_ERR_NOTFOUND. */
fci_status_t fci_path_tree_has_link(const char *root, bool *out_has_link, fci_err_t *err);

/* Subprocess execution */
typedef struct {
    const char *key;
    const char *val;
} fci_env_kv_t;

typedef struct {
    fci_env_kv_t *entries;       /* deterministically sorted effective env entries */
    size_t        count;
    char        **storage;       /* owned NUL-terminated strings */
    size_t        storage_count;
} fci_env_snapshot_t;

/* Snapshot the effective child environment (inherited parent env merged with overrides). */
fci_status_t fci_env_snapshot_build(const fci_env_kv_t *overrides, size_t override_count,
                                    fci_env_snapshot_t *out, fci_err_t *err);
void         fci_env_snapshot_free(fci_env_snapshot_t *snap);

typedef struct {
    bool     enable;          /* apply OS process isolation / resource limits */
    bool     no_new_privs;    /* Linux PR_SET_NO_NEW_PRIVS; Windows Job UI restrictions */
    bool     disable_core;    /* POSIX RLIMIT_CORE = 0 */
    uint32_t max_procs;       /* Windows JOB_OBJECT_LIMIT_ACTIVE_PROCESS (0 = unlimited) */
    uint64_t max_mem_bytes;   /* opt-in memory limit (0 = unlimited; skipped under Fil-C/sanitizers) */
    uint64_t max_fsize_bytes; /* POSIX RLIMIT_FSIZE (0 = unlimited) */
    uint32_t max_cpu_sec;     /* POSIX RLIMIT_CPU (0 = unlimited) */
    uint32_t max_open_files;  /* POSIX RLIMIT_NOFILE (0 = unlimited) */
} fci_proc_sandbox_t;

typedef struct {
    const char *const *argv;
    size_t             argc;
    const char        *cwd;
    const fci_env_kv_t *env;
    size_t             env_count;
    bool               clear_env;        /* true = pass ONLY `env`, do not inherit parent env */
    uint64_t           timeout_ms;       /* 0 = no timeout */
    size_t             max_output_bytes; /* 0 = FCI_MAX_LOG_BYTES */
    bool               merge_stderr;
    bool               inherit_stdio;    /* true for transparent wrapper e.g. `fastci cc` */
    fci_proc_sandbox_t sandbox;          /* optional OS sandboxing (zero = disabled) */
} fci_proc_spec_t;

typedef struct {
    int      exit_code;
    int      term_signal;
    bool     timed_out;
    uint64_t duration_ns;
    uint64_t user_us;
    uint64_t sys_us;
    uint64_t peak_rss_kb;
    char    *stdout_buf;
    size_t   stdout_len;
    char    *stderr_buf;
    size_t   stderr_len;
    bool     output_truncated;
} fci_proc_result_t;

fci_status_t fci_proc_run(const fci_proc_spec_t *spec, fci_proc_result_t *res, fci_err_t *err);
void         fci_proc_result_free(fci_proc_result_t *res);

/* Portable threading primitives */
typedef struct fci_thread fci_thread_t;
typedef struct fci_mutex  fci_mutex_t;
typedef struct fci_cond   fci_cond_t;

typedef void (*fci_thread_fn)(void *arg);

fci_mutex_t  *fci_mutex_create(void);
void          fci_mutex_destroy(fci_mutex_t *m);
void          fci_mutex_lock(fci_mutex_t *m);
void          fci_mutex_unlock(fci_mutex_t *m);

fci_cond_t   *fci_cond_create(void);
void          fci_cond_destroy(fci_cond_t *c);
void          fci_cond_wait(fci_cond_t *c, fci_mutex_t *m);
bool          fci_cond_timedwait(fci_cond_t *c, fci_mutex_t *m, uint32_t timeout_ms);
void          fci_cond_signal(fci_cond_t *c);
void          fci_cond_broadcast(fci_cond_t *c);

fci_thread_t *fci_thread_create(fci_thread_fn fn, void *arg);
void          fci_thread_join(fci_thread_t *t);

/* Advisory cross-process exclusive file lock (flock LOCK_EX on POSIX,
 * LockFileEx on Windows). Used for single-flight toolchain/incdir probes so
 * N parallel workers never spawn redundant compiler probes on a cold cache. */
typedef struct {
#if defined(FCI_OS_WINDOWS)
    void *handle;
#else
    int   fd;
#endif
    bool  locked;
} fci_file_lock_t;

bool fci_file_lock_acquire(const char *lock_path, fci_file_lock_t *out);
void fci_file_lock_release(fci_file_lock_t *lock);

#endif /* FCI_OS_H */
