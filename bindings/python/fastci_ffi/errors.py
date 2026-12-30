"""Exceptions raised by the FastCi FFI bindings."""

from __future__ import annotations

from typing import Any, Optional


class FastCiFFIError(RuntimeError):
    """The FastCi FFI returned a non-OK status.

    Attributes:
        status: FastCi status code (``fci_status_t``, negative on error).
        status_text: Human-readable status text from the library.
        error: Detailed error message from the library.
        result: Parsed result object for ``ccache_exec`` failures, if any.
    """

    def __init__(
        self,
        message: str,
        *,
        status: int,
        status_text: str,
        error: str,
        result: Optional[Any] = None,
    ) -> None:
        detail = message or error or status_text or f"FastCi error {status}"
        super().__init__(detail)
        self.status = status
        self.status_text = status_text
        self.error = error
        self.result = result


class FastCiFFIArgumentError(ValueError):
    """An argument rejected locally before crossing the C ABI."""


class FastCiFFILibraryError(RuntimeError):
    """The native FastCi FFI shared library could not be found or loaded."""


class FastCiFFIABIError(FastCiFFILibraryError):
    """The loaded library does not implement the requested FFI ABI."""


class FastCiFFIProtocolError(FastCiFFIError):
    """The library returned an unexpected or malformed result."""
