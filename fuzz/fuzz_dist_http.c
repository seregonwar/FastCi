/* FastCi - libFuzzer harness for the distributed HTTP request-head parser.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/dist_http.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size == 0U || size > (size_t)FCI_DIST_HTTP_HEAD_CAP + 64U) {
        return 0;
    }
    fci_dist_http_head_t head;
    (void)fci_dist_http_parse_head(data, size, &head);
    return 0;
}
