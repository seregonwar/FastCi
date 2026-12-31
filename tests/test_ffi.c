/* FastCi - C ABI shared-library contract tests (validation, JSON ownership,
 * truncation, real compile miss/hit, summary and concurrency). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L
#endif
#include "fastci/err.h"
#include "fastci/ffi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <direct.h>
#  include <process.h>
#  include <windows.h>
#else
#  include <dirent.h>
#  include <pthread.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <unistd.h>
#endif

#ifndef FASTCI_TEST_CC
#  error "FASTCI_TEST_CC must point at the C compiler target"
#endif
#ifndef FASTCI_TEST_VERSION
#  error "FASTCI_TEST_VERSION must be defined"
#endif

/* ABI v1 layout freeze: these structs are consumed directly by ctypes, Rust
 * and other FFI bindings on 64-bit targets; changing them requires an ABI
 * version bump and matching binding updates. */
#if UINTPTR_MAX == UINT64_MAX
_Static_assert(sizeof(fastci_ffi_ccache_opts_t) == 56U, "opts ABI v1 size");
_Static_assert(offsetof(fastci_ffi_ccache_opts_t, struct_size) == 0U, "opts.struct_size");
_Static_assert(offsetof(fastci_ffi_ccache_opts_t, cache_dir) == 8U, "opts.cache_dir");
_Static_assert(offsetof(fastci_ffi_ccache_opts_t, remote_read_only) == 40U, "opts.remote_read_only");
_Static_assert(offsetof(fastci_ffi_ccache_opts_t, verify_mode) == 44U, "opts.verify_mode");
_Static_assert(offsetof(fastci_ffi_ccache_opts_t, verbose) == 48U, "opts.verbose");
_Static_assert(offsetof(fastci_ffi_ccache_opts_t, disabled) == 52U, "opts.disabled");
_Static_assert(sizeof(fastci_ffi_ccache_result_t) == 752U, "exec result ABI v1 size");
_Static_assert(offsetof(fastci_ffi_ccache_result_t, status) == 0U, "result.status");
_Static_assert(offsetof(fastci_ffi_ccache_result_t, exit_code) == 4U, "result.exit_code");
_Static_assert(offsetof(fastci_ffi_ccache_result_t, cache_hit) == 8U, "result.cache_hit");
_Static_assert(offsetof(fastci_ffi_ccache_result_t, headers_hashed) == 16U, "result.headers_hashed");
_Static_assert(offsetof(fastci_ffi_ccache_result_t, total_ns) == 24U, "result.total_ns");
_Static_assert(offsetof(fastci_ffi_ccache_result_t, tool_kind) == 48U, "result.tool_kind");
_Static_assert(offsetof(fastci_ffi_ccache_result_t, key_hex) == 72U, "result.key_hex");
_Static_assert(offsetof(fastci_ffi_ccache_result_t, reason) == 137U, "result.reason");
_Static_assert(offsetof(fastci_ffi_ccache_result_t, error) == 201U, "result.error");
_Static_assert(offsetof(fastci_ffi_ccache_result_t, status_text) == 713U, "result.status_text");
_Static_assert(sizeof(fastci_ffi_reason_count_t) == 72U, "reason count ABI v1 size");
_Static_assert(sizeof(fastci_ffi_ccache_summary_t) == 1200U, "summary ABI v1 size");
_Static_assert(offsetof(fastci_ffi_ccache_summary_t, status) == 0U, "summary.status");
_Static_assert(offsetof(fastci_ffi_ccache_summary_t, reason_count) == 4U, "summary.reason_count");
_Static_assert(offsetof(fastci_ffi_ccache_summary_t, calls) == 8U, "summary.calls");
_Static_assert(offsetof(fastci_ffi_ccache_summary_t, status_text) == 80U, "summary.status_text");
_Static_assert(offsetof(fastci_ffi_ccache_summary_t, error) == 112U, "summary.error");
_Static_assert(offsetof(fastci_ffi_ccache_summary_t, top_reasons) == 624U, "summary.top_reasons");
#endif

static int g_failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            g_failures++;                                                        \
        }                                                                        \
    } while (0)

#ifdef _WIN32
static long ffi_pid(void) { return (long)_getpid(); }
static int ffi_mkdir_one(const char *path) { return _mkdir(path); }
#else
static long ffi_pid(void) { return (long)getpid(); }
static int ffi_mkdir_one(const char *path) { return mkdir(path, 0700); }
#endif

static void ffi_path_join(char *out, size_t cap, const char *dir, const char *name) {
#ifdef _WIN32
    (void)snprintf(out, cap, "%s\\%s", dir, name);
#else
    (void)snprintf(out, cap, "%s/%s", dir, name);
#endif
}

static void ffi_remove_tree(const char *path) {
#ifdef _WIN32
    char pattern[1024];
    int n = snprintf(pattern, sizeof pattern, "%s\\*", path);
    if (n > 0 && (size_t)n < sizeof pattern) {
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA(pattern, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) {
                    continue;
                }
                char child[1024];
                int cn = snprintf(child, sizeof child, "%s\\%s", path, fd.cFileName);
                if (cn <= 0 || (size_t)cn >= sizeof child) {
                    continue;
                }
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0U) {
                    ffi_remove_tree(child);
                } else {
                    (void)DeleteFileA(child);
                }
            } while (FindNextFileA(h, &fd) != 0);
            (void)FindClose(h);
        }
    }
    (void)RemoveDirectoryA(path);
#else
    DIR *d = opendir(path);
    if (d != NULL) {
        struct dirent *ent;
        while ((ent = readdir(d)) != NULL) {
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
                continue;
            }
            char child[1024];
            int cn = snprintf(child, sizeof child, "%s/%s", path, ent->d_name);
            if (cn <= 0 || (size_t)cn >= sizeof child) {
                continue;
            }
            struct stat st;
            if (lstat(child, &st) != 0) {
                continue;
            }
            if (S_ISDIR(st.st_mode)) {
                ffi_remove_tree(child);
            } else {
                (void)unlink(child);
            }
        }
        (void)closedir(d);
    }
    (void)rmdir(path);
#endif
}

static void ffi_make_root(char *root, size_t cap) {
    root[0] = '\0';
    for (int attempt = 0; attempt < 100; ++attempt) {
        int n = snprintf(root, cap, "fastci_ffi_test_%ld_%d", ffi_pid(), attempt);
        if (n <= 0 || (size_t)n >= cap) {
            root[0] = '\0';
            return;
        }
        if (ffi_mkdir_one(root) == 0) {
            return;
        }
        root[0] = '\0';
    }
}

static void ffi_clear_env(const char *name) {
#ifdef _WIN32
    (void)_putenv_s(name, "");
#else
    (void)unsetenv(name);
#endif
}

static void ffi_set_env(const char *name, const char *value) {
#ifdef _WIN32
    (void)_putenv_s(name, value);
#else
    (void)setenv(name, value, 1);
#endif
}

static int ffi_write_file(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        return 0;
    }
    size_t len = strlen(text);
    size_t wrote = fwrite(text, 1U, len, f);
    int closed = fclose(f);
    return wrote == len && closed == 0;
}

static int ffi_file_nonempty(const char *path) {
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return 0;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        (void)fclose(f);
        return 0;
    }
    long size = ftell(f);
    (void)fclose(f);
    return size > 0L;
}

static void test_metadata(void) {
    CHECK(FASTCI_FFI_ABI_VERSION == 1U);
    CHECK(fastci_ffi_abi_version() == FASTCI_FFI_ABI_VERSION);
    const char *version = fastci_ffi_version();
    CHECK(version != NULL);
    if (version != NULL) {
        CHECK(strcmp(version, FASTCI_TEST_VERSION) == 0);
    }
    CHECK(strcmp(fastci_ffi_status_str(0), "ok") == 0);
    CHECK(strcmp(fastci_ffi_status_str((int)FCI_ERR_INVAL), "invalid argument") == 0);
    CHECK(strcmp(fastci_ffi_status_str(4242), "unknown error") == 0);
    CHECK(strcmp(fastci_ffi_status_str(-4242), "unknown error") == 0);
    const char *dir = fastci_ffi_default_cache_dir();
    CHECK(dir != NULL && dir[0] != '\0');
    fastci_ffi_free(NULL);

    fastci_ffi_ccache_opts_t opts;
    memset(&opts, 0xA5, sizeof opts);
    fastci_ffi_ccache_opts_init(&opts);
    CHECK(opts.struct_size == sizeof(opts));
    CHECK(opts.verify_mode == FASTCI_FFI_VERIFY_DEFAULT);
    CHECK(opts.cache_dir == NULL && opts.remote_url == NULL);
    fastci_ffi_ccache_opts_init(NULL);
}

static void test_validation(const char *cache_dir) {
    const char *argv_ok[1] = {"true"};
    const char *argv_null_entry[2] = {"true", NULL};
    fastci_ffi_ccache_result_t result;
    fastci_ffi_ccache_opts_t opts;

    CHECK(fastci_ffi_ccache_exec_ex(NULL, 1, argv_ok, NULL) == (int)FCI_ERR_INVAL);
    CHECK(fastci_ffi_ccache_summary_ex(cache_dir, NULL) == (int)FCI_ERR_INVAL);
    CHECK(fastci_ffi_ccache_summary(cache_dir, NULL, 128U) == (int)FCI_ERR_INVAL);
    CHECK(fastci_ffi_ccache_exec(NULL, NULL, NULL, NULL, 0, -1, 0, 0, 1, argv_ok,
                                 NULL, 128U) == (int)FCI_ERR_INVAL);
    CHECK(fastci_ffi_ccache_summary_json(cache_dir, NULL, NULL) == (int)FCI_ERR_INVAL);
    CHECK(fastci_ffi_ccache_exec_json(NULL, NULL, NULL, NULL, 0, -1, 0, 0, 1,
                                      argv_ok, NULL, NULL) == (int)FCI_ERR_INVAL);
    size_t sentinel_len = 123U;
    CHECK(fastci_ffi_ccache_summary_json(cache_dir, NULL, &sentinel_len) ==
          (int)FCI_ERR_INVAL);
    CHECK(sentinel_len == 0U);
    sentinel_len = 123U;
    CHECK(fastci_ffi_ccache_exec_json(NULL, NULL, NULL, NULL, 0, -1, 0, 0, 1,
                                      argv_ok, NULL, &sentinel_len) == (int)FCI_ERR_INVAL);
    CHECK(sentinel_len == 0U);
    char tiny[4];
    CHECK(fastci_ffi_ccache_summary(cache_dir, tiny, 0U) == (int)FCI_ERR_INVAL);
    CHECK(fastci_ffi_ccache_exec(NULL, NULL, NULL, NULL, 0, -1, 0, 0, 1, argv_ok,
                                 tiny, 0U) == (int)FCI_ERR_INVAL);

    fastci_ffi_ccache_opts_init(&opts);
    opts.struct_size = 0U;
    CHECK(fastci_ffi_ccache_exec_ex(&opts, 1, argv_ok, &result) == (int)FCI_ERR_INVAL);
    CHECK(result.status == (int32_t)FCI_ERR_INVAL);
    CHECK(strcmp(result.status_text, "invalid argument") == 0);
    CHECK(strstr(result.error, "struct_size") != NULL);

    /* Minimum v1 size is enforced for any non-zero value below sizeof. */
    fastci_ffi_ccache_opts_init(&opts);
    opts.struct_size = (uint32_t)(sizeof(opts) - 1U);
    CHECK(fastci_ffi_ccache_exec_ex(&opts, 1, argv_ok, &result) == (int)FCI_ERR_INVAL);
    CHECK(strstr(result.error, "struct_size") != NULL);

    /* Forward compatibility: a caller built against a later ABI may pass a
     * larger struct_size; the v1 prefix is honored and trailing fields ignored. */
    typedef struct {
        fastci_ffi_ccache_opts_t v1;
        uint64_t                 future_field;
    } ffi_opts_future_t;
    ffi_opts_future_t ext;
    memset(&ext, 0, sizeof ext);
    fastci_ffi_ccache_opts_init(&ext.v1);
    ext.v1.struct_size = (uint32_t)sizeof ext;
    ext.future_field   = 0x123456789ABCDEF0ULL;
    CHECK(fastci_ffi_ccache_exec_ex((const fastci_ffi_ccache_opts_t *)&ext, 0,
                                    argv_ok, &result) == (int)FCI_ERR_INVAL);
    CHECK(strstr(result.error, "argv is empty") != NULL);
    ext.v1.verify_mode = 9;
    CHECK(fastci_ffi_ccache_exec_ex((const fastci_ffi_ccache_opts_t *)&ext, 1,
                                    argv_ok, &result) == (int)FCI_ERR_INVAL);
    CHECK(strstr(result.error, "verify_mode") != NULL);

    fastci_ffi_ccache_opts_init(&opts);
    opts.verify_mode = 3;
    CHECK(fastci_ffi_ccache_exec_ex(&opts, 1, argv_ok, &result) == (int)FCI_ERR_INVAL);
    CHECK(strstr(result.error, "verify_mode") != NULL);

    fastci_ffi_ccache_opts_init(&opts);
    opts.verify_mode = -2;
    CHECK(fastci_ffi_ccache_exec_ex(&opts, 1, argv_ok, &result) == (int)FCI_ERR_INVAL);
    CHECK(result.exit_code == 0);

    fastci_ffi_ccache_opts_init(&opts);
    CHECK(fastci_ffi_ccache_exec_ex(&opts, 0, argv_ok, &result) == (int)FCI_ERR_INVAL);
    CHECK(strstr(result.error, "argv is empty") != NULL);
    CHECK(fastci_ffi_ccache_exec_ex(&opts, -1, argv_ok, &result) == (int)FCI_ERR_INVAL);
    CHECK(fastci_ffi_ccache_exec_ex(&opts, 1, NULL, &result) == (int)FCI_ERR_INVAL);
    CHECK(fastci_ffi_ccache_exec_ex(&opts, 2, argv_null_entry, &result) == (int)FCI_ERR_INVAL);
    CHECK(strstr(result.error, "NULL entry") != NULL);
    CHECK(fastci_ffi_ccache_exec_ex(&opts, FASTCI_FFI_MAX_ARGC + 1, argv_ok,
                                    &result) == (int)FCI_ERR_INVAL);
    CHECK(strstr(result.error, "too many") != NULL);

    char errbuf[512];
    memset(errbuf, 0, sizeof errbuf);
    int rc = fastci_ffi_ccache_exec(NULL, NULL, NULL, NULL, 0, -1, 0, 0, 0, NULL,
                                   errbuf, sizeof errbuf);
    CHECK(rc == (int)FCI_ERR_INVAL);
    CHECK(strstr(errbuf, "\"status\":-3") != NULL);
    CHECK(strstr(errbuf, "\"error\":\"command argv is empty\"") != NULL);

    /* Heap JSON must report invalid verify_mode without executing a command. */
    char *json = NULL;
    size_t json_len = 0U;
    rc = fastci_ffi_ccache_exec_json(cache_dir, NULL, NULL, NULL, 0, 9, 0, 0,
                                     1, argv_ok, &json, &json_len);
    CHECK(rc == (int)FCI_ERR_INVAL);
    CHECK(json != NULL);
    if (json != NULL) {
        CHECK(json_len == strlen(json));
        CHECK(strstr(json, "\"status\":-3") != NULL);
        CHECK(strstr(json, "\"error\":\"verify_mode") != NULL);
        fastci_ffi_free(json);
    }
}

static void test_summary_and_truncation(const char *cache_dir) {
    fastci_ffi_ccache_summary_t sum;
    memset(&sum, 0xA5, sizeof sum);
    int rc = fastci_ffi_ccache_summary_ex(cache_dir, &sum);
    CHECK(rc == (int)FCI_OK);
    CHECK(sum.status == (int32_t)FCI_OK);
    CHECK(sum.reason_count == 0U);
    CHECK(strcmp(sum.status_text, "ok") == 0);
    CHECK(sum.error[0] == '\0');
    CHECK(sum.calls == 0U && sum.hits == 0U && sum.misses == 0U);

    char *full = NULL;
    size_t full_len = 0U;
    rc = fastci_ffi_ccache_summary_json(cache_dir, &full, &full_len);
    CHECK(rc == (int)FCI_OK);
    if (full == NULL) {
        return;
    }
    CHECK(full_len == strlen(full));
    CHECK(strstr(full, "\"status\":0") != NULL);
    CHECK(strstr(full, "\"top_reasons\":[]") != NULL);

    char *fixed = (char *)malloc(full_len + 17U);
    CHECK(fixed != NULL);
    if (fixed != NULL) {
        memset(fixed, 0xA5, full_len + 17U);
        rc = fastci_ffi_ccache_summary(cache_dir, fixed, full_len + 1U);
        CHECK(rc == (int)FCI_OK);
        CHECK(strcmp(fixed, full) == 0);
        for (size_t i = full_len + 1U; i < full_len + 17U; ++i) {
            CHECK((unsigned char)fixed[i] == 0xA5U);
        }

        memset(fixed, 0xA5, full_len + 17U);
        rc = fastci_ffi_ccache_summary(cache_dir, fixed, full_len);
        CHECK(rc == (int)FCI_ERR_LIMIT);
        CHECK(strncmp(fixed, "{\"status\":-8", 12U) == 0);
        CHECK(strstr(fixed, "\"truncated\":true") != NULL);
        CHECK(strlen(fixed) < full_len);
        CHECK((unsigned char)fixed[full_len] == 0xA5U);

        memset(fixed, 0xA5, full_len + 17U);
        rc = fastci_ffi_ccache_summary(cache_dir, fixed, 8U);
        CHECK(rc == (int)FCI_ERR_LIMIT);
        CHECK(fixed[0] == '\0');
        CHECK((unsigned char)fixed[8] == 0xA5U);
        free(fixed);
    }
    fastci_ffi_free(full);

    /* result_len is optional for the heap helpers. */
    char *no_len = NULL;
    rc = fastci_ffi_ccache_summary_json(cache_dir, &no_len, NULL);
    CHECK(rc == (int)FCI_OK);
    CHECK(no_len != NULL);
    if (no_len != NULL) {
        CHECK(strstr(no_len, "\"status\":0") != NULL);
    }
    fastci_ffi_free(no_len);
}

static void test_compile(const char *root, const char *cache_dir) {
    char src_path[1024];
    char obj_path[1024];
    ffi_path_join(src_path, sizeof src_path, root, "ffi_unit.c");
    ffi_path_join(obj_path, sizeof obj_path, root,
#ifdef _MSC_VER
                  "ffi_unit.obj"
#else
                  "ffi_unit.o"
#endif
    );
    CHECK(ffi_write_file(src_path, "int fastci_ffi_sample(int x) { return x * 3 + 1; }\n"));

    const char *compile_argv[6];
    int compile_argc = 0;
    char fo_arg[1024];
    compile_argv[compile_argc++] = FASTCI_TEST_CC;
#ifdef _MSC_VER
    compile_argv[compile_argc++] = "/nologo";
    compile_argv[compile_argc++] = "/c";
    compile_argv[compile_argc++] = src_path;
    (void)snprintf(fo_arg, sizeof fo_arg, "/Fo%s", obj_path);
    compile_argv[compile_argc++] = fo_arg;
#else
    compile_argv[compile_argc++] = "-c";
    compile_argv[compile_argc++] = src_path;
    compile_argv[compile_argc++] = "-o";
    compile_argv[compile_argc++] = obj_path;
#endif
    (void)fo_arg;

    fastci_ffi_ccache_opts_t opts;
    fastci_ffi_ccache_opts_init(&opts);
    opts.cache_dir = cache_dir;
    opts.verify_mode = FASTCI_FFI_VERIFY_SAMPLE;

    fastci_ffi_ccache_result_t first;
    int rc = fastci_ffi_ccache_exec_ex(&opts, compile_argc, compile_argv, &first);
    CHECK(rc == (int)FCI_OK);
    CHECK(first.status == (int32_t)FCI_OK);
    if (first.status != (int32_t)FCI_OK) {
        fprintf(stderr, "  compile error: %s\n", first.error);
    }
    CHECK(first.exit_code == 0);
    CHECK(first.cacheable != 0U);
    CHECK(first.cache_hit == 0U);
    CHECK(first.remote_hit == 0U);
    CHECK(first.distributed == 0U);
    CHECK(strcmp(first.status_text, "ok") == 0);
    CHECK(first.error[0] == '\0');
    CHECK(first.tool_kind[0] != '\0');
    CHECK(first.key_hex[0] != '\0');
    CHECK(first.total_ns > 0U);
    CHECK(ffi_file_nonempty(obj_path));

    CHECK(remove(obj_path) == 0);
    fastci_ffi_ccache_result_t second;
    rc = fastci_ffi_ccache_exec_ex(&opts, compile_argc, compile_argv, &second);
    CHECK(rc == (int)FCI_OK);
    CHECK(second.status == (int32_t)FCI_OK);
    CHECK(second.exit_code == 0);
    CHECK(second.cacheable != 0U);
    CHECK(second.cache_hit != 0U);
    CHECK(second.key_hex[0] != '\0');
    CHECK(ffi_file_nonempty(obj_path));

    fastci_ffi_ccache_summary_t sum;
    rc = fastci_ffi_ccache_summary_ex(cache_dir, &sum);
    CHECK(rc == (int)FCI_OK);
    CHECK(sum.calls >= 2U);
    CHECK(sum.hits >= 1U);
    CHECK(sum.misses >= 1U);
    CHECK(sum.failed == 0U);
    CHECK(sum.reason_count <= 8U);

    CHECK(remove(obj_path) == 0);
    char *json = NULL;
    size_t json_len = 0U;
    rc = fastci_ffi_ccache_exec_json(cache_dir, NULL, NULL, NULL, 0,
                                     (int)FASTCI_FFI_VERIFY_SAMPLE, 0, 0,
                                     compile_argc, compile_argv, &json, &json_len);
    CHECK(rc == (int)FCI_OK);
    CHECK(json != NULL);
    if (json != NULL) {
        CHECK(json_len == strlen(json));
        CHECK(strstr(json, "\"status\":0") != NULL);
        CHECK(strstr(json, "\"cache_hit\":true") != NULL);
        CHECK(strstr(json, "\"exit_code\":0") != NULL);
        fastci_ffi_free(json);
    }
    CHECK(ffi_file_nonempty(obj_path));

    char exec_buf[2048];
    memset(exec_buf, 0, sizeof exec_buf);
    rc = fastci_ffi_ccache_exec(cache_dir, NULL, NULL, NULL, 0,
                                (int)FASTCI_FFI_VERIFY_SAMPLE, 0, 0,
                                compile_argc, compile_argv, exec_buf,
                                sizeof exec_buf);
    CHECK(rc == (int)FCI_OK);
    CHECK(strstr(exec_buf, "\"status\":0") != NULL);
    CHECK(strstr(exec_buf, "\"cache_hit\":true") != NULL);
}

typedef struct {
    const char *cache_dir;
    int failures;
} ffi_thread_ctx_t;

static void ffi_thread_run(ffi_thread_ctx_t *ctx) {
    for (int iter = 0; iter < 4; ++iter) {
        fastci_ffi_ccache_summary_t sum;
        if (fastci_ffi_ccache_summary_ex(ctx->cache_dir, &sum) != (int)FCI_OK ||
            sum.status != (int32_t)FCI_OK) {
            ctx->failures++;
        }
        const char *argv[3];
#ifdef _WIN32
        argv[0] = "cmd.exe";
        argv[1] = "/C";
        argv[2] = "exit 0";
#else
        argv[0] = "/bin/sh";
        argv[1] = "-c";
        argv[2] = "exit 0";
#endif
        char *json = NULL;
        size_t len = 0U;
        int rc = fastci_ffi_ccache_exec_json(ctx->cache_dir, NULL, NULL, NULL, 0, -1,
                                             0, 0, 3, argv, &json, &len);
        if (rc != (int)FCI_OK || json == NULL || len == 0U) {
            ctx->failures++;
        }
        fastci_ffi_free(json);
    }
}

#ifdef _WIN32
static DWORD WINAPI ffi_thread_worker(LPVOID arg) {
    ffi_thread_run((ffi_thread_ctx_t *)arg);
    return 0U;
}
#else
static void *ffi_thread_worker(void *arg) {
    ffi_thread_run((ffi_thread_ctx_t *)arg);
    return NULL;
}
#endif

static void test_threads(const char *cache_dir) {
    enum { FFI_THREADS = 4 };
    ffi_thread_ctx_t ctx[FFI_THREADS];
    for (int i = 0; i < FFI_THREADS; ++i) {
        ctx[i].cache_dir = cache_dir;
        ctx[i].failures = 0;
    }
#ifdef _WIN32
    HANDLE handles[FFI_THREADS];
    for (int i = 0; i < FFI_THREADS; ++i) {
        handles[i] = CreateThread(NULL, 0, ffi_thread_worker, &ctx[i], 0, NULL);
        CHECK(handles[i] != NULL);
    }
    for (int i = 0; i < FFI_THREADS; ++i) {
        if (handles[i] != NULL) {
            CHECK(WaitForSingleObject(handles[i], 120000U) == WAIT_OBJECT_0);
            (void)CloseHandle(handles[i]);
        }
    }
#else
    pthread_t threads[FFI_THREADS];
    int created[FFI_THREADS];
    for (int i = 0; i < FFI_THREADS; ++i) {
        created[i] = pthread_create(&threads[i], NULL, ffi_thread_worker, &ctx[i]);
        CHECK(created[i] == 0);
    }
    for (int i = 0; i < FFI_THREADS; ++i) {
        if (created[i] == 0) {
            void *ret = NULL;
            CHECK(pthread_join(threads[i], &ret) == 0);
        }
    }
#endif
    for (int i = 0; i < FFI_THREADS; ++i) {
        CHECK(ctx[i].failures == 0);
    }
}

int main(void) {
    printf("Running FastCi FFI ABI tests\n");
    ffi_clear_env("FASTCI_CC_DISABLE");
    ffi_clear_env("FASTCI_CACHE_DIR");
    ffi_clear_env("FASTCI_REMOTE_CACHE");
    ffi_clear_env("FASTCI_VERIFY_INPUTS");
    ffi_set_env("FASTCI_STATS", "1");

    test_metadata();

    char root[1024];
    ffi_make_root(root, sizeof root);
    CHECK(root[0] != '\0');
    if (root[0] == '\0') {
        fprintf(stderr, "cannot create temporary test directory\n");
        return 1;
    }
    char cache_dir[1024];
    ffi_path_join(cache_dir, sizeof cache_dir, root, "cache");
    CHECK(ffi_mkdir_one(cache_dir) == 0);

    test_validation(cache_dir);
    test_summary_and_truncation(cache_dir);
    test_compile(root, cache_dir);
    test_threads(cache_dir);

    ffi_remove_tree(root);

    if (g_failures != 0) {
        fprintf(stderr, "FastCi FFI ABI tests: %d failure(s)\n", g_failures);
        return 1;
    }
    printf("FastCi FFI ABI tests: all checks passed\n");
    return 0;
}
