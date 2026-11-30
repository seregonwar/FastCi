/* FastCi - Fil-C memory-safe compilation unit for third_party/slibz/src/lzma.c.
 * Disables raw-pointer x86 inline assembly under Fil-C while leaving the upstream
 * submodule unmodified.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "internal.h"
#if defined(__FILC__)
#  define __ILP32__ 1
#endif
#include "lzma.c"
