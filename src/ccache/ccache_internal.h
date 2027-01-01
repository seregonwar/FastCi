/* FastCi - Internal interfaces shared between compiler-cache modules.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef FCI_CCACHE_INTERNAL_H
#define FCI_CCACHE_INTERNAL_H

#include "fastci/ccache.h"
#include "fastci/os.h"
#include "fastci/remote_cas.h"
#include "fastci/statcache.h"

/* Cache/config resolution (ccache_config.c). */
const char *ccache_resolve_cache_dir(const fci_ccache_opts_t *opts);
fci_statcache_verify_t ccache_resolve_verify_mode(const fci_ccache_opts_t *opts);
fci_remote_cas_t *ccache_open_remote_cas_if_configured(const fci_ccache_opts_t *opts);

/* Statistics log (ccache_stats.c). */
void ccache_stats_record(const fci_ccache_opts_t *opts, const fci_ccache_stats_t *s);

#endif /* FCI_CCACHE_INTERNAL_H */
