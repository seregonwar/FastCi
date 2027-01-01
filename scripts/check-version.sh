#!/usr/bin/env bash
# FastCi - Copyright (c) 2026 Seregon.
# SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
#
# Keep the CMake project version, the compiled banner, release tags and pinned
# documentation/site version strings in sync. Run without arguments in CI; run
# with a tag (vX.Y.Z or vX.Y.Z-prerelease) before publishing.

set -euo pipefail

cd "$(dirname "$0")/.."

cmake_version="$(sed -n 's/^project(FastCi VERSION \([0-9][0-9.]*\) LANGUAGES C)$/\1/p' \
    CMakeLists.txt | head -n 1)"
header_version="$(sed -n 's/^#define FCI_VERSION_STRING "\([0-9][0-9.]*\)"$/\1/p' \
    include/fastci/types.h | head -n 1)"
action_version="$(sed -n "s/^[[:space:]]*default: 'v\([0-9][0-9.]*\)'\$/\1/p" \
    action.yml | head -n 1)"
python_version="$(sed -n 's/^version = "\([0-9][0-9.]*\)"$/\1/p' \
    bindings/python/pyproject.toml | head -n 1)"
cargo_version="$(sed -n 's/^version = "\([0-9][0-9.]*\)"$/\1/p' \
    bindings/rust/fastci-ffi/Cargo.toml | head -n 1)"
cargo_lock_version="$(awk '
    /^name = "fastci-ffi"$/ {
        getline
        if ($0 ~ /^version = "[0-9][0-9.]*"$/) {
            gsub(/^version = "|"$/, "", $0)
            print
            exit
        }
    }' bindings/rust/fastci-ffi/Cargo.lock)"

if [ -z "$cmake_version" ] || [ -z "$header_version" ] || [ -z "$action_version" ] ||
    [ -z "$python_version" ] || [ -z "$cargo_version" ] || [ -z "$cargo_lock_version" ]; then
    echo "error: cannot read the project version from CMakeLists.txt/types.h/action.yml/bindings manifests" >&2
    exit 1
fi

if [ "$cmake_version" != "$header_version" ]; then
    echo "error: CMake version $cmake_version != FastCi banner $header_version" >&2
    exit 1
fi

if [ "$cmake_version" != "$action_version" ]; then
    echo "error: CMake version $cmake_version != action.yml default v$action_version" >&2
    exit 1
fi

if [ "$cmake_version" != "$python_version" ]; then
    echo "error: CMake version $cmake_version != Python package version $python_version" >&2
    exit 1
fi

if [ "$cmake_version" != "$cargo_version" ]; then
    echo "error: CMake version $cmake_version != Rust crate version $cargo_version" >&2
    exit 1
fi

if [ "$cmake_version" != "$cargo_lock_version" ]; then
    echo "error: CMake version $cmake_version != Rust Cargo.lock version $cargo_lock_version" >&2
    exit 1
fi

site_llms_version="$(sed -n '1s/.*(v\([0-9][0-9.]*\)).*/\1/p' site/llms-full.txt | head -n 1)"
schema_version="$(sed -n 's/.*Strict schema for FastCi v\([0-9][0-9.]*\) DAG.*/\1/p' \
    site/schema/fastci.schema.json | head -n 1)"
ffi_doc_version="$(sed -n 's/.*FastCi version string (`"\([0-9][0-9.]*\)"`).*/\1/p' \
    docs/ffi.md | head -n 1)"

if [ -z "$site_llms_version" ] || [ -z "$schema_version" ] || [ -z "$ffi_doc_version" ]; then
    echo "error: cannot read pinned site/schema/FFI documentation versions" >&2
    exit 1
fi

if [ "$cmake_version" != "$site_llms_version" ]; then
    echo "error: CMake version $cmake_version != site/llms-full.txt version v$site_llms_version" >&2
    exit 1
fi

if [ "$cmake_version" != "$schema_version" ]; then
    echo "error: CMake version $cmake_version != site/schema/fastci.schema.json version v$schema_version" >&2
    exit 1
fi

if [ "$cmake_version" != "$ffi_doc_version" ]; then
    echo "error: CMake version $cmake_version != docs/ffi.md FFI version $ffi_doc_version" >&2
    exit 1
fi

for page in site/download.html site/docs/*.html; do
    page_version="$(sed -n 's/.*fastci\.dev.* v\([0-9][0-9.]*\) (pre-v1\.0\.0).*/\1/p' \
        "$page" | head -n 1)"
    if [ -z "$page_version" ] || [ "$page_version" != "$cmake_version" ]; then
        echo "error: CMake version $cmake_version != $page footer version '${page_version:-missing}'" >&2
        exit 1
    fi
done

# The C ABI example in docs/ffi.md must pass the actual argv element count.
ffi_argv_line="$(sed -n 's/^const char \*argv\[\] = {\(.*\)};$/\1/p' docs/ffi.md | head -n 1)"
ffi_argc="$(sed -n 's/^int rc = fastci_ffi_ccache_exec_ex(&opts, \([0-9][0-9]*\), argv, &result);$/\1/p' \
    docs/ffi.md | head -n 1)"
if [ -z "$ffi_argv_line" ] || [ -z "$ffi_argc" ]; then
    echo "error: cannot locate the C ABI example argv/argc lines in docs/ffi.md" >&2
    exit 1
fi
ffi_argv_count="$(printf '%s\n' "$ffi_argv_line" | awk -F',' '{print NF}')"
if [ "$ffi_argc" != "$ffi_argv_count" ]; then
    echo "error: docs/ffi.md C ABI example passes argc=$ffi_argc for $ffi_argv_count argv elements" >&2
    exit 1
fi

if [ "$#" -ge 1 ]; then
    tag="${1#v}"
    base_version="${tag%%-*}"
    if [ "$base_version" != "$cmake_version" ]; then
        echo "error: release tag $1 does not match project version $cmake_version" >&2
        echo "bump CMakeLists.txt, include/fastci/types.h and action.yml before tagging" >&2
        exit 1
    fi
fi

echo "version metadata OK: $cmake_version${1:+ (tag $1)}"
