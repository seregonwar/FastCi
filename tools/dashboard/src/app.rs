//! GPUI application state and asynchronous loading orchestration.

use std::collections::HashSet;
use std::sync::Arc;

use gpui::{AppContext, Context, Entity, KeyDownEvent, Subscription, Window, WindowAppearance};

use crate::gh::GithubClient;
use crate::state::{DashboardState, Screen};
use crate::text_input::{FilterInput, InputChanged};

pub struct DashboardApp {
    pub(crate) state: DashboardState,
    pub(crate) client: Arc<GithubClient>,
    pub(crate) filter_input: Entity<FilterInput>,
    pub(crate) filter_text: String,
    pub(crate) theme_override: Option<bool>,
    pub(crate) account_menu_open: bool,
    pub(crate) expanded_jobs: HashSet<u64>,
    pub(crate) method_open: bool,
    _filter_subscription: Subscription,
}

impl DashboardApp {
    pub fn new(
        cx: &mut Context<Self>,
        client: Arc<GithubClient>,
        theme_override: Option<bool>,
    ) -> Self {
        let filter_input = cx.new(|cx| FilterInput::new("Filter projects", cx));
        let subscription = cx.subscribe(
            &filter_input,
            |this: &mut Self, input, _event: &InputChanged, cx| {
                this.filter_text = input.read(cx).value();
                cx.notify();
            },
        );
        Self {
            state: DashboardState::new(),
            client,
            filter_input,
            filter_text: String::new(),
            theme_override,
            account_menu_open: false,
            expanded_jobs: HashSet::new(),
            method_open: false,
            _filter_subscription: subscription,
        }
    }

    pub fn state(&self) -> &DashboardState {
        &self.state
    }

    pub fn filter_input(&self) -> &Entity<FilterInput> {
        &self.filter_input
    }

    fn reset_detail_view_state(&mut self) {
        self.expanded_jobs.clear();
        self.method_open = false;
    }

    /// Starts a full reload, preserving the selected repository and run.
    pub fn refresh(&mut self, cx: &mut Context<Self>) {
        self.account_menu_open = false;
        self.reset_detail_view_state();
        let epoch = self.state.begin_refresh();
        self.fetch_accounts(cx, epoch);
        cx.notify();
    }

    fn fetch_accounts(&mut self, cx: &mut Context<Self>, epoch: u64) {
        let client = self.client.clone();
        cx.spawn(async move |this, cx| {
            let result = cx
                .background_executor()
                .spawn(async move { client.accounts() })
                .await;
            this.update(cx, |app, cx| {
                if !app
                    .state
                    .apply_accounts(epoch, result.map_err(|error| error.to_string()))
                {
                    return;
                }
                if app.state.accounts_error.is_none() {
                    if let Some(login) = app.state.current_login() {
                        if !app.state.accounts.is_empty() {
                            app.start_repos_load(cx, epoch, login);
                        }
                    }
                }
                cx.notify();
            })
            .ok();
        })
        .detach();
    }

    fn start_repos_load(&mut self, cx: &mut Context<Self>, epoch: u64, login: String) {
        if !self.state.begin_repos_load(epoch, &login) {
            return;
        }
        let client = self.client.clone();
        cx.spawn(async move |this, cx| {
            let login_for_task = login.clone();
            let result = cx
                .background_executor()
                .spawn(async move { client.repos(&login_for_task) })
                .await;
            this.update(cx, |app, cx| {
                if !app
                    .state
                    .apply_repos(epoch, &login, result.map_err(|error| error.to_string()))
                {
                    return;
                }
                app.continue_after_repos(cx, epoch);
                cx.notify();
            })
            .ok();
        })
        .detach();
    }

    fn continue_after_repos(&mut self, cx: &mut Context<Self>, epoch: u64) {
        let Some((login, repo)) = self.state.current_scope() else {
            return;
        };
        if let Some(run_id) = self.state.selected_run {
            self.start_detail_load(cx, epoch, login, repo, run_id);
        } else {
            self.start_runs_load(cx, epoch, login, repo);
        }
    }

    fn start_runs_load(
        &mut self,
        cx: &mut Context<Self>,
        epoch: u64,
        login: String,
        repo: String,
    ) {
        if !self.state.begin_runs_load(epoch, &login, &repo) {
            return;
        }
        self.reset_detail_view_state();
        let client = self.client.clone();
        cx.spawn(async move |this, cx| {
            let login_for_task = login.clone();
            let repo_for_task = repo.clone();
            let result = cx
                .background_executor()
                .spawn(async move { client.runs(&login_for_task, &repo_for_task, 1) })
                .await;
            this.update(cx, |app, cx| {
                if app.state.apply_runs(
                    epoch,
                    &login,
                    &repo,
                    result.map_err(|error| error.to_string()),
                ) {
                    cx.notify();
                }
            })
            .ok();
        })
        .detach();
    }

    fn start_detail_load(
        &mut self,
        cx: &mut Context<Self>,
        epoch: u64,
        login: String,
        repo: String,
        run_id: u64,
    ) {
        if self.state.begin_detail_load(epoch).is_none() {
            return;
        }
        self.reset_detail_view_state();
        let client = self.client.clone();
        cx.spawn(async move |this, cx| {
            let login_for_task = login.clone();
            let repo_for_task = repo.clone();
            let result = cx
                .background_executor()
                .spawn(async move { client.run_detail(&login_for_task, &repo_for_task, run_id) })
                .await;
            this.update(cx, |app, cx| {
                if app.state.apply_detail(
                    epoch,
                    &login,
                    &repo,
                    run_id,
                    result.map_err(|error| error.to_string()),
                ) {
                    cx.notify();
                }
            })
            .ok();
        })
        .detach();
    }

    pub fn select_account(&mut self, login: String, cx: &mut Context<Self>) {
        self.account_menu_open = false;
        if self.state.selected_account.as_deref() == Some(login.as_str())
            && self.state.accounts_loaded
            && !self.state.repos_loading
            && self.state.repos_error.is_none()
            && self.state.selected_repo.is_none()
        {
            cx.notify();
            return;
        }
        let Some(epoch) = self.state.select_account(&login) else {
            return;
        };
        self.reset_detail_view_state();
        if let Some(current) = self.state.current_login() {
            self.start_repos_load(cx, epoch, current);
        }
        cx.notify();
    }

    pub fn select_repo(&mut self, full_name: String, cx: &mut Context<Self>) {
        let Some(epoch) = self.state.select_repo(&full_name) else {
            return;
        };
        self.account_menu_open = false;
        self.reset_detail_view_state();
        if let Some((login, repo)) = self.state.current_scope() {
            self.start_runs_load(cx, epoch, login, repo);
        }
        cx.notify();
    }

    pub fn open_run(&mut self, id: u64, cx: &mut Context<Self>) {
        let Some(epoch) = self.state.open_run(id) else {
            return;
        };
        self.account_menu_open = false;
        self.reset_detail_view_state();
        if let Some((login, repo)) = self.state.current_scope() {
            self.start_detail_load(cx, epoch, login, repo, id);
        }
        cx.notify();
    }

    pub fn back_to_runs(&mut self, cx: &mut Context<Self>) {
        let epoch = self.state.back_to_runs();
        self.account_menu_open = false;
        self.reset_detail_view_state();
        if let Some(epoch) = epoch {
            if let Some((login, repo)) = self.state.current_scope() {
                self.start_runs_load(cx, epoch, login, repo);
            }
        }
        cx.notify();
    }

    pub fn load_more_runs(&mut self, cx: &mut Context<Self>) {
        let Some((epoch, page, login, repo)) = self.state.begin_more_runs() else {
            return;
        };
        let client = self.client.clone();
        cx.spawn(async move |this, cx| {
            let login_for_task = login.clone();
            let repo_for_task = repo.clone();
            let result = cx
                .background_executor()
                .spawn(async move { client.runs(&login_for_task, &repo_for_task, page) })
                .await;
            this.update(cx, |app, cx| {
                if app.state.apply_more_runs(
                    epoch,
                    &login,
                    &repo,
                    page,
                    result.map_err(|error| error.to_string()),
                ) {
                    cx.notify();
                }
            })
            .ok();
        })
        .detach();
        cx.notify();
    }

    pub fn toggle_account_menu(&mut self, cx: &mut Context<Self>) {
        self.account_menu_open = !self.account_menu_open;
        cx.notify();
    }

    pub fn close_account_menu(&mut self, cx: &mut Context<Self>) {
        if self.account_menu_open {
            self.account_menu_open = false;
            cx.notify();
        }
    }

    pub fn toggle_job(&mut self, id: u64, cx: &mut Context<Self>) {
        if !self.expanded_jobs.remove(&id) {
            self.expanded_jobs.insert(id);
        }
        cx.notify();
    }

    pub fn toggle_method(&mut self, cx: &mut Context<Self>) {
        self.method_open = !self.method_open;
        cx.notify();
    }

    pub fn is_dark(&self, window: &Window) -> bool {
        match self.theme_override {
            Some(dark) => dark,
            None => matches!(
                window.appearance(),
                WindowAppearance::Dark | WindowAppearance::VibrantDark
            ),
        }
    }

    pub fn toggle_theme(&mut self, window: &mut Window, cx: &mut Context<Self>) {
        let dark = !self.is_dark(window);
        self.theme_override = Some(dark);
        crate::theme::save_theme_override(dark);
        cx.set_window_appearance(Some(if dark {
            WindowAppearance::Dark
        } else {
            WindowAppearance::Light
        }));
        cx.notify();
    }

    pub fn on_key_down(
        &mut self,
        event: &KeyDownEvent,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) {
        if event.keystroke.key != "escape" {
            return;
        }
        if self.account_menu_open {
            self.account_menu_open = false;
            cx.notify();
        } else if self.filter_input.read(cx).focus_handle().is_focused(window) {
            self.filter_input
                .update(cx, |input, cx| input.clear(window, cx));
        }
    }

    pub fn filter_is_focused(&self, window: &Window, cx: &Context<Self>) -> bool {
        self.filter_input.read(cx).focus_handle().is_focused(window)
    }

    /// Exposed for tests: the screen currently derived from state.
    pub fn screen(&self) -> Screen {
        self.state.screen()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::gh::{GhError, GhRunner};
    use crate::model::{Account, Repo, RunInfo};
    use gpui::TestAppContext;
    use std::sync::Mutex;

    type Call = (Vec<String>, Option<String>);

    struct MockGh {
        calls: Mutex<Vec<Call>>,
        fail_accounts: bool,
    }

    impl MockGh {
        fn new(fail_accounts: bool) -> Self {
            Self {
                calls: Mutex::new(Vec::new()),
                fail_accounts,
            }
        }
    }

    impl GhRunner for MockGh {
        fn run(&self, args: &[&str], token: Option<&str>) -> Result<String, GhError> {
            self.calls.lock().unwrap().push((
                args.iter().map(|s| s.to_string()).collect(),
                token.map(str::to_owned),
            ));
            let joined = args.join(" ");
            if joined == "auth status --json hosts" {
                if self.fail_accounts {
                    return Err(GhError::Failed("not logged in".into()));
                }
                return Ok(
                    r#"{"hosts":{"github.com":[{"login":"octo","active":true,"state":"success"}]}}"#
                        .into(),
                );
            }
            if args.first().copied() == Some("auth") && args.get(1).copied() == Some("token") {
                return Ok("token-octo".into());
            }
            if joined.ends_with("user/repos?per_page=100&sort=pushed") {
                return Ok(r#"[[{"full_name":"octo/demo","private":false}]]"#.into());
            }
            if joined.contains("actions/runs?per_page=50&page=1") {
                let run = serde_json::json!({
                    "id": 42,
                    "display_title": "Demo run",
                    "name": "CI",
                    "run_number": 3,
                    "head_branch": "main",
                    "event": "push",
                    "status": "completed",
                    "conclusion": "success",
                    "run_started_at": "2026-12-31T16:00:00Z",
                    "updated_at": "2026-12-31T16:00:10Z",
                    "html_url": "https://github.com/octo/demo/actions/runs/42"
                });
                return Ok(serde_json::json!({
                    "total_count": 1,
                    "workflow_runs": [run]
                })
                .to_string());
            }
            if joined == "api repos/octo/demo/actions/runs/42" {
                return Ok(serde_json::json!({
                    "id": 42,
                    "display_title": "Demo run",
                    "name": "CI",
                    "run_number": 3,
                    "head_branch": "main",
                    "event": "push",
                    "status": "completed",
                    "conclusion": "success",
                    "run_started_at": "2026-12-31T16:00:00Z",
                    "updated_at": "2026-12-31T16:00:10Z",
                    "html_url": "https://github.com/octo/demo/actions/runs/42"
                })
                .to_string());
            }
            if joined.contains("actions/runs/42/jobs") {
                return Ok(serde_json::json!([{"jobs": [{
                    "id": 500,
                    "name": "build",
                    "status": "completed",
                    "conclusion": "success",
                    "started_at": "2026-12-31T16:00:00Z",
                    "completed_at": "2026-12-31T16:00:10Z",
                    "html_url": "https://github.com/octo/demo/actions/runs/42/job/500"
                }]}])
                .to_string());
            }
            if joined == "api repos/octo/demo/actions/jobs/500/logs" {
                return Ok("2026-12-31T16:00:05Z FastCi [build] PASS | wall=10.0ms saved=20.0ms | ok=1 cached=2 failed=0 skipped=0".into());
            }
            panic!("unexpected gh call: {joined:?}");
        }
    }

    fn mock_client(fail_accounts: bool) -> (Arc<GithubClient>, Arc<MockGh>) {
        let runner = Arc::new(MockGh::new(fail_accounts));
        (Arc::new(GithubClient::new(runner.clone())), runner)
    }

    #[gpui::test]
    async fn refresh_loads_accounts_repos_and_runs(cx: &mut TestAppContext) {
        let (client, _runner) = mock_client(false);
        let app = cx.new(|cx| DashboardApp::new(cx, client, Some(false)));
        app.update(cx, |app, cx| {
            assert_eq!(app.screen(), Screen::LoadingAccounts);
            app.refresh(cx);
        });
        cx.run_until_parked();
        app.update(cx, |app, cx| {
            assert_eq!(app.state.accounts.len(), 1);
            assert_eq!(app.state.repos.len(), 1);
            assert_eq!(app.screen(), Screen::ChooseProject);
            app.select_repo("octo/demo".into(), cx);
        });
        cx.run_until_parked();
        app.update(cx, |app, cx| {
            assert_eq!(app.screen(), Screen::Runs);
            assert_eq!(app.state.runs.len(), 1);
            app.open_run(42, cx);
        });
        cx.run_until_parked();
        app.update(cx, |app, _cx| {
            assert_eq!(app.screen(), Screen::RunDetail);
            let detail = app.state.detail.as_ref().unwrap();
            assert_eq!(detail.jobs.len(), 1);
            assert!((detail.jobs[0].saved_s.unwrap() - 0.020).abs() < 1e-12);
        });
    }

    #[gpui::test]
    async fn accounts_error_is_shown_and_retryable(cx: &mut TestAppContext) {
        let (client, _runner) = mock_client(true);
        let app = cx.new(|cx| DashboardApp::new(cx, client, Some(false)));
        app.update(cx, |app, cx| app.refresh(cx));
        cx.run_until_parked();
        app.update(cx, |app, cx| {
            assert_eq!(app.screen(), Screen::Error("not logged in".into()));
            assert_eq!(app.state.title(), "FastCi");
            app.toggle_account_menu(cx);
            assert!(app.account_menu_open);
            app.close_account_menu(cx);
            assert!(!app.account_menu_open);
        });
    }

    #[gpui::test]
    async fn stale_responses_are_discarded(cx: &mut TestAppContext) {
        let (client, _runner) = mock_client(false);
        let app = cx.new(|cx| DashboardApp::new(cx, client, Some(false)));
        app.update(cx, |app, cx| app.refresh(cx));
        app.update(cx, |app, cx| app.refresh(cx));
        cx.run_until_parked();
        app.update(cx, |app, _cx| {
            assert_eq!(app.screen(), Screen::ChooseProject);
            assert_eq!(app.state.repos.len(), 1);
        });
    }

    #[test]
    fn state_types_used_by_tests_are_constructible() {
        let _ = Account {
            login: "a".into(),
            active: true,
            ok: true,
        };
        let _ = Repo {
            name: "a/b".into(),
            private: false,
        };
        let _ = RunInfo {
            id: 1,
            title: "t".into(),
            workflow: "w".into(),
            number: 1,
            branch: None,
            event: "push".into(),
            status: "completed".into(),
            conclusion: None,
            started: "s".into(),
            updated: "u".into(),
            url: "v".into(),
        };
    }
}
