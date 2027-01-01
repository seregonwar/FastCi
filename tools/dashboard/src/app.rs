//! GPUI application state and asynchronous loading orchestration.

use std::collections::{HashMap, HashSet};
use std::net::SocketAddr;
use std::sync::Arc;
use std::time::{Duration, Instant};

use gpui::{
    AppContext, ClipboardItem, Context, Entity, Image, KeyDownEvent, Subscription, Window,
    WindowAppearance,
};
use worker_net::ServerIdentity;

use crate::fleet::{FleetState, DEFAULT_FLEET_PORT};
use crate::gh::GithubClient;
use crate::local_repo::{self, LocalRepo};
use crate::model::Repo;
use crate::pipeline::{self, PipelineGraph};
use crate::state::{DashboardState, Screen};
use crate::text_input::{FilterInput, InputChanged};
use std::path::Path;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AppView {
    Ci,
    Graph,
    Fleet,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum FleetTab {
    Workers,
    Jobs,
}

#[derive(Debug, Clone)]
pub(crate) struct PipelineView {
    pub repo: String,
    pub state: PipelineLoad,
    pub selected_node: Option<String>,
}

#[derive(Debug, Clone)]
pub(crate) enum PipelineLoad {
    Loading,
    MissingClone,
    MissingManifest,
    Error(String),
    Ready(PipelineGraph),
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub(crate) enum FastCiInitStatus {
    Running,
    Failed(String),
}

#[derive(Debug, Clone)]
pub(crate) struct PipelineNotice {
    pub repo: String,
    pub message: String,
}

pub(crate) type FastCiInitRunner = Arc<dyn Fn(&Path) -> Result<String, String> + Send + Sync>;

type AvatarLoader = Arc<dyn Fn(&str) -> Result<Image, String> + Send + Sync>;

const LIVE_REFRESH_INTERVAL: Duration = Duration::from_secs(12);

fn clamp_report(text: &str) -> String {
    let trimmed = text.trim();
    let mut clamped: String = trimmed.chars().take(1200).collect();
    if trimmed.chars().count() > 1200 {
        clamped.push('…');
    }
    clamped
}

pub struct DashboardApp {
    pub(crate) state: DashboardState,
    pub(crate) client: Arc<GithubClient>,
    pub(crate) filter_input: Entity<FilterInput>,
    pub(crate) filter_text: String,
    pub(crate) theme_override: Option<bool>,
    pub(crate) account_menu_open: bool,
    pub(crate) avatars: HashMap<String, Arc<Image>>,
    avatars_pending: HashSet<String>,
    avatar_loader: AvatarLoader,
    pub(crate) local_repos: HashMap<String, LocalRepo>,
    local_scan_pending: bool,
    local_scan_enabled: bool,
    pub(crate) expanded_jobs: HashSet<u64>,
    pub(crate) method_open: bool,
    pub(crate) last_loaded_at: Option<Instant>,
    pub(crate) ticker_active: bool,
    runs_refreshing: HashSet<(String, String)>,
    detail_refreshing: HashSet<(String, String, u64)>,
    last_live_refresh: Instant,
    pub(crate) copied: Option<String>,
    pub(crate) last_window_title: String,
    pub(crate) view: AppView,
    pub(crate) fleet: FleetState,
    pub(crate) fleet_tab: FleetTab,
    pub(crate) fleet_pairing_open: bool,
    pub(crate) fleet_activity_open: bool,
    pub(crate) pipeline: Option<PipelineView>,
    pipeline_generation: u64,
    pub(crate) fastci_init: HashMap<String, FastCiInitStatus>,
    pub(crate) pipeline_notice: Option<PipelineNotice>,
    fastci_init_runner: FastCiInitRunner,
    pub(crate) fleet_program_input: Entity<FilterInput>,
    pub(crate) fleet_args_input: Entity<FilterInput>,
    pub(crate) fleet_timeout_input: Entity<FilterInput>,
    _filter_subscription: Subscription,
    _fleet_subscriptions: Vec<Subscription>,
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
        let fleet_program_input = cx.new(|cx| FilterInput::new("cargo", cx));
        let fleet_args_input = cx.new(|cx| FilterInput::new("build --release", cx));
        let fleet_timeout_input = cx.new(|cx| FilterInput::new("60", cx));
        let program_subscription = cx.subscribe(
            &fleet_program_input,
            |this: &mut Self, input, _event: &InputChanged, cx| {
                this.fleet.dispatch_program = input.read(cx).value();
                this.fleet.dispatch_error = None;
                cx.notify();
            },
        );
        let args_subscription = cx.subscribe(
            &fleet_args_input,
            |this: &mut Self, input, _event: &InputChanged, cx| {
                this.fleet.dispatch_args = input.read(cx).value();
                this.fleet.dispatch_error = None;
                cx.notify();
            },
        );
        let timeout_subscription = cx.subscribe(
            &fleet_timeout_input,
            |this: &mut Self, input, _event: &InputChanged, cx| {
                this.fleet.dispatch_timeout_secs = input.read(cx).value();
                this.fleet.dispatch_error = None;
                cx.notify();
            },
        );
        #[cfg(test)]
        let avatar_loader: AvatarLoader =
            Arc::new(|_| Err("avatar loading disabled in tests".into()));
        #[cfg(not(test))]
        let avatar_loader: AvatarLoader = Arc::new(crate::avatar::load_avatar);
        Self {
            state: DashboardState::new(),
            client,
            filter_input,
            filter_text: String::new(),
            theme_override,
            account_menu_open: false,
            avatars: HashMap::new(),
            avatars_pending: HashSet::new(),
            avatar_loader,
            local_repos: HashMap::new(),
            local_scan_pending: false,
            #[cfg(test)]
            local_scan_enabled: false,
            #[cfg(not(test))]
            local_scan_enabled: true,
            expanded_jobs: HashSet::new(),
            method_open: false,
            last_loaded_at: None,
            ticker_active: false,
            runs_refreshing: HashSet::new(),
            detail_refreshing: HashSet::new(),
            last_live_refresh: Instant::now(),
            copied: None,
            last_window_title: String::new(),
            view: AppView::Ci,
            fleet: FleetState::new(),
            fleet_tab: FleetTab::Workers,
            fleet_pairing_open: false,
            fleet_activity_open: false,
            pipeline: None,
            pipeline_generation: 0,
            fastci_init: HashMap::new(),
            pipeline_notice: None,
            fastci_init_runner: Arc::new(crate::fastci_cli::run_init),
            fleet_program_input,
            fleet_args_input,
            fleet_timeout_input,
            _filter_subscription: subscription,
            _fleet_subscriptions: vec![
                program_subscription,
                args_subscription,
                timeout_subscription,
            ],
        }
    }

    pub(crate) fn avatar_for(&self, login: &str) -> Option<Arc<Image>> {
        self.avatars.get(login).cloned()
    }

    fn load_avatars(&mut self, cx: &mut Context<Self>) {
        let logins: Vec<String> = self
            .state
            .accounts
            .iter()
            .map(|account| account.login.clone())
            .collect();
        for login in logins {
            if self.avatars.contains_key(&login) || self.avatars_pending.contains(&login) {
                continue;
            }
            self.avatars_pending.insert(login.clone());
            let loader = self.avatar_loader.clone();
            cx.spawn(async move |this, cx| {
                let login_for_task = login.clone();
                let result = cx
                    .background_executor()
                    .spawn(async move { loader(&login_for_task) })
                    .await;
                this.update(cx, |app, cx| {
                    app.avatars_pending.remove(&login);
                    if let Ok(image) = result {
                        app.avatars.insert(login, Arc::new(image));
                        cx.notify();
                    }
                })
                .ok();
            })
            .detach();
        }
    }

    pub(crate) fn local_repo(&self, full_name: &str) -> Option<&LocalRepo> {
        self.local_repos.get(&full_name.to_lowercase())
    }

    fn set_local_repos(&mut self, repos: Vec<LocalRepo>) {
        self.local_repos = repos
            .into_iter()
            .map(|repo| (repo.full_name.to_lowercase(), repo))
            .collect();
    }

    fn local_repos_as_repos(&self) -> Vec<Repo> {
        let mut local: Vec<&LocalRepo> = self.local_repos.values().collect();
        local.sort_by(|a, b| {
            let a_time = a
                .last_commit
                .as_ref()
                .map(|commit| commit.timestamp)
                .unwrap_or(0);
            let b_time = b
                .last_commit
                .as_ref()
                .map(|commit| commit.timestamp)
                .unwrap_or(0);
            b_time
                .cmp(&a_time)
                .then_with(|| a.full_name.to_lowercase().cmp(&b.full_name.to_lowercase()))
        });
        local
            .into_iter()
            .map(|repo| Repo {
                name: repo.full_name.clone(),
                private: false,
            })
            .collect()
    }

    fn prime_repos_from_local(&mut self, cx: &mut Context<Self>) {
        let Some(login) = self.state.current_login() else {
            return;
        };
        let repos = self.local_repos_as_repos();
        if repos.is_empty() {
            return;
        }
        if self.state.prime_repos_from_local(&login, repos) {
            let epoch = self.state.epoch;
            self.continue_after_repos(cx, epoch);
            cx.notify();
        }
    }

    fn start_local_repo_scan(&mut self, cx: &mut Context<Self>) {
        if !self.local_scan_enabled || self.local_scan_pending {
            return;
        }
        self.local_scan_pending = true;
        let roots = local_repo::default_roots();
        cx.spawn(async move |this, cx| {
            let discovered = cx
                .background_executor()
                .spawn(
                    async move { local_repo::discover_repos(&roots, local_repo::MAX_SCAN_DEPTH) },
                )
                .await;
            let phase_one = discovered.clone();
            let keep_going = this
                .update(cx, |app, cx| {
                    app.set_local_repos(phase_one);
                    app.prime_repos_from_local(cx);
                    app.ensure_pipeline_loaded(cx);
                    cx.notify();
                    true
                })
                .unwrap_or(false);
            if !keep_going {
                return;
            }
            let mut enriched = discovered;
            let enriched = cx
                .background_executor()
                .spawn(async move {
                    local_repo::enrich_repos(&mut enriched);
                    enriched
                })
                .await;
            this.update(cx, |app, cx| {
                app.local_scan_pending = false;
                app.set_local_repos(enriched);
                app.prime_repos_from_local(cx);
                app.ensure_pipeline_loaded(cx);
                cx.notify();
            })
            .ok();
        })
        .detach();
    }

    pub(crate) fn pipeline(&self) -> Option<&PipelineView> {
        self.pipeline.as_ref()
    }

    pub(crate) fn local_scan_pending(&self) -> bool {
        self.local_scan_pending
    }

    pub(crate) fn toggle_pipeline_node(&mut self, node_id: String, cx: &mut Context<Self>) {
        let Some(pipeline) = &mut self.pipeline else {
            return;
        };
        if pipeline.selected_node.as_deref() == Some(node_id.as_str()) {
            pipeline.selected_node = None;
        } else {
            pipeline.selected_node = Some(node_id);
        }
        cx.notify();
    }

    pub(crate) fn clear_pipeline_selection(&mut self, cx: &mut Context<Self>) {
        if let Some(pipeline) = &mut self.pipeline {
            if pipeline.selected_node.is_some() {
                pipeline.selected_node = None;
                cx.notify();
            }
        }
    }

    pub(crate) fn dismiss_pipeline_notice(&mut self, cx: &mut Context<Self>) {
        if self.pipeline_notice.is_some() {
            self.pipeline_notice = None;
            cx.notify();
        }
    }

    pub(crate) fn fastci_init_status(&self, repo: &str) -> Option<&FastCiInitStatus> {
        self.fastci_init.get(&repo.to_lowercase())
    }

    #[cfg(test)]
    pub(crate) fn set_fastci_init_runner(&mut self, runner: FastCiInitRunner) {
        self.fastci_init_runner = runner;
    }

    /// Runs the existing FastCi CLI (`fastci init`) in the selected local
    /// clone and reloads the generated manifest graph.
    pub(crate) fn initialize_fastci_project(&mut self, cx: &mut Context<Self>) {
        let Some((_login, repo)) = self.state.current_scope() else {
            return;
        };
        let Some(local) = self.local_repo(&repo).cloned() else {
            return;
        };
        if local.path.join("fastci.json").exists() {
            self.reload_pipeline(cx);
            return;
        }
        let key = repo.to_lowercase();
        if matches!(self.fastci_init.get(&key), Some(FastCiInitStatus::Running)) {
            return;
        }
        if self
            .pipeline_notice
            .as_ref()
            .is_some_and(|notice| notice.repo.eq_ignore_ascii_case(&repo))
        {
            self.pipeline_notice = None;
        }
        self.fastci_init
            .insert(key.clone(), FastCiInitStatus::Running);
        cx.notify();
        let runner = self.fastci_init_runner.clone();
        let project = local.path.clone();
        cx.spawn(async move |this, cx| {
            let project_for_task = project.clone();
            let result = cx
                .background_executor()
                .spawn(async move { runner(&project_for_task) })
                .await;
            this.update(cx, |app, cx| {
                match result {
                    Ok(report) => {
                        app.fastci_init.remove(&key);
                        if let Some(local) = app.local_repos.get_mut(&key) {
                            local.has_fastci_config = true;
                        }
                        app.pipeline_notice = Some(PipelineNotice {
                            repo: repo.clone(),
                            message: clamp_report(&report),
                        });
                        // Invalidate any cached graph for this repository even
                        // when another view is active; otherwise returning to
                        // the Graph tab later keeps showing MissingManifest.
                        let same_scope = app
                            .state
                            .current_scope()
                            .is_some_and(|(_, current)| current.eq_ignore_ascii_case(&repo));
                        if same_scope {
                            app.pipeline = None;
                            app.pipeline_generation = app.pipeline_generation.wrapping_add(1);
                            if app.view == AppView::Graph {
                                app.ensure_pipeline_loaded(cx);
                            }
                        }
                    }
                    Err(error) => {
                        app.fastci_init
                            .insert(key.clone(), FastCiInitStatus::Failed(clamp_report(&error)));
                    }
                }
                cx.notify();
            })
            .ok();
        })
        .detach();
    }

    pub(crate) fn reload_pipeline(&mut self, cx: &mut Context<Self>) {
        self.pipeline_notice = None;
        self.pipeline = None;
        self.ensure_pipeline_loaded(cx);
        cx.notify();
    }

    fn ensure_pipeline_loaded(&mut self, cx: &mut Context<Self>) {
        if self.view != AppView::Graph {
            return;
        }
        let Some((_login, repo)) = self.state.current_scope() else {
            if self.pipeline.is_some() {
                self.pipeline = None;
                cx.notify();
            }
            return;
        };
        let Some(local) = self.local_repo(&repo).cloned() else {
            let already_missing = self.pipeline.as_ref().is_some_and(|pipeline| {
                pipeline.repo.eq_ignore_ascii_case(&repo)
                    && matches!(pipeline.state, PipelineLoad::MissingClone)
            });
            if !already_missing {
                self.pipeline = Some(PipelineView {
                    repo,
                    state: PipelineLoad::MissingClone,
                    selected_node: None,
                });
                cx.notify();
            }
            return;
        };
        if let Some(existing) = &self.pipeline {
            if existing.repo.eq_ignore_ascii_case(&repo)
                && !matches!(existing.state, PipelineLoad::MissingClone)
            {
                return;
            }
        }
        self.pipeline_generation = self.pipeline_generation.wrapping_add(1);
        let generation = self.pipeline_generation;
        self.pipeline = Some(PipelineView {
            repo: repo.clone(),
            state: PipelineLoad::Loading,
            selected_node: None,
        });
        cx.notify();
        let path = local.path.clone();
        cx.spawn(async move |this, cx| {
            let path_for_task = path.clone();
            let result = cx
                .background_executor()
                .spawn(async move { pipeline::load_graph(&path_for_task) })
                .await;
            this.update(cx, |app, cx| {
                if app.pipeline_generation != generation || app.view != AppView::Graph {
                    return;
                }
                if !app
                    .state
                    .current_scope()
                    .is_some_and(|(_, current)| current.eq_ignore_ascii_case(&repo))
                {
                    return;
                }
                let state = match result {
                    Ok(Some(graph)) => PipelineLoad::Ready(graph),
                    Ok(None) => PipelineLoad::MissingManifest,
                    Err(error) => PipelineLoad::Error(error),
                };
                app.pipeline = Some(PipelineView {
                    repo,
                    state,
                    selected_node: None,
                });
                cx.notify();
            })
            .ok();
        })
        .detach();
    }

    pub fn set_fleet_tab(&mut self, tab: FleetTab, cx: &mut Context<Self>) {
        if self.fleet_tab != tab {
            self.fleet_tab = tab;
            self.copied = None;
            cx.notify();
        }
    }

    pub fn toggle_fleet_pairing(&mut self, cx: &mut Context<Self>) {
        self.fleet_pairing_open = !self.fleet_pairing_open;
        cx.notify();
    }

    pub fn toggle_fleet_activity(&mut self, cx: &mut Context<Self>) {
        self.fleet_activity_open = !self.fleet_activity_open;
        cx.notify();
    }

    pub fn view(&self) -> AppView {
        self.view
    }

    pub fn set_view(&mut self, view: AppView, cx: &mut Context<Self>) {
        if self.view == view {
            return;
        }
        self.view = view;
        self.account_menu_open = false;
        self.copied = None;
        if self.view == AppView::Fleet {
            self.ensure_ticker(cx);
        }
        if self.view == AppView::Graph {
            self.ensure_pipeline_loaded(cx);
        }
        cx.notify();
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

    pub fn is_loading(&self) -> bool {
        self.state.accounts_loading
            || self.state.repos_loading
            || self.state.runs_loading
            || self.state.detail_loading
    }

    fn needs_ticker(&self) -> bool {
        let live_run = self.state.runs.iter().any(|run| run.status != "completed");
        let live_job = self
            .state
            .detail
            .as_ref()
            .map(|detail| {
                detail.run.status != "completed"
                    || detail.jobs.iter().any(|job| job.status != "completed")
            })
            .unwrap_or(false);
        let live_fleet = self.view == AppView::Fleet
            && self.fleet.is_running()
            && (self.fleet.has_running_job() || self.fleet.is_running());
        live_run || live_job || live_fleet
    }

    pub(crate) fn ensure_ticker(&mut self, cx: &mut Context<Self>) {
        if self.ticker_active || !self.needs_ticker() {
            return;
        }
        self.ticker_active = true;
        cx.spawn(async move |this, cx| loop {
            cx.background_executor().timer(Duration::from_secs(1)).await;
            let keep_going = this
                .update(cx, |app, cx| {
                    if app.needs_ticker() {
                        app.maybe_auto_refresh(cx);
                        cx.notify();
                        true
                    } else {
                        app.ticker_active = false;
                        false
                    }
                })
                .unwrap_or(false);
            if !keep_going {
                break;
            }
        })
        .detach();
    }

    /// Starts a full reload, preserving the selected repository and run.
    pub fn refresh(&mut self, cx: &mut Context<Self>) {
        if self.is_loading() {
            return;
        }
        self.account_menu_open = false;
        self.reset_detail_view_state();
        self.client.clear_ci_cache();
        self.last_live_refresh = Instant::now();
        self.pipeline = None;
        self.pipeline_generation = self.pipeline_generation.wrapping_add(1);
        self.fastci_init.clear();
        self.pipeline_notice = None;
        let epoch = self.state.begin_refresh();
        self.start_local_repo_scan(cx);
        self.fetch_accounts(cx, epoch);
        if self.view == AppView::Graph {
            self.ensure_pipeline_loaded(cx);
        }
        cx.notify();
    }

    pub fn copy_to_clipboard(&mut self, text: &str, key: &str, cx: &mut Context<Self>) {
        cx.write_to_clipboard(ClipboardItem::new_string(text.to_owned()));
        self.copied = Some(key.to_owned());
        cx.notify();
        let key = key.to_owned();
        cx.spawn(async move |this, cx| {
            cx.background_executor()
                .timer(Duration::from_millis(1800))
                .await;
            this.update(cx, |app, cx| {
                if app.copied.as_deref() == Some(key.as_str()) {
                    app.copied = None;
                    cx.notify();
                }
            })
            .ok();
        })
        .detach();
    }

    pub fn focus_filter(&mut self, window: &mut Window, cx: &mut Context<Self>) {
        self.account_menu_open = false;
        self.filter_input.update(cx, |input, cx| {
            let handle = input.focus_handle();
            window.focus(&handle, cx);
            input.select_all_content(window, cx);
        });
        cx.notify();
    }

    pub fn refresh_current(&mut self, cx: &mut Context<Self>) {
        match self.view {
            AppView::Fleet => {
                if self.fleet.drain_events() {
                    self.ensure_ticker(cx);
                }
                cx.notify();
            }
            AppView::Graph => self.reload_pipeline(cx),
            AppView::Ci => self.refresh(cx),
        }
    }

    fn spawn_fleet_pump(&mut self, cx: &mut Context<Self>) {
        let generation = self.fleet.generation;
        cx.spawn(async move |this, cx| loop {
            cx.background_executor()
                .timer(Duration::from_millis(150))
                .await;
            let keep_going = this
                .update(cx, |app, cx| {
                    if app.fleet.generation != generation || app.fleet.server.is_none() {
                        return false;
                    }
                    if app.fleet.drain_events() {
                        app.ensure_ticker(cx);
                        cx.notify();
                    }
                    true
                })
                .unwrap_or(false);
            if !keep_going {
                break;
            }
        })
        .detach();
    }

    pub fn start_fleet_server_on(&mut self, bind: SocketAddr, cx: &mut Context<Self>) {
        let identity_path = crate::theme::config_dir()
            .unwrap_or_else(std::env::temp_dir)
            .join("worker-server.key");
        let identity = match ServerIdentity::load_or_create(&identity_path) {
            Ok(identity) => identity,
            Err(error) => {
                let message = format!(
                    "Could not load or create the server key at {}: {error}",
                    identity_path.display()
                );
                self.fleet.server_error = Some(message);
                cx.notify();
                return;
            }
        };
        self.start_fleet_server_with_identity(bind, identity, cx);
    }

    pub fn start_fleet_server_with_identity(
        &mut self,
        bind: SocketAddr,
        identity: ServerIdentity,
        cx: &mut Context<Self>,
    ) {
        match self.fleet.start_server(bind, identity) {
            Ok(_) => {
                self.fleet_tab = FleetTab::Workers;
                self.fleet_pairing_open = false;
                self.fleet_activity_open = false;
                self.spawn_fleet_pump(cx);
                self.ensure_ticker(cx);
            }
            Err(_) => {}
        }
        cx.notify();
    }

    pub fn start_fleet_server(&mut self, cx: &mut Context<Self>) {
        let port = std::env::var("FASTCI_DASHBOARD_PORT")
            .ok()
            .and_then(|value| value.parse::<u16>().ok())
            .unwrap_or(DEFAULT_FLEET_PORT);
        let bind: SocketAddr = SocketAddr::from(([0, 0, 0, 0], port));
        self.start_fleet_server_on(bind, cx);
    }

    pub fn stop_fleet_server(&mut self, cx: &mut Context<Self>) {
        self.fleet.stop_server();
        cx.notify();
    }

    pub fn rotate_fleet_pairing_code(&mut self, cx: &mut Context<Self>) {
        let _ = self.fleet.rotate_pairing_code();
        let _ = self.fleet.drain_events();
        cx.notify();
    }

    pub fn select_fleet_role(&mut self, role: worker_net::WorkerRole, cx: &mut Context<Self>) {
        self.fleet.dispatch_role = role;
        self.fleet.dispatch_error = None;
        cx.notify();
    }

    pub fn select_fleet_target(&mut self, worker_id: Option<String>, cx: &mut Context<Self>) {
        self.fleet.dispatch_target = worker_id;
        self.fleet.dispatch_error = None;
        cx.notify();
    }

    pub fn select_fleet_worker(&mut self, worker_id: Option<String>, cx: &mut Context<Self>) {
        self.fleet.selected_worker = worker_id;
        cx.notify();
    }

    pub fn select_fleet_job(&mut self, job_id: String, cx: &mut Context<Self>) {
        self.fleet.selected_job = Some(job_id);
        self.fleet_tab = FleetTab::Jobs;
        cx.notify();
    }

    pub fn close_fleet_job(&mut self, cx: &mut Context<Self>) {
        self.fleet.selected_job = None;
        cx.notify();
    }

    pub fn dispatch_fleet_job(&mut self, cx: &mut Context<Self>) {
        self.fleet.dispatch_error = None;
        let spec = match self.fleet.draft_spec() {
            Ok(spec) => spec,
            Err(error) => {
                self.fleet.dispatch_error = Some(error);
                cx.notify();
                return;
            }
        };
        let target = self.fleet.dispatch_target.clone();
        let result = self.fleet.dispatch(spec.clone(), target.as_deref());
        if result.is_ok() {
            self.fleet_tab = FleetTab::Jobs;
            let _ = self.fleet.drain_events();
            self.ensure_ticker(cx);
        } else {
            let _ = self.fleet.drain_events();
        }
        cx.notify();
    }

    pub fn fleet_worker_online(&self) -> usize {
        self.fleet.workers.len()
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
                    app.load_avatars(cx);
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
        let mut cached = self.client.cached_repos(&login);
        if cached.is_none() {
            let local = self.local_repos_as_repos();
            if !local.is_empty() {
                cached = Some(local);
            }
        }
        let had_cache = cached.is_some();
        if !self.state.begin_repos_load_cached(epoch, &login, cached) {
            return;
        }
        if had_cache {
            self.continue_after_repos(cx, epoch);
            cx.notify();
        }
        let generation = self.state.repos_generation;
        let client_first = self.client.clone();
        let client_rest = self.client.clone();
        cx.spawn(async move |this, cx| {
            let login_for_task = login.clone();
            let first = cx
                .background_executor()
                .spawn(async move { client_first.repos_first_page(&login_for_task) })
                .await;
            let (first_page, last_page) = match first {
                Ok(pages) => pages,
                Err(error) => {
                    this.update(cx, |app, cx| {
                        if app.state.apply_repos_refresh_first_page(
                            generation,
                            &login,
                            false,
                            Err(error.to_string()),
                        ) {
                            cx.notify();
                        }
                    })
                    .ok();
                    return;
                }
            };
            let has_more = last_page > 1;
            let applied = this
                .update(cx, |app, cx| {
                    if app.state.apply_repos_refresh_first_page(
                        generation,
                        &login,
                        has_more,
                        Ok(first_page),
                    ) {
                        app.last_loaded_at = Some(Instant::now());
                        if !had_cache {
                            app.continue_after_repos(cx, epoch);
                        }
                        if !has_more {
                            let repos = app.state.repos.clone();
                            app.client.store_repos_cache(&login, &repos);
                        }
                        cx.notify();
                        true
                    } else {
                        false
                    }
                })
                .unwrap_or(false);
            if !applied || !has_more {
                return;
            }
            let login_for_rest = login.clone();
            let rest = cx
                .background_executor()
                .spawn(async move { client_rest.repos_remaining_pages(&login_for_rest, last_page) })
                .await;
            let rest_ok = rest.is_ok();
            let result = rest.map_err(|error| error.to_string());
            this.update(cx, |app, cx| {
                if app.state.apply_more_repos(generation, &login, result) {
                    if rest_ok {
                        let repos = app.state.repos.clone();
                        app.client.store_repos_cache(&login, &repos);
                    }
                    app.last_loaded_at = Some(Instant::now());
                    cx.notify();
                }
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

    fn start_runs_load(&mut self, cx: &mut Context<Self>, epoch: u64, login: String, repo: String) {
        if !self.state.begin_runs_load(epoch, &login, &repo) {
            return;
        }
        self.reset_detail_view_state();
        if let Some((page, fresh)) = self.client.cached_runs(&login, &repo) {
            if self.state.apply_runs(epoch, &login, &repo, Ok(page)) {
                self.ensure_ticker(cx);
                cx.notify();
                if fresh {
                    return;
                }
                self.spawn_runs_refresh(cx, login, repo);
                return;
            }
        }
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
                    app.last_loaded_at = Some(Instant::now());
                    app.ensure_ticker(cx);
                    cx.notify();
                }
            })
            .ok();
        })
        .detach();
    }

    fn spawn_runs_refresh(&mut self, cx: &mut Context<Self>, login: String, repo: String) {
        let refresh_key = (login.clone(), repo.clone());
        if !self.runs_refreshing.insert(refresh_key.clone()) {
            return;
        }
        let client = self.client.clone();
        cx.spawn(async move |this, cx| {
            let login_for_task = login.clone();
            let repo_for_task = repo.clone();
            let result = cx
                .background_executor()
                .spawn(async move { client.runs(&login_for_task, &repo_for_task, 1) })
                .await;
            let ok = result.is_ok();
            let result = result.map_err(|error| error.to_string());
            this.update(cx, |app, cx| {
                app.runs_refreshing.remove(&refresh_key);
                if app.state.apply_runs_refresh(&login, &repo, result) {
                    if ok {
                        app.last_loaded_at = Some(Instant::now());
                    }
                    app.ensure_ticker(cx);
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
        if let Some(detail) = self.client.cached_run_detail(&login, &repo, run_id) {
            let finished = detail.run.status == "completed"
                && detail.jobs.iter().all(|job| job.status == "completed");
            if self
                .state
                .apply_detail(epoch, &login, &repo, run_id, Ok(detail))
            {
                self.ensure_ticker(cx);
                cx.notify();
                if !finished {
                    self.refresh_detail_in_background(cx, epoch, login, repo, run_id);
                }
                return;
            }
        }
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
                    app.last_loaded_at = Some(Instant::now());
                    app.ensure_ticker(cx);
                    cx.notify();
                }
            })
            .ok();
        })
        .detach();
    }

    fn refresh_detail_in_background(
        &mut self,
        cx: &mut Context<Self>,
        epoch: u64,
        login: String,
        repo: String,
        run_id: u64,
    ) {
        let refresh_key = (login.clone(), repo.clone(), run_id);
        if !self.detail_refreshing.insert(refresh_key.clone()) {
            return;
        }
        let client = self.client.clone();
        cx.spawn(async move |this, cx| {
            let login_for_task = login.clone();
            let repo_for_task = repo.clone();
            let result = cx
                .background_executor()
                .spawn(async move { client.run_detail(&login_for_task, &repo_for_task, run_id) })
                .await;
            let ok = result.is_ok();
            let result = result.map_err(|error| error.to_string());
            this.update(cx, |app, cx| {
                app.detail_refreshing.remove(&refresh_key);
                if app
                    .state
                    .apply_detail_refresh(epoch, &login, &repo, run_id, result)
                {
                    if ok {
                        app.last_loaded_at = Some(Instant::now());
                    }
                    app.ensure_ticker(cx);
                    cx.notify();
                }
            })
            .ok();
        })
        .detach();
    }

    fn maybe_auto_refresh(&mut self, cx: &mut Context<Self>) {
        if self.view != AppView::Ci
            || self.last_live_refresh.elapsed() < LIVE_REFRESH_INTERVAL
            || self.state.runs_loading
            || self.state.detail_loading
            || self.state.repos_loading
        {
            return;
        }
        if let Some(run_id) = self.state.selected_run {
            let Some(detail) = &self.state.detail else {
                return;
            };
            let live = detail.run.status != "completed"
                || detail.jobs.iter().any(|job| job.status != "completed");
            if !live {
                return;
            }
            let Some((login, repo)) = self.state.current_scope() else {
                return;
            };
            if self
                .detail_refreshing
                .contains(&(login.clone(), repo.clone(), run_id))
            {
                return;
            }
            let epoch = self.state.epoch;
            self.last_live_refresh = Instant::now();
            self.refresh_detail_in_background(cx, epoch, login, repo, run_id);
            return;
        }
        let Some((login, repo)) = self.state.current_scope() else {
            return;
        };
        if self.state.runs_loaded_for.is_none()
            || !self.state.runs.iter().any(|run| run.status != "completed")
        {
            return;
        }
        if self
            .runs_refreshing
            .contains(&(login.clone(), repo.clone()))
        {
            return;
        }
        self.last_live_refresh = Instant::now();
        self.spawn_runs_refresh(cx, login, repo);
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
        self.pipeline = None;
        self.pipeline_generation = self.pipeline_generation.wrapping_add(1);
        self.fastci_init.clear();
        self.pipeline_notice = None;
        if let Some(current) = self.state.current_login() {
            self.start_repos_load(cx, epoch, current);
        }
        if self.view == AppView::Graph {
            self.ensure_pipeline_loaded(cx);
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
        self.pipeline = None;
        self.pipeline_generation = self.pipeline_generation.wrapping_add(1);
        if self.view == AppView::Graph {
            self.ensure_pipeline_loaded(cx);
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
                    app.last_loaded_at = Some(Instant::now());
                    app.ensure_ticker(cx);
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
        self.account_menu_open = false;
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
        let key = event.keystroke.key.to_ascii_lowercase();
        let mods = event.keystroke.modifiers;
        let secondary = mods.secondary(cx);
        if key == "escape" {
            if self.account_menu_open {
                self.account_menu_open = false;
                cx.notify();
            } else if self.view == AppView::Graph
                && self
                    .pipeline
                    .as_ref()
                    .is_some_and(|pipeline| pipeline.selected_node.is_some())
            {
                self.clear_pipeline_selection(cx);
            } else if self.filter_input.read(cx).focus_handle().is_focused(window) {
                self.filter_input
                    .update(cx, |input, cx| input.clear(window, cx));
            }
            cx.stop_propagation();
            return;
        }
        if secondary && !mods.alt {
            if key == "r" {
                self.refresh_current(cx);
                cx.stop_propagation();
                return;
            }
            if key == "f" {
                self.focus_filter(window, cx);
                cx.stop_propagation();
                return;
            }
            if key == "t" && mods.shift {
                self.toggle_theme(window, cx);
                cx.stop_propagation();
                return;
            }
            if key == "1" {
                self.set_view(AppView::Ci, cx);
                cx.stop_propagation();
                return;
            }
            if key == "2" {
                self.set_view(AppView::Graph, cx);
                cx.stop_propagation();
                return;
            }
            if key == "3" {
                self.set_view(AppView::Fleet, cx);
                cx.stop_propagation();
                return;
            }
            if key == "enter" && self.view == AppView::Fleet {
                self.dispatch_fleet_job(cx);
                cx.stop_propagation();
                return;
            }
        }
        if key == "f5" && !mods.modified() {
            self.refresh_current(cx);
            cx.stop_propagation();
            return;
        }
        if key == "/" && !mods.modified() && !self.filter_is_focused(window, cx) {
            self.focus_filter(window, cx);
            cx.stop_propagation();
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
        multi_page_repos: bool,
    }

    impl MockGh {
        fn new(fail_accounts: bool) -> Self {
            Self {
                calls: Mutex::new(Vec::new()),
                fail_accounts,
                multi_page_repos: false,
            }
        }

        fn multi_page_repos() -> Self {
            Self {
                calls: Mutex::new(Vec::new()),
                fail_accounts: false,
                multi_page_repos: true,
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
            if joined.contains("user/repos?per_page=100&sort=pushed&page=1") {
                if self.multi_page_repos {
                    return Ok("HTTP/2.0 200 OK\r\nLink: <https://api.github.com/user/repos?per_page=100&sort=pushed&page=2>; rel=\"last\"\r\n\r\n[{\"full_name\":\"octo/demo\",\"private\":false}]".into());
                }
                return Ok("HTTP/2.0 200 OK\r\nContent-Type: application/json\r\n\r\n[{\"full_name\":\"octo/demo\",\"private\":false}]".into());
            }
            if joined == "api user/repos?per_page=100&sort=pushed&page=2" {
                return Ok(r#"[{"full_name":"octo/other","private":true}]"#.into());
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
    async fn renders_ci_views_and_fleet_without_panicking(cx: &mut TestAppContext) {
        use gpui::VisualTestContext;
        let (client, _runner) = mock_client(false);
        let window = cx
            .update(|cx| {
                cx.open_window(Default::default(), |_, cx| {
                    cx.new(|cx| DashboardApp::new(cx, client, Some(false)))
                })
            })
            .await
            .unwrap();
        let mut visual_cx = VisualTestContext::from_window(window.into(), cx);
        let app = window.root(&mut visual_cx).unwrap();
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.avatars.insert(
                "octo".to_owned(),
                Arc::new(Image::from_bytes(
                    gpui::ImageFormat::Ico,
                    include_bytes!("../../../assets/logo.ico").to_vec(),
                )),
            );
            app.set_local_repos(vec![LocalRepo {
                full_name: "octo/demo".into(),
                path: std::path::PathBuf::from("C:/work/demo"),
                branch: Some("main".into()),
                dirty: Some(2),
                ahead: 1,
                behind: 0,
                last_commit: Some(crate::local_repo::LocalCommit {
                    short_hash: "abc1234".into(),
                    timestamp: 1_700_000_000,
                    summary: "Improve the demo".into(),
                }),
                has_fastci_config: true,
            }]);
            cx.notify();
        });

        app.update_in(&mut visual_cx, |app, _window, cx| app.refresh(cx));
        visual_cx.run_until_parked();
        assert_eq!(
            app.read_with(&visual_cx, |app, _| app.screen()),
            Screen::ChooseProject
        );

        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.select_repo("octo/demo".into(), cx)
        });
        visual_cx.run_until_parked();
        assert_eq!(
            app.read_with(&visual_cx, |app, _| app.screen()),
            Screen::Runs
        );

        app.update_in(&mut visual_cx, |app, _window, cx| app.open_run(42, cx));
        visual_cx.run_until_parked();
        assert_eq!(
            app.read_with(&visual_cx, |app, _| app.screen()),
            Screen::RunDetail
        );

        // Expanded job details, cache split bar, pipeline table and method panel.
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.toggle_job(500, cx);
            app.toggle_method(cx);
        });
        visual_cx.run_until_parked();

        // Fleet stopped state.
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.set_view(AppView::Fleet, cx)
        });
        visual_cx.run_until_parked();
        assert_eq!(
            app.read_with(&visual_cx, |app, _| app.view()),
            AppView::Fleet
        );

        // Graph view without a fastci.json on disk renders the missing-manifest state.
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.set_view(AppView::Graph, cx)
        });
        visual_cx.run_until_parked();
        assert_eq!(
            app.read_with(&visual_cx, |app, _| app.view()),
            AppView::Graph
        );
        assert!(app.read_with(&visual_cx, |app, _| {
            matches!(
                app.pipeline().map(|pipeline| &pipeline.state),
                Some(PipelineLoad::MissingManifest)
            )
        }));

        // Switching back preserves the CI detail selection.
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.set_view(AppView::Ci, cx)
        });
        visual_cx.run_until_parked();
        assert_eq!(
            app.read_with(&visual_cx, |app, _| app.screen()),
            Screen::RunDetail
        );

        // Running server state with pairing card, dispatch form and job list.
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.set_view(AppView::Fleet, cx);
            let identity = worker_net::ServerIdentity::generate().unwrap();
            app.start_fleet_server_with_identity("127.0.0.1:0".parse().unwrap(), identity, cx);
        });
        assert!(app.read_with(&visual_cx, |app, _| app.fleet.is_running()));
        visual_cx.run_until_parked();
        // Collapsible activity/pairing panels and the Jobs tab all render.
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.toggle_fleet_pairing(cx);
            app.toggle_fleet_activity(cx);
        });
        visual_cx.run_until_parked();
        assert!(app.read_with(&visual_cx, |app, _| app.fleet_pairing_open));
        assert!(app.read_with(&visual_cx, |app, _| app.fleet_activity_open));
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.set_fleet_tab(FleetTab::Jobs, cx);
        });
        visual_cx.run_until_parked();
        // Dispatch validation error is rendered inline on the Workers tab.
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.set_fleet_tab(FleetTab::Workers, cx);
            app.dispatch_fleet_job(cx);
        });
        assert!(app.read_with(&visual_cx, |app, _| app.fleet.dispatch_error.is_some()));
        visual_cx.run_until_parked();
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.stop_fleet_server(cx);
        });
        visual_cx.run_until_parked();
        assert!(!app.read_with(&visual_cx, |app, _| app.fleet.is_running()));
    }

    #[gpui::test]
    async fn cached_runs_and_details_make_revisits_instant(cx: &mut TestAppContext) {
        let (client, runner) = mock_client(false);
        let app = cx.new(|cx| DashboardApp::new(cx, client, Some(false)));
        app.update(cx, |app, cx| app.refresh(cx));
        cx.run_until_parked();
        app.update(cx, |app, cx| app.select_repo("octo/demo".into(), cx));
        cx.run_until_parked();
        let count = |needle: &str| {
            runner
                .calls
                .lock()
                .unwrap()
                .iter()
                .filter(|(args, _)| args.iter().any(|arg| arg == needle))
                .count()
        };
        let runs_path = "repos/octo/demo/actions/runs?per_page=50&page=1";
        let run_path = "repos/octo/demo/actions/runs/42";
        assert_eq!(count(runs_path), 1);
        assert_eq!(count(run_path), 0);

        // Re-selecting the same repository uses the fresh in-memory runs cache.
        app.update(cx, |app, cx| app.select_repo("octo/demo".into(), cx));
        cx.run_until_parked();
        assert_eq!(count(runs_path), 1);

        // A completed run detail is reused when reopening the run.
        app.update(cx, |app, cx| app.open_run(42, cx));
        cx.run_until_parked();
        assert_eq!(count(run_path), 1);
        app.update(cx, |app, cx| {
            assert_eq!(app.screen(), Screen::RunDetail);
            app.back_to_runs(cx);
        });
        cx.run_until_parked();
        app.update(cx, |app, cx| {
            assert_eq!(app.screen(), Screen::Runs);
            app.open_run(42, cx);
        });
        cx.run_until_parked();
        app.update(cx, |app, _cx| {
            assert_eq!(app.screen(), Screen::RunDetail);
        });
        assert_eq!(count(run_path), 1);

        // Live (in-progress) details are refreshed automatically in the
        // background and updated in place without a loading screen.
        app.update(cx, |app, cx| {
            app.state.detail.as_mut().unwrap().run.status = "in_progress".into();
            app.last_live_refresh = Instant::now() - Duration::from_secs(30);
            app.maybe_auto_refresh(cx);
        });
        cx.run_until_parked();
        app.update(cx, |app, _cx| {
            assert_eq!(app.screen(), Screen::RunDetail);
            assert_eq!(app.state.detail.as_ref().unwrap().run.status, "completed");
        });
        assert_eq!(count(run_path), 2);

        // Explicit refresh invalidates the CI caches and fetches fresh data.
        app.update(cx, |app, cx| {
            app.back_to_runs(cx);
        });
        cx.run_until_parked();
        app.update(cx, |app, cx| app.refresh(cx));
        cx.run_until_parked();
        assert_eq!(count(runs_path), 2);
        app.update(cx, |app, cx| app.open_run(42, cx));
        cx.run_until_parked();
        assert_eq!(count(run_path), 3);
    }

    #[gpui::test]
    async fn renders_pipeline_graph_for_real_manifest(cx: &mut TestAppContext) {
        use gpui::VisualTestContext;
        let unique = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let dir = std::env::temp_dir().join(format!(
            "fastci-dashboard-graph-test-{}-{unique}",
            std::process::id()
        ));
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("main.c"), "int main(void){return 0;}").unwrap();
        std::fs::write(
            dir.join("fastci.json"),
            r#"{
                "name": "demo",
                "cache_dir": ".fastci/cache",
                "jobs": [
                    {"id":"build","cmd":["cc","-c","main.c"],"inputs":["main.c"],"outputs":["main.o"]},
                    {"id":"link","needs":["build"],"cmd":["cc","main.o","-o","app"],"inputs":["main.o"],"outputs":["app"]},
                    {"id":"test","needs":["link"],"cmd":["./app"],"cache":false}
                ]
            }"#,
        )
        .unwrap();
        let (client, _runner) = mock_client(false);
        let window = cx
            .update(|cx| {
                cx.open_window(Default::default(), |_, cx| {
                    cx.new(|cx| DashboardApp::new(cx, client, Some(false)))
                })
            })
            .await
            .unwrap();
        let mut visual_cx = VisualTestContext::from_window(window.into(), cx);
        let app = window.root(&mut visual_cx).unwrap();
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.set_local_repos(vec![LocalRepo {
                full_name: "octo/demo".into(),
                path: dir.clone(),
                branch: Some("main".into()),
                dirty: Some(0),
                ahead: 0,
                behind: 0,
                last_commit: None,
                has_fastci_config: true,
            }]);
            app.refresh(cx);
        });
        visual_cx.run_until_parked();
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.select_repo("octo/demo".into(), cx)
        });
        visual_cx.run_until_parked();
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.set_view(AppView::Graph, cx)
        });
        visual_cx.run_until_parked();
        let job_id = app.read_with(&visual_cx, |app, _| {
            let pipeline = app.pipeline().expect("pipeline loaded");
            let PipelineLoad::Ready(graph) = &pipeline.state else {
                panic!("expected ready graph, got {:?}", pipeline.state);
            };
            assert_eq!(graph.total_jobs, 3);
            assert_eq!(graph.uncached_jobs, 1);
            assert!(graph.nodes.len() >= 4);
            graph
                .nodes
                .iter()
                .find(|node| node.label == "build")
                .unwrap()
                .id
                .clone()
        });
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.toggle_pipeline_node(job_id.clone(), cx)
        });
        visual_cx.run_until_parked();
        assert_eq!(
            app.read_with(&visual_cx, |app, _| app
                .pipeline()
                .and_then(|pipeline| pipeline.selected_node.clone())),
            Some(job_id.clone())
        );
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.clear_pipeline_selection(cx)
        });
        visual_cx.run_until_parked();
        app.update_in(&mut visual_cx, |app, _window, cx| app.refresh_current(cx));
        visual_cx.run_until_parked();
        assert!(app.read_with(&visual_cx, |app, _| matches!(
            app.pipeline().map(|pipeline| &pipeline.state),
            Some(PipelineLoad::Ready(_))
        )));
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.set_view(AppView::Ci, cx)
        });
        visual_cx.run_until_parked();
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[gpui::test]
    async fn initializes_missing_manifest_via_fastci_cli_and_reloads_graph(
        cx: &mut TestAppContext,
    ) {
        use gpui::VisualTestContext;
        let unique = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let dir = std::env::temp_dir().join(format!(
            "fastci-dashboard-init-test-{}-{unique}",
            std::process::id()
        ));
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("main.c"), "int main(void){return 0;}").unwrap();
        let (client, _runner) = mock_client(false);
        let window = cx
            .update(|cx| {
                cx.open_window(Default::default(), |_, cx| {
                    cx.new(|cx| DashboardApp::new(cx, client, Some(false)))
                })
            })
            .await
            .unwrap();
        let mut visual_cx = VisualTestContext::from_window(window.into(), cx);
        let app = window.root(&mut visual_cx).unwrap();
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.set_local_repos(vec![LocalRepo {
                full_name: "octo/demo".into(),
                path: dir.clone(),
                branch: Some("main".into()),
                dirty: Some(0),
                ahead: 0,
                behind: 0,
                last_commit: None,
                has_fastci_config: false,
            }]);
            app.refresh(cx);
        });
        visual_cx.run_until_parked();
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.select_repo("octo/demo".into(), cx);
            app.set_view(AppView::Graph, cx);
        });
        visual_cx.run_until_parked();
        assert!(app.read_with(&visual_cx, |app, _| matches!(
            app.pipeline().map(|pipeline| &pipeline.state),
            Some(PipelineLoad::MissingManifest)
        )));

        // A CLI failure is shown inline and can be retried.
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.set_fastci_init_runner(Arc::new(|_| Err("FastCi CLI not found".to_owned())));
            app.initialize_fastci_project(cx);
        });
        visual_cx.run_until_parked();
        assert!(app.read_with(&visual_cx, |app, _| matches!(
            app.fastci_init_status("octo/demo"),
            Some(FastCiInitStatus::Failed(message)) if message.contains("not found")
        )));
        visual_cx.run_until_parked();

        // Retrying with a working CLI creates fastci.json, sets the notice and
        // reloads the graph in place.
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.set_fastci_init_runner(Arc::new(|path: &Path| {
                std::fs::write(
                    path.join("fastci.json"),
                    r#"{"name":"generated","jobs":[{"id":"build","cmd":["cc","-c","main.c"],"inputs":["main.c"],"outputs":["main.o"]}]}"#,
                )
                .map_err(|error| error.to_string())?;
                Ok("Generated fastci.json (detected 1 ecosystem)".to_owned())
            }));
            app.initialize_fastci_project(cx);
        });
        visual_cx.run_until_parked();
        app.update_in(&mut visual_cx, |app, _window, _cx| {
            assert!(app.fastci_init_status("octo/demo").is_none());
            assert!(app
                .pipeline_notice
                .as_ref()
                .is_some_and(|notice| notice.repo == "octo/demo"
                    && notice.message.contains("Generated fastci.json")));
            assert!(app
                .local_repo("octo/demo")
                .is_some_and(|local| local.has_fastci_config));
            match app.pipeline().map(|pipeline| &pipeline.state) {
                Some(PipelineLoad::Ready(graph)) => {
                    assert_eq!(graph.name.as_deref(), Some("generated"));
                    assert_eq!(graph.total_jobs, 1);
                }
                other => panic!("expected generated graph, got {other:?}"),
            }
        });
        visual_cx.run_until_parked();
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.dismiss_pipeline_notice(cx);
        });
        visual_cx.run_until_parked();
        assert!(app.read_with(&visual_cx, |app, _| app.pipeline_notice.is_none()));
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[gpui::test]
    async fn init_completing_while_other_view_is_active_invalidates_stale_manifest(
        cx: &mut TestAppContext,
    ) {
        use gpui::VisualTestContext;
        let unique = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let dir = std::env::temp_dir().join(format!(
            "fastci-dashboard-init-view-switch-{}-{unique}",
            std::process::id()
        ));
        std::fs::create_dir_all(&dir).unwrap();
        let (client, _runner) = mock_client(false);
        let window = cx
            .update(|cx| {
                cx.open_window(Default::default(), |_, cx| {
                    cx.new(|cx| DashboardApp::new(cx, client, Some(false)))
                })
            })
            .await
            .unwrap();
        let mut visual_cx = VisualTestContext::from_window(window.into(), cx);
        let app = window.root(&mut visual_cx).unwrap();
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.set_local_repos(vec![LocalRepo {
                full_name: "octo/demo".into(),
                path: dir.clone(),
                branch: Some("main".into()),
                dirty: Some(0),
                ahead: 0,
                behind: 0,
                last_commit: None,
                has_fastci_config: false,
            }]);
            app.refresh(cx);
        });
        visual_cx.run_until_parked();
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.select_repo("octo/demo".into(), cx);
            app.set_view(AppView::Graph, cx);
        });
        visual_cx.run_until_parked();
        assert!(app.read_with(&visual_cx, |app, _| matches!(
            app.pipeline().map(|pipeline| &pipeline.state),
            Some(PipelineLoad::MissingManifest)
        )));
        // Start init and switch away before the background runner finishes.
        app.update_in(&mut visual_cx, |app, _window, cx| {
            app.set_fastci_init_runner(Arc::new(|path: &Path| {
                std::fs::write(
                    path.join("fastci.json"),
                    r#"{"name":"generated","jobs":[{"id":"build","cmd":["cc","-c","main.c"]}]}"#,
                )
                .map_err(|error| error.to_string())?;
                Ok("Generated fastci.json".to_owned())
            }));
            app.initialize_fastci_project(cx);
            app.set_view(AppView::Ci, cx);
        });
        visual_cx.run_until_parked();
        app.update_in(&mut visual_cx, |app, _window, cx| {
            assert!(app
                .local_repo("octo/demo")
                .is_some_and(|local| local.has_fastci_config));
            // The stale MissingManifest graph must have been invalidated even
            // though the Graph view was not active when init finished.
            assert!(app.pipeline().is_none());
            app.set_view(AppView::Graph, cx);
        });
        visual_cx.run_until_parked();
        assert!(app.read_with(&visual_cx, |app, _| matches!(
            app.pipeline().map(|pipeline| &pipeline.state),
            Some(PipelineLoad::Ready(_))
        )));
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[gpui::test]
    async fn progressive_repos_merge_remaining_pages(cx: &mut TestAppContext) {
        let runner = Arc::new(MockGh::multi_page_repos());
        let client = Arc::new(GithubClient::new(runner));
        let app = cx.new(|cx| DashboardApp::new(cx, client, Some(false)));
        app.update(cx, |app, cx| app.refresh(cx));
        cx.run_until_parked();
        app.update(cx, |app, _cx| {
            assert_eq!(app.screen(), Screen::ChooseProject);
            let names: Vec<&str> = app.state.repos.iter().map(|r| r.name.as_str()).collect();
            assert_eq!(names, vec!["octo/demo", "octo/other"]);
            assert!(app.state.repos[1].private);
            assert!(!app.state.repos_loading);
            assert!(!app.state.repos_loading_more);
            assert!(app.state.repos_more_error.is_none());
        });
    }

    #[gpui::test]
    async fn local_clones_prime_repos_before_network_finishes(cx: &mut TestAppContext) {
        let (client, _runner) = mock_client(false);
        let app = cx.new(|cx| DashboardApp::new(cx, client.clone(), Some(false)));
        app.update(cx, |app, cx| {
            let epoch = app.state.begin_refresh();
            assert!(app.state.apply_accounts(
                epoch,
                Ok(vec![Account {
                    login: "octo".into(),
                    active: true,
                    ok: true,
                }])
            ));
            app.set_local_repos(vec![LocalRepo {
                full_name: "octo/local".into(),
                path: std::path::PathBuf::from("C:/work/local"),
                branch: Some("main".into()),
                dirty: None,
                ahead: 0,
                behind: 0,
                last_commit: None,
                has_fastci_config: false,
            }]);
            app.start_repos_load(cx, epoch, "octo".into());
            assert_eq!(app.screen(), Screen::ChooseProject);
            assert_eq!(app.state.repos.len(), 1);
            assert_eq!(app.state.repos[0].name, "octo/local");
            assert!(!app.state.repos_loading);
            assert!(app.state.repos_refreshing);
        });
        cx.run_until_parked();
        app.update(cx, |app, _cx| {
            assert_eq!(app.screen(), Screen::ChooseProject);
            let names: Vec<&str> = app.state.repos.iter().map(|r| r.name.as_str()).collect();
            assert_eq!(names, vec!["octo/demo"]);
            assert!(!app.state.repos_refreshing);
            assert!(app.state.repos_refresh_error.is_none());
        });
        let cached = client.cached_repos("octo").unwrap();
        assert_eq!(cached[0].name, "octo/demo");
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
