#!/usr/bin/env bash
# FastCi - run Safe C's checker on selected translation units when safecc is
# installed. This is intentionally advisory: the existing codebase is not yet
# annotated for Safe C. New isolated modules should pass this without
# module-wide __unsafe before being promoted to a release gate.
set -euo pipefail

if ! command -v safecc >/dev/null 2>&1; then
    echo "safecc not installed; skipping Safe C check"
    exit 0
fi

if [ "$#" -eq 0 ]; then
    echo "usage: $0 <file.c> [file.c ...]" >&2
    exit 2
fi

exec safecc -fsyntax-only -Iinclude "$@"
