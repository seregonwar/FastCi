/* FastCi - Safe external dependency scanner hooks.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "fastci/hooks.h"

#include "fastci/dep_scan.h"
#include "hooks_internal.h"
#include "json_pal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(FCI_OS_WINDOWS)
#  include <direct.h>
#else
#  include <unistd.h>
#endif

/* ---- Small shared helpers ---- */

static bool hook_ascii_ieq(const char *a, const char *b) {
    if (a == NULL || b == NULL) {
        return false;
    }
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static bool hook_has_path_sep(const char *s) {
    return s != NULL && strpbrk(s, "/\\") != NULL;
}

static bool hook_is_abs_path(const char *s) {
    if (s == NULL || s[0] == '\0') {
        return false;
    }
    if (s[0] == '/' || s[0] == '\\') {
        return true;
    }
    if (isalpha((unsigned char)s[0]) && s[1] == ':' &&
        (s[2] == '/' || s[2] == '\\')) {
        return true;
    }
    return false;
}

static bool hook_is_drive_relative(const char *s) {
    return s != NULL && isalpha((unsigned char)s[0]) && s[1] == ':';
}

static void hash_str_field(fci_blake3_t *h, const char *s) {
    const char *p   = (s != NULL) ? s : "";
    uint64_t    len = (uint64_t)strlen(p);
    uint8_t     le[8];
    fci_store_le64(le, len);
    fci_blake3_update(h, le, 8U);
    if (len > 0U) {
        fci_blake3_update(h, p, (size_t)len);
    }
}

static void hash_u64_field(fci_blake3_t *h, uint64_t v) {
    uint8_t le[8];
    fci_store_le64(le, v);
    fci_blake3_update(h, le, 8U);
}

static char *hook_strndup_malloc(const char *s, size_t len) {
    char *out = (char *)malloc(len + 1U);
    if (out == NULL) {
        return NULL;
    }
    if (len > 0U) {
        memcpy(out, s, len);
    }
    out[len] = '\0';
    return out;
}

bool fci_hook_name_is_valid(const char *name) {
    if (name == NULL || name[0] == '\0') {
        return false;
    }
    size_t len = strlen(name);
    if (len > (size_t)FCI_HOOK_NAME_MAX || strcmp(name, ".") == 0 ||
        strcmp(name, "..") == 0) {
        return false;
    }
    for (size_t i = 0U; i < len; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.') {
            continue;
        }
        return false;
    }
    return true;
}

static bool hook_lang_token_valid(const char *s) {
    if (s == NULL || s[0] == '\0') {
        return false;
    }
    size_t len = strlen(s);
    if (len > (size_t)FCI_HOOK_MAX_LANG_BYTES) {
        return false;
    }
    for (size_t i = 0U; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (isalnum(c) || c == '_' || c == '+' || c == '-' || c == '.' || c == ':') {
            continue;
        }
        return false;
    }
    return true;
}

static bool hook_json_string(const JsonValue *v, const char **out, size_t *out_len,
                             const char *what, fci_err_t *err) {
    const char *s   = NULL;
    uint32_t    len = 0U;
    if (v == NULL || !json_is_string(v) ||
        json_get_string(v, &s, &len) != JSON_OK) {
        (void)fci_err_set(err, FCI_ERR_PARSE, "%s must be a string", what);
        return false;
    }
    if (len > 0U && s == NULL) {
        (void)fci_err_set(err, FCI_ERR_PARSE, "%s must be a string", what);
        return false;
    }
    if (len > 0U && memchr(s, '\0', (size_t)len) != NULL) {
        (void)fci_err_set(err, FCI_ERR_PARSE, "%s contains an embedded NUL", what);
        return false;
    }
    *out     = (s != NULL) ? s : "";
    *out_len = (size_t)len;
    return true;
}

/* ---- Workspace variable expansion for standalone hooks files ---- */

char *fci_hook_expand_workspace_var(fci_arena_t *arena, const char *s, size_t len,
                                    void *ctx, fci_err_t *err) {
    const char *workspace = (const char *)ctx;
    if (workspace == NULL) {
        workspace = ".";
    }
    size_t wlen = strlen(workspace);
    char  *buf  = (char *)malloc(len + 1U);
    if (buf == NULL) {
        (void)fci_err_set(err, FCI_ERR_NOMEM, "OOM expanding hook argument");
        return NULL;
    }
    size_t out_len = 0U;
    size_t i       = 0U;
    while (i < len) {
        if (i + 12U <= len && memcmp(s + i, "${workspace}", 12U) == 0) {
            if (wlen > (size_t)FCI_HOOK_MAX_ARG_BYTES ||
                out_len > (size_t)FCI_HOOK_MAX_ARG_BYTES - wlen) {
                free(buf);
                (void)fci_err_set(err, FCI_ERR_LIMIT, "hook argument too long");
                return NULL;
            }
            memcpy(buf + out_len, workspace, wlen);
            out_len += wlen;
            i += 12U;
            continue;
        }
        if (out_len >= (size_t)FCI_HOOK_MAX_ARG_BYTES) {
            free(buf);
            (void)fci_err_set(err, FCI_ERR_LIMIT, "hook argument too long");
            return NULL;
        }
        buf[out_len++] = s[i++];
    }
    buf[out_len] = '\0';
    char *res = fci_arena_strndup(arena, buf, out_len);
    free(buf);
    if (res == NULL) {
        (void)fci_err_set(err, FCI_ERR_NOMEM, "arena OOM storing hook argument");
    }
    return res;
}

/* ---- Hook definition JSON parsing (strict) ---- */

static bool hook_field_match(const char *key, uint32_t klen, const char *name) {
    size_t nlen = strlen(name);
    return (size_t)klen == nlen && memcmp(key, name, nlen) == 0;
}

static fci_status_t parse_hook_languages(fci_arena_t *arena, const JsonValue *arr,
                                         const char *hook_name,
                                         fci_hook_expand_fn expand, void *expand_ctx,
                                         fci_hook_def_t *out, fci_err_t *err) {
    out->languages     = NULL;
    out->language_count = 0U;
    if (arr == NULL) {
        return FCI_OK;
    }
    if (!json_is_array(arr)) {
        return fci_err_set(err, FCI_ERR_PARSE, "hook '%s' languages must be an array",
                           hook_name);
    }
    uint32_t len = 0U;
    (void)json_get_arr_len(arr, &len);
    if ((size_t)len > (size_t)FCI_HOOK_MAX_LANGUAGES) {
        return fci_err_set(err, FCI_ERR_LIMIT,
                           "hook '%s' declares too many languages (%u > %u)",
                           hook_name, len, (unsigned)FCI_HOOK_MAX_LANGUAGES);
    }
    if (len == 0U) {
        return FCI_OK;
    }
    const char **items = (const char **)fci_arena_calloc(arena, (size_t)len,
                                                         sizeof(const char *));
    if (items == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "arena OOM for hook languages");
    }
    for (uint32_t i = 0U; i < len; ++i) {
        JsonValue  *elem = NULL;
        const char *s    = NULL;
        size_t      slen = 0U;
        if (json_arr_get(arr, i, &elem) != JSON_OK) {
            return fci_err_set(err, FCI_ERR_PARSE, "hook '%s' languages invalid",
                               hook_name);
        }
        char what[96];
        (void)snprintf(what, sizeof(what), "hook '%s' languages[%u]", hook_name, i);
        if (!hook_json_string(elem, &s, &slen, what, err)) {
            return err != NULL ? err->code : FCI_ERR_PARSE;
        }
        if (slen == 0U || slen > (size_t)FCI_HOOK_MAX_LANG_BYTES) {
            return fci_err_set(err, FCI_ERR_LIMIT,
                               "hook '%s' language token length out of bounds",
                               hook_name);
        }
        char *exp = expand(arena, s, slen, expand_ctx, err);
        if (exp == NULL) {
            return err != NULL ? err->code : FCI_ERR_PARSE;
        }
        if (!hook_lang_token_valid(exp)) {
            return fci_err_set(err, FCI_ERR_PARSE,
                               "hook '%s' invalid language token '%s'",
                               hook_name, exp);
        }
        items[i] = exp;
    }
    out->languages      = items;
    out->language_count = (size_t)len;
    return FCI_OK;
}

fci_status_t fci_hook_def_parse_json(fci_arena_t *arena, const JsonValue *obj,
                                     const char *name, const char *workspace_root,
                                     fci_hook_expand_fn expand, void *expand_ctx,
                                     fci_hook_def_t *out, fci_err_t *err) {
    (void)workspace_root;
    if (arena == NULL || obj == NULL || out == NULL || expand == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid hook definition arguments");
    }
    memset(out, 0, sizeof(*out));
    if (name == NULL || !fci_hook_name_is_valid(name)) {
        return fci_err_set(err, FCI_ERR_PARSE, "invalid hook name");
    }
    if (!json_is_object(obj)) {
        return fci_err_set(err, FCI_ERR_PARSE, "hook '%s' must be a JSON object", name);
    }

    JsonValue *cmd_v     = NULL;
    JsonValue *timeout_v = NULL;
    JsonValue *maxout_v  = NULL;
    JsonValue *langs_v   = NULL;
    uint32_t   len       = 0U;
    (void)json_get_obj_len(obj, &len);
    for (uint32_t i = 0U; i < len; ++i) {
        const char *key  = NULL;
        uint32_t    klen = 0U;
        JsonValue  *val  = NULL;
        if (json_obj_iter(obj, i, &key, &klen, &val) != JSON_OK) {
            return fci_err_set(err, FCI_ERR_PARSE, "failed iterating hook '%s'", name);
        }
        if (hook_field_match(key, klen, "command")) {
            if (cmd_v != NULL) {
                return fci_err_set(err, FCI_ERR_PARSE,
                                   "hook '%s' duplicate field 'command'", name);
            }
            cmd_v = val;
        } else if (hook_field_match(key, klen, "timeout_ms")) {
            if (timeout_v != NULL) {
                return fci_err_set(err, FCI_ERR_PARSE,
                                   "hook '%s' duplicate field 'timeout_ms'", name);
            }
            timeout_v = val;
        } else if (hook_field_match(key, klen, "max_output_bytes")) {
            if (maxout_v != NULL) {
                return fci_err_set(err, FCI_ERR_PARSE,
                                   "hook '%s' duplicate field 'max_output_bytes'", name);
            }
            maxout_v = val;
        } else if (hook_field_match(key, klen, "languages")) {
            if (langs_v != NULL) {
                return fci_err_set(err, FCI_ERR_PARSE,
                                   "hook '%s' duplicate field 'languages'", name);
            }
            langs_v = val;
        } else {
            char kbuf[96];
            size_t copy = (size_t)klen;
            if (copy >= sizeof(kbuf)) {
                copy = sizeof(kbuf) - 1U;
            }
            memcpy(kbuf, key, copy);
            kbuf[copy] = '\0';
            return fci_err_set(err, FCI_ERR_PARSE,
                               "hook '%s' has unknown field '%s'", name, kbuf);
        }
    }

    if (cmd_v == NULL) {
        return fci_err_set(err, FCI_ERR_PARSE,
                           "hook '%s' missing required 'command' array", name);
    }
    if (!json_is_array(cmd_v)) {
        return fci_err_set(err, FCI_ERR_PARSE, "hook '%s' command must be an array",
                           name);
    }
    uint32_t argc = 0U;
    (void)json_get_arr_len(cmd_v, &argc);
    if (argc == 0U) {
        return fci_err_set(err, FCI_ERR_PARSE, "hook '%s' command must not be empty",
                           name);
    }
    if ((size_t)argc > (size_t)FCI_MAX_ARGV) {
        return fci_err_set(err, FCI_ERR_LIMIT,
                           "hook '%s' command exceeds %u arguments",
                           name, (unsigned)FCI_MAX_ARGV);
    }
    const char **argv = (const char **)fci_arena_calloc(arena, (size_t)argc,
                                                       sizeof(const char *));
    if (argv == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "arena OOM for hook command");
    }
    for (uint32_t i = 0U; i < argc; ++i) {
        JsonValue  *elem = NULL;
        const char *s    = NULL;
        size_t      slen = 0U;
        if (json_arr_get(cmd_v, i, &elem) != JSON_OK) {
            return fci_err_set(err, FCI_ERR_PARSE, "hook '%s' command invalid", name);
        }
        char what[96];
        (void)snprintf(what, sizeof(what), "hook '%s' command[%u]", name, i);
        if (!hook_json_string(elem, &s, &slen, what, err)) {
            return err != NULL ? err->code : FCI_ERR_PARSE;
        }
        char *exp = expand(arena, s, slen, expand_ctx, err);
        if (exp == NULL) {
            return err != NULL ? err->code : FCI_ERR_PARSE;
        }
        size_t elen = strlen(exp);
        if (elen > (size_t)FCI_HOOK_MAX_ARG_BYTES) {
            return fci_err_set(err, FCI_ERR_LIMIT,
                               "hook '%s' command[%u] exceeds %u bytes",
                               name, i, (unsigned)FCI_HOOK_MAX_ARG_BYTES);
        }
        argv[i] = exp;
    }
    if (argv[0][0] == '\0') {
        return fci_err_set(err, FCI_ERR_PARSE, "hook '%s' command[0] must not be empty",
                           name);
    }
    if ((hook_has_path_sep(argv[0]) || hook_is_drive_relative(argv[0])) &&
        !hook_is_abs_path(argv[0]) && !fci_path_is_safe_rel(argv[0])) {
        return fci_err_set(err, FCI_ERR_UNSAFE,
                           "hook '%s' unsafe executable path '%s'", name, argv[0]);
    }

    uint64_t timeout_ms = FCI_HOOK_DEFAULT_TIMEOUT_MS;
    if (timeout_v != NULL) {
        int64_t iv = 0;
        if (json_get_int(timeout_v, &iv) != JSON_OK) {
            return fci_err_set(err, FCI_ERR_PARSE,
                               "hook '%s' timeout_ms must be an integer", name);
        }
        if (iv < 1 || (uint64_t)iv > FCI_HOOK_MAX_TIMEOUT_MS) {
            return fci_err_set(err, FCI_ERR_PARSE,
                               "hook '%s' timeout_ms out of range (1..%llu)",
                               name, (unsigned long long)FCI_HOOK_MAX_TIMEOUT_MS);
        }
        timeout_ms = (uint64_t)iv;
    }

    size_t max_output = (size_t)FCI_HOOK_DEFAULT_OUTPUT_BYTES;
    if (maxout_v != NULL) {
        int64_t iv = 0;
        if (json_get_int(maxout_v, &iv) != JSON_OK) {
            return fci_err_set(err, FCI_ERR_PARSE,
                               "hook '%s' max_output_bytes must be an integer", name);
        }
        if (iv < (int64_t)FCI_HOOK_MIN_OUTPUT_BYTES ||
            (uint64_t)iv > (uint64_t)FCI_HOOK_MAX_OUTPUT_BYTES) {
            return fci_err_set(err, FCI_ERR_PARSE,
                               "hook '%s' max_output_bytes out of range (%u..%u)",
                               name, (unsigned)FCI_HOOK_MIN_OUTPUT_BYTES,
                               (unsigned)FCI_HOOK_MAX_OUTPUT_BYTES);
        }
        max_output = (size_t)iv;
    }

    out->name             = fci_arena_strdup(arena, name);
    out->command          = argv;
    out->command_count    = (size_t)argc;
    out->timeout_ms       = timeout_ms;
    out->max_output_bytes = max_output;
    if (out->name == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "arena OOM for hook name");
    }
    fci_status_t lst = parse_hook_languages(arena, langs_v, name, expand, expand_ctx,
                                            out, err);
    if (lst != FCI_OK) {
        return lst;
    }
    return FCI_OK;
}

/* ---- Standalone hooks registry file ---- */

fci_status_t fci_hook_registry_parse_mem(const char *json_text, size_t json_len,
                                         const char *workspace_root,
                                         fci_hook_registry_t *out, fci_err_t *err) {
    if (json_text == NULL || out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid hook registry arguments");
    }
    memset(out, 0, sizeof(*out));
    if (!fci_arena_init(&out->arena, 32U * 1024U)) {
        return fci_err_set(err, FCI_ERR_NOMEM, "failed to initialize hook registry arena");
    }
    JsonArena *ja = json_arena_create(NULL, 64U * 1024U);
    if (ja == NULL) {
        fci_arena_destroy(&out->arena);
        memset(out, 0, sizeof(*out));
        return fci_err_set(err, FCI_ERR_NOMEM, "failed to create sJson arena");
    }
    JsonError  jerr = JSON_OK;
    JsonValue *root = json_parse(ja, json_text, json_len, &jerr);
    if (root == NULL || !json_is_object(root)) {
        const char *msg = json_error_str(jerr);
        json_arena_destroy(ja);
        fci_arena_destroy(&out->arena);
        memset(out, 0, sizeof(*out));
        return fci_err_set(err, FCI_ERR_PARSE, "invalid hooks file: %s",
                           msg != NULL ? msg : "root must be object");
    }
    uint32_t root_len = 0U;
    (void)json_get_obj_len(root, &root_len);
    JsonValue *hooks_v = NULL;
    for (uint32_t i = 0U; i < root_len; ++i) {
        const char *key  = NULL;
        uint32_t    klen = 0U;
        JsonValue  *val  = NULL;
        if (json_obj_iter(root, i, &key, &klen, &val) != JSON_OK) {
            json_arena_destroy(ja);
            fci_arena_destroy(&out->arena);
            memset(out, 0, sizeof(*out));
            return fci_err_set(err, FCI_ERR_PARSE, "failed iterating hooks file");
        }
        if (!hook_field_match(key, klen, "hooks")) {
            char kbuf[96];
            size_t copy = (size_t)klen;
            if (copy >= sizeof(kbuf)) {
                copy = sizeof(kbuf) - 1U;
            }
            memcpy(kbuf, key, copy);
            kbuf[copy] = '\0';
            json_arena_destroy(ja);
            fci_arena_destroy(&out->arena);
            memset(out, 0, sizeof(*out));
            return fci_err_set(err, FCI_ERR_PARSE,
                               "hooks file has unknown top-level field '%s'", kbuf);
        }
        if (hooks_v != NULL) {
            json_arena_destroy(ja);
            fci_arena_destroy(&out->arena);
            memset(out, 0, sizeof(*out));
            return fci_err_set(err, FCI_ERR_PARSE,
                               "hooks file duplicate 'hooks' field");
        }
        hooks_v = val;
    }
    if (hooks_v == NULL) {
        json_arena_destroy(ja);
        fci_arena_destroy(&out->arena);
        memset(out, 0, sizeof(*out));
        return fci_err_set(err, FCI_ERR_PARSE, "hooks file missing 'hooks' object");
    }
    if (!json_is_object(hooks_v)) {
        json_arena_destroy(ja);
        fci_arena_destroy(&out->arena);
        memset(out, 0, sizeof(*out));
        return fci_err_set(err, FCI_ERR_PARSE, "'hooks' must be a JSON object");
    }
    uint32_t hcount = 0U;
    (void)json_get_obj_len(hooks_v, &hcount);
    if ((size_t)hcount > (size_t)FCI_HOOK_MAX_HOOKS) {
        json_arena_destroy(ja);
        fci_arena_destroy(&out->arena);
        memset(out, 0, sizeof(*out));
        return fci_err_set(err, FCI_ERR_LIMIT,
                           "too many hooks (%u > %u)", hcount,
                           (unsigned)FCI_HOOK_MAX_HOOKS);
    }
    fci_status_t st = FCI_OK;
    if (hcount > 0U) {
        out->hooks = (fci_hook_def_t *)fci_arena_calloc(&out->arena, (size_t)hcount,
                                                        sizeof(fci_hook_def_t));
        if (out->hooks == NULL) {
            st = fci_err_set(err, FCI_ERR_NOMEM, "arena OOM for hooks registry");
        }
    }
    for (uint32_t i = 0U; i < hcount && st == FCI_OK; ++i) {
        const char *name  = NULL;
        uint32_t    nlen  = 0U;
        JsonValue  *hobj  = NULL;
        if (json_obj_iter(hooks_v, i, &name, &nlen, &hobj) != JSON_OK) {
            st = fci_err_set(err, FCI_ERR_PARSE, "failed iterating hooks object");
            break;
        }
        if (nlen == 0U || nlen > (uint32_t)FCI_HOOK_NAME_MAX ||
            memchr(name, '\0', (size_t)nlen) != NULL) {
            st = fci_err_set(err, FCI_ERR_PARSE, "invalid hook name in registry");
            break;
        }
        char *ncopy = fci_arena_strndup(&out->arena, name, (size_t)nlen);
        if (ncopy == NULL) {
            st = fci_err_set(err, FCI_ERR_NOMEM, "arena OOM for hook name");
            break;
        }
        bool dup = false;
        for (size_t k = 0U; k < (size_t)i; ++k) {
            if (out->hooks[k].name != NULL && strcmp(out->hooks[k].name, ncopy) == 0) {
                dup = true;
                break;
            }
        }
        if (dup) {
            st = fci_err_set(err, FCI_ERR_PARSE, "duplicate hook name '%s'", ncopy);
            break;
        }
        const char *ws = (workspace_root != NULL) ? workspace_root : ".";
        st = fci_hook_def_parse_json(&out->arena, hobj, ncopy, ws,
                                     fci_hook_expand_workspace_var, (void *)ws,
                                     &out->hooks[i], err);
        if (st == FCI_OK) {
            out->count = (size_t)i + 1U;
        }
    }
    json_arena_destroy(ja);
    if (st != FCI_OK) {
        fci_arena_destroy(&out->arena);
        memset(out, 0, sizeof(*out));
        return st;
    }
    return FCI_OK;
}

fci_status_t fci_hook_registry_load(const char *path, const char *workspace_root,
                                    fci_hook_registry_t *out, fci_err_t *err) {
    if (path == NULL || path[0] == '\0' || out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid hook registry load arguments");
    }
    memset(out, 0, sizeof(*out));
    uint8_t *data = NULL;
    size_t   len  = 0U;
    fci_status_t st = fci_read_file(path, FCI_MAX_MANIFEST_BYTES, &data, &len, err);
    if (st != FCI_OK) {
        return st;
    }
    st = fci_hook_registry_parse_mem((const char *)data, len, workspace_root,
                                     out, err);
    free(data);
    return st;
}

void fci_hook_registry_free(fci_hook_registry_t *reg) {
    if (reg == NULL) {
        return;
    }
    fci_arena_destroy(&reg->arena);
    memset(reg, 0, sizeof(*reg));
}

const fci_hook_def_t *fci_hook_registry_find(const fci_hook_registry_t *reg,
                                             const char *name) {
    if (reg == NULL || name == NULL) {
        return NULL;
    }
    for (size_t i = 0U; i < reg->count; ++i) {
        if (reg->hooks[i].name != NULL && strcmp(reg->hooks[i].name, name) == 0) {
            return &reg->hooks[i];
        }
    }
    return NULL;
}

bool fci_hook_language_matches(const fci_hook_def_t *hook, const char *lang) {
    if (hook == NULL || lang == NULL || lang[0] == '\0') {
        return false;
    }
    for (size_t i = 0U; i < hook->language_count; ++i) {
        if (hook_ascii_ieq(hook->languages[i], lang)) {
            return true;
        }
    }
    return false;
}

/* ---- Hook output parsing ---- */

typedef struct {
    char **items;
    size_t count;
    size_t cap;
} hook_str_vec_t;

static void hook_str_vec_free(hook_str_vec_t *v) {
    if (v == NULL) {
        return;
    }
    for (size_t i = 0U; i < v->count; ++i) {
        free(v->items[i]);
    }
    free(v->items);
    memset(v, 0, sizeof(*v));
}

static bool hook_str_vec_push(hook_str_vec_t *v, char *owned) {
    if (v->count == v->cap) {
        size_t ncap = (v->cap == 0U) ? 16U : (v->cap * 2U);
        char **ni   = (char **)realloc(v->items, ncap * sizeof(char *));
        if (ni == NULL) {
            return false;
        }
        v->items = ni;
        v->cap   = ncap;
    }
    v->items[v->count++] = owned;
    return true;
}

static int hook_cmp_str_ptr(const void *a, const void *b) {
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    return strcmp(sa, sb);
}

static void hook_sort_dedup_vec(hook_str_vec_t *v) {
    if (v->count <= 1U) {
        return;
    }
    qsort(v->items, v->count, sizeof(char *), hook_cmp_str_ptr);
    size_t w = 1U;
    for (size_t i = 1U; i < v->count; ++i) {
        if (strcmp(v->items[i], v->items[w - 1U]) == 0) {
            free(v->items[i]);
            continue;
        }
        v->items[w++] = v->items[i];
    }
    v->count = w;
}

static char *hook_normalize_dep_path(const char *raw, size_t len, fci_err_t *err) {
    if (raw == NULL || len == 0U) {
        (void)fci_err_set(err, FCI_ERR_PARSE, "hook dependency path must not be empty");
        return NULL;
    }
    if (len >= (size_t)FCI_MAX_PATH) {
        (void)fci_err_set(err, FCI_ERR_LIMIT, "hook dependency path too long");
        return NULL;
    }
    if (memchr(raw, '\0', len) != NULL) {
        (void)fci_err_set(err, FCI_ERR_PARSE, "hook dependency path contains NUL");
        return NULL;
    }
    if (raw[0] == '!' || memchr(raw, '*', len) != NULL ||
        memchr(raw, '?', len) != NULL || memchr(raw, '[', len) != NULL) {
        (void)fci_err_set(err, FCI_ERR_UNSAFE,
                          "hook dependency path must be a literal relative path");
        return NULL;
    }
    char rawz[FCI_MAX_PATH];
    memcpy(rawz, raw, len);
    rawz[len] = '\0';
    if (!fci_path_is_safe_rel(rawz)) {
        (void)fci_err_set(err, FCI_ERR_UNSAFE,
                          "unsafe hook dependency path '%s'", rawz);
        return NULL;
    }
    char   norm[FCI_MAX_PATH];
    size_t pos = 0U;
    size_t i   = 0U;
    while (i < len) {
        while (i < len && (raw[i] == '/' || raw[i] == '\\')) {
            i++;
        }
        if (i >= len) {
            break;
        }
        size_t start = i;
        while (i < len && raw[i] != '/' && raw[i] != '\\') {
            i++;
        }
        size_t seg_len = i - start;
        if (seg_len == 1U && raw[start] == '.') {
            continue;
        }
        if (seg_len == 2U && raw[start] == '.' && raw[start + 1U] == '.') {
            (void)fci_err_set(err, FCI_ERR_UNSAFE,
                              "unsafe hook dependency path '%s'", rawz);
            return NULL;
        }
        if (pos > 0U) {
            if (pos + 1U >= sizeof(norm)) {
                (void)fci_err_set(err, FCI_ERR_LIMIT, "hook dependency path too long");
                return NULL;
            }
            norm[pos++] = '/';
        }
        if (seg_len >= sizeof(norm) - pos) {
            (void)fci_err_set(err, FCI_ERR_LIMIT, "hook dependency path too long");
            return NULL;
        }
        memcpy(norm + pos, raw + start, seg_len);
        pos += seg_len;
    }
    if (pos == 0U) {
        (void)fci_err_set(err, FCI_ERR_UNSAFE,
                          "hook dependency path resolves to workspace root");
        return NULL;
    }
    norm[pos] = '\0';
    if (!fci_path_is_safe_rel(norm)) {
        (void)fci_err_set(err, FCI_ERR_UNSAFE, "unsafe hook dependency path '%s'", norm);
        return NULL;
    }
    return hook_strndup_malloc(norm, pos);
}

static fci_status_t parse_hook_string_array(const JsonValue *v, const char *field,
                                            size_t max_items, size_t max_str_len,
                                            bool is_path, hook_str_vec_t *out,
                                            fci_err_t *err) {
    if (!json_is_array(v)) {
        return fci_err_set(err, FCI_ERR_PARSE, "hook output '%s' must be an array",
                           field);
    }
    uint32_t len = 0U;
    (void)json_get_arr_len(v, &len);
    if ((size_t)len > max_items) {
        return fci_err_set(err, FCI_ERR_LIMIT,
                           "hook output '%s' exceeds %zu items", field, max_items);
    }
    for (uint32_t i = 0U; i < len; ++i) {
        JsonValue  *elem = NULL;
        const char *s    = NULL;
        size_t      slen = 0U;
        if (json_arr_get(v, i, &elem) != JSON_OK) {
            return fci_err_set(err, FCI_ERR_PARSE, "hook output '%s[%u]' invalid",
                               field, i);
        }
        char what[96];
        (void)snprintf(what, sizeof(what), "hook output '%s[%u]'", field, i);
        if (!hook_json_string(elem, &s, &slen, what, err)) {
            return err != NULL ? err->code : FCI_ERR_PARSE;
        }
        if (slen > max_str_len) {
            return fci_err_set(err, FCI_ERR_LIMIT,
                               "hook output '%s[%u]' exceeds %zu bytes",
                               field, i, max_str_len);
        }
        char *item = NULL;
        if (is_path) {
            item = hook_normalize_dep_path(s, slen, err);
            if (item == NULL) {
                return err != NULL ? err->code : FCI_ERR_UNSAFE;
            }
        } else {
            if (memchr(s, '\0', slen) != NULL) {
                return fci_err_set(err, FCI_ERR_PARSE,
                                   "hook output '%s[%u]' contains NUL", field, i);
            }
            item = hook_strndup_malloc(s, slen);
            if (item == NULL) {
                return fci_err_set(err, FCI_ERR_NOMEM, "OOM copying hook output");
            }
        }
        if (!hook_str_vec_push(out, item)) {
            free(item);
            return fci_err_set(err, FCI_ERR_NOMEM, "OOM storing hook output");
        }
    }
    hook_sort_dedup_vec(out);
    return FCI_OK;
}

fci_status_t fci_hook_parse_output(const char *json, size_t json_len,
                                   fci_hook_result_t *out, fci_err_t *err) {
    if (out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid hook output result");
    }
    memset(out, 0, sizeof(*out));
    out->cacheable = true;
    if (json == NULL) {
        return fci_err_set(err, FCI_ERR_PARSE, "hook produced no output");
    }
    JsonArena *ja = json_arena_create(NULL, 16U * 1024U);
    if (ja == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM creating hook JSON arena");
    }
    JsonError  jerr = JSON_OK;
    JsonValue *root = json_parse(ja, json, json_len, &jerr);
    if (root == NULL || !json_is_object(root)) {
        const char *msg = json_error_str(jerr);
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_PARSE, "invalid hook JSON output: %s",
                           (root == NULL && msg != NULL) ? msg : "root must be object");
    }
    JsonValue *deps_v  = NULL;
    JsonValue *cache_v = NULL;
    JsonValue *dig_v   = NULL;
    JsonValue *rsn_v   = NULL;
    uint32_t   len     = 0U;
    (void)json_get_obj_len(root, &len);
    for (uint32_t i = 0U; i < len; ++i) {
        const char *key  = NULL;
        uint32_t    klen = 0U;
        JsonValue  *val  = NULL;
        if (json_obj_iter(root, i, &key, &klen, &val) != JSON_OK) {
            json_arena_destroy(ja);
            return fci_err_set(err, FCI_ERR_PARSE, "failed iterating hook JSON output");
        }
        if (hook_field_match(key, klen, "dependencies")) {
            if (deps_v != NULL) {
                json_arena_destroy(ja);
                return fci_err_set(err, FCI_ERR_PARSE,
                                   "hook output duplicate field 'dependencies'");
            }
            deps_v = val;
        } else if (hook_field_match(key, klen, "cacheable")) {
            if (cache_v != NULL) {
                json_arena_destroy(ja);
                return fci_err_set(err, FCI_ERR_PARSE,
                                   "hook output duplicate field 'cacheable'");
            }
            cache_v = val;
        } else if (hook_field_match(key, klen, "digest_inputs")) {
            if (dig_v != NULL) {
                json_arena_destroy(ja);
                return fci_err_set(err, FCI_ERR_PARSE,
                                   "hook output duplicate field 'digest_inputs'");
            }
            dig_v = val;
        } else if (hook_field_match(key, klen, "reason")) {
            if (rsn_v != NULL) {
                json_arena_destroy(ja);
                return fci_err_set(err, FCI_ERR_PARSE,
                                   "hook output duplicate field 'reason'");
            }
            rsn_v = val;
        } else {
            char kbuf[96];
            size_t copy = (size_t)klen;
            if (copy >= sizeof(kbuf)) {
                copy = sizeof(kbuf) - 1U;
            }
            memcpy(kbuf, key, copy);
            kbuf[copy] = '\0';
            json_arena_destroy(ja);
            return fci_err_set(err, FCI_ERR_PARSE,
                               "hook output has unknown field '%s'", kbuf);
        }
    }
    if (deps_v == NULL) {
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_PARSE,
                           "hook output missing required 'dependencies' array");
    }
    if (cache_v != NULL) {
        bool bv = true;
        if (!json_is_bool(cache_v) || json_get_bool(cache_v, &bv) != JSON_OK) {
            json_arena_destroy(ja);
            return fci_err_set(err, FCI_ERR_PARSE,
                               "hook output 'cacheable' must be a boolean");
        }
        out->cacheable = bv;
    }
    fci_status_t st = FCI_OK;
    hook_str_vec_t deps;
    memset(&deps, 0, sizeof(deps));
    st = parse_hook_string_array(deps_v, "dependencies",
                                 (size_t)FCI_HOOK_MAX_DEPS,
                                 (size_t)FCI_MAX_PATH - 1U, true, &deps, err);
    if (st != FCI_OK) {
        hook_str_vec_free(&deps);
        json_arena_destroy(ja);
        return st;
    }
    hook_str_vec_t digs;
    memset(&digs, 0, sizeof(digs));
    if (dig_v != NULL) {
        st = parse_hook_string_array(dig_v, "digest_inputs",
                                     (size_t)FCI_HOOK_MAX_DIGEST_INPUTS,
                                     (size_t)FCI_HOOK_MAX_DIGEST_INPUT_LEN,
                                     false, &digs, err);
        if (st != FCI_OK) {
            hook_str_vec_free(&deps);
            hook_str_vec_free(&digs);
            json_arena_destroy(ja);
            return st;
        }
    }
    if (rsn_v != NULL) {
        const char *rs = NULL;
        size_t      rl = 0U;
        if (!hook_json_string(rsn_v, &rs, &rl, "hook output 'reason'", err)) {
            hook_str_vec_free(&deps);
            hook_str_vec_free(&digs);
            json_arena_destroy(ja);
            return err != NULL ? err->code : FCI_ERR_PARSE;
        }
        if (rl >= (size_t)FCI_HOOK_MAX_REASON) {
            hook_str_vec_free(&deps);
            hook_str_vec_free(&digs);
            json_arena_destroy(ja);
            return fci_err_set(err, FCI_ERR_LIMIT,
                               "hook output 'reason' exceeds %u bytes",
                               (unsigned)(FCI_HOOK_MAX_REASON - 1U));
        }
        memcpy(out->reason, rs, rl);
        out->reason[rl] = '\0';
    }
    json_arena_destroy(ja);
    out->dependencies     = deps.items;
    out->dependency_count = deps.count;
    out->digest_inputs    = digs.items;
    out->digest_input_count = digs.count;
    if (!out->cacheable && out->reason[0] == '\0') {
        (void)snprintf(out->reason, sizeof(out->reason), "hook marked step uncacheable");
    }
    return FCI_OK;
}

void fci_hook_result_free(fci_hook_result_t *res) {
    if (res == NULL) {
        return;
    }
    for (size_t i = 0U; i < res->dependency_count; ++i) {
        free(res->dependencies[i]);
    }
    free(res->dependencies);
    for (size_t i = 0U; i < res->digest_input_count; ++i) {
        free(res->digest_inputs[i]);
    }
    free(res->digest_inputs);
    memset(res, 0, sizeof(*res));
}

/* ---- Executable resolution / identity hashing ---- */

static fci_status_t hook_abs_workspace(const char *workspace_root, char *out,
                                       size_t cap, fci_err_t *err) {
    const char *ws = (workspace_root != NULL && workspace_root[0] != '\0')
                     ? workspace_root : ".";
    if (hook_is_abs_path(ws)) {
        int n = snprintf(out, cap, "%s", ws);
        if (n < 0 || (size_t)n >= cap) {
            return fci_err_set(err, FCI_ERR_LIMIT, "workspace path too long");
        }
        return FCI_OK;
    }
    char cwd[FCI_MAX_PATH];
    fci_status_t st = fci_getcwd(cwd, sizeof(cwd), err);
    if (st != FCI_OK) {
        return st;
    }
    if (strcmp(ws, ".") == 0) {
        int n = snprintf(out, cap, "%s", cwd);
        if (n < 0 || (size_t)n >= cap) {
            return fci_err_set(err, FCI_ERR_LIMIT, "workspace path too long");
        }
        return FCI_OK;
    }
    int n = snprintf(out, cap, "%s/%s", cwd, ws);
    if (n < 0 || (size_t)n >= cap) {
        return fci_err_set(err, FCI_ERR_LIMIT, "workspace path too long");
    }
    return FCI_OK;
}

static bool hook_exec_candidate(const char *cand, char *out, size_t cap) {
    if (cand == NULL || cand[0] == '\0') {
        return false;
    }
    if (fci_is_regular_file(cand)) {
        int n = snprintf(out, cap, "%s", cand);
        return n > 0 && (size_t)n < cap;
    }
#if defined(FCI_OS_WINDOWS)
    char alt[FCI_MAX_PATH];
    if (strlen(cand) + 5U < sizeof(alt)) {
        int n = snprintf(alt, sizeof(alt), "%s.exe", cand);
        if (n > 0 && (size_t)n < sizeof(alt) && fci_is_regular_file(alt)) {
            int m = snprintf(out, cap, "%s", alt);
            return m > 0 && (size_t)m < cap;
        }
    }
    if (strlen(cand) + 5U < sizeof(alt)) {
        int n = snprintf(alt, sizeof(alt), "%s.com", cand);
        if (n > 0 && (size_t)n < sizeof(alt) && fci_is_regular_file(alt)) {
            int m = snprintf(out, cap, "%s", alt);
            return m > 0 && (size_t)m < cap;
        }
    }
#endif
    return false;
}

static const char *hook_trim_dot_slash(const char *p) {
    while (p[0] == '.' && (p[1] == '/' || p[1] == '\\')) {
        p += 2;
        while (*p == '/' || *p == '\\') {
            p++;
        }
    }
    return p;
}

static fci_status_t hook_resolve_executable(const char *cmd, const char *workspace_root,
                                            char *out, size_t cap, fci_err_t *err) {
    if (cmd == NULL || cmd[0] == '\0') {
        return fci_err_set(err, FCI_ERR_INVAL, "empty hook executable path");
    }
    char ws_abs[FCI_MAX_PATH];
    fci_status_t st = hook_abs_workspace(workspace_root, ws_abs, sizeof(ws_abs), err);
    if (st != FCI_OK) {
        return st;
    }
    bool path_ish = hook_has_path_sep(cmd) || hook_is_drive_relative(cmd);
    if (path_ish) {
        if (hook_is_drive_relative(cmd) && !hook_is_abs_path(cmd)) {
            return fci_err_set(err, FCI_ERR_UNSAFE,
                               "drive-relative hook executable not allowed: %s", cmd);
        }
        char cand[FCI_MAX_PATH];
        if (hook_is_abs_path(cmd)) {
            int n = snprintf(cand, sizeof(cand), "%s", cmd);
            if (n < 0 || (size_t)n >= sizeof(cand)) {
                return fci_err_set(err, FCI_ERR_LIMIT, "hook executable path too long");
            }
        } else {
            const char *rel = hook_trim_dot_slash(cmd);
            if (fci_path_join(cand, sizeof(cand), ws_abs, rel) != FCI_OK) {
                return fci_err_set(err, FCI_ERR_LIMIT, "hook executable path too long");
            }
        }
        if (hook_exec_candidate(cand, out, cap)) {
            return FCI_OK;
        }
        return fci_err_set(err, FCI_ERR_NOTFOUND, "hook executable not found: %s", cmd);
    }

    const char *path = fci_getenv("PATH");
#ifdef FCI_OS_WINDOWS
    const char sep = ';';
#else
    const char sep = ':';
    if (path == NULL || path[0] == '\0') {
        path = "/usr/local/bin:/usr/bin:/bin";
    }
#endif
    if (path == NULL) {
        path = "";
    }
    const char *p = path;
    while (true) {
        const char *end = strchr(p, sep);
        size_t      slen = (end != NULL) ? (size_t)(end - p) : strlen(p);
        while (slen > 0U && (*p == ' ' || *p == '\t')) {
            p++;
            slen--;
        }
        while (slen > 0U && (p[slen - 1U] == ' ' || p[slen - 1U] == '\t')) {
            slen--;
        }
#if defined(FCI_OS_WINDOWS)
        if (slen >= 2U && p[0] == '"' && p[slen - 1U] == '"') {
            p++;
            slen -= 2U;
        }
#endif
        char dir[FCI_MAX_PATH];
        if (slen == 0U) {
            int n = snprintf(dir, sizeof(dir), ".");
            if (n <= 0 || (size_t)n >= sizeof(dir)) {
                slen = 0U;
            } else {
                slen = (size_t)n;
            }
        } else if (slen >= sizeof(dir)) {
            slen = 0U;
        } else {
            memcpy(dir, p, slen);
            dir[slen] = '\0';
        }
        if (slen > 0U) {
            char absdir[FCI_MAX_PATH];
            if (hook_is_abs_path(dir)) {
                int n = snprintf(absdir, sizeof(absdir), "%s", dir);
                if (n <= 0 || (size_t)n >= sizeof(absdir)) {
                    absdir[0] = '\0';
                }
            } else {
                if (fci_path_join(absdir, sizeof(absdir), ws_abs, dir) != FCI_OK) {
                    absdir[0] = '\0';
                }
            }
            if (absdir[0] != '\0') {
                char cand[FCI_MAX_PATH];
                if (fci_path_join(cand, sizeof(cand), absdir, cmd) == FCI_OK &&
                    hook_exec_candidate(cand, out, cap)) {
                    return FCI_OK;
                }
            }
        }
        if (end == NULL) {
            break;
        }
        p = end + 1;
    }
    return fci_err_set(err, FCI_ERR_NOTFOUND, "hook executable not found in PATH: %s",
                       cmd);
}

static fci_status_t hook_hash_identity(const fci_hook_def_t *hook,
                                       const char *workspace_root,
                                       fci_blake3_t *h, fci_err_t *err) {
    if (hook == NULL || hook->command == NULL || hook->command_count == 0U ||
        hook->command_count > (size_t)FCI_MAX_ARGV) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid hook definition");
    }
    uint64_t timeout_ms = (hook->timeout_ms == 0ULL) ? FCI_HOOK_DEFAULT_TIMEOUT_MS
                                                     : hook->timeout_ms;
    if (timeout_ms > FCI_HOOK_MAX_TIMEOUT_MS) {
        return fci_err_set(err, FCI_ERR_INVAL, "hook timeout_ms out of range");
    }
    size_t maxout = (hook->max_output_bytes == 0U) ? (size_t)FCI_HOOK_DEFAULT_OUTPUT_BYTES
                                                   : hook->max_output_bytes;
    if (maxout < (size_t)FCI_HOOK_MIN_OUTPUT_BYTES ||
        maxout > (size_t)FCI_HOOK_MAX_OUTPUT_BYTES) {
        return fci_err_set(err, FCI_ERR_INVAL, "hook max_output_bytes out of range");
    }
    char exe[FCI_MAX_PATH];
    fci_status_t st = hook_resolve_executable(hook->command[0], workspace_root,
                                              exe, sizeof(exe), err);
    if (st != FCI_OK) {
        return st;
    }
    hash_str_field(h, "fastci-hook-identity-v1");
    hash_str_field(h, hook->name != NULL ? hook->name : "");
    hash_u64_field(h, timeout_ms);
    hash_u64_field(h, (uint64_t)maxout);
    hash_u64_field(h, (uint64_t)hook->language_count);
    for (size_t i = 0U; i < hook->language_count; ++i) {
        hash_str_field(h, hook->languages[i]);
    }
    hash_u64_field(h, (uint64_t)hook->command_count);
    for (size_t i = 0U; i < hook->command_count; ++i) {
        hash_str_field(h, hook->command[i]);
    }
    hash_str_field(h, "executable");
    hash_str_field(h, exe);
    fci_digest_t exe_dig;
    st = fci_blake3_file(exe, &exe_dig, NULL, err);
    if (st != FCI_OK) {
        char detail[512];
        (void)snprintf(detail, sizeof(detail), "%s",
                       (err != NULL && err->msg[0] != '\0') ? err->msg : "I/O error");
        return fci_err_set(err, st, "cannot hash hook executable '%s': %s",
                           exe, detail);
    }
    fci_blake3_update(h, exe_dig.bytes, 32U);
    return FCI_OK;
}

/* ---- Sanitized hook environment ---- */

typedef struct {
    fci_env_kv_t *entries;
    char        **storage;
    size_t        count;
    size_t        cap;
} hook_env_builder_t;

static void hook_env_free(hook_env_builder_t *env) {
    if (env == NULL) {
        return;
    }
    for (size_t i = 0U; i < env->count * 2U; ++i) {
        free(env->storage[i]);
    }
    free(env->storage);
    free(env->entries);
    memset(env, 0, sizeof(*env));
}

static bool hook_env_push(hook_env_builder_t *env, const char *key, const char *val) {
    if (key == NULL || val == NULL) {
        return true;
    }
    if (env->count == env->cap) {
        size_t ncap = (env->cap == 0U) ? 32U : (env->cap * 2U);
        fci_env_kv_t *ne = (fci_env_kv_t *)realloc(env->entries,
                                                   ncap * sizeof(fci_env_kv_t));
        if (ne == NULL) {
            return false;
        }
        env->entries = ne;
        char **ns = (char **)realloc(env->storage, ncap * 2U * sizeof(char *));
        if (ns == NULL) {
            return false;
        }
        env->storage = ns;
        env->cap     = ncap;
    }
    char *kcopy = hook_strndup_malloc(key, strlen(key));
    char *vcopy = (kcopy != NULL) ? hook_strndup_malloc(val, strlen(val)) : NULL;
    if (kcopy == NULL || vcopy == NULL) {
        free(kcopy);
        free(vcopy);
        return false;
    }
    env->storage[env->count * 2U]      = kcopy;
    env->storage[env->count * 2U + 1U] = vcopy;
    env->entries[env->count].key       = kcopy;
    env->entries[env->count].val       = vcopy;
    env->count++;
    return true;
}

typedef struct {
    char  *buf;
    size_t len;
    size_t cap;
    bool   oom;
    bool   limit;
} hook_sb_t;

static bool hook_sb_reserve(hook_sb_t *sb, size_t add) {
    if (sb->oom || sb->limit) {
        return false;
    }
    size_t need = sb->len + add + 1U;
    if (need > 16384U) {
        sb->limit = true;
        return false;
    }
    if (need > sb->cap) {
        size_t ncap = (sb->cap == 0U) ? 128U : sb->cap;
        while (ncap < need) {
            ncap *= 2U;
        }
        char *nb = (char *)realloc(sb->buf, ncap);
        if (nb == NULL) {
            sb->oom = true;
            return false;
        }
        sb->buf = nb;
        sb->cap = ncap;
    }
    return true;
}

static bool hook_sb_putc(hook_sb_t *sb, char c) {
    if (!hook_sb_reserve(sb, 1U)) {
        return false;
    }
    sb->buf[sb->len++] = c;
    sb->buf[sb->len]   = '\0';
    return true;
}

static bool hook_sb_puts(hook_sb_t *sb, const char *s) {
    size_t n = strlen(s);
    if (!hook_sb_reserve(sb, n)) {
        return false;
    }
    memcpy(sb->buf + sb->len, s, n);
    sb->len += n;
    sb->buf[sb->len] = '\0';
    return true;
}

static bool hook_sb_json_string(hook_sb_t *sb, const char *s) {
    if (!hook_sb_putc(sb, '"')) {
        return false;
    }
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; ++p) {
        unsigned char c = *p;
        if (c == '"' || c == '\\') {
            if (!hook_sb_putc(sb, '\\') || !hook_sb_putc(sb, (char)c)) {
                return false;
            }
        } else if (c == '\b') {
            if (!hook_sb_puts(sb, "\\b")) return false;
        } else if (c == '\f') {
            if (!hook_sb_puts(sb, "\\f")) return false;
        } else if (c == '\n') {
            if (!hook_sb_puts(sb, "\\n")) return false;
        } else if (c == '\r') {
            if (!hook_sb_puts(sb, "\\r")) return false;
        } else if (c == '\t') {
            if (!hook_sb_puts(sb, "\\t")) return false;
        } else if (c < 0x20U) {
            char esc[8];
            (void)snprintf(esc, sizeof(esc), "\\u%04x", (unsigned)c);
            if (!hook_sb_puts(sb, esc)) return false;
        } else if (!hook_sb_putc(sb, (char)c)) {
            return false;
        }
    }
    return hook_sb_putc(sb, '"');
}

static char *hook_build_args_json(const fci_hook_request_t *req, fci_err_t *err) {
    if (req->tool_argv == NULL || req->tool_argc == 0U) {
        return NULL;
    }
    if (req->tool_argc > (size_t)FCI_MAX_ARGV) {
        (void)fci_err_set(err, FCI_ERR_LIMIT, "hook context argv exceeds limit");
        return NULL;
    }
    hook_sb_t sb;
    memset(&sb, 0, sizeof(sb));
    if (!hook_sb_putc(&sb, '[')) {
        free(sb.buf);
        return NULL;
    }
    for (size_t i = 0U; i < req->tool_argc; ++i) {
        if (req->tool_argv[i] == NULL) {
            continue;
        }
        if (i > 0U && !hook_sb_putc(&sb, ',')) {
            free(sb.buf);
            return NULL;
        }
        if (!hook_sb_json_string(&sb, req->tool_argv[i])) {
            (void)fci_err_set(err, sb.limit ? FCI_ERR_LIMIT : FCI_ERR_NOMEM,
                              sb.limit ? "hook context argv too large"
                                       : "OOM building hook context argv");
            free(sb.buf);
            return NULL;
        }
    }
    if (!hook_sb_putc(&sb, ']')) {
        free(sb.buf);
        return NULL;
    }
    return sb.buf;
}

static fci_status_t hook_build_env(const fci_hook_def_t *hook,
                                   const fci_hook_request_t *req,
                                   const char *ws_abs,
                                   hook_env_builder_t *env,
                                   char **args_json_out,
                                   fci_err_t *err) {
    static const char *const k_keep[] = {
        "PATH", "TEMP", "TMP", "TMPDIR", "HOME", "USERPROFILE",
        "SYSTEMROOT", "WINDIR", "SYSTEMDRIVE", "COMSPEC", "PATHEXT"
    };
    memset(env, 0, sizeof(*env));
    *args_json_out = NULL;
    for (size_t i = 0U; i < sizeof(k_keep) / sizeof(k_keep[0]); ++i) {
        const char *val = fci_getenv(k_keep[i]);
        if (val != NULL && val[0] != '\0') {
            if (!hook_env_push(env, k_keep[i], val)) {
                hook_env_free(env);
                return fci_err_set(err, FCI_ERR_NOMEM, "OOM building hook environment");
            }
        }
    }
    const char *kind = (req->kind != NULL && req->kind[0] != '\0') ? req->kind : "dep";
    fci_err_t aerr;
    fci_err_clear(&aerr);
    char *args_json = hook_build_args_json(req, &aerr);
    if (args_json == NULL && aerr.code != FCI_OK) {
        hook_env_free(env);
        return fci_err_set(err, aerr.code, "%s", aerr.msg);
    }
    *args_json_out = args_json;
    bool ok = hook_env_push(env, "FASTCI_HOOK", "1") &&
              hook_env_push(env, "FASTCI_HOOK_ACTIVE", "1") &&
              hook_env_push(env, "FASTCI_CC_DISABLE", "1") &&
              hook_env_push(env, "FASTCI_HOOK_KIND", kind) &&
              hook_env_push(env, "FASTCI_HOOK_NAME", hook->name != NULL ? hook->name : "") &&
              hook_env_push(env, "FASTCI_HOOK_WORKSPACE", ws_abs) &&
              hook_env_push(env, "FASTCI_HOOK_CWD", ws_abs);
    if (ok && req->job_cwd != NULL && req->job_cwd[0] != '\0') {
        ok = hook_env_push(env, "FASTCI_HOOK_JOB_CWD", req->job_cwd);
    }
    if (ok && req->job_id != NULL) {
        ok = hook_env_push(env, "FASTCI_HOOK_JOB", req->job_id);
    }
    if (ok && req->lang != NULL) {
        ok = hook_env_push(env, "FASTCI_HOOK_LANG", req->lang);
    }
    if (ok && req->tool != NULL) {
        ok = hook_env_push(env, "FASTCI_HOOK_TOOL", req->tool);
    }
    if (ok && req->source != NULL) {
        ok = hook_env_push(env, "FASTCI_HOOK_SOURCE", req->source);
    }
    if (ok && req->output != NULL) {
        ok = hook_env_push(env, "FASTCI_HOOK_OUTPUT", req->output);
    }
    if (ok && args_json != NULL) {
        ok = hook_env_push(env, "FASTCI_HOOK_ARGS", args_json);
    }
    if (!ok) {
        free(args_json);
        *args_json_out = NULL;
        hook_env_free(env);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM building hook environment");
    }
    return FCI_OK;
}

/* ---- Hook execution ---- */

fci_status_t fci_hook_run(const fci_hook_def_t *hook,
                          const fci_hook_request_t *req,
                          fci_hook_result_t *out, fci_err_t *err) {
    if (hook == NULL || req == NULL || out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid hook_run arguments");
    }
    memset(out, 0, sizeof(*out));
    out->cacheable = true;
    if (hook->command == NULL || hook->command_count == 0U ||
        hook->command_count > (size_t)FCI_MAX_ARGV) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid hook command");
    }
    uint64_t timeout_ms = (hook->timeout_ms == 0ULL) ? FCI_HOOK_DEFAULT_TIMEOUT_MS
                                                     : hook->timeout_ms;
    if (timeout_ms > FCI_HOOK_MAX_TIMEOUT_MS) {
        return fci_err_set(err, FCI_ERR_INVAL, "hook timeout_ms out of range");
    }
    size_t maxout = (hook->max_output_bytes == 0U) ? (size_t)FCI_HOOK_DEFAULT_OUTPUT_BYTES
                                                   : hook->max_output_bytes;
    if (maxout < (size_t)FCI_HOOK_MIN_OUTPUT_BYTES ||
        maxout > (size_t)FCI_HOOK_MAX_OUTPUT_BYTES) {
        return fci_err_set(err, FCI_ERR_INVAL, "hook max_output_bytes out of range");
    }
    const char *active = fci_getenv("FASTCI_HOOK_ACTIVE");
    if (active != NULL && strcmp(active, "1") == 0) {
        return fci_err_set(err, FCI_ERR_UNSUP,
                           "nested hook invocation refused (recursion guard)");
    }
    const char *hname = (hook->name != NULL && hook->name[0] != '\0')
                        ? hook->name : "hook";
    char ws_abs[FCI_MAX_PATH];
    fci_status_t st = hook_abs_workspace(req->workspace_root, ws_abs,
                                         sizeof(ws_abs), err);
    if (st != FCI_OK) {
        return st;
    }
    char exe[FCI_MAX_PATH];
    st = hook_resolve_executable(hook->command[0], req->workspace_root,
                                 exe, sizeof(exe), err);
    if (st != FCI_OK) {
        char detail[512];
        (void)snprintf(detail, sizeof(detail), "%s",
                       (err != NULL && err->msg[0] != '\0') ? err->msg
                                                            : fci_status_str(st));
        return fci_err_set(err, st, "hook '%s': %s", hname, detail);
    }

    const char **exec_argv = (const char **)calloc(hook->command_count + 1U,
                                                   sizeof(const char *));
    if (exec_argv == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM building hook argv");
    }
    exec_argv[0] = exe;
    bool argv_ok = true;
    for (size_t i = 1U; i < hook->command_count; ++i) {
        if (hook->command[i] == NULL) {
            argv_ok = false;
            break;
        }
        exec_argv[i] = hook->command[i];
    }
    if (!argv_ok) {
        free(exec_argv);
        return fci_err_set(err, FCI_ERR_INVAL, "hook '%s' command contains null arg",
                           hname);
    }

    hook_env_builder_t env;
    char *args_json = NULL;
    st = hook_build_env(hook, req, ws_abs, &env, &args_json, err);
    if (st != FCI_OK) {
        free(exec_argv);
        return st;
    }

    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = exec_argv;
    spec.argc             = hook->command_count;
    spec.cwd              = ws_abs;
    spec.env              = env.entries;
    spec.env_count        = env.count;
    spec.clear_env        = true;
    spec.timeout_ms       = timeout_ms;
    spec.max_output_bytes = maxout;
    spec.merge_stderr     = false;
    spec.inherit_stdio    = false;

    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    fci_err_t lerr;
    fci_err_clear(&lerr);
    st = fci_proc_run(&spec, &pres, &lerr);
    if (st != FCI_OK) {
        char detail[512];
        (void)snprintf(detail, sizeof(detail), "%s",
                       lerr.msg[0] != '\0' ? lerr.msg : fci_status_str(st));
        fci_proc_result_free(&pres);
        free(args_json);
        hook_env_free(&env);
        free(exec_argv);
        return fci_err_set(err, st, "hook '%s' spawn failed: %s", hname, detail);
    }
    if (pres.timed_out) {
        fci_proc_result_free(&pres);
        free(args_json);
        hook_env_free(&env);
        free(exec_argv);
        return fci_err_set(err, FCI_ERR_TIMEOUT, "hook '%s' timed out after %llu ms",
                           hname, (unsigned long long)timeout_ms);
    }
    if (pres.output_truncated) {
        fci_proc_result_free(&pres);
        free(args_json);
        hook_env_free(&env);
        free(exec_argv);
        return fci_err_set(err, FCI_ERR_LIMIT,
                           "hook '%s' output exceeded %zu bytes", hname, maxout);
    }
    if (pres.exit_code != 0) {
        int ec = pres.exit_code;
        fci_proc_result_free(&pres);
        free(args_json);
        hook_env_free(&env);
        free(exec_argv);
        return fci_err_set(err, FCI_ERR_IO, "hook '%s' exited with status %d",
                           hname, ec);
    }
    fci_err_clear(&lerr);
    st = fci_hook_parse_output(pres.stdout_buf != NULL ? pres.stdout_buf : "",
                               pres.stdout_len, out, &lerr);
    if (st != FCI_OK) {
        fci_hook_result_free(out);
        fci_proc_result_free(&pres);
        free(args_json);
        hook_env_free(&env);
        free(exec_argv);
        return fci_err_set(err, st, "hook '%s' invalid output: %s", hname,
                           lerr.msg[0] != '\0' ? lerr.msg : fci_status_str(st));
    }
    out->duration_ns = pres.duration_ns;
    fci_proc_result_free(&pres);
    free(args_json);
    hook_env_free(&env);
    free(exec_argv);
    return FCI_OK;
}

/* ---- Dependency hashing + key contribution ---- */

static fci_status_t hook_hash_dep_file(fci_blake3_t *h, fci_statcache_t *sc,
                                       fci_statcache_verify_t verify_mode,
                                       const char *full, const char *rel_label,
                                       fci_err_t *err) {
    hash_str_field(h, rel_label);
    fci_digest_t dig;
    fci_status_t st;
    if (sc != NULL) {
        st = fci_statcache_hash_file_ex(sc, full, verify_mode, &dig, NULL, NULL, err);
    } else {
        st = fci_blake3_file(full, &dig, NULL, err);
    }
    if (st != FCI_OK) {
        return st;
    }
    fci_blake3_update(h, dig.bytes, 32U);
    return FCI_OK;
}

static fci_status_t hook_hash_dep_path(fci_blake3_t *h, fci_statcache_t *sc,
                                       fci_statcache_verify_t verify_mode,
                                       const char *workspace_root,
                                       const char *dep, fci_err_t *err) {
    char full[FCI_MAX_PATH];
    const char *ws = (workspace_root != NULL && workspace_root[0] != '\0')
                     ? workspace_root : ".";
    if (fci_path_join(full, sizeof(full), ws, dep) != FCI_OK) {
        return fci_err_set(err, FCI_ERR_LIMIT, "hook dependency path too long: %s", dep);
    }
    fci_stat_t stinfo;
    if (fci_stat(full, &stinfo) != FCI_OK || !stinfo.exists) {
        return fci_err_set(err, FCI_ERR_NOTFOUND,
                           "hook dependency not found: %s", dep);
    }
    hash_str_field(h, dep);
    if (stinfo.is_dir) {
        fci_str_list_t files;
        memset(&files, 0, sizeof(files));
        /* Explicitly declared dependency directories must hash everything
         * underneath them, including nested cache/build-looking names. */
        fci_status_t st = fci_walk_files_strict(full, false, true, &files, err);
        if (st != FCI_OK) {
            fci_str_list_free(&files);
            return st;
        }
        hash_u64_field(h, (uint64_t)files.count);
        for (size_t i = 0U; i < files.count; ++i) {
            char fpath[FCI_MAX_PATH];
            if (fci_path_join(fpath, sizeof(fpath), full, files.paths[i]) != FCI_OK) {
                fci_str_list_free(&files);
                return fci_err_set(err, FCI_ERR_LIMIT,
                                   "hook dependency path too long: %s", dep);
            }
            char label[FCI_MAX_PATH * 2U];
            int  n = snprintf(label, sizeof(label), "%s/%s", dep, files.paths[i]);
            if (n < 0 || (size_t)n >= sizeof(label)) {
                fci_str_list_free(&files);
                return fci_err_set(err, FCI_ERR_LIMIT,
                                   "hook dependency path too long: %s", dep);
            }
            st = hook_hash_dep_file(h, sc, verify_mode, fpath, label, err);
            if (st != FCI_OK) {
                fci_str_list_free(&files);
                return st;
            }
        }
        fci_str_list_free(&files);
        return FCI_OK;
    }
    return hook_hash_dep_file(h, sc, verify_mode, full, dep, err);
}

fci_status_t fci_hook_run_and_hash(const fci_hook_def_t *hook,
                                   const fci_hook_request_t *req,
                                   fci_statcache_t *sc,
                                   fci_statcache_verify_t verify_mode,
                                   fci_blake3_t *h,
                                   size_t *out_dep_count,
                                   fci_err_t *err) {
    if (hook == NULL || req == NULL || h == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid hook_run_and_hash arguments");
    }
    if (out_dep_count != NULL) {
        *out_dep_count = 0U;
    }
    fci_status_t st = hook_hash_identity(hook, req->workspace_root, h, err);
    if (st != FCI_OK) {
        return st;
    }
    fci_hook_result_t res;
    memset(&res, 0, sizeof(res));
    st = fci_hook_run(hook, req, &res, err);
    if (st != FCI_OK) {
        return st;
    }
    if (!res.cacheable) {
        char reason[FCI_HOOK_MAX_REASON];
        (void)snprintf(reason, sizeof(reason), "%s",
                       res.reason[0] != '\0' ? res.reason : "hook marked step uncacheable");
        fci_hook_result_free(&res);
        return fci_err_set(err, FCI_ERR_UNSUP, "hook '%s' cacheable=false: %s",
                           (hook->name != NULL) ? hook->name : "hook", reason);
    }
    hash_str_field(h, "deps");
    hash_u64_field(h, (uint64_t)res.dependency_count);
    for (size_t i = 0U; i < res.dependency_count; ++i) {
        st = hook_hash_dep_path(h, sc, verify_mode, req->workspace_root,
                                res.dependencies[i], err);
        if (st != FCI_OK) {
            char dep_copy[FCI_MAX_PATH];
            char detail[512];
            (void)snprintf(dep_copy, sizeof(dep_copy), "%s", res.dependencies[i]);
            (void)snprintf(detail, sizeof(detail), "%s",
                           (err != NULL && err->msg[0] != '\0') ? err->msg
                                                                : fci_status_str(st));
            fci_hook_result_free(&res);
            return fci_err_set(err, st, "hook '%s' dependency '%s' failed: %s",
                               (hook->name != NULL) ? hook->name : "hook",
                               dep_copy, detail);
        }
    }
    hash_str_field(h, "digest_inputs");
    hash_u64_field(h, (uint64_t)res.digest_input_count);
    for (size_t i = 0U; i < res.digest_input_count; ++i) {
        hash_str_field(h, res.digest_inputs[i]);
    }
    if (out_dep_count != NULL) {
        *out_dep_count = res.dependency_count;
    }
    fci_hook_result_free(&res);
    return FCI_OK;
}

/* ---- ccache integration helper ---- */

static const char *hook_source_extension(const char *source) {
    if (source == NULL) {
        return NULL;
    }
    const char *base = source;
    for (const char *p = source; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    const char *dot = strrchr(base, '.');
    if (dot == NULL || dot[1] == '\0') {
        return NULL;
    }
    return dot + 1;
}

fci_status_t fci_hook_eval_ccache(const char *workspace_root,
                                  const char *const *tool_argv, size_t tool_argc,
                                  const char *tool, const char *source,
                                  const char *output,
                                  fci_statcache_t *sc,
                                  fci_digest_t *contribution_out,
                                  bool *selected_out,
                                  size_t *dep_count_out,
                                  fci_err_t *err) {
    if (selected_out != NULL) {
        *selected_out = false;
    }
    if (dep_count_out != NULL) {
        *dep_count_out = 0U;
    }
    if (contribution_out != NULL) {
        memset(contribution_out, 0, sizeof(*contribution_out));
    }
    if (selected_out == NULL || contribution_out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid hook ccache arguments");
    }
    const char *hooks_file = fci_getenv("FASTCI_HOOKS_FILE");
    const char *want_name  = fci_getenv("FASTCI_DEP_HOOK");
    bool has_file = (hooks_file != NULL && hooks_file[0] != '\0');
    bool has_name = (want_name != NULL && want_name[0] != '\0');
    if (!has_file && !has_name) {
        return FCI_OK; /* unconfigured: preserve current behavior */
    }
    if (has_name && !has_file) {
        return fci_err_set(err, FCI_ERR_NOTFOUND,
                           "FASTCI_DEP_HOOK requires FASTCI_HOOKS_FILE");
    }
    fci_hook_registry_t reg;
    memset(&reg, 0, sizeof(reg));
    fci_status_t st = fci_hook_registry_load(hooks_file, workspace_root, &reg, err);
    if (st != FCI_OK) {
        char detail[512];
        (void)snprintf(detail, sizeof(detail), "%s",
                       (err != NULL && err->msg[0] != '\0') ? err->msg
                                                            : fci_status_str(st));
        return fci_err_set(err, st, "hook config '%s': %s", hooks_file, detail);
    }
    const fci_hook_def_t *hook = NULL;
    if (has_name) {
        hook = fci_hook_registry_find(&reg, want_name);
        if (hook == NULL) {
            fci_hook_registry_free(&reg);
            return fci_err_set(err, FCI_ERR_PARSE,
                               "FASTCI_DEP_HOOK '%s' not found in '%s'",
                               want_name, hooks_file);
        }
    } else {
        const char *ext   = hook_source_extension(source);
        fci_lang_t  dlang = fci_lang_detect_ext(source);
        const char *lname = (dlang != FCI_LANG_AUTO) ? fci_lang_name(dlang) : NULL;
        const char *matches[3];
        size_t      nmatch = 0U;
        if (ext != NULL) matches[nmatch++] = ext;
        if (lname != NULL) matches[nmatch++] = lname;
        if (tool != NULL && tool[0] != '\0') matches[nmatch++] = tool;
        const fci_hook_def_t *found = NULL;
        size_t                found_n = 0U;
        for (size_t i = 0U; i < reg.count; ++i) {
            bool hit = false;
            for (size_t k = 0U; k < nmatch && !hit; ++k) {
                if (fci_hook_language_matches(&reg.hooks[i], matches[k])) {
                    hit = true;
                }
            }
            if (hit) {
                if (found != NULL && found != &reg.hooks[i]) {
                    found_n = 2U;
                    break;
                }
                found = &reg.hooks[i];
                found_n++;
            }
        }
        if (found_n > 1U) {
            fci_hook_registry_free(&reg);
            return fci_err_set(err, FCI_ERR_PARSE,
                               "ambiguous dep hook for source '%s'",
                               source != NULL ? source : "");
        }
        hook = found;
    }
    if (hook == NULL) {
        fci_hook_registry_free(&reg);
        return FCI_OK;
    }
    fci_hook_request_t req;
    memset(&req, 0, sizeof(req));
    req.workspace_root = (workspace_root != NULL && workspace_root[0] != '\0')
                         ? workspace_root : ".";
    req.kind           = "ccache";
    req.tool           = tool;
    req.source         = source;
    req.output         = output;
    req.tool_argv      = tool_argv;
    req.tool_argc      = tool_argc;
    const char *ext    = hook_source_extension(source);
    fci_lang_t  dlang  = fci_lang_detect_ext(source);
    if (dlang != FCI_LANG_AUTO) {
        req.lang = fci_lang_name(dlang);
    } else if (ext != NULL) {
        req.lang = ext;
    }
    fci_blake3_t h;
    fci_blake3_init(&h);
    size_t deps = 0U;
    st = fci_hook_run_and_hash(hook, &req, sc, FCI_STATCACHE_SAMPLE, &h, &deps, err);
    if (st != FCI_OK) {
        fci_hook_registry_free(&reg);
        return st;
    }
    fci_blake3_final(&h, contribution_out);
    if (dep_count_out != NULL) {
        *dep_count_out = deps;
    }
    *selected_out = true;
    fci_hook_registry_free(&reg);
    return FCI_OK;
}
