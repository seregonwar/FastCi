/* FastCi - libFuzzer harness for hook registry and hook output JSON parsers.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "fastci/hooks.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (data == NULL || size < 2U || size > 65536U) {
        return 0;
    }
    const char *text = (const char *)(data + 1);
    size_t      len  = size - 1U;
    fci_err_t   err;
    fci_err_clear(&err);

    if ((data[0] & 1U) == 0U) {
        fci_hook_registry_t reg;
        memset(&reg, 0, sizeof(reg));
        if (fci_hook_registry_parse_mem(text, len, ".", &reg, &err) == FCI_OK) {
            fci_hook_registry_free(&reg);
        }
    } else {
        fci_hook_result_t res;
        memset(&res, 0, sizeof(res));
        if (fci_hook_parse_output(text, len, &res, &err) == FCI_OK) {
            fci_hook_result_free(&res);
        }
    }
    return 0;
}
