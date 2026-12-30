"""Typed result objects for the FastCi FFI bindings."""

from __future__ import annotations

from dataclasses import dataclass
from enum import IntEnum
from typing import Tuple

from .errors import FastCiFFIError


class VerifyMode(IntEnum):
    """Stat-cache verification policy for cache inputs."""

    DEFAULT = -1
    FAST = 0
    SAMPLE = 1
    STRICT = 2


@dataclass(frozen=True)
class CcacheResult:
    """Result of one ``fastci_ffi_ccache_exec`` invocation.

    ``exit_code`` is the compiler's exit code when ``status == 0``; a non-zero
    compiler exit code is returned normally (it is not an FFI error).
    """

    status: int
    status_text: str
    error: str
    cache_hit: bool
    remote_hit: bool
    distributed: bool
    cacheable: bool
    exit_code: int
    total_ns: int
    scan_ns: int
    exec_ns: int
    headers_hashed: int
    tool_kind: str
    key_hex: str
    reason: str

    @property
    def ok(self) -> bool:
        return self.status == 0

    def raise_for_status(self) -> "CcacheResult":
        if self.status != 0:
            raise FastCiFFIError(
                self.error or self.status_text,
                status=self.status,
                status_text=self.status_text,
                error=self.error,
                result=self,
            )
        return self


@dataclass(frozen=True)
class ReasonCount:
    """One aggregated uncacheable reason counter."""

    reason: str
    count: int


@dataclass(frozen=True)
class CcacheSummary:
    """Aggregated counters from ``<cache_dir>/stats.log``."""

    status: int
    status_text: str
    error: str
    calls: int
    hits: int
    remote_hits: int
    misses: int
    uncacheable: int
    failed: int
    miss_exec_ns: int
    hit_total_ns: int
    direct_exec_ns: int
    top_reasons: Tuple[ReasonCount, ...] = ()

    @property
    def ok(self) -> bool:
        return self.status == 0

    def raise_for_status(self) -> "CcacheSummary":
        if self.status != 0:
            raise FastCiFFIError(
                self.error or self.status_text,
                status=self.status,
                status_text=self.status_text,
                error=self.error,
                result=self,
            )
        return self
