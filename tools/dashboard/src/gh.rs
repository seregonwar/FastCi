//! GitHub access through the `gh` command line tool.
//!
//! Every account gets its own token, fetched from `gh auth token --user <login>`
//! and passed only to the child `gh` process through `GH_TOKEN`. The ambient
//! `GH_TOKEN` / `GITHUB_TOKEN` variables are removed so an active terminal
//! account can never leak into another account's view.

use std::collections::{HashMap, HashSet};
use std::fmt;
use std::io::Read;
use std::process::{Child, Command, Stdio};
use std::sync::atomic::{AtomicU64, AtomicUsize, Ordering};
use std::sync::{mpsc, Arc, Mutex};
use std::time::{Duration, Instant};

use serde_json::{Map, Value};

use crate::log_parser::parse_log;
use crate::model::{Account, Job, ParsedLog, RawJob, Repo, RunDetail, RunInfo, RunsPage};

/// Error raised while talking to GitHub through `gh`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum GhError {
    NotInstalled,
    Timeout,
    TooOld,
    Failed(String),
    Protocol(String),
    InvalidInput(String),
    Auth(String),
}

impl fmt::Display for GhError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            GhError::NotInstalled => write!(
                f,
                "GitHub CLI (gh) is not installed. Get it from https://cli.github.com."
            ),
            GhError::Timeout => write!(f, "GitHub did not answer within 90 seconds."),
            GhError::TooOld => write!(f, "This GitHub CLI is too old. Update gh to 2.81 or later."),
            GhError::Failed(message) | GhError::Protocol(message) | GhError::Auth(message) => {
                write!(f, "{message}")
            }
            GhError::InvalidInput(name) => write!(f, "invalid {name}"),
        }
    }
}

impl std::error::Error for GhError {}

fn protocol(message: impl Into<String>) -> GhError {
    GhError::Protocol(message.into())
}

/// Runs `gh` with an explicit token (or none) and returns its standard output.
pub trait GhRunner: Send + Sync {
    fn run(&self, args: &[&str], token: Option<&str>) -> Result<String, GhError>;
}

/// Production runner that spawns the `gh` executable with a timeout.
pub struct CommandGhRunner {
    program: String,
    timeout: Duration,
}

impl CommandGhRunner {
    pub fn new() -> Self {
        Self {
            program: "gh".to_owned(),
            timeout: Duration::from_secs(90),
        }
    }

    pub fn with_program(program: impl Into<String>, timeout: Duration) -> Self {
        Self {
            program: program.into(),
            timeout,
        }
    }
}

impl Default for CommandGhRunner {
    fn default() -> Self {
        Self::new()
    }
}

impl GhRunner for CommandGhRunner {
    fn run(&self, args: &[&str], token: Option<&str>) -> Result<String, GhError> {
        let mut command = Command::new(&self.program);
        command
            .args(args)
            .stdin(Stdio::null())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .env_remove("GH_TOKEN")
            .env_remove("GITHUB_TOKEN")
            .env_remove("GH_HOST")
            .env_remove("GH_DEBUG")
            .env_remove("GH_ENTERPRISE_TOKEN")
            .env("GH_PROMPT_DISABLED", "1")
            .env("NO_COLOR", "1");
        if let Some(token) = token {
            command.env("GH_TOKEN", token);
        }
        #[cfg(target_os = "windows")]
        {
            use std::os::windows::process::CommandExt;
            const CREATE_NO_WINDOW: u32 = 0x0800_0000;
            command.creation_flags(CREATE_NO_WINDOW);
        }

        let mut child = command.spawn().map_err(|error| {
            if error.kind() == std::io::ErrorKind::NotFound {
                GhError::NotInstalled
            } else {
                GhError::Failed(format!("Could not start GitHub CLI: {error}"))
            }
        })?;

        let mut stdout_pipe = child
            .stdout
            .take()
            .ok_or_else(|| GhError::Failed("Could not read GitHub CLI output".into()))?;
        let mut stderr_pipe = child
            .stderr
            .take()
            .ok_or_else(|| GhError::Failed("Could not read GitHub CLI errors".into()))?;
        let (stdout_tx, stdout_rx) = mpsc::channel();
        let (stderr_tx, stderr_rx) = mpsc::channel();
        std::thread::spawn(move || {
            let mut buffer = Vec::new();
            let _ = stdout_pipe.read_to_end(&mut buffer);
            let _ = stdout_tx.send(buffer);
        });
        std::thread::spawn(move || {
            let mut buffer = Vec::new();
            let _ = stderr_pipe.read_to_end(&mut buffer);
            let _ = stderr_tx.send(buffer);
        });

        let deadline = Instant::now() + self.timeout;
        let mut timed_out = false;
        let mut status = None;
        let mut wait_error = None;
        loop {
            match child.try_wait() {
                Ok(Some(finished)) => {
                    status = Some(finished);
                    break;
                }
                Ok(None) => {
                    if Instant::now() >= deadline {
                        timed_out = true;
                        kill_process_tree(&mut child);
                        break;
                    }
                    std::thread::sleep(Duration::from_millis(10));
                }
                Err(error) => {
                    wait_error = Some(error);
                    kill_process_tree(&mut child);
                    break;
                }
            }
        }

        if let Some(error) = wait_error {
            return Err(GhError::Failed(format!(
                "Could not wait for GitHub CLI: {error}"
            )));
        }
        if timed_out {
            return Err(GhError::Timeout);
        }
        let remaining = deadline.saturating_duration_since(Instant::now());
        let stdout = match stdout_rx.recv_timeout(remaining) {
            Ok(buffer) => buffer,
            Err(_) => return Err(GhError::Timeout),
        };
        let remaining = deadline.saturating_duration_since(Instant::now());
        let stderr = match stderr_rx.recv_timeout(remaining) {
            Ok(buffer) => buffer,
            Err(_) => return Err(GhError::Timeout),
        };
        let status = status.expect("status set unless timed out or errored");
        if !status.success() {
            let message = String::from_utf8_lossy(&stderr).trim().to_owned();
            return Err(GhError::Failed(if message.is_empty() {
                format!("gh exited with code {}", status.code().unwrap_or(-1))
            } else {
                message
            }));
        }
        Ok(String::from_utf8_lossy(&stdout).into_owned())
    }
}

fn kill_process_tree(child: &mut Child) {
    #[cfg(target_os = "windows")]
    {
        use std::os::windows::process::CommandExt;
        const CREATE_NO_WINDOW: u32 = 0x0800_0000;
        let _ = Command::new("taskkill")
            .args(["/PID", &child.id().to_string(), "/T", "/F"])
            .stdin(Stdio::null())
            .stdout(Stdio::null())
            .stderr(Stdio::null())
            .creation_flags(CREATE_NO_WINDOW)
            .status();
    }
    let _ = child.kill();
    let _ = child.wait();
}

/// Validates a GitHub login before putting it into `gh` arguments.
pub fn validate_account(login: &str) -> Result<(), GhError> {
    if login.is_empty() || login.len() > 100 {
        return Err(GhError::InvalidInput("account".into()));
    }
    let mut chars = login.chars();
    let Some(first) = chars.next() else {
        return Err(GhError::InvalidInput("account".into()));
    };
    let valid_first = first.is_ascii_alphanumeric();
    let valid_rest = chars.all(|c| c.is_ascii_alphanumeric() || c == '_' || c == '-');
    if !valid_first || !valid_rest {
        return Err(GhError::InvalidInput("account".into()));
    }
    Ok(())
}

/// Validates an `owner/name` repository identifier.
pub fn validate_repo(repo: &str) -> Result<(), GhError> {
    let invalid = || GhError::InvalidInput("repo".into());
    let Some((owner, name)) = repo.split_once('/') else {
        return Err(invalid());
    };
    if name.contains('/') || owner.is_empty() || name.is_empty() {
        return Err(invalid());
    }
    if owner.len() > 100 || name.len() > 100 || repo.len() > 201 {
        return Err(invalid());
    }
    let mut owner_chars = owner.chars();
    let Some(owner_first) = owner_chars.next() else {
        return Err(invalid());
    };
    if !owner_first.is_ascii_alphanumeric()
        || !owner_chars.all(|c| c.is_ascii_alphanumeric() || c == '_' || c == '-')
    {
        return Err(invalid());
    }
    if name == "." || name == ".." {
        return Err(invalid());
    }
    if !name
        .chars()
        .all(|c| c.is_ascii_alphanumeric() || c == '_' || c == '.' || c == '-')
    {
        return Err(invalid());
    }
    Ok(())
}

fn parse_json(text: &str, context: &str) -> Result<Value, GhError> {
    serde_json::from_str(text).map_err(|error| protocol(format!("{context}: {error}")))
}

const REPO_PAGE_PARALLELISM: usize = 4;

fn split_http_response(output: &str) -> Result<(&str, &str), GhError> {
    let crlf = output.find("\r\n\r\n").map(|index| (index, index + 4));
    let lf = output.find("\n\n").map(|index| (index, index + 2));
    let (headers, body_start) = match (crlf, lf) {
        (Some((crlf_index, crlf_end)), Some((lf_index, lf_end))) => {
            if crlf_index <= lf_index {
                (&output[..crlf_index], crlf_end)
            } else {
                (&output[..lf_index], lf_end)
            }
        }
        (Some((index, end)), None) => (&output[..index], end),
        (None, Some((index, end))) => (&output[..index], end),
        (None, None) => return Err(protocol("repos: missing HTTP headers")),
    };
    let body = output[body_start..].trim_start_matches(['\r', '\n']);
    if body.is_empty() {
        return Err(protocol("repos: empty response body"));
    }
    Ok((headers, body))
}

fn parse_last_page(headers: &str) -> Result<u32, GhError> {
    let mut has_next = false;
    for line in headers.lines() {
        let Some((name, value)) = line.split_once(':') else {
            continue;
        };
        if !name.trim().eq_ignore_ascii_case("link") {
            continue;
        }
        for part in value.split(',') {
            let lower = part.to_ascii_lowercase();
            if lower.contains("rel=\"next\"") {
                has_next = true;
            }
            if !lower.contains("rel=\"last\"") {
                continue;
            }
            let Some(query_start) = part.find('?') else {
                return Err(protocol("repos: invalid Link header"));
            };
            let query = &part[query_start + 1..];
            let query_end = query.find('>').unwrap_or(query.len());
            let page_value = query[..query_end]
                .split('&')
                .find_map(|pair| pair.strip_prefix("page="));
            let page: u32 = page_value
                .and_then(|value| {
                    let digits: String = value
                        .chars()
                        .take_while(|c: &char| c.is_ascii_digit())
                        .collect();
                    digits.parse().ok()
                })
                .filter(|page| *page >= 1)
                .ok_or_else(|| protocol("repos: invalid Link header"))?;
            return Ok(page);
        }
    }
    if has_next {
        return Err(protocol("repos: Link header is missing the last page"));
    }
    Ok(1)
}

fn parse_repos_page(body: &str) -> Result<Vec<Repo>, GhError> {
    let root = parse_json(body, "repos")?;
    let items = root
        .as_array()
        .ok_or_else(|| protocol("repos: expected an array of repositories"))?;
    let mut repos = Vec::with_capacity(items.len());
    for item in items {
        let object = item
            .as_object()
            .ok_or_else(|| protocol("repos: repository is not an object"))?;
        let name = required_str(object, "full_name", "repo")?.to_owned();
        if validate_repo(&name).is_err() {
            return Err(protocol("repos: invalid full_name"));
        }
        let private = required_bool(object, "private", "repo")?;
        repos.push(Repo { name, private });
    }
    Ok(repos)
}

fn required_str<'a>(
    object: &'a Map<String, Value>,
    key: &str,
    context: &str,
) -> Result<&'a str, GhError> {
    object
        .get(key)
        .and_then(Value::as_str)
        .ok_or_else(|| protocol(format!("{context}: missing or invalid {key}")))
}

fn required_u64(object: &Map<String, Value>, key: &str, context: &str) -> Result<u64, GhError> {
    object
        .get(key)
        .and_then(Value::as_u64)
        .ok_or_else(|| protocol(format!("{context}: missing or invalid {key}")))
}

fn required_bool(object: &Map<String, Value>, key: &str, context: &str) -> Result<bool, GhError> {
    object
        .get(key)
        .and_then(Value::as_bool)
        .ok_or_else(|| protocol(format!("{context}: missing or invalid {key}")))
}

fn optional_str(object: &Map<String, Value>, key: &str) -> Result<Option<String>, GhError> {
    match object.get(key) {
        None | Some(Value::Null) => Ok(None),
        Some(Value::String(text)) => Ok(Some(text.clone())),
        Some(_) => Err(protocol(format!("missing or invalid {key}"))),
    }
}

fn parse_run(value: &Value) -> Result<RunInfo, GhError> {
    let object = value
        .as_object()
        .ok_or_else(|| protocol("run: expected an object"))?;
    Ok(RunInfo {
        id: required_u64(object, "id", "run")?,
        title: required_str(object, "display_title", "run")?.to_owned(),
        workflow: required_str(object, "name", "run")?.to_owned(),
        number: required_u64(object, "run_number", "run")?,
        branch: optional_str(object, "head_branch")?,
        event: required_str(object, "event", "run")?.to_owned(),
        status: required_str(object, "status", "run")?.to_owned(),
        conclusion: optional_str(object, "conclusion")?,
        started: required_str(object, "run_started_at", "run")?.to_owned(),
        updated: required_str(object, "updated_at", "run")?.to_owned(),
        url: required_str(object, "html_url", "run")?.to_owned(),
    })
}

fn parse_raw_job(value: &Value) -> Result<RawJob, GhError> {
    let object = value
        .as_object()
        .ok_or_else(|| protocol("job: expected an object"))?;
    Ok(RawJob {
        id: required_u64(object, "id", "job")?,
        name: required_str(object, "name", "job")?.to_owned(),
        status: required_str(object, "status", "job")?.to_owned(),
        conclusion: optional_str(object, "conclusion")?,
        started: optional_str(object, "started_at")?,
        completed: optional_str(object, "completed_at")?,
        url: required_str(object, "html_url", "job")?.to_owned(),
    })
}

type JobKey = (String, String, u64);

const RUNS_CACHE_CAPACITY: usize = 128;
const DETAIL_CACHE_CAPACITY: usize = 64;
const RUNS_CACHE_FRESH_FOR: Duration = Duration::from_secs(30);

#[derive(Clone)]
struct CacheEntry {
    parsed: ParsedLog,
    last_used: u64,
}

#[derive(Clone)]
struct CachedRuns {
    page: RunsPage,
    fetched_at: Instant,
}

#[derive(Clone)]
struct CachedDetail {
    detail: RunDetail,
    last_used: u64,
}

/// Client for the GitHub API endpoints the dashboard needs.
///
/// Parsed job logs and recent CI data are cached in memory because finished
/// logs never change; caches are bounded and concurrent requests for the same
/// job log are coalesced. Repository lists are cached in memory only for the
/// current session; local git clones provide the persistent instant list.
pub struct GithubClient {
    runner: Arc<dyn GhRunner>,
    parsed: Mutex<HashMap<JobKey, CacheEntry>>,
    cache_tick: AtomicU64,
    in_flight: Mutex<HashMap<JobKey, Arc<Mutex<()>>>>,
    cache_capacity: usize,
    repos_cache: Mutex<HashMap<String, Vec<Repo>>>,
    runs_cache: Mutex<HashMap<(String, String), CachedRuns>>,
    detail_cache: Mutex<HashMap<JobKey, CachedDetail>>,
}

impl GithubClient {
    pub fn new(runner: Arc<dyn GhRunner>) -> Self {
        Self::with_cache_capacity(runner, 4096)
    }

    pub fn with_cache_capacity(runner: Arc<dyn GhRunner>, cache_capacity: usize) -> Self {
        Self {
            runner,
            parsed: Mutex::new(HashMap::new()),
            cache_tick: AtomicU64::new(1),
            in_flight: Mutex::new(HashMap::new()),
            cache_capacity: cache_capacity.max(1),
            repos_cache: Mutex::new(HashMap::new()),
            runs_cache: Mutex::new(HashMap::new()),
            detail_cache: Mutex::new(HashMap::new()),
        }
    }

    /// Returns the cached first runs page for `login`/`repo` and whether it
    /// was fetched recently enough to skip a background refresh.
    pub fn cached_runs(&self, login: &str, repo: &str) -> Option<(RunsPage, bool)> {
        validate_account(login).ok()?;
        validate_repo(repo).ok()?;
        let cache = self.runs_cache.lock().expect("runs cache");
        let entry = cache.get(&(login.to_owned(), repo.to_owned()))?;
        let fresh = entry.fetched_at.elapsed() < RUNS_CACHE_FRESH_FOR;
        Some((entry.page.clone(), fresh))
    }

    /// Returns a previously fetched run detail, including parsed job logs.
    pub fn cached_run_detail(&self, login: &str, repo: &str, run_id: u64) -> Option<RunDetail> {
        validate_account(login).ok()?;
        validate_repo(repo).ok()?;
        let mut cache = self.detail_cache.lock().expect("run detail cache");
        let key = (login.to_owned(), repo.to_owned(), run_id);
        let entry = cache.get_mut(&key)?;
        entry.last_used = self.cache_tick.fetch_add(1, Ordering::Relaxed);
        Some(entry.detail.clone())
    }

    /// Drops cached runs and run details so an explicit refresh reads fresh
    /// data from GitHub.
    pub fn clear_ci_cache(&self) {
        self.runs_cache.lock().expect("runs cache").clear();
        self.detail_cache.lock().expect("run detail cache").clear();
    }

    fn store_runs(&self, login: &str, repo: &str, page: RunsPage) {
        let key = (login.to_owned(), repo.to_owned());
        let mut cache = self.runs_cache.lock().expect("runs cache");
        if cache.len() >= RUNS_CACHE_CAPACITY && !cache.contains_key(&key) {
            if let Some(oldest) = cache
                .iter()
                .min_by_key(|(_, entry)| entry.fetched_at)
                .map(|(old_key, _)| old_key.clone())
            {
                cache.remove(&oldest);
            }
        }
        cache.insert(
            key,
            CachedRuns {
                page,
                fetched_at: Instant::now(),
            },
        );
    }

    fn store_run_detail(&self, login: &str, repo: &str, run_id: u64, detail: RunDetail) {
        let key = (login.to_owned(), repo.to_owned(), run_id);
        let mut cache = self.detail_cache.lock().expect("run detail cache");
        if cache.len() >= DETAIL_CACHE_CAPACITY && !cache.contains_key(&key) {
            if let Some(oldest) = cache
                .iter()
                .min_by_key(|(_, entry)| entry.last_used)
                .map(|(old_key, _)| old_key.clone())
            {
                cache.remove(&oldest);
            }
        }
        cache.insert(
            key,
            CachedDetail {
                detail,
                last_used: self.cache_tick.fetch_add(1, Ordering::Relaxed),
            },
        );
    }

    /// Returns the last successfully fetched repository list for `login` in
    /// this session. No files are duplicated on disk: local git clones are
    /// used as the persistent source of instant project names instead.
    pub fn cached_repos(&self, login: &str) -> Option<Vec<Repo>> {
        validate_account(login).ok()?;
        self.repos_cache
            .lock()
            .expect("repos cache")
            .get(login)
            .cloned()
    }

    /// Caches a complete repository list in memory for the rest of the
    /// session.
    pub fn store_repos_cache(&self, login: &str, repos: &[Repo]) {
        if validate_account(login).is_err() {
            return;
        }
        self.repos_cache
            .lock()
            .expect("repos cache")
            .insert(login.to_owned(), repos.to_vec());
    }

    fn cached_log(&self, key: &JobKey) -> Option<ParsedLog> {
        let mut cache = self.parsed.lock().expect("parsed log cache");
        let entry = cache.get_mut(key)?;
        entry.last_used = self.cache_tick.fetch_add(1, Ordering::Relaxed);
        Some(entry.parsed.clone())
    }

    fn store_log(&self, key: JobKey, parsed: ParsedLog) {
        if !parsed.uses_fastci
            && parsed.saved_s.is_none()
            && parsed.pipelines.is_empty()
            && parsed.caches.is_empty()
        {
            return;
        }
        let mut cache = self.parsed.lock().expect("parsed log cache");
        if !cache.contains_key(&key) && cache.len() >= self.cache_capacity {
            if let Some(oldest) = cache
                .iter()
                .min_by_key(|(_, entry)| entry.last_used)
                .map(|(old_key, _)| old_key.clone())
            {
                cache.remove(&oldest);
            }
        }
        cache.insert(
            key,
            CacheEntry {
                parsed,
                last_used: self.cache_tick.fetch_add(1, Ordering::Relaxed),
            },
        );
    }

    fn run(&self, args: &[&str], token: Option<&str>) -> Result<String, GhError> {
        self.runner.run(args, token)
    }

    fn token_for(&self, login: &str) -> Result<String, GhError> {
        validate_account(login)?;
        let output = self.run(
            &["auth", "token", "--hostname", "github.com", "--user", login],
            None,
        )?;
        let token = output.trim().to_owned();
        if token.is_empty() {
            return Err(GhError::Auth(format!(
                "GitHub CLI returned an empty token for account {login}."
            )));
        }
        Ok(token)
    }

    /// Lists the github.com accounts stored in `gh`.
    pub fn accounts(&self) -> Result<Vec<Account>, GhError> {
        let output = match self.run(&["auth", "status", "--json", "hosts"], None) {
            Ok(output) => output,
            Err(GhError::Failed(message))
                if message.to_ascii_lowercase().contains("unknown flag") =>
            {
                return Err(GhError::TooOld);
            }
            Err(other) => return Err(other),
        };
        let root = parse_json(&output, "accounts")?;
        let hosts = root
            .get("hosts")
            .and_then(Value::as_object)
            .ok_or_else(|| protocol("accounts: missing hosts object"))?;
        let Some(entries_value) = hosts.get("github.com") else {
            return Ok(Vec::new());
        };
        let entries = entries_value
            .as_array()
            .ok_or_else(|| protocol("accounts: github.com is not an array"))?;
        let mut accounts = Vec::with_capacity(entries.len());
        for entry in entries {
            let object = entry
                .as_object()
                .ok_or_else(|| protocol("accounts: entry is not an object"))?;
            let login = required_str(object, "login", "account")?.to_owned();
            if validate_account(&login).is_err() {
                return Err(protocol("accounts: invalid login"));
            }
            let active = required_bool(object, "active", "account")?;
            let state = required_str(object, "state", "account")?;
            accounts.push(Account {
                login,
                active,
                ok: state == "success",
            });
        }
        Ok(accounts)
    }

    /// Lists every repository visible to `login`, newest push first.
    ///
    /// The first page is fetched with HTTP headers so the `Link` header reveals
    /// the last page; remaining pages are then fetched in parallel.
    pub fn repos(&self, login: &str) -> Result<Vec<Repo>, GhError> {
        validate_account(login)?;
        let token = self.token_for(login)?;
        let (mut repos, last_page) = self.fetch_first_repo_page(&token)?;
        if last_page > 1 {
            let rest = self.fetch_remaining_repo_pages(&token, last_page)?;
            let mut seen: HashSet<String> = repos.iter().map(|repo| repo.name.clone()).collect();
            for repo in rest {
                if seen.insert(repo.name.clone()) {
                    repos.push(repo);
                }
            }
        }
        Ok(repos)
    }

    /// Fetches only the first page of repositories (up to 100) and reports
    /// the last page from the `Link` header, so the UI can show projects
    /// without waiting for every page.
    pub fn repos_first_page(&self, login: &str) -> Result<(Vec<Repo>, u32), GhError> {
        validate_account(login)?;
        let token = self.token_for(login)?;
        self.fetch_first_repo_page(&token)
    }

    /// Fetches and merges pages `2..=last_page` of the repository list.
    pub fn repos_remaining_pages(&self, login: &str, last_page: u32) -> Result<Vec<Repo>, GhError> {
        validate_account(login)?;
        if last_page <= 1 {
            return Ok(Vec::new());
        }
        let token = self.token_for(login)?;
        self.fetch_remaining_repo_pages(&token, last_page)
    }

    fn fetch_first_repo_page(&self, token: &str) -> Result<(Vec<Repo>, u32), GhError> {
        let output = self.run(
            &[
                "api",
                "--include",
                "user/repos?per_page=100&sort=pushed&page=1",
            ],
            Some(token),
        )?;
        let (headers, body) = split_http_response(&output)?;
        let last_page = parse_last_page(headers)?;
        let repos = parse_repos_page(body)?;
        Ok((repos, last_page))
    }

    fn fetch_remaining_repo_pages(
        &self,
        token: &str,
        last_page: u32,
    ) -> Result<Vec<Repo>, GhError> {
        if last_page <= 1 {
            return Ok(Vec::new());
        }
        let mut page_results: Vec<Option<Result<Vec<Repo>, GhError>>> =
            (0..(last_page - 1) as usize).map(|_| None).collect();
        let remaining = REPO_PAGE_PARALLELISM.min((last_page - 1) as usize);
        let next = AtomicUsize::new(0);
        let failed = std::sync::atomic::AtomicBool::new(false);
        let results = Mutex::new(&mut page_results);
        let pages = (2..=last_page).collect::<Vec<_>>();
        std::thread::scope(|scope| {
            for _ in 0..remaining {
                scope.spawn(|| loop {
                    if failed.load(Ordering::Relaxed) {
                        break;
                    }
                    let index = next.fetch_add(1, Ordering::Relaxed);
                    let Some(&page) = pages.get(index) else {
                        break;
                    };
                    let result = self.fetch_repos_page(token, page);
                    if result.is_err() {
                        failed.store(true, Ordering::Relaxed);
                    }
                    if let Ok(mut slot) = results.lock() {
                        slot[index] = Some(result);
                    }
                });
            }
        });

        let mut seen = HashSet::new();
        let mut repos = Vec::new();
        for slot in page_results {
            let page = slot.ok_or_else(|| protocol("repos: missing page"))??;
            for repo in page {
                if seen.insert(repo.name.clone()) {
                    repos.push(repo);
                }
            }
        }
        Ok(repos)
    }

    fn fetch_repos_page(&self, token: &str, page: u32) -> Result<Vec<Repo>, GhError> {
        let path = format!("user/repos?per_page=100&sort=pushed&page={page}");
        let output = self.run(&["api", &path], Some(token))?;
        parse_repos_page(&output)
    }

    /// Fetches one page of 50 workflow runs.
    pub fn runs(&self, login: &str, repo: &str, page: u32) -> Result<RunsPage, GhError> {
        validate_account(login)?;
        validate_repo(repo)?;
        if !(1..=9999).contains(&page) {
            return Err(GhError::InvalidInput("page".into()));
        }
        let token = self.token_for(login)?;
        let path = format!("repos/{repo}/actions/runs?per_page=50&page={page}");
        let output = self.run(&["api", &path], Some(&token))?;
        let root = parse_json(&output, "runs")?;
        let object = root
            .as_object()
            .ok_or_else(|| protocol("runs: response is not an object"))?;
        let runs_value = object
            .get("workflow_runs")
            .and_then(Value::as_array)
            .ok_or_else(|| protocol("runs: workflow_runs missing or invalid"))?;
        let total_count = required_u64(object, "total_count", "runs")?;
        let mut runs = Vec::with_capacity(runs_value.len());
        for value in runs_value {
            runs.push(parse_run(value)?);
        }
        let more = (page as u64).saturating_mul(50) < total_count;
        let result = RunsPage { runs, more };
        if page == 1 {
            self.store_runs(login, repo, result.clone());
        }
        Ok(result)
    }

    /// Fetches one run, its jobs and parsed job logs.
    pub fn run_detail(&self, login: &str, repo: &str, run_id: u64) -> Result<RunDetail, GhError> {
        validate_account(login)?;
        validate_repo(repo)?;
        let token = self.token_for(login)?;
        let run_path = format!("repos/{repo}/actions/runs/{run_id}");
        let run_output = self.run(&["api", &run_path], Some(&token))?;
        let run = parse_run(&parse_json(&run_output, "run detail")?)?;

        let jobs_path = format!("repos/{repo}/actions/runs/{run_id}/jobs?per_page=100");
        let jobs_output = self.run(&["api", "--paginate", "--slurp", &jobs_path], Some(&token))?;
        let jobs_root = parse_json(&jobs_output, "jobs")?;
        let pages = jobs_root
            .as_array()
            .ok_or_else(|| protocol("jobs: expected an array of pages"))?;
        let mut raw_jobs = Vec::new();
        let mut seen_jobs = HashSet::new();
        for page in pages {
            let object = page
                .as_object()
                .ok_or_else(|| protocol("jobs: page is not an object"))?;
            let jobs = object
                .get("jobs")
                .and_then(Value::as_array)
                .ok_or_else(|| protocol("jobs: jobs missing or invalid"))?;
            for job in jobs {
                let raw = parse_raw_job(job)?;
                if seen_jobs.insert(raw.id) {
                    raw_jobs.push(raw);
                }
            }
        }

        let jobs = self.fetch_jobs(login, repo, &raw_jobs, &token);
        let detail = RunDetail { run, jobs };
        // A transient job-log failure must not be cached as part of the run
        // detail, otherwise reopening the run serves the stale error forever.
        if !detail.jobs.iter().any(|job| job.error.is_some()) {
            self.store_run_detail(login, repo, run_id, detail.clone());
        }
        Ok(detail)
    }

    fn fetch_jobs(&self, login: &str, repo: &str, raw_jobs: &[RawJob], token: &str) -> Vec<Job> {
        if raw_jobs.is_empty() {
            return Vec::new();
        }
        let worker_count = raw_jobs.len().min(8);
        if worker_count == 1 {
            return raw_jobs
                .iter()
                .map(|raw| self.job_data(login, repo, raw, token))
                .collect();
        }
        let next = AtomicUsize::new(0);
        let collected: Mutex<Vec<(usize, Job)>> = Mutex::new(Vec::with_capacity(raw_jobs.len()));
        std::thread::scope(|scope| {
            for _ in 0..worker_count {
                scope.spawn(|| loop {
                    let index = next.fetch_add(1, Ordering::Relaxed);
                    let Some(raw) = raw_jobs.get(index) else {
                        break;
                    };
                    let job = self.job_data(login, repo, raw, token);
                    collected
                        .lock()
                        .expect("collected job mutex")
                        .push((index, job));
                });
            }
        });
        let mut slots: Vec<Option<Job>> = (0..raw_jobs.len()).map(|_| None).collect();
        for (index, job) in collected.into_inner().expect("collected job mutex") {
            slots[index] = Some(job);
        }
        slots
            .into_iter()
            .map(|job| job.expect("every job index has a result"))
            .collect()
    }

    fn job_data(&self, login: &str, repo: &str, raw: &RawJob, token: &str) -> Job {
        let base = Job::from_raw(raw.clone());
        if raw.status != "completed" || raw.conclusion.as_deref() == Some("skipped") {
            return base;
        }
        let key: JobKey = (login.to_owned(), repo.to_owned(), raw.id);
        if let Some(parsed) = self.cached_log(&key) {
            return base.with_parsed(parsed);
        }

        let flight = self
            .in_flight
            .lock()
            .expect("in-flight log map")
            .entry(key.clone())
            .or_insert_with(|| Arc::new(Mutex::new(())))
            .clone();
        let _flight_guard = flight
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner());
        if let Some(parsed) = self.cached_log(&key) {
            self.in_flight
                .lock()
                .expect("in-flight log map")
                .remove(&key);
            return base.with_parsed(parsed);
        }

        let path = format!("repos/{repo}/actions/jobs/{}/logs", raw.id);
        let log_result = match self.run(&["api", &path], Some(token)) {
            Err(GhError::Failed(message)) if message.contains("--allow-escape-sequences") => {
                self.run(&["api", "--allow-escape-sequences", &path], Some(token))
            }
            other => other,
        };
        let response = match log_result {
            Ok(log) => {
                let parsed = parse_log(&log);
                self.store_log(key.clone(), parsed.clone());
                base.with_parsed(parsed)
            }
            Err(error) => {
                let message = error.to_string();
                let lower = message.to_ascii_lowercase();
                let error = if lower.contains("http 404") || lower.contains("http 410") {
                    "Log no longer available on GitHub.".to_owned()
                } else {
                    message
                };
                Job {
                    error: Some(error),
                    ..base
                }
            }
        };
        self.in_flight
            .lock()
            .expect("in-flight log map")
            .remove(&key);
        drop(_flight_guard);
        response
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    type Call = (Vec<String>, Option<String>);

    struct MockRunner {
        calls: Arc<Mutex<Vec<Call>>>,
        handler: Box<dyn Fn(&[String], Option<&str>) -> Result<String, GhError> + Send + Sync>,
    }

    impl GhRunner for MockRunner {
        fn run(&self, args: &[&str], token: Option<&str>) -> Result<String, GhError> {
            let owned: Vec<String> = args.iter().map(|arg| (*arg).to_owned()).collect();
            self.calls
                .lock()
                .unwrap()
                .push((owned.clone(), token.map(str::to_owned)));
            (self.handler)(&owned, token)
        }
    }

    fn mock<F>(handler: F, capacity: usize) -> (Arc<GithubClient>, Arc<Mutex<Vec<Call>>>)
    where
        F: Fn(&[String], Option<&str>) -> Result<String, GhError> + Send + Sync + 'static,
    {
        let calls = Arc::new(Mutex::new(Vec::new()));
        let runner = Arc::new(MockRunner {
            calls: calls.clone(),
            handler: Box::new(handler),
        });
        (
            Arc::new(GithubClient::with_cache_capacity(runner, capacity)),
            calls,
        )
    }

    fn join(args: &[String]) -> String {
        args.join(" ")
    }

    fn http_ok(body: &str) -> String {
        format!("HTTP/2.0 200 OK\r\nContent-Type: application/json\r\n\r\n{body}")
    }

    fn http_ok_with_last_page(body: &str, last: u32) -> String {
        format!(
            "HTTP/2.0 200 OK\r\nLink: <https://api.github.com/user/repos?per_page=100&sort=pushed&page=2>; rel=\"next\", <https://api.github.com/user/repos?per_page=100&sort=pushed&page={last}>; rel=\"last\"\r\n\r\n{body}"
        )
    }

    fn token_login(args: &[String]) -> Option<&str> {
        args.last().map(String::as_str)
    }

    fn account_json() -> &'static str {
        r#"{"hosts":{"github.com":[{"state":"success","active":false,"login":"one"},{"state":"error","active":true,"login":"two"}]}}"#
    }

    fn run_json(id: u64) -> Value {
        serde_json::json!({
            "id": id,
            "display_title": "Fix the build",
            "name": "CI",
            "run_number": 7,
            "head_branch": "main",
            "event": "push",
            "status": "completed",
            "conclusion": "success",
            "run_started_at": "2026-12-31T16:00:00Z",
            "updated_at": "2026-12-31T16:01:00Z",
            "html_url": format!("https://github.com/owner/repo/actions/runs/{id}")
        })
    }

    fn job_json(id: u64, name: &str, status: &str, conclusion: Option<&str>) -> Value {
        serde_json::json!({
            "id": id,
            "name": name,
            "status": status,
            "conclusion": conclusion,
            "started_at": "2026-12-31T16:00:00Z",
            "completed_at": if status == "completed" { Some("2026-12-31T16:00:10Z") } else { None },
            "html_url": format!("https://github.com/owner/repo/actions/runs/1/job/{id}")
        })
    }

    const T: &str = "2026-12-31T16:12:28.0445320Z ";

    fn stats_line(hits: u64, misses: u64, miss_s: f64, hit_s: f64) -> String {
        let avg = if misses == 0 {
            0.0
        } else {
            miss_s / misses as f64
        };
        let saved = (avg * hits as f64 - hit_s).max(0.0);
        format!(
            "{T}{{\"cache_dir\":\"/c\",\"hits\":{hits},\"remote_hits\":0,\"misses\":{misses},\"uncacheable\":0,\"failed\":0,\"miss_compile_s\":{miss_s},\"estimated_saved_s\":{saved},\"uncacheable_reasons\":{{}}}}"
        )
    }

    #[test]
    fn accounts_are_parsed_and_old_gh_is_detected() {
        let (client, calls) = mock(
            |args, token| {
                assert_eq!(token, None);
                assert_eq!(join(args), "auth status --json hosts");
                Ok(account_json().to_owned())
            },
            16,
        );
        let accounts = client.accounts().unwrap();
        assert_eq!(
            accounts,
            vec![
                Account {
                    login: "one".into(),
                    active: false,
                    ok: true
                },
                Account {
                    login: "two".into(),
                    active: true,
                    ok: false
                }
            ]
        );
        assert_eq!(calls.lock().unwrap().len(), 1);

        let (old, _) = mock(
            |_, _| Err(GhError::Failed("unknown flag: --json".into())),
            16,
        );
        assert_eq!(old.accounts().unwrap_err(), GhError::TooOld);
        let (old_case, _) = mock(
            |_, _| Err(GhError::Failed("Unknown Flag: --json".into())),
            16,
        );
        assert_eq!(old_case.accounts().unwrap_err(), GhError::TooOld);
        let (no_hosts, _) = mock(|_, _| Ok("{\"hosts\":{}}".into()), 16);
        assert_eq!(no_hosts.accounts().unwrap(), Vec::new());

        for bad in [
            "not json",
            "{}",
            "{\"hosts\":[]}",
            "{\"hosts\":{\"github.com\":[{\"login\":\"a\"}]}}",
            "{\"hosts\":{\"github.com\":[{\"login\":\"a\",\"active\":\"yes\",\"state\":\"ok\"}]}}",
            "{\"hosts\":{\"github.com\":[{\"login\":\"bad login\",\"active\":true,\"state\":\"success\"}]}}",
        ] {
            let (client, _) = mock(move |_, _| Ok(bad.to_owned()), 16);
            assert!(
                matches!(client.accounts(), Err(GhError::Protocol(_))),
                "expected protocol error for {bad}"
            );
        }
    }

    #[test]
    fn each_account_uses_its_own_token() {
        let (client, calls) = mock(
            |args, token| {
                if args.first().map(String::as_str) == Some("auth") {
                    assert_eq!(args[1], "token");
                    assert_eq!(args[2], "--hostname");
                    assert_eq!(args[3], "github.com");
                    assert_eq!(args[4], "--user");
                    return Ok(format!("token-of-{}\n", token_login(args).unwrap()));
                }
                assert_eq!(args[0], "api");
                assert_eq!(
                    join(args),
                    "api --include user/repos?per_page=100&sort=pushed&page=1"
                );
                let token = token.expect("token passed to api");
                Ok(http_ok(&format!(
                    "[{{\"full_name\":\"{token}/repo\",\"private\":false}}]"
                )))
            },
            16,
        );
        for login in ["one", "two"] {
            let repos = client.repos(login).unwrap();
            assert_eq!(repos[0].name, format!("token-of-{login}/repo"));
        }
        let calls = calls.lock().unwrap();
        assert!(calls
            .iter()
            .all(|(args, _)| !args.iter().any(|a| a == "switch")));
        assert!(calls.iter().any(|(args, token)| {
            join(args) == "auth token --hostname github.com --user one" && token.is_none()
        }));
        assert!(calls.iter().any(|(args, token)| {
            args.first().map(String::as_str) == Some("api")
                && token.as_deref() == Some("token-of-one")
        }));
        assert!(calls.iter().any(|(args, token)| {
            args.first().map(String::as_str) == Some("api")
                && token.as_deref() == Some("token-of-two")
        }));
    }

    #[test]
    fn empty_token_is_an_error_not_a_fallback() {
        let (client, calls) = mock(
            |args, _| {
                if args[0] == "auth" {
                    Ok("  \r\n".into())
                } else {
                    panic!("api must not be called with an empty token");
                }
            },
            16,
        );
        let error = client.repos("one").unwrap_err();
        assert!(matches!(error, GhError::Auth(_)));
        assert_eq!(calls.lock().unwrap().len(), 1);
    }

    #[test]
    fn bad_parameters_never_reach_gh() {
        let (client, calls) = mock(
            |_, _| panic!("gh must not be called for invalid parameters"),
            16,
        );
        assert!(client.repos("--help").is_err());
        assert!(client.repos("").is_err());
        assert!(client.repos("a/b").is_err());
        assert!(client.runs("a", "a/..", 1).is_err());
        assert!(client.runs("a", "a/b/c", 1).is_err());
        assert!(client.runs("a", "a/b", 0).is_err());
        assert!(client.runs("a", "a/b", 10_000).is_err());
        assert!(client.run_detail("a", "a/../b", 1).is_err());
        assert!(client.run_detail("bad account", "a/b", 1).is_err());
        assert!(client.run_detail("a", "a/.", 1).is_err());
        for (account, repo) in [
            ("--help", "a/b"),
            ("a", "a/.."),
            ("a", "a/b/c"),
            ("a", "../b"),
            ("a", "a/b c"),
            ("a", "a/"),
        ] {
            assert!(client.runs(account, repo, 1).is_err(), "{account} {repo}");
        }
        assert!(calls.lock().unwrap().is_empty());
    }

    #[test]
    fn repo_validation_edge_cases() {
        assert!(validate_account("one").is_ok());
        assert!(validate_account("a-b_c9").is_ok());
        assert!(validate_account("-abc").is_err());
        assert!(validate_account("a b").is_err());
        assert!(validate_account(&"a".repeat(101)).is_err());
        assert!(validate_repo("owner/repo").is_ok());
        assert!(validate_repo("owner/repo.name-1_x").is_ok());
        assert!(validate_repo("owner/...").is_ok());
        assert!(validate_repo("owner/.").is_err());
        assert!(validate_repo("owner/..").is_err());
        assert!(validate_repo("/repo").is_err());
        assert!(validate_repo("owner/").is_err());
        assert!(validate_repo("owner/repo/extra").is_err());
        assert!(validate_repo("-owner/repo").is_err());
        assert!(validate_repo("owner/repo name").is_err());
    }

    #[test]
    fn runs_and_run_details_are_cached_in_memory_until_cleared() {
        let (client, calls) = mock(
            |args, token| {
                if args[0] == "auth" {
                    return Ok("t".into());
                }
                assert_eq!(token, Some("t"));
                if args[1] == "repos/owner/repo/actions/runs?per_page=50&page=1" {
                    return Ok(serde_json::json!({
                        "total_count": 1,
                        "workflow_runs": [run_json(5)]
                    })
                    .to_string());
                }
                if args[1] == "repos/owner/repo/actions/runs/5" {
                    return Ok(run_json(5).to_string());
                }
                if args[1] == "--paginate" {
                    assert_eq!(args[3], "repos/owner/repo/actions/runs/5/jobs?per_page=100");
                    return Ok(serde_json::json!([
                        {"jobs": [job_json(51, "build", "in_progress", None)]}
                    ])
                    .to_string());
                }
                panic!("unexpected gh call: {args:?}");
            },
            16,
        );
        let page = client.runs("one", "owner/repo", 1).unwrap();
        let (cached, fresh) = client.cached_runs("one", "owner/repo").unwrap();
        assert!(fresh);
        assert_eq!(cached, page);
        let calls_after_runs = calls.lock().unwrap().len();
        let (_, _) = client.cached_runs("one", "owner/repo").unwrap();
        assert_eq!(calls.lock().unwrap().len(), calls_after_runs);

        let detail = client.run_detail("one", "owner/repo", 5).unwrap();
        assert_eq!(
            client.cached_run_detail("one", "owner/repo", 5),
            Some(detail)
        );
        let calls_after_detail = calls.lock().unwrap().len();
        assert!(client.cached_run_detail("one", "owner/repo", 5).is_some());
        assert_eq!(calls.lock().unwrap().len(), calls_after_detail);
        assert!(client.cached_runs("one", "other/repo").is_none());
        assert!(client.cached_run_detail("one", "owner/repo", 6).is_none());
        assert!(client.cached_runs("../bad", "owner/repo").is_none());

        client.clear_ci_cache();
        assert!(client.cached_runs("one", "owner/repo").is_none());
        assert!(client.cached_run_detail("one", "owner/repo", 5).is_none());
    }

    #[test]
    fn repos_memory_cache_serves_without_calling_gh() {
        let (client, calls) = mock(|_, _| panic!("gh must not be called"), 16);
        let repos = vec![Repo {
            name: "a/one".into(),
            private: true,
        }];
        assert_eq!(client.cached_repos("a"), None);
        client.store_repos_cache("a", &repos);
        assert_eq!(client.cached_repos("a"), Some(repos.clone()));
        assert!(calls.lock().unwrap().is_empty());
        assert_eq!(client.cached_repos("A"), None);
        assert_eq!(client.cached_repos("../bad"), None);
        client.store_repos_cache("../bad", &repos);
        assert_eq!(client.cached_repos("../bad"), None);
    }

    #[test]
    fn repos_pages_are_fetched_concurrently_and_deduplicate() {
        let barrier = Arc::new((Mutex::new(0usize), std::sync::Condvar::new()));
        let barrier_for_mock = barrier.clone();
        let (client, calls) = mock(
            move |args, token| {
                if args[0] == "auth" {
                    return Ok("t\n".into());
                }
                assert_eq!(token, Some("t"));
                if args[1] == "--include" {
                    assert_eq!(
                        join(args),
                        "api --include user/repos?per_page=100&sort=pushed&page=1"
                    );
                    return Ok(http_ok_with_last_page(
                        r#"[{"full_name":"a/one","private":false},{"full_name":"a/two","private":true}]"#,
                        3,
                    ));
                }
                let (lock, condvar) = &*barrier_for_mock;
                let mut arrived = lock.lock().unwrap();
                *arrived += 1;
                condvar.notify_all();
                let deadline = Instant::now() + Duration::from_secs(2);
                while *arrived < 2 && Instant::now() < deadline {
                    let remaining = deadline.saturating_duration_since(Instant::now());
                    let (guard, timeout) = condvar.wait_timeout(arrived, remaining).unwrap();
                    arrived = guard;
                    if timeout.timed_out() {
                        break;
                    }
                }
                assert_eq!(
                    *arrived, 2,
                    "pages 2 and 3 should be requested concurrently"
                );
                drop(arrived);
                match args[1].as_str() {
                    "user/repos?per_page=100&sort=pushed&page=2" => Ok(
                        r#"[{"full_name":"a/two","private":true},{"full_name":"a/three","private":false}]"#
                            .to_owned(),
                    ),
                    "user/repos?per_page=100&sort=pushed&page=3" => Ok(
                        r#"[{"full_name":"a/four","private":true},{"full_name":"a/one","private":false}]"#
                            .to_owned(),
                    ),
                    other => panic!("unexpected page request: {other}"),
                }
            },
            16,
        );
        let repos = client.repos("a").unwrap();
        let names: Vec<&str> = repos.iter().map(|r| r.name.as_str()).collect();
        assert_eq!(names, vec!["a/one", "a/two", "a/three", "a/four"]);
        assert!(!repos[0].private);
        assert!(repos[1].private);
        assert!(!repos[2].private);
        assert!(repos[3].private);
        assert_eq!(calls.lock().unwrap().len(), 4);

        let (empty_client, _) = mock(
            |args, _| {
                if args[0] == "auth" {
                    Ok("t".into())
                } else {
                    Ok(http_ok("[]"))
                }
            },
            16,
        );
        assert_eq!(empty_client.repos("a").unwrap(), Vec::new());

        for bad in [
            "{",
            "{}",
            "[1]",
            "[null]",
            r#"[{"full_name":"a/b"}]"#,
            r#"[{"full_name":"a/..","private":false}]"#,
            r#"[{"full_name":"bad owner/repo","private":false}]"#,
            r#"[{"full_name":"a/b","private":"yes"}]"#,
        ] {
            let (client, _) = mock(
                move |args, _| {
                    if args[0] == "auth" {
                        Ok("t".into())
                    } else {
                        Ok(http_ok(bad))
                    }
                },
                16,
            );
            assert!(
                matches!(client.repos("a"), Err(GhError::Protocol(_))),
                "expected protocol error for {bad}"
            );
        }

        // A response without HTTP headers is treated as a protocol error.
        let (client, _) = mock(
            |args, _| {
                if args[0] == "auth" {
                    Ok("t".into())
                } else {
                    Ok("[]".into())
                }
            },
            16,
        );
        assert!(matches!(client.repos("a"), Err(GhError::Protocol(_))));

        // Malformed pagination hints never silently truncate the list.
        for link in [
            "Link: <https://api.github.com/user/repos?page=abc>; rel=\"last\"\r\n\r\n[]",
            "Link: <https://api.github.com/user/repos?page=2>; rel=\"next\"\r\n\r\n[]",
        ] {
            let response = format!("HTTP/2.0 200 OK\r\n{link}");
            let (client, _) = mock(
                move |args, _| {
                    if args[0] == "auth" {
                        Ok("t".into())
                    } else {
                        Ok(response.clone())
                    }
                },
                16,
            );
            assert!(matches!(client.repos("a"), Err(GhError::Protocol(_))));
        }

        // An error on a later page is surfaced instead of returning a partial list.
        let (client, _) = mock(
            |args, _| {
                if args[0] == "auth" {
                    Ok("t".into())
                } else if args[1] == "--include" {
                    Ok(http_ok_with_last_page(
                        r#"[{"full_name":"a/one","private":false}]"#,
                        2,
                    ))
                } else {
                    Err(GhError::Failed("page 2 failed".into()))
                }
            },
            16,
        );
        assert_eq!(
            client.repos("a").unwrap_err(),
            GhError::Failed("page 2 failed".into())
        );
    }

    #[test]
    fn repos_first_and_remaining_pages_can_be_fetched_separately() {
        let (client, calls) = mock(
            |args, _| {
                if args[0] == "auth" {
                    return Ok("t".into());
                }
                if args[1] == "--include" {
                    return Ok(http_ok_with_last_page(
                        r#"[{"full_name":"a/one","private":false}]"#,
                        2,
                    ));
                }
                assert_eq!(join(args), "api user/repos?per_page=100&sort=pushed&page=2");
                Ok(r#"[{"full_name":"a/two","private":true}]"#.into())
            },
            16,
        );
        let (first, last_page) = client.repos_first_page("a").unwrap();
        assert_eq!(last_page, 2);
        assert_eq!(first.len(), 1);
        assert_eq!(first[0].name, "a/one");
        let rest = client.repos_remaining_pages("a", last_page).unwrap();
        assert_eq!(rest.len(), 1);
        assert_eq!(rest[0].name, "a/two");
        assert!(rest[0].private);
        assert!(client.repos_remaining_pages("a", 1).unwrap().is_empty());
        assert_eq!(calls.lock().unwrap().len(), 4);
    }

    #[test]
    fn runs_parsing_and_pagination_flag() {
        let (client, calls) = mock(
            |args, token| {
                if args[0] == "auth" {
                    return Ok("t".into());
                }
                assert_eq!(token, Some("t"));
                assert_eq!(args[1], "repos/owner/repo/actions/runs?per_page=50&page=2");
                Ok(serde_json::json!({
                    "total_count": 150,
                    "workflow_runs": [run_json(11), {
                        "id": 12,
                        "display_title": "Tag run",
                        "name": "Release",
                        "run_number": 3,
                        "head_branch": null,
                        "event": "workflow_dispatch",
                        "status": "in_progress",
                        "conclusion": null,
                        "run_started_at": "2026-12-31T16:00:00Z",
                        "updated_at": "2026-12-31T16:01:00Z",
                        "html_url": "https://github.com/owner/repo/actions/runs/12"
                    }]
                })
                .to_string())
            },
            16,
        );
        let page = client.runs("one", "owner/repo", 2).unwrap();
        assert_eq!(page.runs.len(), 2);
        assert!(page.more);
        assert_eq!(page.runs[0].branch.as_deref(), Some("main"));
        assert_eq!(page.runs[1].branch, None);
        assert_eq!(page.runs[1].conclusion, None);
        assert_eq!(page.runs[1].event, "workflow_dispatch");
        assert_eq!(calls.lock().unwrap().len(), 2);

        let (client, _) = mock(
            |args, _| {
                if args[0] == "auth" {
                    Ok("t".into())
                } else {
                    Ok(serde_json::json!({"total_count": 100, "workflow_runs": []}).to_string())
                }
            },
            16,
        );
        assert!(!client.runs("one", "owner/repo", 2).unwrap().more);

        for payload in [
            "[]",
            "{\"workflow_runs\":[]}",
            "{\"total_count\":1}",
            "{\"total_count\":-1,\"workflow_runs\":[]}",
            "{\"total_count\":1,\"workflow_runs\":[{\"id\":1}]}",
            "{\"total_count\":1,\"workflow_runs\":[{\"id\":1,\"display_title\":\"t\",\"name\":\"n\",\"run_number\":1,\"head_branch\":5,\"event\":\"push\",\"status\":\"completed\",\"conclusion\":null,\"run_started_at\":\"x\",\"updated_at\":\"y\",\"html_url\":\"z\"}]}",
        ] {
            let payload = payload.to_owned();
            let (client, _) = mock(
                move |args, _| {
                    if args[0] == "auth" {
                        Ok("t".into())
                    } else {
                        Ok(payload.clone())
                    }
                },
                16,
            );
            assert!(matches!(
                client.runs("one", "owner/repo", 1),
                Err(GhError::Protocol(_))
            ));
        }
    }

    fn run_detail_mock() -> (Arc<GithubClient>, Arc<Mutex<Vec<Call>>>) {
        let run_line = format!(
            "{T}FastCi [build] PASS | wall=2.0ms saved=36.1ms | ok=1 cached=5 failed=0 skipped=2"
        );
        let good_log = format!(
            "{}\n{}\n{}",
            stats_line(0, 10, 20.0, 0.0),
            run_line,
            stats_line(10, 10, 20.0, 1.0),
        );
        mock(
            move |args, token| {
                let cmd = join(args);
                if cmd.starts_with("auth token") {
                    return Ok(format!("token-of-{}\n", token_login(args).unwrap()));
                }
                assert_eq!(args[0], "api");
                assert_eq!(token, Some("token-of-one"));
                if args[1] == "repos/owner/repo/actions/runs/777" {
                    return Ok(run_json(777).to_string());
                }
                if args[1] == "--paginate" {
                    assert_eq!(
                        args[3],
                        "repos/owner/repo/actions/runs/777/jobs?per_page=100"
                    );
                    return Ok(serde_json::json!([
                        {"jobs": [
                            job_json(101, "build", "completed", Some("success")),
                            job_json(102, "skipped job", "completed", Some("skipped"))
                        ]},
                        {"jobs": [
                            job_json(103, "running", "in_progress", None),
                            job_json(104, "gone", "completed", Some("failure")),
                            job_json(105, "colored", "completed", Some("success")),
                            job_json(101, "build duplicate", "completed", Some("success"))
                        ]}
                    ])
                    .to_string());
                }
                if args[1].ends_with("/101/logs") {
                    return Ok(good_log.clone());
                }
                if args[1].ends_with("/104/logs") {
                    return Err(GhError::Failed(
                        "gh: Not Found (HTTP 404)\n{\"message\":\"Not Found\"}".into(),
                    ));
                }
                if args[1] == "--allow-escape-sequences" && args[2].ends_with("/105/logs") {
                    return Ok(format!(
                        "{T}Download action repository 'seregonwar/FastCi@v0.5.0' (SHA:abc)"
                    ));
                }
                if args[1].ends_with("/105/logs") {
                    return Err(GhError::Failed(
                        "the response contains terminal escape sequences; pass --allow-escape-sequences to output it anyway".into(),
                    ));
                }
                panic!("unexpected gh call: {args:?}");
            },
            16,
        )
    }

    #[test]
    fn run_detail_parses_jobs_logs_errors_and_retries_escape_sequences() {
        let (client, calls) = run_detail_mock();
        let detail = client.run_detail("one", "owner/repo", 777).unwrap();
        assert_eq!(detail.run.id, 777);
        assert_eq!(detail.run.title, "Fix the build");
        let ids: Vec<u64> = detail.jobs.iter().map(|j| j.id).collect();
        assert_eq!(ids, vec![101, 102, 103, 104, 105]);

        let build = &detail.jobs[0];
        assert_eq!(build.pipelines.len(), 1);
        assert_eq!(build.pipelines[0].name, "build");
        assert_eq!(build.pipelines[0].reused, 5);
        assert!((build.saved_s.unwrap() - 19.0361).abs() < 1e-9);

        let skipped = &detail.jobs[1];
        assert!(!skipped.uses_fastci);
        assert!(skipped.error.is_none());
        assert!(skipped.pipelines.is_empty());
        let running = &detail.jobs[2];
        assert!(running.error.is_none());
        assert!(!running.uses_fastci);
        let gone = &detail.jobs[3];
        assert_eq!(
            gone.error.as_deref(),
            Some("Log no longer available on GitHub.")
        );
        let colored = &detail.jobs[4];
        assert!(colored.error.is_none());
        assert!(colored.uses_fastci);
        assert_eq!(colored.saved_s, None);

        let calls = calls.lock().unwrap();
        assert!(!calls.iter().any(|(args, _)| args
            .iter()
            .any(|a| a.contains("/102/logs") || a.contains("/103/logs"))));
        assert!(calls.iter().any(|(args, token)| {
            args == &vec![
                "api".to_owned(),
                "--allow-escape-sequences".to_owned(),
                "repos/owner/repo/actions/jobs/105/logs".to_owned(),
            ] && token.as_deref() == Some("token-of-one")
        }));
        assert!(calls.iter().all(|(args, token)| {
            if args.first().map(String::as_str) == Some("api") {
                token.is_some()
            } else {
                token.is_none()
            }
        }));
    }

    #[test]
    fn parsed_logs_are_cached_but_failures_are_retried() {
        let detail_key = "repos/owner/repo/actions/runs/777";
        let (client, calls) = mock(
            move |args, _| {
                let cmd = join(args);
                if cmd.starts_with("auth token") {
                    return Ok("token-of-one".into());
                }
                if args[1] == detail_key {
                    return Ok(run_json(777).to_string());
                }
                if args[1] == "--paginate" {
                    return Ok(serde_json::json!([{"jobs": [
                        job_json(201, "build", "completed", Some("success")),
                        job_json(202, "gone", "completed", Some("failure"))
                    ]}])
                    .to_string());
                }
                if args[1].ends_with("/201/logs") {
                    return Ok(format!(
                        "{T}FastCi [x] PASS | wall=1.0ms saved=2.0ms | ok=1 cached=0 failed=0 skipped=0"
                    ));
                }
                if args[1].ends_with("/202/logs") {
                    return Err(GhError::Failed("gh: Gone (HTTP 410)".into()));
                }
                panic!("unexpected {args:?}");
            },
            16,
        );
        let first = client.run_detail("one", "owner/repo", 777).unwrap();
        assert!(
            client.cached_run_detail("one", "owner/repo", 777).is_none(),
            "run detail with a failed job log must not be cached"
        );
        let second = client.run_detail("one", "owner/repo", 777).unwrap();
        assert_eq!(first, second);
        let calls = calls.lock().unwrap();
        let log_201 = calls
            .iter()
            .filter(|(args, _)| args.iter().any(|a| a.ends_with("/201/logs")))
            .count();
        let log_202 = calls
            .iter()
            .filter(|(args, _)| args.iter().any(|a| a.ends_with("/202/logs")))
            .count();
        assert_eq!(log_201, 1, "successful log must be cached");
        assert_eq!(log_202, 2, "failed log is retried");
    }

    #[test]
    fn cache_is_separate_per_account_and_bounded() {
        let log_for = |token: Option<&str>| match token {
            Some("token-of-one") => format!(
                "{T}FastCi [one] PASS | wall=1.0ms saved=2.0ms | ok=1 cached=0 failed=0 skipped=0"
            ),
            Some("token-of-two") => format!(
                "{T}FastCi [two] PASS | wall=1.0ms saved=4.0ms | ok=1 cached=0 failed=0 skipped=0"
            ),
            _ => String::new(),
        };
        let (client, _) = mock(
            move |args, token| {
                if args[0] == "auth" {
                    let login = token_login(args).unwrap();
                    return Ok(format!("token-of-{login}"));
                }
                if args[1].starts_with("repos/owner/repo/actions/runs/1") && args.len() == 2 {
                    return Ok(run_json(1).to_string());
                }
                if args[1] == "--paginate" {
                    return Ok(
                        serde_json::json!([{"jobs": [job_json(9, "build", "completed", Some("success"))]}])
                            .to_string(),
                    );
                }
                if args[1].ends_with("/9/logs") {
                    return Ok(log_for(token));
                }
                panic!("unexpected {args:?}");
            },
            1,
        );
        let one = client.run_detail("one", "owner/repo", 1).unwrap();
        let two = client.run_detail("two", "owner/repo", 1).unwrap();
        assert_eq!(one.jobs[0].pipelines[0].name, "one");
        assert_eq!(two.jobs[0].pipelines[0].name, "two");
    }

    #[test]
    fn api_failures_propagate() {
        let (client, _) = mock(
            |args, _| {
                if args[0] == "auth" {
                    Ok("t".into())
                } else {
                    Err(GhError::Failed("gh: Bad credentials (HTTP 401)".into()))
                }
            },
            16,
        );
        assert_eq!(
            client.runs("a", "a/b", 1).unwrap_err(),
            GhError::Failed("gh: Bad credentials (HTTP 401)".into())
        );
        let (client, _) = mock(
            |args, _| {
                if args[0] == "auth" {
                    Ok("t".into())
                } else if args[1] == "repos/a/b/actions/runs/5" {
                    Ok(run_json(5).to_string())
                } else {
                    Err(GhError::Failed("jobs failed".into()))
                }
            },
            16,
        );
        assert_eq!(
            client.run_detail("a", "a/b", 5).unwrap_err(),
            GhError::Failed("jobs failed".into())
        );
    }

    #[test]
    fn parsed_log_cache_evicts_least_recently_used_and_coalesces_fetches() {
        // Capacity 2: jobs 1, 2, 3 -> job 1 should be evicted; job 3 stays hot.
        let (client, calls) = mock(
            |args, token| {
                let cmd = join(args);
                if cmd.starts_with("auth token") {
                    return Ok("token-of-one".into());
                }
                assert_eq!(token, Some("token-of-one"));
                if let Some(rest) = args[1].strip_prefix("repos/owner/repo/actions/runs/") {
                    let run_id: u64 = rest.parse().unwrap();
                    return Ok(run_json(run_id).to_string());
                }
                if args[1] == "--paginate" {
                    // jobs endpoint embeds the run id in the path at args[3]
                    let run_id = args[3]
                        .split("/actions/runs/")
                        .nth(1)
                        .unwrap()
                        .split('/')
                        .next()
                        .unwrap()
                        .parse::<u64>()
                        .unwrap();
                    return Ok(serde_json::json!([{"jobs": [
                        job_json(run_id * 10, "build", "completed", Some("success"))
                    ]}])
                    .to_string());
                }
                if let Some(job_id) = args[1]
                    .split("/actions/jobs/")
                    .nth(1)
                    .and_then(|rest| rest.strip_suffix("/logs"))
                {
                    let job_num: u64 = job_id.parse().unwrap();
                    std::thread::sleep(Duration::from_millis(30));
                    return Ok(format!(
                        "{T}FastCi [job-{job_num}] PASS | wall=1.0ms saved=2.0ms | ok=1 cached=0 failed=0 skipped=0"
                    ));
                }
                panic!("unexpected {args:?}");
            },
            2,
        );
        // Sequential fetches with capacity 2: 1, 2, 3, then 1 again (miss), 3 (hit).
        client.run_detail("one", "owner/repo", 1).unwrap();
        client.run_detail("one", "owner/repo", 2).unwrap();
        client.run_detail("one", "owner/repo", 3).unwrap();
        client.run_detail("one", "owner/repo", 1).unwrap();
        let third = client.run_detail("one", "owner/repo", 3).unwrap();
        assert_eq!(third.jobs[0].pipelines[0].name, "job-30");
        let log_counts = |job_id: &str| {
            calls
                .lock()
                .unwrap()
                .iter()
                .filter(|(args, _)| args.iter().any(|a| a.ends_with(&format!("/{job_id}/logs"))))
                .count()
        };
        assert_eq!(log_counts("10"), 2, "least recently used entry was evicted");
        assert_eq!(log_counts("20"), 1, "middle entry was fetched once");
        assert_eq!(log_counts("30"), 1, "last entry stayed cached");

        // Concurrent callers for the same job log coalesce into one gh call.
        let (client, calls) = mock(
            |args, _| {
                let cmd = join(args);
                if cmd.starts_with("auth token") {
                    return Ok("token-of-one".into());
                }
                if args[1] == "repos/owner/repo/actions/runs/1" {
                    return Ok(run_json(1).to_string());
                }
                if args[1] == "--paginate" {
                    return Ok(serde_json::json!([{"jobs": [
                        job_json(11, "build", "completed", Some("success"))
                    ]}])
                    .to_string());
                }
                if args[1].ends_with("/11/logs") {
                    std::thread::sleep(Duration::from_millis(80));
                    return Ok(format!(
                        "{T}FastCi [coalesced] PASS | wall=1.0ms saved=2.0ms | ok=1 cached=0 failed=0 skipped=0"
                    ));
                }
                panic!("unexpected {args:?}");
            },
            16,
        );
        let barrier = Arc::new(std::sync::Barrier::new(2));
        let client_a = client.clone();
        let client_b = client.clone();
        let barrier_a = barrier.clone();
        let barrier_b = barrier.clone();
        let handle_a = std::thread::spawn(move || {
            barrier_a.wait();
            client_a.run_detail("one", "owner/repo", 1).unwrap()
        });
        let handle_b = std::thread::spawn(move || {
            barrier_b.wait();
            client_b.run_detail("one", "owner/repo", 1).unwrap()
        });
        let a = handle_a.join().unwrap();
        let b = handle_b.join().unwrap();
        assert_eq!(a.jobs[0].pipelines[0].name, "coalesced");
        assert_eq!(b.jobs[0].pipelines[0].name, "coalesced");
        let log_calls = calls
            .lock()
            .unwrap()
            .iter()
            .filter(|(args, _)| args.iter().any(|a| a.ends_with("/11/logs")))
            .count();
        assert_eq!(log_calls, 1, "concurrent requests must share one log fetch");
    }

    #[test]
    fn command_runner_reports_missing_program_and_timeout() {
        let missing = CommandGhRunner::with_program(
            "fastci-dashboard-definitely-not-installed-xyz",
            Duration::from_secs(1),
        );
        assert_eq!(
            missing.run(&["--version"], None).unwrap_err(),
            GhError::NotInstalled
        );

        #[cfg(windows)]
        let slow = CommandGhRunner::with_program("ping", Duration::from_millis(150));
        #[cfg(windows)]
        let slow_args = ["-n", "6", "127.0.0.1"];
        #[cfg(not(windows))]
        let slow = CommandGhRunner::with_program("sleep", Duration::from_millis(150));
        #[cfg(not(windows))]
        let slow_args = ["5"];
        let started = Instant::now();
        assert_eq!(slow.run(&slow_args, None).unwrap_err(), GhError::Timeout);
        assert!(started.elapsed() < Duration::from_secs(3));

        // A shell that spawns a child inheriting the output pipes must still
        // time out promptly instead of blocking on the reader threads.
        #[cfg(windows)]
        let shell = CommandGhRunner::with_program("cmd", Duration::from_millis(150));
        #[cfg(windows)]
        let shell_args = ["/C", "ping -n 6 127.0.0.1 > nul"];
        #[cfg(not(windows))]
        let shell = CommandGhRunner::with_program("sh", Duration::from_millis(150));
        #[cfg(not(windows))]
        let shell_args = ["-c", "sleep 5"];
        let started = Instant::now();
        assert_eq!(shell.run(&shell_args, None).unwrap_err(), GhError::Timeout);
        assert!(started.elapsed() < Duration::from_secs(3));
    }
}
