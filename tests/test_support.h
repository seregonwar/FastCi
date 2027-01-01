#ifndef FASTCI_TEST_SUPPORT_H
#define FASTCI_TEST_SUPPORT_H
/* FastCi - Comprehensive unit, differential ASM, security, CAS & E2E test suite.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L
#endif

#include "fastci/arena.h"
#include "fastci/asm_kernels.h"
#include "fastci/bench.h"
#include "fastci/cas.h"
#include "fastci/ccache.h"
#include "fastci/cpu.h"
#include "fastci/dep_scan.h"
#include "fastci/dist_archive.h"
#include "fastci/dist_worker.h"
#include "fastci/err.h"
#include "fastci/ffi.h"
#include "fastci/hash.h"
#include "fastci/hooks.h"
#include "fastci/init_scan.h"
#include "fastci/manifest.h"
#include "fastci/net.h"
#include "fastci/os.h"
#include "fastci/remote_backend.h"
#include "fastci/remote_cas.h"
#include "fastci/report.h"
#include "fastci/sched.h"
#include "fastci/statcache.h"
#include "fastci/types.h"

#include "json_pal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(FCI_OS_WINDOWS)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  include <process.h>
#  include <windows.h>
#else
#  include <errno.h>
#  include <fcntl.h>
#  include <netdb.h>
#  include <netinet/in.h>
#  include <arpa/inet.h>
#  include <poll.h>
#  include <pthread.h>
#  include <signal.h>
#  include <sys/socket.h>
#  include <sys/stat.h>
#  include <sys/time.h>
#  include <sys/wait.h>
#  include <time.h>
#  include <unistd.h>
#endif

#ifndef FASTCI_TEST_CC
#  if defined(_MSC_VER)
#    define FASTCI_TEST_CC "cl"
#  else
#    define FASTCI_TEST_CC "cc"
#  endif
#endif

/* FFI ABI v1 freeze (mirrors tests/test_ffi.c): the public structs and ABI
 * version are a compile-time contract even in the core test binary. */
_Static_assert(FASTCI_FFI_ABI_VERSION == 1U, "FFI ABI version must stay 1");
#if UINTPTR_MAX == UINT64_MAX
_Static_assert(sizeof(fastci_ffi_ccache_opts_t) == 56U, "FFI opts ABI v1 size");
_Static_assert(offsetof(fastci_ffi_ccache_opts_t, struct_size) == 0U, "opts.struct_size");
_Static_assert(offsetof(fastci_ffi_ccache_opts_t, verify_mode) == 44U, "opts.verify_mode");
_Static_assert(sizeof(fastci_ffi_ccache_result_t) == 752U, "FFI result ABI v1 size");
_Static_assert(sizeof(fastci_ffi_reason_count_t) == 72U, "FFI reason ABI v1 size");
_Static_assert(sizeof(fastci_ffi_ccache_summary_t) == 1200U, "FFI summary ABI v1 size");
#endif

extern int g_passed;
extern int g_failed;

typedef struct {
    const char *name;
    bool        was_set;
    char       *orig_val;
} test_env_slot_t;


#define EXPECT_TRUE(cond) do {                                                        \
    if (!(cond)) {                                                                    \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond);            \
        g_failed++;                                                                   \
        return;                                                                       \
    }                                                                                 \
} while (0)

#define EXPECT_EQ_U64(a, b) do {                                                      \
    uint64_t _a = (uint64_t)(a);                                                      \
    uint64_t _b = (uint64_t)(b);                                                      \
    if (_a != _b) {                                                                   \
        fprintf(stderr, "FAIL [%s:%d]: %s (%llu) != %s (%llu)\n",                     \
                __FILE__, __LINE__, #a, (unsigned long long)_a,                       \
                #b, (unsigned long long)_b);                                          \
        g_failed++;                                                                   \
        return;                                                                       \
    }                                                                                 \
} while (0)

#define EXPECT_STREQ(a, b) do {                                                       \
    const char *_a = (a);                                                             \
    const char *_b = (b);                                                             \
    if (_a == NULL || _b == NULL || strcmp(_a, _b) != 0) {                            \
        fprintf(stderr, "FAIL [%s:%d]: '%s' != '%s'\n",                               \
                __FILE__, __LINE__, _a ? _a : "(null)", _b ? _b : "(null)");          \
        g_failed++;                                                                   \
        return;                                                                       \
    }                                                                                 \
} while (0)

extern const char *g_test_filter;

#define RUN_TEST(fn) do {                                                             \
    if (g_test_filter != NULL && strstr(#fn, g_test_filter) == NULL) {                \
        break;                                                                        \
    }                                                                                 \
    fprintf(stderr, "[RUN] %s\n", #fn);                                               \
    fflush(stderr);                                                                   \
    int _before = g_failed;                                                           \
    fn();                                                                             \
    if (g_failed == _before) {                                                        \
        g_passed++;                                                                   \
        printf("  [PASS] %s\n", #fn);                                                 \
    } else {                                                                          \
        printf("  [FAIL] %s\n", #fn);                                                 \
    }                                                                                 \
} while (0)

typedef struct {
    fci_cas_t   *cas;
    fci_digest_t *key;
    const char  *ws;
    const char  *out_rel;
    bool         ok;
} cas_same_key_worker_t;
#if (!defined(FCI_OS_WINDOWS) && defined(FASTCI_TEST_BIN))
typedef struct {
    int    exit_code;
    char  *out;
    size_t out_len;
    char  *errb;
    size_t err_len;
} parity_run_t;
#endif

typedef struct {
    const char *self;
    const char *path;
    const char *text;
    bool        ok;
} atomic_writer_arg_t;
typedef struct {
    const char *fastci;
    const char *cache_dir;
    const char *workspace;
    const char *input;
    const char *output;
    unsigned    id;
    bool        ok;
} cache_stress_worker_t;
typedef struct {
    const char *fastci;
    const char *cache_dir;
    const char *max_mb;
    volatile int *stop;
    unsigned     runs;
    bool         ok;
} cache_stress_gc_t;
typedef struct {
    const char *cache_dir;
    const char *src;
    const char *obj;
    const char *exe;
    int         expect;
    bool        ok;
} cc_stress_worker_t;
typedef struct {
    const char *cache_dir;
    const char *obj;
    const char *exe;
    int         expect;
    bool        ok;
} link_stress_worker_t;
typedef struct {
    fci_mutex_t *mu;
    fci_cond_t  *cv;
    int          arrived;
    int          total;
    int          generation;
} statcache_barrier_t;
typedef struct {
    const char             *scpath;
    const char             *file;
    statcache_barrier_t    *barrier;
    bool                    ok;
} statcache_flush_thread_arg_t;
typedef struct {
    const char *scpath;
    const char *file;
    const char *gate;
    const char *ready;
    bool        ok;
} statcache_xproc_arg_t;
typedef struct {
    const char         *url;
    const fci_digest_t *key;
    const char         *data;
    size_t              data_len;
    char                cas_dir[FCI_MAX_PATH];
    bool                push;
    bool                ok;
} mt_blob_arg_t;
typedef struct {
    fci_remote_serve_opts_t opts;
    fci_status_t            status;
} test_srv_arg_t;
typedef struct {
    const char        *url;
    const char        *token;
    const fci_cas_t   *cas_src;
    const fci_cas_t   *cas_dst;
    fci_digest_t       key;
    bool               ok;
} mt_client_arg_t;
typedef struct {
    const char *url;
    unsigned    id;
    unsigned    iterations;
    fci_cas_t  *src;
    fci_cas_t  *dst;
    bool        ok;
} prune_storm_client_t;
typedef struct {
    uint16_t port;
    unsigned id;
    bool     ok;
} framing_storm_arg_t;
typedef struct {
    const char *url;
    const char *root;
    unsigned    id;
    bool        ok;
} action_storm_arg_t;
typedef struct {
    uint16_t     port;
    bool         body_mode;
    volatile int ready;
    bool         closed;
    bool         saw_http;
    uint64_t     elapsed_ms;
} test_slowloris_arg_t;
typedef struct {
    fci_sock_t listen_sock;
    bool       body_mode;
    bool       accepted;
} test_trickle_srv_t;
typedef struct {
    uint16_t port;
    const char *hexkey;
    const char *data;
    size_t      len;
    const char *hash_hex;
    unsigned    iters;
    unsigned    ok;
} http_put_arg_t;
typedef struct {
    uint16_t port;
    const char *hexkey;
    const char *hash_a;
    const char *hash_b;
    unsigned    iters;
    unsigned    ok;
    unsigned    mismatch;
    unsigned    missed;
} http_get_arg_t;
typedef struct {
    const char *rustc;
    const char *cache_dir;
    const char *src;
    const char *exe;
    int         expect;
    bool        ok;
} rust_stress_worker_t;
#if (defined(FCI_OS_WINDOWS))
typedef struct {
    const char  *path;
    fci_status_t status;
    volatile int started;
} remove_tree_locked_arg_t;
#endif

typedef struct {
    fci_statcache_t *sc;
    char           (*paths)[FCI_MAX_PATH];
    uint8_t        (*data)[64];
    size_t           file_count;
    volatile int     errors;
} sc_mt_buf_ctx_t;
typedef struct {
    fci_cas_t          *cas;
    const fci_digest_t *key;
    const char         *reason;
    bool                ok;
} test_cas_q_worker_t;
typedef struct {
#if defined(FCI_OS_WINDOWS)
    SOCKET listen_fd;
#else
    int    listen_fd;
#endif
    volatile int ok;
} frag_ping_srv_t;
typedef struct {
    volatile int bad;
} mt_init_ctx_t;
typedef struct {
    const char *self_exe;
    const char *ready_path;
    const char *stop_path;
    unsigned    delay_ms;
    bool        ok;
} proc_leak_slow_t;
typedef struct {
    const char *self_exe;
    unsigned    tid;
    unsigned    iters;
    unsigned    ok_count;
    int         last_status;
    int         last_exit;
    bool        last_timeout;
    bool        last_stdout_match;
} proc_leak_fast_t;
typedef struct {
#if defined(FCI_OS_WINDOWS)
    SOCKET      listen_fd;
#else
    int         listen_fd;
#endif
    const char *body1;
    const char *body2;
    unsigned    accepted_count;
} ka_trailing_srv_t;
typedef struct {
    fci_mutex_t *mu;
    fci_cond_t  *cv;
    bool         ready;
} cond_wake_arg_t;
#if (!defined(FCI_OS_WINDOWS))
typedef struct {
    const char   *path;
    fci_mutex_t  *mu;
    int           acquired;
} test_file_lock_arg_t;
#endif

typedef struct {
    size_t count;
    size_t bytes;
    bool   saw_a;
} fcia_visit_ctx_t;
enum {
    TEST_RB_READER_BUF = 16384,
    TEST_RB_MAX_KV     = 32,
    TEST_RB_MAX_OBJ    = 32,
    TEST_RB_MAX_LOG    = 256
};
typedef struct {
    fci_sock_t s;
    uint8_t    buf[TEST_RB_READER_BUF];
    size_t     pos;
    size_t     len;
    uint64_t   deadline_ns;
} test_rb_reader_t;
typedef struct {
    char     key[512];
    uint8_t *data;
    size_t   len;
    bool     used;
} test_rb_kv_t;
typedef struct {
    fci_sock_t   listen_sock;
    volatile int stop;
    volatile int ready;
    char         require_user[64];
    char         require_pass[64];
    bool         require_auth;
    char         expected_prefix[128];
    volatile int error_mode;
    volatile int hang_once;
    volatile int oversize_once;
    uint64_t     oversize_len;
    volatile int connections;
    volatile int auths;
    volatile int auth_failures;
    volatile int pings;
    volatile int gets;
    volatile int sets;
    volatile int exists_cmds;
    volatile int del_cmds;
    volatile int bad_prefix;
    volatile int server_errors;
    volatile int key_count;
    char         keys[64][512];
    test_rb_kv_t kv[TEST_RB_MAX_KV];
} test_rb_redis_t;
typedef struct {
    bool     used;
    char     path[512];
    uint8_t *data;
    size_t   len;
    char     blake3[65];
    char     mac[65];
} test_rb_s3_obj_t;
typedef struct {
    char method[16];
    char path[512];
    char auth[256];
    char blake3[65];
    char mac[65];
    int  status;
} test_rb_s3_req_t;
typedef struct {
    fci_sock_t   listen_sock;
    volatile int stop;
    volatile int ready;
    char         require_token[128];
    volatile int error_status;
    volatile int hang_once;
    volatile int oversize_header_once;
    volatile int oversize_stream_once;
    uint64_t     oversize_len;
    volatile int requests;
    volatile int gets;
    volatile int puts;
    volatile int heads;
    volatile int deletes;
    volatile int auth_failures;
    volatile int missing;
    volatile int log_count;
    test_rb_s3_req_t log[64];
    test_rb_s3_obj_t objs[TEST_RB_MAX_OBJ];
} test_rb_s3_t;
typedef struct {
    const fci_hook_def_t *hook;
    const fci_hook_request_t *req;
    bool ok;
} hook_test_thread_arg_t;
extern char g_test_self[FCI_MAX_PATH];
bool test_buf_append(char *buf, size_t cap, size_t *pos, const char *s);
char *build_expansion_manifest(size_t big_len, size_t tag_count,
                                      size_t ref_count, bool same_arg,
                                      size_t *out_len);
char *test_dup_text(const char *data, size_t len);
char *test_replace_text(const char *src, const char *needle, const char *repl,
                               size_t *out_len);
bool test_cas_meta_rejected(const fci_cas_t *cas, const fci_digest_t *key,
                                   const char *meta_path, const char *ws,
                                   const char *out_path,
                                   const char *json, size_t json_len);
void cas_same_key_worker(void *arg);
#if (!defined(FCI_OS_WINDOWS) && defined(FASTCI_TEST_BIN))
bool parity_exec(const char *cache_dir, const char *const *argv, size_t argc, parity_run_t *r);
#endif

#if (!defined(FCI_OS_WINDOWS) && defined(FASTCI_TEST_BIN))
void parity_free(parity_run_t *r);
#endif

#if (!defined(FCI_OS_WINDOWS) && defined(FASTCI_TEST_BIN))
bool same_bytes(const char *a, size_t al, const char *b, size_t bl);
#endif

#if (!defined(FCI_OS_WINDOWS) && defined(FASTCI_TEST_BIN))
bool same_file(const char *a, const char *b);
#endif

bool link_test_run(const char *const *argv, size_t argc);
#if (!defined(FCI_OS_WINDOWS))
bool link_test_exit(const char *const *argv, size_t argc, int *code);
#endif

#if (defined(FCI_OS_WINDOWS))
bool test_win_proc_at(const char *cwd, const char *const *argv, size_t argc,
                             int *exit_code);
#endif

#if (defined(FCI_OS_WINDOWS))
bool test_win_proc(const char *const *argv, size_t argc, int *exit_code);
#endif

void atomic_writer_worker(void *arg);
bool cache_stress_run(const char *fastci, const char *cache_dir,
                             const char *cwd, const char *const *extra, size_t extra_n,
                             unsigned id, unsigned phase, fci_err_t *err);
bool cache_stress_verify(const char *path, const uint8_t *expect, size_t expect_len,
                                fci_err_t *err);
void cache_stress_worker(void *arg);
void cache_stress_gc(void *arg);
bool cc_stress_spawn(const char *const *argv, size_t argc, const char *cache_dir,
                            fci_proc_result_t *res, fci_err_t *err);
void cc_stress_dump_failure(const char *what, const fci_proc_result_t *res);
void cc_stress_worker(void *arg);
bool cc_stress_batch(const char *cache_dir, cc_stress_worker_t *args, unsigned count,
                            const char *max_mb, unsigned rounds);
bool link_stress_compile(const char *src, const char *obj, fci_err_t *err);
void link_stress_worker(void *arg);
bool link_stress_batch(const char *cache_dir, link_stress_worker_t *args,
                              unsigned count, const char *max_mb, unsigned rounds);
#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_run(const char *const *argv, size_t argc, int *code);
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_tool_available(const char *tool);
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_compile(const char *src, const char *obj);
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_compile_bigobj(const char *src, const char *obj);
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_lib(const char *lib_path, const char *obj);
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_exit(const char *exe, int expect);
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_copy(const char *src, const char *dst);
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_same_file(const char *a, const char *b);
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FASTCI_TEST_BIN))
bool msvc_link_test_filename(char *out, size_t cap, const char *spec,
                                    const char *path);
#endif

#endif

int statcache_test_report_field(const char *path, const char *field);
bool statcache_test_run(const char *ws, const char *cache, const char *report,
                               fci_err_t *err);
bool statcache_test_out_is(const char *path, const char *expect, size_t expect_len);
void test_statcache_crc_seal(uint8_t *buf, size_t len);
bool test_statcache_buffer_rejected(const char *sc_path,
                                           const uint8_t *buf, size_t len,
                                           const char *file_path);
void statcache_barrier_wait(statcache_barrier_t *b);
void statcache_flush_thread(void *arg);
void statcache_xproc_thread(void *arg);
void test_sleep_ms(uint32_t ms);
bool test_overwrite_preserve_mtime(const char *path, size_t offset, uint8_t new_byte,
                                          int64_t orig_mtime_ns);
void mt_blob_worker(void *arg);
#if (defined(FCI_OS_WINDOWS))
unsigned __stdcall test_http_srv_thread(void *arg);
#endif

#if !(defined(FCI_OS_WINDOWS))
void *test_http_srv_thread(void *arg);
#endif

void mt_remote_client_fn(void *arg);
void prune_storm_client_fn(void *arg);
void framing_storm_thread(void *arg);
void action_storm_thread(void *arg);
bool test_raw_http_exchange(uint16_t port, const char *req, size_t req_len,
                                   char *resp_out, size_t resp_cap, size_t *resp_len_out);
bool test_rc_make_parent_dirs(const char *file_path);
void test_slowloris_thread(void *arg);
bool test_trickle_listener_open(test_trickle_srv_t *s, uint16_t *port_out);
void test_trickle_srv_thread(void *arg);
bool test_http_ieq_n(const char *a, const char *b, size_t n);
int test_http_status(const char *resp, size_t len);
bool test_http_header(const char *hdr, size_t len, const char *name,
                             char *out, size_t cap);
bool test_http_raw_put(uint16_t port, const char *hexkey,
                              const char *data, size_t len, const char *hash_hex,
                              int *status_out);
bool test_http_raw_get(uint16_t port, const char *hexkey,
                              char *resp, size_t cap, size_t *rlen);
void http_put_worker(void *arg);
void http_get_worker(void *arg);
void test_env_set_var(const char *name, const char *val);
void test_env_save_all(test_env_slot_t *slots, size_t n);
void test_env_restore_all(test_env_slot_t *slots, size_t n);
void rust_stress_worker(void *arg);
bool rust_stress_batch(const char *cache_dir, rust_stress_worker_t *args,
                              unsigned count, const char *max_mb, unsigned rounds);
const char *rust_test_toolchain(void);
const char *cargo_test_toolchain(void);
bool cargo_build(const char *cargo, const char *crate_dir, const char *manifest,
                        const fci_env_kv_t *env, size_t env_n, fci_err_t *err);
bool cargo_run_exe(const char *exe, int expect);
bool test_res_has_suffix(const fci_dep_scan_result_t *r, const char *suffix);
void test_write_rel(const char *root, const char *rel, const char *body);
void test_dep_scan_one(const char *root, const char *entry,
                              fci_dep_scan_result_t *r);
#if (!defined(FCI_OS_WINDOWS))
bool posix_read_pid_pgrp(const char *path, long *pid_out, long *pgrp_out);
#endif

#if (defined(FCI_OS_WINDOWS))
void remove_tree_locked_thread(void *arg);
#endif

#if (defined(FCI_OS_WINDOWS))
bool test_walk_make_junction(const char *link, const char *target);
#endif

#if (defined(FCI_OS_WINDOWS))
bool test_walk_run_icacls(const char *dir, const char *mode, const char *spec);
#endif

#if (defined(FCI_OS_WINDOWS))
bool test_walk_win_dir_unreadable(const char *dir);
#endif

bool test_walk_lock_dir(const char *dir);
void test_walk_restore_dir(const char *dir, bool locked);
bool test_walk_make_deep_tree(const char *dir);
bool test_walk_make_unwalkable(const char *dir, bool *locked_out);
void sc_mt_buf_worker(void *arg);
void test_cas_active_paths(const char *cdir, const fci_digest_t *key,
                                  char *obj_path, size_t obj_cap,
                                  char *meta_path, size_t meta_cap);
size_t test_quarantine_file_count(const char *cdir);
bool test_quarantine_file_contains(const char *cdir, const char *suffix,
                                          const char *needle);
size_t test_cas_make_meta_json(char *buf, size_t cap, int schema,
                                      bool has_archive, const char *blake_hex);
void test_cas_q_worker(void *arg);
void frag_ping_srv_worker(void *arg);
void mt_init_once_worker(void *arg);
void test_dep_write_rel(const char *root, const char *rel, const char *body,
                               fci_err_t *err);
void proc_leak_slow_worker(void *arg);
void proc_leak_fast_worker(void *arg);
void ka_read_req_hdrs(
#if defined(FCI_OS_WINDOWS)
    SOCKET c
#else
    int c
#endif
);
void ka_trailing_srv_worker(void *arg);
bool test_fcdm_buffer_valid(const uint8_t *data, size_t len);
void test_fcdm_fix_crc(uint8_t *data, size_t len);
bool test_fcdm_reject_case(const fci_ccache_opts_t *copts,
                                  const char *mpath, const char *obj,
                                  const char *const *argv, size_t argc,
                                  const uint8_t *mut, size_t mut_len);
bool test_direct_manifest_crc_roundtrip(const fci_ccache_opts_t *copts,
                                               const char *cdir, const char *obj,
                                               const char *const *argv, size_t argc);
void cond_wake_thread(void *arg);
#if (!defined(FCI_OS_WINDOWS))
void test_file_lock_worker(void *arg);
#endif

JsonValue *metrics_test_obj(JsonValue *obj, const char *key);
bool metrics_test_json_string_eq(JsonValue *v, const char *expect);
JsonValue *metrics_test_find_metric(JsonValue *metrics, const char *name);
bool metrics_test_otel_as_int(JsonValue *metric, bool gauge, const char *expect);
bool metrics_test_otel_unit(JsonValue *metric, const char *expect);
bool metrics_test_otel_attr(JsonValue *attrs, const char *key, const char *expect);
#if (defined(FASTCI_TEST_BIN))
void metrics_test_prom_escape(const char *s, char *out, size_t cap);
#endif

#if (defined(FASTCI_TEST_BIN))
bool metrics_test_prom_line(const char *text, const char *name,
                                   const char *esc_label, const char *esc_reason,
                                   const char *value);
#endif

#if (defined(FASTCI_TEST_BIN))
bool metrics_test_run_cli(const char *const *argv, size_t argc,
                                 fci_proc_result_t *res, fci_err_t *err);
#endif

bool test_fcia_visit_cb(const char *rel_path, const uint8_t *data,
                               size_t len, void *ctx);
bool test_fcia_visit_rejects(const uint8_t *buf, size_t len);
void init_test_root(char *root, size_t cap, const char *tag);
void init_test_write(const char *root, const char *rel, const char *body);
char *init_test_read(const char *path, size_t *len_out);
JsonValue *init_test_find_step(JsonValue *root, const char *id);
int init_test_find_step_index(const fci_init_report_t *r, const char *id);
bool init_test_job_has_item(const char *const *items, size_t count,
                                   const char *needle);
bool init_test_job_matches_path(const fci_job_t *j, const char *rel_path);
bool init_test_json_bool(JsonValue *obj, const char *key, bool *out);
int init_test_cli(const char *const *argv, size_t argc,
                         char **out_buf, size_t *out_len,
                         char **err_buf, size_t *err_len);
bool init_test_job_env_equals(const fci_job_t *j, const char *key,
                                     const char *expected);
bool test_rb_reader_fill(test_rb_reader_t *r);
bool test_rb_reader_line(test_rb_reader_t *r, char *line, size_t cap, size_t *len_out);
bool test_rb_reader_exact(test_rb_reader_t *r, uint8_t *out, size_t n);
bool test_rb_send(fci_sock_t s, const void *data, size_t len);
fci_sock_t test_rb_accept(fci_sock_t listen_fd, volatile int *stop_flag);
bool test_rb_listener_open(fci_sock_t *fd_out, uint16_t *port_out);
size_t test_rb_fill_payload(uint8_t *buf, size_t len, uint32_t seed);
void test_rb_redis_log_key(test_rb_redis_t *srv, const char *key, size_t klen);
bool test_rb_redis_prefix_ok(test_rb_redis_t *srv, const char *key, size_t klen);
int test_rb_redis_find(test_rb_redis_t *srv, const char *key, size_t klen);
bool test_rb_redis_store(test_rb_redis_t *srv, const char *key, size_t klen,
                                const uint8_t *val, size_t vlen);
bool test_rb_redis_del(test_rb_redis_t *srv, const char *key, size_t klen);
void test_rb_redis_reply_bulk(fci_sock_t s, const uint8_t *data, size_t len);
bool test_rb_redis_read_cmd(test_rb_reader_t *r, char **args, size_t *lens,
                                   int *argc_out);
void test_rb_redis_thread(void *arg);
void test_rb_copy_str(char *dst, size_t cap, const char *src);
int test_rb_s3_log(test_rb_s3_t *srv, const char *method, const char *path,
                          const char *auth, const char *b3, const char *mac);
void test_rb_s3_set_status(test_rb_s3_t *srv, int idx, int status);
int test_rb_s3_find(test_rb_s3_t *srv, const char *path);
bool test_rb_s3_store(test_rb_s3_t *srv, const char *path, const uint8_t *data,
                             size_t len, const char *b3, const char *mac);
bool test_rb_s3_del(test_rb_s3_t *srv, const char *path);
bool test_rb_s3_is_bucket_path(const char *path);
void test_rb_s3_respond(fci_sock_t c, int status, const char *reason,
                               const uint8_t *body, size_t len, bool send_body,
                               const char *b3, const char *mac);
void test_rb_s3_handle(test_rb_s3_t *srv, fci_sock_t c);
void test_rb_s3_thread(void *arg);
bool test_rb_cas_open_fails(const char *url, const char *needle);
bool test_json_escape(const char *s, char *out, size_t cap);
int test_hook_manifest_build_ex(char *buf, size_t cap, const char *hook_exe,
                                       const char *hook_cmd_extra, const char *hook_fields,
                                       bool with_dep_hook, const char *job_fields);
int test_hook_manifest_build(char *buf, size_t cap, const char *hook_cmd_extra,
                                    const char *hook_fields, bool with_dep_hook,
                                    const char *job_fields);
int test_hook_config_build(char *buf, size_t cap, const char *extra_args,
                                  const char *hook_fields);
void hook_test_thread_fn(void *arg);
void report_test_root(char *out, size_t cap, const char *tag);
void report_test_norm(char *s);
bool report_test_write_bytes(const char *path, size_t n, uint8_t fill);
bool report_test_cache_file(const char *cache, const char *rel,
                                   size_t sz, uint8_t fill);
bool report_test_manifest_path(const char *cache, const char *key,
                                      char *out, size_t cap);
bool report_test_write_manifest(const char *cache, const char *key_hex,
                                       const char *const *paths,
                                       const fci_digest_t *digests, size_t n);
void report_test_key(char out[65], char c);
bool report_test_json_u64(JsonValue *v, uint64_t expect);
bool report_test_json_num(JsonValue *v, double expect, double eps);
bool report_test_json_bool(JsonValue *v, bool expect);
bool report_test_parse_json(JsonArena *ja, const char *text, size_t len,
                                   JsonValue **root_out);
#if (defined(FASTCI_TEST_BIN))
void report_test_cli_error(const char *const *argv, size_t argc,
                                  const char *needle);
#endif

#endif /* FASTCI_TEST_SUPPORT_H */
