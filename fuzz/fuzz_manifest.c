/* FastCi - libFuzzer harness for sJson manifest parser & DAG validation.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/manifest.h"

#include <stddef.h>
#include <stdint.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size == 0U || size > 131072U) {
        return 0;
    }
    fci_pipeline_t p;
    fci_err_t      err;
    fci_err_clear(&err);
    if (fci_manifest_parse_mem((const char *)data, size, ".", &p, &err) == FCI_OK) {
        fci_pipeline_destroy(&p);
    }
    return 0;
}
