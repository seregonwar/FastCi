# Cache Safety Invariants

A cache bug is silent: a wrong hit returns bytes that look valid but were produced from different inputs. Everything in this document exists so a future change cannot introduce that failure mode without a test failing.

## The one rule

**Every input that can change the produced bytes must be part of the key, or the operation must not be cached.**

"That input" includes things that never appear on the command line: implicit headers, response files, linker startup objects, runtime libraries, the assembler/cc1/ld binaries, environment variables, the working directory when debug info is emitted, and the output path when it is embedded in the artifact.

When in doubt: run the compiler/linker directly and add a test that proves the cache observes the change.

## Compiler cache (`fastci wrap` / `fastci cc`)

A compile may only be cached when all of the following are true:

- Cold C/C++ compiles use **compiler-exact dependencies**: the compiler is run once with `-MD -MF <tmp>` (GCC/Clang) or `/showIncludes` (cl/clang-cl), and the resulting file list is hashed. The hand-written scanner is only used for assembler/MASM paths where the assembler does not emit a depfile. A missing, unparseable or truncated dependency list makes the call uncacheable (`compiler dependency list unavailable`), never a blind cache entry. The imported compiler-exact baseline is commit `bd2a956`.
- The compiler-observed list is also the Phase 1 safety net: the parser has no separate "expected" list that can silently disagree with the compiler. Every hit path (`manifest` or content fallback) verifies the watched directories and the exact records before restoring an object. If any compiler input has `mtime`/`ctime` at or after the compile start, the result is **not stored** (`input modified during compile`), covering the ccache 4.2 read/hash race.
- GCC implicit PCHs (`<header>.gch`) are not named by `-MD` when consumed. FastCi detects `.gch` files in the active search directories, runs a preprocessor-only `-M` probe to recover the covered headers, and hashes the PCH bytes too. A multi-variant `.gch/` directory bails. PCHs are binary inputs: they are hashed but never safety-scanned as C text. Test: `test_implicit_gch_not_stale`.
- MSVC `/showIncludes` is localized by `VSLANG`; the parser accepts the configured `FASTCI_MSVC_DEP_PREFIX` and falls back to the last existing path token on a line, then strips injected include lines from user stdout. Tests: `test_ccache_msvc_show_includes_localized`, `test_ccache_msvc_includer_dir_header_change`.
- The input source, every included header, forced includes, `#embed`/`include_str!` files and computed includes are hashed by content.
- Every flag that affects code generation is in the key, in normalized form. Unknown flags that read files or invoke plugins (`-specs`, `-Xclang`, `-Wp,`, `-Wa,`, `-wrapper`, `@file`, `-B`, PGO, modules, `CL`, `DEPENDENCIES_OUTPUT`, ...) either force a direct compile or have their inputs hashed.
- The compiler identity includes the driver file and the resolved default tools (`cc1`, `cc1plus`, `as`, `ld`, `collect2`, `lto1`, `liblto_plugin`). Updating binutils in place without touching the driver must change the key. Clang compile-only invocations are self-contained (integrated cc1/assembler), so they skip the separate GCC-style toolset probe; `-fno-integrated-as`/`-no-integrated-as` bail to direct execution, and Clang link steps still hash the real linker from `-###`.
- Warm compiler hits use the wrapper's default `fast` verification on POSIX: exact metadata identity after the 2 s same-tick guard (recent files still verify the stored keyed BLAKE3 sample MAC, and FAST cold misses persist that MAC so the next lookup verifies it). On Windows `fast` is upgraded to `sample`. `fastci run` manifests and the GitHub Action default to `sample`; `--verify-inputs`/`FASTCI_VERIFY_INPUTS` overrides either.
- Rust builds additionally fingerprint the real sysroot: the path from `rustc --print sysroot`, `<sysroot>/bin/rustc` and the `libstd`/`libcore`/`liballoc`/`libproc_macro`/compiler-builtins rlibs. This catches rustup/toolchain updates behind an unchanged proxy driver.
- Tool overrides selected through `-B`, `COMPILER_PATH` and `GCC_EXEC_PREFIX` are part of the key. Code-generation/tool-selection variables (`GCC_COMPARE_DEBUG`, `I_MPI_CC`, `I_MPI_CXX`, `CCC_OVERRIDE_OPTIONS`, `MACOSX_DEPLOYMENT_TARGET`, `DEVELOPER_DIR`, `SDKROOT`) are hashed with a presence bit; `test_deployment_target_env_cache_key` requires a miss when the deployment target changes and a hit when it is restored.
- The path spelling of the source file and the working directory are hashed whenever the compiler can embed them (`__FILE__`, debug info, `-fdebug-prefix-map` inputs).
- Time-dependent macros (`__DATE__`, `__TIME__`, `__TIMESTAMP__`, `SOURCE_DATE_EPOCH`) are not cached unless the resolved value is in the key.
- Environment variables that affect compilation are hashed. `RUSTC_WRAPPER`, `RUSTC_WORKSPACE_WRAPPER`, `CL`, `DEPENDENCIES_OUTPUT` and the ccache plumbing variables are never silently inherited into a key without a presence bit. Locale/diagnostic variables (`LANG`, `LC_ALL`, `LC_CTYPE`, `LC_MESSAGES`, `GCC_COLORS`, `VSLANG`) are hashed too because cached stderr and `/showIncludes` are replayed; `test_locale_env_cache_key` requires a miss when `LANG` changes and a hit when it is restored.
- Side outputs (`-MD`, `/showIncludes`, depfiles, listing files, MSVC PDBs, import libraries) are restored together with the primary output, or the compile is not cached.
- MSVC `/Fo<dir>\` (MSBuild/Visual Studio `$(IntDir)`) is a directory, not the object: FastCi derives `<dir>\<source>.obj`, so those projects cache normally. Test: `test_msvc_fo_directory_cached` (miss then byte-identical hit). The previous behavior treated the directory itself as the artifact and stored a useless zero-byte blob on every call.
- MSVC `/Zi`/`/ZI` sidecar PDBs are intentionally **not cached**: the wrapper bails and runs `cl` directly because the PDB content is build-directory specific. `/Fd` alone (which CMake's Ninja generator passes even in Release) does not create a PDB without `/Zi`, so it is cacheable; `test_msvc_fd_without_zi_cached` requires a miss then a byte-identical hit. `test_msvc_pdb_side_output_passthrough` compiles with `/Zi /Fd`, deletes the object and PDB, recompiles, and asserts no hit plus a freshly created PDB.
- Rust: `test_rust_cache_cross_process_gc` runs three `fastci wrap -- rustc` workers against one shared cache while GC loops, changing the source between phases and running every binary (exit code catches stale/partial hits); `test_rust_cache_missing_blob` deletes the cached binary and requires a recompile. Both tests return early when rustc is absent. Negative: reporting a missing blob as a hit leaves the executable absent (verified by temporarily changing `fci_cas_get_blob`).
- Cargo: `test_cargo_wrapper_cache_hits` runs real `cargo build --release --offline` with `RUSTC_WRAPPER=fastci`; touching `src/main.rs` without changing content must hit the wrapper cache, while a content change must miss and produce the new exit code. Skips when cargo/rustc are absent.

### Measured cost of the safety net

Measured on the `cache-parity` branch with GCC 12.2 on ext4 (WSL2), 40 cold
misses of a small translation unit with one header, after a warm-up:

| Case | Direct compiler | FastCi cold miss | Added per compile |
| --- | ---: | ---: | ---: |
| No PCH | 419 ms | 489 ms | +1.75 ms (4.2%) |
| Implicit `.gch` present | 434 ms | 685 ms | +6.28 ms (14.5%) |

The normal path pays only for `-MD` plus parsing the depfile. The extra `-M`
probe runs only when a `.gch` is actually present in a searched directory; it
is the price of not returning stale objects after a PCH swap.

## Parità con ccache

Checklist derived from `doc/news.adoc` (ccache 3.1 → 4.14.4) and the closed
GitHub bug issues reachable from the searches `false hit`, `false positive`,
`stale`, `wrong`, `wrong object`, `invalidat`, `PCH` (`#184`, `#1032`).
`bd2a956` is the imported compiler-exact baseline; the commit column also
lists the `cache-parity` commits that closed a gap. Every row has a regression
test that compiles twice, mutates the hidden input and requires a miss or a
byte-identical result.

| voce ccache (versione) | sintomo | stato FastCi | test | commit |
| --- | --- | --- | --- | --- |
| 4.14.4 indented MSVC include lines | header not tracked, stale direct-mode hit | **Gestito**: compiler-exact `/showIncludes`; parser tolerates indentation and localized text | `test_ccache_msvc_show_includes_localized`, `test_ccache_msvc_includer_dir_header_change` | `f02165a`, `33469c4` |
| 4.14.4 MSVC `/Yc` macro changes | PCH built from wrong defines | **Gestito (bail)**: `/Yc`/`/Yu` compile directly | `test_ccache_unmodeled_file_flags_not_cached` | `ca47c28`, `6aa8908` |
| 4.14.4 `-v` stale include paths | cached `-v` output feeds CMake wrong dirs | **Gestito (bail)**: `-v`, `-###`, `--verbose` are never cached | `test_ccache_wrapper` | `bd2a956` |
| 4.14.4 MSVC `/dynamicdeopt` | too hard to model | **Gestito (bail)** | `test_ccache_unmodeled_file_flags_not_cached` | `ca47c28`, `6aa8908` |
| 4.14.3 `.incbin` with macro operands | embedded file not in key | **Gestito (bail)**: inline-asm file directives and unresolved asm includes bail | `test_dep_scan_incbin_variants`, `test_inline_asm_file_directive_not_cached` | `bd2a956` |
| 4.14.3 GCC PCH not found in depend mode | stale object after PCH swap | **Gestito**: `.gch` discovery + `-M` probe + binary hash | `test_implicit_gch_not_stale` | `0c04c48` |
| 4.14.1 C++20 modules / `-fprebuilt-module-path` | changed PCM/IFC not hashed | **Gestito (bail)**: module translations and `-fmodule-*` bail | `test_cpp_modules_not_cached` | `bd2a956` |
| 4.14.1 `/clang:`, `/FA`, `/Fa` | smuggled flags / side outputs | **Gestito (bail)** | `test_ccache_unmodeled_file_flags_not_cached` | `ca47c28`, `6aa8908` |
| 4.14 C23 `#embed` | embedded file changes object | **Gestito**: compiler dep list + `#embed` safety scan | `test_embed_file_not_stale` | `bd2a956` |
| 4.13.3 MSVC PCH toolset update | old PCH reused after toolset update | **Gestito (bail)**: `/Yu`/`/Yc` | `test_ccache_unmodeled_file_flags_not_cached` | `bd2a956`, `6aa8908` |
| 4.12 `-march=native` | objects shared across CPUs | **Gestito (bail)** | `test_arch_identity_and_native_cpu_guard` | `bd2a956` |
| 4.10 false direct-mode headers | header found in wrong dir | **Gestito**: compiler-exact deps + hot-directory name hashes | `test_has_include_not_stale`, `test_framework_include_cache` | `bd2a956` |
| 4.10 `-fprofile-arcs` object path | `.gcno` path not in key | **Gestito (bail)**: coverage/profile flags | `test_profile_use_flag_not_cached` | `bd2a956` |
| 4.8.3 hard-link bookkeeping | wrong size/count stats | **Non applicabile**: statistics-only bug, not returned bytes | — | — |
| 4.7 debug filename timestamps | overwritten debug files | **Non applicabile**: FastCi has no ccache `debug` file layout | — | — |
| 4.6.2 inline `__asm__(".incbin" "file")` | file not in key | **Gestito (bail)** | `test_inline_asm_file_directive_not_cached` | `bd2a956` |
| 4.6 `.incbin` false positives | over-invalidation only | **Gestito**: safety scan recognizes directives, no false hits | `test_dep_scan_incbin_variants` | `bd2a956` |
| 4.4 `-fprofile-generate` relative paths | stale profile paths | **Gestito (bail)** | `test_profile_use_flag_not_cached` | `bd2a956` |
| 4.3 `-fprofile-arcs` object path | stale `.gcda` path | **Gestito (bail)** | `test_profile_use_flag_not_cached` | `bd2a956` |
| 4.2.1 `-frecord-gcc-switches` | `-o` embedded in object | **Gestito**: object path/cwd hashed when command line is recorded | `test_ccache_record_command_line_output_key` | `bd2a956` |
| 4.2.1 stale Windows results | coarse file times/USN | **Gestito**: exact identity + USN + sample MAC | `test_statcache_v2_tamper_and_critical_inputs`, `test_scheduler_statcache_mtime_preserved` | `49fa2c0` |
| 4.2 PCH/header too new | race between read and hash | **Gestito**: compile-start mtime/ctime guard + recent-file FAST fallback | `test_ccache_input_modified_during_compile_not_cached`, `test_statcache_v2_tamper_and_critical_inputs` | `49fa2c0`, `bb783dc` |
| 3.7.7 `-MD`/`-MMD` object location | wrong target in depfile | **Gestito**: depfile path/key derived from object; restored with object | `test_implicit_depfile_cached`, `test_compiler_parity` | `bd2a956` |
| 3.7.6 file-macro sloppiness | identical sources in different dirs collide | **Gestito**: source path spelling always hashed | `test_source_path_spelling_not_stale` | `bd2a956` |
| 3.7 `-gsplit-dwarf`/`-fdebug-prefix-map` | `.dwo` link or prefix map stale | **Gestito**: `-gsplit-dwarf` bails; prefix-map flags and cwd hashed | `test_asm_listing_not_cached`, `test_debug_info_cwd_not_stale` | `bd2a956` |
| 3.7 manifest LRU marking | manifests evicted early | **Non applicabile**: cleanup performance only | — | — |
| 3.6 `LANG`/locale in hash | localized diagnostics replayed wrong | **Gestito**: locale/diagnostic env hashed | `test_locale_env_cache_key` | `bd2a956` |
| 3.6 `__DATE__` substring | false positive only | **Gestito**: token-aware safety scan (over-approximates) | `test_time_macro_header_not_cached`, `test_time_macro_from_define_not_cached` | `bd2a956` |
| 3.5 sanitizer blacklist content | ignore-list change ignored | **Gestito (bail)**: sanitizer blacklists/ignorelists | `test_ccache_unmodeled_file_flags_not_cached` | `ca47c28`, `6aa8908` |
| 3.4.2 `.gch` directory | PCH directory not hashed | **Gestito**: file form hashed; multi-variant `.gch/` directory bails | `test_implicit_gch_not_stale` | `0c04c48` |
| 3.2.7 missing option argument | option/value shift false hit | **Gestito**: recognized value-taking flags bail when the value is missing; unknown failures are never stored | `test_ccache_unmodeled_file_flags_not_cached` | `bd2a956`, `6aa8908` |
| 3.2.6 / 3.1.12 `CCACHE_BASEDIR` symlink | rewritten path picks wrong header | **Non applicabile**: FastCi does not rewrite paths into a base dir | — | — |
| 3.2.5 stale NFS handles | stale metadata | **Gestito**: `sample`/`strict` verification; local compiler-wrapper default `fast` uses exact ctime/inode metadata + recent-file MAC and Windows upgrades to `sample` | `test_statcache_and_fast_io` | `49fa2c0` |
| 3.1.11 `'"' /*` source scanning | comment/string confuses include scanner | **Non applicabile**: cold paths use compiler output, not source include parsing | — | — |
| 3.1.8 Clang plugins | plugin update not hashed | **Gestito (bail)**: `-fplugin`/`-fpass-plugin`/`-Xclang` plugin flags | `test_ccache_unmodeled_file_flags_not_cached`, `test_xclang_file_flag_not_cached` | `ca47c28`, `6aa8908` |
| 3.1.7 `CPATH` / `C_INCLUDE_PATH` | env include change ignored | **Gestito**: env paths hashed and scanned | `test_env_include_paths_depscan_and_ccache` | `bd2a956` |
| GitHub #184 | PCH causes wrong rebuilds | **Gestito**: same PCH fix as 4.14.3/4.2 | `test_implicit_gch_not_stale` | `0c04c48` |
| GitHub #1032 | `-fprofile-arcs` absolute source in `.gcno` | **Gestito (bail)**: coverage/profile flags | `test_profile_use_flag_not_cached` | `bd2a956` |
| ccache 4.14-era `-frandomize-layout-seed-file` | seed file content changes layout | **Gestito (bail)** | `test_ccache_unmodeled_file_flags_not_cached` | `ca47c28`, `6aa8908` |
| ccache 4.14-era `-ivfsoverlay` | overlay changes header resolution | **Gestito (bail)** | `test_ccache_unmodeled_file_flags_not_cached` | `ca47c28`, `6aa8908` |

Two additional FastCi regressions found while building this checklist are not
ccache entries but are guarded by the same tests: linked executables in a hot
source directory no longer invalidate a valid manifest (`6abdb03`), and
compiler-exact discovery now caches computed includes whose header is known
(`a3c674f`).

## Link cache

A link may only be cached when:

- Every object, archive, shared library and linker script on the command line is hashed by content, and linker scripts (`GROUP`, `INPUT`, `AS_NEEDED`, `STARTUP`, `INCLUDE`) are followed to the files they reference.
- `-Wl,` comma-separated segments and `-Xlinker` values are parsed like ordinary linker options: file operands (including archives, thin archives and ld scripts) are hashed by content, and unknown or file-bearing options fail closed to a direct link.
- GNU/LLVM thin archives (`!<thin>\n`) hash every external member transitively (long names, relative/absolute paths, nested archives/scripts); unparseable or unresolved thin archives are uncacheable.
- The real link line is inspected (`cc -###` or equivalent) and every implicit startup object and `-l` library it names is hashed, including SDK stubs on macOS and MinGW runtime libraries. Inputs already present on the command line are skipped by path so identical objects from another build directory still hit. The `-###` text is cached under `<cache>/linkdirs/<hex>.lch` with a magic/version/CRC32C header, keyed by compiler identity, toolset, full argv, cwd and the effective environment (excluding shell bookkeeping vars `_`, `SHLVL`, `OLDPWD`); every implicit input is still re-hashed on each lookup, and corrupt cache records are discarded and re-probed. Test: `test_link_cache` corrupts the record and requires a valid hit after re-probing.
- CMake 3.31+ Ninja links pass `-Wl,--dependency-file=<path>`; the linker depfile is cached/restored as a side output together with the executable, and the raw output/depfile path spelling is bound into the key because the depfile embeds its target path. Safe macOS ld flags emitted by CMake (`-Wl,-search_paths_first`, `-Wl,-headerpad_max_install_names`) are recognized as no-operand options. Test: `test_link_cache_cmake_link_flags` requires a cacheable link, byte-identical restored depfile and executable parity.
- Options that read extra files (`-T`, `--script`, `--version-script`, `--dynamic-list`, `-filelist`, `-force_load`, `-sectcreate`, `-Map`, `--emit-relocs` companions, ...) either have those files hashed or force a direct link.
- Flags that pull implicit runtimes (`-fsanitize=*`, `-fopenmp`, PGO/coverage, `-pg`, `-static-lib*`, `-rtlib=`) force a direct link until the resolved runtimes are hashed.
- Linker environment (`LD_RUN_PATH`, diagnostic/codegen variables) is hashed with presence bits; MSVC link steps additionally hash `LIB`, `/LIBPATH`, `INCLUDE`, `LINK`/`_LINK_`, VC/SDK variables and the resolved `.drectve` `/DEFAULTLIB` closure across CRT/SDK/static libraries.
- The output basename, target OS/arch and the compiler identity/toolset are in the key; build-directory paths are not, so the cache is reusable after moving the build tree.

## External dependency scanner hooks

Hooks (`docs/hooks.md`) extend caching to unsupported languages only under a
fail-closed envelope:

- The hook executable is resolved to a regular file, spawned directly (no
  shell), run with workspace cwd, a sanitized allowlisted environment, a hard
  timeout (`1..600000` ms, default `10000`) and bounded stdout/stderr
  (`64..4194304` bytes, default `262144`). Nested hook invocation is refused
  via `FASTCI_HOOK_ACTIVE=1`.
- Output must be a strict JSON object with required `dependencies` (safe
  relative literal paths, no absolute/drive/`..`/glob/empty/root paths) and
  optional `cacheable` (default true), `digest_inputs` and `reason`. Unknown or
  duplicate fields, wrong types, malformed/truncated JSON, non-zero exit,
  timeout, spawn failure, output overflow, missing dependencies or unsafe paths
  all fail closed to uncacheable/opaque — never a cache hit.
- The key hashes hook identity (name, command argv, resolved executable path
  and content hash, timeout, output cap, languages), all dependencies by
  content through statcache/BLAKE3, and sorted/deduplicated `digest_inputs`.
- `FASTCI_HOOKS_FILE`/`FASTCI_DEP_HOOK` configure ccache hooks; the hook-only
  compiler-cache path for unsupported source extensions still requires a
  compile-only single-output invocation and hashes the source path/content.

## Path validation and strict walking

- Parent-directory detection is segment-aware (`fci_path_has_parent_ref`):
  only exact `..` segments separated by `/` or `\` are rejected; names that
  merely contain `..` as a substring (for example `libfoo..a`, `a..b.c`,
  `cache..v1`) are valid across path joining, globs, statcache, CAS, ccache,
  remote CAS and distributed archives.
- Correctness-critical callers (dependency discovery, input hashing/cache
  keys, manifest/archive packing, cache restore, hook dependency directories)
  use `fci_walk_files_strict()`, which propagates POSIX/Windows enumeration,
  UTF-16 conversion and stat failures instead of returning a silently
  truncated list. Only raced child disappearance and dangling links are
  skipped. Tolerant walkers remain for best-effort cleanup, GC, reporting and
  probes.

## Statcache (`statcache.bin`, format v5, `FCS2`)

`statcache.bin` is only an accelerator; its job is to decide whether the cached BLAKE3 digest of a file is still valid.

- Entries store `(size, mtime_ns, ctime_ns, inode_id, change_id)` plus a 128-bit keyed BLAKE3-256 sample MAC. In `fast` mode a metadata-only hit requires exact metadata identity plus the `EXACT_META` flag (recent files still verify the sample MAC, and a FAST cold miss on a recent file records that MAC so the next lookup verifies it instead of rehashing); in `sample` mode a hit requires metadata equality plus a valid sample MAC; `strict` re-hashes the full file.
- POSIX: `ctime_ns` changes on every write and cannot be set by user code.
- Windows: the NTFS **USN** (`FSCTL_READ_FILE_USN_DATA`) is stored in `change_id`. It is monotonic per file and is not limited by the ~15.6 ms system clock tick that affects `ChangeTime`. Without a USN (FAT, some network shares), `identity_exact` is false and no metadata-only hit is trusted.
- The sample MAC uses a random 32-byte per-cache key stored in the file header. Files up to 4 KiB are hashed in full; larger files sample 1 KiB head, middle and tail windows plus a key-derived secret interior 1 KiB window. A header CRC32C covers the serialized payload on load; bad or version-mismatched files are discarded.
- `fast` trusts this identity, but recently modified files (within 2 s) still verify the stored sample MAC before a hit (and record it on a cold miss). On Windows `fast` is upgraded to `sample` because some filesystems expose no reliable monotonic file id. `sample` (the default for `fastci run` manifests/action) requires metadata equality plus a valid keyed BLAKE3 sample MAC; `fast` is the compiler-wrapper (`fastci cc`/`wrap`) default on POSIX when `FASTCI_VERIFY_INPUTS` is unset. `strict` re-hashes the whole file with BLAKE3. NFS/SMB users should keep `sample` or use `strict`. Regression: `test_statcache_recent_fast_guards` checks recent FAST misses persist the MAC and verify on the next hit.
- `critical_inputs` in a manifest always use `strict`, independent of the global mode.
- Any change to the record layout or semantics bumps `SC_VERSION`; old entries are discarded rather than reinterpreted.
- Regression: `test_scheduler_statcache_mtime_preserved` runs `fastci run` in three separate processes, edits an input header in place with the same size and restored mtime, and asserts the middle run re-executes (`jobs_cached=0`, new bytes) while the last run hits the new key. Disabling the ctime/USN/sample-MAC verification makes the middle run hit the old key and restore the old bytes (verified on NTFS). On WSL DrvFs the timestamp cannot be restored exactly, so the edit is detected by the mtime change; ext4 and NTFS exercise the same-mtime path.

## Remote CAS

- Blobs are content-addressed. A downloaded blob is always re-hashed and compared with the requested key, even when a `.b3` sidecar or `X-FastCi-Blake3` header is present. Never trust the sidecar over the key.
- Action archives are verified against `archive_blake3` from the metadata before extraction. The metadata itself is written by the same client that produced the outputs, so a shared remote is trusted storage unless `FASTCI_REMOTE_SIGN_KEY` is configured: with a signing key the server rejects unsigned `/ac` PUTs and clients verify the keyed-BLAKE3 `X-FastCi-Action-Mac` before trusting metadata. Use authentication/TLS, per-project namespaces, and read-only tokens for untrusted pull requests.
- Staging names include the PID and an atomic process-wide counter; a timestamp alone is not unique across parallel jobs. Replacement on Windows retries transient sharing violations.
- The built-in server's PUT path validates the route (`/ac|/cas|/blobs/<64 hex>`), verifies an optional `X-FastCi-Blake3` header, and commits with an atomic rename.
- Redis and S3-compatible adapters share the same BLAKE3/archive/metadata trust model, but do not support `FASTCI_REMOTE_SIGN_KEY` (opening with a signing key is rejected). Redis (`redis://`) is plaintext RESP2 only (`rediss://` rejected); the S3 gateway (`s3://`) is path-style Bearer-token HTTP(S) with no AWS SigV4. Both enforce absolute deadlines, 16 MiB metadata / 256 MiB body caps, exclusive staging and clean misses; use trusted networks/TLS gateways because action metadata is untrusted unless signed (which these adapters cannot sign).
- All HTTP and adapter transfers enforce absolute monotonic send/recv deadlines (slowloris-safe) and out-of-band size limits (16 MiB action metadata, 256 MiB body, 16 KiB headers), cleaning failed/oversized staging files before returning.
- Local CAS quarantine (issue #223): `fci_cas_get` validates metadata schema v1 and the archive BLAKE3 before extraction. Corrupted metadata/archive entries (unreadable JSON, schema mismatch, missing/unexpected archive, hash mismatch, extract/payload failure) are moved out of active CAS into `<root>/quarantine/<timestamp>_<pid>_<seq>/{meta.json,archive.slz,reason.txt}` and reported as a miss; missing metadata stays a clean miss so an in-flight `put` (archive published before metadata) is never quarantined. `fci_cas_quarantine_key` exposes the same operation to higher layers after restore/integrity failures, is idempotent, and serializes concurrent callers. GC ignores quarantine (excluded from live entry counts and the size budget) and reports `quarantined_entries`/`quarantined_bytes` from scanning it; quarantine is removed by `fastci cache clear` or manual cleanup. Tests: `test_cas_quarantine_corrupt_archive_and_self_heal`, `test_cas_quarantine_corrupt_metadata_and_mismatch`, `test_cas_quarantine_explicit_and_idempotent`, `test_cas_gc_preserves_quarantine`.
- `remote-serve --max-mb N` prunes the oldest complete files when the quota is exceeded. In-flight staging names (`*.part`, `*.tmp.*`) are never counted or evicted, so a concurrent PUT cannot lose its temp file and fail its rename. Test: `test_remote_cas_prune_preserves_staging`.
- Stress: `test_remote_cas_concurrent_put_prune_stress` runs 3 clients × 4 PUT/GET cycles of 350 KiB against `max_mb=1` while the server prunes. Every confirmed PUT must be a byte-exact hit or a clean 404; a corrupt/partial body increments the client error counter and fails. A persistent `.part` must survive the whole run.
- Blob streams on Windows open with a `\\?\` prefix (client temp/local blobs and server storage), so a remote storage dir or local CAS root longer than `MAX_PATH` works. Test: `test_remote_cas_long_storage_path` (long server dir + long local source/destination CAS).
- Framing stress: `test_remote_cas_http_framing_storm` runs six concurrent connections sending TE+CL, duplicate Content-Length, invalid routes and truncated bodies, then requires a valid PUT/GET to succeed. Deterministic verdicts (400/501 + close, no pipelined smuggling) are in `test_remote_cas_http_framing_security`; removing the TE+CL conflict check makes that test fail (501 instead of 400).
- Action archives: `test_remote_cas_action_prune_stress` runs three helper processes × three real action push/fetch cycles (150 KiB outputs) against `max_mb=1`; every fetched action must restore the exact bytes and every miss must be a clean 404. The archive digest check is load-bearing: disabling the `archive_blake3` comparison makes the poisoned-archive test report a hit instead of a miss.

## Concurrency

- Writes to cache metadata, statcache files, stats logs and CAS entries go through atomic temp-file + rename. Never write a final cache path in place.
- Temp names must be unique across threads **and processes** (PID + atomic counter), because several `fastci` processes share one cache directory. This includes archives: slibz writes `<dest>.part`, so `fci_archive_pack` stages on `<dest>.tmp.<pid>.<seq>` and publishes it with a replace. Two processes putting the same action key are idempotent; writing both to `<dest>.part` truncated a shared file and made one put fail.
- Readers may observe a miss while another process commits; they must never observe a partial file. A miss is a performance event, not an error.
- `fastci cache gc` is safe to run while builds are active. GC only unlinks complete entries; a reader that loses the race treats the missing/corrupt archive as a miss and re-executes. GC never touches `tmp/` entries younger than 24 hours, so in-flight staging is preserved; orphaned staging temps under `tmp/`, `objects/`, `meta/` and `blobs/` (`*.tmp.<pid>.<seq>`, `*.part`) older than a day are reclaimed. A put publishes the `.slz` before its metadata JSON; a crash in that window would otherwise leak the archive forever, so GC also reclaims `objects/**.slz` older than a day that have no matching `meta/**.json`. Fresh objects are kept: they may belong to a put that is still between publish and metadata write. Test: `test_cas_roundtrip_and_gc` (stale orphan removed, fresh orphan kept, old object with metadata kept). Negative: without the sweep the stale orphan survives (verified).
- Directory removal retries transient Windows sharing/lock violations (`ERROR_SHARING_VIOLATION`, `ERROR_LOCK_VIOLATION`, `ERROR_USER_MAPPED_FILE`, access-denied during AV scans) for about 250 ms before failing. A real permission error still fails. Test: `test_windows_remove_tree_retries_transient_locks` holds a file without `FILE_SHARE_DELETE`, releases it 60 ms after removal starts, and requires the tree to be gone; without the retry the removal returns immediately with an I/O error (verified).
- `statcache.bin` is shared per cache directory. `fci_statcache_flush()` takes an inter-process lock file (`flock`/`LockFileEx`), merges entries already on disk, then writes atomically; concurrent flushes serialize instead of discarding each other's entries. If the lock cannot be created the merge still runs best-effort. Every record is CRC32C-checked on load and a bad/partial file is discarded. Tests: `test_statcache_flush_merge` (two instances opened empty, one flush each), `test_statcache_concurrent_flush` (two barrier-synchronized flushes × 20 fresh caches) and `test_statcache_cross_process_flush` (two helper processes wait on a gate then flush together; without the lock it fails 3/3, with it passes 3/3).
- `stats.log` is append-only and capped by `FCI_STATS_MAX_BYTES` (default 256 MiB, overridable through the environment variable of the same name). Before appending, a process resets the file if it reached the cap, so the summary always sees recent calls and the log cannot grow without bound. Test: `test_stats_log_rollover`.
- Tests: `test_cross_process_cache_gc_stress` runs four `fastci run` workers against one cache (long path on Windows) while `fastci cache gc` loops, and checks outputs for stale/partial restores. `test_cas_concurrent_same_key` packs the same action key from eight threads and verifies every put succeeds and the restored bytes are exact.
- A cache-store failure that is **not** a missing declared output (I/O error, locked file, antivirus) only skips the cache entry; it must not fail a job whose command succeeded. A declared output that never appears remains a hard job failure. Test: `test_action_store_error_does_not_fail_job`.
- Dependency scanning reads each input once and reuses the exact stat metadata from that same handle (`fci_read_file_meta` + `fci_statcache_hash_buffer_ex`), avoiding a second open/stat per header; `test_read_file_meta_matches_stat` pins the metadata equality. This is safe because the bytes and metadata come from the same open file, and a size change falls back to a full hash.
- Compile cache: a hit requires every output blob to be present and restored. A missing/unreadable blob is a miss and the wrapper recompiles; it must never report a hit with the output absent. `test_compile_cache_missing_blob` deletes the output blob (keeping the zero-byte metadata/log blobs) and asserts the next call rebuilds; `test_compile_cache_cross_process_gc` runs four `fastci <cc>` workers against one cache (long path on Windows) while GC loops, rewrites each source with a different return value while preserving size and mtime, and links/runs every object so a stale or partial hit changes the process exit code. When `-c` is used without `-o`, the object name is derived from the source basename in the cwd (`.o` for gcc/clang/MinGW, `.obj` for cl/clang-cl), matching the compiler's own default; `test_implicit_object_output_cached` requires miss→hit with byte-identical restore and a content-change miss. Without the derivation the call is uncacheable and the test fails at the first miss (verified; found by the ccache upstream `base` suite). Likewise `-MD`/`-MMD` without `-MF` derives `<object>.d` from the output path (or the source basename when `-o` is omitted); `test_implicit_depfile_cached` requires miss then hit with a byte-identical restored depfile.
- Link cache: the same missing-output rule applies to executables and shared libraries. `test_link_cache_missing_blob` deletes the executable blob and asserts a relink; `test_link_cache_cross_process_gc` runs four `fastci <cc> obj -o exe` workers against one cache (long path on Windows) while GC loops, changes the object content between phases, and runs every executable so a stale/partial hit changes the exit code. GCC/Clang/MinGW are covered by those POSIX/compiler-driver tests; MSVC link caching is covered on Windows by the `test_msvc_link_cache_*` suite and the `msvc_link` mutation category. The MSVC key hashes every object/resource/library by content, follows `.drectve` `/DEFAULTLIB` closure across CRT/SDK/static libraries, and hashes `/LIBPATH`/`LIB`/`INCLUDE`/`LINK`/`_LINK_`, VC/SDK environment variables, linker tool identity and version, response-file expansion and debug working-directory/PDB paths. DLL import-library/export, PDB and manifest side outputs are restored; unsupported or ambiguous links (`/MAP`, bare `/INCREMENTAL`, `/DEBUG:FASTLINK`, `/PDBSTRIPPED`, `/ORDER`, signing/assembly inputs, unknown options, unresolved default libraries, incremental `.ilk` links) run direct and are never cached. Tests: `test_msvc_link_cache_direct`, `test_msvc_cl_link_mode_cached`, `test_msvc_link_cache_dll_implib`, `test_msvc_link_cache_drectve_defaultlib`, `test_msvc_link_cache_libpath_and_lib_env`, `test_msvc_link_cache_response_file`, `test_msvc_link_cache_side_outputs`, `test_msvc_link_cache_fallback_not_stale`, `test_msvc_link_cache_bigobj`.

## Versioning

Any change to a persisted format (statcache, CAS metadata, remote layout) bumps its version. Do not silently reinterpret old records, especially on Windows where the old identity fields meant something else. The frozen v1 compatibility contracts and mismatch rules for the pipeline manifest, FCDM v3, FCS2 v5 statcache, CAS schema 1, Remote CAS protocol v1, FCIA v1 and FFI C ABI v1 are documented in [`CONTRACTS.md`](CONTRACTS.md) and covered by contract mismatch tests.

## Required evidence for a key change

Every fix or feature that touches a cache key needs all of the following:

1. A positive test that the operation is cached (`cacheable`/hit expected).
2. A negative test that changes the hidden input and proves a miss and correct output. For a key component, temporarily remove it and verify the test fails.
3. A mutation-engine category (see `tests/test_mutations.c`) when the behavior can be randomized. Categories run in CI with `--seed random`.
4. Green CI on Linux x86_64/aarch64, Windows MSVC/MinGW and macOS, including the sanitizer job.

Run locally:

```sh
cmake -S . -B build -DFASTCI_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/fastci_tests
./build/fastci_mutations --seed random
ctest --test-dir build --output-on-failure
```

On Windows the same commands work from a Developer Prompt; MinGW/MSYS2 builds are exercised by CI (`build-mingw`, `build-clang64`, `build-ucrt64`).

## Known conservative bails

These currently run the compiler directly instead of caching. They are deliberate until the hidden inputs or side outputs are modeled:

- MSVC `#import` (generates `.tlh`/`.tli` next to the object).
- Sanitizer/OpenMP/PGO/coverage links and `-static-lib*`/`-rtlib=` (implicit runtimes).
- `-fsanitize-*` ignore lists, `-specs`, `-fplugin`/`-fpass-plugin`, `-wrapper`, `-frandomize-layout-seed-file`, `-ivfsoverlay`, `-Xclang` file/plugin flags, `--config`, and Clang config directories (`CLANG_CONFIG_FILE_SYSTEM_DIR`/`CLANG_CONFIG_FILE_USER_DIR`, whose implicit `.cfg` flags are not in the key). Test: `test_clang_config_env_not_cached`, `test_ccache_unmodeled_file_flags_not_cached`.
- MSVC `/clang:` passthrough, `/dynamicdeopt`, `/FA`/`/Fa`, `/Yc`/`/Yu` and profile/coverage side outputs. Test: `test_ccache_unmodeled_file_flags_not_cached`.
- `-save-temps`, `-gsplit-dwarf`, `-ftime-trace`, `-fstack-usage`, `-fdump-*`, optimization records, MSVC `/Zi`/`/ZI` and `/sourceDependencies`.
- `-E`/`-M`/`-MM`/`-S`/`-x`/`-fsyntax-only` (and MSVC `/Zs`): no object at the modeled output path; `-o` default derivation does not apply.
- Linker options that read extra files (scripts, version/dynamic lists, `-filelist`, `-force_load`, ...).
- MSVC link options with unmodeled side outputs or files (`/MAP`, `/ILK`, `/PDBSTRIPPED`, `/ORDER`, `/KEYFILE`, `/CERTIFICATE`, `/ASSEMBLYMODULE`, `/ASSEMBLYRESOURCE`, `/MANIFESTINPUT`/other unmodeled options), bare `/INCREMENTAL` or `/INCREMENTAL` with incremental `.ilk`, `/DEBUG:FASTLINK`, unresolved `/DEFAULTLIB` directives, unsupported ANON/`/GL` objects, and links producing more than four outputs. Tests: `test_msvc_link_cache_fallback_not_stale`.
- A requested `-fuse-ld`/`--ld-path` linker that cannot be resolved to a file.
- Unresolved assembly `.include`/`.incbin` and inline assembly file directives.

Removing an entry from this list requires capturing/hashing the hidden input and a negative test that fails without it.

## Platform prerequisites

- **Windows long paths**: FastCi prefixes absolute paths with `\\?\` (and normalizes separators) inside the core OS primitives, so the compiler cache, statcache, blob CAS and pipeline action CAS can live under a cache directory longer than `MAX_PATH`. Test: `test_windows_long_cache_path` creates a >260-character cache root, compiles a short-path source through `fastci cc` (MISS then HIT), performs a nested action-CAS put/get through the same root, and removes the tree. The compiler/toolchain still has to open its own source/output paths; keep those under `MAX_PATH` unless the toolchain is long-path aware. Relative paths are resolved against the current directory before the prefix decision (`test_windows_relative_path_with_long_cwd` uses a 240+ char cwd and a short relative file name whose effective path exceeds 260; without resolution the write fails). Drive-relative names (`C:foo`) are treated as relative, not as absolute `C:\...`.
- **Windows Unicode paths**: FastCi's core converts UTF-8 paths to UTF-16 at the Win32 boundary and uses wide file, directory, process, cwd and environment APIs, so non-ASCII paths work regardless of the process active code page, including DLL hosts such as Python and Rust that do not embed the UTF-8 manifest. The CLI and test binaries also embed `resources/fastci.manifest` (`activeCodePage: UTF-8`, `longPathAware`) for their own CRT/console output. `test_windows_utf8_paths` creates a Chinese+emoji cache path, reads/writes a file, runs a child `fastci cache stats`, and (MSVC) compiles through the wrapper with Unicode source/object paths; Python/Rust FFI tests cover Unicode cache/source/output paths and child executables from non-UTF-8-ACP hosts. Cache roots containing `?`/`*` are still rejected with `FCI_ERR_INVAL` (`test_windows_non_ansi_cache_path_rejected`) instead of creating a literal `??` directory. The compiler must also support Unicode paths: MSVC `cl` does; MinGW GCC's assembler currently rejects a Unicode output path.
- **POSIX**: paths are limited by `FCI_MAX_PATH` (4096); filesystem and compiler limits apply as usual. Hash/copy sources are opened non-blocking with `O_CLOEXEC` and rejected unless regular files (`fstat`); file locks use `flock(LOCK_EX)` with EINTR retry; recursive removal traverses anchor directory descriptors (`openat(O_NOFOLLOW|O_DIRECTORY)`, `fdopendir`/`unlinkat`) so a concurrent symlink swap cannot escape the tree. Regression tests cover symlink-safety and lock behavior.
- **NFS/SMB**: keep `sample` or `strict` verification; metadata caching can be stale across clients.

## Pull-request checklist

- [ ] New flag/option: hashed, or forces direct execution.
- [ ] New implicit file: hashed by content, including files referenced by linker scripts.
- [ ] New environment variable: hashed with a presence bit, or documented as non-semantic.
- [ ] New side output: restored with the primary output.
- [ ] New persisted field: format version bumped.
- [ ] New concurrent path: atomic temp + PID/counter, retry on Windows sharing errors.
- [ ] Regression test fails when the new key component is removed.
- [ ] README/docs updated when user-visible behavior changes.
