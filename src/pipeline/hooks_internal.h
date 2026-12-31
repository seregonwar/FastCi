/* FastCi - Internal helpers shared by manifest.c and hooks.c.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef FCI_HOOKS_INTERNAL_H
#define FCI_HOOKS_INTERNAL_H

#include "fastci/hooks.h"
#include "json_pal.h"

typedef char *(*fci_hook_expand_fn)(fci_arena_t *arena, const char *s, size_t len,
                                    void *ctx, fci_err_t *err);

/* Parse one strict hook object into arena-backed storage. */
fci_status_t fci_hook_def_parse_json(fci_arena_t *arena, const JsonValue *obj,
                                     const char *name, const char *workspace_root,
                                     fci_hook_expand_fn expand, void *expand_ctx,
                                     fci_hook_def_t *out, fci_err_t *err);

bool fci_hook_name_is_valid(const char *name);

/* Variable expansion for standalone hooks files: substitutes ${workspace}. */
char *fci_hook_expand_workspace_var(fci_arena_t *arena, const char *s, size_t len,
                                    void *ctx, fci_err_t *err);

#endif /* FCI_HOOKS_INTERNAL_H */
