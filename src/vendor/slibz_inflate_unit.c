/* FastCi - Fil-C memory-safe compilation unit for third_party/slibz/src/inflate.c.
 * Avoids raw-pointer inline assembly on Fil-C ARM64 while leaving the upstream
 * submodule unmodified.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "internal.h"
#if defined(__FILC__) && defined(__aarch64__)
#  undef __aarch64__
#endif
#include "inflate.c"
