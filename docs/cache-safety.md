# Cache Safety Invariants

A cache bug is silent: a wrong hit returns bytes that look valid but were produced from different inputs. Everything in this document exists so a future change cannot introduce that failure mode without a test failing.

## The one rule

**Every input that can change the produced bytes must be part of the key, or the operation must not be cached.**

"That input" includes things that never appear on the command line: implicit headers, response files, linker startup objects, runtime libraries, the assembler/cc1/ld binaries, environment variables, the working directory when debug info is emitted, and the output path when it is embedded in the artifact.

When in doubt: run the compiler/linker directly and add a test that proves the cache observes the change.

## Compiler cache (`fastci wrap` / `fastci cc`)

A compile may only be cached when all of the following are true:

- The input source, every included header, forced includes, `#embed`/`include_str!` files and computed includes are hashed by content.
- Every flag that affects code generation is in the key, in normalized form. Unknown flags that read files or invoke plugins (`-specs`, `-Xclang`, `-Wp,`, `-Wa,`, `-wrapper`, `@file`, `-B`, PGO, modules, `CL`, `DEPENDENCIES_OUTPUT`, ...) either force a direct compile or have their inputs hashed.
- The compiler identity includes the driver file and the resolved default tools (`cc1`, `cc1plus`, `as`, `ld`, `collect2`, `lto1`, `liblto_plugin`). Updating binutils in place without touching the driver must change the key.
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

## Link cache

A link may only be cached when:

- Every object, archive, shared library and linker script on the command line is hashed by content, and linker scripts are followed to the files they reference.
- The real link line is inspected (`cc -###` or equivalent) and every implicit startup object and `-l` library it names is hashed, including SDK stubs on macOS and MinGW runtime libraries. Inputs already present on the command line are skipped by path so identical objects from another build directory still hit.
- Options that read extra files (`-T`, `--script`, `--version-script`, `--dynamic-list`, `-filelist`, `-force_load`, `-sectcreate`, `-Map`, `--emit-relocs` companions, ...) either have those files hashed or force a direct link.
- Flags that pull implicit runtimes (`-fsanitize=*`, `-fopenmp`, PGO/coverage, `-pg`, `-static-lib*`, `-rtlib=`) force a direct link until the resolved runtimes are hashed.
- The output basename, target OS/arch and the compiler identity/toolset are in the key; build-directory paths are not, so the cache is reusable after moving the build tree.

## Statcache (`statcache.bin`, format v4)

`statcache.bin` is only an accelerator; its job is to decide whether the cached BLAKE3 digest of a file is still valid.

- Entries store `(size, mtime_ns, ctime_ns, inode_id, change_id)`. A hit requires exact identity plus the `EXACT_META` flag.
- POSIX: `ctime_ns` changes on every write and cannot be set by user code.
- Windows: the NTFS **USN** (`FSCTL_READ_FILE_USN_DATA`) is stored in `change_id`. It is monotonic per file and is not limited by the ~15.6 ms system clock tick that affects `ChangeTime`. Without a USN (FAT, some network shares), `identity_exact` is false and no metadata-only hit is trusted.
- `fast` trusts this identity. On Windows it is upgraded to `sample` because some filesystems expose no reliable monotonic file id. `sample` additionally compares a 12 KiB head/mid/tail CRC32C sample. `strict` re-hashes the whole file with BLAKE3. The default is `sample`; NFS/SMB users should keep it or use `strict`.
- `critical_inputs` in a manifest always use `strict`, independent of the global mode.
- Any change to the record layout or semantics bumps `SC_VERSION`; old entries are discarded rather than reinterpreted.
- Regression: `test_scheduler_statcache_mtime_preserved` runs `fastci run` in three separate processes, edits an input header in place with the same size and restored mtime, and asserts the middle run re-executes (`jobs_cached=0`, new bytes) while the last run hits the new key. Disabling the ctime/USN/sample-CRC verification makes the middle run hit the old key and restore the old bytes (verified on NTFS). On WSL DrvFs the timestamp cannot be restored exactly, so the edit is detected by the mtime change; ext4 and NTFS exercise the same-mtime path.

## Remote CAS

- Blobs are content-addressed. A downloaded blob is always re-hashed and compared with the requested key, even when a `.b3` sidecar or `X-FastCi-Blake3` header is present. Never trust the sidecar over the key.
- Action archives are verified against `archive_blake3` from the metadata before extraction. The metadata is written by the same client that produced the outputs, so a shared remote is trusted storage: use authentication/TLS, per-project namespaces, and read-only tokens for untrusted pull requests.
- Staging names include the PID and an atomic process-wide counter; a timestamp alone is not unique across parallel jobs. Replacement on Windows retries transient sharing violations.
- The built-in server's PUT path validates the route (`/ac|/cas|/blobs/<64 hex>`), verifies an optional `X-FastCi-Blake3` header, and commits with an atomic rename.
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
- Link cache: the same missing-output rule applies to executables and shared libraries. `test_link_cache_missing_blob` deletes the executable blob and asserts a relink; `test_link_cache_cross_process_gc` runs four `fastci <cc> obj -o exe` workers against one cache (long path on Windows) while GC loops, changes the object content between phases, and runs every executable so a stale/partial hit changes the exit code. MSVC link caching is not supported (`try_exec_link()` rejects the MSVC driver), so the link tests are skipped there; GCC/Clang/MinGW are covered. `test_msvc_link_passthrough_not_cached` pins the transparent MSVC pass-through (two `direct` stats entries, no hit/miss, executable runs).

## Versioning

Any change to a persisted format (statcache, CAS metadata, remote layout) bumps its version. Do not silently reinterpret old records, especially on Windows where the old identity fields meant something else.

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
- `-fsanitize-*` ignore lists, `-specs`, `-fplugin`, `-wrapper`, `-Xclang` file/plugin flags, `--config`, and Clang config directories (`CLANG_CONFIG_FILE_SYSTEM_DIR`/`CLANG_CONFIG_FILE_USER_DIR`, whose implicit `.cfg` flags are not in the key). Test: `test_clang_config_env_not_cached`.
- `-save-temps`, `-gsplit-dwarf`, `-ftime-trace`, `-fstack-usage`, `-fdump-*`, optimization records, MSVC `/Zi`/`/ZI` and `/sourceDependencies`.
- `-E`/`-M`/`-MM`/`-S`/`-x`/`-fsyntax-only` (and MSVC `/Zs`): no object at the modeled output path; `-o` default derivation does not apply.
- Linker options that read extra files (scripts, version/dynamic lists, `-filelist`, `-force_load`, ...).
- A requested `-fuse-ld`/`--ld-path` linker that cannot be resolved to a file.
- Unresolved assembly `.include`/`.incbin` and inline assembly file directives.

Removing an entry from this list requires capturing/hashing the hidden input and a negative test that fails without it.

## Platform prerequisites

- **Windows long paths**: FastCi prefixes absolute paths with `\\?\` (and normalizes separators) inside the core OS primitives, so the compiler cache, statcache, blob CAS and pipeline action CAS can live under a cache directory longer than `MAX_PATH`. Test: `test_windows_long_cache_path` creates a >260-character cache root, compiles a short-path source through `fastci cc` (MISS then HIT), performs a nested action-CAS put/get through the same root, and removes the tree. The compiler/toolchain still has to open its own source/output paths; keep those under `MAX_PATH` unless the toolchain is long-path aware. Relative paths are resolved against the current directory before the prefix decision (`test_windows_relative_path_with_long_cwd` uses a 240+ char cwd and a short relative file name whose effective path exceeds 260; without resolution the write fails). Drive-relative names (`C:foo`) are treated as relative, not as absolute `C:\...`.
- **Windows Unicode paths**: on Windows 10 1903+ the embedded `resources/fastci.manifest` sets the process active code page to UTF-8 (and `longPathAware`), so ANSI argv/env/file APIs and the cache handle non-ACP paths. `test_windows_utf8_paths` creates a Chinese+emoji cache path, reads/writes a file, runs a child `fastci cache stats`, and (MSVC) compiles through the wrapper with Unicode source/object paths. Older Windows ignores the setting; cache roots containing `?`/`*` are rejected with `FCI_ERR_INVAL` (`test_windows_non_ansi_cache_path_rejected`) instead of creating a literal `??` directory. The compiler must also support Unicode paths: MSVC `cl` does; MinGW GCC's assembler currently rejects a Unicode output path.
- **POSIX**: paths are limited by `FCI_MAX_PATH` (4096); filesystem and compiler limits apply as usual.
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
