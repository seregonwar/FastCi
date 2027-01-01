/* FastCi - Cross-platform OS PAL (POSIX & Windows).
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#if !defined(_WIN32) && !defined(_WIN64)
#  ifndef _GNU_SOURCE
#    define _GNU_SOURCE
#  endif
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif
#  if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#    define _DARWIN_C_SOURCE
#  endif
#else
#  if !defined(_WIN32_WINNT)
#    define _WIN32_WINNT 0x0601
#  elif _WIN32_WINNT < 0x0601
#    undef _WIN32_WINNT
#    define _WIN32_WINNT 0x0601
#  endif
#endif

#include "fastci/os.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(FCI_OS_WINDOWS)
#  include <ctype.h>
#endif

#if defined(FCI_OS_WINDOWS)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <bcrypt.h>
#  include <winioctl.h>
#  include <direct.h>
#  include <fcntl.h>
#  include <io.h>
#  include <psapi.h>
#  include <share.h>
#  include <sys/stat.h>
#  include <wchar.h>
#  include "win_wide.h"
#else
#  include <dirent.h>
#  include <fcntl.h>
#  include <poll.h>
#  include <pthread.h>
#  include <signal.h>
#  include <sys/file.h>
#  include <sys/resource.h>
#  include <sys/stat.h>
#  include <sys/time.h>
#  include <sys/types.h>
#  include <sys/utsname.h>
#  include <sys/wait.h>
#  include <time.h>
#  include <unistd.h>
#  if defined(FCI_OS_MACOS)
#    include <sys/clonefile.h>
#    include <sys/sysctl.h>
#    include <mach-o/dyld.h>
#  endif
#  if defined(__linux__)
#    include <sys/prctl.h>
#    if !FCI_IS_FILC
#      include <linux/fs.h>
#      include <sys/ioctl.h>
#    endif
#  endif
extern char **environ;
#endif

#if defined(__FILC__) || defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#  define FCI_HAS_SANITIZER_OR_FILC 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
#    define FCI_HAS_SANITIZER_OR_FILC 1
#  else
#    define FCI_HAS_SANITIZER_OR_FILC 0
#  endif
#else
#  define FCI_HAS_SANITIZER_OR_FILC 0
#endif

/* ============================================================================
 * Clocks & System Telemetry
 * ============================================================================ */

#if defined(FCI_OS_WINDOWS)
/* Internal strings are UTF-8 on every platform. Convert at the Windows API
 * boundary to UTF-16 so hosts whose active code page is not UTF-8 (FFI
 * consumers such as Python/Rust) still preserve non-ASCII executables, args,
 * cwd and environment values. Invalid UTF-8 falls back to the process ACP to
 * keep legacy ANSI byte strings working. */
static bool win_utf8_to_wide_buf(const char *s, wchar_t *out, size_t out_cap) {
    if (s == NULL || out == NULL || out_cap == 0U || out_cap > (size_t)INT_MAX) {
        return false;
    }
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, out, (int)out_cap);
    if (n > 0) return true;
    n = MultiByteToWideChar(CP_ACP, 0, s, -1, out, (int)out_cap);
    return n > 0;
}

static wchar_t *win_utf8_to_wide_alloc(const char *s) {
    if (s == NULL) return NULL;
    size_t slen = strlen(s);
    if (slen > (SIZE_MAX / sizeof(wchar_t)) - 2U) return NULL;
    size_t cap = slen + 2U;
    wchar_t *out = (wchar_t *)malloc(cap * sizeof(wchar_t));
    if (out == NULL) return NULL;
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, out, (int)cap);
    if (n <= 0) {
        n = MultiByteToWideChar(CP_ACP, 0, s, -1, out, (int)cap);
    }
    if (n <= 0) {
        free(out);
        return NULL;
    }
    return out;
}

char *fci_win_wide_to_utf8(const wchar_t *w) {
    if (w == NULL) return NULL;
    int need = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (need <= 0) return NULL;
    char *out = (char *)malloc((size_t)need);
    if (out == NULL) return NULL;
    if (WideCharToMultiByte(CP_UTF8, 0, w, -1, out, need, NULL, NULL) <= 0) {
        free(out);
        return NULL;
    }
    return out;
}

static INIT_ONCE g_qpc_once = INIT_ONCE_STATIC_INIT;
static uint64_t  g_qpc_freq = 0U;

static BOOL CALLBACK init_qpc_freq_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    LARGE_INTEGER freq;
    if (QueryPerformanceFrequency(&freq) && freq.QuadPart > 0) {
        g_qpc_freq = (uint64_t)freq.QuadPart;
    }
    return TRUE;
}
#endif

uint64_t fci_now_ns(void) {
#if defined(FCI_OS_WINDOWS)
    InitOnceExecuteOnce(&g_qpc_once, init_qpc_freq_cb, NULL, NULL);
    uint64_t f = g_qpc_freq;
    if (f == 0U) {
        return 0U;
    }
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    /* Avoid overflow: split seconds and remainder */
    uint64_t q = (uint64_t)now.QuadPart;
    return (q / f) * 1000000000ULL + ((q % f) * 1000000000ULL) / f;
#else
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
#endif
}

int64_t fci_wall_time_ms(void) {
#if defined(FCI_OS_WINDOWS)
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER uli;
    uli.LowPart  = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    /* 100ns ticks since 1601-01-01 -> Unix epoch 1970-01-01 */
    const uint64_t epoch_diff = 116444736000000000ULL;
    if (uli.QuadPart < epoch_diff) {
        return 0;
    }
    return (int64_t)((uli.QuadPart - epoch_diff) / 10000ULL);
#else
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        return 0;
    }
    return (int64_t)ts.tv_sec * 1000LL + (int64_t)(ts.tv_nsec / 1000000L);
#endif
}

void fci_sleep_ms(uint32_t ms) {
    if (ms == 0U) return;
#if defined(FCI_OS_WINDOWS)
    Sleep(ms);
#else
    struct timespec req;
    req.tv_sec  = (time_t)(ms / 1000U);
    req.tv_nsec = (long)((ms % 1000U) * 1000000U);
    struct timespec rem;
    while (nanosleep(&req, &rem) != 0 && errno == EINTR) {
        req = rem;
    }
#endif
}

static uint64_t fci_splitmix64(uint64_t *state) {
    uint64_t z = (*state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

void fci_random_bytes(uint8_t *out, size_t len) {
    if (out == NULL || len == 0U) {
        return;
    }
    size_t got = 0U;
#if defined(FCI_OS_WINDOWS)
    while (got < len) {
        size_t rem  = len - got;
        ULONG  want = (rem > (size_t)0x7FFFFFFFU) ? (ULONG)0x7FFFFFFFU : (ULONG)rem;
        if (BCryptGenRandom(NULL, out + got, want, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) {
            break;
        }
        got += (size_t)want;
    }
#else
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        while (got < len) {
            ssize_t r = read(fd, out + got, len - got);
            if (r < 0) {
                if (errno == EINTR) {
                    continue;
                }
                break;
            }
            if (r == 0) {
                break;
            }
            got += (size_t)r;
        }
        (void)close(fd);
    }
#endif
    if (got < len) {
        /* Fallback entropy mix only if OS CSPRNG was unavailable */
        uint64_t st = fci_now_ns() ^ ((uint64_t)fci_wall_time_ms() << 17) ^
                      (uint64_t)(uintptr_t)out ^ (uint64_t)(uintptr_t)&st;
#if defined(FCI_OS_WINDOWS)
        st ^= ((uint64_t)GetCurrentProcessId() << 32) ^ (uint64_t)GetCurrentThreadId();
#else
        st ^= ((uint64_t)getpid() << 32);
#endif
        while (got < len) {
            uint64_t w = fci_splitmix64(&st);
            for (size_t b = 0U; b < 8U && got < len; ++b) {
                out[got++] = (uint8_t)((w >> (b * 8U)) & 0xFFU);
            }
        }
    }
}

uint32_t fci_os_cpu_count(void) {
#if defined(FCI_OS_WINDOWS)
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return (si.dwNumberOfProcessors > 0) ? (uint32_t)si.dwNumberOfProcessors : 1U;
#else
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return (n > 0) ? (uint32_t)n : 1U;
#endif
}

uint64_t fci_os_total_ram_mb(void) {
#if defined(FCI_OS_WINDOWS)
    MEMORYSTATUSEX ms;
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        return (uint64_t)(ms.ullTotalPhys / (1024ULL * 1024ULL));
    }
    return 1024ULL;
#elif defined(FCI_OS_MACOS)
    uint64_t mem = 0;
    size_t   len = sizeof(mem);
    if (sysctlbyname("hw.memsize", &mem, &len, NULL, 0) == 0 && mem > 0) {
        return mem / (1024ULL * 1024ULL);
    }
    return 1024ULL;
#else
    long pages = sysconf(_SC_PHYS_PAGES);
    long psize = sysconf(_SC_PAGE_SIZE);
    if (pages > 0 && psize > 0) {
        return ((uint64_t)pages * (uint64_t)psize) / (1024ULL * 1024ULL);
    }
    return 1024ULL;
#endif
}

uint64_t fci_os_self_peak_rss_kb(void) {
#if defined(FCI_OS_WINDOWS)
    PROCESS_MEMORY_COUNTERS pmc;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return (uint64_t)(pmc.PeakWorkingSetSize / 1024ULL);
    }
    return 0;
#else
    struct rusage ru;
    if (getrusage(RUSAGE_SELF, &ru) != 0) {
        return 0;
    }
#  if defined(FCI_OS_MACOS)
    return (uint64_t)ru.ru_maxrss / 1024ULL;
#  else
    return (uint64_t)ru.ru_maxrss;
#  endif
#endif
}

const char *fci_os_host_name(void) {
#if defined(FCI_OS_WINDOWS)
    return "windows";
#elif defined(FCI_OS_MACOS)
    return "macos";
#elif defined(FCI_OS_LINUX)
    return "linux";
#else
    return "posix";
#endif
}

const char *fci_os_arch_name(void) {
#if defined(FCI_OS_WINDOWS)
    SYSTEM_INFO si;
    memset(&si, 0, sizeof(si));
    GetNativeSystemInfo(&si);
    switch (si.wProcessorArchitecture) {
        case PROCESSOR_ARCHITECTURE_AMD64: return "x86_64";
#  ifdef PROCESSOR_ARCHITECTURE_ARM64
        case PROCESSOR_ARCHITECTURE_ARM64: return "aarch64";
#  endif
        case PROCESSOR_ARCHITECTURE_INTEL: return "x86";
        default:                           return FCI_ARCH_NAME;
    }
#else
    struct utsname u;
    if (uname(&u) == 0 && u.machine[0] != '\0') {
        if (strcmp(u.machine, "x86_64") == 0 || strcmp(u.machine, "amd64") == 0) {
            return "x86_64";
        }
        if (strcmp(u.machine, "aarch64") == 0 || strcmp(u.machine, "arm64") == 0) {
            return "aarch64";
        }
        if (strcmp(u.machine, "riscv64") == 0) {
            return "riscv64";
        }
        if (strcmp(u.machine, "ppc64le") == 0) {
            return "ppc64le";
        }
        if (strcmp(u.machine, "s390x") == 0) {
            return "s390x";
        }
        if (strcmp(u.machine, "i686") == 0 || strcmp(u.machine, "i386") == 0) {
            return "x86";
        }
    }
    return FCI_ARCH_NAME;
#endif
}

/* ============================================================================
 * Path Validation & Manipulation
 * ============================================================================ */

bool fci_path_has_parent_ref(const char *path) {
    if (path == NULL || path[0] == '\0') {
        return false;
    }
    const char *p = path;
    while (*p != '\0') {
        const char *seg = p;
        size_t      len = 0U;
        while (p[len] != '\0' && p[len] != '/' && p[len] != '\\') {
            len++;
        }
        if (len == 2U && seg[0] == '.' && seg[1] == '.') {
            return true;
        }
        p += len;
        if (*p == '/' || *p == '\\') {
            p++;
        }
    }
    return false;
}

bool fci_path_is_safe_rel(const char *rel) {
    if (rel == NULL || rel[0] == '\0') {
        return false;
    }
    if (rel[0] == '/' || rel[0] == '\\') {
        return false;
    }
    /* Reject Windows drive prefixes like C:... */
    if (((rel[0] >= 'A' && rel[0] <= 'Z') || (rel[0] >= 'a' && rel[0] <= 'z')) && rel[1] == ':') {
        return false;
    }
    return !fci_path_has_parent_ref(rel);
}

static bool glob_is_sep(char c) {
    return c == '/' || c == '\\';
}

bool fci_glob_match(const char *pattern, const char *path) {
    if (pattern == NULL || path == NULL) return false;
    /* Reject parent-directory traversal segments ("..") rather than lexically
     * folding them (which could mask symlink escapes or cross root prefixes). */
    if (fci_path_has_parent_ref(pattern) || fci_path_has_parent_ref(path)) {
        return false;
    }

    /* Fast path: match literal/'?' prefix up to the first '*' in O(1) space. */
    size_t pi = 0U;
    size_t si = 0U;
    while (pattern[pi] != '\0' && pattern[pi] != '*') {
        if (path[si] == '\0') return false;
        char pc = (pattern[pi] == '\\') ? '/' : pattern[pi];
        char sc = (path[si] == '\\') ? '/' : path[si];
        if (pc == '?') {
            if (sc == '/') return false;
        } else if (pc != sc) {
            return false;
        }
        pi++;
        si++;
    }
    if (pattern[pi] == '\0') {
        return path[si] == '\0';
    }

    const char *s    = path + si;
    size_t      slen = strlen(s);
    if (slen == SIZE_MAX) return false;

    /* Exact iterative O(P * S) NFA/DP over remaining path positions dp[0..slen]:
     * no recursion (stack-safe), no backtracking budget (no false negatives). */
    uint8_t  stack_dp[FCI_MAX_PATH + 1U];
    uint8_t *heap_dp = NULL;
    uint8_t *dp      = stack_dp;
    if (slen + 1U > sizeof(stack_dp)) {
        heap_dp = (uint8_t *)malloc(slen + 1U);
        if (heap_dp == NULL) return false;
        dp = heap_dp;
    }
    memset(dp, 0, slen + 1U);
    dp[0] = 1U;

    bool matched = false;
    while (pattern[pi] != '\0') {
        if (pattern[pi] == '*' && pattern[pi + 1U] == '*') {
            bool at_seg_start = (pi == 0U || glob_is_sep(pattern[pi - 1U]));
            while (pattern[pi] == '*') {
                pi++;
            }
            if (at_seg_start && glob_is_sep(pattern[pi])) {
                pi++;
                if (pattern[pi] == '\0') {
                    /* Trailing double-star slash at a path-segment boundary matches any path
                     * under that directory (matching trailing double-star semantics). */
                    for (size_t j = 0U; j <= slen; ++j) {
                        if (dp[j] != 0U) {
                            matched = true;
                            goto done;
                        }
                    }
                    goto done;
                }
                /* Double-star followed by slash at a path-segment boundary matches
                 * zero or more directory segments. */
                uint8_t active = 0U;
                for (size_t j = 0U; j <= slen; ++j) {
                    if (dp[j] != 0U) {
                        active = 1U;
                    }
                    if (active != 0U && j > 0U && glob_is_sep(s[j - 1U])) {
                        dp[j] = 1U;
                    }
                }
            } else {
                /* '**' matches any sequence including path separators. */
                if (pattern[pi] == '\0') {
                    for (size_t j = 0U; j <= slen; ++j) {
                        if (dp[j] != 0U) {
                            matched = true;
                            goto done;
                        }
                    }
                    goto done;
                }
                uint8_t active = 0U;
                for (size_t j = 0U; j <= slen; ++j) {
                    if (dp[j] != 0U) {
                        active = 1U;
                    }
                    dp[j] = active;
                }
            }
            continue;
        }

        if (pattern[pi] == '*') {
            pi++;
            uint8_t active = 0U;
            for (size_t j = 0U; j <= slen; ++j) {
                if (dp[j] != 0U) {
                    active = 1U;
                } else if (active != 0U) {
                    dp[j] = 1U;
                }
                if (j < slen && glob_is_sep(s[j])) {
                    active = 0U;
                }
            }
            continue;
        }

        char pc  = (pattern[pi] == '\\') ? '/' : pattern[pi];
        bool any = false;
        pi++;
        for (size_t j = slen; j > 0U; --j) {
            if (dp[j - 1U] == 0U) {
                dp[j] = 0U;
                continue;
            }
            char sc = (s[j - 1U] == '\\') ? '/' : s[j - 1U];
            bool ok = (pc == '?') ? (sc != '/') : (pc == sc);
            dp[j] = ok ? 1U : 0U;
            if (ok) {
                any = true;
            }
        }
        dp[0] = 0U;
        if (!any) {
            goto done;
        }
    }

    matched = (dp[slen] != 0U);
done:
    if (heap_dp != NULL) {
        free(heap_dp);
    }
    return matched;
}

fci_status_t fci_path_join(char *out, size_t out_cap, const char *base, const char *rel) {
    if (out == NULL || out_cap == 0 || base == NULL || rel == NULL) {
        return FCI_ERR_INVAL;
    }
    if (base[0] == '\0') {
        int n = snprintf(out, out_cap, "%s", rel);
        return (n >= 0 && (size_t)n < out_cap) ? FCI_OK : FCI_ERR_LIMIT;
    }
    if (rel[0] == '\0') {
        int n = snprintf(out, out_cap, "%s", base);
        return (n >= 0 && (size_t)n < out_cap) ? FCI_OK : FCI_ERR_LIMIT;
    }
    size_t blen     = strlen(base);
    bool   has_sep  = (base[blen - 1U] == '/' || base[blen - 1U] == '\\');
    int    written  = has_sep ? snprintf(out, out_cap, "%s%s", base, rel)
                              : snprintf(out, out_cap, "%s/%s", base, rel);
    return (written >= 0 && (size_t)written < out_cap) ? FCI_OK : FCI_ERR_LIMIT;
}

#if defined(FCI_OS_WINDOWS)
bool fci_win_wstr_alloc(fci_win_wstr_t *out, size_t chars) {
    if (out == NULL || chars == 0U) {
        return false;
    }
    out->ptr  = NULL;
    out->heap = false;
    if (chars <= sizeof(out->stack) / sizeof(out->stack[0])) {
        out->ptr = out->stack;
        return true;
    }
    if (chars > SIZE_MAX / sizeof(wchar_t)) {
        return false;
    }
    wchar_t *buf = (wchar_t *)malloc(chars * sizeof(wchar_t));
    if (buf == NULL) {
        return false;
    }
    out->ptr  = buf;
    out->heap = true;
    return true;
}

void fci_win_wstr_free(fci_win_wstr_t *w) {
    if (w == NULL) {
        return;
    }
    if (w->heap) {
        free(w->ptr);
    }
    w->ptr  = NULL;
    w->heap = false;
}

bool fci_win_wstr_from_utf8(const char *s, fci_win_wstr_t *out) {
    if (s == NULL || out == NULL) {
        return false;
    }
    out->ptr  = NULL;
    out->heap = false;
    UINT  cp    = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    int   need  = MultiByteToWideChar(cp, flags, s, -1, NULL, 0);
    if (need <= 0) {
        cp    = CP_ACP;
        flags = 0U;
        need  = MultiByteToWideChar(cp, flags, s, -1, NULL, 0);
    }
    if (need <= 0) {
        return false;
    }
    if (!fci_win_wstr_alloc(out, (size_t)need)) {
        return false;
    }
    if (MultiByteToWideChar(cp, flags, s, -1, out->ptr, need) <= 0) {
        fci_win_wstr_free(out);
        return false;
    }
    return true;
}

static bool win_wstr_set(fci_win_wstr_t *out, const wchar_t *src, size_t len) {
    if (!fci_win_wstr_alloc(out, len + 1U)) {
        return false;
    }
    memcpy(out->ptr, src, len * sizeof(wchar_t));
    out->ptr[len] = L'\0';
    return true;
}

static bool win_wstr_dir_suffix(const wchar_t *dir, const wchar_t *suffix,
                                fci_win_wstr_t *out) {
    if (dir == NULL || suffix == NULL || out == NULL) {
        return false;
    }
    size_t dl = wcslen(dir);
    size_t sl = wcslen(suffix);
    if (dl > 0U && dir[dl - 1U] == L'\\' && sl > 0U && suffix[0] == L'\\') {
        suffix++;
        sl--;
    }
    if (!fci_win_wstr_alloc(out, dl + sl + 1U)) {
        return false;
    }
    memcpy(out->ptr, dir, dl * sizeof(wchar_t));
    memcpy(out->ptr + dl, suffix, (sl + 1U) * sizeof(wchar_t));
    return true;
}

static bool win_is_ascii_drive(wchar_t c) {
    return (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z');
}

/* Normalize an absolute Windows path (drive "X:\..." or UNC "server\share\...")
 * into an extended-length "\\?\X:\..." or "\\?\UNC\server\share\..." form.
 * Because "\\?\" disables Win32 normalization, "." and ".." segments and
 * duplicate separators must be collapsed here before adding the prefix. */
static bool win_wpath_normalize(const wchar_t *src, bool is_unc,
                                fci_win_wstr_t *out) {
    if (src == NULL || out == NULL) {
        return false;
    }
    out->ptr  = NULL;
    out->heap = false;
    size_t slen = wcslen(src);
    if (slen > (SIZE_MAX / sizeof(wchar_t)) - 16U) {
        return false;
    }
    if (!fci_win_wstr_alloc(out, slen + 16U)) {
        return false;
    }
    wchar_t *dst    = out->ptr;
    size_t   prefix = 0U;
    size_t   min_parts = 0U;
    const wchar_t *p = src;
    if (is_unc) {
        dst[0] = L'\\'; dst[1] = L'\\'; dst[2] = L'?'; dst[3] = L'\\';
        dst[4] = L'U';  dst[5] = L'N';  dst[6] = L'C'; dst[7] = L'\\';
        prefix    = 8U;
        min_parts = 2U;
    } else {
        if (slen < 2U || !win_is_ascii_drive(src[0]) || src[1] != L':') {
            fci_win_wstr_free(out);
            return false;
        }
        dst[0] = L'\\'; dst[1] = L'\\'; dst[2] = L'?'; dst[3] = L'\\';
        dst[4] = src[0]; dst[5] = L':'; dst[6] = L'\\';
        prefix = 7U;
        p      = src + 2U;
    }

    size_t nseg = 0U;
    size_t pos  = prefix;
    while (*p != L'\0') {
        while (*p == L'\\' || *p == L'/') {
            ++p;
        }
        if (*p == L'\0') {
            break;
        }
        const wchar_t *seg = p;
        while (*p != L'\0' && *p != L'\\' && *p != L'/') {
            ++p;
        }
        size_t len = (size_t)(p - seg);
        if (len == 1U && seg[0] == L'.') {
            continue;
        }
        if (len == 2U && seg[0] == L'.' && seg[1] == L'.') {
            if (nseg > min_parts) {
                size_t idx = pos;
                while (idx > prefix && dst[idx - 1U] != L'\\') {
                    --idx;
                }
                pos = (idx > prefix) ? (idx - 1U) : prefix;
                --nseg;
            }
            continue;
        }
        if (nseg > 0U) {
            dst[pos++] = L'\\';
        }
        memcpy(dst + pos, seg, len * sizeof(wchar_t));
        pos += len;
        ++nseg;
    }
    if (is_unc && nseg < 2U) {
        fci_win_wstr_free(out);
        return false;
    }
    dst[pos] = L'\0';
    return true;
}

static wchar_t *win_join_abs_wide(const wchar_t *base, size_t blen,
                                  const wchar_t *rel, size_t rlen, DWORD *len_out) {
    if (base == NULL || rel == NULL || len_out == NULL) {
        return NULL;
    }
    bool base_sep = (blen > 0U && (base[blen - 1U] == L'\\' || base[blen - 1U] == L'/'));
    bool rel_sep  = (rlen > 0U && (rel[0] == L'\\' || rel[0] == L'/'));
    if (base_sep && rel_sep) {
        rel++;
        rlen--;
        rel_sep = false;
    }
    size_t sep = (base_sep || rel_sep) ? 0U : 1U;
    if (rlen > (size_t)0x7FFFFFFEU || blen > (size_t)0x7FFFFFFEU) {
        return NULL;
    }
    size_t total = blen + rlen;
    if (total > (size_t)0x7FFFFFFEU) {
        return NULL;
    }
    if (sep != 0U) {
        total += 1U;
        if (total > (size_t)0x7FFFFFFEU) {
            return NULL;
        }
    }
    wchar_t *out = (wchar_t *)malloc((total + 1U) * sizeof(wchar_t));
    if (out == NULL) {
        return NULL;
    }
    memcpy(out, base, blen * sizeof(wchar_t));
    size_t pos = blen;
    if (sep != 0U) {
        out[pos++] = L'\\';
    }
    memcpy(out + pos, rel, rlen * sizeof(wchar_t));
    pos += rlen;
    out[pos] = L'\0';
    *len_out = (DWORD)pos;
    return out;
}

/* Resolve a relative wide path to an absolute one. GetFullPathNameW is tried
 * first; if it rejects a relative path whose resolved length exceeds MAX_PATH
 * on a non-longPathAware host, join the appropriate current drive/directory
 * manually so the subsequent extended-length normalization still succeeds. */
static wchar_t *win_resolve_relative_wide(const wchar_t *rp, DWORD *len_out) {
    if (rp == NULL || len_out == NULL || rp[0] == L'\0') {
        return NULL;
    }
    DWORD need = GetFullPathNameW(rp, 0U, NULL, NULL);
    if (need > 0U) {
        size_t need_bytes = (size_t)need * sizeof(wchar_t);
        if (need_bytes / sizeof(wchar_t) != (size_t)need) {
            return NULL;
        }
        wchar_t *abs = (wchar_t *)malloc(need_bytes);
        if (abs != NULL) {
            DWORD got = GetFullPathNameW(rp, need, abs, NULL);
            if (got > 0U && got < need) {
                *len_out = got;
                return abs;
            }
            free(abs);
        }
    }

    /* Drive-relative "C:foo": resolve the per-drive current directory via the
     * short "C:" form, then append the remainder. */
    if (win_is_ascii_drive(rp[0]) && rp[1] == L':') {
        wchar_t drive[3] = {rp[0], L':', L'\0'};
        DWORD dneed = GetFullPathNameW(drive, 0U, NULL, NULL);
        if (dneed == 0U) {
            return NULL;
        }
        size_t dbytes = (size_t)dneed * sizeof(wchar_t);
        if (dbytes / sizeof(wchar_t) != (size_t)dneed) {
            return NULL;
        }
        wchar_t *base = (wchar_t *)malloc(dbytes);
        if (base == NULL) {
            return NULL;
        }
        DWORD dgot = GetFullPathNameW(drive, dneed, base, NULL);
        if (dgot == 0U || dgot >= dneed) {
            free(base);
            return NULL;
        }
        wchar_t *joined = win_join_abs_wide(base, (size_t)dgot, rp + 2U,
                                            wcslen(rp + 2U), len_out);
        free(base);
        return joined;
    }

    DWORD cneed = GetCurrentDirectoryW(0U, NULL);
    if (cneed == 0U) {
        return NULL;
    }
    size_t cbytes = (size_t)cneed * sizeof(wchar_t);
    if (cbytes / sizeof(wchar_t) != (size_t)cneed) {
        return NULL;
    }
    wchar_t *cwd = (wchar_t *)malloc(cbytes);
    if (cwd == NULL) {
        return NULL;
    }
    DWORD clen = GetCurrentDirectoryW(cneed, cwd);
    if (clen == 0U || clen >= cneed) {
        free(cwd);
        return NULL;
    }
    size_t blen = (size_t)clen;
    if (rp[0] == L'\\' || rp[0] == L'/') {
        if (clen >= 2U && cwd[0] == L'\\' && cwd[1] == L'\\') {
            /* Rooted path on a UNC current directory keeps the share root. */
            size_t i = 2U;
            while (i < (size_t)clen && cwd[i] != L'\\' && cwd[i] != L'/') {
                i++;
            }
            if (i <= 2U || i >= (size_t)clen) {
                free(cwd);
                return NULL;
            }
            i++;
            size_t share_start = i;
            while (i < (size_t)clen && cwd[i] != L'\\' && cwd[i] != L'/') {
                i++;
            }
            if (i <= share_start) {
                free(cwd);
                return NULL;
            }
            blen = i; /* "\\server\share" */
        } else if (win_is_ascii_drive(cwd[0]) && cwd[1] == L':') {
            blen = 2U; /* "C:" */
        } else {
            free(cwd);
            return NULL;
        }
    }
    wchar_t *joined = win_join_abs_wide(cwd, blen, rp, wcslen(rp), len_out);
    free(cwd);
    return joined;
}

bool fci_win_wpath_from_utf8(const char *path, fci_win_wstr_t *out) {
    if (path == NULL || path[0] == '\0' || out == NULL) {
        return false;
    }
    out->ptr  = NULL;
    out->heap = false;
    fci_win_wstr_t raw;
    if (!fci_win_wstr_from_utf8(path, &raw)) {
        return false;
    }
    wchar_t *rp = raw.ptr;
    for (wchar_t *q = rp; *q != L'\0'; ++q) {
        if (*q == L'/') {
            *q = L'\\';
        }
    }
    size_t rlen = wcslen(rp);
    bool   ok   = false;
    if (rlen >= 4U && rp[0] == L'\\' && rp[1] == L'\\' &&
        rp[2] == L'.' && rp[3] == L'\\') {
        ok = win_wstr_set(out, rp, rlen);
    } else if (rlen >= 4U && rp[0] == L'\\' && rp[1] == L'\\' &&
               rp[2] == L'?' && rp[3] == L'\\') {
        if (rlen >= 8U && rp[4] == L'U' && rp[5] == L'N' &&
            rp[6] == L'C' && rp[7] == L'\\') {
            ok = win_wpath_normalize(rp + 8U, true, out);
        } else if (rlen >= 6U && win_is_ascii_drive(rp[4]) && rp[5] == L':' &&
                   (rlen == 6U || rp[6] == L'\\')) {
            ok = win_wpath_normalize(rp + 4U, false, out);
        } else {
            ok = win_wstr_set(out, rp, rlen);
        }
    } else if (rlen >= 3U && win_is_ascii_drive(rp[0]) && rp[1] == L':' &&
               rp[2] == L'\\') {
        ok = win_wpath_normalize(rp, false, out);
    } else if (rlen >= 2U && rp[0] == L'\\' && rp[1] == L'\\') {
        ok = win_wpath_normalize(rp + 2U, true, out);
    } else {
        DWORD got = 0U;
        wchar_t *abs = win_resolve_relative_wide(rp, &got);
        if (abs == NULL) {
            fci_win_wstr_free(&raw);
            return false;
        }
        for (DWORD i = 0U; i < got; ++i) {
            if (abs[i] == L'/') {
                abs[i] = L'\\';
            }
        }
        if (got >= 3U && win_is_ascii_drive(abs[0]) && abs[1] == L':' &&
            abs[2] == L'\\') {
            ok = win_wpath_normalize(abs, false, out);
        } else if (got >= 2U && abs[0] == L'\\' && abs[1] == L'\\') {
            ok = win_wpath_normalize(abs + 2U, true, out);
        } else {
            ok = win_wstr_set(out, abs, (size_t)got);
        }
        free(abs);
    }
    fci_win_wstr_free(&raw);
    return ok;
}
#endif

const char *fci_path_long(const char *path, char *buf, size_t cap) {
#if defined(FCI_OS_WINDOWS)
    if (path == NULL || buf == NULL || cap == 0U || path[0] == '\0') {
        return path;
    }
    fci_win_wstr_t wp;
    if (!fci_win_wpath_from_utf8(path, &wp)) {
        return path;
    }
    int  need = WideCharToMultiByte(CP_UTF8, 0, wp.ptr, -1, NULL, 0, NULL, NULL);
    bool ok   = need > 0 && cap <= (size_t)INT_MAX && (size_t)need <= cap &&
                WideCharToMultiByte(CP_UTF8, 0, wp.ptr, -1, buf, (int)cap,
                                    NULL, NULL) > 0;
    fci_win_wstr_free(&wp);
    return ok ? buf : path;
#else
    (void)buf;
    (void)cap;
    return path;
#endif
}

fci_status_t fci_getcwd(char *out, size_t out_cap, fci_err_t *err) {
    if (out == NULL || out_cap == 0) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid cwd buffer");
    }
#if defined(FCI_OS_WINDOWS)
    wchar_t wcwd[FCI_MAX_PATH + 16U];
    DWORD n = GetCurrentDirectoryW((DWORD)(sizeof(wcwd) / sizeof(wcwd[0])), wcwd);
    if (n == 0 || n >= (DWORD)(sizeof(wcwd) / sizeof(wcwd[0]))) {
        return fci_err_set(err, FCI_ERR_IO, "getcwd failed");
    }
    if (out_cap > (size_t)INT_MAX ||
        WideCharToMultiByte(CP_UTF8, 0, wcwd, -1, out, (int)out_cap, NULL, NULL) <= 0) {
        return fci_err_set(err, FCI_ERR_LIMIT, "cwd buffer too small");
    }
    for (char *p = out; *p != '\0'; ++p) {
        if (*p == '\\') *p = '/';
    }
#else
    if (getcwd(out, out_cap) == NULL) {
        return fci_err_set(err, FCI_ERR_IO, "getcwd failed: %s", strerror(errno));
    }
#endif
    return FCI_OK;
}

fci_status_t fci_executable_path(char *out, size_t out_cap, fci_err_t *err) {
    if (out == NULL || out_cap == 0U) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid executable path buffer");
    }
    out[0] = '\0';
#if defined(FCI_OS_WINDOWS)
    wchar_t wbuf[FCI_MAX_PATH + 16U];
    DWORD n = GetModuleFileNameW(NULL, wbuf, (DWORD)(sizeof(wbuf) / sizeof(wbuf[0])));
    if (n == 0U || n >= (DWORD)(sizeof(wbuf) / sizeof(wbuf[0]))) {
        return fci_err_set(err, FCI_ERR_IO, "cannot resolve executable path");
    }
    wbuf[n] = L'\0';
    char *utf8 = fci_win_wide_to_utf8(wbuf);
    if (utf8 == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM converting executable path");
    }
    size_t len = strlen(utf8);
    if (len >= out_cap) {
        free(utf8);
        return fci_err_set(err, FCI_ERR_LIMIT, "executable path buffer too small");
    }
    memcpy(out, utf8, len + 1U);
    free(utf8);
    for (char *p = out; *p != '\0'; ++p) {
        if (*p == '\\') *p = '/';
    }
    return FCI_OK;
#elif defined(__linux__)
    char buf[FCI_MAX_PATH + 16U];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1U);
    if (n < 0 || (size_t)n >= out_cap) {
        return fci_err_set(err, (n < 0) ? FCI_ERR_IO : FCI_ERR_LIMIT,
                           "cannot resolve executable path");
    }
    buf[n] = '\0';
    memcpy(out, buf, (size_t)n + 1U);
    return FCI_OK;
#elif defined(FCI_OS_MACOS)
    char     raw[FCI_MAX_PATH + 16U];
    uint32_t sz = (uint32_t)sizeof(raw);
    if (_NSGetExecutablePath(raw, &sz) != 0) {
        return fci_err_set(err, FCI_ERR_LIMIT, "cannot resolve executable path");
    }
    char resolved[FCI_MAX_PATH];
    if (realpath(raw, resolved) == NULL) {
        size_t len = strlen(raw);
        if (len >= out_cap) {
            return fci_err_set(err, FCI_ERR_LIMIT, "executable path buffer too small");
        }
        memcpy(out, raw, len + 1U);
        return FCI_OK;
    }
    size_t len = strlen(resolved);
    if (len >= out_cap) {
        return fci_err_set(err, FCI_ERR_LIMIT, "executable path buffer too small");
    }
    memcpy(out, resolved, len + 1U);
    return FCI_OK;
#else
    return fci_err_set(err, FCI_ERR_UNSUP, "executable path unavailable on this platform");
#endif
}

#if defined(FCI_OS_WINDOWS)
static DWORD    g_win_env_tls = TLS_OUT_OF_INDEXES;
static INIT_ONCE g_win_env_tls_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK win_env_tls_init(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    g_win_env_tls = TlsAlloc();
    return g_win_env_tls != TLS_OUT_OF_INDEXES;
}

/* Per-thread cache of UTF-8 copies of environment values. Entries are keyed
 * by variable name and never evicted: callers may hold a returned pointer
 * across other fci_getenv() calls (getenv semantics), so a fixed ring that
 * freed the oldest slot after 64 lookups caused use-after-free reads. */
typedef struct {
    char  *name;
    char  *value;
} win_env_entry_t;

typedef struct {
    win_env_entry_t *entries;
    size_t           count;
    size_t           cap;
} win_env_cache_t;

static win_env_cache_t *win_env_tls_slot(void) {
    InitOnceExecuteOnce(&g_win_env_tls_once, win_env_tls_init, NULL, NULL);
    if (g_win_env_tls == TLS_OUT_OF_INDEXES) return NULL;
    win_env_cache_t *slot = (win_env_cache_t *)TlsGetValue(g_win_env_tls);
    if (slot == NULL) {
        slot = (win_env_cache_t *)calloc(1U, sizeof(win_env_cache_t));
        if (slot == NULL) return NULL;
        if (!TlsSetValue(g_win_env_tls, slot)) {
            free(slot);
            return NULL;
        }
    }
    return slot;
}
#endif

const char *fci_getenv(const char *name) {
    if (name == NULL || name[0] == '\0') {
        return NULL;
    }
#if defined(FCI_OS_WINDOWS)
    wchar_t wname[256];
    if (!win_utf8_to_wide_buf(name, wname, sizeof(wname) / sizeof(wname[0]))) {
        return NULL;
    }
    wchar_t stack_val[4096];
    SetLastError(0);
    DWORD need = GetEnvironmentVariableW(wname, NULL, 0);
    if (need == 0) {
        DWORD le = GetLastError();
        if (le == ERROR_ENVVAR_NOT_FOUND) return NULL;
        return "";
    }
    wchar_t *wval = stack_val;
    if (need > (DWORD)(sizeof(stack_val) / sizeof(stack_val[0]))) {
        wval = (wchar_t *)malloc((size_t)need * sizeof(wchar_t));
        if (wval == NULL) return NULL;
    }
    SetLastError(0);
    DWORD got = GetEnvironmentVariableW(wname, wval, need);
    if (got >= need) {
        DWORD bigger = got + 1U;
        if (wval != stack_val) free(wval);
        wval = (wchar_t *)malloc((size_t)bigger * sizeof(wchar_t));
        if (wval == NULL) return NULL;
        need = bigger;
        SetLastError(0);
        got = GetEnvironmentVariableW(wname, wval, need);
    }
    if (got == 0 && GetLastError() == ERROR_ENVVAR_NOT_FOUND) {
        if (wval != stack_val) free(wval);
        return NULL;
    }
    if (got == 0) {
        if (wval != stack_val) free(wval);
        return "";
    }
    int u8_need = WideCharToMultiByte(CP_UTF8, 0, wval, -1, NULL, 0, NULL, NULL);
    if (u8_need <= 0) {
        if (wval != stack_val) free(wval);
        return NULL;
    }
    win_env_cache_t *slot = win_env_tls_slot();
    if (slot == NULL) {
        if (wval != stack_val) free(wval);
        return NULL;
    }
    char *buf = (char *)malloc((size_t)u8_need);
    if (buf == NULL) {
        if (wval != stack_val) free(wval);
        return NULL;
    }
    if (WideCharToMultiByte(CP_UTF8, 0, wval, -1, buf, u8_need, NULL, NULL) <= 0) {
        free(buf);
        if (wval != stack_val) free(wval);
        return NULL;
    }
    if (wval != stack_val) free(wval);
    for (size_t i = 0U; i < slot->count; ++i) {
        if (strcmp(slot->entries[i].name, name) == 0) {
            if (strcmp(slot->entries[i].value, buf) == 0) {
                free(buf);
                return slot->entries[i].value;
            }
            free(slot->entries[i].value);
            slot->entries[i].value = buf;
            return buf;
        }
    }
    if (slot->count == slot->cap) {
        size_t ncap = (slot->cap == 0U) ? 32U : (slot->cap * 2U);
        win_env_entry_t *ne = (win_env_entry_t *)realloc(
            slot->entries, ncap * sizeof(win_env_entry_t));
        if (ne == NULL) {
            free(buf);
            return NULL;
        }
        slot->entries = ne;
        slot->cap     = ncap;
    }
    size_t nlen = strlen(name);
    char  *name_copy = (char *)malloc(nlen + 1U);
    if (name_copy == NULL) {
        free(buf);
        return NULL;
    }
    memcpy(name_copy, name, nlen + 1U);
    slot->entries[slot->count].name  = name_copy;
    slot->entries[slot->count].value = buf;
    slot->count++;
    return buf;
#else
    return getenv(name);
#endif
}

/* ============================================================================
 * Filesystem Primitives
 * ============================================================================ */

#if defined(FCI_OS_WINDOWS)
HANDLE fci_win_open_file(const char *path, DWORD access, DWORD share,
                         DWORD disposition, DWORD flags) {
    if (path == NULL || path[0] == '\0') {
        SetLastError(ERROR_INVALID_NAME);
        return INVALID_HANDLE_VALUE;
    }
    fci_win_wstr_t wp;
    if (!fci_win_wpath_from_utf8(path, &wp)) {
        SetLastError(ERROR_INVALID_NAME);
        return INVALID_HANDLE_VALUE;
    }
    HANDLE h  = CreateFileW(wp.ptr, access, share, NULL, disposition, flags, NULL);
    DWORD  le = (h == INVALID_HANDLE_VALUE) ? GetLastError() : 0UL;
    fci_win_wstr_free(&wp);
    if (h == INVALID_HANDLE_VALUE) {
        SetLastError(le);
    }
    return h;
}

DWORD fci_win_file_attrs(const char *path) {
    if (path == NULL || path[0] == '\0') {
        SetLastError(ERROR_INVALID_NAME);
        return INVALID_FILE_ATTRIBUTES;
    }
    fci_win_wstr_t wp;
    if (!fci_win_wpath_from_utf8(path, &wp)) {
        SetLastError(ERROR_INVALID_NAME);
        return INVALID_FILE_ATTRIBUTES;
    }
    DWORD attrs = GetFileAttributesW(wp.ptr);
    DWORD le    = (attrs == INVALID_FILE_ATTRIBUTES) ? GetLastError() : 0UL;
    fci_win_wstr_free(&wp);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        SetLastError(le);
    }
    return attrs;
}

bool fci_win_file_attrs_ex(const char *path, WIN32_FILE_ATTRIBUTE_DATA *out) {
    if (path == NULL || out == NULL) {
        return false;
    }
    fci_win_wstr_t wp;
    if (!fci_win_wpath_from_utf8(path, &wp)) {
        SetLastError(ERROR_INVALID_NAME);
        return false;
    }
    BOOL  ok = GetFileAttributesExW(wp.ptr, GetFileExInfoStandard, out);
    DWORD le = ok ? 0UL : GetLastError();
    fci_win_wstr_free(&wp);
    if (!ok) {
        SetLastError(le);
    }
    return ok != 0;
}
#endif

FILE *fci_fopen_utf8(const char *path, const char *mode) {
    if (path == NULL || mode == NULL) {
        return NULL;
    }
#if defined(FCI_OS_WINDOWS)
    fci_win_wstr_t wp;
    if (!fci_win_wpath_from_utf8(path, &wp)) {
        errno = EINVAL;
        return NULL;
    }
    wchar_t wmode[32];
    size_t  mlen = strlen(mode);
    if (mlen >= sizeof(wmode) / sizeof(wmode[0])) {
        fci_win_wstr_free(&wp);
        errno = EINVAL;
        return NULL;
    }
    for (size_t i = 0U; i <= mlen; ++i) {
        wmode[i] = (wchar_t)(unsigned char)mode[i];
    }
    FILE *fp = _wfopen(wp.ptr, wmode);
    fci_win_wstr_free(&wp);
    return fp;
#else
    return fopen(path, mode);
#endif
}

FILE *fci_fopen_exclusive(const char *path, const char *mode, uint32_t create_mode,
                         bool exact_mode) {
    if (path == NULL || mode == NULL) {
        errno = EINVAL;
        return NULL;
    }
#if defined(FCI_OS_WINDOWS)
    (void)create_mode;
    (void)exact_mode;
    fci_win_wstr_t wp;
    if (!fci_win_wpath_from_utf8(path, &wp)) {
        errno = EINVAL;
        return NULL;
    }
    int fd = -1;
    int rc = _wsopen_s(&fd, wp.ptr,
                       _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY,
                       _SH_DENYRW, _S_IREAD | _S_IWRITE);
    fci_win_wstr_free(&wp);
    if (rc != 0) {
        errno = rc;
        return NULL;
    }
    FILE *fp = _fdopen(fd, mode);
    if (fp == NULL) {
        (void)_close(fd);
    }
    return fp;
#else
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC,
                  (mode_t)(create_mode & 0777U));
    if (fd < 0) {
        return NULL;
    }
    FILE *fp = fdopen(fd, mode);
    if (fp == NULL) {
        int saved_errno = errno;
        (void)close(fd);
        (void)unlink(path);
        errno = saved_errno;
        return NULL;
    }
    if (exact_mode) {
        (void)fchmod(fd, (mode_t)(create_mode & 0777U));
    }
    return fp;
#endif
}

fci_status_t fci_stat(const char *path, fci_stat_t *out) {
    if (path == NULL || out == NULL) {
        return FCI_ERR_INVAL;
    }
    memset(out, 0, sizeof(*out));
#if defined(FCI_OS_WINDOWS)
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!fci_win_file_attrs_ex(path, &fad)) {
        return FCI_OK; /* exists = false */
    }
    out->exists     = true;
    out->is_dir     = (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    out->is_symlink = (fad.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    const uint64_t epoch_diff = 116444736000000000ULL;
    if (out->is_symlink) {
        /* Resolve reparse point (symlink / junction) to obtain target's true size & mtime */
        HANDLE th = fci_win_open_file(path, 0,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS);
        if (th != INVALID_HANDLE_VALUE) {
            BY_HANDLE_FILE_INFORMATION bhfi;
            if (GetFileInformationByHandle(th, &bhfi)) {
                CloseHandle(th);
                out->is_dir = (bhfi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                ULARGE_INTEGER tsz, tmt, tct;
                tsz.LowPart   = bhfi.nFileSizeLow;
                tsz.HighPart  = bhfi.nFileSizeHigh;
                out->size     = (uint64_t)tsz.QuadPart;
                tmt.LowPart   = bhfi.ftLastWriteTime.dwLowDateTime;
                tmt.HighPart  = bhfi.ftLastWriteTime.dwHighDateTime;
                tct.LowPart   = bhfi.ftCreationTime.dwLowDateTime;
                tct.HighPart  = bhfi.ftCreationTime.dwHighDateTime;
                out->mtime_ns = (tmt.QuadPart > epoch_diff)
                                ? (int64_t)((tmt.QuadPart - epoch_diff) * 100ULL) : 0;
                out->ctime_ns = (tct.QuadPart > epoch_diff)
                                ? (int64_t)((tct.QuadPart - epoch_diff) * 100ULL) : 0;
                out->inode_id = (((uint64_t)bhfi.dwVolumeSerialNumber) << 32) ^
                                ((((uint64_t)bhfi.nFileIndexHigh) << 32) |
                                 (uint64_t)bhfi.nFileIndexLow);
                out->mode     = out->is_dir ? 0755U : 0644U;
                return FCI_OK;
            }
            CloseHandle(th);
        }
    }
    ULARGE_INTEGER sz;
    sz.LowPart  = fad.nFileSizeLow;
    sz.HighPart = fad.nFileSizeHigh;
    out->size   = (uint64_t)sz.QuadPart;
    ULARGE_INTEGER mt, ct;
    mt.LowPart  = fad.ftLastWriteTime.dwLowDateTime;
    mt.HighPart = fad.ftLastWriteTime.dwHighDateTime;
    ct.LowPart  = fad.ftCreationTime.dwLowDateTime;
    ct.HighPart = fad.ftCreationTime.dwHighDateTime;
    out->mtime_ns = (mt.QuadPart > epoch_diff) ? (int64_t)((mt.QuadPart - epoch_diff) * 100ULL) : 0;
    out->ctime_ns = (ct.QuadPart > epoch_diff) ? (int64_t)((ct.QuadPart - epoch_diff) * 100ULL) : 0;
    out->inode_id = (uint64_t)fad.dwFileAttributes;
    out->mode     = out->is_dir ? 0755U : 0644U;
    return FCI_OK;
#else
    struct stat st;
    if (lstat(path, &st) != 0) {
        return FCI_OK; /* exists = false */
    }
    out->exists     = true;
    out->is_symlink = S_ISLNK(st.st_mode);
    struct stat eff = st;
    if (out->is_symlink) {
        struct stat target;
        if (stat(path, &target) == 0) {
            eff = target;
        }
    }
    out->is_dir   = S_ISDIR(eff.st_mode);
    out->size     = (uint64_t)eff.st_size;
    out->mode     = (uint32_t)(eff.st_mode & 07777U);
    out->inode_id = (((uint64_t)eff.st_dev) << 32) ^ (uint64_t)eff.st_ino;
#  if defined(FCI_OS_MACOS)
    out->mtime_ns = (int64_t)eff.st_mtimespec.tv_sec * 1000000000LL + (int64_t)eff.st_mtimespec.tv_nsec;
    out->ctime_ns = (int64_t)eff.st_ctimespec.tv_sec * 1000000000LL + (int64_t)eff.st_ctimespec.tv_nsec;
#  else
    out->mtime_ns = (int64_t)eff.st_mtim.tv_sec * 1000000000LL + (int64_t)eff.st_mtim.tv_nsec;
    out->ctime_ns = (int64_t)eff.st_ctim.tv_sec * 1000000000LL + (int64_t)eff.st_ctim.tv_nsec;
#  endif
    out->identity_exact = true;
    return FCI_OK;
#endif
}

fci_status_t fci_stat_exact(const char *path, fci_stat_t *out) {
#if defined(FCI_OS_WINDOWS)
    if (path == NULL || out == NULL) {
        return FCI_ERR_INVAL;
    }
    memset(out, 0, sizeof(*out));
    HANDLE h = fci_win_open_file(path, FILE_READ_ATTRIBUTES,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD le = GetLastError();
        if (le == ERROR_FILE_NOT_FOUND || le == ERROR_PATH_NOT_FOUND) {
            return FCI_OK; /* exists = false */
        }
        return fci_stat(path, out); /* fallback without identity_exact */
    }
    BY_HANDLE_FILE_INFORMATION bhfi;
    bool ok = GetFileInformationByHandle(h, &bhfi) != 0;
    if (ok) {
        const uint64_t epoch_diff = 116444736000000000ULL;
        ULARGE_INTEGER sz, mt, ct;
        sz.LowPart   = bhfi.nFileSizeLow;
        sz.HighPart  = bhfi.nFileSizeHigh;
        mt.LowPart   = bhfi.ftLastWriteTime.dwLowDateTime;
        mt.HighPart  = bhfi.ftLastWriteTime.dwHighDateTime;
        ct.LowPart   = bhfi.ftCreationTime.dwLowDateTime;
        ct.HighPart  = bhfi.ftCreationTime.dwHighDateTime;
        out->exists     = true;
        out->is_dir     = (bhfi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        out->is_symlink = (bhfi.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        out->size       = (uint64_t)sz.QuadPart;
        out->mtime_ns   = (mt.QuadPart > epoch_diff)
                          ? (int64_t)((mt.QuadPart - epoch_diff) * 100ULL) : 0;
        out->ctime_ns   = (ct.QuadPart > epoch_diff)
                          ? (int64_t)((ct.QuadPart - epoch_diff) * 100ULL) : 0;
        out->inode_id   = (((uint64_t)bhfi.dwVolumeSerialNumber) << 32) ^
                          ((((uint64_t)bhfi.nFileIndexHigh) << 32) |
                           (uint64_t)bhfi.nFileIndexLow);
        out->mode       = out->is_dir ? 0755U : 0644U;

        /* NTFS/USN is a monotonic per-file change counter. Unlike the change
         * time it is not limited by the ~15.6 ms system clock tick, so two
         * same-size/same-mtime rewrites in the same tick still differ. */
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
        CloseHandle(h);
        return FCI_OK;
    }
    CloseHandle(h);
    return fci_stat(path, out);
#else
    return fci_stat(path, out);
#endif
}

bool fci_file_exists(const char *path) {
    fci_stat_t st;
    return (fci_stat(path, &st) == FCI_OK) && st.exists;
}

bool fci_is_dir(const char *path) {
    fci_stat_t st;
    return (fci_stat(path, &st) == FCI_OK) && st.exists && st.is_dir;
}

bool fci_is_regular_file(const char *path) {
    if (path == NULL || path[0] == '\0') {
        return false;
    }
#if defined(FCI_OS_WINDOWS)
    DWORD attr = fci_win_file_attrs(path);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        return false;
    }
    return (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE)) == 0U;
#else
    struct stat sb;
    return (stat(path, &sb) == 0) && S_ISREG(sb.st_mode);
#endif
}

static int mkdir_single(const char *p) {
#if defined(FCI_OS_WINDOWS)
    fci_win_wstr_t wp;
    if (!fci_win_wpath_from_utf8(p, &wp)) {
        return -1;
    }
    BOOL ok = CreateDirectoryW(wp.ptr, NULL);
    fci_win_wstr_free(&wp);
    if (ok) {
        return 0;
    }
    return fci_is_dir(p) ? 0 : -1;
#else
    if (mkdir(p, 0755) == 0) {
        return 0;
    }
    return (errno == EEXIST && fci_is_dir(p)) ? 0 : -1;
#endif
}

fci_status_t fci_mkdir_p(const char *path, fci_err_t *err) {
    if (path == NULL || path[0] == '\0') {
        return fci_err_set(err, FCI_ERR_INVAL, "empty directory path");
    }
#if defined(FCI_OS_WINDOWS)
    char long_buf[FCI_MAX_PATH + 16U];
    path = fci_path_long(path, long_buf, sizeof(long_buf));
#endif
    if (fci_is_dir(path)) {
        return FCI_OK;
    }
    size_t len = strlen(path);
    char buf[FCI_MAX_PATH + 16U];
    if (len >= sizeof(buf)) {
        return fci_err_set(err, FCI_ERR_LIMIT, "directory path too long");
    }
    memcpy(buf, path, len + 1U);

    size_t start = 0;
#if defined(FCI_OS_WINDOWS)
    if (strncmp(buf, "\\\\?\\UNC\\", 8U) == 0) {
        const char *p  = buf + 8U;
        const char *s1 = strchr(p, '\\');
        const char *s2 = (s1 != NULL) ? strchr(s1 + 1, '\\') : NULL;
        start = (s2 != NULL) ? (size_t)(s2 - buf) + 1U : len;
    } else if (strncmp(buf, "\\\\?\\", 4U) == 0) {
        start = (len >= 7U && buf[5] == ':' && (buf[6] == '\\' || buf[6] == '/')) ? 7U : 4U;
    } else
#endif
    if (buf[0] == '/' || buf[0] == '\\') {
        start = 1;
    } else if (len >= 2U && buf[1] == ':') {
        start = (len >= 3U && (buf[2] == '/' || buf[2] == '\\')) ? 3U : 2U;
    }

    for (size_t i = start; i < len; ++i) {
        if (buf[i] == '/' || buf[i] == '\\') {
            char saved = buf[i];
            buf[i]     = '\0';
            if (buf[0] != '\0' && mkdir_single(buf) != 0) {
                return fci_err_set(err, FCI_ERR_IO, "mkdir failed: %s", buf);
            }
            buf[i] = saved;
        }
    }
    if (mkdir_single(buf) != 0) {
        return fci_err_set(err, FCI_ERR_IO, "mkdir failed: %s", buf);
    }
    return FCI_OK;
}

static fci_status_t ensure_parent_dir(const char *path, fci_err_t *err) {
    const char *slash1 = strrchr(path, '/');
    const char *slash2 = strrchr(path, '\\');
    const char *slash  = (slash1 > slash2) ? slash1 : slash2;
    if (slash == NULL || slash == path) {
        return FCI_OK;
    }
    size_t plen = (size_t)(slash - path);
    char parent[FCI_MAX_PATH + 16U];
    if (plen >= sizeof(parent)) {
        return fci_err_set(err, FCI_ERR_LIMIT, "parent path too long");
    }
    memcpy(parent, path, plen);
    parent[plen] = '\0';
    return fci_mkdir_p(parent, err);
}

#if defined(FCI_OS_WINDOWS)
/* Fill stat metadata from the exact handle used to read the file: avoids a
 * second CreateFile/GetFileInformationByHandle/FSCTL_USN round-trip per input. */
static void win_stat_from_read_handle(HANDLE h, fci_stat_t *out) {
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    BY_HANDLE_FILE_INFORMATION bhfi;
    if (!GetFileInformationByHandle(h, &bhfi)) {
        return;
    }
    const uint64_t epoch_diff = 116444736000000000ULL;
    ULARGE_INTEGER sz, mt, ct;
    sz.LowPart   = bhfi.nFileSizeLow;
    sz.HighPart  = bhfi.nFileSizeHigh;
    mt.LowPart   = bhfi.ftLastWriteTime.dwLowDateTime;
    mt.HighPart  = bhfi.ftLastWriteTime.dwHighDateTime;
    ct.LowPart   = bhfi.ftCreationTime.dwLowDateTime;
    ct.HighPart  = bhfi.ftCreationTime.dwHighDateTime;
    out->exists     = true;
    out->is_dir     = (bhfi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    out->is_symlink = false; /* the handle follows symlinks/junctions */
    out->size       = (uint64_t)sz.QuadPart;
    out->mtime_ns   = (mt.QuadPart > epoch_diff)
                      ? (int64_t)((mt.QuadPart - epoch_diff) * 100ULL) : 0;
    out->ctime_ns   = (ct.QuadPart > epoch_diff)
                      ? (int64_t)((ct.QuadPart - epoch_diff) * 100ULL) : 0;
    out->inode_id   = (((uint64_t)bhfi.dwVolumeSerialNumber) << 32) ^
                      ((((uint64_t)bhfi.nFileIndexHigh) << 32) |
                       (uint64_t)bhfi.nFileIndexLow);
    out->mode = 0644U;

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
}
#endif

fci_status_t fci_read_file_meta(const char *path, size_t max_bytes,
                                uint8_t **out_data, size_t *out_len,
                                fci_stat_t *meta_out, fci_err_t *err) {
    if (path == NULL || out_data == NULL || out_len == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid read_file arguments");
    }
    *out_data = NULL;
    *out_len  = 0;
    if (meta_out != NULL) {
        memset(meta_out, 0, sizeof(*meta_out));
    }

#if defined(FCI_OS_WINDOWS)
    /* Direct Win32 sequential read avoids CRT lock contention and reallocs on NTFS */
    HANDLE h = fci_win_open_file(path, GENERIC_READ,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 OPEN_EXISTING,
                                 FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN);
    if (h == INVALID_HANDLE_VALUE) {
        return fci_err_set(err, FCI_ERR_NOTFOUND, "cannot open file: %s", path);
    }
    if (GetFileType(h) != FILE_TYPE_DISK) {
        CloseHandle(h);
        return fci_err_set(err, FCI_ERR_INVAL, "not a regular file: %s", path);
    }
    LARGE_INTEGER fsz;
    if (!GetFileSizeEx(h, &fsz) || fsz.QuadPart < 0) {
        CloseHandle(h);
        return fci_err_set(err, FCI_ERR_IO, "cannot query file size: %s", path);
    }
    uint64_t ulen = (uint64_t)fsz.QuadPart;
    if (meta_out != NULL) {
        win_stat_from_read_handle(h, meta_out);
    }
    if (max_bytes > 0 && ulen > (uint64_t)max_bytes) {
        CloseHandle(h);
        return fci_err_set(err, FCI_ERR_LIMIT, "file exceeds max size (%zu bytes): %s",
                           max_bytes, path);
    }
    if (ulen > (uint64_t)(SIZE_MAX - 1U)) {
        CloseHandle(h);
        return fci_err_set(err, FCI_ERR_LIMIT, "file too large: %s", path);
    }
    size_t cap = (ulen > 0U) ? (size_t)ulen : 4096U;
    if (max_bytes > 0U && cap > max_bytes) {
        cap = max_bytes;
    }
    uint8_t *buf = (uint8_t *)malloc(cap + 1U);
    if (buf == NULL) {
        CloseHandle(h);
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory reading %s", path);
    }
    size_t off = 0;
    for (;;) {
        if (off == cap) {
            if (max_bytes > 0U && cap >= max_bytes) {
                uint8_t extra = 0U;
                DWORD   got   = 0;
                if (!ReadFile(h, &extra, 1U, &got, NULL)) {
                    free(buf);
                    CloseHandle(h);
                    return fci_err_set(err, FCI_ERR_IO, "read error on %s", path);
                }
                if (got == 0U) {
                    break;
                }
                free(buf);
                CloseHandle(h);
                return fci_err_set(err, FCI_ERR_LIMIT, "file exceeds max size (%zu bytes): %s",
                                   max_bytes, path);
            }
            size_t new_cap = (cap > SIZE_MAX / 2U) ? (SIZE_MAX - 1U) : (cap * 2U);
            if (max_bytes > 0U && new_cap > max_bytes) {
                new_cap = max_bytes;
            }
            if (new_cap <= cap) {
                free(buf);
                CloseHandle(h);
                return fci_err_set(err, FCI_ERR_LIMIT, "file too large: %s", path);
            }
            uint8_t *nb = (uint8_t *)realloc(buf, new_cap + 1U);
            if (nb == NULL) {
                free(buf);
                CloseHandle(h);
                return fci_err_set(err, FCI_ERR_NOMEM, "out of memory growing buffer for %s", path);
            }
            buf = nb;
            cap = new_cap;
        }
        size_t rem   = cap - off;
        DWORD  chunk = (rem > (256U * 1024U)) ? (DWORD)(256U * 1024U) : (DWORD)rem;
        DWORD  got   = 0;
        if (!ReadFile(h, buf + off, chunk, &got, NULL)) {
            free(buf);
            CloseHandle(h);
            return fci_err_set(err, FCI_ERR_IO, "read error on %s", path);
        }
        if (got == 0U) {
            break;
        }
        off += (size_t)got;
    }
    if (meta_out != NULL) {
        fci_stat_t post;
        memset(&post, 0, sizeof(post));
        win_stat_from_read_handle(h, &post);
        if (!meta_out->exists || !post.exists ||
            meta_out->size != (uint64_t)off || post.size != (uint64_t)off ||
            meta_out->mtime_ns != post.mtime_ns || meta_out->ctime_ns != post.ctime_ns ||
            meta_out->change_id != post.change_id) {
            /* File mutated concurrently during read; refuse to return torn metadata. */
            memset(meta_out, 0, sizeof(*meta_out));
        }
    }
    CloseHandle(h);
    buf[off]  = '\0';
    *out_data = buf;
    *out_len  = off;
    return FCI_OK;
#else
    /* Open non-blocking first so named pipes (FIFOs) cannot hang the reader,
     * and verify S_ISREG before reading to reject devices/sockets/directories. */
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        return fci_err_set(err, FCI_ERR_NOTFOUND, "cannot open file: %s", path);
    }
    struct stat fst;
    if (fstat(fd, &fst) != 0 || !S_ISREG(fst.st_mode) || fst.st_size < 0) {
        (void)close(fd);
        return fci_err_set(err, FCI_ERR_INVAL, "not a regular file: %s", path);
    }
    FILE *fp = fdopen(fd, "rb");
    if (fp == NULL) {
        (void)close(fd);
        return fci_err_set(err, FCI_ERR_IO, "cannot stream file: %s", path);
    }

    size_t cap = 4096U;
    bool have_pre = true;
    if (have_pre) {
        uint64_t fsz = (uint64_t)fst.st_size;
        if (max_bytes > 0 && fsz > (uint64_t)max_bytes) {
            (void)fclose(fp);
            return fci_err_set(err, FCI_ERR_LIMIT, "file exceeds max size (%zu bytes): %s",
                               max_bytes, path);
        }
        if (fsz > 0 && fsz < (uint64_t)(SIZE_MAX - 1U)) {
            cap = (size_t)fsz;
        }
    }

    size_t   len  = 0;
    uint8_t *buf  = (uint8_t *)malloc(cap + 1U);
    if (buf == NULL) {
        (void)fclose(fp);
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory reading %s", path);
    }

    for (;;) {
        if (len == cap) {
            if (max_bytes > 0 && cap >= max_bytes) {
                int ch = fgetc(fp);
                if (ch == EOF) {
                    break;
                }
                free(buf);
                (void)fclose(fp);
                return fci_err_set(err, FCI_ERR_LIMIT, "file exceeds max size (%zu bytes): %s",
                                   max_bytes, path);
            }
            size_t new_cap = (cap > SIZE_MAX / 2U) ? cap : (cap * 2U);
            if (max_bytes > 0 && new_cap > max_bytes) {
                new_cap = max_bytes;
            }
            uint8_t *nb = (uint8_t *)realloc(buf, new_cap + 1U);
            if (nb == NULL) {
                free(buf);
                (void)fclose(fp);
                return fci_err_set(err, FCI_ERR_NOMEM, "out of memory growing buffer for %s", path);
            }
            buf = nb;
            cap = new_cap;
        }
        size_t want = cap - len;
        size_t got  = fread(buf + len, 1, want, fp);
        len += got;
        if (got < want) {
            if (ferror(fp)) {
                free(buf);
                (void)fclose(fp);
                return fci_err_set(err, FCI_ERR_IO, "read error on %s", path);
            }
            break;
        }
    }

    if (meta_out != NULL && have_pre) {
        struct stat ms;
        if (fstat(fileno(fp), &ms) == 0 && S_ISREG(ms.st_mode) &&
            ms.st_dev == fst.st_dev && ms.st_ino == fst.st_ino &&
            ms.st_size >= 0 && ms.st_size == fst.st_size &&
            (uint64_t)ms.st_size == (uint64_t)len) {
#  if defined(FCI_OS_MACOS)
            bool same_ts = (ms.st_mtimespec.tv_sec == fst.st_mtimespec.tv_sec &&
                            ms.st_mtimespec.tv_nsec == fst.st_mtimespec.tv_nsec &&
                            ms.st_ctimespec.tv_sec == fst.st_ctimespec.tv_sec &&
                            ms.st_ctimespec.tv_nsec == fst.st_ctimespec.tv_nsec);
            int64_t mtime_ns = (int64_t)ms.st_mtimespec.tv_sec * 1000000000LL +
                               (int64_t)ms.st_mtimespec.tv_nsec;
            int64_t ctime_ns = (int64_t)ms.st_ctimespec.tv_sec * 1000000000LL +
                               (int64_t)ms.st_ctimespec.tv_nsec;
#  else
            bool same_ts = (ms.st_mtim.tv_sec == fst.st_mtim.tv_sec &&
                            ms.st_mtim.tv_nsec == fst.st_mtim.tv_nsec &&
                            ms.st_ctim.tv_sec == fst.st_ctim.tv_sec &&
                            ms.st_ctim.tv_nsec == fst.st_ctim.tv_nsec);
            int64_t mtime_ns = (int64_t)ms.st_mtim.tv_sec * 1000000000LL +
                               (int64_t)ms.st_mtim.tv_nsec;
            int64_t ctime_ns = (int64_t)ms.st_ctim.tv_sec * 1000000000LL +
                               (int64_t)ms.st_ctim.tv_nsec;
#  endif
            if (same_ts) {
                meta_out->exists         = true;
                meta_out->is_dir         = false;
                meta_out->is_symlink     = false;
                meta_out->size           = (uint64_t)ms.st_size;
                meta_out->mode           = (uint32_t)(ms.st_mode & 07777U);
                meta_out->inode_id       = (((uint64_t)ms.st_dev) << 32) ^ (uint64_t)ms.st_ino;
                meta_out->mtime_ns       = mtime_ns;
                meta_out->ctime_ns       = ctime_ns;
                meta_out->identity_exact = true;
            }
        }
    }
    (void)fclose(fp);
    buf[len]  = '\0';
    *out_data = buf;
    *out_len  = len;
    return FCI_OK;
#endif
}

fci_status_t fci_read_file(const char *path, size_t max_bytes, uint8_t **out_data,
                           size_t *out_len, fci_err_t *err) {
    return fci_read_file_meta(path, max_bytes, out_data, out_len, NULL, err);
}

#if defined(FCI_OS_WINDOWS)
static volatile LONG64 g_tmp_seq = 1;
static uint64_t next_tmp_seq(void) {
    return (uint64_t)InterlockedIncrement64(&g_tmp_seq);
}
static unsigned long tmp_pid(void) {
    return (unsigned long)GetCurrentProcessId();
}
#else
static uint64_t g_tmp_seq = 1;
static uint64_t next_tmp_seq(void) {
    return __atomic_fetch_add(&g_tmp_seq, 1ULL, __ATOMIC_RELAXED);
}
static unsigned long tmp_pid(void) {
    return (unsigned long)getpid();
}
#endif

#if defined(FCI_OS_WINDOWS)
static bool win_transient_delete_error(DWORD e) {
    return e == ERROR_ACCESS_DENIED || e == ERROR_SHARING_VIOLATION ||
           e == ERROR_LOCK_VIOLATION || e == ERROR_USER_MAPPED_FILE;
}

static void win_clear_readonly_attr_w(const wchar_t *wpath) {
    DWORD attr = GetFileAttributesW(wpath);
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_READONLY) != 0U) {
        (void)SetFileAttributesW(wpath, attr & ~(DWORD)FILE_ATTRIBUTE_READONLY);
    }
}

/* Antivirus/indexer handles and just-closed mapping sections make DeleteFile
 * fail with a transient sharing error. Retry briefly so cache clears and test
 * cleanup do not leave trees behind; a real permission error still fails. */
static bool win_delete_file_retry_w(const wchar_t *wpath) {
    for (unsigned attempt = 0U; attempt < 80U; ++attempt) {
        if (DeleteFileW(wpath)) {
            return true;
        }
        DWORD e = GetLastError();
        if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) {
            return true;
        }
        if (e == ERROR_ACCESS_DENIED && attempt == 0U) {
            win_clear_readonly_attr_w(wpath);
            continue;
        }
        if (!win_transient_delete_error(e)) {
            return false;
        }
        Sleep(attempt < 40U ? 1U : 3U);
    }
    return false;
}

static bool win_delete_file_retry(const char *path) {
    fci_win_wstr_t wp;
    if (!fci_win_wpath_from_utf8(path, &wp)) {
        SetLastError(ERROR_INVALID_NAME);
        return false;
    }
    bool  ok = win_delete_file_retry_w(wp.ptr);
    DWORD le = ok ? 0UL : GetLastError();
    fci_win_wstr_free(&wp);
    if (!ok) {
        SetLastError(le);
    }
    return ok;
}

static bool win_remove_dir_retry_w(const wchar_t *wpath) {
    for (unsigned attempt = 0U; attempt < 80U; ++attempt) {
        if (RemoveDirectoryW(wpath)) {
            return true;
        }
        DWORD e = GetLastError();
        if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) {
            return true;
        }
        if (e != ERROR_DIR_NOT_EMPTY && !win_transient_delete_error(e)) {
            return false;
        }
        Sleep(attempt < 40U ? 1U : 3U);
    }
    return false;
}

#endif

#if defined(FCI_OS_WINDOWS)
static bool win_move_replace_retry_w(const wchar_t *wsrc, const wchar_t *wdst) {
    for (unsigned attempt = 0U; attempt < 80U; ++attempt) {
        if (MoveFileExW(wsrc, wdst, MOVEFILE_REPLACE_EXISTING)) {
            return true;
        }
        DWORD e = GetLastError();
        if (e == ERROR_ACCESS_DENIED && attempt == 0U) {
            win_clear_readonly_attr_w(wdst);
            continue;
        }
        if (e != ERROR_ACCESS_DENIED && e != ERROR_SHARING_VIOLATION &&
            e != ERROR_LOCK_VIOLATION && e != ERROR_USER_MAPPED_FILE) {
            return false;
        }
        Sleep(attempt < 40U ? 1U : 3U);
    }
    return false;
}

static bool win_move_replace_retry(const char *src, const char *dst) {
    fci_win_wstr_t ws;
    fci_win_wstr_t wd;
    if (!fci_win_wpath_from_utf8(src, &ws)) {
        SetLastError(ERROR_INVALID_NAME);
        return false;
    }
    if (!fci_win_wpath_from_utf8(dst, &wd)) {
        fci_win_wstr_free(&ws);
        SetLastError(ERROR_INVALID_NAME);
        return false;
    }
    bool  ok = win_move_replace_retry_w(ws.ptr, wd.ptr);
    DWORD le = ok ? 0UL : GetLastError();
    fci_win_wstr_free(&wd);
    fci_win_wstr_free(&ws);
    if (!ok) {
        SetLastError(le);
    }
    return ok;
}

static bool win_copy_file_utf8(const char *src, const char *dst) {
    fci_win_wstr_t ws;
    fci_win_wstr_t wd;
    if (!fci_win_wpath_from_utf8(src, &ws)) {
        SetLastError(ERROR_INVALID_NAME);
        return false;
    }
    if (!fci_win_wpath_from_utf8(dst, &wd)) {
        fci_win_wstr_free(&ws);
        SetLastError(ERROR_INVALID_NAME);
        return false;
    }
    BOOL  ok = CopyFileW(ws.ptr, wd.ptr, FALSE);
    DWORD le = ok ? 0UL : GetLastError();
    fci_win_wstr_free(&wd);
    fci_win_wstr_free(&ws);
    if (!ok) {
        SetLastError(le);
    }
    return ok != 0;
}

static bool win_create_hardlink_utf8(const char *link_path, const char *target_path) {
    fci_win_wstr_t wl;
    fci_win_wstr_t wt;
    if (!fci_win_wpath_from_utf8(link_path, &wl)) {
        SetLastError(ERROR_INVALID_NAME);
        return false;
    }
    if (!fci_win_wpath_from_utf8(target_path, &wt)) {
        fci_win_wstr_free(&wl);
        SetLastError(ERROR_INVALID_NAME);
        return false;
    }
    BOOL  ok = CreateHardLinkW(wl.ptr, wt.ptr, NULL);
    DWORD le = ok ? 0UL : GetLastError();
    fci_win_wstr_free(&wt);
    fci_win_wstr_free(&wl);
    if (!ok) {
        SetLastError(le);
    }
    return ok != 0;
}
#endif

/* Create a fresh temporary file with a private mode instead of fopen("wb"),
 * whose 0666 default is world-writable when the process umask allows it. */

fci_status_t fci_write_file_atomic(const char *path, const void *data, size_t len,
                                   uint32_t mode, fci_err_t *err) {
    if (path == NULL || (data == NULL && len > 0)) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid write_file_atomic arguments");
    }
    fci_status_t st = ensure_parent_dir(path, err);
    if (st != FCI_OK) {
        return st;
    }
#if defined(FCI_OS_WINDOWS)
    char wbuf[FCI_MAX_PATH + 8U];
    const char *wpath = fci_path_long(path, wbuf, sizeof(wbuf));
#else
    const char *wpath = path;
#endif

    char tmp_path[FCI_MAX_PATH];
    uint64_t seq = next_tmp_seq();
    uint64_t ts  = fci_now_ns();
    int n = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.%lu.%llu.%llu",
                     wpath, tmp_pid(), (unsigned long long)ts,
                     (unsigned long long)seq);
    if (n < 0 || (size_t)n >= sizeof(tmp_path)) {
        return fci_err_set(err, FCI_ERR_LIMIT, "atomic temp path too long");
    }

    uint32_t file_mode = (mode != 0U) ? mode : 0644U;
    FILE *fp = fci_fopen_exclusive(tmp_path, "wb", file_mode, true);
    if (fp == NULL) {
        return fci_err_set(err, FCI_ERR_IO, "cannot create temp file: %s", tmp_path);
    }

    if (len > 0 && fwrite(data, 1, len, fp) != len) {
        (void)fclose(fp);
        (void)fci_remove_file(tmp_path);
        return fci_err_set(err, FCI_ERR_IO, "write failed: %s", tmp_path);
    }

    if (fclose(fp) != 0) {
        (void)fci_remove_file(tmp_path);
        return fci_err_set(err, FCI_ERR_IO, "close failed: %s", tmp_path);
    }

#if defined(FCI_OS_WINDOWS)
    (void)mode;
    /* Omit MOVEFILE_WRITE_THROUGH: atomic NTFS rename without synchronous flush stall */
    if (!win_move_replace_retry(tmp_path, wpath)) {
        (void)fci_remove_file(tmp_path);
        return fci_err_set(err, FCI_ERR_IO, "atomic rename failed: %s -> %s", tmp_path, path);
    }
#else
    if (rename(tmp_path, path) != 0) {
        (void)unlink(tmp_path);
        return fci_err_set(err, FCI_ERR_IO, "atomic rename failed: %s -> %s (%s)",
                           tmp_path, path, strerror(errno));
    }
#endif
    return FCI_OK;
}

fci_status_t fci_append_file_bounded(const char *path, const void *data, size_t len,
                                     uint64_t max_bytes, fci_err_t *err) {
    if (path == NULL || (data == NULL && len > 0)) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid append_file arguments");
    }
#if defined(FCI_OS_WINDOWS)
    /* FILE_APPEND_DATA without FILE_WRITE_DATA: every WriteFile lands atomically at the end. */
    DWORD access = FILE_APPEND_DATA | (max_bytes > 0ULL ? FILE_READ_ATTRIBUTES : 0U);
    HANDLE h = fci_win_open_file(path, access,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL);
    if (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PATH_NOT_FOUND) {
        fci_status_t st = ensure_parent_dir(path, err);
        if (st != FCI_OK) {
            return st;
        }
        h = fci_win_open_file(path, access,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL);
    }
    if (h == INVALID_HANDLE_VALUE) {
        return fci_err_set(err, FCI_ERR_IO, "cannot open for append: %s", path);
    }
    if (max_bytes > 0ULL) {
        LARGE_INTEGER fsz;
        if (GetFileSizeEx(h, &fsz) && fsz.QuadPart >= 0 &&
            (uint64_t)fsz.QuadPart >= max_bytes) {
            (void)CloseHandle(h);
            (void)fci_remove_file(path);
            h = fci_win_open_file(path, FILE_APPEND_DATA,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL);
            if (h == INVALID_HANDLE_VALUE) {
                return fci_err_set(err, FCI_ERR_IO, "cannot reopen for append: %s", path);
            }
        }
    }
    DWORD written = 0;
    BOOL  ok      = (len == 0U) ? TRUE : WriteFile(h, data, (DWORD)len, &written, NULL);
    (void)CloseHandle(h);
    if (!ok || (size_t)written != len) {
        return fci_err_set(err, FCI_ERR_IO, "append failed: %s", path);
    }
#else
    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    if (fd < 0 && errno == ENOENT) {
        fci_status_t st = ensure_parent_dir(path, err);
        if (st != FCI_OK) {
            return st;
        }
        fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    }
    if (fd < 0) {
        return fci_err_set(err, FCI_ERR_IO, "cannot open for append: %s (%s)", path, strerror(errno));
    }
    if (max_bytes > 0ULL) {
        struct stat st;
        if (fstat(fd, &st) == 0 && st.st_size >= 0 &&
            (uint64_t)st.st_size >= max_bytes) {
            (void)close(fd);
            (void)unlink(path);
            fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
            if (fd < 0) {
                return fci_err_set(err, FCI_ERR_IO, "cannot reopen for append: %s (%s)",
                                   path, strerror(errno));
            }
        }
    }
    const uint8_t *p   = (const uint8_t *)data;
    size_t         off = 0U;
    while (off < len) {
        ssize_t w = write(fd, p + off, len - off);
        if (w < 0) {
            if (errno == EINTR) {
                continue;
            }
            (void)close(fd);
            return fci_err_set(err, FCI_ERR_IO, "append failed: %s (%s)", path, strerror(errno));
        }
        if (w == 0) {
            (void)close(fd);
            return fci_err_set(err, FCI_ERR_IO, "append short write: %s", path);
        }
        off += (size_t)w;
    }
    (void)close(fd);
#endif
    return FCI_OK;
}

fci_status_t fci_append_file(const char *path, const void *data, size_t len, fci_err_t *err) {
    return fci_append_file_bounded(path, data, len, 0ULL, err);
}

bool fci_stderr_is_tty(void) {
#if defined(FCI_OS_WINDOWS)
    return _isatty(_fileno(stderr)) != 0;
#else
    return isatty(STDERR_FILENO) != 0;
#endif
}

#if !defined(FCI_OS_WINDOWS)
static int copy_fd_to_fd(int in_fd, int out_fd) {
#  if defined(FCI_OS_LINUX) && !FCI_IS_FILC && \
      defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 27))
    for (;;) {
        ssize_t n = copy_file_range(in_fd, NULL, out_fd, NULL, 16U * 1024U * 1024U, 0U);
        if (n == 0) {
            return 0;
        }
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EXDEV || errno == ENOSYS || errno == EOPNOTSUPP || errno == EINVAL) {
                break; /* fall through to stack-buffered read/write */
            }
            return -1;
        }
    }
#  endif
    uint8_t buf[65536];
    for (;;) {
        ssize_t r = read(in_fd, buf, sizeof(buf));
        if (r == 0) {
            return 0;
        }
        if (r < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        size_t off = 0;
        while (off < (size_t)r) {
            ssize_t w = write(out_fd, buf + off, (size_t)r - off);
            if (w < 0) {
                if (errno == EINTR) {
                    continue;
                }
                return -1;
            }
            if (w == 0) {
                errno = EIO;
                return -1;
            }
            off += (size_t)w;
        }
    }
}
#endif

#if !defined(FCI_OS_WINDOWS)
static int64_t os_stat_mtime_ns(const struct stat *sb) {
#  if defined(FCI_OS_MACOS) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__)
    return (int64_t)sb->st_mtimespec.tv_sec * 1000000000LL +
           (int64_t)sb->st_mtimespec.tv_nsec;
#  else
    return (int64_t)sb->st_mtim.tv_sec * 1000000000LL +
           (int64_t)sb->st_mtim.tv_nsec;
#  endif
}
#endif

static bool os_hardlink_enabled(void) {
    const char *v = fci_getenv("FASTCI_HARDLINK");
    if (v == NULL || v[0] == '\0') {
        return false;
    }
    return (strcmp(v, "1") == 0 || strcmp(v, "true") == 0 || strcmp(v, "TRUE") == 0);
}

static fci_status_t os_copy_file_impl(const char *src, const char *dst,
                                      bool allow_clone, int64_t *src_mtime_ns_out,
                                      fci_err_t *err) {
    if (src_mtime_ns_out != NULL) {
        *src_mtime_ns_out = 0;
    }
    if (src == NULL || dst == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid copy_file arguments");
    }
#if defined(FCI_OS_WINDOWS)
    (void)allow_clone;
    /* Kernel-assisted copy into temp sibling + atomic rename (zero heap copy, optimistic parent dir) */
    char        wdst_buf[FCI_MAX_PATH + 16U];
    const char *wdst = fci_path_long(dst, wdst_buf, sizeof(wdst_buf));
    char        tmp_path[FCI_MAX_PATH + 64U];
    uint64_t    seq = next_tmp_seq();
    uint64_t    ts  = fci_now_ns();
    int         n   = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.%lu.%llu.%llu",
                               wdst, tmp_pid(), (unsigned long long)ts,
                               (unsigned long long)seq);
    if (n < 0 || (size_t)n >= sizeof(tmp_path)) {
        return fci_err_set(err, FCI_ERR_LIMIT, "atomic copy temp path too long");
    }
    if (!win_copy_file_utf8(src, tmp_path)) {
        DWORD le = GetLastError();
        if (le == ERROR_PATH_NOT_FOUND) {
            DWORD sattr = fci_win_file_attrs(src);
            if (sattr == INVALID_FILE_ATTRIBUTES || (sattr & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                return fci_err_set(err, FCI_ERR_NOTFOUND, "source file missing or directory: %s", src);
            }
            fci_status_t rc = ensure_parent_dir(dst, err);
            if (rc != FCI_OK) {
                return rc;
            }
            if (!win_copy_file_utf8(src, tmp_path)) {
                le = GetLastError();
            } else {
                le = 0U;
            }
        }
        if (le != 0U) {
            if (le == ERROR_ACCESS_DENIED) {
                DWORD sattr = fci_win_file_attrs(src);
                if (sattr != INVALID_FILE_ATTRIBUTES && (sattr & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                    return fci_err_set(err, FCI_ERR_NOTFOUND, "source file missing or directory: %s", src);
                }
            }
            fci_status_t code = (le == ERROR_FILE_NOT_FOUND || le == ERROR_PATH_NOT_FOUND)
                                    ? FCI_ERR_NOTFOUND
                                    : FCI_ERR_IO;
            return fci_err_set(err, code, "CopyFile failed: %s -> %s (err=%lu)",
                               src, dst, (unsigned long)le);
        }
    }
    if (win_move_replace_retry(tmp_path, wdst)) {
        return FCI_OK;
    }
    DWORD rn_le = GetLastError();
    (void)fci_remove_file(tmp_path);
    return fci_err_set(err, FCI_ERR_IO, "atomic rename failed: %s -> %s (err=%lu)",
                       src, dst, (unsigned long)rn_le);
#else
    char     tmp_path[FCI_MAX_PATH + 64U];
    uint64_t seq = next_tmp_seq();
    uint64_t ts  = fci_now_ns();
    int      n   = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.%lu.%llu.%llu",
                            dst, tmp_pid(), (unsigned long long)ts,
                            (unsigned long long)seq);
    if (n < 0 || (size_t)n >= sizeof(tmp_path)) {
        return fci_err_set(err, FCI_ERR_LIMIT, "atomic copy temp path too long");
    }
#  if defined(FCI_OS_MACOS)
    if (allow_clone) {
        struct stat msb;
        if (stat(src, &msb) != 0 || S_ISDIR(msb.st_mode)) {
            return fci_err_set(err, FCI_ERR_NOTFOUND, "source file missing or directory: %s", src);
        }
        int cr = clonefile(src, tmp_path, 0U);
        if (cr != 0 && errno == ENOENT) {
            fci_status_t rc = ensure_parent_dir(dst, err);
            if (rc != FCI_OK) {
                return rc;
            }
            cr = clonefile(src, tmp_path, 0U);
        }
        if (cr == 0) {
            if (rename(tmp_path, dst) == 0) {
                if (src_mtime_ns_out != NULL) {
                    *src_mtime_ns_out = os_stat_mtime_ns(&msb);
                }
                return FCI_OK;
            }
            (void)unlink(tmp_path);
        }
    }
#  else
    (void)allow_clone;
#  endif
    int in_fd = open(src, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (in_fd < 0) {
        return fci_err_set(err, FCI_ERR_NOTFOUND, "cannot open source file: %s", src);
    }
    struct stat sb;
    if (fstat(in_fd, &sb) != 0 || S_ISDIR(sb.st_mode)) {
        (void)close(in_fd);
        return fci_err_set(err, FCI_ERR_NOTFOUND, "source file missing or directory: %s", src);
    }
    if (!S_ISREG(sb.st_mode)) {
        (void)close(in_fd);
        return fci_err_set(err, FCI_ERR_INVAL, "source is not a regular file: %s", src);
    }
    mode_t fmode  = ((sb.st_mode & 0777U) != 0U) ? (mode_t)(sb.st_mode & 0777U) : (mode_t)0644U;
    int    out_fd = open(tmp_path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, fmode);
    if (out_fd < 0 && errno == ENOENT) {
        fci_status_t rc = ensure_parent_dir(dst, err);
        if (rc != FCI_OK) {
            (void)close(in_fd);
            return rc;
        }
        out_fd = open(tmp_path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, fmode);
    }
    if (out_fd < 0) {
        int oe = errno;
        (void)close(in_fd);
        return fci_err_set(err, FCI_ERR_IO, "cannot create temp copy file: %s (%s)",
                           tmp_path, strerror(oe));
    }
    int cp_rc = -1;
#  if defined(FCI_OS_LINUX) && !FCI_IS_FILC && defined(FICLONE)
    if (allow_clone && ioctl(out_fd, FICLONE, in_fd) == 0) {
        cp_rc = 0;
    }
#  endif
    if (cp_rc != 0) {
        cp_rc = copy_fd_to_fd(in_fd, out_fd);
    }
    int cp_er = errno;
    if (cp_rc == 0) {
        (void)fchmod(out_fd, fmode);
    }
    int cl_rc = close(out_fd);
    int cl_er = errno;
    (void)close(in_fd);
    if (cp_rc != 0 || cl_rc != 0) {
        (void)unlink(tmp_path);
        return fci_err_set(err, FCI_ERR_IO, "copy failed: %s -> %s (%s)",
                           src, dst, strerror(cp_rc != 0 ? cp_er : cl_er));
    }
    if (rename(tmp_path, dst) != 0) {
        int rn_er = errno;
        (void)unlink(tmp_path);
        return fci_err_set(err, FCI_ERR_IO, "atomic rename failed: %s -> %s (%s)",
                           tmp_path, dst, strerror(rn_er));
    }
    if (src_mtime_ns_out != NULL) {
        *src_mtime_ns_out = os_stat_mtime_ns(&sb);
    }
    return FCI_OK;
#endif
}

fci_status_t fci_copy_file(const char *src, const char *dst, fci_err_t *err) {
    return os_copy_file_impl(src, dst, false, NULL, err);
}

fci_status_t fci_copy_file_cow(const char *src, const char *dst, fci_err_t *err) {
    return os_copy_file_impl(src, dst, true, NULL, err);
}

fci_status_t fci_restore_file_meta(const char *src, const char *dst,
                                   int64_t *src_mtime_ns_out, fci_err_t *err) {
    if (src_mtime_ns_out != NULL) {
        *src_mtime_ns_out = 0;
    }
    if (os_hardlink_enabled()) {
        return fci_link_or_copy_file(src, dst, err);
    }
    return os_copy_file_impl(src, dst, true, src_mtime_ns_out, err);
}

fci_status_t fci_restore_file(const char *src, const char *dst, fci_err_t *err) {
    return fci_restore_file_meta(src, dst, NULL, err);
}

static bool os_same_file(const char *a, const char *b) {
    if (a == NULL || b == NULL) {
        return false;
    }
#if defined(FCI_OS_WINDOWS)
    HANDLE ha = fci_win_open_file(a, FILE_READ_ATTRIBUTES,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  OPEN_EXISTING, 0);
    if (ha == INVALID_HANDLE_VALUE) {
        return false;
    }
    HANDLE hb = fci_win_open_file(b, FILE_READ_ATTRIBUTES,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  OPEN_EXISTING, 0);
    if (hb == INVALID_HANDLE_VALUE) {
        CloseHandle(ha);
        return false;
    }
    BY_HANDLE_FILE_INFORMATION ia, ib;
    bool same = GetFileInformationByHandle(ha, &ia) &&
                GetFileInformationByHandle(hb, &ib) &&
                ia.dwVolumeSerialNumber == ib.dwVolumeSerialNumber &&
                ia.nFileIndexHigh == ib.nFileIndexHigh &&
                ia.nFileIndexLow == ib.nFileIndexLow;
    CloseHandle(hb);
    CloseHandle(ha);
    return same;
#else
    struct stat sa, sb;
    return stat(a, &sa) == 0 && stat(b, &sb) == 0 &&
           sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
#endif
}

fci_status_t fci_link_or_copy_file(const char *src, const char *dst, fci_err_t *err) {
    if (src == NULL || dst == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid link_or_copy arguments");
    }
    if (!fci_is_regular_file(src)) {
        return fci_err_set(err, FCI_ERR_NOTFOUND, "source file not found: %s", src);
    }
    if (os_same_file(src, dst)) {
        return FCI_OK;
    }
    char     tmp_path[FCI_MAX_PATH + 64U];
    uint64_t seq = next_tmp_seq();
    uint64_t ts  = fci_now_ns();
#if defined(FCI_OS_WINDOWS)
    char wdst_buf[FCI_MAX_PATH + 16U];
    const char *wdst = fci_path_long(dst, wdst_buf, sizeof(wdst_buf));
    int n = snprintf(tmp_path, sizeof(tmp_path), "%s.lnk.%lu.%llu.%llu",
                     wdst, tmp_pid(), (unsigned long long)ts,
                     (unsigned long long)seq);
    if (n > 0 && (size_t)n < sizeof(tmp_path)) {
        bool linked = win_create_hardlink_utf8(tmp_path, src);
        if (!linked && GetLastError() == ERROR_PATH_NOT_FOUND) {
            fci_status_t rc = ensure_parent_dir(dst, err);
            if (rc != FCI_OK) {
                return rc;
            }
            linked = win_create_hardlink_utf8(tmp_path, src);
        }
        if (linked) {
            if (win_move_replace_retry(tmp_path, wdst)) {
                return FCI_OK;
            }
            (void)fci_remove_file(tmp_path);
        }
    }
#else
    int n = snprintf(tmp_path, sizeof(tmp_path), "%s.lnk.%lu.%llu.%llu",
                     dst, tmp_pid(), (unsigned long long)ts,
                     (unsigned long long)seq);
    if (n > 0 && (size_t)n < sizeof(tmp_path)) {
        int lr = link(src, tmp_path);
        if (lr != 0 && errno == ENOENT) {
            fci_status_t rc = ensure_parent_dir(dst, err);
            if (rc != FCI_OK) {
                return rc;
            }
            lr = link(src, tmp_path);
        }
        if (lr == 0) {
            if (rename(tmp_path, dst) == 0) {
                return FCI_OK;
            }
            (void)unlink(tmp_path);
        }
    }
#endif
    return fci_copy_file(src, dst, err);
}

fci_status_t fci_move_file(const char *src, const char *dst, fci_err_t *err) {
    if (src == NULL || dst == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid move_file arguments");
    }
    fci_status_t rc = ensure_parent_dir(dst, err);
    if (rc != FCI_OK) {
        return rc;
    }
#if defined(FCI_OS_WINDOWS)
    if (win_move_replace_retry(src, dst)) {
        return FCI_OK;
    }
#else
    if (rename(src, dst) == 0) {
        return FCI_OK;
    }
#endif
    rc = fci_copy_file(src, dst, err);
    if (rc == FCI_OK) {
        (void)fci_remove_file(src);
    }
    return rc;
}

fci_status_t fci_remove_file(const char *path) {
    if (path == NULL) {
        return FCI_ERR_INVAL;
    }
#if defined(FCI_OS_WINDOWS)
    return win_delete_file_retry(path) ? FCI_OK : FCI_ERR_IO;
#else
    if (remove(path) == 0 || errno == ENOENT) {
        return FCI_OK;
    }
    return FCI_ERR_IO;
#endif
}

#if defined(FCI_OS_WINDOWS)
static fci_status_t win_remove_tree_wide(const wchar_t *wpath, const char *display,
                                         unsigned depth, fci_err_t *err) {
    if (depth > 256U) {
        return fci_err_set(err, FCI_ERR_LIMIT, "remove directory nesting depth exceeded");
    }
    DWORD attrs = GetFileAttributesW(wpath);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        return FCI_OK;
    }
    if ((attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        bool ok = ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0)
                  ? win_remove_dir_retry_w(wpath)
                  : win_delete_file_retry_w(wpath);
        return ok ? FCI_OK
                  : fci_err_set(err, FCI_ERR_IO,
                                "remove reparse point failed: %s", display);
    }
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        return win_delete_file_retry_w(wpath)
                   ? FCI_OK
                   : fci_err_set(err, FCI_ERR_IO, "remove failed: %s", display);
    }

    size_t wlen = wcslen(wpath);
    fci_win_wstr_t wpat;
    if (!win_wstr_dir_suffix(wpath, L"\\*", &wpat)) {
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory removing tree");
    }
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wpat.ptr, &fd);
    fci_win_wstr_free(&wpat);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
                continue;
            }
            size_t nlen = wcslen(fd.cFileName);
            bool need_sep = (wlen > 0U && wpath[wlen - 1U] != L'\\');
            if (wlen > SIZE_MAX - nlen - 2U) {
                FindClose(h);
                return fci_err_set(err, FCI_ERR_NOMEM, "remove path too long");
            }
            fci_win_wstr_t child;
            if (!fci_win_wstr_alloc(&child,
                                    wlen + (need_sep ? 1U : 0U) + nlen + 1U)) {
                FindClose(h);
                return fci_err_set(err, FCI_ERR_NOMEM, "out of memory removing tree");
            }
            memcpy(child.ptr, wpath, wlen * sizeof(wchar_t));
            size_t pos = wlen;
            if (need_sep) {
                child.ptr[pos++] = L'\\';
            }
            memcpy(child.ptr + pos, fd.cFileName, (nlen + 1U) * sizeof(wchar_t));
            fci_status_t rc = win_remove_tree_wide(child.ptr, display, depth + 1U, err);
            fci_win_wstr_free(&child);
            if (rc != FCI_OK) {
                FindClose(h);
                return rc;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!win_remove_dir_retry_w(wpath)) {
        return fci_err_set(err, FCI_ERR_IO, "rmdir failed: %s", display);
    }
    return FCI_OK;
}
#else
/* Remove `name` relative to `parent_fd` without following symlinks at any
 * step. All operations stay anchored to opened directory descriptors so a
 * concurrent replacement with a symlink or file cannot redirect deletion
 * outside the tree (CodeQL cpp/toctou-race-condition). */
static fci_status_t posix_remove_tree_at(int parent_fd, const char *name,
                                         const char *display, unsigned depth,
                                         fci_err_t *err) {
    if (depth > 256U) {
        return fci_err_set(err, FCI_ERR_LIMIT, "remove directory nesting depth exceeded");
    }
    int flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC;
#ifdef O_NOFOLLOW
    flags |= O_NOFOLLOW;
#endif
    for (unsigned attempt = 0U; attempt < 4U; ++attempt) {
        int fd = openat(parent_fd, name, flags);
        if (fd < 0) {
            int e = errno;
            if (e == ENOENT) {
                return FCI_OK;
            }
            if (e == ELOOP || e == ENOTDIR) {
                /* Regular file, FIFO, socket or symlink: unlink the entry
                 * itself (never its target). If a concurrent replacement
                 * turned it into a directory, retry with the directory path. */
                if (unlinkat(parent_fd, name, 0) == 0) {
                    return FCI_OK;
                }
                int ue = errno;
                if (ue == ENOENT) {
                    return FCI_OK;
                }
                if (ue == EISDIR || ue == EPERM) {
                    continue;
                }
                return fci_err_set(err, FCI_ERR_IO, "unlink failed: %s (%s)",
                                   display, strerror(ue));
            }
            return fci_err_set(err, FCI_ERR_IO, "opendir failed: %s (%s)",
                               display, strerror(e));
        }

        DIR *d = fdopendir(fd);
        if (d == NULL) {
            int e = errno;
            (void)close(fd);
            return fci_err_set(err, FCI_ERR_IO, "fdopendir failed: %s (%s)",
                               display, strerror(e));
        }
        int dir_fd = dirfd(d);
        fci_status_t rc = FCI_OK;
        for (;;) {
            errno = 0;
            struct dirent *de = readdir(d);
            if (de == NULL) {
                if (errno != 0) {
                    int re = errno;
                    rc = fci_err_set(err, FCI_ERR_IO, "readdir failed: %s (%s)",
                                     display, strerror(re));
                }
                break;
            }
            if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
                continue;
            }
            char child[FCI_MAX_PATH];
            (void)snprintf(child, sizeof(child), "%s/%s", display, de->d_name);
            rc = posix_remove_tree_at(dir_fd, de->d_name, child, depth + 1U, err);
            if (rc != FCI_OK) {
                break;
            }
        }
        (void)closedir(d);
        if (rc != FCI_OK) {
            return rc;
        }
        if (unlinkat(parent_fd, name, AT_REMOVEDIR) != 0) {
            int ue = errno;
            if (ue == ENOENT) {
                return FCI_OK;
            }
            return fci_err_set(err, FCI_ERR_IO, "rmdir failed: %s (%s)",
                               display, strerror(ue));
        }
        return FCI_OK;
    }
    return fci_err_set(err, FCI_ERR_IO, "remove failed: %s changed during removal", display);
}
#endif

fci_status_t fci_remove_tree(const char *path, fci_err_t *err) {
    if (path == NULL || path[0] == '\0') {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid remove_tree path");
    }

#if defined(FCI_OS_WINDOWS)
    fci_win_wstr_t wp;
    if (!fci_win_wpath_from_utf8(path, &wp)) {
        return fci_err_set(err, FCI_ERR_IO, "remove invalid path failed: %s", path);
    }
    fci_status_t rc = win_remove_tree_wide(wp.ptr, path, 0U, err);
    fci_win_wstr_free(&wp);
    return rc;
#else
    return posix_remove_tree_at(AT_FDCWD, path, path, 0U, err);
#endif
}

/* ============================================================================
 * String List & Deterministic Directory Walker
 * ============================================================================ */

void fci_str_list_free(fci_str_list_t *list) {
    if (list == NULL) {
        return;
    }
    for (size_t i = 0; i < list->count; ++i) {
        free(list->paths[i]);
    }
    free(list->paths);
    list->paths = NULL;
    list->count = 0;
    list->cap   = 0;
}

fci_status_t fci_str_list_push(fci_str_list_t *list, const char *s) {
    if (list == NULL || s == NULL) {
        return FCI_ERR_INVAL;
    }
    if (list->count == list->cap) {
        size_t new_cap = (list->cap == 0) ? 32U : (list->cap * 2U);
        size_t bytes   = 0;
        if (fci_mul_overflow_sz(new_cap, sizeof(char *), &bytes)) {
            return FCI_ERR_OVERFLOW;
        }
        char **np = (char **)realloc(list->paths, bytes);
        if (np == NULL) {
            return FCI_ERR_NOMEM;
        }
        list->paths = np;
        list->cap   = new_cap;
    }
    size_t len = strlen(s);
    char  *dup = (char *)malloc(len + 1U);
    if (dup == NULL) {
        return FCI_ERR_NOMEM;
    }
    memcpy(dup, s, len + 1U);
    list->paths[list->count++] = dup;
    return FCI_OK;
}

static int cmp_cstr_ptr(const void *a, const void *b) {
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    return strcmp(sa, sb);
}

void fci_str_list_sort(fci_str_list_t *list) {
    if (list != NULL && list->count > 1U) {
        qsort(list->paths, list->count, sizeof(char *), cmp_cstr_ptr);
    }
}

typedef struct {
    uint64_t dev;
    uint64_t ino_hi;
    uint64_t ino_lo;
    bool     valid;
} walk_dir_id_t;

static bool walk_dir_id_eq(const walk_dir_id_t *a, const walk_dir_id_t *b) {
    return a->valid && b->valid &&
           a->dev == b->dev && a->ino_hi == b->ino_hi && a->ino_lo == b->ino_lo;
}

static bool walk_has_ancestor(const walk_dir_id_t *ancestors, uint32_t count,
                              const walk_dir_id_t *cand) {
    if (!cand->valid) return false;
    for (uint32_t i = 0; i < count; ++i) {
        if (walk_dir_id_eq(&ancestors[i], cand)) {
            return true;
        }
    }
    return false;
}

#if defined(FCI_OS_WINDOWS)
static bool walk_get_dir_id(const char *path, walk_dir_id_t *out) {
    memset(out, 0, sizeof(*out));
    HANDLE h = fci_win_open_file(path, 0,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    BY_HANDLE_FILE_INFORMATION bhfi;
    bool ok = GetFileInformationByHandle(h, &bhfi) != 0;
    CloseHandle(h);
    if (!ok) {
        return false;
    }
    out->dev    = (uint64_t)bhfi.dwVolumeSerialNumber;
    out->ino_hi = (uint64_t)bhfi.nFileIndexHigh;
    out->ino_lo = (uint64_t)bhfi.nFileIndexLow;
    out->valid  = true;
    return true;
}
#endif

/* Well-known build/cache directories never contain hand-written inputs. Walking
 * them is expensive, and Rust's target directory (especially its incremental
 * subfolder) changes on every build, which would also make DAG input keys
 * unstable. Explicitly walking such a directory as the scan root still works;
 * only children of a walked tree are skipped. FASTCI_WALK_CACHE_DIRS=1 opts the
 * old behavior back in. */
static bool walk_skip_build_dir(const char *name) {
    if (strcmp(name, ".git") == 0 || strcmp(name, ".fastci") == 0) {
        return true;
    }
    const char *include = fci_getenv("FASTCI_WALK_CACHE_DIRS");
    if (include != NULL && strcmp(include, "1") == 0) {
        return false;
    }
    static const char *const k_cache_dirs[] = {
        "target", "node_modules", "__pycache__", ".venv", ".tox",
        ".pytest_cache", ".mypy_cache", ".ruff_cache", ".gradle",
        ".next", ".nuxt", ".svelte-kit", ".turbo", ".parcel-cache", ".cache"
    };
    for (size_t i = 0U; i < sizeof(k_cache_dirs) / sizeof(k_cache_dirs[0]); ++i) {
        if (strcmp(name, k_cache_dirs[i]) == 0) {
            return true;
        }
    }
    return false;
}

/* Per-depth path scratch kept on the heap so deeply nested trees do not
 * exhaust small Windows/MinGW thread stacks (~1 MiB). */
typedef struct {
    char full[FCI_MAX_PATH];
    char full_w[FCI_MAX_PATH + 8U];
    char next_rel[FCI_MAX_PATH];
    char next_full[FCI_MAX_PATH];
} walk_frame_t;

static fci_status_t walk_rec(const char *root, const char *rel, bool skip_vcs,
                             bool follow_links, bool strict, uint32_t depth,
                             walk_dir_id_t *ancestors, walk_frame_t *frames,
                             fci_str_list_t *out, bool *link_found, fci_err_t *err) {
    if (depth > 64U) {
        return fci_err_set(err, FCI_ERR_LIMIT, "directory nesting depth exceeded");
    }
    walk_frame_t *fr = &frames[depth];
    char         *full = fr->full;
    if (rel[0] == '\0') {
        (void)snprintf(full, FCI_MAX_PATH, "%s", root);
    } else if (fci_path_join(full, FCI_MAX_PATH, root, rel) != FCI_OK) {
        return fci_err_set(err, FCI_ERR_LIMIT, "walk path too long");
    }
    char       *full_w   = fr->full_w;
    const char *full_use = fci_path_long(full, full_w, FCI_MAX_PATH + 8U);

#if defined(FCI_OS_WINDOWS)
    fci_win_wstr_t wdir;
    if (!fci_win_wpath_from_utf8(full_use, &wdir)) {
        if (strict) {
            return fci_err_set(err, FCI_ERR_IO,
                               "cannot convert walk path to UTF-16: %s", full);
        }
        return FCI_OK;
    }
    fci_win_wstr_t wpat;
    if (!win_wstr_dir_suffix(wdir.ptr, L"\\*", &wpat)) {
        fci_win_wstr_free(&wdir);
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory walking directory");
    }
    fci_win_wstr_free(&wdir);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wpat.ptr, &fd);
    DWORD  first_err = (h == INVALID_HANDLE_VALUE) ? GetLastError() : ERROR_SUCCESS;
    fci_win_wstr_free(&wpat);
    if (h == INVALID_HANDLE_VALUE) {
        if (!strict) {
            return FCI_OK;
        }
        bool vanished = (first_err == ERROR_FILE_NOT_FOUND ||
                         first_err == ERROR_PATH_NOT_FOUND);
#ifdef ERROR_DIRECTORY
        vanished = vanished || first_err == ERROR_DIRECTORY;
#endif
        if (vanished) {
            if (rel[0] == '\0') {
                return fci_err_set(err, FCI_ERR_NOTFOUND, "path not found: %s", root);
            }
            return FCI_OK; /* raced disappearance */
        }
        return fci_err_set(err, FCI_ERR_IO,
                           "cannot enumerate directory (error %lu): %s",
                           (unsigned long)first_err, full);
    }
    do {
        char *name = fci_win_wide_to_utf8(fd.cFileName);
        if (name == NULL) {
            FindClose(h);
            return fci_err_set(err, FCI_ERR_NOMEM,
                               "out of memory converting directory entry");
        }
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
            free(name);
            continue;
        }
        if (skip_vcs && walk_skip_build_dir(name)) {
            free(name);
            continue;
        }
        bool is_reparse = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        if (is_reparse && !follow_links) {
            if (link_found != NULL) {
                *link_found = true;
                free(name);
                FindClose(h);
                return FCI_OK;
            }
            free(name);
            continue;
        }
        char *next_rel = fr->next_rel;
        if (fci_path_join(next_rel, FCI_MAX_PATH, rel, name) != FCI_OK) {
            free(name);
            FindClose(h);
            return fci_err_set(err, FCI_ERR_LIMIT, "walk rel path too long");
        }
        bool          entry_is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        walk_dir_id_t child_id;
        memset(&child_id, 0, sizeof(child_id));

        if (follow_links && (is_reparse || entry_is_dir)) {
            char *next_full = fr->next_full;
            if (fci_path_join(next_full, FCI_MAX_PATH, full, name) != FCI_OK) {
                free(name);
                FindClose(h);
                return fci_err_set(err, FCI_ERR_LIMIT, "walk path too long");
            }
            free(name);
            name = NULL;
            HANDLE th = fci_win_open_file(next_full, 0,
                                          FILE_SHARE_READ | FILE_SHARE_WRITE |
                                              FILE_SHARE_DELETE,
                                          OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS);
            if (th == INVALID_HANDLE_VALUE) {
                DWORD gle = GetLastError();
#  ifdef ERROR_CANT_RESOLVE_FILENAME
                if (gle == ERROR_CANT_RESOLVE_FILENAME) {
                    FindClose(h);
                    return fci_err_set(err, FCI_ERR_LIMIT,
                                       "symlink/junction cycle detected: %s", next_full);
                }
#  endif
                if (is_reparse) {
                    if (!strict ||
                        gle == ERROR_FILE_NOT_FOUND || gle == ERROR_PATH_NOT_FOUND) {
                        continue; /* dangling symlink/junction or raced vanish */
                    }
                    FindClose(h);
                    return fci_err_set(err, FCI_ERR_IO,
                                       "cannot resolve symlink/junction (error %lu): %s",
                                       (unsigned long)gle, next_full);
                }
            } else {
                BY_HANDLE_FILE_INFORMATION bhfi;
                if (GetFileInformationByHandle(th, &bhfi)) {
                    entry_is_dir    = (bhfi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                    child_id.dev    = (uint64_t)bhfi.dwVolumeSerialNumber;
                    child_id.ino_hi = (uint64_t)bhfi.nFileIndexHigh;
                    child_id.ino_lo = (uint64_t)bhfi.nFileIndexLow;
                    child_id.valid  = true;
                } else if (strict) {
                    DWORD gle = GetLastError();
                    CloseHandle(th);
                    if (gle == ERROR_FILE_NOT_FOUND || gle == ERROR_PATH_NOT_FOUND) {
                        continue; /* raced disappearance */
                    }
                    FindClose(h);
                    return fci_err_set(err, FCI_ERR_IO,
                                       "cannot stat path (error %lu): %s",
                                       (unsigned long)gle, next_full);
                }
                CloseHandle(th);
            }
        } else {
            free(name);
            name = NULL;
        }

        if (entry_is_dir) {
            if (follow_links) {
                if (walk_has_ancestor(ancestors, depth + 1U, &child_id)) {
                    FindClose(h);
                    return fci_err_set(err, FCI_ERR_LIMIT,
                                       "directory junction/symlink cycle detected: %s", next_rel);
                }
                ancestors[depth + 1U] = child_id;
            }
            fci_status_t rc = walk_rec(root, next_rel, skip_vcs, follow_links, strict,
                                       depth + 1U, ancestors, frames, out, link_found, err);
            if (rc != FCI_OK) {
                FindClose(h);
                return rc;
            }
        } else if (out != NULL) {
            fci_status_t rc = fci_str_list_push(out, next_rel);
            if (rc != FCI_OK) {
                FindClose(h);
                return fci_err_set(err, rc, "out of memory walking directory");
            }
        }
    } while (FindNextFileW(h, &fd));
    if (strict) {
        DWORD next_err = GetLastError();
        if (next_err != ERROR_NO_MORE_FILES) {
            FindClose(h);
            return fci_err_set(err, FCI_ERR_IO,
                               "directory enumeration failed (error %lu): %s",
                               (unsigned long)next_err, full);
        }
    }
    FindClose(h);
#else
    errno = 0;
    DIR *d = opendir(full_use);
    if (d == NULL) {
        int e = errno;
        if (!strict) {
            return FCI_OK;
        }
        if (e == ENOENT || e == ENOTDIR) {
            if (rel[0] == '\0') {
                return fci_err_set(err, FCI_ERR_NOTFOUND, "path not found: %s", root);
            }
            return FCI_OK; /* raced disappearance */
        }
        return fci_err_set(err, FCI_ERR_IO, "opendir failed: %s (%s)",
                           full_use, strerror(e));
    }
    struct dirent *de;
    for (;;) {
        errno = 0;
        de = readdir(d);
        if (de == NULL) {
            if (strict && errno != 0) {
                int e = errno;
                closedir(d);
                return fci_err_set(err, FCI_ERR_IO, "readdir failed: %s (%s)",
                                   full_use, strerror(e));
            }
            break;
        }
        const char *name = de->d_name;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
            continue;
        }
        if (skip_vcs && walk_skip_build_dir(name)) {
            continue;
        }
        char *next_rel  = fr->next_rel;
        char *next_full = fr->next_full;
        if (fci_path_join(next_rel, FCI_MAX_PATH, rel, name) != FCI_OK ||
            fci_path_join(next_full, FCI_MAX_PATH, full, name) != FCI_OK) {
            closedir(d);
            return fci_err_set(err, FCI_ERR_LIMIT, "walk path too long");
        }
        if (follow_links) {
            struct stat tst;
            if (stat(next_full, &tst) != 0) {
                int e = errno;
                if (e == ELOOP) {
                    closedir(d);
                    return fci_err_set(err, FCI_ERR_LIMIT,
                                       "symlink cycle detected: %s", next_full);
                }
                if (!strict || e == ENOENT || e == ENOTDIR) {
                    continue; /* dangling symlink or vanished entry */
                }
                closedir(d);
                return fci_err_set(err, FCI_ERR_IO, "stat failed: %s (%s)",
                                   next_full, strerror(e));
            }
            if (S_ISDIR(tst.st_mode)) {
                walk_dir_id_t child_id;
                child_id.dev    = (uint64_t)tst.st_dev;
                child_id.ino_hi = 0ULL;
                child_id.ino_lo = (uint64_t)tst.st_ino;
                child_id.valid  = true;
                if (walk_has_ancestor(ancestors, depth + 1U, &child_id)) {
                    closedir(d);
                    return fci_err_set(err, FCI_ERR_LIMIT,
                                       "symlink directory cycle detected: %s", next_full);
                }
                ancestors[depth + 1U] = child_id;
                fci_status_t rc = walk_rec(root, next_rel, skip_vcs, true, strict,
                                           depth + 1U, ancestors, frames, out, link_found,
                                           err);
                if (rc != FCI_OK) {
                    closedir(d);
                    return rc;
                }
            } else if (S_ISREG(tst.st_mode) && out != NULL) {
                fci_status_t rc = fci_str_list_push(out, next_rel);
                if (rc != FCI_OK) {
                    closedir(d);
                    return fci_err_set(err, rc, "out of memory walking directory");
                }
            }
        } else {
            struct stat lsb;
            if (lstat(next_full, &lsb) != 0) {
                int e = errno;
                if (!strict || e == ENOENT || e == ENOTDIR) {
                    continue;
                }
                closedir(d);
                return fci_err_set(err, FCI_ERR_IO, "lstat failed: %s (%s)",
                                   next_full, strerror(e));
            }
            if (S_ISLNK(lsb.st_mode)) {
                if (link_found != NULL) {
                    *link_found = true;
                    closedir(d);
                    return FCI_OK;
                }
                continue;
            }
            if (S_ISDIR(lsb.st_mode)) {
                fci_status_t rc = walk_rec(root, next_rel, skip_vcs, false, strict,
                                           depth + 1U, ancestors, frames, out, link_found,
                                           err);
                if (rc != FCI_OK) {
                    closedir(d);
                    return rc;
                }
            } else if (S_ISREG(lsb.st_mode) && out != NULL) {
                fci_status_t rc = fci_str_list_push(out, next_rel);
                if (rc != FCI_OK) {
                    closedir(d);
                    return fci_err_set(err, rc, "out of memory walking directory");
                }
            }
        }
    }
    closedir(d);
#endif
    return FCI_OK;
}

#if defined(FCI_OS_WINDOWS)
static fci_status_t walk_check_root(const char *root, bool strict, bool *is_dir_out,
                                    fci_err_t *err) {
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!fci_win_file_attrs_ex(root, &fad)) {
        DWORD gle = GetLastError();
        bool vanished = (gle == ERROR_FILE_NOT_FOUND ||
                         gle == ERROR_PATH_NOT_FOUND);
#ifdef ERROR_DIRECTORY
        vanished = vanished || gle == ERROR_DIRECTORY;
#endif
        if (strict && !vanished) {
            return fci_err_set(err, FCI_ERR_IO,
                               "cannot stat path (error %lu): %s",
                               (unsigned long)gle, root);
        }
        return fci_err_set(err, FCI_ERR_NOTFOUND, "path not found: %s", root);
    }
    bool is_dir     = (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    bool is_reparse = (fad.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    if (is_reparse) {
        HANDLE th = fci_win_open_file(root, 0,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE |
                                          FILE_SHARE_DELETE,
                                      OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS);
        if (th == INVALID_HANDLE_VALUE) {
            DWORD gle = GetLastError();
#  ifdef ERROR_CANT_RESOLVE_FILENAME
            if (gle == ERROR_CANT_RESOLVE_FILENAME) {
                if (strict) {
                    return fci_err_set(err, FCI_ERR_LIMIT,
                                       "symlink/junction cycle detected: %s", root);
                }
            } else
#  endif
            if (strict && gle != ERROR_FILE_NOT_FOUND && gle != ERROR_PATH_NOT_FOUND) {
                return fci_err_set(err, FCI_ERR_IO,
                                   "cannot resolve path (error %lu): %s",
                                   (unsigned long)gle, root);
            }
        } else {
            BY_HANDLE_FILE_INFORMATION bhfi;
            BOOL ok  = GetFileInformationByHandle(th, &bhfi);
            DWORD gle = ok ? 0UL : GetLastError();
            CloseHandle(th);
            if (ok) {
                is_dir = (bhfi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            } else if (strict) {
                if (gle == ERROR_FILE_NOT_FOUND || gle == ERROR_PATH_NOT_FOUND) {
                    return fci_err_set(err, FCI_ERR_NOTFOUND, "path not found: %s", root);
                }
                return fci_err_set(err, FCI_ERR_IO,
                                   "cannot stat path (error %lu): %s",
                                   (unsigned long)gle, root);
            }
        }
    }
    *is_dir_out = is_dir;
    return FCI_OK;
}
#else
static fci_status_t walk_check_root(const char *root, bool strict, bool *is_dir_out,
                                    struct stat *eff_out, fci_err_t *err) {
    struct stat lst;
    if (lstat(root, &lst) != 0) {
        int e = errno;
        if (strict && e != ENOENT && e != ENOTDIR) {
            return fci_err_set(err, FCI_ERR_IO, "cannot stat path: %s (%s)",
                               root, strerror(e));
        }
        return fci_err_set(err, FCI_ERR_NOTFOUND, "path not found: %s", root);
    }
    struct stat eff = lst;
    if (S_ISLNK(lst.st_mode)) {
        struct stat target;
        if (stat(root, &target) == 0) {
            eff = target;
        } else {
            int e = errno;
            if (strict) {
                if (e == ELOOP) {
                    return fci_err_set(err, FCI_ERR_LIMIT,
                                       "symlink cycle detected: %s", root);
                }
                if (e != ENOENT && e != ENOTDIR) {
                    return fci_err_set(err, FCI_ERR_IO, "cannot stat path: %s (%s)",
                                       root, strerror(e));
                }
            }
        }
    }
    if (eff_out != NULL) *eff_out = eff;
    *is_dir_out = S_ISDIR(eff.st_mode);
    return FCI_OK;
}
#endif

static fci_status_t walk_files_impl(const char *root, bool skip_vcs, bool follow_links,
                                    bool strict, fci_str_list_t *out, fci_err_t *err) {
    if (root == NULL || out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid walk_files arguments");
    }
#if defined(FCI_OS_WINDOWS)
    char wbuf[FCI_MAX_PATH + 8U];
    root = fci_path_long(root, wbuf, sizeof(wbuf));
    bool is_dir = false;
    fci_status_t rc = walk_check_root(root, strict, &is_dir, err);
#else
    bool         is_dir = false;
    struct stat  root_eff;
    memset(&root_eff, 0, sizeof(root_eff));
    fci_status_t rc = walk_check_root(root, strict, &is_dir, &root_eff, err);
#endif
    if (rc != FCI_OK) {
        return rc;
    }
    if (!is_dir) {
        rc = fci_str_list_push(out, "");
        return (rc == FCI_OK) ? FCI_OK : fci_err_set(err, rc, "out of memory");
    }
    walk_dir_id_t ancestors[66];
    memset(ancestors, 0, sizeof(ancestors));
    if (follow_links) {
#if defined(FCI_OS_WINDOWS)
        (void)walk_get_dir_id(root, &ancestors[0]);
#else
        if (S_ISDIR(root_eff.st_mode)) {
            ancestors[0].dev    = (uint64_t)root_eff.st_dev;
            ancestors[0].ino_hi = 0ULL;
            ancestors[0].ino_lo = (uint64_t)root_eff.st_ino;
            ancestors[0].valid  = true;
        }
#endif
    }
    walk_frame_t *frames = (walk_frame_t *)malloc(sizeof(*frames) * 66U);
    if (frames == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory walking directory");
    }
    rc = walk_rec(root, "", skip_vcs, follow_links, strict, 0, ancestors, frames, out,
                  NULL, err);
    free(frames);
    if (rc == FCI_OK) {
        fci_str_list_sort(out);
    }
    return rc;
}

fci_status_t fci_path_tree_has_link(const char *root, bool *out_has_link, fci_err_t *err) {
    if (root == NULL || out_has_link == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid path_tree_has_link arguments");
    }
    *out_has_link = false;
    fci_stat_t st;
    if (fci_stat(root, &st) != FCI_OK) {
        return fci_err_set(err, FCI_ERR_IO, "cannot stat path: %s", root);
    }
    if (!st.exists) {
        return fci_err_set(err, FCI_ERR_NOTFOUND, "path not found: %s", root);
    }
    if (st.is_symlink) {
        *out_has_link = true;
        return FCI_OK;
    }
    if (!st.is_dir) {
        return FCI_OK;
    }
#if defined(FCI_OS_WINDOWS)
    char wbuf[FCI_MAX_PATH + 8U];
    root = fci_path_long(root, wbuf, sizeof(wbuf));
#endif
    walk_dir_id_t ancestors[66];
    memset(ancestors, 0, sizeof(ancestors));
    walk_frame_t *frames = (walk_frame_t *)malloc(sizeof(*frames) * 66U);
    if (frames == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory walking directory");
    }
    bool         found = false;
    fci_status_t rc    = walk_rec(root, "", false, false, true, 0, ancestors, frames,
                                  NULL, &found, err);
    free(frames);
    if (rc == FCI_OK && found) {
        *out_has_link = true;
    }
    return rc;
}

fci_status_t fci_walk_files_ex(const char *root, bool skip_vcs, bool follow_links,
                               fci_str_list_t *out, fci_err_t *err) {
    return walk_files_impl(root, skip_vcs, follow_links, false, out, err);
}

fci_status_t fci_walk_files_strict(const char *root, bool skip_vcs, bool follow_links,
                                   fci_str_list_t *out, fci_err_t *err) {
    return walk_files_impl(root, skip_vcs, follow_links, true, out, err);
}

fci_status_t fci_walk_files(const char *root, bool skip_vcs, fci_str_list_t *out, fci_err_t *err) {
    return walk_files_impl(root, skip_vcs, false, false, out, err);
}

/* ============================================================================
 * Portable Threading & Synchronization
 * ============================================================================ */

#if defined(FCI_OS_WINDOWS)
struct fci_mutex  { CRITICAL_SECTION cs; };
struct fci_cond   { CONDITION_VARIABLE cv; };
struct fci_thread {
    HANDLE        handle;
    fci_thread_fn fn;
    void         *arg;
};

fci_mutex_t *fci_mutex_create(void) {
    fci_mutex_t *m = (fci_mutex_t *)malloc(sizeof(*m));
    if (m != NULL) {
        InitializeCriticalSection(&m->cs);
    }
    return m;
}
void fci_mutex_destroy(fci_mutex_t *m) {
    if (m != NULL) {
        DeleteCriticalSection(&m->cs);
        free(m);
    }
}
void fci_mutex_lock(fci_mutex_t *m)   { EnterCriticalSection(&m->cs); }
void fci_mutex_unlock(fci_mutex_t *m) { LeaveCriticalSection(&m->cs); }

fci_cond_t *fci_cond_create(void) {
    fci_cond_t *c = (fci_cond_t *)malloc(sizeof(*c));
    if (c != NULL) {
        InitializeConditionVariable(&c->cv);
    }
    return c;
}
void fci_cond_destroy(fci_cond_t *c)              { free(c); }
void fci_cond_wait(fci_cond_t *c, fci_mutex_t *m) { SleepConditionVariableCS(&c->cv, &m->cs, INFINITE); }
bool fci_cond_timedwait(fci_cond_t *c, fci_mutex_t *m, uint32_t timeout_ms) {
    return SleepConditionVariableCS(&c->cv, &m->cs, (DWORD)timeout_ms) != 0;
}
void fci_cond_signal(fci_cond_t *c)               { WakeConditionVariable(&c->cv); }
void fci_cond_broadcast(fci_cond_t *c)            { WakeAllConditionVariable(&c->cv); }

static DWORD WINAPI win_thread_trampoline(LPVOID p) {
    fci_thread_t *t = (fci_thread_t *)p;
    t->fn(t->arg);
    return 0;
}

fci_thread_t *fci_thread_create(fci_thread_fn fn, void *arg) {
    fci_thread_t *t = (fci_thread_t *)malloc(sizeof(*t));
    if (t == NULL) {
        return NULL;
    }
    t->fn     = fn;
    t->arg    = arg;
    t->handle = CreateThread(NULL, 0, win_thread_trampoline, t, 0, NULL);
    if (t->handle == NULL) {
        free(t);
        return NULL;
    }
    return t;
}

void fci_thread_join(fci_thread_t *t) {
    if (t != NULL) {
        WaitForSingleObject(t->handle, INFINITE);
        CloseHandle(t->handle);
        free(t);
    }
}
#else
struct fci_mutex  { pthread_mutex_t mu; };
struct fci_cond   { pthread_cond_t  cv; };
struct fci_thread {
    pthread_t     th;
    fci_thread_fn fn;
    void         *arg;
};

fci_mutex_t *fci_mutex_create(void) {
    fci_mutex_t *m = (fci_mutex_t *)malloc(sizeof(*m));
    if (m != NULL && pthread_mutex_init(&m->mu, NULL) != 0) {
        free(m);
        return NULL;
    }
    return m;
}
void fci_mutex_destroy(fci_mutex_t *m) {
    if (m != NULL) {
        (void)pthread_mutex_destroy(&m->mu);
        free(m);
    }
}
void fci_mutex_lock(fci_mutex_t *m)   { (void)pthread_mutex_lock(&m->mu); }
void fci_mutex_unlock(fci_mutex_t *m) { (void)pthread_mutex_unlock(&m->mu); }

fci_cond_t *fci_cond_create(void) {
    fci_cond_t *c = (fci_cond_t *)malloc(sizeof(*c));
    if (c != NULL && pthread_cond_init(&c->cv, NULL) != 0) {
        free(c);
        return NULL;
    }
    return c;
}
void fci_cond_destroy(fci_cond_t *c) {
    if (c != NULL) {
        (void)pthread_cond_destroy(&c->cv);
        free(c);
    }
}
void fci_cond_wait(fci_cond_t *c, fci_mutex_t *m) { (void)pthread_cond_wait(&c->cv, &m->mu); }
bool fci_cond_timedwait(fci_cond_t *c, fci_mutex_t *m, uint32_t timeout_ms) {
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        return false;
    }
    uint64_t nsec = (uint64_t)ts.tv_nsec + (uint64_t)(timeout_ms % 1000U) * 1000000ULL;
    ts.tv_sec  += (time_t)(timeout_ms / 1000U) + (time_t)(nsec / 1000000000ULL);
    ts.tv_nsec  = (long)(nsec % 1000000000ULL);
    int rc = pthread_cond_timedwait(&c->cv, &m->mu, &ts);
    return rc == 0;
}
void fci_cond_signal(fci_cond_t *c)               { (void)pthread_cond_signal(&c->cv); }
void fci_cond_broadcast(fci_cond_t *c)            { (void)pthread_cond_broadcast(&c->cv); }

static void *posix_thread_trampoline(void *p) {
    fci_thread_t *t = (fci_thread_t *)p;
    t->fn(t->arg);
    return NULL;
}

fci_thread_t *fci_thread_create(fci_thread_fn fn, void *arg) {
    fci_thread_t *t = (fci_thread_t *)malloc(sizeof(*t));
    if (t == NULL) {
        return NULL;
    }
    t->fn  = fn;
    t->arg = arg;
    if (pthread_create(&t->th, NULL, posix_thread_trampoline, t) != 0) {
        free(t);
        return NULL;
    }
    return t;
}

void fci_thread_join(fci_thread_t *t) {
    if (t != NULL) {
        (void)pthread_join(t->th, NULL);
        free(t);
    }
}
#endif

bool fci_file_lock_acquire(const char *lock_path, fci_file_lock_t *out) {
    if (out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));
#if !defined(FCI_OS_WINDOWS)
    out->fd = -1;
#endif
    if (lock_path == NULL || lock_path[0] == '\0' || fci_path_has_parent_ref(lock_path)) {
        return false;
    }
    {
        size_t plen = strlen(lock_path);
        if (plen < FCI_MAX_PATH) {
            char dir[FCI_MAX_PATH];
            memcpy(dir, lock_path, plen + 1U);
            char *sep = NULL;
            for (char *p = dir; *p != '\0'; ++p) {
                if (*p == '/' || *p == '\\') {
                    sep = p;
                }
            }
            if (sep != NULL && sep > dir) {
                *sep = '\0';
                (void)fci_mkdir_p(dir, NULL);
            }
        }
    }
#if defined(FCI_OS_WINDOWS)
    HANDLE h = fci_win_open_file(lock_path, GENERIC_READ | GENERIC_WRITE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    OVERLAPPED ov;
    memset(&ov, 0, sizeof(ov));
    if (!LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK, 0U, 1U, 0U, &ov)) {
        CloseHandle(h);
        return false;
    }
    out->handle = (void *)h;
    out->locked = true;
    return true;
#else
    int fd = open(lock_path, O_CREAT | O_RDWR | O_CLOEXEC, 0644);
    if (fd < 0) {
        return false;
    }
    /* flock() locks belong to the open file description: they serialize
     * threads within one process as well as separate processes, and closing
     * an unrelated descriptor to the same path does not drop the lock. */
    while (flock(fd, LOCK_EX) != 0) {
        if (errno == EINTR) {
            continue;
        }
        (void)close(fd);
        return false;
    }
    out->fd     = fd;
    out->locked = true;
    return true;
#endif
}

void fci_file_lock_release(fci_file_lock_t *lock) {
    if (lock == NULL || !lock->locked) {
        return;
    }
#if defined(FCI_OS_WINDOWS)
    if (lock->handle != NULL) {
        OVERLAPPED ov;
        memset(&ov, 0, sizeof(ov));
        (void)UnlockFileEx((HANDLE)lock->handle, 0U, 1U, 0U, &ov);
        CloseHandle((HANDLE)lock->handle);
        lock->handle = NULL;
    }
#else
    if (lock->fd >= 0) {
        (void)flock(lock->fd, LOCK_UN);
        (void)close(lock->fd);
        lock->fd = -1;
    }
#endif
    lock->locked = false;
}

/* ============================================================================
 * Subprocess Execution with Bounded Capture, Timeout, and Rusage Telemetry
 * ============================================================================ */

void fci_proc_result_free(fci_proc_result_t *res) {
    if (res == NULL) {
        return;
    }
    free(res->stdout_buf);
    free(res->stderr_buf);
    memset(res, 0, sizeof(*res));
}

typedef struct {
    char  *data;
    size_t len;
    size_t cap;
    size_t limit;
    bool   truncated;
} cap_buf_t;

static void cap_buf_append(cap_buf_t *b, const char *chunk, size_t n) {
    if (n == 0) {
        return;
    }
    if (b->len >= b->limit) {
        b->truncated = true;
        return;
    }
    size_t room = b->limit - b->len;
    size_t take = (n <= room) ? n : room;
    if (take < n) {
        b->truncated = true;
    }
    if (b->len + take + 1U > b->cap) {
        size_t new_cap = (b->cap == 0) ? 4096U : (b->cap * 2U);
        while (new_cap < b->len + take + 1U) {
            new_cap *= 2U;
        }
        if (new_cap > b->limit + 1U) {
            new_cap = b->limit + 1U;
        }
        char *nb = (char *)realloc(b->data, new_cap);
        if (nb == NULL) {
            b->truncated = true;
            return;
        }
        b->data = nb;
        b->cap  = new_cap;
    }
    memcpy(b->data + b->len, chunk, take);
    b->len += take;
    b->data[b->len] = '\0';
}

#if defined(FCI_OS_WINDOWS)
static SRWLOCK g_win_spawn_lock = SRWLOCK_INIT;

typedef struct {
    HANDLE        pipe;
    cap_buf_t     buf;
    volatile LONG refcount; /* 2 initially: caller + reader thread */
} win_pipe_reader_t;

static void win_pipe_reader_release(win_pipe_reader_t *r) {
    if (r != NULL && InterlockedDecrement(&r->refcount) == 0L) {
        if (r->pipe != NULL) {
            CloseHandle(r->pipe);
        }
        free(r->buf.data);
        free(r);
    }
}

static DWORD WINAPI win_pipe_reader_fn(LPVOID arg) {
    win_pipe_reader_t *r = (win_pipe_reader_t *)arg;
    char tmp[8192];
    DWORD got = 0;
    while (ReadFile(r->pipe, tmp, sizeof(tmp), &got, NULL) && got > 0) {
        cap_buf_append(&r->buf, tmp, (size_t)got);
    }
    win_pipe_reader_release(r);
    return 0;
}

static bool append_win_quoted(char **dst, size_t *len, size_t *cap, const char *arg) {
    bool need_quotes = (arg[0] == '\0');
    for (const char *p = arg; *p != '\0'; ++p) {
        if (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\v' || *p == '"') {
            need_quotes = true;
            break;
        }
    }
    size_t extra = strlen(arg) * 2U + 4U;
    if (*len + extra >= *cap) {
        size_t ncap = (*cap == 0) ? 512U : (*cap * 2U + extra);
        char  *nb   = (char *)realloc(*dst, ncap);
        if (nb == NULL) return false;
        *dst = nb;
        *cap = ncap;
    }
    if (*len > 0) {
        (*dst)[(*len)++] = ' ';
    }
    if (!need_quotes) {
        size_t al = strlen(arg);
        memcpy(*dst + *len, arg, al);
        *len += al;
        (*dst)[*len] = '\0';
        return true;
    }
    (*dst)[(*len)++] = '"';
    for (const char *p = arg; *p != '\0'; ++p) {
        size_t bs = 0;
        while (*p == '\\') {
            bs++;
            p++;
        }
        if (*p == '\0') {
            for (size_t i = 0; i < bs * 2U; ++i) (*dst)[(*len)++] = '\\';
            break;
        } else if (*p == '"') {
            for (size_t i = 0; i < bs * 2U + 1U; ++i) (*dst)[(*len)++] = '\\';
            (*dst)[(*len)++] = '"';
        } else {
            for (size_t i = 0; i < bs; ++i) (*dst)[(*len)++] = '\\';
            (*dst)[(*len)++] = *p;
        }
    }
    (*dst)[(*len)++] = '"';
    (*dst)[*len] = '\0';
    return true;
}

/* Resolve a bare command against the child environment's PATH before CreateProcess.
 * CreateProcessW(NULL, ...) searches the parent PATH, which can disagree with the
 * manifest env.PATH that the child actually receives. Also handles quoted PATH
 * segments (which SearchPathA does not strip), duplicate PATH overrides (last wins),
 * dotted command names (e.g. my.tool -> my.tool.exe), and .com executables. */
static bool win_is_regular_file(const char *path) {
    wchar_t wpath[FCI_MAX_PATH + 16U];
    if (!win_utf8_to_wide_buf(path, wpath, sizeof(wpath) / sizeof(wpath[0]))) {
        return false;
    }
    DWORD attr = GetFileAttributesW(wpath);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0U;
}

static bool win_try_candidate(const char *dir, size_t dir_len,
                              const char *cmd, const char *ext,
                              char *out, size_t out_cap) {
    size_t clen = strlen(cmd);
    size_t elen = (ext != NULL) ? strlen(ext) : 0U;
    bool   need_sep = (dir_len > 0U && dir[dir_len - 1U] != '\\' && dir[dir_len - 1U] != '/');
    size_t total    = dir_len + (need_sep ? 1U : 0U) + clen + elen;
    if (total + 1U > out_cap) {
        return false;
    }
    memcpy(out, dir, dir_len);
    size_t pos = dir_len;
    if (need_sep) {
        out[pos++] = '\\';
    }
    memcpy(out + pos, cmd, clen);
    pos += clen;
    if (elen > 0U) {
        memcpy(out + pos, ext, elen);
        pos += elen;
    }
    out[pos] = '\0';
    return win_is_regular_file(out);
}

typedef enum {
    WIN_CMD_UNSPECIFIED = 0,
    WIN_CMD_RESOLVED    = 1,
    WIN_CMD_NOT_FOUND   = 2
} win_cmd_resolve_t;

static win_cmd_resolve_t win_resolve_child_command(const fci_env_kv_t *env, size_t env_count,
                                                   const char *cwd, const char *cmd,
                                                   char *out, size_t out_cap) {
    if (cmd == NULL || cmd[0] == '\0' || out == NULL || out_cap == 0U) {
        return WIN_CMD_UNSPECIFIED;
    }
    /* Qualified paths with a directory separator: CreateProcessW resolves a
     * relative lpApplicationName against the PARENT cwd, not lpCurrentDirectory.
     * Resolve relative paths ("./tool", "sub\\tool.exe") against the child cwd
     * so manifest jobs with a cwd work identically to POSIX. */
    if (strpbrk(cmd, "\\/:") != NULL) {
        size_t clen = strlen(cmd);
        bool has_drive = (clen >= 2U &&
                          ((cmd[0] >= 'A' && cmd[0] <= 'Z') ||
                           (cmd[0] >= 'a' && cmd[0] <= 'z')) &&
                          cmd[1] == ':');
        bool root_rel  = (cmd[0] == '\\' || cmd[0] == '/');
        bool drive_abs = has_drive && clen >= 3U &&
                         (cmd[2] == '\\' || cmd[2] == '/');
        if (has_drive || root_rel || drive_abs || cwd == NULL || cwd[0] == '\0') {
            return WIN_CMD_UNSPECIFIED;
        }
        char joined[FCI_MAX_PATH];
        if (fci_path_join(joined, sizeof(joined), cwd, cmd) != FCI_OK) {
            return WIN_CMD_NOT_FOUND;
        }
        for (char *p = joined; *p != '\0'; ++p) {
            if (*p == '/') *p = '\\';
        }
        if (win_is_regular_file(joined)) {
            size_t jl = strlen(joined);
            if (jl + 1U > out_cap) return WIN_CMD_NOT_FOUND;
            memcpy(out, joined, jl + 1U);
            return WIN_CMD_RESOLVED;
        }
        char exe_path[FCI_MAX_PATH + 8U];
        int  en = snprintf(exe_path, sizeof(exe_path), "%s.exe", joined);
        if (en > 0 && (size_t)en < sizeof(exe_path) && win_is_regular_file(exe_path)) {
            if ((size_t)en + 1U > out_cap) return WIN_CMD_NOT_FOUND;
            memcpy(out, exe_path, (size_t)en + 1U);
            return WIN_CMD_RESOLVED;
        }
        return WIN_CMD_NOT_FOUND;
    }
    if (env == NULL || env_count == 0U) {
        return WIN_CMD_UNSPECIFIED;
    }
    const char *path_override = NULL;
    for (size_t i = 0; i < env_count; ++i) {
        if (env[i].key != NULL && _stricmp(env[i].key, "PATH") == 0) {
            path_override = env[i].val;
        }
    }
    if (path_override == NULL) {
        return WIN_CMD_UNSPECIFIED;
    }
    if (path_override[0] == '\0') {
        return WIN_CMD_NOT_FOUND;
    }

    bool        has_dot = (strchr(cmd, '.') != NULL);
    const char *p       = path_override;
    while (*p != '\0') {
        const char *semi = strchr(p, ';');
        const char *seg  = p;
        size_t      slen = (semi != NULL) ? (size_t)(semi - p) : strlen(p);

        while (slen > 0U && (seg[0] == ' ' || seg[0] == '\t')) { seg++; slen--; }
        while (slen > 0U && (seg[slen - 1U] == ' ' || seg[slen - 1U] == '\t')) { slen--; }
        if (slen >= 2U && seg[0] == '"' && seg[slen - 1U] == '"') {
            seg++;
            slen -= 2U;
        }

        if (slen > 0U) {
            char        dir_buf[FCI_MAX_PATH];
            const char *eff_seg  = seg;
            size_t      eff_slen = slen;
            bool seg_is_abs = (slen >= 2U && seg[1] == ':') ||
                              (slen >= 2U && (seg[0] == '\\' || seg[0] == '/') &&
                               (seg[1] == '\\' || seg[1] == '/')) ||
                              seg[0] == '\\' || seg[0] == '/';
            if (!seg_is_abs && cwd != NULL && cwd[0] != '\0') {
                size_t clen = strlen(cwd);
                bool has_sep = (cwd[clen - 1U] == '\\' || cwd[clen - 1U] == '/');
                int dm = has_sep ? snprintf(dir_buf, sizeof(dir_buf), "%s%.*s", cwd, (int)slen, seg)
                                 : snprintf(dir_buf, sizeof(dir_buf), "%s\\%.*s", cwd, (int)slen, seg);
                if (dm > 0 && (size_t)dm < sizeof(dir_buf)) {
                    eff_seg  = dir_buf;
                    eff_slen = (size_t)dm;
                }
            }
            if (has_dot && win_try_candidate(eff_seg, eff_slen, cmd, NULL, out, out_cap)) {
                return WIN_CMD_RESOLVED;
            }
            if (win_try_candidate(eff_seg, eff_slen, cmd, ".exe", out, out_cap)) {
                return WIN_CMD_RESOLVED;
            }
            if (win_try_candidate(eff_seg, eff_slen, cmd, ".com", out, out_cap)) {
                return WIN_CMD_RESOLVED;
            }
        }
        if (semi == NULL) {
            break;
        }
        p = semi + 1;
    }
    return WIN_CMD_NOT_FOUND;
}

static bool win_env_overridden(const wchar_t *entry,
                               const fci_env_kv_t *overrides, size_t count) {
    const wchar_t *eq = wcschr(entry, L'=');
    if (eq == NULL || eq == entry) return false;
    size_t klen = (size_t)(eq - entry);
    for (size_t i = 0U; i < count; ++i) {
        wchar_t wkey[512];
        if (!win_utf8_to_wide_buf(overrides[i].key, wkey,
                                  sizeof(wkey) / sizeof(wkey[0]))) {
            continue;
        }
        if (wcslen(wkey) == klen && _wcsnicmp(entry, wkey, klen) == 0) {
            return true;
        }
    }
    return false;
}

typedef struct {
    wchar_t **items;
    size_t    count;
    size_t    cap;
} win_wenv_vec_t;

static void win_wenv_vec_free(win_wenv_vec_t *v) {
    for (size_t i = 0U; i < v->count; ++i) free(v->items[i]);
    free(v->items);
    memset(v, 0, sizeof(*v));
}

static bool win_wenv_vec_push(win_wenv_vec_t *v, const wchar_t *s) {
    if (v->count == v->cap) {
        size_t ncap = (v->cap == 0U) ? 128U : v->cap * 2U;
        wchar_t **ni = (wchar_t **)realloc(v->items, ncap * sizeof(wchar_t *));
        if (ni == NULL) return false;
        v->items = ni;
        v->cap = ncap;
    }
    size_t slen = wcslen(s);
    wchar_t *copy = (wchar_t *)malloc((slen + 1U) * sizeof(wchar_t));
    if (copy == NULL) return false;
    memcpy(copy, s, (slen + 1U) * sizeof(wchar_t));
    v->items[v->count++] = copy;
    return true;
}

static int win_wenv_cmp(const void *a, const void *b) {
    const wchar_t *sa = *(const wchar_t *const *)a;
    const wchar_t *sb = *(const wchar_t *const *)b;
    size_t la = 0U, lb = 0U;
    while (sa[la] != L'\0' && sa[la] != L'=') la++;
    while (sb[lb] != L'\0' && sb[lb] != L'=') lb++;
    int c = CompareStringOrdinal(sa, (int)la, sb, (int)lb, TRUE);
    if (c == CSTR_LESS_THAN) return -1;
    if (c == CSTR_GREATER_THAN) return 1;
    return 0;
}

/* Build a sorted UTF-16 environment block for CreateProcessW. */
static wchar_t *build_win_env_block(const fci_env_kv_t *overrides, size_t count,
                                    bool clear_env) {
    if (!clear_env && (overrides == NULL || count == 0)) {
        return NULL;
    }
    win_wenv_vec_t vec;
    memset(&vec, 0, sizeof(vec));
    if (!clear_env) {
        wchar_t *cur = GetEnvironmentStringsW();
        if (cur == NULL) {
            return NULL;
        }
        for (const wchar_t *p = cur; *p != L'\0'; p += wcslen(p) + 1U) {
            if (p[0] == L'=') continue; /* drive-cwd pseudo variables */
            if (!win_env_overridden(p, overrides, count) &&
                !win_wenv_vec_push(&vec, p)) {
                FreeEnvironmentStringsW(cur);
                win_wenv_vec_free(&vec);
                return NULL;
            }
        }
        FreeEnvironmentStringsW(cur);
    }
    for (size_t i = 0U; i < count; ++i) {
        bool shadowed = false;
        for (size_t j = i + 1U; j < count; ++j) {
            if (_stricmp(overrides[i].key, overrides[j].key) == 0) {
                shadowed = true;
                break;
            }
        }
        if (shadowed) continue;
        wchar_t *wk = win_utf8_to_wide_alloc(overrides[i].key);
        wchar_t *wv = win_utf8_to_wide_alloc(overrides[i].val);
        if (wk == NULL || wv == NULL) {
            free(wk);
            free(wv);
            win_wenv_vec_free(&vec);
            return NULL;
        }
        size_t klen = wcslen(wk), vlen = wcslen(wv);
        wchar_t *entry = (wchar_t *)malloc((klen + 1U + vlen + 1U) * sizeof(wchar_t));
        if (entry == NULL) {
            free(wk);
            free(wv);
            win_wenv_vec_free(&vec);
            return NULL;
        }
        memcpy(entry, wk, klen * sizeof(wchar_t));
        entry[klen] = L'=';
        memcpy(entry + klen + 1U, wv, (vlen + 1U) * sizeof(wchar_t));
        free(wk);
        free(wv);
        if (!win_wenv_vec_push(&vec, entry)) {
            free(entry);
            win_wenv_vec_free(&vec);
            return NULL;
        }
        free(entry);
    }
    if (vec.count > 1U) {
        qsort(vec.items, vec.count, sizeof(wchar_t *), win_wenv_cmp);
    }
    size_t total = 1U;
    for (size_t i = 0U; i < vec.count; ++i) {
        total += wcslen(vec.items[i]) + 1U;
    }
    if (total < 2U) total = 2U;
    wchar_t *out = (wchar_t *)calloc(total, sizeof(wchar_t));
    if (out == NULL) {
        win_wenv_vec_free(&vec);
        return NULL;
    }
    size_t pos = 0U;
    for (size_t i = 0U; i < vec.count; ++i) {
        size_t slen = wcslen(vec.items[i]) + 1U;
        memcpy(out + pos, vec.items[i], slen * sizeof(wchar_t));
        pos += slen;
    }
    out[pos] = L'\0';
    win_wenv_vec_free(&vec);
    return out;
}

fci_status_t fci_proc_run(const fci_proc_spec_t *spec, fci_proc_result_t *res, fci_err_t *err) {
    if (spec == NULL || res == NULL || spec->argv == NULL || spec->argc == 0 || spec->argv[0] == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid subprocess spec");
    }
    if (spec->env_count > 0U) {
        if (spec->env == NULL) {
            return fci_err_set(err, FCI_ERR_INVAL, "NULL env array with non-zero env_count");
        }
        for (size_t i = 0; i < spec->env_count; ++i) {
            if (spec->env[i].key == NULL || spec->env[i].key[0] == '\0' ||
                strchr(spec->env[i].key, '=') != NULL || spec->env[i].val == NULL) {
                return fci_err_set(err, FCI_ERR_INVAL, "invalid env override entry");
            }
        }
    }
    memset(res, 0, sizeof(*res));
    uint64_t t0 = fci_now_ns();

    char  *cmdline8 = NULL;
    size_t clen     = 0;
    size_t ccap     = 0;
    for (size_t i = 0; i < spec->argc; ++i) {
        if (!append_win_quoted(&cmdline8, &clen, &ccap, spec->argv[i])) {
            free(cmdline8);
            return fci_err_set(err, FCI_ERR_NOMEM, "out of memory building command line");
        }
    }
    wchar_t *cmdline = win_utf8_to_wide_alloc(cmdline8 != NULL ? cmdline8 : "");
    free(cmdline8);
    if (cmdline == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory converting command line");
    }

    wchar_t *env_block = build_win_env_block(spec->env, spec->env_count, spec->clear_env);
    if ((spec->clear_env || (spec->env != NULL && spec->env_count > 0U)) && env_block == NULL) {
        free(cmdline);
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory building child environment");
    }

    char        app_path[FCI_MAX_PATH];
    const char *app_name = NULL;
    win_cmd_resolve_t rcmd = win_resolve_child_command(spec->env, spec->env_count,
                                                       spec->cwd, spec->argv[0],
                                                       app_path, sizeof(app_path));
    if (rcmd == WIN_CMD_NOT_FOUND) {
        free(cmdline);
        free(env_block);
        return fci_err_set(err, FCI_ERR_SPAWN,
                           "executable not found in child PATH: %s", spec->argv[0]);
    }
    if (rcmd == WIN_CMD_RESOLVED) {
        app_name = app_path;
    }
    wchar_t wapp_buf[FCI_MAX_PATH + 16U];
    const wchar_t *wapp_name = NULL;
    if (app_name != NULL) {
        if (!win_utf8_to_wide_buf(app_name, wapp_buf,
                                  sizeof(wapp_buf) / sizeof(wapp_buf[0]))) {
            free(cmdline);
            free(env_block);
            return fci_err_set(err, FCI_ERR_LIMIT, "resolved executable path too long");
        }
        wapp_name = wapp_buf;
    }
    wchar_t wcwd_buf[FCI_MAX_PATH + 16U];
    const wchar_t *wcwd_name = NULL;
    if (spec->cwd != NULL && spec->cwd[0] != '\0') {
        if (!win_utf8_to_wide_buf(spec->cwd, wcwd_buf,
                                  sizeof(wcwd_buf) / sizeof(wcwd_buf[0]))) {
            free(cmdline);
            free(env_block);
            return fci_err_set(err, FCI_ERR_LIMIT, "working directory path too long");
        }
        wcwd_name = wcwd_buf;
    }

    HANDLE hjob = NULL;
    if (spec->timeout_ms > 0U || spec->sandbox.enable) {
        hjob = CreateJobObjectW(NULL, NULL);
        if (hjob == NULL) {
            if (spec->sandbox.enable) {
                DWORD jerr = GetLastError();
                free(cmdline);
                free(env_block);
                return fci_err_set(err, FCI_ERR_SPAWN,
                                   "CreateJobObject failed for sandbox (err=%lu)",
                                   (unsigned long)jerr);
            }
        } else {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli;
            memset(&jeli, 0, sizeof(jeli));
            jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            if (spec->sandbox.enable) {
                if (spec->sandbox.max_procs > 0U) {
                    jeli.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
                    jeli.BasicLimitInformation.ActiveProcessLimit = (DWORD)spec->sandbox.max_procs;
                }
                if (spec->sandbox.max_mem_bytes > 0U) {
#if SIZE_MAX < UINT64_MAX
                    SIZE_T mlim = (spec->sandbox.max_mem_bytes > (uint64_t)SIZE_MAX)
                                  ? (SIZE_T)SIZE_MAX
                                  : (SIZE_T)spec->sandbox.max_mem_bytes;
#else
                    SIZE_T mlim = (SIZE_T)spec->sandbox.max_mem_bytes;
#endif
                    jeli.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_JOB_MEMORY;
                    jeli.JobMemoryLimit = mlim;
                }
            }
            if (!SetInformationJobObject(hjob, JobObjectExtendedLimitInformation,
                                         &jeli, (DWORD)sizeof(jeli))) {
                DWORD jerr = GetLastError();
                if (spec->sandbox.enable) {
                    CloseHandle(hjob);
                    free(cmdline);
                    free(env_block);
                    return fci_err_set(err, FCI_ERR_SPAWN,
                                       "SetInformationJobObject failed for sandbox (err=%lu)",
                                       (unsigned long)jerr);
                }
                /* Best-effort kill-on-close when Job Object is used only for timeouts. */
                memset(&jeli, 0, sizeof(jeli));
                jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                if (!SetInformationJobObject(hjob, JobObjectExtendedLimitInformation,
                                             &jeli, (DWORD)sizeof(jeli))) {
                    CloseHandle(hjob);
                    hjob = NULL;
                }
            }
#ifdef JOB_OBJECT_UILIMIT_HANDLES
            if (hjob != NULL && spec->sandbox.enable && spec->sandbox.no_new_privs) {
                JOBOBJECT_BASIC_UI_RESTRICTIONS ui;
                memset(&ui, 0, sizeof(ui));
                ui.UIRestrictionsClass = JOB_OBJECT_UILIMIT_DESKTOP |
                                         JOB_OBJECT_UILIMIT_DISPLAYSETTINGS |
                                         JOB_OBJECT_UILIMIT_EXITWINDOWS |
                                         JOB_OBJECT_UILIMIT_GLOBALATOMS |
                                         JOB_OBJECT_UILIMIT_HANDLES |
                                         JOB_OBJECT_UILIMIT_READCLIPBOARD |
                                         JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS |
                                         JOB_OBJECT_UILIMIT_WRITECLIPBOARD;
                if (!SetInformationJobObject(hjob, JobObjectBasicUIRestrictions,
                                             &ui, (DWORD)sizeof(ui))) {
                    DWORD jerr = GetLastError();
                    CloseHandle(hjob);
                    free(cmdline);
                    free(env_block);
                    return fci_err_set(err, FCI_ERR_SPAWN,
                                       "JobObjectBasicUIRestrictions failed (err=%lu)",
                                       (unsigned long)jerr);
                }
            }
#endif
        }
    }

    STARTUPINFOEXW siex;
    PROCESS_INFORMATION pi;
    memset(&siex, 0, sizeof(siex));
    memset(&pi, 0, sizeof(pi));
    siex.StartupInfo.cb = (DWORD)sizeof(siex.StartupInfo);

    HANDLE out_r = NULL, out_w = NULL;
    HANDLE err_r = NULL, err_w = NULL;
    HANDLE in_r  = INVALID_HANDLE_VALUE;
    HANDLE inherit_handles[3] = {NULL, NULL, NULL};
    DWORD  inherit_count = 0U;
    LPPROC_THREAD_ATTRIBUTE_LIST attr_list = NULL;
    bool   attr_init    = false;
    bool   spawn_locked = false;

    BOOL  inherit      = FALSE;
    DWORD create_flags = spec->inherit_stdio ? 0U : CREATE_NO_WINDOW;
    if (env_block != NULL) {
        create_flags |= CREATE_UNICODE_ENVIRONMENT;
    }
    if (hjob != NULL) {
        create_flags |= CREATE_SUSPENDED;
    }

    if (!spec->inherit_stdio) {
        /* Serialize inheritable pipe-handle creation + CreateProcessW + parent
         * write-end close, and scope inheritance via PROC_THREAD_ATTRIBUTE_HANDLE_LIST
         * so concurrent fci_proc_run() threads cannot leak write handles into
         * unrelated children (which would wedge pipe readers until timeout). */
        AcquireSRWLockExclusive(&g_win_spawn_lock);
        spawn_locked = true;

        if (!CreatePipe(&out_r, &out_w, NULL, 0)) {
            ReleaseSRWLockExclusive(&g_win_spawn_lock);
            if (hjob != NULL) CloseHandle(hjob);
            free(cmdline); free(env_block);
            return fci_err_set(err, FCI_ERR_SPAWN, "CreatePipe stdout failed");
        }
        (void)SetHandleInformation(out_w, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
        inherit_handles[inherit_count++] = out_w;

        if (spec->merge_stderr) {
            err_w = out_w;
        } else {
            if (!CreatePipe(&err_r, &err_w, NULL, 0)) {
                CloseHandle(out_r); CloseHandle(out_w);
                ReleaseSRWLockExclusive(&g_win_spawn_lock);
                if (hjob != NULL) CloseHandle(hjob);
                free(cmdline); free(env_block);
                return fci_err_set(err, FCI_ERR_SPAWN, "CreatePipe stderr failed");
            }
            (void)SetHandleInformation(err_w, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
            inherit_handles[inherit_count++] = err_w;
        }

        SECURITY_ATTRIBUTES sa_in;
        sa_in.nLength              = (DWORD)sizeof(sa_in);
        sa_in.bInheritHandle       = TRUE;
        sa_in.lpSecurityDescriptor = NULL;
        in_r = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           &sa_in, OPEN_EXISTING, 0, NULL);
        if (in_r != INVALID_HANDLE_VALUE) {
            inherit_handles[inherit_count++] = in_r;
        }

        siex.StartupInfo.dwFlags    = STARTF_USESTDHANDLES;
        siex.StartupInfo.hStdInput  = (in_r != INVALID_HANDLE_VALUE) ? in_r : NULL;
        siex.StartupInfo.hStdOutput = out_w;
        siex.StartupInfo.hStdError  = err_w;
        inherit                     = TRUE;

        SIZE_T attr_size = 0U;
        (void)InitializeProcThreadAttributeList(NULL, 1U, 0U, &attr_size);
        if (attr_size > 0U) {
            attr_list = (LPPROC_THREAD_ATTRIBUTE_LIST)malloc(attr_size);
            if (attr_list != NULL &&
                InitializeProcThreadAttributeList(attr_list, 1U, 0U, &attr_size)) {
                attr_init = true;
                if (UpdateProcThreadAttribute(attr_list, 0U,
                                              PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                              inherit_handles,
                                              (SIZE_T)inherit_count * sizeof(HANDLE),
                                              NULL, NULL)) {
                    siex.StartupInfo.cb  = (DWORD)sizeof(siex);
                    siex.lpAttributeList = attr_list;
                    create_flags        |= EXTENDED_STARTUPINFO_PRESENT;
                }
            }
        }
    }

    BOOL  ok     = CreateProcessW(wapp_name, cmdline, NULL, NULL, inherit, create_flags,
                                  env_block, wcwd_name, &siex.StartupInfo, &pi);
    DWORD cp_err = ok ? 0UL : GetLastError();
    if (out_w != NULL) CloseHandle(out_w);
    if (err_w != NULL && err_w != out_w) CloseHandle(err_w);
    if (in_r != INVALID_HANDLE_VALUE) CloseHandle(in_r);
    if (spawn_locked) {
        ReleaseSRWLockExclusive(&g_win_spawn_lock);
    }
    if (attr_init) {
        DeleteProcThreadAttributeList(attr_list);
    }
    free(attr_list);
    free(cmdline);
    free(env_block);

    if (!ok) {
        if (hjob != NULL) CloseHandle(hjob);
        if (out_r != NULL) CloseHandle(out_r);
        if (err_r != NULL) CloseHandle(err_r);
        return fci_err_set(err, FCI_ERR_SPAWN, "CreateProcess failed for '%s' (err=%lu)",
                           spec->argv[0], (unsigned long)cp_err);
    }

    if (hjob != NULL) {
        if (!AssignProcessToJobObject(hjob, pi.hProcess)) {
            DWORD jerr = GetLastError();
            if (spec->sandbox.enable) {
                (void)TerminateProcess(pi.hProcess, 126);
                (void)WaitForSingleObject(pi.hProcess, 2000);
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                CloseHandle(hjob);
                if (out_r != NULL) CloseHandle(out_r);
                if (err_r != NULL) CloseHandle(err_r);
                return fci_err_set(err, FCI_ERR_SPAWN,
                                   "AssignProcessToJobObject failed for sandbox (err=%lu)",
                                   (unsigned long)jerr);
            }
            CloseHandle(hjob);
            hjob = NULL;
        }
        (void)ResumeThread(pi.hThread);
    }

    size_t limit = (spec->max_output_bytes > 0) ? spec->max_output_bytes : FCI_MAX_LOG_BYTES;
    win_pipe_reader_t *r_out = NULL;
    win_pipe_reader_t *r_err = NULL;
    HANDLE th_out = NULL;
    HANDLE th_err = NULL;

    if (out_r != NULL) {
        r_out = (win_pipe_reader_t *)calloc(1U, sizeof(*r_out));
        if (r_out != NULL) {
            r_out->pipe      = out_r;
            r_out->buf.limit = limit;
            r_out->refcount  = 2L;
            out_r            = NULL; /* owned by r_out */
            th_out           = CreateThread(NULL, 0, win_pipe_reader_fn, r_out, 0, NULL);
            if (th_out == NULL) {
                r_out->refcount = 1L;
                win_pipe_reader_release(r_out);
                r_out = NULL;
            }
        } else {
            CloseHandle(out_r);
            out_r = NULL;
        }
    }
    if (err_r != NULL) {
        r_err = (win_pipe_reader_t *)calloc(1U, sizeof(*r_err));
        if (r_err != NULL) {
            r_err->pipe      = err_r;
            r_err->buf.limit = limit;
            r_err->refcount  = 2L;
            err_r            = NULL; /* owned by r_err */
            th_err           = CreateThread(NULL, 0, win_pipe_reader_fn, r_err, 0, NULL);
            if (th_err == NULL) {
                r_err->refcount = 1L;
                win_pipe_reader_release(r_err);
                r_err = NULL;
            }
        } else {
            CloseHandle(err_r);
            err_r = NULL;
        }
    }

    uint64_t deadline_ns = (spec->timeout_ms > 0U) ? (t0 + spec->timeout_ms * 1000000ULL) : 0ULL;
    DWORD    wait_ms     = INFINITE;
    if (spec->timeout_ms > 0U) {
        wait_ms = (spec->timeout_ms > (uint64_t)0x7FFFFFFFU) ? (DWORD)0x7FFFFFFFU : (DWORD)spec->timeout_ms;
    }
    DWORD    wr          = WaitForSingleObject(pi.hProcess, wait_ms);
    if (wr == WAIT_TIMEOUT) {
        res->timed_out = true;
        if (hjob != NULL) {
            (void)TerminateJobObject(hjob, 124);
        }
        (void)TerminateProcess(pi.hProcess, 124);
        WaitForSingleObject(pi.hProcess, 2000);
    }

    DWORD exit_code = 0;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    res->exit_code = (int)exit_code;

    FILETIME ft_create, ft_exit, ft_kern, ft_user;
    if (GetProcessTimes(pi.hProcess, &ft_create, &ft_exit, &ft_kern, &ft_user)) {
        ULARGE_INTEGER ku, uu;
        ku.LowPart  = ft_kern.dwLowDateTime; ku.HighPart = ft_kern.dwHighDateTime;
        uu.LowPart  = ft_user.dwLowDateTime; uu.HighPart = ft_user.dwHighDateTime;
        res->sys_us  = (uint64_t)(ku.QuadPart / 10ULL);
        res->user_us = (uint64_t)(uu.QuadPart / 10ULL);
    }
    PROCESS_MEMORY_COUNTERS pmc;
    if (GetProcessMemoryInfo(pi.hProcess, &pmc, sizeof(pmc))) {
        res->peak_rss_kb = (uint64_t)(pmc.PeakWorkingSetSize / 1024ULL);
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    HANDLE readers[2];
    DWORD  n_readers = 0U;
    if (th_out != NULL) readers[n_readers++] = th_out;
    if (th_err != NULL) readers[n_readers++] = th_err;

    bool out_joined = (th_out == NULL);
    bool err_joined = (th_err == NULL);

    if (n_readers > 0U) {
        DWORD pwait = INFINITE;
        if (res->timed_out) {
            pwait = 200U;
        } else if (deadline_ns > 0ULL) {
            uint64_t now = fci_now_ns();
            if (now >= deadline_ns) {
                /* Process exited right at the deadline; give pipe reader threads
                 * a brief grace window to observe EOF before declaring timeout. */
                pwait = 50U;
            } else {
                uint64_t rem = (deadline_ns - now) / 1000000ULL;
                if (rem < 50ULL) {
                    rem = 50ULL;
                }
                pwait = (rem > (uint64_t)0x7FFFFFFFU) ? (DWORD)0x7FFFFFFFU : (DWORD)rem;
            }
        }
        DWORD rwr = WaitForMultipleObjects(n_readers, readers, TRUE, pwait);
        if (rwr == WAIT_TIMEOUT) {
            /* A descendant kept holding stdout/stderr after the main child exited. */
            res->timed_out = true;
            if (hjob != NULL) {
                (void)TerminateJobObject(hjob, 124);
            }
            rwr = WaitForMultipleObjects(n_readers, readers, TRUE, 1000U);
            if (rwr == WAIT_TIMEOUT) {
                if (th_out != NULL) (void)CancelSynchronousIo(th_out);
                if (th_err != NULL) (void)CancelSynchronousIo(th_err);
                (void)WaitForMultipleObjects(n_readers, readers, TRUE, 500U);
            }
        }
        if (th_out != NULL) {
            out_joined = (WaitForSingleObject(th_out, 0U) == WAIT_OBJECT_0);
            CloseHandle(th_out);
        }
        if (th_err != NULL) {
            err_joined = (WaitForSingleObject(th_err, 0U) == WAIT_OBJECT_0);
            CloseHandle(th_err);
        }
    }

    if (hjob != NULL) CloseHandle(hjob);

    bool out_trunc = false;
    bool err_trunc = false;
    if (r_out != NULL) {
        if (out_joined) {
            res->stdout_buf  = r_out->buf.data;
            res->stdout_len  = r_out->buf.len;
            out_trunc        = r_out->buf.truncated;
            r_out->buf.data  = NULL;
        }
        win_pipe_reader_release(r_out);
    }
    if (r_err != NULL) {
        if (err_joined) {
            res->stderr_buf  = r_err->buf.data;
            res->stderr_len  = r_err->buf.len;
            err_trunc        = r_err->buf.truncated;
            r_err->buf.data  = NULL;
        }
        win_pipe_reader_release(r_err);
    }
    res->output_truncated = out_trunc || err_trunc;
    res->duration_ns      = fci_now_ns() - t0;
    return FCI_OK;
}

#else /* POSIX (Linux, Fil-C musl, macOS) */

static bool is_executable_file(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) {
        return false;
    }
    return !S_ISDIR(st.st_mode) && (access(path, X_OK) == 0);
}

static bool resolve_executable(const char *cmd, const char *cwd,
                               const char *path_env, char out[FCI_MAX_PATH]) {
    if (cmd == NULL || cmd[0] == '\0') {
        return false;
    }
    if (strchr(cmd, '/') != NULL) {
        char        check_path[FCI_MAX_PATH];
        const char *probe = cmd;
        if (cmd[0] != '/' && cwd != NULL && cwd[0] != '\0') {
            if (fci_path_join(check_path, sizeof(check_path), cwd, cmd) != FCI_OK) {
                return false;
            }
            probe = check_path;
        }
        if (!is_executable_file(probe)) {
            return false;
        }
        int n = snprintf(out, FCI_MAX_PATH, "%s", cmd);
        return (n >= 0 && (size_t)n < FCI_MAX_PATH);
    }
    if (path_env == NULL) {
        path_env = "/usr/local/bin:/usr/bin:/bin";
    }
    const char *p = path_env;
    while (*p != '\0') {
        const char *colon = strchr(p, ':');
        size_t      dlen  = (colon != NULL) ? (size_t)(colon - p) : strlen(p);
        char        cand[FCI_MAX_PATH];
        int         n = (dlen == 0) ? snprintf(cand, sizeof(cand), "./%s", cmd)
                                    : snprintf(cand, sizeof(cand), "%.*s/%s", (int)dlen, p, cmd);
        if (n > 0 && (size_t)n < sizeof(cand)) {
            char        check_path[FCI_MAX_PATH];
            const char *probe = cand;
            if (cand[0] != '/' && cwd != NULL && cwd[0] != '\0') {
                if (fci_path_join(check_path, sizeof(check_path), cwd, cand) == FCI_OK) {
                    probe = check_path;
                } else {
                    probe = NULL;
                }
            }
            if (probe != NULL && is_executable_file(probe)) {
                memcpy(out, cand, (size_t)n + 1U);
                return true;
            }
        }
        if (colon == NULL) {
            break;
        }
        p = colon + 1;
    }
    return false;
}

static char **build_posix_env(const fci_env_kv_t *overrides, size_t count,
                              bool clear_env, const char **path_out) {
    size_t base_n = 0;
    if (!clear_env && environ != NULL) {
        while (environ[base_n] != NULL) {
            base_n++;
        }
    }
    char **envp = (char **)calloc(base_n + count + 1U, sizeof(char *));
    if (envp == NULL) {
        return NULL;
    }
    size_t idx = 0;
    if (!clear_env && environ != NULL) {
        for (size_t i = 0; i < base_n; ++i) {
            const char *entry = environ[i];
            const char *eq    = strchr(entry, '=');
            bool        skip  = false;
            if (eq != NULL) {
                size_t klen = (size_t)(eq - entry);
                for (size_t j = 0; j < count; ++j) {
                    if (strlen(overrides[j].key) == klen &&
                        memcmp(entry, overrides[j].key, klen) == 0) {
                        skip = true;
                        break;
                    }
                }
                if (!skip && klen == 4U && memcmp(entry, "PATH", 4U) == 0 && path_out != NULL) {
                    *path_out = eq + 1;
                }
            }
            if (!skip) {
                envp[idx] = strdup(entry);
                if (envp[idx] == NULL) {
                    for (size_t k = 0; k < idx; ++k) free(envp[k]);
                    free(envp);
                    return NULL;
                }
                idx++;
            }
        }
    }
    for (size_t j = 0; j < count; ++j) {
        bool shadowed = false;
        for (size_t k = j + 1U; k < count; ++k) {
            if (strcmp(overrides[j].key, overrides[k].key) == 0) {
                shadowed = true;
                break;
            }
        }
        if (shadowed) {
            continue;
        }
        size_t need = strlen(overrides[j].key) + 1U + strlen(overrides[j].val) + 1U;
        char  *s    = (char *)malloc(need);
        if (s == NULL) {
            for (size_t k = 0; k < idx; ++k) free(envp[k]);
            free(envp);
            return NULL;
        }
        (void)snprintf(s, need, "%s=%s", overrides[j].key, overrides[j].val);
        if (strcmp(overrides[j].key, "PATH") == 0 && path_out != NULL) {
            *path_out = overrides[j].val;
        }
        envp[idx++] = s;
    }
    envp[idx] = NULL;
    return envp;
}

static void free_posix_env(char **envp) {
    if (envp == NULL) {
        return;
    }
    for (size_t i = 0; envp[i] != NULL; ++i) {
        free(envp[i]);
    }
    free(envp);
}

static void set_nonblock(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
}

/* Serialize pipe creation, fork and parent-side write-end close across
 * fci_proc_run() threads. O_CLOEXEC is the primary defence, but some runtimes
 * (notably Fil-C on aarch64) have been observed to delay/omit the close on
 * exec, letting a sibling child keep another call's capture pipe open.
 * Holding the lock until the parent closes its write ends removes that
 * cross-thread inheritance window on every POSIX platform. */
static pthread_mutex_t g_posix_spawn_mu = PTHREAD_MUTEX_INITIALIZER;

#if defined(__linux__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__)
static int os_pipe_cloexec(int fds[2]) {
    return pipe2(fds, O_CLOEXEC);
}
#else
static void set_cloexec(int fd) {
    int flags = fcntl(fd, F_GETFD, 0);
    if (flags >= 0) {
        (void)fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
    }
}

static int os_pipe_cloexec(int fds[2]) {
    if (pipe(fds) != 0) return -1;
    set_cloexec(fds[0]);
    set_cloexec(fds[1]);
    return 0;
}
#endif

/* Ensure pipe write-ends live at FD >= 3 so child dup2(..., 1/2) never collides
 * with an existing stdio descriptor or leaves FD_CLOEXEC set when src == dst. */
static int os_move_fd_above_stdio(int *fd) {
    if (*fd < 0 || *fd >= 3) return 0;
#ifdef F_DUPFD_CLOEXEC
    int nfd = fcntl(*fd, F_DUPFD_CLOEXEC, 3);
#else
    int nfd = fcntl(*fd, F_DUPFD, 3);
    if (nfd >= 0) {
        int flags = fcntl(nfd, F_GETFD, 0);
        if (flags >= 0) (void)fcntl(nfd, F_SETFD, flags | FD_CLOEXEC);
    }
#endif
    if (nfd < 0) return -1;
    close(*fd);
    *fd = nfd;
    return 0;
}

#if defined(__linux__) && defined(RLIMIT_NPROC)
static uint64_t os_linux_count_uid_tasks(void) {
    DIR *dir = opendir("/proc");
    if (dir == NULL) return 0U;
    uid_t my_uid = getuid();
    uint64_t total = 0U;
    struct dirent *de = NULL;
    while ((de = readdir(dir)) != NULL) {
        if (de->d_name[0] < '0' || de->d_name[0] > '9') continue;
        char spath[64];
        int n = snprintf(spath, sizeof(spath), "/proc/%.20s/status", de->d_name);
        if (n <= 0 || (size_t)n >= sizeof(spath)) continue;
        FILE *fp = fopen(spath, "r");
        if (fp == NULL) continue;
        char line[256];
        bool uid_match = false;
        uint64_t threads = 1U;
        while (fgets(line, sizeof(line), fp) != NULL) {
            if (strncmp(line, "Uid:\t", 5U) == 0) {
                unsigned long ruid = strtoul(line + 5U, NULL, 10);
                if ((uid_t)ruid == my_uid) {
                    uid_match = true;
                } else {
                    break;
                }
            } else if (strncmp(line, "Threads:\t", 9U) == 0) {
                unsigned long t = strtoul(line + 9U, NULL, 10);
                if (t > 0UL) threads = (uint64_t)t;
            }
        }
        fclose(fp);
        if (uid_match) {
            total += threads;
        }
    }
    closedir(dir);
    return total;
}
#endif

typedef struct {
    int stage;
    int err;
} posix_spawn_status_t;

enum {
    POSIX_SPAWN_STAGE_UNKNOWN = 0,
    POSIX_SPAWN_STAGE_SANDBOX = 1,
    POSIX_SPAWN_STAGE_STDIO   = 2,
    POSIX_SPAWN_STAGE_CHDIR   = 3,
    POSIX_SPAWN_STAGE_EXEC    = 4
};

enum {
    POSIX_STATUS_PENDING = 0,
    POSIX_STATUS_OK      = 1,
    POSIX_STATUS_FAILED  = 2,
    POSIX_STATUS_IOERR   = 3
};

static const char *posix_spawn_stage_label(int stage) {
    switch (stage) {
        case POSIX_SPAWN_STAGE_SANDBOX: return "sandbox setup failed";
        case POSIX_SPAWN_STAGE_STDIO:   return "stdio setup failed";
        case POSIX_SPAWN_STAGE_CHDIR:   return "chdir failed";
        case POSIX_SPAWN_STAGE_EXEC:    return "execve failed";
        default:                        return "subprocess setup failed";
    }
}

/* Async-signal-safe child -> parent status report (8 bytes <= PIPE_BUF). */
static void posix_child_report_status(int fd, int stage, int err) {
    if (fd < 0) return;
    posix_spawn_status_t st;
    st.stage = stage;
    st.err   = err;
    const unsigned char *p    = (const unsigned char *)&st;
    size_t               left = sizeof(st);
    while (left > 0U) {
        ssize_t n = write(fd, p, left);
        if (n > 0) {
            p += (size_t)n;
            left -= (size_t)n;
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
}

static int posix_status_read(int fd, unsigned char *raw, size_t *got, size_t need,
                             posix_spawn_status_t *out, int *io_errno) {
    for (;;) {
        if (*got >= need) {
            memcpy(out, raw, need);
            return POSIX_STATUS_FAILED;
        }
        ssize_t r = read(fd, raw + *got, need - *got);
        if (r > 0) {
            *got += (size_t)r;
            if (*got >= need) {
                memcpy(out, raw, need);
                return POSIX_STATUS_FAILED;
            }
            continue;
        }
        if (r == 0) {
            if (*got != 0U) {
                *io_errno = EIO;
                return POSIX_STATUS_IOERR;
            }
            return POSIX_STATUS_OK;
        }
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) return POSIX_STATUS_PENDING;
        *io_errno = errno;
        return POSIX_STATUS_IOERR;
    }
}

static bool posix_sigchld_unwaitable(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    if (sigaction(SIGCHLD, NULL, &sa) != 0) {
        return false;
    }
    if (sa.sa_handler == SIG_IGN) {
        return true;
    }
#if defined(SA_NOCLDWAIT)
    if ((sa.sa_flags & SA_NOCLDWAIT) != 0) {
        return true;
    }
#endif
    return false;
}

fci_status_t fci_proc_run(const fci_proc_spec_t *spec, fci_proc_result_t *res, fci_err_t *err) {
    if (spec == NULL || res == NULL || spec->argv == NULL || spec->argc == 0 || spec->argv[0] == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid subprocess spec");
    }
    if (spec->env_count > 0U) {
        if (spec->env == NULL) {
            return fci_err_set(err, FCI_ERR_INVAL, "NULL env array with non-zero env_count");
        }
        for (size_t i = 0; i < spec->env_count; ++i) {
            if (spec->env[i].key == NULL || spec->env[i].key[0] == '\0' ||
                strchr(spec->env[i].key, '=') != NULL || spec->env[i].val == NULL) {
                return fci_err_set(err, FCI_ERR_INVAL, "invalid env override entry");
            }
        }
    }
    memset(res, 0, sizeof(*res));
    uint64_t t0 = fci_now_ns();

    const char *path_env = NULL;
    char **child_env     = build_posix_env(spec->env, spec->env_count, spec->clear_env, &path_env);
    if (child_env == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory building child environment");
    }

    char exe_path[FCI_MAX_PATH];
    if (!resolve_executable(spec->argv[0], spec->cwd, path_env, exe_path)) {
        free_posix_env(child_env);
        return fci_err_set(err, FCI_ERR_SPAWN, "executable not found: %s", spec->argv[0]);
    }

    /* Prepare NUL-terminated argv copy for execve */
    char **child_argv = (char **)calloc(spec->argc + 1U, sizeof(char *));
    if (child_argv == NULL) {
        free_posix_env(child_env);
        return fci_err_set(err, FCI_ERR_NOMEM, "out of memory building child argv");
    }
    for (size_t i = 0; i < spec->argc; ++i) {
        child_argv[i] = strdup(spec->argv[i]);
        if (child_argv[i] == NULL) {
            for (size_t j = 0; j < i; ++j) free(child_argv[j]);
            free(child_argv);
            free_posix_env(child_env);
            return fci_err_set(err, FCI_ERR_NOMEM, "out of memory duplicating argv");
        }
    }

    int out_pipe[2]    = {-1, -1};
    int err_pipe[2]    = {-1, -1};
    int status_pipe[2] = {-1, -1};
    (void)pthread_mutex_lock(&g_posix_spawn_mu);
    if (posix_sigchld_unwaitable()) {
        (void)pthread_mutex_unlock(&g_posix_spawn_mu);
        for (size_t i = 0; i < spec->argc; ++i) free(child_argv[i]);
        free(child_argv);
        free_posix_env(child_env);
        return fci_err_set(err, FCI_ERR_SPAWN,
                           "cannot wait for child: SIGCHLD is ignored or SA_NOCLDWAIT is set");
    }
    if (!spec->inherit_stdio) {
        if (os_pipe_cloexec(out_pipe) != 0 ||
            os_move_fd_above_stdio(&out_pipe[1]) != 0) {
            int saved_errno = errno;
            if (out_pipe[0] >= 0) close(out_pipe[0]);
            if (out_pipe[1] >= 0) close(out_pipe[1]);
            (void)pthread_mutex_unlock(&g_posix_spawn_mu);
            for (size_t i = 0; i < spec->argc; ++i) free(child_argv[i]);
            free(child_argv);
            free_posix_env(child_env);
            return fci_err_set(err, FCI_ERR_SPAWN, "pipe stdout failed: %s", strerror(saved_errno));
        }
        if (!spec->merge_stderr) {
            if (os_pipe_cloexec(err_pipe) != 0 ||
                os_move_fd_above_stdio(&err_pipe[1]) != 0) {
                int saved_errno = errno;
                close(out_pipe[0]); close(out_pipe[1]);
                if (err_pipe[0] >= 0) close(err_pipe[0]);
                if (err_pipe[1] >= 0) close(err_pipe[1]);
                (void)pthread_mutex_unlock(&g_posix_spawn_mu);
                for (size_t i = 0; i < spec->argc; ++i) free(child_argv[i]);
                free(child_argv);
                free_posix_env(child_env);
                return fci_err_set(err, FCI_ERR_SPAWN, "pipe stderr failed: %s", strerror(saved_errno));
            }
        }
    }
    /* Status pipe is always created so chdir/execve failures (and sandbox
     * setup errors when enabled) reach the parent as FCI_ERR_SPAWN instead of
     * being indistinguishable from a child exiting 126/127. */
    if (os_pipe_cloexec(status_pipe) != 0 ||
        os_move_fd_above_stdio(&status_pipe[1]) != 0) {
        int saved_errno = errno;
        if (out_pipe[0] >= 0) { close(out_pipe[0]); close(out_pipe[1]); }
        if (err_pipe[0] >= 0) { close(err_pipe[0]); close(err_pipe[1]); }
        if (status_pipe[0] >= 0) close(status_pipe[0]);
        if (status_pipe[1] >= 0) close(status_pipe[1]);
        (void)pthread_mutex_unlock(&g_posix_spawn_mu);
        for (size_t i = 0; i < spec->argc; ++i) free(child_argv[i]);
        free(child_argv);
        free_posix_env(child_env);
        return fci_err_set(err, FCI_ERR_SPAWN, "status pipe failed: %s", strerror(saved_errno));
    }

    struct rlimit rl_core, rl_fsize, rl_cpu, rl_nofile;
    bool has_rl_core = false, has_rl_fsize = false, has_rl_cpu = false, has_rl_nofile = false;
#if defined(RLIMIT_NPROC)
    struct rlimit rl_nproc;
    bool has_rl_nproc = false;
    memset(&rl_nproc, 0, sizeof(rl_nproc));
#endif
#if defined(RLIMIT_AS) && !FCI_HAS_SANITIZER_OR_FILC
    struct rlimit rl_as;
    bool has_rl_as = false;
#endif
    memset(&rl_core, 0, sizeof(rl_core));
    memset(&rl_fsize, 0, sizeof(rl_fsize));
    memset(&rl_cpu, 0, sizeof(rl_cpu));
    memset(&rl_nofile, 0, sizeof(rl_nofile));
#if defined(RLIMIT_AS) && !FCI_HAS_SANITIZER_OR_FILC
    memset(&rl_as, 0, sizeof(rl_as));
#endif
    if (spec->sandbox.enable) {
        struct rlimit cur;
        if (spec->sandbox.disable_core) {
            rl_core.rlim_cur = 0;
            rl_core.rlim_max = 0;
            has_rl_core      = true;
        }
        if (spec->sandbox.max_fsize_bytes > 0U && getrlimit(RLIMIT_FSIZE, &cur) == 0) {
            uint64_t want = spec->sandbox.max_fsize_bytes;
            if (cur.rlim_max != RLIM_INFINITY && want > (uint64_t)cur.rlim_max) {
                want = (uint64_t)cur.rlim_max;
            }
            rl_fsize.rlim_cur = (rlim_t)want;
            rl_fsize.rlim_max = (rlim_t)want;
            has_rl_fsize      = true;
        }
        if (spec->sandbox.max_cpu_sec > 0U && getrlimit(RLIMIT_CPU, &cur) == 0) {
            uint64_t want = (uint64_t)spec->sandbox.max_cpu_sec;
            if (cur.rlim_max != RLIM_INFINITY && want > (uint64_t)cur.rlim_max) {
                want = (uint64_t)cur.rlim_max;
            }
            rl_cpu.rlim_cur = (rlim_t)want;
            rl_cpu.rlim_max = (rlim_t)want;
            has_rl_cpu      = true;
        }
        if (spec->sandbox.max_open_files >= 32U && getrlimit(RLIMIT_NOFILE, &cur) == 0) {
            uint64_t want = (uint64_t)spec->sandbox.max_open_files;
            if (cur.rlim_max != RLIM_INFINITY && want > (uint64_t)cur.rlim_max) {
                want = (uint64_t)cur.rlim_max;
            }
            rl_nofile.rlim_cur = (rlim_t)want;
            rl_nofile.rlim_max = (rlim_t)want;
            has_rl_nofile      = true;
        }
#if defined(RLIMIT_NPROC)
        if (spec->sandbox.max_procs > 0U && getrlimit(RLIMIT_NPROC, &cur) == 0) {
            uint64_t want = (uint64_t)spec->sandbox.max_procs;
#  if defined(__linux__)
            /* RLIMIT_NPROC on Linux counts all threads of the real UID. Account
             * for the UID's existing tasks plus a small margin so the limit caps
             * fork bombs without starving the compiler on busy multi-threaded hosts. */
            uint64_t existing = os_linux_count_uid_tasks();
            if (existing > 0U) {
                want = existing + (uint64_t)spec->sandbox.max_procs + 8U;
            } else if (want < 512U) {
                want = 512U;
            }
#  else
            if (want < 512U) {
                want = 512U;
            }
#  endif
            if (cur.rlim_max != RLIM_INFINITY && want > (uint64_t)cur.rlim_max) {
                want = (uint64_t)cur.rlim_max;
            }
            rl_nproc.rlim_cur = (rlim_t)want;
            rl_nproc.rlim_max = (rlim_t)want;
            has_rl_nproc      = true;
        }
#endif
#if defined(RLIMIT_AS) && !FCI_HAS_SANITIZER_OR_FILC
        if (spec->sandbox.max_mem_bytes > 0U && getrlimit(RLIMIT_AS, &cur) == 0) {
            uint64_t want = spec->sandbox.max_mem_bytes;
            if (cur.rlim_max != RLIM_INFINITY && want > (uint64_t)cur.rlim_max) {
                want = (uint64_t)cur.rlim_max;
            }
            rl_as.rlim_cur = (rlim_t)want;
            rl_as.rlim_max = (rlim_t)want;
            has_rl_as      = true;
        }
#endif
    }

    int devnull_fd = -1;
    if (!spec->inherit_stdio) {
        devnull_fd = open("/dev/null", O_RDONLY);
        if (devnull_fd < 0 ||
            os_move_fd_above_stdio(&devnull_fd) != 0 ||
            fcntl(devnull_fd, F_SETFD, FD_CLOEXEC) < 0) {
            int saved_errno = errno;
            if (devnull_fd >= 0) close(devnull_fd);
            if (out_pipe[0] >= 0) { close(out_pipe[0]); close(out_pipe[1]); }
            if (err_pipe[0] >= 0) { close(err_pipe[0]); close(err_pipe[1]); }
            if (status_pipe[0] >= 0) { close(status_pipe[0]); close(status_pipe[1]); }
            (void)pthread_mutex_unlock(&g_posix_spawn_mu);
            for (size_t i = 0; i < spec->argc; ++i) free(child_argv[i]);
            free(child_argv);
            free_posix_env(child_env);
            return fci_err_set(err, FCI_ERR_SPAWN,
                               "redirect stdin to /dev/null failed: %s",
                               strerror(saved_errno));
        }
    }

    pid_t pid = fork();
    if (pid < 0) {
        int saved_errno = errno;
        if (devnull_fd >= 0) close(devnull_fd);
        if (out_pipe[0] >= 0) { close(out_pipe[0]); close(out_pipe[1]); }
        if (err_pipe[0] >= 0) { close(err_pipe[0]); close(err_pipe[1]); }
        if (status_pipe[0] >= 0) { close(status_pipe[0]); close(status_pipe[1]); }
        (void)pthread_mutex_unlock(&g_posix_spawn_mu);
        for (size_t i = 0; i < spec->argc; ++i) free(child_argv[i]);
        free(child_argv);
        free_posix_env(child_env);
        return fci_err_set(err, FCI_ERR_SPAWN, "fork failed: %s", strerror(saved_errno));
    }

    if (pid == 0) {
        /* Async-signal-safe child path only. Capture mode puts the job in its
         * own process group so a timeout can terminate descendants that inherit
         * stdout/stderr. inherit_stdio stays in the caller's group to preserve
         * terminal/job control and signal semantics. */
        if (!spec->inherit_stdio) {
            (void)setpgid(0, 0);
        }
        if (out_pipe[0] >= 0) close(out_pipe[0]);
        if (err_pipe[0] >= 0) close(err_pipe[0]);
        if (status_pipe[0] >= 0) close(status_pipe[0]);
        if (!spec->inherit_stdio) {
            /* Captured children must not consume the parent's stdin (or block
             * reading an interactive terminal): mirror Windows' NUL stdin. */
            if (devnull_fd >= 0) {
                if (dup2(devnull_fd, STDIN_FILENO) < 0) {
                    int dup_errno = errno;
                    posix_child_report_status(status_pipe[1], POSIX_SPAWN_STAGE_STDIO,
                                              dup_errno);
                    _exit(126);
                }
                if (devnull_fd > STDIN_FILENO) close(devnull_fd);
            }
            if (dup2(out_pipe[1], STDOUT_FILENO) < 0) {
                int dup_errno = errno;
                posix_child_report_status(status_pipe[1], POSIX_SPAWN_STAGE_STDIO, dup_errno);
                _exit(126);
            }
            int err_src = spec->merge_stderr ? out_pipe[1] : err_pipe[1];
            if (dup2(err_src, STDERR_FILENO) < 0) {
                int dup_errno = errno;
                posix_child_report_status(status_pipe[1], POSIX_SPAWN_STAGE_STDIO, dup_errno);
                _exit(126);
            }
            if (out_pipe[1] >= 0) close(out_pipe[1]);
            if (err_pipe[1] >= 0) close(err_pipe[1]);
        }
        if (spec->sandbox.enable) {
            int sb_fail_errno = 0;
            if (has_rl_core && setrlimit(RLIMIT_CORE, &rl_core) != 0) {
                sb_fail_errno = errno;
            } else if (has_rl_fsize && setrlimit(RLIMIT_FSIZE, &rl_fsize) != 0) {
                sb_fail_errno = errno;
            } else if (has_rl_cpu && setrlimit(RLIMIT_CPU, &rl_cpu) != 0) {
                sb_fail_errno = errno;
            } else if (has_rl_nofile && setrlimit(RLIMIT_NOFILE, &rl_nofile) != 0) {
                sb_fail_errno = errno;
            }
#if defined(RLIMIT_NPROC)
            else if (has_rl_nproc && setrlimit(RLIMIT_NPROC, &rl_nproc) != 0) {
                sb_fail_errno = errno;
            }
#endif
#if defined(RLIMIT_AS) && !FCI_HAS_SANITIZER_OR_FILC
            else if (has_rl_as && setrlimit(RLIMIT_AS, &rl_as) != 0) {
                sb_fail_errno = errno;
            }
#endif
#if defined(__linux__) && defined(PR_SET_NO_NEW_PRIVS)
            else if (spec->sandbox.no_new_privs &&
                     prctl(PR_SET_NO_NEW_PRIVS, 1L, 0L, 0L, 0L) != 0) {
                sb_fail_errno = errno;
            }
#endif
            if (sb_fail_errno != 0) {
                posix_child_report_status(status_pipe[1], POSIX_SPAWN_STAGE_SANDBOX,
                                          sb_fail_errno);
                _exit(126);
            }
        }
        if (spec->cwd != NULL && spec->cwd[0] != '\0') {
            if (chdir(spec->cwd) != 0) {
                int chdir_errno = errno;
                posix_child_report_status(status_pipe[1], POSIX_SPAWN_STAGE_CHDIR,
                                          chdir_errno);
                _exit(126);
            }
        }
        (void)execve(exe_path, child_argv, child_env);
        {
            int exec_errno = errno;
            posix_child_report_status(status_pipe[1], POSIX_SPAWN_STAGE_EXEC, exec_errno);
        }
        _exit(127);
    }

    /* Parent: close our write ends before releasing the spawn lock so a
     * concurrent fork cannot inherit them. */
    if (devnull_fd >= 0) close(devnull_fd);
    bool own_pgid = !spec->inherit_stdio;
    if (own_pgid) {
        (void)setpgid(pid, pid);
    }
    if (out_pipe[1] >= 0) { close(out_pipe[1]); out_pipe[1] = -1; }
    if (err_pipe[1] >= 0) { close(err_pipe[1]); err_pipe[1] = -1; }
    if (status_pipe[1] >= 0) { close(status_pipe[1]); status_pipe[1] = -1; }
    (void)pthread_mutex_unlock(&g_posix_spawn_mu);

    if (out_pipe[0] >= 0) set_nonblock(out_pipe[0]);
    if (err_pipe[0] >= 0) set_nonblock(err_pipe[0]);
    if (status_pipe[0] >= 0) set_nonblock(status_pipe[0]);

    size_t    limit   = (spec->max_output_bytes > 0) ? spec->max_output_bytes : FCI_MAX_LOG_BYTES;
    cap_buf_t out_buf = {NULL, 0, 0, limit, false};
    cap_buf_t err_buf = {NULL, 0, 0, limit, false};

    uint64_t deadline_ns = (spec->timeout_ms > 0) ? (t0 + spec->timeout_ms * 1000000ULL) : 0;
    bool     killed_term = false;
    bool     hard_stop   = false;
    uint64_t kill_at_ns  = 0;

    int           status = 0;
    struct rusage ru;
    memset(&ru, 0, sizeof(ru));
    bool reaped       = false;
    int  wait_errno   = 0;
    bool spawn_failed = false;
    int  spawn_stage  = POSIX_SPAWN_STAGE_UNKNOWN;
    int  spawn_errno  = 0;
    bool status_done  = (status_pipe[0] < 0);
    unsigned char status_raw[sizeof(posix_spawn_status_t)];
    size_t        status_got = 0U;
    posix_spawn_status_t status_msg;
    memset(&status_msg, 0, sizeof(status_msg));

    while (!reaped || out_pipe[0] >= 0 || err_pipe[0] >= 0) {
        if (deadline_ns > 0) {
            uint64_t now = fci_now_ns();
            if (now >= deadline_ns) {
                res->timed_out = true;
                if (reaped) {
                    /* Main child is already reaped; do not signal pid/pgid because
                     * the OS may have recycled pid. Drop open pipes directly. */
                    hard_stop = true;
                } else if (!killed_term) {
                    if (own_pgid) (void)kill(-pid, SIGTERM);
                    (void)kill(pid, SIGTERM);
                    killed_term = true;
                    kill_at_ns  = now + 200000000ULL; /* 200ms grace */
                } else if (now >= kill_at_ns) {
                    if (own_pgid) (void)kill(-pid, SIGKILL);
                    (void)kill(pid, SIGKILL);
                    if (now >= kill_at_ns + 200000000ULL) hard_stop = true;
                }
            }
        }
        if (hard_stop) {
            /* A descendant escaped the group and still holds the capture pipes. */
            if (out_pipe[0] >= 0) { close(out_pipe[0]); out_pipe[0] = -1; }
            if (err_pipe[0] >= 0) { close(err_pipe[0]); err_pipe[0] = -1; }
            break;
        }

        struct pollfd pfds[3];
        nfds_t        nfds = 0;
        int           out_idx = -1, err_idx = -1, status_idx = -1;
        if (out_pipe[0] >= 0) {
            out_idx           = (int)nfds;
            pfds[nfds].fd     = out_pipe[0];
            pfds[nfds].events = POLLIN;
            nfds++;
        }
        if (err_pipe[0] >= 0) {
            err_idx           = (int)nfds;
            pfds[nfds].fd     = err_pipe[0];
            pfds[nfds].events = POLLIN;
            nfds++;
        }
        if (!status_done && status_pipe[0] >= 0) {
            status_idx        = (int)nfds;
            pfds[nfds].fd     = status_pipe[0];
            pfds[nfds].events = POLLIN;
            nfds++;
        }

        if (nfds > 0) {
            int pto = (deadline_ns > 0) ? 25 : 100;
            int pr  = poll(pfds, nfds, pto);
            if (pr > 0) {
                char chunk[8192];
                if (status_idx >= 0 &&
                    (pfds[status_idx].revents & (POLLIN | POLLHUP | POLLERR))) {
                    int io_err = 0;
                    int sr = posix_status_read(status_pipe[0], status_raw, &status_got,
                                               sizeof(status_raw), &status_msg, &io_err);
                    if (sr == POSIX_STATUS_OK) {
                        close(status_pipe[0]);
                        status_pipe[0] = -1;
                        status_done = true;
                    } else if (sr == POSIX_STATUS_FAILED) {
                        spawn_failed = true;
                        spawn_stage  = status_msg.stage;
                        spawn_errno  = status_msg.err;
                    } else if (sr == POSIX_STATUS_IOERR) {
                        spawn_failed = true;
                        spawn_stage  = POSIX_SPAWN_STAGE_UNKNOWN;
                        spawn_errno  = io_err;
                    }
                }
                if (!spawn_failed && out_idx >= 0 &&
                    (pfds[out_idx].revents & (POLLIN | POLLHUP | POLLERR))) {
                    for (;;) {
                        ssize_t r = read(out_pipe[0], chunk, sizeof(chunk));
                        if (r > 0) {
                            cap_buf_append(&out_buf, chunk, (size_t)r);
                        } else if (r == 0) {
                            close(out_pipe[0]);
                            out_pipe[0] = -1;
                            break;
                        } else {
                            if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                                close(out_pipe[0]);
                                out_pipe[0] = -1;
                            }
                            break;
                        }
                    }
                }
                if (!spawn_failed && err_idx >= 0 &&
                    (pfds[err_idx].revents & (POLLIN | POLLHUP | POLLERR))) {
                    for (;;) {
                        ssize_t r = read(err_pipe[0], chunk, sizeof(chunk));
                        if (r > 0) {
                            cap_buf_append(&err_buf, chunk, (size_t)r);
                        } else if (r == 0) {
                            close(err_pipe[0]);
                            err_pipe[0] = -1;
                            break;
                        } else {
                            if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                                close(err_pipe[0]);
                                err_pipe[0] = -1;
                            }
                            break;
                        }
                    }
                }
            }
        } else if (!reaped && deadline_ns > 0) {
            struct timespec nap = {0, 10000000L}; /* 10ms */
            (void)nanosleep(&nap, NULL);
        }

        if (spawn_failed) {
            break;
        }
        if (!reaped) {
            int   wflags = (nfds > 0 || deadline_ns > 0) ? WNOHANG : 0;
            pid_t w      = wait4(pid, &status, wflags, &ru);
            if (w == pid) {
                reaped = true;
            } else if (w < 0 && errno != EINTR) {
                wait_errno = errno;
                break;
            }
        }
    }

    if (out_pipe[0] >= 0) close(out_pipe[0]);
    if (err_pipe[0] >= 0) close(err_pipe[0]);
    if (status_pipe[0] >= 0) {
        if (!spawn_failed && !status_done) {
            int io_err = 0;
            int sr = posix_status_read(status_pipe[0], status_raw, &status_got,
                                       sizeof(status_raw), &status_msg, &io_err);
            if (sr == POSIX_STATUS_FAILED) {
                spawn_failed = true;
                spawn_stage  = status_msg.stage;
                spawn_errno  = status_msg.err;
            } else if (sr == POSIX_STATUS_IOERR && status_got > 0U) {
                spawn_failed = true;
                spawn_stage  = POSIX_SPAWN_STAGE_UNKNOWN;
                spawn_errno  = io_err;
            }
        }
        close(status_pipe[0]);
        status_pipe[0] = -1;
    }

    if (spawn_failed) {
        /* Child reports setup/chdir/exec failures immediately before exiting. */
        int tmp_status = 0;
        while (wait4(pid, &tmp_status, 0, NULL) < 0 && errno == EINTR) {}
        free(out_buf.data);
        free(err_buf.data);
        for (size_t i = 0; i < spec->argc; ++i) free(child_argv[i]);
        free(child_argv);
        free_posix_env(child_env);
        return fci_err_set(err, FCI_ERR_SPAWN, "%s: %s",
                           posix_spawn_stage_label(spawn_stage), strerror(spawn_errno));
    }

    if (!reaped && wait_errno == 0) {
        if (hard_stop) {
            if (own_pgid) (void)kill(-pid, SIGKILL);
            (void)kill(pid, SIGKILL);
        }
        for (;;) {
            pid_t w = wait4(pid, &status, 0, &ru);
            if (w == pid) {
                reaped = true;
                break;
            }
            if (w < 0 && errno == EINTR) {
                continue;
            }
            wait_errno = (w < 0) ? errno : ECHILD;
            break;
        }
    }
    if (wait_errno != 0) {
        free(out_buf.data);
        free(err_buf.data);
        for (size_t i = 0; i < spec->argc; ++i) free(child_argv[i]);
        free(child_argv);
        free_posix_env(child_env);
        return fci_err_set(err, FCI_ERR_SPAWN, "wait for child failed: %s",
                           strerror(wait_errno));
    }

    for (size_t i = 0; i < spec->argc; ++i) free(child_argv[i]);
    free(child_argv);
    free_posix_env(child_env);

    if (!reaped) {
        res->exit_code = res->timed_out ? 124 : -1;
    } else if (WIFEXITED(status)) {
        res->exit_code = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        res->term_signal = WTERMSIG(status);
        res->exit_code   = 128 + res->term_signal;
    } else {
        res->exit_code = -1;
    }

    res->user_us = (uint64_t)ru.ru_utime.tv_sec * 1000000ULL + (uint64_t)ru.ru_utime.tv_usec;
    res->sys_us  = (uint64_t)ru.ru_stime.tv_sec * 1000000ULL + (uint64_t)ru.ru_stime.tv_usec;
#if defined(FCI_OS_MACOS)
    res->peak_rss_kb = (uint64_t)ru.ru_maxrss / 1024ULL;
#else
    res->peak_rss_kb = (uint64_t)ru.ru_maxrss;
#endif
    res->stdout_buf       = out_buf.data;
    res->stdout_len       = out_buf.len;
    res->stderr_buf       = err_buf.data;
    res->stderr_len       = err_buf.len;
    res->output_truncated = out_buf.truncated || err_buf.truncated;
    res->duration_ns      = fci_now_ns() - t0;
    return FCI_OK;
}
#endif

/* ============================================================================
 * Deterministic Effective Process Environment Snapshot
 * ============================================================================ */

static int cmp_env_snap_kv(const void *a, const void *b) {
    const fci_env_kv_t *ea = (const fci_env_kv_t *)a;
    const fci_env_kv_t *eb = (const fci_env_kv_t *)b;
#if defined(FCI_OS_WINDOWS)
    int ci = _stricmp(ea->key, eb->key);
    if (ci != 0) {
        return ci;
    }
#endif
    int c = strcmp(ea->key, eb->key);
    if (c != 0) {
        return c;
    }
    return strcmp(ea->val, eb->val);
}

static bool env_snap_push(fci_env_snapshot_t *snap, size_t *cap,
                          const char *key, size_t klen,
                          const char *val, size_t vlen) {
    if (snap->count == *cap) {
        size_t        ncap = (*cap == 0U) ? 64U : (*cap * 2U);
        fci_env_kv_t *ne   = (fci_env_kv_t *)realloc(snap->entries, ncap * sizeof(fci_env_kv_t));
        if (ne == NULL) {
            return false;
        }
        snap->entries = ne;
        char **ns = (char **)realloc(snap->storage, ncap * sizeof(char *));
        if (ns == NULL) {
            return false;
        }
        snap->storage = ns;
        *cap          = ncap;
    }
    char *buf = (char *)malloc(klen + 1U + vlen + 1U);
    if (buf == NULL) {
        return false;
    }
    memcpy(buf, key, klen);
    buf[klen] = '\0';
    memcpy(buf + klen + 1U, val, vlen);
    buf[klen + 1U + vlen] = '\0';

    snap->storage[snap->storage_count++] = buf;
    snap->entries[snap->count].key       = buf;
    snap->entries[snap->count].val       = buf + klen + 1U;
    snap->count++;
    return true;
}

void fci_env_snapshot_free(fci_env_snapshot_t *snap) {
    if (snap == NULL) {
        return;
    }
    for (size_t i = 0; i < snap->storage_count; ++i) {
        free(snap->storage[i]);
    }
    free(snap->storage);
    free(snap->entries);
    memset(snap, 0, sizeof(*snap));
}

fci_status_t fci_env_snapshot_build(const fci_env_kv_t *overrides, size_t override_count,
                                    fci_env_snapshot_t *out, fci_err_t *err) {
    if (out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid env snapshot output");
    }
    memset(out, 0, sizeof(*out));
    size_t cap = 0;

#if defined(FCI_OS_WINDOWS)
    wchar_t *cur = GetEnvironmentStringsW();
    if (cur != NULL) {
        for (const wchar_t *wp = cur; *wp != L'\0'; wp += wcslen(wp) + 1U) {
            char *entry = fci_win_wide_to_utf8(wp);
            if (entry == NULL) {
                FreeEnvironmentStringsW(cur);
                fci_env_snapshot_free(out);
                return fci_err_set(err, FCI_ERR_NOMEM, "OOM snapshotting environment");
            }
            const char *eq = strchr(entry, '=');
            if (eq == NULL || eq == entry) {
                free(entry);
                continue; /* skip malformed or drive-cwd pseudo-entries (=C:) */
            }
            size_t klen = (size_t)(eq - entry);
            bool   overridden = false;
            for (size_t i = 0; i < override_count; ++i) {
                if (overrides[i].key != NULL &&
                    strlen(overrides[i].key) == klen &&
                    _strnicmp(entry, overrides[i].key, klen) == 0) {
                    overridden = true;
                    break;
                }
            }
            if (!overridden) {
                const char *val = eq + 1;
                if (!env_snap_push(out, &cap, entry, klen, val, strlen(val))) {
                    free(entry);
                    FreeEnvironmentStringsW(cur);
                    fci_env_snapshot_free(out);
                    return fci_err_set(err, FCI_ERR_NOMEM, "OOM snapshotting environment");
                }
            }
            free(entry);
        }
        FreeEnvironmentStringsW(cur);
    }
#else
    if (environ != NULL) {
        for (size_t i = 0; environ[i] != NULL; ++i) {
            const char *entry = environ[i];
            const char *eq    = strchr(entry, '=');
            if (eq == NULL || eq == entry) {
                continue;
            }
            size_t klen = (size_t)(eq - entry);
            bool   overridden = false;
            for (size_t j = 0; j < override_count; ++j) {
                if (overrides[j].key != NULL &&
                    strlen(overrides[j].key) == klen &&
                    memcmp(entry, overrides[j].key, klen) == 0) {
                    overridden = true;
                    break;
                }
            }
            if (!overridden) {
                const char *val = eq + 1;
                if (!env_snap_push(out, &cap, entry, klen, val, strlen(val))) {
                    fci_env_snapshot_free(out);
                    return fci_err_set(err, FCI_ERR_NOMEM, "OOM snapshotting environment");
                }
            }
        }
    }
#endif

    for (size_t i = 0; i < override_count; ++i) {
        if (overrides[i].key == NULL || overrides[i].key[0] == '\0') {
            continue;
        }
        const char *val = (overrides[i].val != NULL) ? overrides[i].val : "";
        if (!env_snap_push(out, &cap,
                           overrides[i].key, strlen(overrides[i].key),
                           val, strlen(val))) {
            fci_env_snapshot_free(out);
            return fci_err_set(err, FCI_ERR_NOMEM, "OOM snapshotting environment overrides");
        }
    }

    if (out->count > 1U) {
        qsort(out->entries, out->count, sizeof(fci_env_kv_t), cmp_env_snap_kv);
    }
    return FCI_OK;
}

