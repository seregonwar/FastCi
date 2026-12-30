"""High-level Python client for the FastCi FFI library."""

from __future__ import annotations

import os
import threading
from typing import Optional, Sequence, Tuple, Union

from . import _native
from .errors import (
    FastCiFFIArgumentError,
    FastCiFFIError,
    FastCiFFIProtocolError,
)
from .models import CcacheResult, CcacheSummary, ReasonCount, VerifyMode

PathLike = Union[str, bytes, os.PathLike]


def _encode_text(value: object, what: str) -> bytes:
    if isinstance(value, (bytes, bytearray, memoryview)):
        raw = bytes(value)
    elif isinstance(value, str):
        raw = os.fsencode(value)
    else:
        try:
            raw = os.fsencode(os.fspath(value))
        except TypeError as exc:
            raise FastCiFFIArgumentError(
                f"{what} must be a string, bytes, or path-like object"
            ) from exc
    if b"\x00" in raw:
        raise FastCiFFIArgumentError(f"{what} contains a NUL byte")
    return raw


def _encode_optional(value: object, what: str) -> Optional[bytes]:
    if value is None:
        return None
    return _encode_text(value, what)


def _encode_argv(argv: Sequence[object]) -> Tuple[bytes, ...]:
    if isinstance(argv, (str, bytes, bytearray, memoryview)):
        raise FastCiFFIArgumentError(
            "argv must be a sequence of arguments, not a single string"
        )
    try:
        items = list(argv)
    except TypeError as exc:
        raise FastCiFFIArgumentError("argv must be a sequence of arguments") from exc
    if not items:
        raise FastCiFFIArgumentError("argv must not be empty")
    if len(items) > _native.MAX_ARGC:
        raise FastCiFFIArgumentError(
            f"argv has too many arguments (max {_native.MAX_ARGC})"
        )
    return tuple(
        _encode_text(item, f"argv[{index}]") for index, item in enumerate(items)
    )


def _normalize_verify_mode(value: object) -> VerifyMode:
    if isinstance(value, bool):
        raise FastCiFFIArgumentError("verify_mode must be -1, 0, 1, or 2")
    try:
        return VerifyMode(value)  # type: ignore[arg-type]
    except (TypeError, ValueError) as exc:
        raise FastCiFFIArgumentError(
            f"verify_mode must be -1, 0, 1, or 2, got {value!r}"
        ) from exc


def _decode_char_array(value: bytes) -> str:
    raw = bytes(value)
    nul = raw.find(b"\x00")
    if nul >= 0:
        raw = raw[:nul]
    return raw.decode("utf-8", errors="replace")


class FastCiFFI:
    """Client for one loaded ``fastci_ffi`` shared library.

    Instances are stateless after construction and safe to use from multiple
    threads. Use :func:`load` or construct this class directly for an explicit
    library path; the module-level helpers use a lazily loaded default client.
    """

    def __init__(self, library_path: Optional[PathLike] = None) -> None:
        self._native = _native.NativeLibrary(library_path)
        self._path = self._native.source
        self._abi_version = self._native.abi_version

    @property
    def library_path(self) -> str:
        """Path (or system library name) used to load the shared library."""
        return self._path

    @property
    def abi_version(self) -> int:
        """C ABI version reported by the loaded library."""
        return self._abi_version

    def version(self) -> str:
        """FastCi version string reported by the library (e.g. ``"0.4.2"``)."""
        return self._native.version()

    def default_cache_dir(self) -> str:
        """Default cache directory selected by FastCi's environment/CWD."""
        return self._native.default_cache_dir()

    def status_str(self, status: int) -> str:
        """Human-readable text for a FastCi status code."""
        if not isinstance(status, int) or isinstance(status, bool):
            raise FastCiFFIArgumentError("status must be an integer")
        if status < -(1 << 31) or status > (1 << 31) - 1:
            raise FastCiFFIArgumentError("status must fit in a 32-bit signed integer")
        return self._native.status_str(status)

    def _decode_result(self, rc: int, raw: _native._CcacheResult) -> CcacheResult:
        status = int(raw.status)
        status_text = _decode_char_array(raw.status_text)
        if not status_text:
            status_text = self._native.status_str(status)
        error = _decode_char_array(raw.error)
        if rc != status:
            raise FastCiFFIProtocolError(
                f"FastCi FFI status mismatch: return {rc}, struct {status}",
                status=status,
                status_text=status_text,
                error=error,
            )
        return CcacheResult(
            status=status,
            status_text=status_text,
            error=error,
            cache_hit=bool(raw.cache_hit),
            remote_hit=bool(raw.remote_hit),
            distributed=bool(raw.distributed),
            cacheable=bool(raw.cacheable),
            exit_code=int(raw.exit_code),
            total_ns=int(raw.total_ns),
            scan_ns=int(raw.scan_ns),
            exec_ns=int(raw.exec_ns),
            headers_hashed=int(raw.headers_hashed),
            tool_kind=_decode_char_array(raw.tool_kind),
            key_hex=_decode_char_array(raw.key_hex),
            reason=_decode_char_array(raw.reason),
        )

    def _decode_summary(self, rc: int, raw: _native._CcacheSummary) -> CcacheSummary:
        status = int(raw.status)
        status_text = _decode_char_array(raw.status_text)
        if not status_text:
            status_text = self._native.status_str(status)
        error = _decode_char_array(raw.error)
        if rc != status:
            raise FastCiFFIProtocolError(
                f"FastCi FFI status mismatch: return {rc}, struct {status}",
                status=status,
                status_text=status_text,
                error=error,
            )
        count = min(int(raw.reason_count), 8)
        reasons = tuple(
            ReasonCount(
                reason=_decode_char_array(raw.top_reasons[index].reason),
                count=int(raw.top_reasons[index].count),
            )
            for index in range(count)
        )
        return CcacheSummary(
            status=status,
            status_text=status_text,
            error=error,
            calls=int(raw.calls),
            hits=int(raw.hits),
            remote_hits=int(raw.remote_hits),
            misses=int(raw.misses),
            uncacheable=int(raw.uncacheable),
            failed=int(raw.failed),
            miss_exec_ns=int(raw.miss_exec_ns),
            hit_total_ns=int(raw.hit_total_ns),
            direct_exec_ns=int(raw.direct_exec_ns),
            top_reasons=reasons,
        )

    def ccache_exec(
        self,
        argv: Sequence[PathLike],
        *,
        cache_dir: Optional[PathLike] = None,
        remote_url: Optional[PathLike] = None,
        remote_token: Optional[PathLike] = None,
        remote_sign_key: Optional[PathLike] = None,
        remote_read_only: bool = False,
        verify_mode: Union[int, VerifyMode] = VerifyMode.DEFAULT,
        verbose: bool = False,
        disabled: bool = False,
    ) -> CcacheResult:
        """Run ``argv`` through FastCi's compiler cache.

        Raises :class:`FastCiFFIArgumentError` for local argument validation
        errors and :class:`FastCiFFIError` when the library returns a non-OK
        status. A compiler exiting non-zero is still a successful FFI call:
        ``result.status == 0`` and ``result.exit_code`` carries the compiler's
        exit code.
        """
        encoded_argv = _encode_argv(argv)
        mode = _normalize_verify_mode(verify_mode)
        encoded_cache = _encode_optional(cache_dir, "cache_dir")
        encoded_url = _encode_optional(remote_url, "remote_url")
        encoded_token = _encode_optional(remote_token, "remote_token")
        encoded_sign = _encode_optional(remote_sign_key, "remote_sign_key")

        opts = self._native.new_options()
        opts.cache_dir = encoded_cache
        opts.remote_url = encoded_url
        opts.remote_token = encoded_token
        opts.remote_sign_key = encoded_sign
        opts.remote_read_only = 1 if remote_read_only else 0
        opts.verify_mode = int(mode)
        opts.verbose = 1 if verbose else 0
        opts.disabled = 1 if disabled else 0
        # Keep the encoded byte strings alive while the C call reads the
        # c_char_p pointers stored in opts.
        keepalive = (
            encoded_argv,
            encoded_cache,
            encoded_url,
            encoded_token,
            encoded_sign,
        )
        rc, raw = self._native.exec_result(opts, encoded_argv)
        del keepalive, opts
        result = self._decode_result(rc, raw)
        if result.status != 0:
            raise FastCiFFIError(
                result.error or result.status_text,
                status=result.status,
                status_text=result.status_text,
                error=result.error,
                result=result,
            )
        return result

    def ccache_summary(
        self, cache_dir: Optional[PathLike] = None
    ) -> CcacheSummary:
        """Read aggregated cache statistics for ``cache_dir`` (default if None)."""
        encoded_cache = _encode_optional(cache_dir, "cache_dir")
        rc, raw = self._native.summary_result(encoded_cache)
        summary = self._decode_summary(rc, raw)
        if summary.status != 0:
            raise FastCiFFIError(
                summary.error or summary.status_text,
                status=summary.status,
                status_text=summary.status_text,
                error=summary.error,
                result=summary,
            )
        return summary

    def ccache_exec_json(
        self,
        argv: Sequence[PathLike],
        *,
        cache_dir: Optional[PathLike] = None,
        remote_url: Optional[PathLike] = None,
        remote_token: Optional[PathLike] = None,
        remote_sign_key: Optional[PathLike] = None,
        remote_read_only: bool = False,
        verify_mode: Union[int, VerifyMode] = VerifyMode.DEFAULT,
        verbose: bool = False,
        disabled: bool = False,
    ) -> str:
        """Run ``argv`` and return the library's complete JSON result string.

        Unlike :meth:`ccache_exec`, error statuses are encoded inside the JSON
        document rather than raised, mirroring the C helper.
        """
        encoded_argv = _encode_argv(argv)
        mode = _normalize_verify_mode(verify_mode)
        encoded_cache = _encode_optional(cache_dir, "cache_dir")
        encoded_url = _encode_optional(remote_url, "remote_url")
        encoded_token = _encode_optional(remote_token, "remote_token")
        encoded_sign = _encode_optional(remote_sign_key, "remote_sign_key")
        keepalive = (
            encoded_argv,
            encoded_cache,
            encoded_url,
            encoded_token,
            encoded_sign,
        )
        rc, data = self._native.exec_json(
            encoded_cache,
            encoded_url,
            encoded_token,
            encoded_sign,
            bool(remote_read_only),
            int(mode),
            bool(verbose),
            bool(disabled),
            encoded_argv,
        )
        del keepalive
        if data is None:
            status_text = self._native.status_str(rc)
            raise FastCiFFIError(
                "FastCi FFI returned no JSON document",
                status=rc,
                status_text=status_text,
                error=status_text,
            )
        try:
            return data.decode("utf-8")
        except UnicodeDecodeError as exc:
            raise FastCiFFIProtocolError(
                f"FastCi FFI returned invalid UTF-8 JSON: {exc}",
                status=rc,
                status_text=self._native.status_str(rc),
                error=str(exc),
            ) from exc

    def ccache_summary_json(self, cache_dir: Optional[PathLike] = None) -> str:
        """Return the summary JSON string from the C helper."""
        encoded_cache = _encode_optional(cache_dir, "cache_dir")
        rc, data = self._native.summary_json(encoded_cache)
        if data is None:
            status_text = self._native.status_str(rc)
            raise FastCiFFIError(
                "FastCi FFI returned no JSON document",
                status=rc,
                status_text=status_text,
                error=status_text,
            )
        try:
            return data.decode("utf-8")
        except UnicodeDecodeError as exc:
            raise FastCiFFIProtocolError(
                f"FastCi FFI returned invalid UTF-8 JSON: {exc}",
                status=rc,
                status_text=self._native.status_str(rc),
                error=str(exc),
            ) from exc


_default_client: Optional[FastCiFFI] = None
_default_lock = threading.Lock()


def default_client() -> FastCiFFI:
    """Return the lazily loaded default client (thread-safe)."""
    global _default_client
    if _default_client is None:
        with _default_lock:
            if _default_client is None:
                _default_client = FastCiFFI()
    return _default_client


def load(library_path: Optional[PathLike] = None) -> FastCiFFI:
    """Load a new client from an explicit, env, or auto-discovered library."""
    return FastCiFFI(library_path)


def abi_version() -> int:
    return default_client().abi_version


def version() -> str:
    return default_client().version()


def default_cache_dir() -> str:
    return default_client().default_cache_dir()


def status_str(status: int) -> str:
    return default_client().status_str(status)


def ccache_exec(
    argv: Sequence[PathLike],
    *,
    cache_dir: Optional[PathLike] = None,
    remote_url: Optional[PathLike] = None,
    remote_token: Optional[PathLike] = None,
    remote_sign_key: Optional[PathLike] = None,
    remote_read_only: bool = False,
    verify_mode: Union[int, VerifyMode] = VerifyMode.DEFAULT,
    verbose: bool = False,
    disabled: bool = False,
) -> CcacheResult:
    return default_client().ccache_exec(
        argv,
        cache_dir=cache_dir,
        remote_url=remote_url,
        remote_token=remote_token,
        remote_sign_key=remote_sign_key,
        remote_read_only=remote_read_only,
        verify_mode=verify_mode,
        verbose=verbose,
        disabled=disabled,
    )


def ccache_summary(cache_dir: Optional[PathLike] = None) -> CcacheSummary:
    return default_client().ccache_summary(cache_dir)


def ccache_exec_json(
    argv: Sequence[PathLike],
    *,
    cache_dir: Optional[PathLike] = None,
    remote_url: Optional[PathLike] = None,
    remote_token: Optional[PathLike] = None,
    remote_sign_key: Optional[PathLike] = None,
    remote_read_only: bool = False,
    verify_mode: Union[int, VerifyMode] = VerifyMode.DEFAULT,
    verbose: bool = False,
    disabled: bool = False,
) -> str:
    return default_client().ccache_exec_json(
        argv,
        cache_dir=cache_dir,
        remote_url=remote_url,
        remote_token=remote_token,
        remote_sign_key=remote_sign_key,
        remote_read_only=remote_read_only,
        verify_mode=verify_mode,
        verbose=verbose,
        disabled=disabled,
    )


def ccache_summary_json(cache_dir: Optional[PathLike] = None) -> str:
    return default_client().ccache_summary_json(cache_dir)
