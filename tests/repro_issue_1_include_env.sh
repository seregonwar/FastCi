#!/usr/bin/env sh
# Regression reproducer for FastCi issue #1.
# Requires a built FastCi binary and a C compiler.
set -eu

FASTCI=${FASTCI:-fastci}
# Resolve relative executable paths before entering the temporary workspace.
case "$FASTCI" in
  /*) ;;
  */*) FASTCI="$(pwd)/$FASTCI" ;;
esac
CC=${CC:-cc}
ROOT=$(mktemp -d "${TMPDIR:-/tmp}/fastci-issue-1.XXXXXX")
trap 'rm -rf "$ROOT"' EXIT HUP INT TERM

mkdir -p "$ROOT/include-a" "$ROOT/include-b"
cat > "$ROOT/include-a/config.h" <<'EOF'
#define CONFIG_VALUE 10
EOF
cat > "$ROOT/include-b/config.h" <<'EOF'
#define CONFIG_VALUE 20
EOF
cat > "$ROOT/main.c" <<'EOF'
#include <config.h>
int main(void) { return CONFIG_VALUE; }
EOF

cd "$ROOT"
CPATH="$ROOT/include-a" "$FASTCI" wrap -- "$CC" -c main.c -o main.o
rm -f main.o

CPATH="$ROOT/include-b" "$FASTCI" wrap -- "$CC" -c main.c -o main.o
"$CC" main.o -o result

set +e
./result
status=$?
set -e

if [ "$status" -ne 20 ]; then
  echo "FAIL: expected CONFIG_VALUE=20 from include-b, executable returned $status"
  echo "FastCi may have restored an object built against include-a."
  exit 1
fi

echo "PASS: second build used include-b (exit status 20)."
