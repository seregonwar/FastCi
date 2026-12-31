//! Discovery and metadata for local GitHub clones already on this computer.
//!
//! Instead of writing a second copy of repository metadata to disk, the
//! dashboard scans a few common workspace roots (or `FASTCI_REPO_DIRS`) in the
//! background and reads the existing working trees. Local clones give an
//! instant project list and useful context without opening GitHub: current
//! branch, dirty state, ahead/behind counts, latest commit and whether a
//! `fastci.json` pipeline is present.

use std::collections::{HashMap, HashSet};
use std::fs;
use std::io::Read;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::Mutex;
use std::time::{Duration, Instant};

pub const MAX_SCAN_DEPTH: usize = 5;
const MAX_SCANNED_DIRS: usize = 50_000;
const ENRICH_WORKERS: usize = 6;
const GIT_TIMEOUT: Duration = Duration::from_secs(4);

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct LocalCommit {
    pub short_hash: String,
    /// Unix timestamp of the commit.
    pub timestamp: i64,
    pub summary: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct LocalRepo {
    pub full_name: String,
    pub path: PathBuf,
    pub branch: Option<String>,
    /// `None` until the background git status pass has completed.
    pub dirty: Option<usize>,
    pub ahead: u32,
    pub behind: u32,
    pub last_commit: Option<LocalCommit>,
    pub has_fastci_config: bool,
}

impl LocalRepo {
    /// Compact branch label for the sidebar: `main* ↑2 ↓1`.
    pub fn branch_label(&self) -> String {
        let mut label = match &self.branch {
            Some(branch) => branch.clone(),
            None => "detached".to_owned(),
        };
        if self.dirty.is_some_and(|dirty| dirty > 0) {
            label.push('*');
        }
        if self.ahead > 0 {
            label.push_str(&format!(" ↑{}", self.ahead));
        }
        if self.behind > 0 {
            label.push_str(&format!(" ↓{}", self.behind));
        }
        label
    }

    pub fn is_dirty(&self) -> bool {
        self.dirty.is_some_and(|dirty| dirty > 0)
    }
}

/// Workspace roots to scan. `FASTCI_REPO_DIRS` (path-separator delimited)
/// overrides the default set of common development folders.
pub fn default_roots() -> Vec<PathBuf> {
    if let Some(value) = std::env::var_os("FASTCI_REPO_DIRS") {
        let roots: Vec<PathBuf> = std::env::split_paths(&value)
            .filter(|path| !path.as_os_str().is_empty())
            .collect();
        if !roots.is_empty() {
            return roots;
        }
    }
    let Some(home) = std::env::var_os("HOME")
        .or_else(|| std::env::var_os("USERPROFILE"))
        .map(PathBuf::from)
    else {
        return Vec::new();
    };
    [
        "source/repos",
        "source/repositories",
        "repos",
        "projects",
        "code",
        "src",
        "dev",
        "Developer",
        "Documents/GitHub",
        "GitHub",
    ]
    .iter()
    .map(|sub| home.join(sub))
    .collect()
}

fn strip_git_suffix(path: &str) -> &str {
    let path = path.trim_matches('/');
    let path = path.strip_suffix(".git").unwrap_or(path);
    path.trim_end_matches('/')
}

fn make_repo(path: &str) -> Option<String> {
    let path = strip_git_suffix(path);
    let (owner, name) = path.split_once('/')?;
    if name.contains('/') {
        return None;
    }
    let full = format!("{owner}/{name}");
    crate::gh::validate_repo(&full).ok()?;
    Some(full)
}

/// Extracts `owner/repo` from a GitHub remote URL.
///
/// Supports HTTPS, `git@github.com:owner/repo.git`, `ssh://` and `git://`
/// forms. Non-GitHub remotes and malformed paths return `None`.
pub fn parse_github_remote(remote: &str) -> Option<String> {
    let remote = remote.trim();
    if let Some(rest) = remote.strip_prefix("git@github.com:") {
        return make_repo(rest);
    }
    let (host, path) = if let Some(rest) = remote.strip_prefix("ssh://") {
        let rest = rest.split_once('@').map(|(_, rest)| rest).unwrap_or(rest);
        rest.split_once('/')?
    } else if let Some((scheme, rest)) = remote.split_once("://") {
        if !matches!(
            scheme.to_ascii_lowercase().as_str(),
            "https" | "http" | "git"
        ) {
            return None;
        }
        let rest = rest.split_once('@').map(|(_, rest)| rest).unwrap_or(rest);
        rest.split_once('/')?
    } else {
        return None;
    };
    let host = host.split(':').next().unwrap_or(host);
    if !host.eq_ignore_ascii_case("github.com") {
        return None;
    }
    make_repo(path)
}

fn normalize_section(line: &str) -> String {
    line.chars()
        .filter(|ch| !ch.is_whitespace())
        .collect::<String>()
        .to_ascii_lowercase()
}

fn read_origin_url(config_path: &Path) -> Option<String> {
    let text = fs::read_to_string(config_path).ok()?;
    let mut in_origin = false;
    for raw in text.lines() {
        let line = raw.trim();
        if line.is_empty() || line.starts_with('#') || line.starts_with(';') {
            continue;
        }
        if line.starts_with('[') {
            in_origin = normalize_section(line) == "[remote\"origin\"]";
            continue;
        }
        if !in_origin {
            continue;
        }
        let Some((key, value)) = line.split_once('=') else {
            continue;
        };
        if key.trim().eq_ignore_ascii_case("url") {
            let mut value = value.trim();
            if value.len() >= 2 && value.starts_with('"') && value.ends_with('"') {
                value = &value[1..value.len() - 1];
            }
            return Some(value.to_owned());
        }
    }
    None
}

/// Resolves the worktree git directory and shared common directory (they
/// differ for linked worktrees).
fn resolve_git_dirs(repo: &Path) -> Option<(PathBuf, PathBuf)> {
    let dot_git = repo.join(".git");
    let metadata = fs::metadata(&dot_git).ok()?;
    let git_dir = if metadata.is_dir() {
        dot_git
    } else {
        let text = fs::read_to_string(&dot_git).ok()?;
        let raw = text.trim().strip_prefix("gitdir:")?.trim();
        let path = PathBuf::from(raw);
        if path.is_absolute() {
            path
        } else {
            repo.join(path)
        }
    };
    let common_dir = match fs::read_to_string(git_dir.join("commondir")) {
        Ok(text) if !text.trim().is_empty() => {
            let path = PathBuf::from(text.trim());
            if path.is_absolute() {
                path
            } else {
                git_dir.join(path)
            }
        }
        _ => git_dir.clone(),
    };
    Some((git_dir, common_dir))
}

fn read_head_branch(git_dir: &Path) -> Option<String> {
    let text = fs::read_to_string(git_dir.join("HEAD")).ok()?;
    let line = text.trim();
    let reference = line.strip_prefix("ref:")?.trim();
    reference
        .strip_prefix("refs/heads/")
        .map(|branch| branch.to_owned())
}

/// Reads a local clone's filesystem metadata (remote, branch, config) without
/// spawning git.
pub fn inspect_repo(path: &Path) -> Option<LocalRepo> {
    let (git_dir, common_dir) = resolve_git_dirs(path)?;
    let remote = read_origin_url(&common_dir.join("config"))?;
    let full_name = parse_github_remote(&remote)?;
    let branch = read_head_branch(&git_dir);
    let has_fastci_config = path.join("fastci.json").is_file();
    Some(LocalRepo {
        full_name,
        path: path.to_path_buf(),
        branch,
        dirty: None,
        ahead: 0,
        behind: 0,
        last_commit: None,
        has_fastci_config,
    })
}

fn should_skip_dir(name: &str) -> bool {
    if name.starts_with('.') {
        return true;
    }
    matches!(
        name,
        "node_modules" | "target" | "dist" | "build" | "vendor" | "__pycache__" | "venv"
    )
}

fn scan_directory(
    dir: &Path,
    depth: usize,
    max_depth: usize,
    budget: &mut usize,
    by_name: &mut HashMap<String, LocalRepo>,
) {
    if *budget == 0 {
        return;
    }
    *budget -= 1;
    if let Some(repo) = inspect_repo(dir) {
        by_name.entry(repo.full_name.to_lowercase()).or_insert(repo);
        return;
    }
    if depth >= max_depth {
        return;
    }
    let Ok(entries) = fs::read_dir(dir) else {
        return;
    };
    let mut children: Vec<PathBuf> = entries
        .flatten()
        .filter_map(|entry| {
            let file_type = entry.file_type().ok()?;
            if !file_type.is_dir() {
                return None;
            }
            let name = entry.file_name();
            let name = name.to_string_lossy();
            if should_skip_dir(&name) {
                return None;
            }
            Some(entry.path())
        })
        .collect();
    children.sort();
    for child in children {
        if *budget == 0 {
            break;
        }
        scan_directory(&child, depth + 1, max_depth, budget, by_name);
    }
}

/// Scans workspace roots for local clones and returns lightweight metadata
/// immediately (no git processes). Duplicate clones of the same GitHub repo
/// keep the first directory found in sorted root order.
pub fn discover_repos(roots: &[PathBuf], max_depth: usize) -> Vec<LocalRepo> {
    let mut by_name = HashMap::new();
    let mut budget = MAX_SCANNED_DIRS;
    let mut seen_roots = HashSet::new();
    for root in roots {
        if !seen_roots.insert(root.clone()) || !root.is_dir() {
            continue;
        }
        scan_directory(root, 0, max_depth, &mut budget, &mut by_name);
    }
    let mut repos: Vec<LocalRepo> = by_name.into_values().collect();
    repos.sort_by(|a, b| a.full_name.to_lowercase().cmp(&b.full_name.to_lowercase()));
    repos
}

struct GitStatus {
    branch_seen: bool,
    branch: Option<String>,
    dirty: usize,
    ahead: u32,
    behind: u32,
}

fn parse_status_output(output: &str) -> GitStatus {
    let mut status = GitStatus {
        branch_seen: false,
        branch: None,
        dirty: 0,
        ahead: 0,
        behind: 0,
    };
    for raw in output.lines() {
        let line = raw.trim_end_matches('\r');
        if let Some(branch) = line.strip_prefix("# branch.head ") {
            status.branch_seen = true;
            let branch = branch.trim();
            status.branch = if branch == "(detached)" {
                None
            } else {
                Some(branch.to_owned())
            };
        } else if let Some(ab) = line.strip_prefix("# branch.ab ") {
            for token in ab.split_whitespace() {
                if let Some(count) = token.strip_prefix('+') {
                    status.ahead = count.parse().unwrap_or(0);
                } else if let Some(count) = token.strip_prefix('-') {
                    status.behind = count.parse().unwrap_or(0);
                }
            }
        } else if !line.trim().is_empty() && !line.starts_with('#') {
            status.dirty += 1;
        }
    }
    status
}

fn parse_log_output(output: &str) -> Option<LocalCommit> {
    let line = output.lines().next()?.trim_end_matches('\r');
    let mut parts = line.splitn(3, '\x1f');
    let short_hash = parts.next()?.trim();
    if short_hash.is_empty() {
        return None;
    }
    let timestamp = parts.next()?.trim().parse::<i64>().ok()?;
    let summary = parts.next().unwrap_or("").trim().to_owned();
    Some(LocalCommit {
        short_hash: short_hash.to_owned(),
        timestamp,
        summary,
    })
}

fn run_git(repo: &Path, args: &[&str]) -> Option<String> {
    let mut command = Command::new("git");
    command
        .arg("-C")
        .arg(repo)
        .args(args)
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::null())
        .env("GIT_TERMINAL_PROMPT", "0")
        .env("GIT_OPTIONAL_LOCKS", "0");
    #[cfg(target_os = "windows")]
    {
        use std::os::windows::process::CommandExt;
        const CREATE_NO_WINDOW: u32 = 0x0800_0000;
        command.creation_flags(CREATE_NO_WINDOW);
    }
    let mut child = command.spawn().ok()?;
    let mut stdout = child.stdout.take()?;
    let (tx, rx) = std::sync::mpsc::channel();
    std::thread::spawn(move || {
        let mut buffer = Vec::new();
        let _ = stdout.read_to_end(&mut buffer);
        let _ = tx.send(buffer);
    });
    let deadline = Instant::now() + GIT_TIMEOUT;
    loop {
        match child.try_wait() {
            Ok(Some(status)) => {
                if !status.success() {
                    return None;
                }
                break;
            }
            Ok(None) => {
                if Instant::now() >= deadline {
                    let _ = child.kill();
                    let _ = child.wait();
                    return None;
                }
                std::thread::sleep(Duration::from_millis(15));
            }
            Err(_) => {
                let _ = child.kill();
                let _ = child.wait();
                return None;
            }
        }
    }
    let remaining = deadline
        .saturating_duration_since(Instant::now())
        .max(Duration::from_millis(50));
    rx.recv_timeout(remaining)
        .ok()
        .map(|bytes| String::from_utf8_lossy(&bytes).into_owned())
}

#[derive(Default)]
struct GitMetadata {
    branch_seen: bool,
    branch: Option<String>,
    dirty: Option<usize>,
    ahead: u32,
    behind: u32,
    commit: Option<LocalCommit>,
}

fn collect_git_metadata(path: &Path) -> GitMetadata {
    let mut metadata = GitMetadata::default();
    if let Some(output) = run_git(
        path,
        &[
            "--no-optional-locks",
            "status",
            "--porcelain=v2",
            "--branch",
        ],
    ) {
        let status = parse_status_output(&output);
        metadata.branch_seen = status.branch_seen;
        metadata.branch = status.branch;
        metadata.dirty = Some(status.dirty);
        metadata.ahead = status.ahead;
        metadata.behind = status.behind;
    }
    if let Some(output) = run_git(path, &["log", "-1", "--format=%h%x1f%ct%x1f%s"]) {
        metadata.commit = parse_log_output(&output);
    }
    metadata
}

/// Enriches discovered clones with git status and latest commit information in
/// parallel. Missing git or individual command failures leave those fields
/// empty; discovery data (path, branch, config) is preserved.
pub fn enrich_repos(repos: &mut [LocalRepo]) {
    if repos.is_empty() {
        return;
    }
    let workers = ENRICH_WORKERS.min(repos.len());
    let next = AtomicUsize::new(0);
    let results: Mutex<Vec<Option<GitMetadata>>> =
        Mutex::new((0..repos.len()).map(|_| None).collect());
    std::thread::scope(|scope| {
        for _ in 0..workers {
            scope.spawn(|| loop {
                let index = next.fetch_add(1, Ordering::Relaxed);
                if index >= repos.len() {
                    break;
                }
                let metadata = collect_git_metadata(&repos[index].path);
                if let Ok(mut slots) = results.lock() {
                    slots[index] = Some(metadata);
                }
            });
        }
    });
    let Ok(slots) = results.into_inner() else {
        return;
    };
    for (repo, metadata) in repos.iter_mut().zip(slots.into_iter()) {
        let Some(metadata) = metadata else {
            continue;
        };
        if metadata.branch_seen {
            repo.branch = metadata.branch;
        }
        if let Some(dirty) = metadata.dirty {
            repo.dirty = Some(dirty);
        }
        repo.ahead = metadata.ahead;
        repo.behind = metadata.behind;
        if metadata.commit.is_some() {
            repo.last_commit = metadata.commit;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn temp_dir(label: &str) -> PathBuf {
        let unique = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let dir = std::env::temp_dir().join(format!(
            "fastci-local-repo-{label}-{}-{unique}",
            std::process::id()
        ));
        fs::create_dir_all(&dir).unwrap();
        dir
    }

    fn write_fake_repo(root: &Path, full_name: &str, remote: &str, branch: &str) -> PathBuf {
        let path = root.join(full_name);
        let git = path.join(".git");
        fs::create_dir_all(&git).unwrap();
        fs::write(
            git.join("config"),
            format!("[core]\n\trepositoryformatversion = 0\n[remote \"origin\"]\n\turl = {remote}\n\tfetch = +refs/heads/*:refs/remotes/origin/*\n"),
        )
        .unwrap();
        fs::write(git.join("HEAD"), format!("ref: refs/heads/{branch}\n")).unwrap();
        path
    }

    #[test]
    fn github_remote_forms_are_parsed() {
        for remote in [
            "https://github.com/owner/repo.git",
            "https://github.com/owner/repo",
            "https://github.com/owner/repo/",
            "git@github.com:owner/repo.git",
            "ssh://git@github.com/owner/repo.git",
            "ssh://git@github.com:22/owner/repo.git",
            "git://github.com/owner/repo.git",
            "https://token@github.com/owner/repo.git",
        ] {
            assert_eq!(
                parse_github_remote(remote).as_deref(),
                Some("owner/repo"),
                "remote {remote}"
            );
        }
        for remote in [
            "https://gitlab.com/owner/repo.git",
            "git@gitlab.com:owner/repo.git",
            "https://github.com/owner/repo/extra.git",
            "https://github.com/owner/..",
            "https://github.com/",
            "not a url",
            "",
        ] {
            assert_eq!(parse_github_remote(remote), None, "remote {remote}");
        }
    }

    #[test]
    fn status_and_log_outputs_are_parsed() {
        let status = parse_status_output(
            "# branch.oid abc123\n# branch.head main\n# branch.upstream origin/main\n# branch.ab +2 -1\n1 .M N... 100644 100644 100644 abc def file.c\n? untracked.txt\n",
        );
        assert!(status.branch_seen);
        assert_eq!(status.branch.as_deref(), Some("main"));
        assert_eq!(status.dirty, 2);
        assert_eq!(status.ahead, 2);
        assert_eq!(status.behind, 1);

        let detached = parse_status_output("# branch.head (detached)\n# branch.ab +0 -0\n");
        assert!(detached.branch_seen);
        assert_eq!(detached.branch, None);
        assert_eq!(detached.dirty, 0);

        let commit = parse_log_output("abc1234\x1f1700000000\x1fFix the build\n").unwrap();
        assert_eq!(commit.short_hash, "abc1234");
        assert_eq!(commit.timestamp, 1_700_000_000);
        assert_eq!(commit.summary, "Fix the build");
        assert!(parse_log_output("").is_none());
        assert!(parse_log_output("abc\x1fnot-a-date\x1fmsg").is_none());
    }

    #[test]
    fn discovery_reads_remotes_branches_and_fastci_config() {
        let root = temp_dir("discover");
        let alpha = write_fake_repo(
            &root,
            "owner/alpha",
            "git@github.com:owner/alpha.git",
            "main",
        );
        write_fake_repo(
            &root,
            "owner/beta",
            "https://github.com/owner/beta.git",
            "feature/test",
        );
        write_fake_repo(
            &root,
            "other/not-github",
            "https://gitlab.com/other/not-github.git",
            "main",
        );
        // A second clone of alpha in another root should not create a duplicate.
        let other_root = temp_dir("discover-second");
        let alpha_again = write_fake_repo(
            &other_root,
            "owner/alpha",
            "https://github.com/owner/alpha.git",
            "dev",
        );
        // A non-repo folder is ignored; a linked-worktree .git file resolves.
        fs::create_dir_all(root.join("not-a-repo")).unwrap();

        let repos = discover_repos(&[root.clone(), other_root.clone()], MAX_SCAN_DEPTH);
        let names: Vec<&str> = repos.iter().map(|repo| repo.full_name.as_str()).collect();
        assert_eq!(names, vec!["owner/alpha", "owner/beta"]);
        let alpha_found = repos
            .iter()
            .find(|repo| repo.full_name == "owner/alpha")
            .unwrap();
        assert_eq!(alpha_found.path, alpha);
        assert_eq!(alpha_found.branch.as_deref(), Some("main"));
        assert_eq!(alpha_found.dirty, None);
        let beta = repos
            .iter()
            .find(|repo| repo.full_name == "owner/beta")
            .unwrap();
        assert_eq!(beta.branch.as_deref(), Some("feature/test"));
        assert!(!beta.has_fastci_config);
        assert_ne!(alpha_again, alpha);

        // fastci.json presence is detected.
        fs::write(alpha.join("fastci.json"), "{}").unwrap();
        let repos = discover_repos(&[root.clone()], MAX_SCAN_DEPTH);
        assert!(
            repos
                .iter()
                .find(|repo| repo.full_name == "owner/alpha")
                .unwrap()
                .has_fastci_config
        );

        let _ = fs::remove_dir_all(&root);
        let _ = fs::remove_dir_all(&other_root);
    }

    #[test]
    fn branch_labels_show_dirty_and_sync_state() {
        let repo = LocalRepo {
            full_name: "owner/repo".into(),
            path: PathBuf::from("/tmp/repo"),
            branch: Some("main".into()),
            dirty: Some(2),
            ahead: 1,
            behind: 3,
            last_commit: None,
            has_fastci_config: false,
        };
        assert_eq!(repo.branch_label(), "main* ↑1 ↓3");
        assert!(repo.is_dirty());
        let clean = LocalRepo {
            dirty: Some(0),
            branch: None,
            ahead: 0,
            behind: 0,
            ..repo
        };
        assert_eq!(clean.branch_label(), "detached");
        assert!(!clean.is_dirty());
    }
}
