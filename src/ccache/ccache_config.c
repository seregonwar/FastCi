/* FastCi - Compiler-cache configuration and cache-directory resolution.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "ccache_internal.h"

#include <string.h>

const char *ccache_resolve_cache_dir(const fci_ccache_opts_t *opts) {
    const char *cdir = (opts != NULL && opts->cache_dir != NULL && opts->cache_dir[0] != '\0')
                       ? opts->cache_dir
                       : fci_getenv("FASTCI_CACHE_DIR");
    return (cdir != NULL && cdir[0] != '\0') ? cdir : ".fastci/cache";
}

fci_statcache_verify_t fci_ccache_default_verify_mode(void) {
    /* Compiler-cache default: exact stat identity (size/mtime/ctime/inode plus
     * the Windows USN) is trusted on POSIX after the 2 s same-tick guard, like
     * ccache's inode cache; recent files still verify the keyed sample MAC.
     * Windows automatically upgrades FAST to SAMPLE inside the statcache.
     * `sample`/`strict` remain available via --verify-inputs/FASTCI_VERIFY_INPUTS. */
    return FCI_STATCACHE_FAST;
}

fci_statcache_verify_t ccache_resolve_verify_mode(const fci_ccache_opts_t *opts) {
    if (opts != NULL && opts->has_verify_inputs) {
        return opts->verify_inputs;
    }
    const char *ev = fci_getenv("FASTCI_VERIFY_INPUTS");
    fci_statcache_verify_t mode = fci_ccache_default_verify_mode();
    if (ev != NULL && ev[0] != '\0') {
        (void)fci_statcache_verify_from_name(ev, &mode);
    }
    return mode;
}

fci_remote_cas_t *ccache_open_remote_cas_if_configured(const fci_ccache_opts_t *opts) {
    const char *rurl = (opts != NULL && opts->remote_url != NULL && opts->remote_url[0] != '\0')
                       ? opts->remote_url
                       : fci_getenv("FASTCI_REMOTE_CACHE");
    if (rurl == NULL || rurl[0] == '\0') {
        return NULL;
    }
    const char *env_ro = fci_getenv("FASTCI_REMOTE_READ_ONLY");
    bool        ro     = (opts != NULL && opts->remote_read_only) ||
                         (env_ro != NULL && (strcmp(env_ro, "1") == 0 ||
                                             strcmp(env_ro, "true") == 0));
    fci_remote_cas_opts_t ropts;
    memset(&ropts, 0, sizeof(ropts));
    ropts.url          = rurl;
    ropts.bearer_token = (opts != NULL) ? opts->remote_token : NULL;
    ropts.signing_key  = (opts != NULL) ? opts->remote_sign_key : NULL;
    ropts.read_only    = ro;
    return fci_remote_cas_open(&ropts, NULL);
}

const char *fci_ccache_default_cache_dir(void) {
    return ccache_resolve_cache_dir(NULL);
}
