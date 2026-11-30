/* FastCi - libFuzzer harness for multi-language SIMD dependency scanner.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/dep_scan.h"
#include "fastci/os.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#if defined(_WIN32)
#  include <process.h>
#  define FCI_FUZZ_PID() ((unsigned long)_getpid())
#else
#  include <unistd.h>
#  define FCI_FUZZ_PID() ((unsigned long)getpid())
#endif

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size < 2U || size > 65536U) {
        return 0;
    }
    static const char *const k_exts[] = {
        "c", "s", "rs", "go", "zig", "py", "ts", "java", "cs", "swift"
    };
    const char *ext = k_exts[data[0] % (sizeof(k_exts) / sizeof(k_exts[0]))];

    char dir[128];
    char rel[64];
    char full[256];
#if defined(_WIN32)
    (void)snprintf(dir, sizeof(dir), "fastci_fuzz_dep_%lu", FCI_FUZZ_PID());
#else
    (void)snprintf(dir, sizeof(dir), "/tmp/fastci_fuzz_dep_%lu", FCI_FUZZ_PID());
#endif
    (void)fci_mkdir_p(dir, NULL);
    (void)snprintf(rel, sizeof(rel), "input.%s", ext);
    (void)snprintf(full, sizeof(full), "%s/%s", dir, rel);

    FILE *fp = fopen(full, "wb");
    if (fp == NULL) {
        return 0;
    }
    (void)fwrite(data + 1, 1U, size - 1U, fp);
    (void)fclose(fp);

    const char           *entries[1] = {rel};
    fci_dep_scan_result_t res;
    fci_err_t             err;
    fci_err_clear(&err);
    if (fci_dep_scan(FCI_LANG_AUTO, dir, entries, 1U, NULL, 0U, NULL, false, &res, &err) == FCI_OK) {
        fci_dep_scan_result_free(&res);
    }
    (void)fci_remove_file(full);
    return 0;
}
