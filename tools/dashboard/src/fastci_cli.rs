//! Thin integration with the FastCi CLI for one-click project setup.
//!
//! The dashboard does not reimplement workspace detection: it runs the
//! existing `fastci init` command in the selected clone and reloads the
//! pipeline graph from the generated `fastci.json`.

use std::ffi::{OsStr, OsString};
use std::io::Read;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::time::{Duration, Instant};

const INIT_TIMEOUT: Duration = Duration::from_secs(60);

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ProcessOutput {
    pub success: bool,
    pub code: Option<i32>,
    pub stdout: String,
    pub stderr: String,
}

/// Finds the FastCi CLI: `FASTCI_BIN`, then binaries shipped next to the
/// dashboard, common install locations, local build output, and finally PATH.
pub fn resolve_program() -> OsString {
    if let Some(value) = std::env::var_os("FASTCI_BIN") {
        if !value.is_empty() {
            return value;
        }
    }
    let exe_name = if cfg!(windows) {
        "fastci.exe"
    } else {
        "fastci"
    };
    let mut candidates: Vec<PathBuf> = Vec::new();
    if let Ok(current) = std::env::current_exe() {
        if let Some(dir) = current.parent() {
            candidates.push(dir.join(exe_name));
        }
    }
    #[cfg(windows)]
    if let Some(local) = std::env::var_os("LOCALAPPDATA") {
        if !local.is_empty() {
            candidates.push(
                PathBuf::from(local)
                    .join("FastCi")
                    .join("bin")
                    .join("fastci.exe"),
            );
        }
    }
    if let Some(home) = std::env::var_os("HOME").or_else(|| std::env::var_os("USERPROFILE")) {
        if !home.is_empty() {
            candidates.push(
                PathBuf::from(home)
                    .join(".local")
                    .join("bin")
                    .join("fastci"),
            );
        }
    }
    candidates.push(PathBuf::from("build-native").join(exe_name));
    for candidate in candidates {
        if candidate.is_file() {
            return candidate.into_os_string();
        }
    }
    OsString::from("fastci")
}

fn read_stream<R: Read + Send + 'static>(mut stream: R) -> std::sync::mpsc::Receiver<Vec<u8>> {
    let (tx, rx) = std::sync::mpsc::channel();
    std::thread::spawn(move || {
        let mut buffer = Vec::new();
        let _ = stream.read_to_end(&mut buffer);
        let _ = tx.send(buffer);
    });
    rx
}

/// Runs a process with captured output and an absolute deadline.
pub fn run_process(
    program: &OsStr,
    args: &[&str],
    cwd: &Path,
    timeout: Duration,
) -> Result<ProcessOutput, String> {
    let mut command = Command::new(program);
    command
        .args(args)
        .current_dir(cwd)
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped());
    #[cfg(target_os = "windows")]
    {
        use std::os::windows::process::CommandExt;
        const CREATE_NO_WINDOW: u32 = 0x0800_0000;
        command.creation_flags(CREATE_NO_WINDOW);
    }
    let mut child = command.spawn().map_err(|error| {
        if error.kind() == std::io::ErrorKind::NotFound {
            format!(
                "FastCi CLI not found ({}). Install FastCi or set FASTCI_BIN.",
                Path::new(program).display()
            )
        } else {
            format!(
                "could not start FastCi CLI ({}): {error}",
                Path::new(program).display()
            )
        }
    })?;
    let stdout = read_stream(
        child
            .stdout
            .take()
            .ok_or_else(|| "could not read FastCi CLI output".to_owned())?,
    );
    let stderr = read_stream(
        child
            .stderr
            .take()
            .ok_or_else(|| "could not read FastCi CLI errors".to_owned())?,
    );
    let deadline = Instant::now() + timeout;
    let mut status = None;
    let mut timed_out = false;
    loop {
        match child.try_wait() {
            Ok(Some(finished)) => {
                status = Some(finished);
                break;
            }
            Ok(None) => {
                if Instant::now() >= deadline {
                    timed_out = true;
                    let _ = child.kill();
                    let _ = child.wait();
                    break;
                }
                std::thread::sleep(Duration::from_millis(15));
            }
            Err(error) => {
                let _ = child.kill();
                let _ = child.wait();
                return Err(format!("could not wait for FastCi CLI: {error}"));
            }
        }
    }
    if timed_out {
        return Err(format!(
            "fastci init timed out after {} seconds.",
            timeout.as_secs()
        ));
    }
    let remaining = deadline
        .saturating_duration_since(Instant::now())
        .max(Duration::from_millis(100));
    let stdout = stdout
        .recv_timeout(remaining)
        .map(|bytes| String::from_utf8_lossy(&bytes).into_owned())
        .unwrap_or_default();
    let stderr = stderr
        .recv_timeout(Duration::from_millis(200))
        .map(|bytes| String::from_utf8_lossy(&bytes).into_owned())
        .unwrap_or_default();
    let status = status.expect("status is set unless timed out");
    Ok(ProcessOutput {
        success: status.success(),
        code: status.code(),
        stdout,
        stderr,
    })
}

/// Runs `fastci init` in `project_dir` (which generates `fastci.json` there)
/// and returns the CLI's report text on success.
pub fn run_init(project_dir: &Path) -> Result<String, String> {
    if !project_dir.is_dir() {
        return Err(format!(
            "project folder {} is not available.",
            project_dir.display()
        ));
    }
    if project_dir.join("fastci.json").exists() {
        return Err("fastci.json already exists in this project.".to_owned());
    }
    let program = resolve_program();
    let output = run_process(&program, &["init"], project_dir, INIT_TIMEOUT)?;
    if !output.success {
        let stderr = output.stderr.trim();
        let stdout = output.stdout.trim();
        let message = if !stderr.is_empty() {
            stderr.to_owned()
        } else if !stdout.is_empty() {
            stdout.to_owned()
        } else {
            format!(
                "fastci init exited with code {}.",
                output.code.unwrap_or(-1)
            )
        };
        return Err(message);
    }
    if !project_dir.join("fastci.json").is_file() {
        return Err("fastci init finished but fastci.json was not created.".to_owned());
    }
    let report = output.stdout.trim();
    Ok(if report.is_empty() {
        "Generated fastci.json.".to_owned()
    } else {
        report.to_owned()
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[cfg(windows)]
    fn shell(command: &str) -> (&'static str, Vec<String>) {
        ("cmd", vec!["/C".to_owned(), command.to_owned()])
    }

    #[cfg(not(windows))]
    fn shell(command: &str) -> (&'static str, Vec<String>) {
        ("sh", vec!["-c".to_owned(), command.to_owned()])
    }

    fn run_shell(command: &str, timeout: Duration) -> Result<ProcessOutput, String> {
        let (program, args) = shell(command);
        let args: Vec<&str> = args.iter().map(String::as_str).collect();
        run_process(OsStr::new(program), &args, &std::env::temp_dir(), timeout)
    }

    #[test]
    fn process_runner_captures_success_failure_and_timeout() {
        let ok = run_shell("echo fastci-ok", Duration::from_secs(5)).unwrap();
        assert!(ok.success);
        assert!(ok.stdout.to_ascii_lowercase().contains("fastci-ok"));
        assert_eq!(ok.code, Some(0));

        #[cfg(windows)]
        let fail = run_shell("echo bad 1>&2 & exit /B 3", Duration::from_secs(5)).unwrap();
        #[cfg(not(windows))]
        let fail = run_shell("echo bad 1>&2; exit 3", Duration::from_secs(5)).unwrap();
        assert!(!fail.success);
        assert_eq!(fail.code, Some(3));
        assert!(fail.stderr.contains("bad"));

        #[cfg(windows)]
        let started = Instant::now();
        #[cfg(windows)]
        let slow = run_shell("ping -n 6 127.0.0.1 > nul", Duration::from_millis(150));
        #[cfg(not(windows))]
        let started = Instant::now();
        #[cfg(not(windows))]
        let slow = run_shell("sleep 5", Duration::from_millis(150));
        assert!(slow.unwrap_err().contains("timed out"));
        assert!(started.elapsed() < Duration::from_secs(3));

        let missing = run_process(
            OsStr::new("definitely-not-a-real-fastci-binary-xyz"),
            &["init"],
            &std::env::temp_dir(),
            Duration::from_secs(1),
        )
        .unwrap_err();
        assert!(missing.contains("FastCi CLI not found"));
    }

    #[test]
    fn run_init_rejects_missing_folders_and_existing_manifests() {
        assert!(run_init(Path::new("definitely/not/a/real/folder")).is_err());
        let unique = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let dir =
            std::env::temp_dir().join(format!("fastci-cli-test-{}-{unique}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("fastci.json"), "{}").unwrap();
        let error = run_init(&dir).unwrap_err();
        assert!(error.contains("already exists"));
        let _ = std::fs::remove_dir_all(&dir);
    }
}
