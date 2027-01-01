//! Pure UI state and transitions, independent of GPUI so they can be tested
//! deterministically.
//!
//! Every asynchronous request carries the `epoch` it was started in. Any
//! navigation or refresh increments the epoch, so results of an older request
//! are ignored when they arrive (`apply_*` returns `false`). This replaces the
//! browser's `AbortController` with a check that also works for blocking `gh`
//! calls that already finished on a worker thread.

use crate::model::{Account, Repo, RunDetail, RunInfo, RunsPage};

/// The main panel currently shown.
#[derive(Debug, Clone, PartialEq)]
pub enum Screen {
    LoadingAccounts,
    NoAccount,
    LoadingProjects,
    NoProjects,
    ChooseProject,
    LoadingRuns,
    NoRuns,
    Runs,
    LoadingRun,
    RunDetail,
    Error(String),
}

/// The list of runs shown when a repository is selected.
#[derive(Debug, Clone, PartialEq)]
pub struct DashboardState {
    /// Bumped on every navigation or refresh; stale async results are dropped.
    pub epoch: u64,

    pub accounts: Vec<Account>,
    pub accounts_loaded: bool,
    pub accounts_loading: bool,
    pub accounts_error: Option<String>,
    pub selected_account: Option<String>,

    pub repos: Vec<Repo>,
    pub repos_loading: bool,
    pub repos_refreshing: bool,
    pub repos_error: Option<String>,
    pub repos_refresh_error: Option<String>,
    pub repos_loading_more: bool,
    pub repos_more_error: Option<String>,
    pub repos_generation: u64,
    pub selected_repo: Option<String>,

    pub runs: Vec<RunInfo>,
    pub runs_loading: bool,
    pub runs_error: Option<String>,
    pub runs_loaded_for: Option<(String, String)>,
    pub runs_page: u32,
    pub runs_more: bool,
    pub runs_loading_more: bool,
    pub runs_more_error: Option<String>,

    pub selected_run: Option<u64>,
    pub detail: Option<RunDetail>,
    pub detail_loading: bool,
    pub detail_error: Option<String>,
}

impl Default for DashboardState {
    fn default() -> Self {
        Self {
            epoch: 0,
            accounts: Vec::new(),
            accounts_loaded: false,
            accounts_loading: false,
            accounts_error: None,
            selected_account: None,
            repos: Vec::new(),
            repos_loading: false,
            repos_refreshing: false,
            repos_error: None,
            repos_refresh_error: None,
            repos_loading_more: false,
            repos_more_error: None,
            repos_generation: 0,
            selected_repo: None,
            runs: Vec::new(),
            runs_loading: false,
            runs_error: None,
            runs_loaded_for: None,
            runs_page: 0,
            runs_more: false,
            runs_loading_more: false,
            runs_more_error: None,
            selected_run: None,
            detail: None,
            detail_loading: false,
            detail_error: None,
        }
    }
}

/// GitHub owner/repository names are case-insensitive, while API and local
/// git remotes may report different casing for the same repository.
fn same_repo_name(a: &str, b: &str) -> bool {
    a.eq_ignore_ascii_case(b)
}

fn scope_matches(loaded: Option<&(String, String)>, login: &str, repo: &str) -> bool {
    loaded.is_some_and(|(loaded_login, loaded_repo)| {
        loaded_login == login && same_repo_name(loaded_repo, repo)
    })
}

impl DashboardState {
    pub fn new() -> Self {
        Self::default()
    }

    fn clear_runs(&mut self) {
        self.runs.clear();
        self.runs_loading = false;
        self.runs_error = None;
        self.runs_loaded_for = None;
        self.runs_page = 0;
        self.runs_more = false;
        self.runs_loading_more = false;
        self.runs_more_error = None;
    }

    fn clear_detail(&mut self) {
        self.detail = None;
        self.detail_loading = false;
        self.detail_error = None;
    }

    fn reset_repos(&mut self) {
        self.repos.clear();
        self.repos_loading = false;
        self.repos_refreshing = false;
        self.repos_error = None;
        self.repos_refresh_error = None;
        self.repos_loading_more = false;
        self.repos_more_error = None;
        self.repos_generation = self.repos_generation.wrapping_add(1);
    }

    fn clear_repo_selection(&mut self) {
        self.selected_repo = None;
        self.selected_run = None;
        self.clear_runs();
        self.clear_detail();
    }

    /// The account currently shown: the explicitly selected one, else the
    /// active `gh` account, else the first stored account.
    pub fn current_account(&self) -> Option<&Account> {
        self.selected_account
            .as_deref()
            .and_then(|login| self.accounts.iter().find(|a| a.login == login))
            .or_else(|| self.accounts.iter().find(|a| a.active))
            .or_else(|| self.accounts.first())
    }

    pub fn current_login(&self) -> Option<String> {
        self.current_account().map(|account| account.login.clone())
    }

    pub fn current_scope(&self) -> Option<(String, String)> {
        Some((self.current_login()?, self.selected_repo.clone()?))
    }

    /// Window / header title, matching the old page's `<h1>`.
    pub fn title(&self) -> String {
        if !self.accounts_loaded || self.accounts_loading || self.accounts_error.is_some() {
            return "FastCi".to_owned();
        }
        let Some(login) = self.current_login() else {
            return "FastCi".to_owned();
        };
        match &self.selected_repo {
            Some(repo) if !self.repos_loading && self.repos_error.is_none() => repo.clone(),
            _ => login,
        }
    }

    pub fn screen(&self) -> Screen {
        if self.accounts_loading || !self.accounts_loaded {
            if let Some(error) = &self.accounts_error {
                if !self.accounts_loading {
                    return Screen::Error(error.clone());
                }
            }
            return Screen::LoadingAccounts;
        }
        if let Some(error) = &self.accounts_error {
            return Screen::Error(error.clone());
        }
        if self.accounts.is_empty() || self.current_login().is_none() {
            return Screen::NoAccount;
        }
        if self.repos_loading {
            return Screen::LoadingProjects;
        }
        if let Some(error) = &self.repos_error {
            return Screen::Error(error.clone());
        }
        let Some(repo) = &self.selected_repo else {
            return if self.repos.is_empty() {
                Screen::NoProjects
            } else {
                Screen::ChooseProject
            };
        };
        if self.runs_loading {
            return Screen::LoadingRuns;
        }
        if let Some(error) = &self.runs_error {
            return Screen::Error(error.clone());
        }
        if self.selected_run.is_none() {
            let Some(login) = self.current_login() else {
                return Screen::NoAccount;
            };
            if !scope_matches(self.runs_loaded_for.as_ref(), &login, repo) {
                return Screen::LoadingRuns;
            }
            return if self.runs.is_empty() {
                Screen::NoRuns
            } else {
                Screen::Runs
            };
        }
        if self.detail_loading {
            return Screen::LoadingRun;
        }
        if let Some(error) = &self.detail_error {
            return Screen::Error(error.clone());
        }
        match &self.detail {
            Some(detail) if Some(detail.run.id) == self.selected_run => Screen::RunDetail,
            _ => Screen::LoadingRun,
        }
    }

    pub fn filtered_repos<'a>(&'a self, filter: &str) -> Vec<&'a Repo> {
        let needle = filter.trim().to_lowercase();
        self.repos
            .iter()
            .filter(|repo| needle.is_empty() || repo.name.to_lowercase().contains(&needle))
            .collect()
    }

    /// Starts a full refresh, keeping the current selection so that a refresh
    /// reloads the same repository and run.
    pub fn begin_refresh(&mut self) -> u64 {
        self.epoch += 1;
        self.accounts_loading = true;
        self.accounts_error = None;
        self.reset_repos();
        self.clear_runs();
        self.clear_detail();
        self.epoch
    }

    pub fn apply_accounts(&mut self, epoch: u64, result: Result<Vec<Account>, String>) -> bool {
        if epoch != self.epoch {
            return false;
        }
        self.accounts_loading = false;
        match result {
            Err(error) => {
                self.accounts_error = Some(error);
            }
            Ok(accounts) => {
                self.accounts = accounts;
                self.accounts_loaded = true;
                self.accounts_error = None;
                if self.accounts.is_empty() {
                    self.selected_account = None;
                    self.clear_repo_selection();
                    return true;
                }
                let resolved = self
                    .selected_account
                    .as_deref()
                    .and_then(|login| self.accounts.iter().find(|a| a.login == login))
                    .or_else(|| self.accounts.iter().find(|a| a.active))
                    .or_else(|| self.accounts.first())
                    .map(|account| account.login.clone())
                    .expect("accounts is not empty");
                if self.selected_account.as_deref() != Some(resolved.as_str()) {
                    self.selected_account = Some(resolved);
                    self.clear_repo_selection();
                }
            }
        }
        true
    }

    pub fn begin_repos_load(&mut self, epoch: u64, login: &str) -> bool {
        if epoch != self.epoch
            || self.current_login().as_deref() != Some(login)
            || self.selected_account.is_none()
        {
            return false;
        }
        self.repos_loading = true;
        self.repos_refreshing = false;
        self.repos_error = None;
        self.repos_refresh_error = None;
        self.repos_loading_more = false;
        self.repos_more_error = None;
        self.repos_generation = self.repos_generation.wrapping_add(1);
        self.repos.clear();
        true
    }

    /// Starts a repository load that can display a cached list immediately
    /// while the network refresh runs in the background.
    pub fn begin_repos_load_cached(
        &mut self,
        epoch: u64,
        login: &str,
        cached: Option<Vec<Repo>>,
    ) -> bool {
        if !self.begin_repos_load(epoch, login) {
            return false;
        }
        if let Some(repos) = cached {
            self.repos = repos;
            self.repos_loading = false;
            self.repos_refreshing = true;
        }
        true
    }

    /// Shows local clones found on disk while a first network load is still in
    /// flight. The pending network result is accepted because the load stays
    /// in the refreshing state.
    pub fn prime_repos_from_local(&mut self, login: &str, repos: Vec<Repo>) -> bool {
        if self.current_login().as_deref() != Some(login)
            || !self.repos_loading
            || !self.repos.is_empty()
            || repos.is_empty()
        {
            return false;
        }
        self.repos = repos;
        self.repos_loading = false;
        self.repos_refreshing = true;
        self.repos_error = None;
        self.repos_refresh_error = None;
        true
    }

    pub fn apply_repos(
        &mut self,
        epoch: u64,
        login: &str,
        result: Result<Vec<Repo>, String>,
    ) -> bool {
        if epoch != self.epoch || self.current_login().as_deref() != Some(login) {
            return false;
        }
        self.repos_loading = false;
        self.repos_refreshing = false;
        self.repos_refresh_error = None;
        self.repos_loading_more = false;
        self.repos_more_error = None;
        match result {
            Err(error) => {
                self.repos_error = Some(error);
            }
            Ok(repos) => {
                self.repos = repos;
                self.repos_error = None;
                if let Some(selected) = &self.selected_repo {
                    if !self
                        .repos
                        .iter()
                        .any(|repo| same_repo_name(&repo.name, selected))
                    {
                        self.clear_repo_selection();
                    }
                }
            }
        }
        true
    }

    /// Applies the first page of repositories so the UI can show projects
    /// immediately while the remaining pages load in the background.
    pub fn apply_repos_first_page(
        &mut self,
        epoch: u64,
        login: &str,
        has_more: bool,
        result: Result<Vec<Repo>, String>,
    ) -> bool {
        if epoch != self.epoch || self.current_login().as_deref() != Some(login) {
            return false;
        }
        self.apply_repos_first_page_inner(has_more, result)
    }

    /// Generation-keyed variant used by the app: selecting a project from a
    /// cached list changes the navigation epoch but must not cancel the
    /// background refresh of the same account's repository list.
    pub fn apply_repos_refresh_first_page(
        &mut self,
        generation: u64,
        login: &str,
        has_more: bool,
        result: Result<Vec<Repo>, String>,
    ) -> bool {
        if self.repos_generation != generation
            || self.current_login().as_deref() != Some(login)
            || (!self.repos_loading && !self.repos_refreshing)
        {
            return false;
        }
        self.apply_repos_first_page_inner(has_more, result)
    }

    fn apply_repos_first_page_inner(
        &mut self,
        has_more: bool,
        result: Result<Vec<Repo>, String>,
    ) -> bool {
        let was_refreshing_cache = self.repos_refreshing && !self.repos.is_empty();
        self.repos_loading = false;
        self.repos_refreshing = false;
        self.repos_refresh_error = None;
        match result {
            Err(error) => {
                self.repos_loading_more = false;
                if was_refreshing_cache {
                    // Keep showing the cached list and report the failed
                    // background refresh non-fatally.
                    self.repos_refresh_error = Some(error);
                } else {
                    self.repos_error = Some(error);
                }
            }
            Ok(repos) => {
                self.repos = repos;
                self.repos_error = None;
                self.repos_loading_more = has_more;
                self.repos_more_error = None;
                if !has_more {
                    if let Some(selected) = &self.selected_repo {
                        if !self
                            .repos
                            .iter()
                            .any(|repo| same_repo_name(&repo.name, selected))
                        {
                            self.clear_repo_selection();
                        }
                    }
                }
                // Keep a previously selected repository even if it lives on a
                // later page; the remaining pages will confirm or drop it.
            }
        }
        true
    }

    /// Merges the remaining repository pages into the list. Keyed by the
    /// repository-load generation rather than the navigation epoch so
    /// selecting a project from the first page does not cancel the merge.
    pub fn apply_more_repos(
        &mut self,
        generation: u64,
        login: &str,
        result: Result<Vec<Repo>, String>,
    ) -> bool {
        if self.repos_generation != generation
            || self.current_login().as_deref() != Some(login)
            || !self.repos_loading_more
        {
            return false;
        }
        self.repos_loading_more = false;
        match result {
            Err(error) => {
                self.repos_more_error = Some(error);
            }
            Ok(more) => {
                self.repos_more_error = None;
                let mut seen: std::collections::HashSet<String> = self
                    .repos
                    .iter()
                    .map(|repo| repo.name.to_lowercase())
                    .collect();
                for repo in more {
                    if seen.insert(repo.name.to_lowercase()) {
                        self.repos.push(repo);
                    }
                }
                if let Some(selected) = &self.selected_repo {
                    if !self
                        .repos
                        .iter()
                        .any(|repo| same_repo_name(&repo.name, selected))
                    {
                        self.clear_repo_selection();
                    }
                }
            }
        }
        true
    }

    pub fn select_account(&mut self, login: &str) -> Option<u64> {
        if !self.accounts.iter().any(|account| account.login == login) {
            return None;
        }
        self.epoch += 1;
        self.selected_account = Some(login.to_owned());
        self.reset_repos();
        self.clear_repo_selection();
        Some(self.epoch)
    }

    pub fn select_repo(&mut self, full_name: &str) -> Option<u64> {
        if self.current_login().is_none() {
            return None;
        }
        let canonical = self
            .repos
            .iter()
            .find(|repo| same_repo_name(&repo.name, full_name))?
            .name
            .clone();
        self.epoch += 1;
        self.selected_repo = Some(canonical);
        self.selected_run = None;
        self.clear_runs();
        self.clear_detail();
        Some(self.epoch)
    }

    pub fn begin_runs_load(&mut self, epoch: u64, login: &str, repo: &str) -> bool {
        if epoch != self.epoch
            || self.selected_account.as_deref() != Some(login)
            || !self
                .selected_repo
                .as_deref()
                .is_some_and(|selected| same_repo_name(selected, repo))
        {
            return false;
        }
        self.runs_loading = true;
        self.runs_error = None;
        self.runs.clear();
        self.runs_loaded_for = None;
        self.runs_page = 0;
        self.runs_more = false;
        self.runs_loading_more = false;
        self.runs_more_error = None;
        true
    }

    pub fn apply_runs(
        &mut self,
        epoch: u64,
        login: &str,
        repo: &str,
        result: Result<RunsPage, String>,
    ) -> bool {
        if epoch != self.epoch
            || self.selected_account.as_deref() != Some(login)
            || !self
                .selected_repo
                .as_deref()
                .is_some_and(|selected| same_repo_name(selected, repo))
        {
            return false;
        }
        self.runs_loading = false;
        match result {
            Err(error) => {
                self.runs_error = Some(error);
                self.runs_loaded_for = None;
            }
            Ok(page) => {
                self.runs = page.runs;
                self.runs_page = 1;
                self.runs_more = page.more;
                self.runs_loaded_for = Some((login.to_owned(), repo.to_owned()));
                self.runs_error = None;
            }
        }
        true
    }

    /// Merges a refreshed first runs page into an already displayed list
    /// without discarding extra loaded pages or changing the selected run.
    pub fn apply_runs_refresh(
        &mut self,
        login: &str,
        repo: &str,
        result: Result<RunsPage, String>,
    ) -> bool {
        let scope = (login.to_owned(), repo.to_owned());
        if self.current_login().as_deref() != Some(login)
            || !self
                .selected_repo
                .as_deref()
                .is_some_and(|selected| same_repo_name(selected, repo))
            || !scope_matches(self.runs_loaded_for.as_ref(), login, repo)
        {
            return false;
        }
        match result {
            Err(error) => {
                if self.runs.is_empty() {
                    self.runs_error = Some(error);
                    self.runs_loaded_for = None;
                }
            }
            Ok(page) => {
                let mut merged = page.runs;
                let fresh_ids: std::collections::HashSet<u64> =
                    merged.iter().map(|run| run.id).collect();
                for existing in &self.runs {
                    if !fresh_ids.contains(&existing.id) {
                        merged.push(existing.clone());
                    }
                }
                self.runs = merged;
                self.runs_page = self.runs_page.max(1);
                if self.runs_page == 1 {
                    self.runs_more = page.more;
                }
                self.runs_error = None;
                self.runs_loaded_for = Some(scope);
            }
        }
        true
    }

    /// Requests the next page of runs. Returns `(epoch, page, login, repo)`.
    pub fn begin_more_runs(&mut self) -> Option<(u64, u32, String, String)> {
        if !self.runs_more || self.runs_loading || self.runs_loading_more || self.runs_page >= 9999
        {
            return None;
        }
        let login = self.current_login()?;
        let repo = self.selected_repo.clone()?;
        if !scope_matches(self.runs_loaded_for.as_ref(), &login, &repo) {
            return None;
        }
        self.runs_loading_more = true;
        self.runs_more_error = None;
        Some((self.epoch, self.runs_page + 1, login, repo))
    }

    pub fn apply_more_runs(
        &mut self,
        epoch: u64,
        login: &str,
        repo: &str,
        page_number: u32,
        result: Result<RunsPage, String>,
    ) -> bool {
        if epoch != self.epoch
            || self.selected_account.as_deref() != Some(login)
            || !self
                .selected_repo
                .as_deref()
                .is_some_and(|selected| same_repo_name(selected, repo))
            || !scope_matches(self.runs_loaded_for.as_ref(), login, repo)
        {
            return false;
        }
        self.runs_loading_more = false;
        match result {
            Err(error) => {
                self.runs_more_error = Some(error);
            }
            Ok(page) => {
                if page_number > self.runs_page {
                    for run in page.runs {
                        if !self.runs.iter().any(|existing| existing.id == run.id) {
                            self.runs.push(run);
                        }
                    }
                    self.runs_page = page_number;
                    self.runs_more = page.more && page_number < 9999;
                    self.runs_more_error = None;
                }
            }
        }
        true
    }

    pub fn open_run(&mut self, id: u64) -> Option<u64> {
        let login = self.current_login()?;
        let repo = self.selected_repo.clone()?;
        if !scope_matches(self.runs_loaded_for.as_ref(), &login, &repo) {
            return None;
        }
        if !self.runs.iter().any(|run| run.id == id) {
            return None;
        }
        self.epoch += 1;
        self.selected_run = Some(id);
        self.runs_loading_more = false;
        self.runs_more_error = None;
        self.clear_detail();
        Some(self.epoch)
    }

    /// Returns `(epoch, login, repo, run_id)` for a detail load.
    pub fn begin_detail_load(&mut self, epoch: u64) -> Option<(String, String, u64)> {
        if epoch != self.epoch {
            return None;
        }
        let login = self.current_login()?;
        let repo = self.selected_repo.clone()?;
        let run = self.selected_run?;
        self.detail_loading = true;
        self.detail_error = None;
        self.detail = None;
        Some((login, repo, run))
    }

    pub fn apply_detail(
        &mut self,
        epoch: u64,
        login: &str,
        repo: &str,
        run_id: u64,
        result: Result<RunDetail, String>,
    ) -> bool {
        if epoch != self.epoch
            || self.selected_account.as_deref() != Some(login)
            || !self
                .selected_repo
                .as_deref()
                .is_some_and(|selected| same_repo_name(selected, repo))
            || self.selected_run != Some(run_id)
        {
            return false;
        }
        self.detail_loading = false;
        match result {
            Err(error) => {
                self.detail = None;
                self.detail_error = Some(error);
            }
            Ok(detail) => {
                if detail.run.id != run_id {
                    self.detail = None;
                    self.detail_error = Some("GitHub returned a different run.".to_owned());
                } else {
                    self.detail = Some(detail);
                    self.detail_error = None;
                }
            }
        }
        true
    }

    /// Silently replaces a displayed run detail after a background refresh.
    /// Errors and mismatched runs keep the previously shown detail visible.
    pub fn apply_detail_refresh(
        &mut self,
        epoch: u64,
        login: &str,
        repo: &str,
        run_id: u64,
        result: Result<RunDetail, String>,
    ) -> bool {
        if epoch != self.epoch
            || self.selected_account.as_deref() != Some(login)
            || !self
                .selected_repo
                .as_deref()
                .is_some_and(|selected| same_repo_name(selected, repo))
            || self.selected_run != Some(run_id)
        {
            return false;
        }
        if let Ok(detail) = result {
            if detail.run.id == run_id {
                self.detail = Some(detail);
                self.detail_error = None;
                self.detail_loading = false;
            }
        }
        true
    }

    /// Leaves the run detail view. Returns `Some(epoch)` when the runs list is
    /// not loaded for the current repository and must be fetched.
    pub fn back_to_runs(&mut self) -> Option<u64> {
        if self.selected_run.is_none() {
            return None;
        }
        self.epoch += 1;
        self.selected_run = None;
        self.clear_detail();
        let Some(login) = self.current_login() else {
            return Some(self.epoch);
        };
        let Some(repo) = self.selected_repo.clone() else {
            return Some(self.epoch);
        };
        let loaded = scope_matches(self.runs_loaded_for.as_ref(), &login, &repo);
        if loaded && self.runs_error.is_none() && !self.runs_loading {
            None
        } else {
            Some(self.epoch)
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::model::{CacheDelta, CacheWork, Job, Pipeline, RawJob};
    use std::collections::BTreeMap;

    fn accounts() -> Vec<Account> {
        vec![
            Account {
                login: "one".into(),
                active: false,
                ok: true,
            },
            Account {
                login: "two".into(),
                active: true,
                ok: true,
            },
        ]
    }

    fn repos() -> Vec<Repo> {
        vec![
            Repo {
                name: "one/alpha".into(),
                private: false,
            },
            Repo {
                name: "one/beta".into(),
                private: true,
            },
        ]
    }

    fn run(id: u64) -> RunInfo {
        RunInfo {
            id,
            title: format!("Run {id}"),
            workflow: "CI".into(),
            number: id,
            branch: Some("main".into()),
            event: "push".into(),
            status: "completed".into(),
            conclusion: Some("success".into()),
            started: "2026-12-31T16:00:00Z".into(),
            updated: "2026-12-31T16:00:10Z".into(),
            url: format!("https://github.com/one/alpha/actions/runs/{id}"),
        }
    }

    fn job(id: u64, saved_s: Option<f64>) -> Job {
        let mut job = Job::from_raw(RawJob {
            id,
            name: format!("job {id}"),
            status: "completed".into(),
            conclusion: Some("success".into()),
            started: Some("2026-12-31T16:00:00Z".into()),
            completed: Some("2026-12-31T16:00:10Z".into()),
            url: "https://github.com/one/alpha/actions/runs/1/job/1".into(),
        });
        job.saved_s = saved_s;
        job
    }

    fn detail(run_id: u64, jobs: Vec<Job>) -> RunDetail {
        RunDetail {
            run: run(run_id),
            jobs,
        }
    }

    fn loaded_state() -> DashboardState {
        let mut state = DashboardState::new();
        let epoch = state.begin_refresh();
        assert!(state.apply_accounts(epoch, Ok(accounts())));
        assert!(state.begin_repos_load(epoch, "two"));
        assert!(state.apply_repos(
            epoch,
            "two",
            Ok(vec![Repo {
                name: "two/alpha".into(),
                private: false,
            }])
        ));
        assert_eq!(state.selected_account.as_deref(), Some("two"));
        assert_eq!(state.selected_repo, None);
        state
    }

    #[test]
    fn initial_screen_and_accounts_loading() {
        let mut state = DashboardState::new();
        assert_eq!(state.screen(), Screen::LoadingAccounts);
        let epoch = state.begin_refresh();
        assert_eq!(state.screen(), Screen::LoadingAccounts);
        assert!(!state.apply_accounts(epoch + 99, Ok(accounts())));
        assert_eq!(state.screen(), Screen::LoadingAccounts);
        assert!(state.apply_accounts(epoch, Ok(accounts())));
        assert!(state.begin_repos_load(epoch, "two"));
        assert_eq!(state.screen(), Screen::LoadingProjects);
    }

    #[test]
    fn initial_account_selection_prefers_active_then_first() {
        let mut state = DashboardState::new();
        let epoch = state.begin_refresh();
        assert!(state.apply_accounts(epoch, Ok(accounts())));
        assert_eq!(state.selected_account.as_deref(), Some("two"));
        assert_eq!(state.title(), "two");

        let mut state = DashboardState::new();
        let epoch = state.begin_refresh();
        let no_active: Vec<Account> = accounts()
            .into_iter()
            .map(|a| Account { active: false, ..a })
            .collect();
        assert!(state.apply_accounts(epoch, Ok(no_active)));
        assert_eq!(state.selected_account.as_deref(), Some("one"));

        let mut state = DashboardState::new();
        let epoch = state.begin_refresh();
        assert!(state.apply_accounts(epoch, Ok(Vec::new())));
        assert_eq!(state.screen(), Screen::NoAccount);
        assert_eq!(state.title(), "FastCi");
        assert_eq!(state.selected_account, None);
    }

    #[test]
    fn account_errors_and_fallback_on_refresh() {
        let mut state = DashboardState::new();
        let epoch = state.begin_refresh();
        assert!(state.apply_accounts(epoch, Err("gh failed".into())));
        assert_eq!(state.screen(), Screen::Error("gh failed".into()));
        assert_eq!(state.title(), "FastCi");

        let mut state = loaded_state();
        let epoch = state.begin_refresh();
        assert_eq!(state.screen(), Screen::LoadingAccounts);
        let only_two = vec![Account {
            login: "two".into(),
            active: false,
            ok: true,
        }];
        assert!(state.apply_accounts(epoch, Ok(only_two)));
        assert_eq!(state.selected_account.as_deref(), Some("two"));

        let epoch = state.begin_refresh();
        assert!(state.apply_accounts(
            epoch,
            Ok(vec![Account {
                login: "one".into(),
                active: true,
                ok: true,
            }])
        ));
        assert_eq!(state.selected_account.as_deref(), Some("one"));
        assert_eq!(state.selected_repo, None);
        assert!(state.begin_repos_load(epoch, "one"));
        assert_eq!(state.screen(), Screen::LoadingProjects);
    }

    #[test]
    fn repo_selection_and_filtering() {
        let mut state = DashboardState::new();
        let epoch = state.begin_refresh();
        assert!(state.apply_accounts(epoch, Ok(accounts())));
        assert!(state.begin_repos_load(epoch, "two"));
        assert!(state.apply_repos(
            epoch,
            "two",
            Ok(vec![
                Repo {
                    name: "two/alpha".into(),
                    private: false,
                },
                Repo {
                    name: "two/Beta".into(),
                    private: true,
                },
            ])
        ));
        assert_eq!(state.screen(), Screen::ChooseProject);
        let names: Vec<&str> = state
            .filtered_repos("  ALP ")
            .iter()
            .map(|repo| repo.name.as_str())
            .collect();
        assert_eq!(names, vec!["two/alpha"]);
        assert_eq!(state.filtered_repos("").len(), 2);
        assert!(state.filtered_repos("missing").is_empty());

        let epoch = state.select_repo("two/alpha").unwrap();
        assert_eq!(state.screen(), Screen::LoadingRuns);
        assert!(!state.runs_loading);
        assert!(state.begin_runs_load(epoch, "two", "two/alpha"));
        assert_eq!(state.screen(), Screen::LoadingRuns);
        assert!(state.apply_runs(
            epoch,
            "two",
            "two/alpha",
            Ok(RunsPage {
                runs: vec![run(1), run(2)],
                more: true,
            })
        ));
        assert_eq!(state.screen(), Screen::Runs);
        assert_eq!(state.title(), "two/alpha");
        assert!(state.select_repo("other/repo").is_none());
    }

    #[test]
    fn repos_error_and_stale_results() {
        let mut state = DashboardState::new();
        let epoch = state.begin_refresh();
        assert!(state.apply_accounts(epoch, Ok(accounts())));
        assert!(state.begin_repos_load(epoch, "two"));
        assert!(state.apply_repos(epoch, "two", Err("no network".into())));
        assert_eq!(state.screen(), Screen::Error("no network".into()));
        assert!(!state.begin_repos_load(epoch + 1, "two"));
        assert!(!state.apply_repos(epoch + 1, "two", Ok(repos())));

        assert!(state.begin_repos_load(epoch, "two"));
        let new_epoch = state.select_account("one").unwrap();
        assert!(!state.apply_repos(epoch, "two", Ok(repos())));
        assert!(state.begin_repos_load(new_epoch, "one"));
        assert!(state.apply_repos(new_epoch, "one", Ok(repos())));
        assert_eq!(state.selected_account.as_deref(), Some("one"));
        assert_eq!(state.screen(), Screen::ChooseProject);
    }

    #[test]
    fn refresh_keeps_repo_and_run_when_still_present() {
        let mut state = loaded_state();
        let epoch = state.select_repo("two/alpha").expect("repo exists");
        assert!(state.begin_runs_load(epoch, "two", "two/alpha"));
        assert!(state.apply_runs(
            epoch,
            "two",
            "two/alpha",
            Ok(RunsPage {
                runs: vec![run(10)],
                more: false,
            })
        ));
        let epoch = state.open_run(10).unwrap();
        let (login, repo, run_id) = state.begin_detail_load(epoch).unwrap();
        assert_eq!(
            (login.as_str(), repo.as_str(), run_id),
            ("two", "two/alpha", 10)
        );
        assert!(state.apply_detail(
            epoch,
            &login,
            &repo,
            run_id,
            Ok(detail(10, vec![job(1, Some(5.0))]))
        ));
        assert_eq!(state.screen(), Screen::RunDetail);

        let refresh_epoch = state.begin_refresh();
        assert_eq!(state.selected_repo.as_deref(), Some("two/alpha"));
        assert_eq!(state.selected_run, Some(10));
        assert!(state.apply_accounts(refresh_epoch, Ok(accounts())));
        assert!(state.begin_repos_load(refresh_epoch, "two"));
        assert!(state.apply_repos(
            refresh_epoch,
            "two",
            Ok(vec![Repo {
                name: "two/alpha".into(),
                private: false,
            }])
        ));
        assert_eq!(state.selected_repo.as_deref(), Some("two/alpha"));
        assert_eq!(state.selected_run, Some(10));
        assert_eq!(state.screen(), Screen::LoadingRun);
        let (login, repo, run_id) = state.begin_detail_load(refresh_epoch).unwrap();
        assert_eq!(
            (login.as_str(), repo.as_str(), run_id),
            ("two", "two/alpha", 10)
        );

        let refresh_epoch = state.begin_refresh();
        assert!(state.apply_accounts(refresh_epoch, Ok(accounts())));
        assert!(state.begin_repos_load(refresh_epoch, "two"));
        assert!(state.apply_repos(
            refresh_epoch,
            "two",
            Ok(vec![Repo {
                name: "two/other".into(),
                private: false,
            }])
        ));
        assert_eq!(state.selected_repo, None);
        assert_eq!(state.selected_run, None);
        assert_eq!(state.screen(), Screen::ChooseProject);
    }

    #[test]
    fn runs_loading_more_dedupes_and_recovers_from_errors() {
        let mut state = loaded_state();
        let epoch = state.select_repo("two/alpha").unwrap();
        assert!(state.begin_runs_load(epoch, "two", "two/alpha"));
        assert!(state.apply_runs(
            epoch,
            "two",
            "two/alpha",
            Ok(RunsPage {
                runs: vec![run(3), run(2)],
                more: true,
            })
        ));
        let (req_epoch, page, login, repo) = state.begin_more_runs().unwrap();
        assert_eq!(
            (req_epoch, page, login.as_str(), repo.as_str()),
            (epoch, 2, "two", "two/alpha")
        );
        assert!(state.begin_more_runs().is_none());
        assert!(state.apply_more_runs(epoch, "two", "two/alpha", 2, Err("rate limited".into())));
        assert_eq!(state.runs_more_error.as_deref(), Some("rate limited"));
        assert_eq!(state.runs.len(), 2);
        assert!(state.runs_more);

        let (_, page, login, repo) = state.begin_more_runs().unwrap();
        assert_eq!(page, 2);
        assert!(state.apply_more_runs(
            epoch,
            &login,
            &repo,
            page,
            Ok(RunsPage {
                runs: vec![run(2), run(1)],
                more: false,
            })
        ));
        let ids: Vec<u64> = state.runs.iter().map(|r| r.id).collect();
        assert_eq!(ids, vec![3, 2, 1]);
        assert_eq!(state.runs_page, 2);
        assert!(!state.runs_more);
        assert!(state.runs_more_error.is_none());
        assert!(state.begin_more_runs().is_none());

        let new_epoch = state.select_repo("two/alpha").unwrap();
        assert!(state.begin_runs_load(new_epoch, "two", "two/alpha"));
        assert!(state.apply_runs(
            new_epoch,
            "two",
            "two/alpha",
            Ok(RunsPage {
                runs: vec![run(5)],
                more: true,
            })
        ));
        let _ = state.begin_more_runs().unwrap();
        assert!(state.back_to_runs().is_none());
        assert!(!state.apply_more_runs(
            epoch,
            "two",
            "two/alpha",
            2,
            Ok(RunsPage {
                runs: vec![run(99)],
                more: false
            }),
        ));
        assert_eq!(state.runs.iter().map(|r| r.id).collect::<Vec<_>>(), vec![5]);
    }

    #[test]
    fn opening_a_run_during_load_more_does_not_wedge_the_button() {
        let mut state = loaded_state();
        let epoch = state.select_repo("two/alpha").unwrap();
        assert!(state.begin_runs_load(epoch, "two", "two/alpha"));
        assert!(state.apply_runs(
            epoch,
            "two",
            "two/alpha",
            Ok(RunsPage {
                runs: vec![run(1), run(2)],
                more: true,
            })
        ));
        let _ = state.begin_more_runs().unwrap();
        assert!(state.runs_loading_more);
        let open_epoch = state.open_run(1).unwrap();
        assert!(!state.runs_loading_more);
        assert_eq!(state.begin_detail_load(open_epoch).map(|_| ()), Some(()));
        assert_eq!(state.back_to_runs(), None);
        assert!(!state.runs_loading_more);
        // Load more works again after coming back.
        let (next_epoch, page, login, repo) = state.begin_more_runs().expect("can load more again");
        assert_eq!(page, 2);
        assert!(state.apply_more_runs(
            next_epoch,
            &login,
            &repo,
            page,
            Ok(RunsPage {
                runs: vec![run(3)],
                more: false,
            })
        ));
        assert_eq!(state.runs.len(), 3);
    }

    #[test]
    fn progressive_repos_merge_pages_keep_selection_and_reject_stale_results() {
        let repo = |name: &str, private: bool| Repo {
            name: name.into(),
            private,
        };
        let mut state = DashboardState::new();
        let epoch = state.begin_refresh();
        assert!(state.apply_accounts(epoch, Ok(accounts())));
        assert!(state.begin_repos_load(epoch, "two"));
        let generation = state.repos_generation;
        assert!(state.apply_repos_first_page(
            epoch,
            "two",
            true,
            Ok(vec![repo("two/alpha", false), repo("two/beta", true)])
        ));
        assert_eq!(state.screen(), Screen::ChooseProject);
        assert!(state.repos_loading_more);
        assert_eq!(state.repos.len(), 2);
        assert!(!state.apply_repos_first_page(epoch + 1, "two", false, Ok(Vec::new())));

        // Selecting a repo from the first page bumps the navigation epoch but
        // must not cancel the background merge of later pages.
        let run_epoch = state.select_repo("two/alpha").unwrap();
        assert!(state.begin_runs_load(run_epoch, "two", "two/alpha"));
        assert!(state.apply_more_repos(
            generation,
            "two",
            Ok(vec![repo("two/alpha", false), repo("two/gamma", true),])
        ));
        let names: Vec<&str> = state.repos.iter().map(|r| r.name.as_str()).collect();
        assert_eq!(names, vec!["two/alpha", "two/beta", "two/gamma"]);
        assert!(!state.repos_loading_more);
        assert_eq!(state.selected_repo.as_deref(), Some("two/alpha"));
        assert_eq!(state.screen(), Screen::LoadingRuns);

        // A refresh starts a new generation; results from the old load are
        // ignored, and an error on later pages keeps the first page visible.
        let mut state = loaded_state();
        let epoch = state.begin_refresh();
        assert!(state.apply_accounts(epoch, Ok(accounts())));
        assert!(state.begin_repos_load(epoch, "two"));
        assert!(state.apply_repos_first_page(
            epoch,
            "two",
            true,
            Ok(vec![repo("two/alpha", false)])
        ));
        let new_generation = state.repos_generation;
        assert_ne!(new_generation, generation);
        assert!(!state.apply_more_repos(generation, "two", Ok(Vec::new())));
        assert!(!state.apply_more_repos(new_generation, "one", Ok(Vec::new())));
        assert!(state.apply_more_repos(new_generation, "two", Err("page 2 failed".into())));
        assert!(!state.repos_loading_more);
        assert_eq!(state.repos_more_error.as_deref(), Some("page 2 failed"));
        assert_eq!(state.repos.len(), 1);
        assert_eq!(state.screen(), Screen::ChooseProject);

        // A selected repo that only appeared on a later page must survive the
        // first page and be dropped only after the remaining pages confirm it
        // is gone.
        let mut state = loaded_state();
        assert!(state.select_repo("two/alpha").is_some());
        let epoch = state.begin_refresh();
        assert!(state.apply_accounts(epoch, Ok(accounts())));
        assert!(state.begin_repos_load(epoch, "two"));
        let generation = state.repos_generation;
        assert!(state.apply_repos_first_page(
            epoch,
            "two",
            true,
            Ok(vec![repo("two/other", false)])
        ));
        assert_eq!(state.selected_repo.as_deref(), Some("two/alpha"));
        assert!(state.apply_more_repos(generation, "two", Ok(vec![repo("two/alpha", false)])));
        assert_eq!(state.selected_repo.as_deref(), Some("two/alpha"));
        assert_eq!(state.repos.len(), 2);

        // First-page failure surfaces as an error and clears the loading flag.
        let mut state = DashboardState::new();
        let epoch = state.begin_refresh();
        assert!(state.apply_accounts(epoch, Ok(accounts())));
        assert!(state.begin_repos_load(epoch, "two"));
        assert!(state.apply_repos_first_page(epoch, "two", false, Err("network down".into())));
        assert_eq!(state.screen(), Screen::Error("network down".into()));
        assert!(!state.repos_loading);
        assert!(!state.repos_loading_more);
    }

    #[test]
    fn repo_identity_is_case_insensitive_but_preserves_canonical_name() {
        let repo = |name: &str| Repo {
            name: name.into(),
            private: false,
        };
        let mut state = DashboardState::new();
        let epoch = state.begin_refresh();
        assert!(state.apply_accounts(epoch, Ok(accounts())));
        assert!(state.begin_repos_load(epoch, "two"));
        // Local clone scan primes lower-case names before the API responds.
        assert!(state.apply_repos(epoch, "two", Ok(vec![repo("two/alpha")])));
        let epoch = state.select_repo("TWO/ALPHA").expect("case-insensitive select");
        assert_eq!(state.selected_repo.as_deref(), Some("two/alpha"));
        assert!(state.begin_runs_load(epoch, "two", "two/alpha"));
        assert!(state.apply_runs(
            epoch,
            "two",
            "Two/Alpha",
            Ok(RunsPage {
                runs: vec![run(7)],
                more: false,
            })
        ));
        assert_eq!(state.screen(), Screen::Runs);
        let epoch = state.open_run(7).expect("run visible under mixed-case scope");
        assert!(state.begin_detail_load(epoch).is_some());
        assert_eq!(state.selected_run, Some(7));

        // A network refresh with canonical casing keeps the selection and run.
        let refresh = state.begin_refresh();
        assert!(state.apply_accounts(refresh, Ok(accounts())));
        assert!(state.begin_repos_load(refresh, "two"));
        let generation = state.repos_generation;
        assert!(state.apply_repos_first_page(
            refresh,
            "two",
            true,
            Ok(vec![repo("Two/Alpha")])
        ));
        assert_eq!(state.selected_repo.as_deref(), Some("two/alpha"));
        assert_eq!(state.selected_run, Some(7));
        // Later pages dedupe case-insensitively and preserve selection.
        assert!(state.apply_more_repos(
            generation,
            "two",
            Ok(vec![repo("two/alpha"), repo("Two/Gamma")])
        ));
        let names: Vec<&str> = state.repos.iter().map(|r| r.name.as_str()).collect();
        assert_eq!(names, vec!["Two/Alpha", "Two/Gamma"]);
        assert_eq!(state.selected_repo.as_deref(), Some("two/alpha"));
    }

    #[test]
    fn cached_and_local_repos_show_instantly_and_refresh_in_background() {
        let repo = |name: &str| Repo {
            name: name.into(),
            private: false,
        };
        let mut state = DashboardState::new();
        let epoch = state.begin_refresh();
        assert!(state.apply_accounts(epoch, Ok(accounts())));
        assert!(state.begin_repos_load_cached(epoch, "two", Some(vec![repo("two/cached")])));
        assert_eq!(state.screen(), Screen::ChooseProject);
        assert!(!state.repos_loading);
        assert!(state.repos_refreshing);
        let generation = state.repos_generation;

        // Selecting a cached project changes the navigation epoch while the
        // background refresh keeps running and its result is still accepted.
        let _ = state.select_repo("two/cached").unwrap();
        assert!(state.apply_repos_refresh_first_page(
            generation,
            "two",
            false,
            Ok(vec![repo("two/fresh")])
        ));
        assert!(!state.repos_refreshing);
        assert_eq!(state.repos.len(), 1);
        assert_eq!(state.repos[0].name, "two/fresh");
        // The refreshed list no longer contains the selected project.
        assert_eq!(state.selected_repo, None);
        assert_eq!(state.screen(), Screen::ChooseProject);

        // Stale generation is ignored.
        assert!(!state.apply_repos_refresh_first_page(
            generation,
            "two",
            false,
            Ok(vec![repo("two/stale")])
        ));

        // Failed background refresh keeps the cached list visible and reports
        // a non-fatal error instead of replacing the screen with an error.
        let mut state = loaded_state();
        let epoch = state.begin_refresh();
        assert!(state.apply_accounts(epoch, Ok(accounts())));
        assert!(state.begin_repos_load_cached(epoch, "two", Some(vec![repo("two/cached")])));
        let generation = state.repos_generation;
        assert!(state.apply_repos_refresh_first_page(
            generation,
            "two",
            false,
            Err("offline".into())
        ));
        assert_eq!(state.repos.len(), 1);
        assert_eq!(state.repos[0].name, "two/cached");
        assert_eq!(state.repos_refresh_error.as_deref(), Some("offline"));
        assert!(!state.repos_refreshing);
        assert_eq!(state.screen(), Screen::ChooseProject);

        // Local clones can prime a loading screen before the network answers.
        let mut state = DashboardState::new();
        let epoch = state.begin_refresh();
        assert!(state.apply_accounts(epoch, Ok(accounts())));
        assert!(state.begin_repos_load(epoch, "two"));
        assert_eq!(state.screen(), Screen::LoadingProjects);
        assert!(state.prime_repos_from_local("two", vec![repo("two/local")]));
        assert_eq!(state.screen(), Screen::ChooseProject);
        assert!(state.repos_refreshing);
        assert!(!state.repos_loading);
        assert!(!state.prime_repos_from_local("two", vec![repo("two/ignored")]));
        let generation = state.repos_generation;
        assert!(state.apply_repos_refresh_first_page(
            generation,
            "two",
            false,
            Ok(vec![repo("two/remote")])
        ));
        assert_eq!(state.repos.len(), 1);
        assert_eq!(state.repos[0].name, "two/remote");
    }

    #[test]
    fn background_ci_refresh_merges_runs_and_keeps_detail_on_errors() {
        let mut state = loaded_state();
        let epoch = state.select_repo("two/alpha").unwrap();
        assert!(state.begin_runs_load(epoch, "two", "two/alpha"));
        let mut active = run(1);
        active.status = "in_progress".into();
        assert!(state.apply_runs(
            epoch,
            "two",
            "two/alpha",
            Ok(RunsPage {
                runs: vec![active],
                more: true,
            })
        ));
        let (next_epoch, page, login, repo) = state.begin_more_runs().unwrap();
        assert_eq!(page, 2);
        assert!(state.apply_more_runs(
            next_epoch,
            &login,
            &repo,
            page,
            Ok(RunsPage {
                runs: vec![run(2)],
                more: true,
            })
        ));
        assert_eq!(
            state.runs.iter().map(|r| r.id).collect::<Vec<_>>(),
            vec![1, 2]
        );

        // A refreshed first page replaces updated rows and keeps older pages.
        let mut finished = run(1);
        finished.status = "completed".into();
        assert!(state.apply_runs_refresh(
            "two",
            "two/alpha",
            Ok(RunsPage {
                runs: vec![finished, run(3)],
                more: true,
            })
        ));
        assert_eq!(
            state.runs.iter().map(|r| r.id).collect::<Vec<_>>(),
            vec![1, 3, 2]
        );
        assert_eq!(state.runs[0].status, "completed");
        assert_eq!(state.runs_page, 2);
        assert!(state.runs_more);
        assert!(!state.apply_runs_refresh(
            "two",
            "other/repo",
            Ok(RunsPage {
                runs: Vec::new(),
                more: false
            })
        ));

        // A failed background refresh keeps the displayed list visible.
        assert!(state.apply_runs_refresh("two", "two/alpha", Err("offline".into())));
        assert_eq!(state.runs.len(), 3);
        assert!(state.runs_error.is_none());

        // Detail refresh updates in place and ignores errors or stale epochs.
        let epoch = state.open_run(1).unwrap();
        assert_eq!(state.begin_detail_load(epoch).map(|_| ()), Some(()));
        assert!(state.apply_detail(
            epoch,
            "two",
            "two/alpha",
            1,
            Ok(detail(1, vec![job(10, Some(1.0))]))
        ));
        assert!(state.apply_detail_refresh(epoch, "two", "two/alpha", 1, Err("offline".into())));
        assert_eq!(state.detail.as_ref().unwrap().jobs[0].saved_s, Some(1.0));
        let mut updated = detail(1, vec![job(10, Some(2.0))]);
        updated.run.status = "completed".into();
        assert!(state.apply_detail_refresh(epoch, "two", "two/alpha", 1, Ok(updated)));
        assert_eq!(state.detail.as_ref().unwrap().jobs[0].saved_s, Some(2.0));
        assert_eq!(state.detail.as_ref().unwrap().run.status, "completed");
        assert!(!state.apply_detail_refresh(
            epoch + 1,
            "two",
            "two/alpha",
            1,
            Ok(detail(1, Vec::new()))
        ));
        assert!(state.detail.is_some());
    }

    #[test]
    fn no_runs_and_runs_error_states() {
        let mut state = loaded_state();
        let epoch = state.select_repo("two/alpha").unwrap();
        assert!(state.begin_runs_load(epoch, "two", "two/alpha"));
        assert!(state.apply_runs(
            epoch,
            "two",
            "two/alpha",
            Ok(RunsPage {
                runs: vec![],
                more: false
            })
        ));
        assert_eq!(state.screen(), Screen::NoRuns);

        assert!(state.open_run(1).is_none());

        let epoch = state.select_repo("two/alpha").unwrap();
        assert!(state.begin_runs_load(epoch, "two", "two/alpha"));
        assert!(state.apply_runs(epoch, "two", "two/alpha", Err("boom".into())));
        assert_eq!(state.screen(), Screen::Error("boom".into()));
    }

    #[test]
    fn detail_flow_back_navigation_and_stale_detail() {
        let mut state = loaded_state();
        let epoch = state.select_repo("two/alpha").unwrap();
        assert!(state.begin_runs_load(epoch, "two", "two/alpha"));
        assert!(state.apply_runs(
            epoch,
            "two",
            "two/alpha",
            Ok(RunsPage {
                runs: vec![run(7), run(8)],
                more: false,
            })
        ));
        let epoch = state.open_run(7).unwrap();
        assert_eq!(state.screen(), Screen::LoadingRun);
        let (login, repo, run_id) = state.begin_detail_load(epoch).unwrap();
        let detail_result = detail(7, vec![job(1, Some(2.0)), job(2, None)]);
        assert!(state.apply_detail(epoch, &login, &repo, run_id, Ok(detail_result)));
        assert_eq!(state.screen(), Screen::RunDetail);
        assert_eq!(state.selected_run, Some(7));

        assert_eq!(state.back_to_runs(), None);
        assert_eq!(state.screen(), Screen::Runs);
        assert_eq!(state.selected_run, None);

        let old_epoch = state.open_run(7).unwrap();
        let new_epoch = state.open_run(8).unwrap();
        assert!(new_epoch > old_epoch);
        assert_eq!(state.begin_detail_load(old_epoch), None);
        let (login, repo, run_id) = state.begin_detail_load(new_epoch).unwrap();
        assert!(!state.apply_detail(old_epoch, "two", "two/alpha", 7, Ok(detail(7, vec![]))));
        assert!(state.apply_detail(
            new_epoch,
            &login,
            &repo,
            run_id,
            Err("log unreadable".into())
        ));
        assert_eq!(state.screen(), Screen::Error("log unreadable".into()));

        let epoch = state.open_run(7).unwrap();
        let (login, repo, run_id) = state.begin_detail_load(epoch).unwrap();
        assert!(state.apply_detail(epoch, &login, &repo, run_id, Ok(detail(999, vec![]))));
        assert!(state
            .detail_error
            .as_deref()
            .unwrap()
            .contains("different run"));
        assert_eq!(state.detail, None);
    }

    #[test]
    fn back_after_refresh_reloads_runs() {
        let mut state = loaded_state();
        let epoch = state.select_repo("two/alpha").unwrap();
        assert!(state.begin_runs_load(epoch, "two", "two/alpha"));
        assert!(state.apply_runs(
            epoch,
            "two",
            "two/alpha",
            Ok(RunsPage {
                runs: vec![run(1)],
                more: false,
            })
        ));
        let epoch = state.open_run(1).unwrap();
        let (login, repo, run_id) = state.begin_detail_load(epoch).unwrap();
        assert!(state.apply_detail(epoch, &login, &repo, run_id, Ok(detail(1, vec![]))));
        let refresh_epoch = state.begin_refresh();
        assert!(state.apply_accounts(refresh_epoch, Ok(accounts())));
        assert!(state.begin_repos_load(refresh_epoch, "two"));
        assert!(state.apply_repos(
            refresh_epoch,
            "two",
            Ok(vec![Repo {
                name: "two/alpha".into(),
                private: true,
            }])
        ));
        let (login, repo, run_id) = state.begin_detail_load(refresh_epoch).unwrap();
        assert!(state.apply_detail(refresh_epoch, &login, &repo, run_id, Ok(detail(1, vec![]))));
        let epoch = state.back_to_runs().unwrap();
        assert!(state.begin_runs_load(epoch, "two", "two/alpha"));
        assert!(state.apply_runs(
            epoch,
            "two",
            "two/alpha",
            Ok(RunsPage {
                runs: vec![run(1)],
                more: false,
            })
        ));
        assert_eq!(state.screen(), Screen::Runs);
    }

    #[test]
    fn detail_summary_aggregates_jobs_and_orders_them() {
        let mut with_cache = job(1, Some(10.0));
        with_cache.uses_fastci = true;
        with_cache.pipelines = vec![Pipeline {
            name: "p".into(),
            ok: true,
            wall_s: 1.0,
            saved_s: 4.0,
            executed: 2,
            reused: 5,
            failed: 1,
            skipped: 3,
        }];
        with_cache.caches = vec![
            CacheDelta::Work(CacheWork {
                hits: 3,
                remote_hits: 2,
                misses: 4,
                uncacheable: 1,
                failed: 0,
                reasons: BTreeMap::new(),
                saved_s: Some(6.0),
            }),
            CacheDelta::Single,
        ];
        let mut no_data = job(2, None);
        no_data.error = Some("gone".into());
        let mut negative = job(3, Some(-2.5));
        negative.pipelines = vec![Pipeline {
            name: "neg".into(),
            ok: false,
            wall_s: 1.0,
            saved_s: -2.5,
            executed: 0,
            reused: 0,
            failed: 1,
            skipped: 0,
        }];
        let run_detail = detail(1, vec![no_data, negative, with_cache]);
        let summary = run_detail.summary();
        assert_eq!(summary.with_data_count, 2);
        assert_eq!(summary.unread_count, 1);
        assert_eq!(summary.saved_s, Some(7.5));
        assert_eq!(summary.hits, 5);
        assert_eq!(summary.cacheable, 9);
        assert_eq!(summary.reused, 5);
        assert_eq!(summary.steps, 5 + 2 + 1 + 1);
        assert_eq!(summary.pipelines_count, 2);
        assert_eq!(summary.max_saved_s, 10.0);
        assert!(summary.uses_fastci);
        let ordered: Vec<u64> = run_detail.ordered_jobs().iter().map(|j| j.id).collect();
        assert_eq!(ordered, vec![1, 3, 2]);

        let empty = detail(5, vec![]);
        let empty_summary = empty.summary();
        assert_eq!(empty_summary.with_data_count, 0);
        assert_eq!(empty_summary.saved_s, None);
        assert_eq!(empty_summary.cacheable, 0);
        assert_eq!(empty_summary.max_saved_s, 0.0);
        assert!(!empty_summary.uses_fastci);
    }
}
