#!/usr/bin/env bash
# FastCi - Copyright (c) 2026 Seregon.
# SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
#
# Keep the CMake project version, the compiled banner and the release tag in
# sync. Run without arguments in CI; run with a tag (vX.Y.Z or
# vX.Y.Z-prerelease) before publishing.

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
