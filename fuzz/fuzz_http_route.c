/* FastCi - libFuzzer harness for Remote CAS HTTP routes, safe paths & glob matching.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/os.h"
#include "fastci/remote_cas.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size > 1024U) {
        return 0;
    }
    char buf[1025];
    if (size > 0U) {
        memcpy(buf, data, size);
    }
    buf[size] = '\0';

    char kind[16];
    char hex[65];
    (void)fci_remote_cas_validate_route(buf, kind, sizeof(kind), hex, sizeof(hex));
    (void)fci_path_is_safe_rel(buf);

    /* Split buffer in two to exercise glob pattern matching against arbitrary paths */
    size_t mid = size / 2U;
    char   pat[513];
    char   path[513];
    if (mid > 0U) memcpy(pat, data, mid);
    pat[mid] = '\0';
    size_t plen = size - mid;
    if (plen > 0U) memcpy(path, data + mid, plen);
    path[plen] = '\0';
    (void)fci_glob_match(pat, path);
    return 0;
}
