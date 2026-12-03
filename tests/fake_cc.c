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

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        (void)printf("fastci-fake-cc 1.0\n");
        return 0;
    }
    const char *in  = NULL;
    const char *out = NULL;
    bool fail = false;
    bool hang = false;
    bool preprocess = false;
    bool saw_dash_P = false;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            out = argv[++i];
        } else if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            in = argv[++i];
        } else if (strcmp(argv[i], "-E") == 0) {
            preprocess = true;
        } else if (strcmp(argv[i], "-P") == 0) {
            saw_dash_P = true;
        } else if (strcmp(argv[i], "-fdist-fail") == 0) {
            fail = true;
        } else if (strcmp(argv[i], "-fdist-hang") == 0) {
            hang = true;
        }
    }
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
    FILE *fp = fopen(out, "wb");
    if (fp == NULL) {
        free(data);
        return 5;
    }
    (void)fputs("FAKEOBJ\n", fp);
    size_t wrote = fwrite(data, 1U, len, fp);
    (void)fclose(fp);
    free(data);
    return wrote == len ? 0 : 6;
}
