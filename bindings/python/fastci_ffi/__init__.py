"""Python bindings for the FastCi compiler-cache C ABI.

Typical use::

    from fastci_ffi import ccache_exec, ccache_summary

    result = ccache_exec(
        ["cc", "-c", "hello.c", "-o", "hello.o"],
        cache_dir=".fastci/cache",
    )
    print(result.cache_hit, result.exit_code)
    print(ccache_summary(".fastci/cache"))

Set ``FASTCI_FFI_LIBRARY`` to the built/installed ``fastci_ffi`` shared
library, or use :func:`load` with an explicit path.
"""

from __future__ import annotations

from .client import (
    FastCiFFI,
    abi_version,
    ccache_exec,
    ccache_exec_json,
    ccache_summary,
    ccache_summary_json,
    default_cache_dir,
    default_client,
    load,
    status_str,
    version,
)
from .errors import (
    FastCiFFIABIError,
    FastCiFFIArgumentError,
    FastCiFFIError,
    FastCiFFILibraryError,
    FastCiFFIProtocolError,
)
from .models import CcacheResult, CcacheSummary, ReasonCount, VerifyMode

__all__ = [
    "CcacheResult",
    "CcacheSummary",
    "FastCiFFI",
    "FastCiFFIABIError",
    "FastCiFFIArgumentError",
    "FastCiFFIError",
    "FastCiFFILibraryError",
    "FastCiFFIProtocolError",
    "ReasonCount",
    "VerifyMode",
    "abi_version",
    "ccache_exec",
    "ccache_exec_json",
    "ccache_summary",
    "ccache_summary_json",
    "default_cache_dir",
    "default_client",
    "load",
    "status_str",
    "version",
]
