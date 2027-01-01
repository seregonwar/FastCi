/* FastCi - deterministic fake compiler used by distributed worker tests. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L
#endif

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
#  include <fcntl.h>
#  include <io.h>
static void fake_sleep_ms(unsigned ms) { Sleep(ms); }
#else
#  include <time.h>
static void fake_sleep_ms(unsigned ms) {
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000U);
    ts.tv_nsec = (long)((ms % 1000U) * 1000000U);
    (void)nanosleep(&ts, NULL);
}
#endif

static bool read_all(const char *path, char **out, size_t *len_out) {
    FILE *fp = fopen(path, "rb");
    if (fp == NULL) {
        (void)fprintf(stderr, "fake_cc: cannot open input '%s'\n", path);
        return false;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return false;
    }
    long size = ftell(fp);
    if (size < 0 || fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return false;
    }
    char *buf = (char *)malloc((size_t)size + 1U);
    if (buf == NULL) {
        fclose(fp);
        return false;
    }
    size_t n = fread(buf, 1U, (size_t)size, fp);
    fclose(fp);
    if (n != (size_t)size) {
        free(buf);
        return false;
    }
    buf[n] = '\0';
    *out    = buf;
    *len_out = n;
    return true;
}

static bool starts_with(const char *s, const char *p) {
    return strncmp(s, p, strlen(p)) == 0;
}

static bool ends_with(const char *s, const char *suf) {
    size_t sl = strlen(s);
    size_t fl = strlen(suf);
    return sl >= fl && strcmp(s + sl - fl, suf) == 0;
}

static void dir_of(const char *path, char *out, size_t cap) {
    out[0] = '\0';
    const char *sep = NULL;
    for (const char *p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') sep = p;
    }
    if (sep == NULL) return;
    size_t n = (size_t)(sep - path);
    if (n >= cap) n = cap - 1U;
    memcpy(out, path, n);
    out[n] = '\0';
}

/* Minimal deterministic helper expansion for archive-mode tests:
 * - C/C++/MSVC: resolves `#include "name.h"` from -I / /I dirs or input dir.
 * - Rust: resolves `mod name;` to `<input_dir>/name.rs`. */
static void emit_archive_deps(FILE *fp, const char *in_path,
                              const char *data, bool is_rust,
                              const char *const *inc_dirs, size_t inc_count) {
    char in_dir[512];
    dir_of(in_path, in_dir, sizeof(in_dir));
    const char *p = data;
    while (*p != '\0') {
        const char *nl = strchr(p, '\n');
        size_t llen = (nl != NULL) ? (size_t)(nl - p) : strlen(p);
        while (llen > 0U && (p[0] == ' ' || p[0] == '\t')) {
            p++;
            llen--;
        }
        char rel[256];
        rel[0] = '\0';
        if (is_rust && llen > 5U && starts_with(p, "mod ")) {
            size_t k = 4U;
            while (k < llen && (p[k] == ' ' || p[k] == '\t')) k++;
            size_t s = k;
            while (k < llen && ((p[k] >= 'a' && p[k] <= 'z') ||
                                (p[k] >= 'A' && p[k] <= 'Z') ||
                                (p[k] >= '0' && p[k] <= '9') ||
                                p[k] == '_')) {
                k++;
            }
            if (k > s && k < llen && p[k] == ';' && (k - s) + 4U < sizeof(rel)) {
                memcpy(rel, p + s, k - s);
                memcpy(rel + (k - s), ".rs", 4U);
            }
        } else if (!is_rust && llen > 10U && starts_with(p, "#include")) {
            const char *q1 = (const char *)memchr(p, '"', llen);
            if (q1 != NULL) {
                size_t rem = llen - (size_t)(q1 + 1 - p);
                const char *q2 = (const char *)memchr(q1 + 1, '"', rem);
                if (q2 != NULL && q2 > q1 + 1 && (size_t)(q2 - q1 - 1) < sizeof(rel)) {
                    size_t rlen = (size_t)(q2 - q1 - 1);
                    memcpy(rel, q1 + 1, rlen);
                    rel[rlen] = '\0';
                }
            }
        }
        if (rel[0] != '\0') {
            char cand[1024];
            char  *hdata = NULL;
            size_t hlen  = 0U;
            bool   found = false;
            if (in_dir[0] != '\0') {
                (void)snprintf(cand, sizeof(cand), "%s/%s", in_dir, rel);
                FILE *tf = fopen(cand, "rb");
                if (tf != NULL) {
                    fclose(tf);
                    found = read_all(cand, &hdata, &hlen);
                }
            } else {
                FILE *tf = fopen(rel, "rb");
                if (tf != NULL) {
                    fclose(tf);
                    found = read_all(rel, &hdata, &hlen);
                }
            }
            for (size_t di = 0U; !found && di < inc_count; ++di) {
                (void)snprintf(cand, sizeof(cand), "%s/%s", inc_dirs[di], rel);
                FILE *tf = fopen(cand, "rb");
                if (tf != NULL) {
                    fclose(tf);
                    found = read_all(cand, &hdata, &hlen);
                }
            }
            if (found && hdata != NULL) {
                (void)fwrite(hdata, 1U, hlen, fp);
                free(hdata);
            }
        }
        if (nl == NULL) break;
        p = nl + 1;
    }
}

int main(int argc, char **argv) {
    if (argc == 1) {
        (void)fprintf(stderr,
                      "Microsoft (R) C/C++ Optimizing Compiler Version 19.40.00000 for x64\n");
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        (void)printf("fastci-fake-cc 1.0\n");
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "-vV") == 0) {
        (void)printf("rustc 1.84.0 (fastci-fake)\nhost: test-host\nrelease: 1.84.0\n");
        return 0;
    }
    const char *in  = NULL;
    const char *out = NULL;
    const char *dep_out = NULL;
    const char *pos_in = NULL;
    const char *inc_dirs[16];
    size_t      inc_count = 0U;
    bool fail = false;
    bool hang = false;
    bool preprocess = false;
    bool saw_dash_P = false;
    bool msvc_mode  = false;
    for (int i = 1; i < argc; ++i) {
        const char *a = argv[i];
        if (strcmp(a, "-o") == 0 && i + 1 < argc) {
            out = argv[++i];
        } else if (strcmp(a, "-c") == 0) {
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                in = argv[++i];
            }
        } else if (strcmp(a, "/c") == 0) {
            msvc_mode = true;
        } else if (strcmp(a, "/Fo") == 0 || strcmp(a, "-Fo") == 0) {
            msvc_mode = true;
            if (i + 1 < argc) out = argv[++i];
        } else if (starts_with(a, "/Fo") || starts_with(a, "-Fo")) {
            msvc_mode = true;
            out = a + 3;
        } else if (strcmp(a, "/Tc") == 0 || strcmp(a, "-Tc") == 0 ||
                   strcmp(a, "/Tp") == 0 || strcmp(a, "-Tp") == 0) {
            msvc_mode = true;
            if (i + 1 < argc) in = argv[++i];
        } else if (starts_with(a, "/Tc") || starts_with(a, "-Tc") ||
                   starts_with(a, "/Tp") || starts_with(a, "-Tp")) {
            msvc_mode = true;
            in = a + 3;
        } else if (strcmp(a, "-E") == 0 || strcmp(a, "/E") == 0) {
            preprocess = true;
            if (a[0] == '/') msvc_mode = true;
        } else if (strcmp(a, "-P") == 0) {
            saw_dash_P = true;
        } else if (strcmp(a, "-MF") == 0 && i + 1 < argc) {
            dep_out = argv[++i];
        } else if (starts_with(a, "-MF") && a[3] != '\0') {
            dep_out = a + 3;
        } else if (strcmp(a, "-I") == 0 || strcmp(a, "/I") == 0) {
            if (i + 1 < argc && inc_count < 16U) inc_dirs[inc_count++] = argv[++i];
        } else if ((starts_with(a, "-I") || starts_with(a, "/I")) && a[2] != '\0') {
            if (inc_count < 16U) inc_dirs[inc_count++] = a + 2;
        } else if (strcmp(a, "-fdist-fail") == 0) {
            fail = true;
        } else if (strcmp(a, "-fdist-hang") == 0) {
            hang = true;
        } else if (strcmp(a, "-x") == 0 && i + 1 < argc) {
            i++;
        } else if (a[0] != '-' &&
                   (a[0] != '/' || strchr(a + 1, '/') != NULL ||
                    ends_with(a, ".c") || ends_with(a, ".cpp") ||
                    ends_with(a, ".rs") || ends_with(a, ".i"))) {
            pos_in = a;
        }
    }
    if (in == NULL) in = pos_in;
    if (preprocess) {
        const char *src = in != NULL ? in : argv[argc - 1];
        char  *data = NULL;
        size_t len  = 0U;
        if (!read_all(src, &data, &len)) return 4;
#if defined(_WIN32)
        (void)_setmode(_fileno(stdout), _O_BINARY);
#endif
        if (strstr(data, "/*FASTCI_CHECK_LINEMARKERS*/") != NULL) {
            if (saw_dash_P) {
                (void)fprintf(stderr, "fake_cc: unexpected -P passed to preprocessor\n");
                free(data);
                return 78;
            }
            const char *lm = "# 1 \"orig.c\"\n";
            (void)fwrite(lm, 1U, strlen(lm), stdout);
        }
        (void)fwrite(data, 1U, len, stdout);
        free(data);
        return 0;
    }
    if (hang) {
        fake_sleep_ms(10000U);
    }
    if (fail) return 3;
    if (in == NULL || out == NULL) return 2;

    const char *shown = getenv("FASTCI_FAKE_INCLUDE_PATH");
    if (shown != NULL && shown[0] != '\0' &&
        getenv("FASTCI_FAKE_SHOW_INCLUDES") != NULL) {
        /* Deliberately non-English prefix: /showIncludes is localized. */
        (void)fprintf(stdout, "Nota: file incluso  %s\n", shown);
        (void)fflush(stdout);
    }
    char  *data = NULL;
    size_t len  = 0U;
    if (!read_all(in, &data, &len)) return 4;
    if (strstr(data, "/*FASTCI_CHECK_NO_SECRET_ENV*/") != NULL) {
        if (getenv("FASTCI_DIST_TOKEN") != NULL ||
            getenv("FASTCI_DIST_CAS_TOKEN") != NULL ||
            getenv("FASTCI_REMOTE_TOKEN") != NULL ||
            getenv("FASTCI_TEST_SECRET") != NULL) {
            (void)fprintf(stderr, "fake_cc: secret env leaked to compiler child\n");
            free(data);
            return 77;
        }
    }
    bool is_rust = ends_with(in, ".rs");
    FILE *fp = fopen(out, "wb");
    if (fp == NULL) {
        free(data);
        return 5;
    }
    (void)fputs(is_rust ? "FAKERLIB\n" : (msvc_mode ? "FAKEMSVC\n" : "FAKEOBJ\n"), fp);
    emit_archive_deps(fp, in, data, is_rust, inc_dirs, inc_count);
    size_t wrote = fwrite(data, 1U, len, fp);
    (void)fclose(fp);
    free(data);
    if (wrote != len) {
        return 6;
    }
    if (dep_out != NULL) {
        FILE *df = fopen(dep_out, "wb");
        if (df == NULL) {
            return 7;
        }
        (void)fprintf(df, "%s: %s\n", out, in);
        if (fclose(df) != 0) {
            return 7;
        }
    }
    return 0;
}
