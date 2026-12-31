use std::path::{Path, PathBuf};
use std::sync::Arc;
use std::thread;
use std::time::{SystemTime, UNIX_EPOCH};

use fastci_ffi::{
    default_cache_dir, status_str, version, Error, ExecOptions, FastCi, VerifyMode,
};

struct TempDir {
    path: PathBuf,
}

impl TempDir {
    fn new(label: &str) -> Self {
        let stamp = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map(|duration| duration.as_nanos())
            .unwrap_or(0);
        let mut path = std::env::temp_dir();
        path.push(format!(
            "fastci_ffi_rust_{label}_{}_{}",
            std::process::id(),
            stamp
        ));
        std::fs::create_dir_all(&path).expect("create temp dir");
        Self { path }
    }

    fn path(&self) -> &Path {
        &self.path
    }
}

impl Drop for TempDir {
    fn drop(&mut self) {
        let _ = std::fs::remove_dir_all(&self.path);
    }
}

fn shell_argv(exit_code: i32) -> Vec<String> {
    #[cfg(windows)]
    {
        let shell = std::env::var("COMSPEC").unwrap_or_else(|_| "cmd.exe".to_string());
        vec![shell, "/C".to_string(), format!("exit {exit_code}")]
    }
    #[cfg(not(windows))]
    {
        vec![
            "/bin/sh".to_string(),
            "-c".to_string(),
            format!("exit {exit_code}"),
        ]
    }
}

fn find_compiler() -> Option<String> {
    if let Ok(configured) = std::env::var("FASTCI_TEST_CC") {
        if !configured.is_empty() {
            return Some(configured);
        }
    }
    let paths = std::env::var_os("PATH")?;
    #[cfg(windows)]
    let names = ["cl.exe", "cl", "cc", "gcc", "clang"];
    #[cfg(not(windows))]
    let names = ["cc", "gcc", "clang"];
    for dir in std::env::split_paths(&paths) {
        for name in names {
            let candidate = dir.join(name);
            if candidate.is_file() {
                return Some(candidate.to_string_lossy().into_owned());
            }
        }
    }
    None
}

fn is_msvc(compiler: &str) -> bool {
    let name = Path::new(compiler)
        .file_name()
        .and_then(|value| value.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();
    name == "cl" || name == "cl.exe"
}

#[test]
fn metadata_reports_abi_and_status_text() {
    let fastci = FastCi::new().expect("ABI");
    assert_eq!(fastci.abi_version(), 1);
    assert!(!fastci.version().is_empty());
    assert_eq!(fastci.version(), version());
    assert!(!fastci.default_cache_dir().is_empty());
    assert_eq!(fastci.default_cache_dir(), default_cache_dir());
    assert_eq!(fastci.status_str(0), "ok");
    assert_eq!(fastci.status_str(-3), "invalid argument");
    assert_eq!(fastci.status_str(777), "unknown error");
    assert_eq!(status_str(-777), "unknown error");
}

#[test]
fn rejects_invalid_arguments() {
    let fastci = FastCi::new().expect("ABI");
    let opts = ExecOptions::default();
    let empty: [&str; 0] = [];
    assert!(matches!(
        fastci.exec(&empty, &opts),
        Err(Error::InvalidArgument(_))
    ));
    assert!(matches!(
        fastci.exec(&["cc\0bad"], &opts),
        Err(Error::InvalidArgument(_))
    ));
    let mut opts = ExecOptions::default();
    opts.cache_dir = Some(PathBuf::from("bad\0cache"));
    assert!(matches!(
        fastci.exec(&["true"], &opts),
        Err(Error::InvalidArgument(_))
    ));
}

#[test]
fn direct_exec_and_summary() {
    let fastci = FastCi::new().expect("ABI");
    let temp = TempDir::new("direct");
    let cache = temp.path().join("cache");
    let mut opts = ExecOptions::default();
    opts.cache_dir = Some(cache.clone());
    opts.verify_mode = VerifyMode::Strict;

    let result = fastci.exec(&shell_argv(0), &opts).expect("exec");
    assert_eq!(result.status, 0);
    assert_eq!(result.status_text, "ok");
    assert_eq!(result.exit_code, 0);
    assert!(!result.cacheable);
    assert!(!result.cache_hit);
    assert!(!result.remote_hit);
    assert_eq!(result.error, "");
    assert!(!result.tool_kind.is_empty());
    assert!(!result.reason.is_empty());
    assert!(result.total_ns > 0);

    let failed = fastci.exec(&shell_argv(7), &opts).expect("exec exit 7");
    assert_eq!(failed.status, 0);
    assert_eq!(failed.exit_code, 7);

    let mut disabled_opts = opts.clone();
    disabled_opts.disabled = true;
    let disabled = fastci
        .exec(&shell_argv(0), &disabled_opts)
        .expect("disabled exec");
    assert_eq!(disabled.status, 0);
    assert!(!disabled.cacheable);
    assert!(disabled.reason.contains("disabled"));

    let summary = fastci.summary(Some(&cache)).expect("summary");
    assert_eq!(summary.status, 0);
    assert!(summary.calls >= 3);
    assert!(summary.uncacheable >= 2);
    assert!(summary.failed >= 1);
    assert!(!summary.top_reasons.is_empty());
    assert!(summary.top_reasons.iter().all(|item| item.count >= 1));

    let missing = fastci
        .summary(Some(&temp.path().join("missing-cache")))
        .expect("empty summary");
    assert_eq!(missing.calls, 0);
    assert!(missing.top_reasons.is_empty());
}

#[test]
fn compile_miss_then_hit() {
    let Some(compiler) = find_compiler() else {
        eprintln!("skipping compile test: no C compiler found");
        return;
    };
    let fastci = FastCi::new().expect("ABI");
    let temp = TempDir::new("compile");
    let cache = temp.path().join("cache");
    std::fs::create_dir_all(&cache).expect("cache dir");
    let source = temp.path().join("unit.c");
    std::fs::write(&source, "int fastci_ffi_rust_unit(int x) { return x * 7 + 3; }\n")
        .expect("write source");
    let (output, argv) = if is_msvc(&compiler) {
        let output = temp.path().join("unit.obj");
        let argv = vec![
            compiler.clone(),
            "/nologo".to_string(),
            "/c".to_string(),
            source.to_string_lossy().into_owned(),
            format!("/Fo{}", output.to_string_lossy()),
        ];
        (output, argv)
    } else {
        let output = temp.path().join("unit.o");
        let argv = vec![
            compiler,
            "-c".to_string(),
            source.to_string_lossy().into_owned(),
            "-o".to_string(),
            output.to_string_lossy().into_owned(),
        ];
        (output, argv)
    };

    let mut opts = ExecOptions::default();
    opts.cache_dir = Some(cache.clone());
    opts.verify_mode = VerifyMode::Sample;
    let first = fastci.exec(&argv, &opts).expect("first compile");
    assert_eq!(first.status, 0, "{}", first.error);
    assert_eq!(first.exit_code, 0, "{}", first.error);
    assert!(first.cacheable);
    assert!(!first.cache_hit);
    assert!(output.is_file());
    assert!(std::fs::metadata(&output).map(|m| m.len()).unwrap_or(0) > 0);

    std::fs::remove_file(&output).expect("remove output");
    let second = fastci.exec(&argv, &opts).expect("second compile");
    assert_eq!(second.status, 0, "{}", second.error);
    assert_eq!(second.exit_code, 0);
    assert!(second.cache_hit);
    assert!(output.is_file());

    let summary = fastci.summary(Some(&cache)).expect("summary");
    assert!(summary.calls >= 2);
    assert!(summary.hits >= 1);
    assert!(summary.misses >= 1);
    assert_eq!(summary.failed, 0);
}

#[test]
fn concurrent_calls_are_safe() {
    let fastci = Arc::new(FastCi::new().expect("ABI"));
    let temp = TempDir::new("threads");
    let cache = Arc::new(temp.path().join("cache"));
    std::fs::create_dir_all(cache.as_ref()).expect("cache dir");

    let mut handles = Vec::new();
    for _ in 0..4 {
        let client = Arc::clone(&fastci);
        let cache = Arc::clone(&cache);
        handles.push(thread::spawn(move || {
            for _ in 0..3 {
                let mut opts = ExecOptions::default();
                opts.cache_dir = Some(cache.as_ref().clone());
                let result = client
                    .exec(&shell_argv(0), &opts)
                    .expect("threaded exec");
                if result.status != 0 || result.exit_code != 0 {
                    return false;
                }
                let summary = client.summary(Some(cache.as_ref())).expect("threaded summary");
                if summary.status != 0 {
                    return false;
                }
            }
            true
        }));
    }
    for handle in handles {
        assert!(handle.join().expect("join thread"));
    }
    let summary = fastci.summary(Some(cache.as_ref())).expect("summary");
    assert!(summary.calls >= 12);
}

#[test]
fn unicode_cache_dir_and_compile_paths() {
    let fastci = FastCi::new().expect("ABI");
    // TempDir itself is created by the host (Rust) with non-ASCII characters,
    // exercising both host-created and FastCi-created Unicode directories.
    let temp = TempDir::new("unicode_測試_😀");
    let cache = temp.path().join("nested_測試").join("cache_測試");
    let mut opts = ExecOptions::default();
    opts.cache_dir = Some(cache.clone());
    let first = fastci.exec(&shell_argv(0), &opts).expect("unicode exec");
    assert_eq!(first.status, 0, "{}", first.error);
    assert_eq!(first.exit_code, 0, "{}", first.error);
    assert!(cache.join("stats.log").is_file());
    let second = fastci.exec(&shell_argv(0), &opts).expect("unicode exec 2");
    assert_eq!(second.status, 0, "{}", second.error);
    let summary = fastci
        .summary(Some(&cache))
        .expect("unicode summary");
    assert_eq!(summary.status, 0);
    assert!(summary.calls >= 2);

    let Some(compiler) = find_compiler() else {
        return;
    };
    if cfg!(windows) && !is_msvc(&compiler) {
        // MinGW/ANSI-argv compilers cannot open Unicode argv paths.
        return;
    }
    let src_dir = temp.path().join("src_測試");
    let obj_dir = temp.path().join("obj_測試");
    std::fs::create_dir_all(&src_dir).expect("unicode src dir");
    std::fs::create_dir_all(&obj_dir).expect("unicode obj dir");
    let source = src_dir.join("unit_測試.c");
    std::fs::write(
        &source,
        "int fastci_ffi_rust_unicode_unit(int x) { return x * 11 + 5; }\n",
    )
    .expect("write unicode source");
    let output = if is_msvc(&compiler) {
        obj_dir.join("unit_測試.obj")
    } else {
        obj_dir.join("unit_測試.o")
    };
    let argv = if is_msvc(&compiler) {
        vec![
            compiler.clone(),
            "/nologo".to_string(),
            "/c".to_string(),
            source.to_string_lossy().into_owned(),
            format!("/Fo{}", output.to_string_lossy()),
        ]
    } else {
        vec![
            compiler,
            "-c".to_string(),
            source.to_string_lossy().into_owned(),
            "-o".to_string(),
            output.to_string_lossy().into_owned(),
        ]
    };
    let mut compile_opts = ExecOptions::default();
    compile_opts.cache_dir = Some(cache.clone());
    compile_opts.verify_mode = VerifyMode::Sample;
    let miss = fastci
        .exec(&argv, &compile_opts)
        .expect("unicode compile miss");
    assert_eq!(miss.status, 0, "{}", miss.error);
    assert_eq!(miss.exit_code, 0, "{}", miss.error);
    assert!(miss.cacheable);
    assert!(!miss.cache_hit);
    assert!(output.is_file());
    std::fs::remove_file(&output).expect("remove unicode output");
    let hit = fastci
        .exec(&argv, &compile_opts)
        .expect("unicode compile hit");
    assert_eq!(hit.status, 0, "{}", hit.error);
    assert_eq!(hit.exit_code, 0, "{}", hit.error);
    assert!(hit.cache_hit);
    assert!(output.is_file());
}
