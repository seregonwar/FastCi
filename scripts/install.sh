#!/bin/sh
# FastCi cross-platform installer for Linux (x86_64/aarch64) & macOS (arm64).
# Usage:
#   curl -fsSL https://raw.githubusercontent.com/seregonwar/FastCi/main/scripts/install.sh | sh
#   curl -fsSL ... | sh -s -- --version v0.6.0 --variant filc --prefix ~/.local/bin
# Copyright (c) 2026 Seregon.
# SPDX-License-Identifier: GPL-3.0-only
set -eu

REPO="seregonwar/FastCi"
VERSION="${FASTCI_VERSION:-latest}"
VARIANT="${FASTCI_VARIANT:-native}"
INSTALL_DIR="${FASTCI_INSTALL_DIR:-}"

while [ $# -gt 0 ]; do
  case "$1" in
    --version)  VERSION="$2"; shift 2 ;;
    --variant)  VARIANT="$2"; shift 2 ;;
    --prefix|--dir) INSTALL_DIR="$2"; shift 2 ;;
    -h|--help)
      echo "FastCi installer"
      echo "  --version <tag|latest>     Release version (default: latest)"
      echo "  --variant <native|filc>    Binary variant (default: native; filc is Linux-only)"
      echo "  --prefix <dir>             Installation directory (default: ~/.local/bin or /usr/local/bin)"
      exit 0
      ;;
    *)
      echo "install.sh: unknown option '$1'" >&2
      exit 2
      ;;
  esac
done

if [ -z "$INSTALL_DIR" ]; then
  if [ "$(id -u)" -eq 0 ]; then
    INSTALL_DIR="/usr/local/bin"
  else
    INSTALL_DIR="${HOME}/.local/bin"
  fi
fi

OS_RAW="$(uname -s)"
ARCH_RAW="$(uname -m)"
case "$OS_RAW" in
  Linux)  OS="linux" ;;
  Darwin) OS="macos" ;;
  *)      echo "Unsupported OS: $OS_RAW" >&2; exit 1 ;;
esac

case "$ARCH_RAW" in
  x86_64|amd64)  ARCH="x86_64" ;;
  aarch64|arm64)
    if [ "$OS" = "macos" ]; then ARCH="arm64"; else ARCH="aarch64"; fi
    ;;
  *) echo "Unsupported architecture: $ARCH_RAW" >&2; exit 1 ;;
esac

if [ "$VARIANT" = "filc" ] && [ "$OS" != "linux" ]; then
  echo "Warning: Fil-C variant is Linux-only; using native on $OS." >&2
  VARIANT="native"
fi

if [ "$VERSION" = "latest" ]; then
  EFFECTIVE="$(curl -fsSLI -o /dev/null -w '%{url_effective}' "https://github.com/${REPO}/releases/latest")"
  VERSION="${EFFECTIVE##*/}"
fi

ASSET="fastci-${VERSION}-${OS}-${ARCH}-${VARIANT}.tar.gz"
BASE_URL="https://github.com/${REPO}/releases/download/${VERSION}"

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT INT TERM

echo "Downloading FastCi ${VERSION} (${OS}/${ARCH}/${VARIANT})..."
curl -fsSL "${BASE_URL}/${ASSET}" -o "${TMP_DIR}/${ASSET}"
curl -fsSL "${BASE_URL}/SHA256SUMS.txt" -o "${TMP_DIR}/SHA256SUMS.txt"

EXPECTED="$(awk -v f="$ASSET" '$2 == f || $2 == ("*" f) { print $1; exit }' "${TMP_DIR}/SHA256SUMS.txt")"
if [ -z "$EXPECTED" ]; then
  echo "Error: ${ASSET} not found in SHA256SUMS.txt" >&2
  exit 1
fi

if command -v sha256sum >/dev/null 2>&1; then
  ACTUAL="$(sha256sum "${TMP_DIR}/${ASSET}" | awk '{print $1}')"
elif command -v shasum >/dev/null 2>&1; then
  ACTUAL="$(shasum -a 256 "${TMP_DIR}/${ASSET}" | awk '{print $1}')"
else
  echo "Error: neither sha256sum nor shasum found to verify checksum" >&2
  exit 1
fi

if [ "$EXPECTED" != "$ACTUAL" ]; then
  echo "Error: SHA-256 mismatch for ${ASSET}!" >&2
  echo "  expected: ${EXPECTED}" >&2
  echo "  actual:   ${ACTUAL}" >&2
  exit 1
fi
echo "Verified SHA-256: ${ACTUAL}"

mkdir -p "${TMP_DIR}/extract"
tar -xzf "${TMP_DIR}/${ASSET}" -C "${TMP_DIR}/extract"

mkdir -p "$INSTALL_DIR"
if [ -d "${TMP_DIR}/extract/lib" ]; then
  mkdir -p "${INSTALL_DIR}/lib"
  if [ "$VARIANT" = "filc" ]; then
    # Self-contained Fil-C runtime bundle: install its regular files alongside
    # fastci without deleting unrelated files already present in lib/.
    for f in "${TMP_DIR}/extract/lib"/*; do
      [ -f "$f" ] || continue
      cp "$f" "${INSTALL_DIR}/lib/"
    done
  else
    # Native archive: install only the FastCi FFI shared library.
    for f in libfastci_ffi.so libfastci_ffi.dylib; do
      if [ -f "${TMP_DIR}/extract/lib/${f}" ]; then
        cp "${TMP_DIR}/extract/lib/${f}" "${INSTALL_DIR}/lib/${f}"
      fi
    done
  fi
fi
cp "${TMP_DIR}/extract/fastci" "${INSTALL_DIR}/fastci"
chmod +x "${INSTALL_DIR}/fastci"
if [ -d "${TMP_DIR}/extract/include/fastci" ]; then
  mkdir -p "${INSTALL_DIR}/include/fastci"
  cp -R "${TMP_DIR}/extract/include/fastci/." "${INSTALL_DIR}/include/fastci/"
fi

echo "Installed FastCi -> ${INSTALL_DIR}/fastci"
"${INSTALL_DIR}/fastci" version

case ":${PATH}:" in
  *":${INSTALL_DIR}:"*) ;;
  *)
    echo ""
    echo "Add FastCi to your PATH:"
    echo "  export PATH=\"${INSTALL_DIR}:\$PATH\""
    ;;
esac
