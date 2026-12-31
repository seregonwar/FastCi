//! Safe Rust bindings for the FastCi compiler-cache C ABI.
//!
//! Build the shared library with `-DFASTCI_BUILD_FFI=ON` and point the build
//! at its directory with `FASTCI_FFI_LIB_DIR` (for example
//! `FASTCI_FFI_LIB_DIR=$PWD/build cargo test`). At runtime the OS loader must
//! find `libfastci_ffi.so` / `fastci_ffi.dll` / `libfastci_ffi.dylib`; tests
//! add an rpath on Unix, while Windows needs the DLL directory on `PATH`.
//!
//! ```no_run
//! use fastci_ffi::{ExecOptions, FastCi};
//!
//! let fastci = FastCi::new().expect("FastCi FFI ABI");
//! let mut opts = ExecOptions::default();
//! opts.cache_dir = Some("target/fastci-cache".into());
//! let result = fastci
//!     .exec(&["cc", "-c", "hello.c", "-o", "hello.o"], &opts)
//!     .expect("compile");
//! println!("hit={} exit={}", result.cache_hit, result.exit_code);
//! ```

#![forbid(unsafe_op_in_unsafe_fn)]

use std::ffi::{CStr, CString, OsStr};
use std::fmt;
use std::os::raw::{c_char, c_int};
use std::path::{Path, PathBuf};

/// C ABI version implemented by this crate.
pub const ABI_VERSION: u32 = 1;
/// Hard upper bound accepted for `argv` length by the C ABI.
pub const MAX_ARGC: usize = 65536;

#[repr(C)]
struct RawOptions {
    struct_size: u32,
    cache_dir: *const c_char,
    remote_url: *const c_char,
    remote_token: *const c_char,
    remote_sign_key: *const c_char,
    remote_read_only: i32,
    verify_mode: i32,
    verbose: i32,
    disabled: i32,
}

#[repr(C)]
struct RawResult {
    status: i32,
    exit_code: i32,
    cache_hit: u8,
    remote_hit: u8,
    distributed: u8,
    cacheable: u8,
    _reserved: u32,
    headers_hashed: u64,
    total_ns: u64,
    scan_ns: u64,
    exec_ns: u64,
    tool_kind: [c_char; 24],
    key_hex: [c_char; 65],
    reason: [c_char; 64],
    error: [c_char; 512],
    status_text: [c_char; 32],
}

#[repr(C)]
struct RawReasonCount {
    reason: [c_char; 64],
    count: u64,
}

#[repr(C)]
struct RawSummary {
    status: i32,
    reason_count: u32,
    calls: u64,
    hits: u64,
    remote_hits: u64,
    misses: u64,
    uncacheable: u64,
    failed: u64,
    miss_exec_ns: u64,
    hit_total_ns: u64,
    direct_exec_ns: u64,
    status_text: [c_char; 32],
    error: [c_char; 512],
    top_reasons: [RawReasonCount; 8],
}

extern "C" {
    fn fastci_ffi_abi_version() -> u32;
    fn fastci_ffi_version() -> *const c_char;
    fn fastci_ffi_default_cache_dir() -> *const c_char;
    fn fastci_ffi_status_str(status: c_int) -> *const c_char;
    fn fastci_ffi_ccache_opts_init(opts: *mut RawOptions);
    fn fastci_ffi_ccache_exec_ex(
        opts: *const RawOptions,
        argc: c_int,
        argv: *const *const c_char,
        result: *mut RawResult,
    ) -> c_int;
    fn fastci_ffi_ccache_summary_ex(
        cache_dir: *const c_char,
        result: *mut RawSummary,
    ) -> c_int;
}

/// Stat-cache verification policy for cache inputs.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum VerifyMode {
    /// Keep `FASTCI_VERIFY_INPUTS` / FastCi's default.
    Default,
    /// Metadata-only verification.
    Fast,
    /// Metadata plus sampled MAC verification.
    Sample,
    /// Full BLAKE3 verification.
    Strict,
}

impl Default for VerifyMode {
    fn default() -> Self {
        Self::Default
    }
}

impl VerifyMode {
    fn as_i32(self) -> i32 {
        match self {
            Self::Default => -1,
            Self::Fast => 0,
            Self::Sample => 1,
            Self::Strict => 2,
        }
    }
}

/// Options for [`FastCi::exec`].
#[derive(Debug, Clone, Default)]
pub struct ExecOptions {
    /// Cache directory (defaults to `FASTCI_CACHE_DIR` / `.fastci/cache`).
    pub cache_dir: Option<PathBuf>,
    /// Remote CAS URL.
    pub remote_url: Option<String>,
    /// Remote CAS bearer token.
    pub remote_token: Option<String>,
    /// Remote CAS HMAC signing key.
    pub remote_sign_key: Option<String>,
    /// Open remote CAS read-only.
    pub remote_read_only: bool,
    /// Stat-cache verification policy.
    pub verify_mode: VerifyMode,
    /// Verbose compiler-cache logging.
    pub verbose: bool,
    /// Bypass the cache and run the command directly.
    pub disabled: bool,
}

/// Errors returned by this crate.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Error {
    /// A local argument was rejected before crossing the C ABI.
    InvalidArgument(String),
    /// The loaded shared library implements a different C ABI version.
    IncompatibleAbi {
        /// ABI version reported by the library.
        found: u32,
        /// ABI version required by this crate.
        expected: u32,
    },
    /// The C ABI returned a non-OK status.
    Status {
        /// FastCi status code.
        status: i32,
        /// Human-readable status text.
        status_text: String,
        /// Detailed error message.
        message: String,
    },
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::InvalidArgument(message) => write!(f, "invalid argument: {message}"),
            Self::IncompatibleAbi { found, expected } => write!(
                f,
                "incompatible FastCi FFI ABI: library reports {found}, expected {expected}"
            ),
            Self::Status {
                status,
                status_text,
                message,
            } => write!(f, "FastCi error {status} ({status_text}): {message}"),
        }
    }
}

impl std::error::Error for Error {}

/// Result of one compiler-cache invocation.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ExecResult {
    /// FastCi status code (0 = OK).
    pub status: i32,
    /// Human-readable status text.
    pub status_text: String,
    /// Error message (empty on success).
    pub error: String,
    /// The cache restored the output.
    pub cache_hit: bool,
    /// The output was restored from the remote CAS.
    pub remote_hit: bool,
    /// The invocation ran through distributed compilation.
    pub distributed: bool,
    /// The invocation was cacheable.
    pub cacheable: bool,
    /// Compiler exit code (valid when `status == 0`).
    pub exit_code: i32,
    /// Total wall time in nanoseconds.
    pub total_ns: u64,
    /// Input scan time in nanoseconds.
    pub scan_ns: u64,
    /// Compiler execution time in nanoseconds.
    pub exec_ns: u64,
    /// Number of headers hashed for the cache key.
    pub headers_hashed: u64,
    /// Detected tool kind (`gcc`, `rustc`, `direct`, ...).
    pub tool_kind: String,
    /// Cache key in hex (when cacheable).
    pub key_hex: String,
    /// Why the call ran uncached (empty when cacheable).
    pub reason: String,
}

/// One aggregated uncacheable reason counter.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ReasonCount {
    /// Reason string recorded in `stats.log`.
    pub reason: String,
    /// Number of invocations with this reason.
    pub count: u64,
}

/// Aggregated counters from `<cache_dir>/stats.log`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Summary {
    /// FastCi status code (0 = OK).
    pub status: i32,
    /// Human-readable status text.
    pub status_text: String,
    /// Error message (empty on success).
    pub error: String,
    /// Total recorded invocations.
    pub calls: u64,
    /// Local cache hits.
    pub hits: u64,
    /// Remote cache hits.
    pub remote_hits: u64,
    /// Cache misses.
    pub misses: u64,
    /// Calls that could not be cached.
    pub uncacheable: u64,
    /// Calls where the compiler exited non-zero.
    pub failed: u64,
    /// Compiler time spent on misses in nanoseconds.
    pub miss_exec_ns: u64,
    /// Wall time of hits in nanoseconds.
    pub hit_total_ns: u64,
    /// Compiler time spent on uncacheable calls in nanoseconds.
    pub direct_exec_ns: u64,
    /// Top uncacheable reasons, at most 8.
    pub top_reasons: Vec<ReasonCount>,
}

fn c_ptr_to_string(ptr: *const c_char) -> String {
    if ptr.is_null() {
        return String::new();
    }
    let bytes = unsafe { CStr::from_ptr(ptr) }.to_bytes();
    String::from_utf8_lossy(bytes).into_owned()
}

fn c_array_to_string(array: &[c_char]) -> String {
    let bytes = unsafe {
        std::slice::from_raw_parts(array.as_ptr() as *const u8, array.len())
    };
    let end = bytes.iter().position(|&byte| byte == 0).unwrap_or(bytes.len());
    String::from_utf8_lossy(&bytes[..end]).into_owned()
}

fn os_to_cstring(value: &OsStr, what: &str) -> Result<CString, Error> {
    #[cfg(unix)]
    let bytes = {
        use std::os::unix::ffi::OsStrExt;
        value.as_bytes().to_vec()
    };
    #[cfg(windows)]
    let bytes = match value.to_str() {
        Some(text) => text.as_bytes().to_vec(),
        None => {
            return Err(Error::InvalidArgument(format!(
                "{what} is not valid UTF-8"
            )))
        }
    };
    #[cfg(not(any(unix, windows)))]
    let bytes = value.to_string_lossy().into_owned().into_bytes();
    CString::new(bytes).map_err(|_| {
        Error::InvalidArgument(format!("{what} contains a NUL byte"))
    })
}

fn status_error(status: i32, status_text: String, message: String) -> Error {
    Error::Status {
        status,
        status_text,
        message: if message.is_empty() {
            "FastCi operation failed".to_string()
        } else {
            message
        },
    }
}

/// FastCi FFI version string reported by the loaded library.
pub fn version() -> String {
    c_ptr_to_string(unsafe { fastci_ffi_version() })
}

/// Default cache directory selected by FastCi's environment/CWD.
pub fn default_cache_dir() -> String {
    c_ptr_to_string(unsafe { fastci_ffi_default_cache_dir() })
}

/// Human-readable text for a FastCi status code.
pub fn status_str(status: i32) -> String {
    c_ptr_to_string(unsafe { fastci_ffi_status_str(status as c_int) })
}

/// A handle to the loaded FastCi FFI library.
///
/// The handle is stateless and may be shared across threads.
#[derive(Debug, Clone, Copy)]
pub struct FastCi {
    _private: (),
}

impl FastCi {
    /// Verify the loaded library implements [`ABI_VERSION`].
    pub fn new() -> Result<Self, Error> {
        let found = unsafe { fastci_ffi_abi_version() };
        if found != ABI_VERSION {
            return Err(Error::IncompatibleAbi {
                found,
                expected: ABI_VERSION,
            });
        }
        Ok(Self { _private: () })
    }

    /// ABI version reported by the library.
    pub fn abi_version(&self) -> u32 {
        unsafe { fastci_ffi_abi_version() }
    }

    /// FastCi version string reported by the library.
    pub fn version(&self) -> String {
        version()
    }

    /// Default cache directory selected by FastCi's environment/CWD.
    pub fn default_cache_dir(&self) -> String {
        default_cache_dir()
    }

    /// Human-readable text for a FastCi status code.
    pub fn status_str(&self, status: i32) -> String {
        status_str(status)
    }

    /// Run `argv` through FastCi's compiler cache.
    ///
    /// A non-zero compiler exit code is a successful call (`Ok` with
    /// `exit_code` set). A non-OK FastCi status is returned as
    /// [`Error::Status`].
    pub fn exec<S: AsRef<OsStr>>(
        &self,
        argv: &[S],
        options: &ExecOptions,
    ) -> Result<ExecResult, Error> {
        if argv.is_empty() {
            return Err(Error::InvalidArgument("argv must not be empty".into()));
        }
        if argv.len() > MAX_ARGC {
            return Err(Error::InvalidArgument(format!(
                "argv has too many arguments (max {MAX_ARGC})"
            )));
        }
        let cstrings = argv
            .iter()
            .enumerate()
            .map(|(index, arg)| {
                os_to_cstring(arg.as_ref(), &format!("argv[{index}]"))
            })
            .collect::<Result<Vec<_>, _>>()?;
        let cache_dir = options
            .cache_dir
            .as_deref()
            .map(|path| os_to_cstring(path.as_os_str(), "cache_dir"))
            .transpose()?;
        let remote_url = options
            .remote_url
            .as_deref()
            .map(|text| os_to_cstring(OsStr::new(text), "remote_url"))
            .transpose()?;
        let remote_token = options
            .remote_token
            .as_deref()
            .map(|text| os_to_cstring(OsStr::new(text), "remote_token"))
            .transpose()?;
        let remote_sign_key = options
            .remote_sign_key
            .as_deref()
            .map(|text| os_to_cstring(OsStr::new(text), "remote_sign_key"))
            .transpose()?;

        let mut raw_opts: RawOptions = unsafe { std::mem::zeroed() };
        unsafe { fastci_ffi_ccache_opts_init(&mut raw_opts) };
        raw_opts.cache_dir = cache_dir.as_ref().map_or(std::ptr::null(), |s| s.as_ptr());
        raw_opts.remote_url = remote_url.as_ref().map_or(std::ptr::null(), |s| s.as_ptr());
        raw_opts.remote_token = remote_token.as_ref().map_or(std::ptr::null(), |s| s.as_ptr());
        raw_opts.remote_sign_key = remote_sign_key
            .as_ref()
            .map_or(std::ptr::null(), |s| s.as_ptr());
        raw_opts.remote_read_only = if options.remote_read_only { 1 } else { 0 };
        raw_opts.verify_mode = options.verify_mode.as_i32();
        raw_opts.verbose = if options.verbose { 1 } else { 0 };
        raw_opts.disabled = if options.disabled { 1 } else { 0 };

        let mut argv_ptrs: Vec<*const c_char> = cstrings.iter().map(|s| s.as_ptr()).collect();
        argv_ptrs.push(std::ptr::null());
        let mut raw_result: RawResult = unsafe { std::mem::zeroed() };
        let rc = unsafe {
            fastci_ffi_ccache_exec_ex(
                &raw_opts,
                cstrings.len() as c_int,
                argv_ptrs.as_ptr(),
                &mut raw_result,
            )
        };

        let status = raw_result.status;
        let status_text = c_array_to_string(&raw_result.status_text);
        let error = c_array_to_string(&raw_result.error);
        if rc != status {
            return Err(status_error(
                status,
                status_text,
                format!("FFI status mismatch: return {rc}, struct {status}"),
            ));
        }
        if status != 0 {
            return Err(status_error(
                status,
                status_text,
                if error.is_empty() {
                    "FastCi operation failed".to_string()
                } else {
                    error
                },
            ));
        }
        Ok(ExecResult {
            status,
            status_text,
            error,
            cache_hit: raw_result.cache_hit != 0,
            remote_hit: raw_result.remote_hit != 0,
            distributed: raw_result.distributed != 0,
            cacheable: raw_result.cacheable != 0,
            exit_code: raw_result.exit_code,
            total_ns: raw_result.total_ns,
            scan_ns: raw_result.scan_ns,
            exec_ns: raw_result.exec_ns,
            headers_hashed: raw_result.headers_hashed,
            tool_kind: c_array_to_string(&raw_result.tool_kind),
            key_hex: c_array_to_string(&raw_result.key_hex),
            reason: c_array_to_string(&raw_result.reason),
        })
    }

    /// Read aggregated cache statistics for `cache_dir` (`None` = default).
    pub fn summary(&self, cache_dir: Option<&Path>) -> Result<Summary, Error> {
        let dir = cache_dir
            .map(|path| os_to_cstring(path.as_os_str(), "cache_dir"))
            .transpose()?;
        let mut raw: RawSummary = unsafe { std::mem::zeroed() };
        let rc = unsafe {
            fastci_ffi_ccache_summary_ex(
                dir.as_ref().map_or(std::ptr::null(), |s| s.as_ptr()),
                &mut raw,
            )
        };
        let status = raw.status;
        let status_text = c_array_to_string(&raw.status_text);
        let error = c_array_to_string(&raw.error);
        if rc != status {
            return Err(status_error(
                status,
                status_text,
                format!("FFI status mismatch: return {rc}, struct {status}"),
            ));
        }
        if status != 0 {
            return Err(status_error(
                status,
                status_text,
                if error.is_empty() {
                    "FastCi operation failed".to_string()
                } else {
                    error
                },
            ));
        }
        let count = usize::min(raw.reason_count as usize, 8);
        let mut top_reasons = Vec::with_capacity(count);
        for index in 0..count {
            top_reasons.push(ReasonCount {
                reason: c_array_to_string(&raw.top_reasons[index].reason),
                count: raw.top_reasons[index].count,
            });
        }
        Ok(Summary {
            status,
            status_text,
            error,
            calls: raw.calls,
            hits: raw.hits,
            remote_hits: raw.remote_hits,
            misses: raw.misses,
            uncacheable: raw.uncacheable,
            failed: raw.failed,
            miss_exec_ns: raw.miss_exec_ns,
            hit_total_ns: raw.hit_total_ns,
            direct_exec_ns: raw.direct_exec_ns,
            top_reasons,
        })
    }
}

#[cfg(test)]
mod layout_tests {
    use super::*;
    use std::mem::size_of;

    #[test]
    fn abi_v1_64bit_struct_sizes() {
        if size_of::<usize>() != 8 {
            return;
        }
        assert_eq!(size_of::<RawOptions>(), 56);
        assert_eq!(size_of::<RawResult>(), 752);
        assert_eq!(size_of::<RawReasonCount>(), 72);
        assert_eq!(size_of::<RawSummary>(), 1200);
    }
}
