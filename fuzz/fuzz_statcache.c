/* FastCi - libFuzzer harness for Statcache v2 (FCS2) binary loader.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/os.h"
#include "fastci/statcache.h"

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
    if (size > 65536U) {
        return 0;
    }
    char path[256];
#if defined(_WIN32)
    (void)snprintf(path, sizeof(path), "fastci_fuzz_sc_%lu.bin", FCI_FUZZ_PID());
#else
    (void)snprintf(path, sizeof(path), "/tmp/fastci_fuzz_sc_%lu.bin", FCI_FUZZ_PID());
#endif
    FILE *fp = fopen(path, "wb");
    if (fp == NULL) {
        return 0;
    }
    if (size > 0U) {
        (void)fwrite(data, 1U, size, fp);
    }
    (void)fclose(fp);

    fci_statcache_t *sc = fci_statcache_open(path);
    if (sc != NULL) {
        fci_statcache_close(sc);
    }
    (void)fci_remove_file(path);
    return 0;
}
