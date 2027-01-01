"""Low-level ctypes binding for the FastCi C FFI shared library."""

from __future__ import annotations

import contextlib
import ctypes
import ctypes.util
import os
import shutil
import sys
from pathlib import Path
from typing import Iterator, List, Optional, Sequence, Tuple

from .errors import FastCiFFIABIError, FastCiFFILibraryError

ABI_VERSION = 1
MAX_ARGC = 65536

_LIBRARY_NAMES = {
    "win32": ("fastci_ffi.dll", "libfastci_ffi.dll"),
    "darwin": ("libfastci_ffi.dylib",),
}
_DEFAULT_NAMES = ("libfastci_ffi.so", "libfastci_ffi.so.1")


def _library_names() -> Tuple[str, ...]:
    if sys.platform == "win32":
        return _LIBRARY_NAMES["win32"]
    if sys.platform == "darwin":
        return _LIBRARY_NAMES["darwin"]
    return _DEFAULT_NAMES


class _CcacheOptions(ctypes.Structure):
    _fields_ = [
        ("struct_size", ctypes.c_uint32),
        ("cache_dir", ctypes.c_char_p),
        ("remote_url", ctypes.c_char_p),
        ("remote_token", ctypes.c_char_p),
        ("remote_sign_key", ctypes.c_char_p),
        ("remote_read_only", ctypes.c_int32),
        ("verify_mode", ctypes.c_int32),
        ("verbose", ctypes.c_int32),
        ("disabled", ctypes.c_int32),
    ]


class _CcacheResult(ctypes.Structure):
    _fields_ = [
        ("status", ctypes.c_int32),
        ("exit_code", ctypes.c_int32),
        ("cache_hit", ctypes.c_uint8),
        ("remote_hit", ctypes.c_uint8),
        ("distributed", ctypes.c_uint8),
        ("cacheable", ctypes.c_uint8),
        ("reserved", ctypes.c_uint32),
        ("headers_hashed", ctypes.c_uint64),
        ("total_ns", ctypes.c_uint64),
        ("scan_ns", ctypes.c_uint64),
        ("exec_ns", ctypes.c_uint64),
        ("tool_kind", ctypes.c_char * 24),
        ("key_hex", ctypes.c_char * 65),
        ("reason", ctypes.c_char * 64),
        ("error", ctypes.c_char * 512),
        ("status_text", ctypes.c_char * 32),
    ]


class _ReasonCount(ctypes.Structure):
    _fields_ = [
        ("reason", ctypes.c_char * 64),
        ("count", ctypes.c_uint64),
    ]


class _CcacheSummary(ctypes.Structure):
    _fields_ = [
        ("status", ctypes.c_int32),
        ("reason_count", ctypes.c_uint32),
        ("calls", ctypes.c_uint64),
        ("hits", ctypes.c_uint64),
        ("remote_hits", ctypes.c_uint64),
        ("misses", ctypes.c_uint64),
        ("uncacheable", ctypes.c_uint64),
        ("failed", ctypes.c_uint64),
        ("miss_exec_ns", ctypes.c_uint64),
        ("hit_total_ns", ctypes.c_uint64),
        ("direct_exec_ns", ctypes.c_uint64),
        ("status_text", ctypes.c_char * 32),
        ("error", ctypes.c_char * 512),
        ("top_reasons", _ReasonCount * 8),
    ]


@contextlib.contextmanager
def _dll_directory(directory: Path) -> Iterator[None]:
    if sys.platform == "win32" and hasattr(os, "add_dll_directory"):
        handle = os.add_dll_directory(str(directory))
        try:
            yield
        finally:
            handle.close()
    else:
        yield


def _open_library(path: Path) -> ctypes.CDLL:
    with _dll_directory(path.parent):
        return ctypes.CDLL(str(path))


def _candidate_paths() -> List[Path]:
    names = _library_names()
    package_dir = Path(__file__).resolve().parent
    roots: List[Path] = [package_dir, package_dir / "_native"]

    fastci = shutil.which("fastci")
    if fastci:
        exe_dir = Path(fastci).resolve().parent
        roots.extend(
            [
                exe_dir,
                exe_dir / "lib",
                exe_dir.parent / "lib",
                exe_dir.parent / "lib64",
            ]
        )

    candidates: List[Path] = []
    seen = set()
    for root in roots:
        for name in names:
            path = root / name
            key = str(path)
            if key not in seen:
                seen.add(key)
                candidates.append(path)
    return candidates


def _resolve_explicit_library(library_path: object) -> Path:
    raw = os.fspath(library_path)
    if isinstance(raw, bytes):
        raw = os.fsdecode(raw)
    path = Path(raw).expanduser()
    if path.is_dir():
        for name in _library_names():
            candidate = path / name
            if candidate.is_file():
                # Resolve so Windows os.add_dll_directory() receives an
                # absolute directory even when a relative path was passed.
                return candidate.resolve()
        raise FastCiFFILibraryError(
            f"no FastCi FFI shared library found in directory: {path}"
        )
    if not path.is_file():
        raise FastCiFFILibraryError(f"FastCi FFI shared library not found: {path}")
    return path.resolve()


def load_library(library_path: Optional[object] = None) -> Tuple[ctypes.CDLL, str]:
    """Locate and load the shared library, returning ``(cdll, source)``."""
    explicit = library_path
    if explicit is None:
        env_path = os.environ.get("FASTCI_FFI_LIBRARY")
        if env_path:
            explicit = env_path

    if explicit is not None:
        path = _resolve_explicit_library(explicit)
        try:
            return _open_library(path), str(path)
        except OSError as exc:
            raise FastCiFFILibraryError(
                f"failed to load FastCi FFI shared library {path}: {exc}"
            ) from exc

    errors: List[str] = []
    for candidate in _candidate_paths():
        if not candidate.is_file():
            continue
        try:
            return _open_library(candidate), str(candidate)
        except OSError as exc:
            errors.append(f"{candidate}: {exc}")

    found = ctypes.util.find_library("fastci_ffi")
    if found:
        try:
            return ctypes.CDLL(found), found
        except OSError as exc:
            errors.append(f"{found}: {exc}")

    for name in _library_names():
        try:
            return ctypes.CDLL(name), name
        except OSError as exc:
            errors.append(f"{name}: {exc}")

    detail = ""
    if errors:
        detail = "; ".join(errors[:6])
    raise FastCiFFILibraryError(
        "could not locate the FastCi FFI shared library; build it with "
        "-DFASTCI_BUILD_FFI=ON and set FASTCI_FFI_LIBRARY or pass library_path"
        + (f" (tried: {detail})" if detail else "")
    )


def _configure_library(lib: ctypes.CDLL) -> None:
    required = (
        "fastci_ffi_abi_version",
        "fastci_ffi_version",
        "fastci_ffi_default_cache_dir",
        "fastci_ffi_status_str",
        "fastci_ffi_free",
        "fastci_ffi_ccache_opts_init",
        "fastci_ffi_ccache_exec_ex",
        "fastci_ffi_ccache_summary_ex",
        "fastci_ffi_ccache_exec_json",
        "fastci_ffi_ccache_summary_json",
    )
    for name in required:
        if not hasattr(lib, name):
            raise FastCiFFIABIError(
                f"FastCi FFI library is missing symbol '{name}' "
                f"(expected ABI version {ABI_VERSION})"
            )

    lib.fastci_ffi_abi_version.argtypes = []
    lib.fastci_ffi_abi_version.restype = ctypes.c_uint32

    lib.fastci_ffi_version.argtypes = []
    lib.fastci_ffi_version.restype = ctypes.c_char_p

    lib.fastci_ffi_default_cache_dir.argtypes = []
    lib.fastci_ffi_default_cache_dir.restype = ctypes.c_char_p

    lib.fastci_ffi_status_str.argtypes = [ctypes.c_int]
    lib.fastci_ffi_status_str.restype = ctypes.c_char_p

    lib.fastci_ffi_free.argtypes = [ctypes.c_void_p]
    lib.fastci_ffi_free.restype = None

    lib.fastci_ffi_ccache_opts_init.argtypes = [ctypes.POINTER(_CcacheOptions)]
    lib.fastci_ffi_ccache_opts_init.restype = None

    lib.fastci_ffi_ccache_exec_ex.argtypes = [
        ctypes.POINTER(_CcacheOptions),
        ctypes.c_int,
        ctypes.POINTER(ctypes.c_char_p),
        ctypes.POINTER(_CcacheResult),
    ]
    lib.fastci_ffi_ccache_exec_ex.restype = ctypes.c_int

    lib.fastci_ffi_ccache_summary_ex.argtypes = [
        ctypes.c_char_p,
        ctypes.POINTER(_CcacheSummary),
    ]
    lib.fastci_ffi_ccache_summary_ex.restype = ctypes.c_int

    _exec_json_args = [
        ctypes.c_char_p,
        ctypes.c_char_p,
        ctypes.c_char_p,
        ctypes.c_char_p,
        ctypes.c_int,
        ctypes.c_int,
        ctypes.c_int,
        ctypes.c_int,
        ctypes.c_int,
        ctypes.POINTER(ctypes.c_char_p),
        ctypes.POINTER(ctypes.c_void_p),
        ctypes.POINTER(ctypes.c_size_t),
    ]
    lib.fastci_ffi_ccache_exec_json.argtypes = _exec_json_args
    lib.fastci_ffi_ccache_exec_json.restype = ctypes.c_int

    lib.fastci_ffi_ccache_summary_json.argtypes = [
        ctypes.c_char_p,
        ctypes.POINTER(ctypes.c_void_p),
        ctypes.POINTER(ctypes.c_size_t),
    ]
    lib.fastci_ffi_ccache_summary_json.restype = ctypes.c_int


def _to_c_argv(argv: Sequence[bytes]) -> Tuple[ctypes.Array, List[bytes]]:
    encoded = [bytes(arg) for arg in argv]
    array = (ctypes.c_char_p * (len(encoded) + 1))()
    for index, arg in enumerate(encoded):
        array[index] = arg
    array[len(encoded)] = None
    return array, encoded


def _decode_cstr(value: Optional[bytes]) -> str:
    if value is None:
        return ""
    return value.decode("utf-8", errors="replace")


class NativeLibrary:
    """Thin, typed wrapper around the exported C ABI functions."""

    def __init__(self, library_path: Optional[object] = None) -> None:
        lib, source = load_library(library_path)
        _configure_library(lib)
        abi = int(lib.fastci_ffi_abi_version())
        if abi != ABI_VERSION:
            raise FastCiFFIABIError(
                f"unsupported FastCi FFI ABI version {abi} "
                f"(this binding requires {ABI_VERSION})"
            )
        self._lib = lib
        self.source = source
        self.abi_version = abi

    def version(self) -> str:
        return _decode_cstr(self._lib.fastci_ffi_version())

    def default_cache_dir(self) -> str:
        return _decode_cstr(self._lib.fastci_ffi_default_cache_dir())

    def status_str(self, status: int) -> str:
        return _decode_cstr(self._lib.fastci_ffi_status_str(int(status)))

    def new_options(self) -> _CcacheOptions:
        opts = _CcacheOptions()
        self._lib.fastci_ffi_ccache_opts_init(ctypes.byref(opts))
        return opts

    def exec_result(
        self, opts: _CcacheOptions, argv: Sequence[bytes]
    ) -> Tuple[int, _CcacheResult]:
        c_argv, _keepalive = _to_c_argv(argv)
        result = _CcacheResult()
        rc = int(
            self._lib.fastci_ffi_ccache_exec_ex(
                ctypes.byref(opts),
                len(argv),
                c_argv,
                ctypes.byref(result),
            )
        )
        return rc, result

    def summary_result(self, cache_dir: Optional[bytes]) -> Tuple[int, _CcacheSummary]:
        result = _CcacheSummary()
        rc = int(
            self._lib.fastci_ffi_ccache_summary_ex(
                cache_dir,
                ctypes.byref(result),
            )
        )
        return rc, result

    def exec_json(
        self,
        cache_dir: Optional[bytes],
        remote_url: Optional[bytes],
        remote_token: Optional[bytes],
        remote_sign_key: Optional[bytes],
        remote_read_only: bool,
        verify_mode: int,
        verbose: bool,
        disabled: bool,
        argv: Sequence[bytes],
    ) -> Tuple[int, Optional[bytes]]:
        c_argv, _keepalive = _to_c_argv(argv)
        out = ctypes.c_void_p()
        out_len = ctypes.c_size_t(0)
        rc = int(
            self._lib.fastci_ffi_ccache_exec_json(
                cache_dir,
                remote_url,
                remote_token,
                remote_sign_key,
                1 if remote_read_only else 0,
                int(verify_mode),
                1 if verbose else 0,
                1 if disabled else 0,
                len(argv),
                c_argv,
                ctypes.byref(out),
                ctypes.byref(out_len),
            )
        )
        if not out.value:
            return rc, None
        try:
            data = ctypes.string_at(out.value, out_len.value)
        finally:
            self._lib.fastci_ffi_free(out)
        return rc, data

    def summary_json(self, cache_dir: Optional[bytes]) -> Tuple[int, Optional[bytes]]:
        out = ctypes.c_void_p()
        out_len = ctypes.c_size_t(0)
        rc = int(
            self._lib.fastci_ffi_ccache_summary_json(
                cache_dir,
                ctypes.byref(out),
                ctypes.byref(out_len),
            )
        )
        if not out.value:
            return rc, None
        try:
            data = ctypes.string_at(out.value, out_len.value)
        finally:
            self._lib.fastci_ffi_free(out)
        return rc, data
