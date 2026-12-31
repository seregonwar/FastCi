# External Dependency Scanner Hooks

FastCi ships a 10-language dependency scanner for its built-in languages. For
other languages or custom preprocessors, **hooks** run a trusted external
program to report dependencies and cacheability. Hooks are available in DAG
pipelines (manifest `hooks` registry) and in the compiler cache (`fastci wrap`
/ `fastci cc` via environment variables).

Hooks are safe by construction, not sandboxed: the executable is spawned
directly without a shell, with a sanitized environment, workspace cwd, timeout
and bounded stdout/stderr. It still runs with your user's filesystem
permissions, so only configure hooks from trusted repositories/configs.

## Manifest configuration (`fastci.json`)

```json
{
  "version": "1",
  "hooks": {
    "my-hook": {
      "command": ["tools/dep-scan", "--format", "json"],
      "timeout_ms": 5000,
      "max_output_bytes": 262144,
      "languages": ["foo", "bar"]
    }
  },
  "jobs": [
    {
      "id": "build",
      "cmd": ["mycc", "-c", "src/a.foo", "-o", "a.o"],
      "outputs": ["a.o"],
      "dep_hook": "my-hook"
    }
  ]
}
```

- `hooks` is a top-level object of at most 64 hooks. Hook names are 1..128
  characters from `[A-Za-z0-9._-]` and may not be `.` or `..`.
- `command` (required) is a non-empty argv array (max `FCI_MAX_ARGV`), no shell
  string. Arguments up to 4096 bytes each; `${workspace}` and normal manifest
  variables are expanded. A bare command name is resolved on `PATH`; a relative
  path is resolved against the workspace; absolute paths and safe relative
  paths are accepted, drive-relative paths are rejected.
- `timeout_ms` is `1..600000` (default `10000`). On expiry the hook process
  tree/group is killed.
- `max_output_bytes` is `64..4194304` (default `262144`) for bounded hook
  stdout/stderr capture. Exceeding it fails closed.
- `languages` is an optional array of up to 16 language tokens (max 64 chars
  each; `[A-Za-z0-9_+.-:]`) used for `lang`-based binding.

A job selects a hook with `dep_hook` (must name a hook in `hooks`). Otherwise
a job with an explicit `lang` is bound to the unique hook whose `languages`
contains that token; if multiple hooks match, validation fails and asks for an
explicit `dep_hook`. A job with `dep_hook` becomes cacheable only when the hook
reports a cacheable verdict and all dependencies hash successfully.

### Hook environment

Hooks receive a sanitized environment: only `PATH`, `TEMP`, `TMP`, `TMPDIR`,
`HOME`, `USERPROFILE`, `SYSTEMROOT`, `WINDIR`, `SYSTEMDRIVE`, `COMSPEC`,
`PATHEXT` are inherited (when set), plus:

- `FASTCI_HOOK=1`, `FASTCI_HOOK_ACTIVE=1`, `FASTCI_CC_DISABLE=1`
- `FASTCI_HOOK_KIND` (`dep` or `ccache`)
- `FASTCI_HOOK_NAME`, `FASTCI_HOOK_WORKSPACE`, `FASTCI_HOOK_CWD`
- optional context: `FASTCI_HOOK_JOB`, `FASTCI_HOOK_JOB_CWD`,
  `FASTCI_HOOK_LANG`, `FASTCI_HOOK_TOOL`, `FASTCI_HOOK_SOURCE`,
  `FASTCI_HOOK_OUTPUT`, `FASTCI_HOOK_ARGS` (JSON array of wrapped argv)

Nested hook invocation is refused when `FASTCI_HOOK_ACTIVE=1`.

### Hook stdout protocol

The hook must exit 0 and write one strict JSON object to stdout:

```json
{
  "dependencies": ["src/a.foo", "include/b.inc"],
  "cacheable": true,
  "digest_inputs": ["flag=value", "tool-version=3"],
  "reason": ""
}
```

| Field | Type | Rules |
| --- | --- | --- |
| `dependencies` | string[] (required) | Max 4096 safe relative literal paths (max `FCI_MAX_PATH - 1`). Absolute/drive paths, `..` segments, empty paths, workspace root, globs (`*`, `?`, `[`, leading `!`) and NULs are rejected. Sorted/deduplicated; directories are hashed recursively (following symlinks with cycle detection). |
| `cacheable` | boolean (optional) | Default `true`. `false` marks the job/command uncacheable and uses `reason` as the opaque explanation. |
| `digest_inputs` | string[] (optional) | Up to 256 opaque strings (max 4096 bytes each), sorted/deduplicated and hashed into the key. |
| `reason` | string (optional) | Up to 255 bytes; stored as the uncacheable/opaque reason. |

Unknown fields, duplicate fields, wrong types, malformed or truncated JSON,
non-zero exit, timeout, spawn failure and output overflow all fail closed:
the step is marked uncacheable/opaque and never produces a cache hit. Missing
or unsafe dependency files also fail closed.

### Cache key contribution

The scheduler/ccache key hashes the hook identity (name, timeout,
`max_output_bytes`, language list, command argv, resolved executable path and
its content hash), every dependency path and file content (through the
statcache/BLAKE3 verification mode), the sorted `digest_inputs`, and the
resulting dependency count. Changing the hook script, arguments, limits or any
dependency therefore misses the old entry.

## Compiler cache configuration (`fastci wrap` / `fastci cc`)

Set `FASTCI_HOOKS_FILE` to a JSON file containing `{"hooks": { ... }}` using
the same hook object schema (only `${workspace}` expansion is available for
arguments/languages). `FASTCI_DEP_HOOK` optionally selects a hook by name and
requires `FASTCI_HOOKS_FILE`. Without `FASTCI_DEP_HOOK`, a hook is selected
automatically when its `languages` matches the source extension, detected
language or tool basename; no match preserves normal behavior, and ambiguous
matches fail closed.

For an otherwise unsupported source extension, a selected hook enables the
hook-only compiler-cache path for compile-only invocations with a known single
output (`-o` or MSVC `/Fo`): the key combines the normal wrapper key, the hook
contribution, the source path and source content, and the cached output is
captured/restored like any other wrapper entry. Hook failures, unsafe
dependencies or `cacheable: false` fall back to direct execution with an
uncacheable reason.

## Limitations

- Hooks require an existing regular executable (or `.exe`/`.com` on Windows);
  shell snippets, inline commands and built-in scripting are not supported.
- Dependency paths must be literal relative paths; recursive globs and
  directory patterns beyond plain directory paths are not accepted.
- There is no per-hook custom environment or network/filesystem sandbox; the
  sanitized env/timeout/output caps are the safety envelope. Run only trusted
  hook programs.
- Hooks do not support manifest signing/`FASTCI_REMOTE_SIGN_KEY` special
  handling; remote artifacts from hooks follow the normal BLAKE3/metadata
  integrity path.
- `FASTCI_DEP_HOOK` alone (without `FASTCI_HOOKS_FILE`) is an error.
- Existing unsupported compiler flags/unsupported source forms still bail to
  direct execution even when a hook is selected.
