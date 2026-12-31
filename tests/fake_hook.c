/* FastCi - configurable mock dependency-scan hook (test fixture).
 * Implements the strict hook stdout JSON protocol via argv flags only; no shell
 * or external tools are required. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L
#endif

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <process.h>
#  include <windows.h>
static void fake_hook_sleep_ms(unsigned ms) { Sleep(ms); }
#else
#  include <time.h>
#  include <unistd.h>
static void fake_hook_sleep_ms(unsigned ms) {
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000U);
    ts.tv_nsec = (long)((ms % 1000U) * 1000000U);
    (void)nanosleep(&ts, NULL);
}
#endif

static void json_put_string(const char *s) {
    (void)putchar('"');
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; ++p) {
        unsigned char c = *p;
        if (c == '"' || c == '\\') {
            (void)putchar('\\');
            (void)putchar((int)c);
        } else if (c == '\b') {
            (void)fputs("\\b", stdout);
        } else if (c == '\f') {
            (void)fputs("\\f", stdout);
        } else if (c == '\n') {
            (void)fputs("\\n", stdout);
        } else if (c == '\r') {
            (void)fputs("\\r", stdout);
        } else if (c == '\t') {
            (void)fputs("\\t", stdout);
        } else if (c < 0x20U) {
            (void)printf("\\u%04x", (unsigned)c);
        } else {
            (void)putchar((int)c);
        }
    }
    (void)putchar('"');
}

static void emit_json(const char *const *deps, size_t ndeps,
                      const char *const *digests, size_t ndigests,
                      bool cacheable, const char *reason) {
    (void)fputs("{\"dependencies\":[", stdout);
    for (size_t i = 0U; i < ndeps; ++i) {
        if (i > 0U) (void)putchar(',');
        json_put_string(deps[i]);
    }
    (void)fputs("],\"cacheable\":", stdout);
    (void)fputs(cacheable ? "true" : "false", stdout);
    (void)fputs(",\"digest_inputs\":[", stdout);
    for (size_t i = 0U; i < ndigests; ++i) {
        if (i > 0U) (void)putchar(',');
        json_put_string(digests[i]);
    }
    (void)putchar(']');
    if (reason != NULL && reason[0] != '\0') {
        (void)fputs(",\"reason\":", stdout);
        json_put_string(reason);
    }
    (void)fputs("}\n", stdout);
    (void)fflush(stdout);
}

static bool env_is_set(const char *name) {
    const char *v = getenv(name);
    return v != NULL && v[0] != '\0';
}

static bool env_equals(const char *name, const char *want) {
    const char *v = getenv(name);
    return v != NULL && strcmp(v, want) == 0;
}

static void spawn_marker_child(const char *self, const char *marker, unsigned sleep_ms) {
    (void)self;
    char sleep_buf[32];
    (void)snprintf(sleep_buf, sizeof(sleep_buf), "%u", sleep_ms);
#if defined(_WIN32)
    (void)_spawnl(_P_NOWAIT, self, self, "--mode", "delayed-marker",
                  "--marker", marker, "--sleep-ms", sleep_buf, (char *)NULL);
#else
    pid_t pid = fork();
    if (pid == 0) {
        fake_hook_sleep_ms(sleep_ms);
        FILE *fp = fopen(marker, "wb");
        if (fp != NULL) {
            (void)fwrite("marker\n", 1U, 7U, fp);
            (void)fclose(fp);
        }
        _exit(0);
    }
#endif
}

int main(int argc, char **argv) {
    const char *mode = "valid";
    const char *deps[32];
    size_t      ndeps = 0U;
    const char *digests[16];
    size_t      ndigests = 0U;
    const char *marker = NULL;
    const char *reason = "";
    unsigned    sleep_ms = 0U;
    int         code = 7;
    bool        cacheable = true;
    for (int i = 1; i < argc; ++i) {
        const char *a = argv[i];
        if (strcmp(a, "--mode") == 0 && i + 1 < argc) {
            mode = argv[++i];
        } else if (strcmp(a, "--dep") == 0 && i + 1 < argc) {
            if (ndeps < sizeof(deps) / sizeof(deps[0])) {
                deps[ndeps++] = argv[++i];
            } else {
                i++;
            }
        } else if (strcmp(a, "--digest") == 0 && i + 1 < argc) {
            if (ndigests < sizeof(digests) / sizeof(digests[0])) {
                digests[ndigests++] = argv[++i];
            } else {
                i++;
            }
        } else if (strcmp(a, "--marker") == 0 && i + 1 < argc) {
            marker = argv[++i];
        } else if (strcmp(a, "--reason") == 0 && i + 1 < argc) {
            reason = argv[++i];
        } else if (strcmp(a, "--sleep-ms") == 0 && i + 1 < argc) {
            sleep_ms = (unsigned)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(a, "--code") == 0 && i + 1 < argc) {
            code = (int)strtol(argv[++i], NULL, 10);
        } else if (strcmp(a, "--cacheable") == 0 && i + 1 < argc) {
            const char *v = argv[++i];
            cacheable = (strcmp(v, "0") != 0 && strcmp(v, "false") != 0);
        }
    }

    if (strcmp(mode, "valid") == 0) {
        emit_json(deps, ndeps, digests, ndigests, cacheable, reason);
        return 0;
    }
    if (strcmp(mode, "sleep-valid") == 0) {
        fake_hook_sleep_ms(sleep_ms);
        emit_json(deps, ndeps, digests, ndigests, cacheable, reason);
        return 0;
    }
    if (strcmp(mode, "invalid-json") == 0) {
        (void)fputs("this is not json\n", stdout);
        (void)fflush(stdout);
        return 0;
    }
    if (strcmp(mode, "unknown-field") == 0) {
        (void)fputs("{\"dependencies\":[],\"unknown\":1}\n", stdout);
        (void)fflush(stdout);
        return 0;
    }
    if (strcmp(mode, "missing-deps") == 0) {
        (void)fputs("{\"cacheable\":true}\n", stdout);
        (void)fflush(stdout);
        return 0;
    }
    if (strcmp(mode, "huge") == 0) {
        (void)fputs("{\"dependencies\":[\"", stdout);
        for (unsigned i = 0U; i < 4096U; ++i) {
            (void)fputc('a', stdout);
        }
        (void)fputs("\"]}\n", stdout);
        (void)fflush(stdout);
        return 0;
    }
    if (strcmp(mode, "huge-stderr") == 0) {
        for (unsigned i = 0U; i < 4096U; ++i) {
            (void)fputc('e', stderr);
        }
        emit_json(deps, ndeps, digests, ndigests, cacheable, reason);
        return 0;
    }
    if (strcmp(mode, "fail") == 0) {
        (void)fputs("fake_hook: deliberate failure\n", stderr);
        (void)fflush(stderr);
        return code;
    }
    if (strcmp(mode, "hang") == 0) {
        if (marker != NULL) {
            spawn_marker_child(argv[0], marker, 800U);
        }
        fake_hook_sleep_ms(10000U);
        return 0;
    }
    if (strcmp(mode, "delayed-marker") == 0) {
        fake_hook_sleep_ms(sleep_ms);
        if (marker != NULL) {
            FILE *fp = fopen(marker, "wb");
            if (fp != NULL) {
                (void)fwrite("marker\n", 1U, 7U, fp);
                (void)fclose(fp);
            }
        }
        return 0;
    }
    if (strcmp(mode, "env-check") == 0) {
        static const char *const k_forbidden[] = {
            "FASTCI_TEST_SECRET", "FASTCI_REMOTE_TOKEN", "FASTCI_REMOTE_READ_TOKEN",
            "FASTCI_REMOTE_SIGN_KEY", "FASTCI_DIST_TOKEN", "FASTCI_DIST_CAS_TOKEN"
        };
        for (size_t i = 0U; i < sizeof(k_forbidden) / sizeof(k_forbidden[0]); ++i) {
            if (getenv(k_forbidden[i]) != NULL) {
                (void)fprintf(stderr, "fake_hook: leaked env %s\n", k_forbidden[i]);
                return 9;
            }
        }
        if (!env_equals("FASTCI_HOOK_ACTIVE", "1") ||
            !env_equals("FASTCI_CC_DISABLE", "1") ||
            !env_is_set("FASTCI_HOOK_KIND") ||
            !env_is_set("FASTCI_HOOK_WORKSPACE")) {
            (void)fputs("fake_hook: missing sanitized hook context env\n", stderr);
            return 10;
        }
        emit_json(deps, ndeps, digests, ndigests, cacheable, reason);
        return 0;
    }
    (void)fprintf(stderr, "fake_hook: unknown mode '%s'\n", mode);
    return 2;
}
