"""Tests for the Python FastCi FFI bindings (stdlib unittest, no deps)."""

from __future__ import annotations

import ctypes
import json
import os
import shutil
import sys
import tempfile
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import fastci_ffi
from fastci_ffi import (
    CcacheResult,
    CcacheSummary,
    FastCiFFI,
    FastCiFFIArgumentError,
    FastCiFFILibraryError,
    VerifyMode,
    load,
)
from fastci_ffi import _native


def _shell_argv(exit_code: int) -> list[str]:
    if sys.platform == "win32":
        return [os.environ.get("COMSPEC", "cmd.exe"), "/C", f"exit {exit_code}"]
    return ["/bin/sh", "-c", f"exit {exit_code}"]


def _find_compiler() -> str | None:
    configured = os.environ.get("FASTCI_TEST_CC")
    candidates = [configured] if configured else []
    if sys.platform == "win32":
        # Prefer MSVC: unlike MinGW/ANSI-argv tools, cl accepts UTF-16 paths.
        candidates.extend(["cl", "cc", "gcc", "clang"])
    else:
        candidates.extend(["cc", "gcc", "clang"])
    for candidate in candidates:
        if not candidate:
            continue
        found = shutil.which(candidate)
        if found:
            return found
        if os.path.isfile(candidate):
            return candidate
    return None


def _compile_argv(compiler: str, source: Path, output: Path) -> list[str]:
    name = os.path.basename(compiler).lower()
    if name in ("cl", "cl.exe"):
        return [compiler, "/nologo", "/c", str(source), f"/Fo{output}"]
    return [compiler, "-c", str(source), "-o", str(output)]


class FastCiFFITests(unittest.TestCase):
    client: FastCiFFI

    @classmethod
    def setUpClass(cls) -> None:
        cls._old_stats = os.environ.get("FASTCI_STATS")
        os.environ["FASTCI_STATS"] = "1"
        cls.client = FastCiFFI()

    @classmethod
    def tearDownClass(cls) -> None:
        if cls._old_stats is None:
            os.environ.pop("FASTCI_STATS", None)
        else:
            os.environ["FASTCI_STATS"] = cls._old_stats

    def test_metadata(self) -> None:
        self.assertEqual(self.client.abi_version, 1)
        version = self.client.version()
        self.assertTrue(version)
        expected = os.environ.get("FASTCI_EXPECTED_VERSION")
        if expected:
            self.assertEqual(version, expected)
        self.assertTrue(self.client.library_path)
        self.assertTrue(self.client.default_cache_dir())
        self.assertEqual(self.client.status_str(0), "ok")
        self.assertEqual(self.client.status_str(-3), "invalid argument")
        self.assertEqual(self.client.status_str(999), "unknown error")
        self.assertEqual(self.client.status_str(-999), "unknown error")
        self.assertEqual(fastci_ffi.abi_version(), 1)
        self.assertEqual(fastci_ffi.version(), version)
        self.assertEqual(fastci_ffi.status_str(0), "ok")
        self.assertEqual(VerifyMode.DEFAULT, -1)
        self.assertEqual(VerifyMode.FAST, 0)
        self.assertEqual(VerifyMode.SAMPLE, 1)
        self.assertEqual(VerifyMode.STRICT, 2)

    def test_library_not_found(self) -> None:
        with self.assertRaises(FastCiFFILibraryError):
            load("/definitely/not/a/real/libfastci_ffi.so")

    def test_relative_library_path(self) -> None:
        library = self.client.library_path
        if not os.path.isabs(library) or not os.path.isfile(library):
            self.skipTest("library was found via system loader, no path to relativize")
        relative = os.path.relpath(library)
        client = FastCiFFI(relative)
        self.assertEqual(client.version(), self.client.version())
        self.assertTrue(os.path.isabs(client.library_path))

    def test_relative_library_directory_is_resolved(self) -> None:
        library = self.client.library_path
        if not os.path.isabs(library) or not os.path.isfile(library):
            self.skipTest("library was found via system loader, no path to relativize")
        source = Path(library)
        with tempfile.TemporaryDirectory(dir=os.getcwd()) as tmp:
            copied = Path(tmp) / source.name
            shutil.copy2(source, copied)
            resolved = _native._resolve_explicit_library(os.path.relpath(tmp))
            self.assertTrue(resolved.is_absolute())
            self.assertEqual(resolved, copied.resolve())

    def test_abi_struct_layout(self) -> None:
        if ctypes.sizeof(ctypes.c_void_p) != 8:
            self.skipTest("ABI layout assertions cover 64-bit targets")
        self.assertEqual(ctypes.sizeof(_native._CcacheOptions), 56)
        self.assertEqual(_native._CcacheOptions.cache_dir.offset, 8)
        self.assertEqual(_native._CcacheOptions.remote_read_only.offset, 40)
        self.assertEqual(_native._CcacheOptions.verify_mode.offset, 44)
        self.assertEqual(ctypes.sizeof(_native._CcacheResult), 752)
        self.assertEqual(_native._CcacheResult.cache_hit.offset, 8)
        self.assertEqual(_native._CcacheResult.headers_hashed.offset, 16)
        self.assertEqual(_native._CcacheResult.tool_kind.offset, 48)
        self.assertEqual(_native._CcacheResult.key_hex.offset, 72)
        self.assertEqual(_native._CcacheResult.reason.offset, 137)
        self.assertEqual(_native._CcacheResult.error.offset, 201)
        self.assertEqual(_native._CcacheResult.status_text.offset, 713)
        self.assertEqual(ctypes.sizeof(_native._ReasonCount), 72)
        self.assertEqual(ctypes.sizeof(_native._CcacheSummary), 1200)
        self.assertEqual(_native._CcacheSummary.calls.offset, 8)
        self.assertEqual(_native._CcacheSummary.status_text.offset, 80)
        self.assertEqual(_native._CcacheSummary.error.offset, 112)
        self.assertEqual(_native._CcacheSummary.top_reasons.offset, 624)

    def test_argument_validation(self) -> None:
        with self.assertRaises(FastCiFFIArgumentError):
            self.client.ccache_exec([])
        with self.assertRaises(FastCiFFIArgumentError):
            self.client.ccache_exec("cc")  # type: ignore[arg-type]
        with self.assertRaises(FastCiFFIArgumentError):
            self.client.ccache_exec(["cc", "bad\x00arg"])
        with self.assertRaises(FastCiFFIArgumentError):
            self.client.ccache_exec([b"cc", b"bad\x00arg"])
        with self.assertRaises(FastCiFFIArgumentError):
            self.client.ccache_exec(["cc"], verify_mode=5)
        with self.assertRaises(FastCiFFIArgumentError):
            self.client.ccache_exec(["cc"], verify_mode=True)
        with self.assertRaises(FastCiFFIArgumentError):
            self.client.ccache_exec(["cc"], cache_dir="bad\x00dir")
        with self.assertRaises(FastCiFFIArgumentError):
            self.client.ccache_summary("bad\x00dir")
        with self.assertRaises(FastCiFFIArgumentError):
            self.client.status_str("x")  # type: ignore[arg-type]

    def test_direct_exec_and_json(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            cache = Path(tmp) / "cache"
            result = self.client.ccache_exec(
                _shell_argv(0), cache_dir=cache, verify_mode=VerifyMode.STRICT
            )
            self.assertIsInstance(result, CcacheResult)
            self.assertEqual(result.status, 0)
            self.assertTrue(result.ok)
            self.assertIs(result.raise_for_status(), result)
            self.assertEqual(result.exit_code, 0)
            self.assertFalse(result.cacheable)
            self.assertFalse(result.cache_hit)
            self.assertFalse(result.remote_hit)
            self.assertEqual(result.status_text, "ok")
            self.assertEqual(result.error, "")
            self.assertTrue(result.tool_kind)
            self.assertTrue(result.reason)
            self.assertIsInstance(result.total_ns, int)
            self.assertGreater(result.total_ns, 0)

            failed = self.client.ccache_exec(_shell_argv(7), cache_dir=cache)
            self.assertEqual(failed.status, 0)
            self.assertEqual(failed.exit_code, 7)

            disabled = self.client.ccache_exec(
                _shell_argv(0), cache_dir=cache, disabled=True
            )
            self.assertEqual(disabled.status, 0)
            self.assertFalse(disabled.cacheable)
            self.assertIn("disabled", disabled.reason)

            summary = self.client.ccache_summary(cache)
            self.assertIsInstance(summary, CcacheSummary)
            self.assertEqual(summary.status, 0)
            self.assertTrue(summary.ok)
            self.assertGreaterEqual(summary.calls, 3)
            self.assertGreaterEqual(summary.uncacheable, 2)
            self.assertGreaterEqual(summary.failed, 1)
            self.assertGreaterEqual(len(summary.top_reasons), 1)
            self.assertTrue(all(item.count >= 1 for item in summary.top_reasons))

            raw = json.loads(self.client.ccache_summary_json(cache))
            self.assertEqual(raw["status"], 0)
            self.assertGreaterEqual(raw["calls"], 3)
            self.assertIsInstance(raw["top_reasons"], list)

            raw_exec = json.loads(
                self.client.ccache_exec_json(_shell_argv(0), cache_dir=cache)
            )
            self.assertEqual(raw_exec["status"], 0)
            self.assertEqual(raw_exec["exit_code"], 0)
            self.assertFalse(raw_exec["cacheable"])
            self.assertFalse(raw_exec["cache_hit"])

    def test_empty_summary(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            summary = self.client.ccache_summary(Path(tmp) / "missing-cache")
            self.assertEqual(summary.status, 0)
            self.assertEqual(summary.calls, 0)
            self.assertEqual(summary.hits, 0)
            self.assertEqual(summary.top_reasons, ())
            raw = json.loads(self.client.ccache_summary_json(tmp))
            self.assertEqual(raw["calls"], 0)

    def test_unicode_cache_dir(self) -> None:
        # The host may use a non-UTF-8 ACP (e.g. Python on Windows 1252): the
        # core must convert the UTF-8 FFI path to UTF-16 and create/use the
        # directory without relying on the host active code page.
        with tempfile.TemporaryDirectory() as tmp:
            cache = Path(tmp) / "nested_測試" / "caché_测试"
            result = self.client.ccache_exec(_shell_argv(0), cache_dir=cache)
            self.assertEqual(result.status, 0, result.error)
            self.assertTrue(cache.is_dir())
            self.assertTrue((cache / "stats.log").is_file())
            result2 = self.client.ccache_exec(_shell_argv(0), cache_dir=cache)
            self.assertEqual(result2.status, 0, result2.error)
            summary = self.client.ccache_summary(cache)
            self.assertEqual(summary.status, 0)
            self.assertGreaterEqual(summary.calls, 2)

    def test_unicode_child_executable_and_args(self) -> None:
        if sys.platform != "win32":
            self.skipTest("Windows-wide CreateProcess regression")
        cli = Path(self.client.library_path).with_name("fastci.exe")
        if not cli.is_file():
            self.skipTest("fastci.exe is not installed next to fastci_ffi.dll")
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            bindir = root / "bin_測試_😀"
            bindir.mkdir()
            exe = bindir / "fastci_copy.exe"
            shutil.copy2(cli, exe)
            src = root / "input_測試.txt"
            src.write_text("unicode-child-args", encoding="utf-8")
            out = root / "out_測試.slz"
            cache = root / "cache"
            cache.mkdir()
            result = self.client.ccache_exec(
                [str(exe), "pack", str(out), str(src)], cache_dir=cache
            )
            self.assertEqual(result.status, 0, result.error)
            self.assertEqual(result.exit_code, 0, result.error)
            self.assertTrue(out.is_file())

    def test_json_string_escaping(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            cache = Path(tmp) / "cache"
            raw = self.client.ccache_exec_json(
                ['no_such"quote\\bin\nnewline'], cache_dir=cache
            )
            parsed = json.loads(raw)
            self.assertNotEqual(parsed["status"], 0)
            self.assertIn('no_such"quote\\bin\nnewline', parsed["error"])
            if os.name != "nt":
                # Raw invalid UTF-8 argv bytes must still produce valid JSON.
                raw_bytes = self.client.ccache_exec_json(
                    [b"no_such_\xff\xfe_bin"], cache_dir=cache
                )
                parsed_bytes = json.loads(raw_bytes)
                self.assertNotEqual(parsed_bytes["status"], 0)
                self.assertIn("no_such_ÿþ_bin", parsed_bytes["error"])

    def test_compile_miss_hit(self) -> None:
        compiler = _find_compiler()
        if compiler is None:
            self.skipTest("no C compiler available for compile cache test")
        suffix = ".obj" if os.path.basename(compiler).lower() in ("cl", "cl.exe") else ".o"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = root / "ffi_unit.c"
            obj = root / f"ffi_unit{suffix}"
            cache = root / "cache"
            cache.mkdir()
            source.write_text(
                "int fastci_ffi_python_unit(int x) { return x * 5 + 2; }\n",
                encoding="utf-8",
            )
            argv = _compile_argv(compiler, source, obj)

            first = self.client.ccache_exec(
                argv, cache_dir=cache, verify_mode=VerifyMode.SAMPLE
            )
            self.assertEqual(first.status, 0, first.error)
            self.assertEqual(first.exit_code, 0, first.error)
            self.assertTrue(first.cacheable)
            self.assertFalse(first.cache_hit)
            self.assertTrue(obj.is_file())
            self.assertGreater(obj.stat().st_size, 0)
            self.assertTrue(first.tool_kind)
            self.assertTrue(first.key_hex)

            obj.unlink()
            second = self.client.ccache_exec(
                argv, cache_dir=cache, verify_mode=VerifyMode.SAMPLE
            )
            self.assertEqual(second.status, 0, second.error)
            self.assertEqual(second.exit_code, 0)
            self.assertTrue(second.cache_hit)
            self.assertTrue(obj.is_file())
            self.assertGreater(obj.stat().st_size, 0)

            summary = self.client.ccache_summary(cache)
            self.assertGreaterEqual(summary.calls, 2)
            self.assertGreaterEqual(summary.hits, 1)
            self.assertGreaterEqual(summary.misses, 1)
            self.assertEqual(summary.failed, 0)

            obj.unlink()
            raw = json.loads(
                self.client.ccache_exec_json(
                    argv, cache_dir=cache, verify_mode=VerifyMode.SAMPLE
                )
            )
            self.assertEqual(raw["status"], 0)
            self.assertTrue(raw["cache_hit"])
            self.assertEqual(raw["exit_code"], 0)
            self.assertTrue(obj.is_file())

    def test_unicode_compile_cache_paths(self) -> None:
        compiler = _find_compiler()
        if compiler is None:
            self.skipTest("no C compiler available for compile cache test")
        compiler_name = os.path.basename(compiler).lower()
        is_cl = compiler_name in ("cl", "cl.exe")
        if sys.platform == "win32" and not is_cl:
            self.skipTest("non-MSVC Windows compilers use ANSI argv and cannot open Unicode paths")
        suffix = ".obj" if is_cl else ".o"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            src_dir = root / "src_測試"
            obj_dir = root / "obj_測試"
            src_dir.mkdir()
            obj_dir.mkdir()
            source = src_dir / "ffi_unicode_測試.c"
            obj = obj_dir / f"ffi_unicode_測試{suffix}"
            cache = root / "cache_測試"
            source.write_text(
                "int fastci_ffi_python_unicode_unit(int x) { return x * 7 + 3; }\n",
                encoding="utf-8",
            )
            if is_cl:
                argv = [compiler, "/nologo", "/c", str(source), f"/Fo{obj}"]
            else:
                argv = [compiler, "-c", str(source), "-o", str(obj)]

            first = self.client.ccache_exec(
                argv, cache_dir=cache, verify_mode=VerifyMode.SAMPLE
            )
            self.assertEqual(first.status, 0, first.error)
            self.assertEqual(first.exit_code, 0, first.error)
            self.assertTrue(first.cacheable)
            self.assertFalse(first.cache_hit)
            self.assertTrue(obj.is_file())
            self.assertGreater(obj.stat().st_size, 0)

            obj.unlink()
            second = self.client.ccache_exec(
                argv, cache_dir=cache, verify_mode=VerifyMode.SAMPLE
            )
            self.assertEqual(second.status, 0, second.error)
            self.assertEqual(second.exit_code, 0, second.error)
            self.assertTrue(second.cache_hit)
            self.assertTrue(obj.is_file())
            self.assertGreater(obj.stat().st_size, 0)

            summary = self.client.ccache_summary(cache)
            self.assertEqual(summary.status, 0)
            self.assertGreaterEqual(summary.calls, 2)
            self.assertGreaterEqual(summary.hits, 1)
            self.assertGreaterEqual(summary.misses, 1)
            self.assertEqual(summary.failed, 0)

    def test_concurrent_calls(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            cache = Path(tmp) / "cache"
            cache.mkdir()

            def worker(_index: int) -> bool:
                for _ in range(3):
                    result = self.client.ccache_exec(_shell_argv(0), cache_dir=cache)
                    if result.status != 0 or result.exit_code != 0:
                        return False
                    summary = self.client.ccache_summary(cache)
                    if summary.status != 0:
                        return False
                return True

            with ThreadPoolExecutor(max_workers=4) as pool:
                results = list(pool.map(worker, range(4)))
            self.assertTrue(all(results))
            summary = self.client.ccache_summary(cache)
            self.assertGreaterEqual(summary.calls, 12)
            self.assertEqual(summary.status, 0)

    def test_module_level_api(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            result = fastci_ffi.ccache_exec(_shell_argv(0), cache_dir=tmp)
            self.assertEqual(result.status, 0)
            summary = fastci_ffi.ccache_summary(tmp)
            self.assertGreaterEqual(summary.calls, 1)
            self.assertEqual(fastci_ffi.default_cache_dir(), self.client.default_cache_dir())


if __name__ == "__main__":
    unittest.main()
