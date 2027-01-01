//! Rendering for the native GPUI dashboard.

use chrono::Utc;
use gpui::{
    div, hsla, prelude::*, px, relative, rgb, AnyElement, BoxShadow, ClickEvent, Context,
    FontWeight, Image, IntoElement, KeyDownEvent, MouseButton, MouseDownEvent, ObjectFit, Render,
    Role, Window,
};
use worker_net::WorkerRole;

use crate::app::{AppView, DashboardApp, PipelineLoad};
use crate::fleet::{self, JobState};
use crate::format::{
    cache_hit_percent, commas, count, event_label, format_date, format_time, job_duration,
    run_duration, status_info, StatusInfo, StatusKind,
};
use crate::icons;
use crate::local_repo::LocalRepo;
use crate::model::{CacheDelta, CacheWork, Job, Pipeline, RunInfo};
use crate::state::Screen;
use crate::text_input::FilterInput;
use crate::theme::Palette;
use crate::ui_fleet::render_fleet;

const SETUP: &str = "- uses: seregonwar/FastCi@v0.5.0\n  with:\n    enable-cmake-launcher: 'true'\n# ... build steps ...\n- run: fastci stats --json   # after the build\n  if: always()";

const NOTE_SINGLE: &str = "Only one cache snapshot in the log. Its totals cover every run that shared the cache, so this run cannot be told apart.";
const NOTE_RESET: &str =
    "The cache statistics were reset during the job, so this run cannot be told apart.";
const UNKNOWN_SAVED: &str = "Time saved is unknown: the cache has no compile times to compare the hits with, or hits took longer than compiling.";

const LOGO_TOP_HEX: u32 = 0xFF805D;
const LOGO_BOTTOM_HEX: u32 = 0xFAF4E9;
const LOGO_BG_HEX: u32 = 0x1C1A18;

fn fastci_logo(size: f32) -> AnyElement {
    let radius = size * (17.0 / 96.0);
    div()
        .relative()
        .size(px(size))
        .flex_shrink_0()
        .rounded(px(radius))
        .overflow_hidden()
        .bg(color(LOGO_BG_HEX))
        .child(
            gpui::svg()
                .absolute()
                .top(px(0.))
                .left(px(0.))
                .data(icons::LOGO_TOP)
                .size(px(size))
                .text_color(color(LOGO_TOP_HEX)),
        )
        .child(
            gpui::svg()
                .absolute()
                .top(px(0.))
                .left(px(0.))
                .data(icons::LOGO_BOTTOM)
                .size(px(size))
                .text_color(color(LOGO_BOTTOM_HEX)),
        )
        .into_any_element()
}

pub(crate) fn mono_font() -> &'static str {
    #[cfg(target_os = "windows")]
    {
        "Consolas"
    }
    #[cfg(target_os = "macos")]
    {
        "Menlo"
    }
    #[cfg(all(unix, not(target_os = "macos")))]
    {
        "DejaVu Sans Mono"
    }
}

pub(crate) fn color(hex: u32) -> gpui::Rgba {
    rgb(hex)
}

pub(crate) fn icon(data: &'static [u8], size: f32, hex: u32) -> AnyElement {
    gpui::svg()
        .data(data)
        .size(px(size))
        .flex_shrink_0()
        .text_color(color(hex))
        .into_any_element()
}

impl Render for DashboardApp {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let palette = Palette::for_dark(self.is_dark(window));
        self.filter_input.update(cx, |input, cx| {
            input.set_colors(palette.link, palette.field, cx);
        });
        let base_title = match self.view {
            AppView::Ci => self.state.title(),
            AppView::Graph => self
                .state
                .selected_repo
                .clone()
                .unwrap_or_else(|| "Pipeline graph".to_owned()),
            AppView::Fleet => "Workers".to_owned(),
        };
        let title = format!("{base_title} - FastCi");
        if self.last_window_title != title {
            window.set_window_title(&title);
            self.last_window_title = title;
        }
        render_app(self, palette, cx)
    }
}

fn render_app(app: &DashboardApp, palette: Palette, cx: &mut Context<DashboardApp>) -> AnyElement {
    let sidebar = render_sidebar(app, palette, cx);
    let main = render_main(app, palette, cx);
    div()
        .relative()
        .size_full()
        .flex()
        .flex_row()
        .bg(color(palette.bg))
        .text_color(color(palette.ink2))
        .text_size(px(15.))
        .line_height(px(22.))
        .on_key_down(
            cx.listener(|this, event: &KeyDownEvent, window, cx| {
                this.on_key_down(event, window, cx)
            }),
        )
        .child(sidebar)
        .child(main)
        .into_any_element()
}

fn render_sidebar(
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let state = &app.state;
    let filter_input: gpui::Entity<FilterInput> = app.filter_input.clone();
    let filter_click_input = filter_input.clone();
    let filter_box = div()
        .mx(px(12.))
        .mb(px(8.))
        .h(px(36.))
        .pl(px(10.))
        .pr(px(4.))
        .flex()
        .flex_row()
        .items_center()
        .gap(px(6.))
        .bg(color(palette.bg))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(6.))
        .overflow_hidden()
        .text_size(px(14.))
        .line_height(px(20.))
        .text_color(color(palette.ink))
        .on_mouse_down(
            MouseButton::Left,
            cx.listener(move |this, _: &MouseDownEvent, window, cx| {
                let handle = filter_click_input.read(cx).focus_handle();
                window.focus(&handle, cx);
                this.close_account_menu(cx);
            }),
        )
        .child(icon(icons::SEARCH, 15., palette.ink3))
        .child(filter_input)
        .when(!app.filter_text.is_empty(), |d| {
            d.child(
                div()
                    .id("clear-filter")
                    .role(Role::Button)
                    .aria_label("Clear project filter")
                    .flex()
                    .items_center()
                    .justify_center()
                    .size(px(28.))
                    .rounded(px(4.))
                    .cursor_pointer()
                    .hover(move |style| style.bg(color(palette.muted)))
                    .on_click(cx.listener(|this, _: &ClickEvent, window, cx| {
                        this.filter_input
                            .update(cx, |input, cx| input.clear(window, cx));
                        this.focus_filter(window, cx);
                    }))
                    .child(icon(icons::X, 14., palette.ink3)),
            )
        });

    let brand = div()
        .flex()
        .flex_row()
        .items_center()
        .gap(px(10.))
        .px(px(16.))
        .py(px(14.))
        .on_mouse_down(
            MouseButton::Left,
            cx.listener(|this, _: &MouseDownEvent, _, cx| this.close_account_menu(cx)),
        )
        .child(fastci_logo(28.))
        .child(
            div()
                .text_size(px(18.))
                .font_weight(FontWeight::BOLD)
                .text_color(color(palette.ink))
                .child("FastCi"),
        )
        .child(
            div()
                .ml_auto()
                .text_size(px(12.))
                .text_color(color(palette.ink3))
                .child("dashboard"),
        );

    let repos = render_repos_pane(app, palette, cx);

    let current_login = state.current_login();
    let account_trigger_content = if let Some(login) = &current_login {
        let account = state.current_account();
        let ok = account.map(|a| a.ok).unwrap_or(false);
        div()
            .flex()
            .flex_row()
            .items_center()
            .gap(px(10.))
            .child(avatar(login, app.avatar_for(login), palette, 30.))
            .child(
                div()
                    .flex_1()
                    .min_w(px(0.))
                    .flex()
                    .flex_col()
                    .child(
                        div()
                            .text_size(px(15.))
                            .font_weight(FontWeight::SEMIBOLD)
                            .text_color(color(palette.ink))
                            .truncate()
                            .child(login.clone()),
                    )
                    .when(!ok, |d| {
                        d.child(
                            div()
                                .flex()
                                .flex_row()
                                .items_center()
                                .gap(px(4.))
                                .text_size(px(12.))
                                .text_color(color(palette.ink3))
                                .child(icon(icons::ALERT, 12., palette.warn))
                                .child("Sign in again with gh"),
                        )
                    }),
            )
            .child(icon(
                if app.account_menu_open {
                    icons::CHEVRON_DOWN
                } else {
                    icons::CHEVRON_RIGHT
                },
                14.,
                palette.ink3,
            ))
            .into_any_element()
    } else {
        div()
            .flex()
            .flex_row()
            .items_center()
            .gap(px(10.))
            .child(
                div()
                    .flex_1()
                    .text_size(px(15.))
                    .font_weight(FontWeight::SEMIBOLD)
                    .text_color(color(palette.ink))
                    .child("No account"),
            )
            .child(icon(icons::CHEVRON_RIGHT, 14., palette.ink3))
            .into_any_element()
    };

    let menu = if app.account_menu_open {
        Some(render_account_menu(app, palette, cx))
    } else {
        None
    };

    let account_footer = div()
        .relative()
        .border_t_1()
        .border_color(color(palette.border))
        .child(
            div()
                .id("account-trigger")
                .role(Role::Button)
                .aria_label("Switch GitHub account")
                .cursor_pointer()
                .px(px(16.))
                .py(px(12.))
                .hover(move |style| style.bg(color(palette.muted)))
                .on_click(cx.listener(|this, _: &ClickEvent, _, cx| this.toggle_account_menu(cx)))
                .child(account_trigger_content),
        )
        .children(menu);

    let view_tabs = render_view_tabs(app, palette, cx);
    let mut children: Vec<AnyElement> = vec![brand.into_any_element(), view_tabs];
    if app.view == AppView::Fleet {
        children.push(render_fleet_sidebar(app, palette, cx));
    } else {
        children.push(filter_box.into_any_element());
        children.push(repos);
    }
    children.push(account_footer.into_any_element());

    div()
        .relative()
        .flex()
        .flex_col()
        .w(px(280.))
        .h_full()
        .flex_shrink_0()
        .bg(color(palette.subtle))
        .border_r_1()
        .border_color(color(palette.border))
        .children(children)
        .into_any_element()
}

fn render_view_tabs(
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let tab = |view: AppView,
               id: &'static str,
               label: &'static str,
               icon_data: &'static [u8],
               count: Option<usize>,
               server_running: bool,
               palette: Palette,
               cx: &mut Context<DashboardApp>| {
        let selected = app.view == view;
        let mut content = div()
            .flex()
            .flex_row()
            .items_center()
            .justify_center()
            .gap(px(6.))
            .h(px(30.))
            .flex_1()
            .rounded(px(5.))
            .text_size(px(13.))
            .font_weight(if selected {
                FontWeight::SEMIBOLD
            } else {
                FontWeight::MEDIUM
            })
            .text_color(color(if selected { palette.ink } else { palette.ink2 }))
            .child(icon(
                icon_data,
                14.,
                if selected { palette.ink } else { palette.ink3 },
            ))
            .child(label.to_owned());
        if let Some(count) = count {
            content = content.child(
                div()
                    .ml(px(2.))
                    .px(px(5.))
                    .rounded(px(4.))
                    .bg(color(if server_running {
                        palette.ok_bg
                    } else {
                        palette.muted
                    }))
                    .text_size(px(11.))
                    .font_weight(FontWeight::SEMIBOLD)
                    .text_color(color(if server_running {
                        palette.ok
                    } else {
                        palette.ink3
                    }))
                    .child(count.to_string()),
            );
        }
        div()
            .id(id)
            .role(Role::Tab)
            .aria_label(label)
            .aria_selected(selected)
            .cursor_pointer()
            .flex()
            .flex_1()
            .when(selected, move |d| {
                d.bg(color(palette.bg))
                    .border_1()
                    .border_color(color(palette.border))
            })
            .when(!selected, move |d| {
                d.hover(move |style| style.bg(color(palette.bg)))
            })
            .on_click(cx.listener(move |this, _: &ClickEvent, _, cx| this.set_view(view, cx)))
            .child(content)
    };
    div()
        .mx(px(12.))
        .mb(px(10.))
        .p(px(3.))
        .flex()
        .flex_row()
        .gap(px(3.))
        .bg(color(palette.muted))
        .rounded(px(7.))
        .child(tab(
            AppView::Ci,
            "view-ci",
            "Runs",
            icons::ACTIVITY,
            None,
            false,
            palette,
            cx,
        ))
        .child(tab(
            AppView::Graph,
            "view-graph",
            "Graph",
            icons::GRAPH,
            None,
            false,
            palette,
            cx,
        ))
        .child(tab(
            AppView::Fleet,
            "view-fleet",
            "Workers",
            icons::SERVER,
            None,
            false,
            palette,
            cx,
        ))
        .into_any_element()
}

fn render_fleet_sidebar(
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let fleet = &app.fleet;
    let mut children: Vec<AnyElement> = Vec::new();
    if !fleet.is_running() {
        children.push(
            state_panel(
                palette,
                icons::SERVER,
                palette.ink3,
                "Worker server stopped",
                vec![
                    paragraph(
                        "Start the encrypted server to pair Compile and Publish workers on your private network.",
                        palette.ink2,
                    ),
                ],
                vec![primary_button(
                    "sidebar-start-fleet",
                    "Start server",
                    Some(icons::POWER),
                    palette,
                    cx,
                    |app, cx| app.start_fleet_server(cx),
                )],
            )
            .into_any_element(),
        );
    } else {
        let endpoint = fleet
            .local_addr()
            .map(|addr| fleet::suggested_endpoint(addr.port()))
            .unwrap_or_else(|| "127.0.0.1".to_owned());
        children.push(
            div()
                .p(px(12.))
                .bg(color(palette.bg))
                .border_1()
                .border_color(color(palette.border))
                .rounded(px(8.))
                .flex()
                .flex_col()
                .gap(px(6.))
                .child(
                    div()
                        .flex()
                        .flex_row()
                        .items_center()
                        .gap(px(6.))
                        .child(div().size(px(8.)).rounded(px(4.)).bg(color(palette.ok)))
                        .child(
                            div()
                                .font_weight(FontWeight::SEMIBOLD)
                                .text_color(color(palette.ink))
                                .child("Worker server running"),
                        ),
                )
                .child(
                    div()
                        .font_family(mono_font())
                        .text_size(px(12.))
                        .text_color(color(palette.ink2))
                        .child(endpoint),
                )
                .child(
                    div()
                        .text_size(px(12.))
                        .text_color(color(palette.ink3))
                        .child(format!(
                            "{} online · {} Compile · {} Publish",
                            fleet.workers.len(),
                            fleet.workers_with_role(WorkerRole::Compile),
                            fleet.workers_with_role(WorkerRole::Publish)
                        )),
                )
                .into_any_element(),
        );
        if fleet.workers.is_empty() {
            children.push(
                div()
                    .px(px(4.))
                    .text_size(px(12.))
                    .text_color(color(palette.ink3))
                    .child("No workers yet. Use the pairing command in the Workers panel on the machine you want to add.")
                    .into_any_element(),
            );
        } else {
            for worker in &fleet.workers {
                let selected = fleet.selected_worker.as_deref() == Some(worker.id.as_str());
                let worker_id = worker.id.clone();
                let dot_color = if worker.busy {
                    palette.field
                } else {
                    palette.ok
                };
                children.push(
                    div()
                        .id(format!("sidebar-worker-{}", worker.id))
                        .role(Role::Button)
                        .aria_label(format!("Worker {}", worker.name))
                        .cursor_pointer()
                        .flex()
                        .flex_row()
                        .items_center()
                        .gap(px(8.))
                        .px(px(8.))
                        .py(px(6.))
                        .rounded(px(6.))
                        .when(selected, move |d| d.bg(color(palette.muted)))
                        .hover(move |style| style.bg(color(palette.muted)))
                        .on_click(cx.listener(move |this, _: &ClickEvent, _, cx| {
                            this.select_fleet_worker(Some(worker_id.clone()), cx)
                        }))
                        .child(div().size(px(7.)).rounded(px(4.)).bg(color(dot_color)))
                        .child(
                            div()
                                .flex_1()
                                .min_w(px(0.))
                                .flex()
                                .flex_col()
                                .child(
                                    div()
                                        .text_size(px(13.))
                                        .font_weight(FontWeight::SEMIBOLD)
                                        .text_color(color(palette.ink))
                                        .truncate()
                                        .child(worker.name.clone()),
                                )
                                .child(
                                    div()
                                        .text_size(px(11.))
                                        .text_color(color(palette.ink3))
                                        .truncate()
                                        .child(format!(
                                            "{}{}",
                                            if worker.busy { "busy · " } else { "" },
                                            fleet::role_list(&worker.roles)
                                        )),
                                ),
                        )
                        .into_any_element(),
                );
            }
        }
    }
    div()
        .id("fleet-sidebar-scroll")
        .flex_1()
        .min_h(px(0.))
        .overflow_y_scroll()
        .p(px(8.))
        .flex()
        .flex_col()
        .gap(px(8.))
        .children(children)
        .into_any_element()
}

fn render_account_menu(
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let state = &app.state;
    let mut rows: Vec<AnyElement> = Vec::new();
    let current = state.current_login();
    for account in &state.accounts {
        let is_current = current.as_deref() == Some(account.login.as_str());
        let login = account.login.clone();
        let row = div()
            .id(format!("account-{}", account.login))
            .role(Role::Button)
            .aria_label(format!("Switch to account {}", account.login))
            .flex()
            .flex_row()
            .items_center()
            .gap(px(10.))
            .p(px(8.))
            .rounded(px(4.))
            .cursor_pointer()
            .when(is_current, move |d| d.bg(color(palette.muted)))
            .hover(move |style| style.bg(color(palette.muted)))
            .on_click(cx.listener(move |this, _: &ClickEvent, _, cx| {
                this.select_account(login.clone(), cx)
            }))
            .child(avatar(
                &account.login,
                app.avatar_for(&account.login),
                palette,
                24.,
            ))
            .child(
                div()
                    .flex_1()
                    .min_w(px(0.))
                    .flex()
                    .flex_col()
                    .child(
                        div()
                            .text_size(px(14.))
                            .font_weight(FontWeight::SEMIBOLD)
                            .text_color(color(palette.ink))
                            .truncate()
                            .child(account.login.clone()),
                    )
                    .when(!account.ok, |d| {
                        d.child(
                            div()
                                .text_size(px(12.))
                                .text_color(color(palette.ink3))
                                .child("Sign in again with gh"),
                        )
                    }),
            )
            .when(is_current, |d| {
                d.child(icon(icons::CHECK, 14., palette.link))
            });
        rows.push(row.into_any_element());
    }
    let copied_command = app.copied.as_deref() == Some("gh-auth-login");
    rows.push(
        div()
            .mt(px(4.))
            .pt(px(6.))
            .border_t_1()
            .border_color(color(palette.border))
            .px(px(8.))
            .py(px(6.))
            .flex()
            .flex_col()
            .gap(px(6.))
            .text_size(px(13.))
            .text_color(color(palette.ink3))
            .child("Add an account with GitHub CLI, then refresh:")
            .child(
                div()
                    .flex()
                    .flex_row()
                    .items_center()
                    .gap(px(6.))
                    .child(
                        div()
                            .flex_1()
                            .font_family(mono_font())
                            .text_size(px(12.))
                            .px(px(6.))
                            .py(px(3.))
                            .bg(color(palette.subtle))
                            .border_1()
                            .border_color(color(palette.border))
                            .rounded(px(4.))
                            .child("gh auth login"),
                    )
                    .child(copy_chip(
                        "gh-auth-login",
                        "gh auth login",
                        if copied_command { "Copied" } else { "Copy" },
                        palette,
                        cx,
                    )),
            )
            .into_any_element(),
    );
    div()
        .id("account-menu")
        .absolute()
        .left(px(8.))
        .right(px(8.))
        .bottom(relative(1.))
        .mb(px(8.))
        .max_h(px(340.))
        .overflow_y_scroll()
        .p(px(6.))
        .bg(color(palette.bg))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(8.))
        .shadow(vec![
            BoxShadow::new(px(0.), px(8.), hsla(0., 0., 0., 0.18)).blur_radius(px(24.))
        ])
        .children(rows)
        .into_any_element()
}

fn render_repos_pane(
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let state = &app.state;
    let mut rows: Vec<AnyElement> = Vec::new();
    if state.accounts_error.is_some() {
        rows.push(muted_line("Accounts could not be loaded.", palette));
    } else if !state.accounts_loaded || state.accounts_loading {
        rows.push(muted_line("Loading accounts…", palette));
    } else if state.accounts.is_empty() {
        rows.push(muted_line("Sign in to see projects.", palette));
    } else if state.repos_loading {
        rows.push(muted_line("Loading projects…", palette));
    } else if state.repos_error.is_some() {
        rows.push(muted_line("Projects could not be loaded.", palette));
    } else {
        let repos = state.filtered_repos(&app.filter_text);
        if state.repos_refreshing {
            rows.push(muted_line("Updating projects…", palette));
        } else if let Some(error) = &state.repos_refresh_error {
            rows.push(muted_line(
                &format!("Showing saved projects; refresh failed. ({error})"),
                palette,
            ));
        }
        if !app.filter_text.trim().is_empty() && !state.repos.is_empty() {
            rows.push(
                div()
                    .px(px(8.))
                    .pb(px(4.))
                    .text_size(px(12.))
                    .text_color(color(palette.ink3))
                    .child(format!("{} of {} projects", repos.len(), state.repos.len()))
                    .into_any_element(),
            );
        }
        if repos.is_empty() {
            if state.repos.is_empty() {
                rows.push(muted_line("No projects yet", palette));
                rows.push(
                    div()
                        .px(px(8.))
                        .text_size(px(12.))
                        .text_color(color(palette.ink3))
                        .child("Repositories you can access appear here.")
                        .into_any_element(),
                );
            } else {
                rows.push(muted_line("No project matches this filter.", palette));
                rows.push(
                    div()
                        .id("clear-filter-link")
                        .role(Role::Button)
                        .aria_label("Clear project filter")
                        .mx(px(8.))
                        .my(px(2.))
                        .cursor_pointer()
                        .text_size(px(13.))
                        .text_color(color(palette.link))
                        .hover(move |style| style.underline())
                        .on_click(cx.listener(|this, _: &ClickEvent, window, cx| {
                            this.filter_input
                                .update(cx, |input, cx| input.clear(window, cx));
                            this.focus_filter(window, cx);
                        }))
                        .child("Clear filter")
                        .into_any_element(),
                );
            }
        } else {
            for repo in repos {
                let selected = state
                    .selected_repo
                    .as_deref()
                    .is_some_and(|repo_name| repo_name.eq_ignore_ascii_case(&repo.name));
                let (owner, name) = repo
                    .name
                    .split_once('/')
                    .unwrap_or((repo.name.as_str(), repo.name.as_str()));
                let full_name = repo.name.clone();
                let title_color = if selected {
                    palette.hero_text
                } else {
                    palette.ink
                };
                let meta_color = if selected {
                    palette.hero_text
                } else {
                    palette.ink3
                };
                let local = app.local_repo(&repo.name);
                let local_label = local.map(|local| local.branch_label());
                let local_color = if selected {
                    palette.hero_text
                } else if local.is_some_and(|local| local.is_dirty()) {
                    palette.warn
                } else {
                    meta_color
                };
                let row = div()
                    .id(format!("repo-{}", repo.name))
                    .role(Role::Button)
                    .aria_label(format!("Project {}", repo.name))
                    .aria_selected(selected)
                    .flex()
                    .flex_col()
                    .gap(px(1.))
                    .px(px(10.))
                    .py(px(6.))
                    .rounded(px(6.))
                    .cursor_pointer()
                    .when(selected, |d| d.bg(color(palette.field)))
                    .when(selected, move |d| {
                        d.hover(move |style| style.bg(color(palette.selected_hover)))
                    })
                    .when(!selected, move |d| {
                        d.hover(move |style| style.bg(color(palette.muted)))
                    })
                    .on_click(cx.listener(move |this, _: &ClickEvent, _, cx| {
                        this.select_repo(full_name.clone(), cx)
                    }))
                    .child(
                        div()
                            .text_size(px(15.))
                            .font_weight(FontWeight::MEDIUM)
                            .text_color(color(title_color))
                            .truncate()
                            .child(name.to_owned()),
                    )
                    .child(
                        div()
                            .flex()
                            .flex_row()
                            .items_center()
                            .gap(px(4.))
                            .text_size(px(12.))
                            .text_color(color(meta_color))
                            .child(div().truncate().child(owner.to_owned()))
                            .when_some(local_label, move |d, label| {
                                d.child(
                                    div()
                                        .truncate()
                                        .text_color(color(local_color))
                                        .child(format!("· {label}")),
                                )
                            })
                            .when(repo.private, |d| {
                                d.child(icon(icons::LOCK, 11., meta_color)).child("Private")
                            }),
                    );
                rows.push(row.into_any_element());
            }
        }
        if state.repos_loading_more {
            rows.push(muted_line("Loading more projects…", palette));
        } else if let Some(error) = &state.repos_more_error {
            rows.push(
                div()
                    .px(px(8.))
                    .pt(px(4.))
                    .text_size(px(12.))
                    .text_color(color(palette.ink3))
                    .child(format!(
                        "Some projects could not be loaded. Refresh to retry. ({error})"
                    ))
                    .into_any_element(),
            );
        }
    }
    div()
        .id("repos-scroll")
        .flex_1()
        .min_h(px(0.))
        .overflow_y_scroll()
        .p(px(8.))
        .children(rows)
        .into_any_element()
}

fn render_main(app: &DashboardApp, palette: Palette, cx: &mut Context<DashboardApp>) -> AnyElement {
    let state = &app.state;
    let title = match app.view {
        AppView::Ci => state.title(),
        AppView::Graph => state
            .selected_repo
            .clone()
            .unwrap_or_else(|| "Pipeline graph".to_owned()),
        AppView::Fleet => "Workers".to_owned(),
    };
    let subtitle = header_subtitle(app);

    let loading = app.view == AppView::Ci && app.is_loading();
    let refresh_button = {
        let mut button = div()
            .id("refresh-button")
            .role(Role::Button)
            .aria_label("Refresh")
            .flex()
            .flex_row()
            .items_center()
            .gap(px(6.))
            .h(px(36.))
            .px(px(12.))
            .bg(color(palette.bg))
            .border_1()
            .border_color(color(palette.border))
            .rounded(px(6.))
            .text_size(px(14.))
            .text_color(color(palette.ink))
            .child(icon(icons::REFRESH, 15., palette.ink2));
        if loading {
            button = button.opacity(0.6).child("Refreshing…");
        } else {
            button = button
                .cursor_pointer()
                .hover(move |style| style.bg(color(palette.muted)))
                .on_click(cx.listener(|this, _: &ClickEvent, _, cx| this.refresh_current(cx)))
                .child("Refresh");
        }
        button
    };

    let theme_button = div()
        .id("theme-button")
        .role(Role::Button)
        .aria_label("Switch light or dark theme")
        .flex()
        .items_center()
        .justify_center()
        .size(px(36.))
        .bg(color(palette.bg))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(6.))
        .cursor_pointer()
        .hover(move |style| style.bg(color(palette.muted)))
        .on_click(cx.listener(|this, _: &ClickEvent, window, cx| this.toggle_theme(window, cx)))
        .child(icon(
            if palette.dark {
                icons::SUN
            } else {
                icons::MOON
            },
            16.,
            palette.ink2,
        ));

    let header = div()
        .flex()
        .flex_row()
        .items_center()
        .gap(px(8.))
        .px(px(24.))
        .py(px(10.))
        .border_b_1()
        .border_color(color(palette.border))
        .on_mouse_down(
            MouseButton::Left,
            cx.listener(|this, _: &MouseDownEvent, _, cx| this.close_account_menu(cx)),
        )
        .child(
            div()
                .flex_1()
                .min_w(px(0.))
                .flex()
                .flex_col()
                .child(
                    div()
                        .text_size(px(17.))
                        .line_height(px(22.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink))
                        .truncate()
                        .child(title),
                )
                .when_some(subtitle, |d, subtitle| {
                    d.child(
                        div()
                            .text_size(px(12.))
                            .line_height(px(16.))
                            .text_color(color(palette.ink3))
                            .truncate()
                            .child(subtitle),
                    )
                }),
        )
        .child(refresh_button)
        .child(theme_button);

    let screen = state.screen();
    let content: AnyElement = if app.view == AppView::Fleet {
        render_fleet(app, palette, cx)
    } else if app.view == AppView::Graph {
        crate::ui_pipeline::render_graph(app, palette, cx)
    } else {
        match screen {
        Screen::LoadingAccounts => loading_panel(
            palette,
            "Loading accounts…",
            "Reading the accounts stored in GitHub CLI.",
        ),
        Screen::NoAccount => state_panel(
            palette,
            icons::TERMINAL,
            palette.ink3,
            "No GitHub account",
            vec![paragraph(
                "The dashboard uses the accounts stored in GitHub CLI. Sign in from a terminal, then refresh.",
                palette.ink2,
            )],
            vec![
                code_with_copy(
                    "gh auth login",
                    "gh-auth-login",
                    palette,
                    app.copied.as_deref() == Some("gh-auth-login"),
                    cx,
                ),
                primary_button(
                    "no-account-refresh",
                    "I have signed in — Refresh",
                    None,
                    palette,
                    cx,
                    |app, cx| app.refresh(cx),
                ),
            ],
        ),
        Screen::LoadingProjects => loading_panel(
            palette,
            "Loading projects…",
            "Listing repositories visible to the selected GitHub account.",
        ),
        Screen::NoProjects => {
            let login = state.current_login().unwrap_or_default();
            state_panel(
                palette,
                icons::FOLDER,
                palette.ink3,
                &format!("No projects for {login}"),
                vec![
                    paragraph(
                        "This account has no repositories you can access. If an organization uses SSO, authorize the token with gh auth refresh.",
                        palette.ink2,
                    ),
                ],
                vec![secondary_button(
                    "no-projects-refresh",
                    "Refresh",
                    Some(icons::REFRESH),
                    palette,
                    cx,
                    |app, cx| app.refresh(cx),
                )],
            )
        }
        Screen::ChooseProject => state_panel(
            palette,
            icons::FOLDER,
            palette.ink3,
            "Choose a project",
            vec![paragraph(
                "Pick a project in the sidebar to see its CI runs. Tip: press / to filter projects.",
                palette.ink2,
            )],
            Vec::new(),
        ),
        Screen::LoadingRuns => {
            let repo = state.selected_repo.clone().unwrap_or_default();
            loading_runs_panel(palette, &repo)
        }
        Screen::NoRuns => {
            let repo = state.selected_repo.clone().unwrap_or_default();
            state_panel(
                palette,
                icons::ACTIVITY,
                palette.ink3,
                "No CI runs yet",
                vec![paragraph(
                    format!("GitHub Actions has not run for {repo} yet."),
                    palette.ink2,
                )],
                vec![
                    link_button(
                        "open-actions",
                        "Open Actions on GitHub",
                        format!("https://github.com/{repo}/actions"),
                        palette,
                    ),
                    secondary_button(
                        "no-runs-refresh",
                        "Refresh",
                        Some(icons::REFRESH),
                        palette,
                        cx,
                        |app, cx| app.refresh(cx),
                    ),
                ],
            )
        }
        Screen::Runs => render_runs(app, palette, cx),
        Screen::LoadingRun => {
            let run = state
                .selected_run
                .and_then(|id| state.runs.iter().find(|run| run.id == id));
            loading_detail_panel(run, palette)
        }
        Screen::RunDetail => match &state.detail {
            Some(detail) => render_detail(app, detail, palette, cx),
            None => loading_panel(
                palette,
                "Reading job logs…",
                "Large runs can take a few seconds.",
            ),
        },
        Screen::Error(error) => {
            error_panel(&error, palette, app.copied.as_deref() == Some("error-copy"), cx)
        }
    }
    };

    let local_bar = if app.view == AppView::Ci {
        state
            .selected_repo
            .as_deref()
            .and_then(|repo| app.local_repo(repo))
            .map(|local| render_local_repo_bar(local, palette, cx))
    } else {
        None
    };
    let body = div()
        .id(match app.view {
            AppView::Ci => "main-scroll-ci",
            AppView::Graph => "main-scroll-graph",
            AppView::Fleet => "main-scroll-fleet",
        })
        .flex_1()
        .min_h(px(0.))
        .min_w(px(0.))
        .overflow_y_scroll()
        .px(px(24.))
        .pt(px(20.))
        .pb(px(48.))
        .on_mouse_down(
            MouseButton::Left,
            cx.listener(|this, _: &MouseDownEvent, _, cx| this.close_account_menu(cx)),
        )
        .child(
            div()
                .w_full()
                .max_w(px(1100.))
                .flex()
                .flex_col()
                .gap(px(14.))
                .when_some(local_bar, |d, bar| d.child(bar))
                .child(content),
        );

    let status_bar = render_status_bar(app, palette);

    div()
        .flex()
        .flex_col()
        .flex_1()
        .min_w(px(0.))
        .h_full()
        .bg(color(palette.bg))
        .child(header)
        .child(body)
        .child(status_bar)
        .into_any_element()
}

fn header_subtitle(app: &DashboardApp) -> Option<String> {
    let state = &app.state;
    if app.view == AppView::Graph {
        return Some(crate::ui_pipeline::graph_header_subtitle(app));
    }
    if app.view == AppView::Fleet {
        return Some(if let Some(addr) = app.fleet.local_addr() {
            format!(
                "Encrypted private-LAN worker network · {} worker{} · port {}",
                app.fleet.workers.len(),
                if app.fleet.workers.len() == 1 {
                    ""
                } else {
                    "s"
                },
                addr.port()
            )
        } else {
            "Encrypted private-LAN worker network · server stopped".to_owned()
        });
    }
    if let Some((_login, repo)) = state.current_scope() {
        if let Some(run) = state.selected_run.and_then(|id| {
            state
                .detail
                .as_ref()
                .map(|d| &d.run)
                .or_else(|| state.runs.iter().find(|r| r.id == id))
        }) {
            let branch = run.branch.clone().unwrap_or_else(|| "–".to_owned());
            return Some(format!(
                "{repo} · {} #{} · {branch}",
                run.workflow, run.number
            ));
        }
        return Some(repo);
    }
    state.current_login()
}

fn render_status_bar(app: &DashboardApp, palette: Palette) -> AnyElement {
    let state = &app.state;
    let (context, right) = match app.view {
        AppView::Fleet => {
            let fleet = &app.fleet;
            let context = if let Some(addr) = fleet.local_addr() {
                format!(
                    "Workers · listening on {}",
                    fleet::suggested_endpoint(addr.port())
                )
            } else {
                "Workers · server stopped".to_owned()
            };
            let active = fleet
                .jobs
                .iter()
                .filter(|job| job.state == JobState::Running)
                .count();
            let right = format!(
                "{} online · {} job{} · {} running",
                fleet.workers.len(),
                fleet.jobs.len(),
                if fleet.jobs.len() == 1 { "" } else { "s" },
                active
            );
            (context, right)
        }
        AppView::Graph => {
            let context = match state.current_scope() {
                Some((_login, repo)) => repo,
                None => "Pipeline graph".to_owned(),
            };
            let right = match app.pipeline() {
                Some(pipeline) => match &pipeline.state {
                    PipelineLoad::Ready(graph) => format!(
                        "{} jobs · {} cacheable",
                        graph.total_jobs, graph.cacheable_jobs
                    ),
                    PipelineLoad::Loading => "Loading fastci.json".to_owned(),
                    PipelineLoad::MissingClone => "No local clone".to_owned(),
                    PipelineLoad::MissingManifest => "No fastci.json".to_owned(),
                    PipelineLoad::Error(_) => "Manifest error".to_owned(),
                },
                None => "Pipeline graph".to_owned(),
            };
            (context, right)
        }
        AppView::Ci => {
            let context = match state.current_scope() {
                Some((_login, repo)) => repo,
                None => state
                    .current_login()
                    .map(|login| format!("{login} · No project"))
                    .unwrap_or_else(|| "No account".to_owned()),
            };
            let updated = match app.last_loaded_at {
                Some(instant) => format_updated_age(instant.elapsed()),
                None => "Not loaded yet".to_owned(),
            };
            (context, updated)
        }
    };
    div()
        .flex()
        .flex_row()
        .items_center()
        .gap(px(12.))
        .h(px(28.))
        .px(px(24.))
        .border_t_1()
        .border_color(color(palette.border))
        .bg(color(palette.subtle))
        .text_size(px(12.))
        .text_color(color(palette.ink3))
        .child(div().flex_1().min_w(px(0.)).truncate().child(context))
        .when(app.view == AppView::Ci && app.is_loading(), |d| {
            d.child(
                div()
                    .flex()
                    .flex_row()
                    .items_center()
                    .gap(px(4.))
                    .child("Updating…"),
            )
        })
        .child(div().whitespace_nowrap().child(right))
        .child(
            div()
                .whitespace_nowrap()
                .child(concat!("v", env!("CARGO_PKG_VERSION"))),
        )
        .into_any_element()
}

fn format_commit_age(timestamp: i64) -> String {
    let seconds = Utc::now().timestamp().saturating_sub(timestamp).max(0);
    if seconds < 60 {
        "just now".to_owned()
    } else if seconds < 3600 {
        format!("{} min ago", seconds / 60)
    } else if seconds < 86_400 {
        format!("{} h ago", seconds / 3600)
    } else {
        format!("{} d ago", seconds / 86_400)
    }
}

fn render_local_repo_bar(
    local: &LocalRepo,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let branch = local
        .branch
        .clone()
        .unwrap_or_else(|| "detached HEAD".to_owned());
    let open_path = local.path.clone();
    let mut info = div()
        .flex()
        .flex_row()
        .items_center()
        .flex_wrap()
        .gap(px(8.))
        .text_size(px(12.))
        .child(icon(icons::FOLDER, 13., palette.ink3))
        .child(
            div()
                .font_weight(FontWeight::SEMIBOLD)
                .text_color(color(palette.ink2))
                .child("Local clone"),
        )
        .child(
            div()
                .px(px(6.))
                .py(px(2.))
                .rounded(px(4.))
                .bg(color(palette.bg))
                .border_1()
                .border_color(color(palette.border))
                .font_family(mono_font())
                .text_color(color(palette.ink2))
                .child(branch),
        );
    match local.dirty {
        Some(0) => {
            info = info.child(div().text_color(color(palette.ink3)).child("Clean"));
        }
        Some(1) => {
            info = info.child(div().text_color(color(palette.warn)).child("1 change"));
        }
        Some(count) => {
            info = info.child(
                div()
                    .text_color(color(palette.warn))
                    .child(format!("{count} changes")),
            );
        }
        None => {}
    }
    if local.ahead > 0 {
        info = info.child(
            div()
                .text_color(color(palette.ink3))
                .child(format!("↑{} ahead", local.ahead)),
        );
    }
    if local.behind > 0 {
        info = info.child(
            div()
                .text_color(color(palette.ink3))
                .child(format!("↓{} behind", local.behind)),
        );
    }
    if let Some(commit) = &local.last_commit {
        info = info.child(
            div()
                .flex()
                .flex_row()
                .items_center()
                .gap(px(4.))
                .min_w(px(0.))
                .child(
                    div()
                        .font_family(mono_font())
                        .text_color(color(palette.ink2))
                        .child(commit.short_hash.clone()),
                )
                .child(
                    div()
                        .max_w(px(320.))
                        .truncate()
                        .text_color(color(palette.ink2))
                        .child(commit.summary.clone()),
                )
                .child(
                    div()
                        .text_color(color(palette.ink3))
                        .child(format!("· {}", format_commit_age(commit.timestamp))),
                ),
        );
    }
    if local.has_fastci_config {
        info = info.child(
            div()
                .px(px(6.))
                .py(px(2.))
                .rounded(px(4.))
                .bg(color(palette.muted))
                .text_color(color(palette.ink2))
                .child("fastci.json"),
        );
    }
    info = info.child(div().flex_1()).child(
        div()
            .id("open-local-folder")
            .role(Role::Button)
            .aria_label("Open local clone folder")
            .cursor_pointer()
            .text_color(color(palette.link))
            .hover(move |style| style.underline())
            .on_click(cx.listener(move |_this, _: &ClickEvent, _, _cx| {
                let _ = open::that_detached(&open_path);
            }))
            .child("Open folder"),
    );
    div()
        .p(px(11.))
        .bg(color(palette.subtle))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(8.))
        .flex()
        .flex_col()
        .gap(px(5.))
        .child(info)
        .child(
            div()
                .font_family(mono_font())
                .text_size(px(11.))
                .text_color(color(palette.ink3))
                .truncate()
                .child(local.path.display().to_string()),
        )
        .into_any_element()
}

fn format_updated_age(elapsed: std::time::Duration) -> String {
    let seconds = elapsed.as_secs();
    if seconds < 2 {
        "Updated just now".to_owned()
    } else if seconds < 60 {
        format!("Updated {seconds} s ago")
    } else {
        format!("Updated {} min ago", seconds / 60)
    }
}

fn render_runs(app: &DashboardApp, palette: Palette, cx: &mut Context<DashboardApp>) -> AnyElement {
    let state = &app.state;
    let mut children: Vec<AnyElement> = Vec::new();
    children.push(runs_header(palette));
    let now = Utc::now();
    for run in &state.runs {
        children.push(render_run_row(run, now, palette, cx));
    }
    if let Some(error) = &state.runs_more_error {
        children.push(callout(
            palette,
            "warn",
            vec![div().child(error.clone()).into_any_element()],
        ));
    }
    if state.runs_more || state.runs_loading_more {
        let mut button = div()
            .id("load-more-runs")
            .role(Role::Button)
            .aria_label("Load older runs")
            .flex()
            .flex_row()
            .items_center()
            .justify_center()
            .gap(px(6.))
            .h(px(36.))
            .px(px(12.))
            .bg(color(palette.bg))
            .border_1()
            .border_color(color(palette.border))
            .rounded(px(6.))
            .text_size(px(14.))
            .text_color(color(palette.ink));
        if state.runs_loading_more {
            button = button.opacity(0.65).child("Loading older runs…");
        } else {
            button = button
                .cursor_pointer()
                .hover(move |style| style.bg(color(palette.muted)))
                .on_click(cx.listener(|this, _: &ClickEvent, _, cx| this.load_more_runs(cx)))
                .child(icon(icons::CHEVRON_DOWN, 15., palette.ink2))
                .child("Load older runs");
        }
        children.push(
            div()
                .mt(px(12.))
                .flex()
                .justify_center()
                .child(button)
                .into_any_element(),
        );
    }
    if !state.runs.is_empty() {
        children.push(
            div()
                .mt(px(8.))
                .text_size(px(12.))
                .text_color(color(palette.ink3))
                .child(format!(
                    "Showing {} run{}",
                    state.runs.len(),
                    if state.runs.len() == 1 { "" } else { "s" }
                ))
                .into_any_element(),
        );
    }
    div()
        .flex()
        .flex_col()
        .children(children)
        .into_any_element()
}

fn runs_header(palette: Palette) -> AnyElement {
    let cell = |text: &'static str, width: Option<f32>, right: bool| -> AnyElement {
        let mut cell = div()
            .text_size(px(12.))
            .font_weight(FontWeight::SEMIBOLD)
            .text_color(color(palette.ink3))
            .when(right, |d| d.text_right())
            .child(text);
        if let Some(width) = width {
            cell = cell.w(px(width)).flex_shrink_0();
        } else {
            cell = cell.flex_1().min_w(px(0.));
        }
        cell.into_any_element()
    };
    div()
        .flex()
        .flex_row()
        .items_center()
        .gap(px(16.))
        .px(px(12.))
        .py(px(8.))
        .child(cell("Status", Some(112.), false))
        .child(cell("Run", None, false))
        .child(cell("Branch", Some(170.), false))
        .child(cell("Duration", Some(110.), true))
        .child(cell("Started", Some(170.), false))
        .child(div().w(px(14.)).flex_shrink_0())
        .into_any_element()
}

fn render_run_row(
    run: &RunInfo,
    now: chrono::DateTime<Utc>,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let status = status_info(&run.status, run.conclusion.as_deref());
    let id = run.id;
    let branch = run.branch.clone().unwrap_or_else(|| "–".to_owned());
    let duration = run_duration(run, now);
    let started = format_date(&run.started);
    div()
        .id(format!("run-{}", run.id))
        .role(Role::Button)
        .aria_label(format!("{}: {}, {}", run.title, run.workflow, status.label))
        .flex()
        .flex_row()
        .items_center()
        .gap(px(16.))
        .px(px(12.))
        .py(px(9.))
        .border_t_1()
        .border_color(color(palette.border))
        .cursor_pointer()
        .hover(move |style| style.bg(color(palette.subtle)))
        .on_click(cx.listener(move |this, _: &ClickEvent, _, cx| this.open_run(id, cx)))
        .child(
            div()
                .w(px(112.))
                .flex_shrink_0()
                .child(status_badge(&status, palette)),
        )
        .child(
            div()
                .flex_1()
                .min_w(px(0.))
                .flex()
                .flex_col()
                .gap(px(1.))
                .child(
                    div()
                        .text_size(px(15.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink))
                        .truncate()
                        .child(run.title.clone()),
                )
                .child(
                    div()
                        .text_size(px(12.))
                        .text_color(color(palette.ink3))
                        .truncate()
                        .child(format!(
                            "{} #{} · {}",
                            run.workflow,
                            run.number,
                            event_label(&run.event)
                        )),
                ),
        )
        .child(
            div()
                .w(px(170.))
                .flex_shrink_0()
                .font_family(mono_font())
                .text_size(px(13.))
                .text_color(color(palette.ink2))
                .truncate()
                .child(branch),
        )
        .child(
            div()
                .w(px(110.))
                .flex_shrink_0()
                .text_right()
                .text_size(px(13.))
                .text_color(color(palette.ink2))
                .whitespace_nowrap()
                .child(duration),
        )
        .child(
            div()
                .w(px(170.))
                .flex_shrink_0()
                .text_size(px(13.))
                .text_color(color(palette.ink2))
                .whitespace_nowrap()
                .child(started),
        )
        .child(icon(icons::CHEVRON_RIGHT, 14., palette.ink3))
        .into_any_element()
}

fn render_detail(
    app: &DashboardApp,
    detail: &crate::model::RunDetail,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let summary = detail.summary();
    let run = &detail.run;
    let mut children: Vec<AnyElement> = Vec::new();

    let back = div()
        .id("back-to-runs")
        .role(Role::Link)
        .aria_label("Back to all runs")
        .flex()
        .flex_row()
        .items_center()
        .gap(px(4.))
        .cursor_pointer()
        .text_size(px(14.))
        .text_color(color(palette.link))
        .hover(move |style| style.underline())
        .on_click(cx.listener(|this, _: &ClickEvent, _, cx| this.back_to_runs(cx)))
        .child(icon(icons::CHEVRON_LEFT, 15., palette.link))
        .child("All runs")
        .into_any_element();
    children.push(back);

    let status = status_info(&run.status, run.conclusion.as_deref());
    let branch = run.branch.clone().unwrap_or_else(|| "–".to_owned());
    let mut meta: Vec<AnyElement> = Vec::new();
    meta.push(status_badge(&status, palette));
    meta.push(meta_separator(palette));
    meta.push(
        div()
            .text_size(px(14.))
            .text_color(color(palette.ink2))
            .child(format!("{} #{}", run.workflow, run.number))
            .into_any_element(),
    );
    meta.push(meta_separator(palette));
    meta.push(
        div()
            .font_family(mono_font())
            .text_size(px(12.))
            .px(px(6.))
            .py(px(1.))
            .bg(color(palette.muted))
            .rounded(px(4.))
            .text_color(color(palette.ink2))
            .child(branch)
            .into_any_element(),
    );
    meta.push(meta_separator(palette));
    meta.push(
        div()
            .text_size(px(14.))
            .text_color(color(palette.ink2))
            .child(event_label(&run.event))
            .into_any_element(),
    );
    meta.push(meta_separator(palette));
    meta.push(
        div()
            .text_size(px(14.))
            .text_color(color(palette.ink2))
            .child(format_date(&run.started))
            .into_any_element(),
    );
    meta.push(meta_separator(palette));
    meta.push(link("open-run", "Open on GitHub", run.url.clone(), palette));

    children.push(
        div()
            .mt(px(10.))
            .mb(px(20.))
            .flex()
            .flex_col()
            .gap(px(8.))
            .child(
                div()
                    .text_size(px(24.))
                    .line_height(px(31.))
                    .font_weight(FontWeight::SEMIBOLD)
                    .text_color(color(palette.ink))
                    .child(run.title.clone()),
            )
            .child(
                div()
                    .flex()
                    .flex_row()
                    .flex_wrap()
                    .items_center()
                    .gap(px(8.))
                    .children(meta),
            )
            .into_any_element(),
    );

    if summary.with_data_count > 0 {
        children.push(render_hero(&summary, palette));
    } else {
        let (title, body) = if summary.uses_fastci {
            (
                "FastCi ran, but published no savings",
                if summary.unread_count > 0 {
                    format!(
                        "{} could not be read.",
                        count(summary.unread_count as u64, "job log")
                    )
                } else if run.status != "completed" {
                    "Logs can be read when a job finishes. Refresh later.".to_owned()
                } else {
                    "The dashboard reads the job logs. To see savings here, use fastci run, or print the cache statistics after the build (recent FastCi actions also record the first reading automatically):".to_owned()
                },
            )
        } else if summary.unread_count > 0 {
            (
                "No FastCi data could be read",
                format!(
                    "{} could not be read.",
                    count(summary.unread_count as u64, "job log")
                ),
            )
        } else if run.status != "completed" {
            (
                "No FastCi data yet",
                "Logs can be read when a job finishes. Refresh later.".to_owned(),
            )
        } else {
            (
                "No FastCi data in this run",
                "The dashboard reads the job logs. To see savings here, use fastci run, or print the cache statistics after the build (recent FastCi actions also record the first reading automatically):".to_owned(),
            )
        };
        let mut content = vec![paragraph(body, palette.ink2)];
        if summary.unread_count == 0 && run.status == "completed" {
            content.push(code_with_copy(
                SETUP,
                "setup-snippet",
                palette,
                app.copied.as_deref() == Some("setup-snippet"),
                cx,
            ));
        }
        children.push(state_panel(
            palette,
            icons::INFO,
            palette.ink3,
            title,
            content,
            Vec::new(),
        ));
    }

    children.push(render_tiles(run, &summary, palette));

    let jobs_count = detail.jobs.len();
    children.push(
        div()
            .flex()
            .flex_row()
            .items_baseline()
            .gap(px(8.))
            .child(
                div()
                    .text_size(px(18.))
                    .font_weight(FontWeight::SEMIBOLD)
                    .text_color(color(palette.ink))
                    .child("Jobs"),
            )
            .child(
                div()
                    .text_size(px(14.))
                    .text_color(color(palette.ink3))
                    .child(format!("({jobs_count})")),
            )
            .into_any_element(),
    );
    children.push(
        div()
            .mt(px(4.))
            .mb(px(8.))
            .text_size(px(13.))
            .text_color(color(palette.ink3))
            .child(if summary.with_data_count > 0 {
                "Bars show the estimated time saved in each job. Open a job for its details."
            } else {
                "Open a job for its details."
            })
            .into_any_element(),
    );
    children.push(jobs_header(palette));

    let mut jobs: Vec<AnyElement> = Vec::new();
    for job in detail.ordered_jobs() {
        jobs.push(render_job(job, summary.max_saved_s, app, palette, cx));
    }
    children.push(div().flex().flex_col().children(jobs).into_any_element());

    if summary.with_data_count > 0 {
        children.push(render_method(app, palette, cx));
    }
    div()
        .flex()
        .flex_col()
        .children(children)
        .into_any_element()
}

fn jobs_header(palette: Palette) -> AnyElement {
    div()
        .flex()
        .flex_row()
        .items_center()
        .gap(px(16.))
        .px(px(12.))
        .py(px(6.))
        .text_size(px(12.))
        .font_weight(FontWeight::SEMIBOLD)
        .text_color(color(palette.ink3))
        .child(div().w(px(16.)).flex_shrink_0().child(""))
        .child(div().w(px(96.)).flex_shrink_0().child("Status"))
        .child(div().flex_1().min_w(px(0.)).child("Job"))
        .child(
            div()
                .w(px(96.))
                .flex_shrink_0()
                .text_right()
                .child("Duration"),
        )
        .child(div().w(px(160.)).flex_shrink_0().child(""))
        .child(
            div()
                .w(px(120.))
                .flex_shrink_0()
                .text_right()
                .child("Saved"),
        )
        .into_any_element()
}

fn render_hero(summary: &crate::model::DetailSummary, palette: Palette) -> AnyElement {
    let saved = summary.saved_s.unwrap_or(0.0);
    let mut note = format!(
        "Compute time not spent, added up over {}. Jobs and compilers run in parallel, so the run itself gets shorter by less than this.",
        count(summary.with_data_count as u64, "job")
    );
    if summary.unread_count > 0 {
        note.push_str(&format!(
            " Not included: {} that could not be read.",
            count(summary.unread_count as u64, "job log")
        ));
    }
    if saved < 0.0 {
        note.push_str(" The estimate is negative because cache hits took longer than compiling.");
    }
    div()
        .p(px(24.))
        .bg(color(palette.field))
        .rounded(px(8.))
        .flex()
        .flex_col()
        .child(
            div()
                .flex()
                .flex_row()
                .items_center()
                .gap(px(8.))
                .child(
                    div()
                        .text_size(px(16.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.hero_text))
                        .child("Time saved by FastCi"),
                )
                .child(
                    div()
                        .px(px(8.))
                        .py(px(2.))
                        .bg(hsla(0., 0., 1., 0.14))
                        .border_1()
                        .border_color(hsla(0., 0., 1., 0.55))
                        .rounded(px(4.))
                        .text_size(px(12.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.hero_text))
                        .child("Estimate"),
                ),
        )
        .child(
            div()
                .mt(px(4.))
                .text_size(px(64.))
                .line_height(px(70.))
                .font_weight(FontWeight::BOLD)
                .text_color(color(palette.hero_text))
                .whitespace_nowrap()
                .child(format_time(saved)),
        )
        .child(
            div()
                .mt(px(8.))
                .max_w(px(640.))
                .text_size(px(15.))
                .line_height(px(22.))
                .text_color(hsla(0., 0., 1., 0.94))
                .child(note),
        )
        .into_any_element()
}

fn render_tiles(
    run: &RunInfo,
    summary: &crate::model::DetailSummary,
    palette: Palette,
) -> AnyElement {
    let hit_value = match cache_hit_percent(summary.hits, summary.cacheable) {
        Some(percent) => format!("{percent}%"),
        None => "No data".to_owned(),
    };
    let hit_note = (summary.cacheable > 0).then(|| {
        format!(
            "{} of {}",
            commas(summary.hits),
            count(summary.cacheable, "cacheable call")
        )
    });
    let reused_value = if summary.steps > 0 {
        format!("{} of {}", summary.reused, summary.steps)
    } else {
        "No data".to_owned()
    };
    let reused_note = (summary.steps > 0)
        .then(|| format!("in {}", count(summary.pipelines_count as u64, "fastci run")));
    let duration = run_duration(run, Utc::now());
    div()
        .flex()
        .flex_row()
        .flex_wrap()
        .gap(px(12.))
        .mt(px(12.))
        .mb(px(32.))
        .child(tile(
            "Run duration",
            duration.clone(),
            None,
            icons::CLOCK,
            format!("Run duration: {duration}"),
            palette,
        ))
        .child(tile(
            "Compiler cache hits",
            hit_value.clone(),
            hit_note.clone(),
            icons::DATABASE,
            format!(
                "Compiler cache hits: {}{}",
                hit_value,
                hit_note.map(|note| format!(", {note}")).unwrap_or_default()
            ),
            palette,
        ))
        .child(tile(
            "Pipeline steps reused",
            reused_value.clone(),
            reused_note.clone(),
            icons::LAYERS,
            format!(
                "Pipeline steps reused: {}{}",
                reused_value,
                reused_note
                    .map(|note| format!(", {note}"))
                    .unwrap_or_default()
            ),
            palette,
        ))
        .into_any_element()
}

#[allow(clippy::too_many_arguments)]
pub(crate) fn tile(
    label: &'static str,
    value: String,
    note: Option<String>,
    icon_data: &'static [u8],
    aria: String,
    palette: Palette,
) -> AnyElement {
    div()
        .id(format!("tile-{label}"))
        .role(Role::Group)
        .aria_label(aria)
        .flex_1()
        .min_w(px(190.))
        .p(px(16.))
        .bg(color(palette.subtle))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(8.))
        .flex()
        .flex_col()
        .child(
            div()
                .flex()
                .flex_row()
                .items_center()
                .justify_between()
                .gap(px(8.))
                .child(
                    div()
                        .text_size(px(13.))
                        .font_weight(FontWeight::MEDIUM)
                        .text_color(color(palette.ink2))
                        .child(label),
                )
                .child(icon(icon_data, 16., palette.ink3)),
        )
        .child(
            div()
                .mt(px(4.))
                .text_size(px(24.))
                .line_height(px(30.))
                .font_weight(FontWeight::SEMIBOLD)
                .text_color(color(palette.ink))
                .child(value),
        )
        .when_some(note, |d, note| {
            d.child(
                div()
                    .text_size(px(13.))
                    .text_color(color(palette.ink3))
                    .child(note),
            )
        })
        .into_any_element()
}

fn render_job(
    job: &Job,
    max_saved: f64,
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let id = job.id;
    let expanded = app.expanded_jobs.contains(&id);
    let status = status_info(&job.status, job.conclusion.as_deref());
    let duration = job_duration(job);
    let saved_text = match job.saved_s {
        Some(saved) => format!("{} saved", format_time(saved)),
        None => "No data".to_owned(),
    };
    let bar_width = match job.saved_s {
        Some(saved) if saved > 0.0 && max_saved > 0.0 => {
            Some(((160.0 * saved / max_saved) as f32).max(2.0))
        }
        _ => None,
    };
    let bar = div()
        .w(px(160.))
        .flex_shrink_0()
        .h(px(12.))
        .border_l_1()
        .border_color(color(palette.ink3))
        .bg(color(palette.muted))
        .rounded(px(2.))
        .children(bar_width.map(|width| {
            div()
                .h_full()
                .w(px(width))
                .bg(color(palette.bar_hit))
                .rounded(px(2.))
                .into_any_element()
        }));

    let summary_row = div()
        .id(format!("job-summary-{}", id))
        .role(Role::Button)
        .aria_label(format!("Job {}, {}", job.name, status.label))
        .aria_expanded(expanded)
        .flex()
        .flex_row()
        .items_center()
        .gap(px(16.))
        .px(px(12.))
        .py(px(10.))
        .cursor_pointer()
        .when(expanded, move |d| d.bg(color(palette.subtle)))
        .hover(move |style| style.bg(color(palette.subtle)))
        .on_click(cx.listener(move |this, _: &ClickEvent, _, cx| this.toggle_job(id, cx)))
        .child(div().w(px(16.)).flex_shrink_0().child(icon(
            if expanded {
                icons::CHEVRON_DOWN
            } else {
                icons::CHEVRON_RIGHT
            },
            14.,
            palette.ink3,
        )))
        .child(
            div()
                .w(px(96.))
                .flex_shrink_0()
                .child(status_badge(&status, palette)),
        )
        .child(
            div()
                .flex_1()
                .min_w(px(0.))
                .text_size(px(14.))
                .font_weight(FontWeight::SEMIBOLD)
                .text_color(color(palette.ink))
                .truncate()
                .child(job.name.clone()),
        )
        .child(
            div()
                .w(px(96.))
                .flex_shrink_0()
                .text_right()
                .text_size(px(13.))
                .text_color(color(palette.ink2))
                .whitespace_nowrap()
                .child(duration),
        )
        .child(bar)
        .child(
            div()
                .w(px(120.))
                .flex_shrink_0()
                .text_right()
                .text_size(px(13.))
                .text_color(color(if job.saved_s.is_none() {
                    palette.ink3
                } else {
                    palette.ink2
                }))
                .whitespace_nowrap()
                .child(saved_text),
        );

    div()
        .border_t_1()
        .border_color(color(palette.border))
        .flex()
        .flex_col()
        .child(summary_row)
        .when(expanded, |d| d.child(render_job_body(job, palette, cx)))
        .into_any_element()
}

fn render_job_body(job: &Job, palette: Palette, _cx: &mut Context<DashboardApp>) -> AnyElement {
    let mut children: Vec<AnyElement> = Vec::new();
    if let Some(error) = &job.error {
        children.push(error_paragraph(error, palette));
    } else if job.status != "completed" {
        children.push(paragraph(
            "The log can be read when the job finishes.",
            palette.ink2,
        ));
    } else if job.is_skipped() {
        children.push(paragraph("This job was skipped.", palette.ink2));
    } else if !job.uses_fastci {
        children.push(paragraph("No FastCi data in this job.", palette.ink2));
    } else if job.pipelines.is_empty() && job.caches.is_empty() {
        children.push(paragraph(
            "This job set up FastCi, but its log has no FastCi numbers.",
            palette.ink2,
        ));
    }

    for cache in &job.caches {
        children.extend(render_cache(cache, palette));
    }
    if !job.pipelines.is_empty() {
        children.push(render_pipelines(&job.pipelines, palette));
    }
    children.push(
        div()
            .mt(px(6.))
            .child(link(
                format!("job-link-{}", job.id),
                "Open job on GitHub",
                job.url.clone(),
                palette,
            ))
            .into_any_element(),
    );
    div()
        .px(px(12.))
        .pl(px(44.))
        .pt(px(4.))
        .pb(px(16.))
        .flex()
        .flex_col()
        .gap(px(8.))
        .children(children)
        .into_any_element()
}

fn render_cache(cache: &CacheDelta, palette: Palette) -> Vec<AnyElement> {
    match cache {
        CacheDelta::Single => vec![info_callout(palette, NOTE_SINGLE)],
        CacheDelta::Reset => vec![info_callout(palette, NOTE_RESET)],
        CacheDelta::Work(work) => render_cache_work(work, palette),
    }
}

fn render_cache_work(work: &CacheWork, palette: Palette) -> Vec<AnyElement> {
    let mut out: Vec<AnyElement> = Vec::new();
    out.push(
        div()
            .mt(px(6.))
            .text_size(px(15.))
            .font_weight(FontWeight::SEMIBOLD)
            .text_color(color(palette.ink))
            .child("Compiler cache")
            .into_any_element(),
    );

    let hits = work.hits.saturating_add(work.remote_hits);
    let parts: [(&'static str, u64, u32); 4] = [
        ("Hits", hits, palette.bar_hit),
        ("Misses", work.misses, palette.miss),
        ("Not cacheable", work.uncacheable, palette.none),
        ("Failed", work.failed, palette.ink),
    ];
    let total = hits
        .saturating_add(work.misses)
        .saturating_add(work.uncacheable)
        .saturating_add(work.failed);
    if total > 0 {
        let mut segments: Vec<AnyElement> = Vec::new();
        for (_, amount, hex) in parts {
            if amount > 0 {
                segments.push(
                    div()
                        .flex_grow(amount as f32)
                        .min_w(px(3.))
                        .h_full()
                        .bg(color(hex))
                        .rounded(px(2.))
                        .into_any_element(),
                );
            }
        }
        out.push(
            div()
                .mt(px(10.))
                .mb(px(10.))
                .p(px(2.))
                .border_1()
                .border_color(color(palette.border))
                .rounded(px(4.))
                .child(
                    div()
                        .flex()
                        .flex_row()
                        .gap(px(2.))
                        .h(px(10.))
                        .children(segments),
                )
                .into_any_element(),
        );
    } else {
        out.push(paragraph("No compiler invocations recorded.", palette.ink3));
    }

    let aria = format!(
        "Cache calls: {} hits ({} remote); {} misses; {} not cacheable; {} failed",
        hits, work.remote_hits, work.misses, work.uncacheable, work.failed
    );
    let mut legend: Vec<AnyElement> = Vec::new();
    for (name, amount, hex) in parts {
        let remote = work.remote_hits;
        legend.push(
            div()
                .flex()
                .flex_row()
                .items_center()
                .gap(px(5.))
                .child(
                    div()
                        .size(px(10.))
                        .flex_shrink_0()
                        .rounded(px(2.))
                        .bg(color(hex)),
                )
                .child(
                    div()
                        .text_size(px(13.))
                        .text_color(color(palette.ink2))
                        .child(format!("{name} ")),
                )
                .child(
                    div()
                        .text_size(px(13.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink))
                        .child(commas(amount)),
                )
                .when(name == "Hits" && remote > 0, move |d| {
                    d.child(
                        div()
                            .text_size(px(12.))
                            .text_color(color(palette.ink3))
                            .child(format!("({} remote)", commas(remote))),
                    )
                })
                .into_any_element(),
        );
    }
    let _ = aria;
    out.push(
        div()
            .flex()
            .flex_row()
            .flex_wrap()
            .gap(px(20.))
            .children(legend)
            .into_any_element(),
    );

    match work.saved_s {
        Some(saved) => out.push(
            div()
                .flex()
                .flex_row()
                .items_center()
                .gap(px(4.))
                .text_size(px(14.))
                .text_color(color(palette.ink2))
                .child("Estimated time saved:")
                .child(
                    div()
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink))
                        .child(format_time(saved)),
                )
                .into_any_element(),
        ),
        None => out.push(callout(
            palette,
            "warn",
            vec![div().child(UNKNOWN_SAVED).into_any_element()],
        )),
    }

    if !work.reasons.is_empty() {
        let mut reasons: Vec<(&String, &u64)> = work.reasons.iter().collect();
        reasons.sort_by(|a, b| b.1.cmp(a.1).then_with(|| a.0.cmp(b.0)));
        let mut chips: Vec<AnyElement> = Vec::new();
        for (reason, amount) in reasons {
            chips.push(
                div()
                    .flex()
                    .flex_row()
                    .items_center()
                    .gap(px(4.))
                    .px(px(6.))
                    .py(px(2.))
                    .bg(color(palette.muted))
                    .rounded(px(4.))
                    .text_size(px(12.))
                    .text_color(color(palette.ink2))
                    .child(reason.clone())
                    .child(
                        div()
                            .font_weight(FontWeight::SEMIBOLD)
                            .text_color(color(palette.ink))
                            .child(commas(*amount)),
                    )
                    .into_any_element(),
            );
        }
        out.push(
            div()
                .flex()
                .flex_col()
                .gap(px(4.))
                .child(
                    div()
                        .text_size(px(13.))
                        .text_color(color(palette.ink3))
                        .child("Why not cacheable"),
                )
                .child(
                    div()
                        .flex()
                        .flex_row()
                        .flex_wrap()
                        .gap(px(6.))
                        .children(chips),
                )
                .into_any_element(),
        );
    }
    out
}

fn render_pipelines(pipelines: &[Pipeline], palette: Palette) -> AnyElement {
    let columns: [(&'static str, f32); 8] = [
        ("Pipeline", 220.),
        ("Result", 80.),
        ("Executed", 82.),
        ("Reused", 74.),
        ("Failed", 72.),
        ("Skipped", 78.),
        ("Took", 90.),
        ("Saved", 90.),
    ];
    let mut rows: Vec<AnyElement> = Vec::new();
    let header_cells: Vec<AnyElement> = columns
        .iter()
        .enumerate()
        .map(|(index, (label, width))| {
            div()
                .w(px(*width))
                .flex_shrink_0()
                .text_size(px(12.))
                .font_weight(FontWeight::SEMIBOLD)
                .text_color(color(palette.ink3))
                .when(index >= 2, |d| d.text_right())
                .child((*label).to_owned())
                .into_any_element()
        })
        .collect();
    rows.push(
        div()
            .flex()
            .flex_row()
            .gap(px(20.))
            .py(px(6.))
            .children(header_cells)
            .into_any_element(),
    );
    for (row_index, pipeline) in pipelines.iter().enumerate() {
        let result_color = if pipeline.ok { palette.ok } else { palette.bad };
        let values: [String; 8] = [
            pipeline.name.clone(),
            if pipeline.ok { "pass" } else { "fail" }.to_owned(),
            pipeline.executed.to_string(),
            pipeline.reused.to_string(),
            pipeline.failed.to_string(),
            pipeline.skipped.to_string(),
            format_time(pipeline.wall_s),
            format_time(pipeline.saved_s),
        ];
        let cells: Vec<AnyElement> = values
            .into_iter()
            .enumerate()
            .map(|(index, value)| {
                let cell = div()
                    .w(px(columns[index].1))
                    .flex_shrink_0()
                    .text_size(px(13.))
                    .text_color(color(palette.ink2))
                    .when(index == 0, |d| d.truncate())
                    .when(index == 1, move |d| {
                        d.text_color(color(result_color))
                            .font_weight(FontWeight::SEMIBOLD)
                    })
                    .when(index == 7, |d| {
                        d.text_color(color(palette.ink))
                            .font_weight(FontWeight::SEMIBOLD)
                    })
                    .when(index >= 2, |d| d.text_right());
                cell.child(value).into_any_element()
            })
            .collect();
        rows.push(
            div()
                .flex()
                .flex_row()
                .gap(px(20.))
                .py(px(7.))
                .border_t_1()
                .border_color(color(palette.border))
                .when(row_index % 2 == 1, move |d| d.bg(color(palette.subtle)))
                .children(cells)
                .into_any_element(),
        );
    }
    div()
        .mt(px(8.))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(6.))
        .child(
            div()
                .id("pipeline-scroll")
                .min_w(px(0.))
                .w_full()
                .overflow_x_scroll()
                .px(px(8.))
                .py(px(4.))
                .child(div().flex().flex_col().w(px(926.)).children(rows)),
        )
        .into_any_element()
}

fn render_method(
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let mut children: Vec<AnyElement> = Vec::new();
    children.push(
        div()
            .id("method-toggle")
            .role(Role::Button)
            .aria_label("How this estimate is made")
            .aria_expanded(app.method_open)
            .flex()
            .flex_row()
            .items_center()
            .gap(px(6.))
            .px(px(10.))
            .py(px(8.))
            .cursor_pointer()
            .rounded(px(6.))
            .hover(move |style| style.bg(color(palette.muted)))
            .text_size(px(14.))
            .font_weight(FontWeight::SEMIBOLD)
            .text_color(color(palette.ink))
            .on_click(cx.listener(|this, _: &ClickEvent, _, cx| this.toggle_method(cx)))
            .child(icon(
                if app.method_open {
                    icons::CHEVRON_DOWN
                } else {
                    icons::CHEVRON_RIGHT
                },
                14.,
                palette.ink3,
            ))
            .child("How this estimate is made")
            .into_any_element(),
    );
    if app.method_open {
        let items = [
            (
                Some("Pipeline steps:"),
                "the duration FastCi recorded when it last executed each reused step, as printed by fastci run. Restoring the step from the cache is not subtracted.",
            ),
            (
                Some("Compiler cache:"),
                "hits in this job x the average time of a real compile in the same cache, minus the time spent on the hits. It comes from the first and last fastci stats --json in the job log.",
            ),
            (
                None,
                "Restoring and saving the cache between runs (actions/cache) is not counted.",
            ),
        ];
        for (lead, body) in items {
            let text_block = match lead {
                Some(lead) => div()
                    .flex()
                    .flex_row()
                    .items_start()
                    .gap(px(4.))
                    .flex_1()
                    .child(
                        div()
                            .flex_shrink_0()
                            .font_weight(FontWeight::SEMIBOLD)
                            .text_color(color(palette.ink))
                            .child(lead),
                    )
                    .child(
                        div()
                            .flex_1()
                            .text_size(px(14.))
                            .line_height(px(21.))
                            .text_color(color(palette.ink2))
                            .child(body),
                    ),
                None => div()
                    .flex_1()
                    .text_size(px(14.))
                    .line_height(px(21.))
                    .text_color(color(palette.ink2))
                    .child(body),
            };
            children.push(
                div()
                    .flex()
                    .flex_row()
                    .items_start()
                    .gap(px(6.))
                    .mt(px(6.))
                    .px(px(10.))
                    .max_w(px(860.))
                    .child(
                        div()
                            .mt(px(8.))
                            .size(px(4.))
                            .flex_shrink_0()
                            .rounded(px(2.))
                            .bg(color(palette.ink3)),
                    )
                    .child(text_block)
                    .into_any_element(),
            );
        }
    }
    div()
        .mt(px(24.))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(8.))
        .bg(color(palette.subtle))
        .pb(px(if app.method_open { 12. } else { 0. }))
        .child(div().flex().flex_col().children(children))
        .into_any_element()
}

fn status_badge(status: &StatusInfo, palette: Palette) -> AnyElement {
    let hex = match status.kind {
        StatusKind::Ok => palette.ok,
        StatusKind::Bad => palette.bad,
        StatusKind::Run => palette.warn,
        StatusKind::Off => palette.ink3,
    };
    let bg = match status.kind {
        StatusKind::Ok => Some(palette.ok_bg),
        StatusKind::Bad => Some(palette.bad_bg),
        StatusKind::Run => Some(palette.warn_bg),
        StatusKind::Off => None,
    };
    let mut badge = div()
        .flex()
        .flex_row()
        .items_center()
        .gap(px(5.))
        .text_size(px(13.))
        .font_weight(FontWeight::SEMIBOLD)
        .text_color(color(hex))
        .whitespace_nowrap();
    if let Some(bg) = bg {
        badge = badge.px(px(7.)).py(px(2.)).rounded(px(4.)).bg(color(bg));
    }
    badge
        .child(status.icon)
        .child(status.label.clone())
        .into_any_element()
}

fn meta_separator(palette: Palette) -> AnyElement {
    div()
        .text_color(color(palette.ink3))
        .child("·")
        .into_any_element()
}

fn avatar(
    login: &str,
    image: Option<std::sync::Arc<Image>>,
    palette: Palette,
    size: f32,
) -> AnyElement {
    let radius = size / 2.;
    if let Some(image) = image {
        return gpui::img(image)
            .size(px(size))
            .flex_shrink_0()
            .object_fit(ObjectFit::Cover)
            .into_any_element();
    }
    let initial = login
        .chars()
        .next()
        .and_then(|ch| ch.to_uppercase().next())
        .unwrap_or('?');
    div()
        .size(px(size))
        .flex_shrink_0()
        .flex()
        .items_center()
        .justify_center()
        .rounded(px(radius))
        .bg(color(palette.field))
        .font_weight(FontWeight::BOLD)
        .text_size(px(if size >= 28. { 15. } else { 12. }))
        .text_color(color(palette.hero_text))
        .child(initial.to_string())
        .into_any_element()
}

pub(crate) fn state_panel(
    palette: Palette,
    icon_data: &'static [u8],
    icon_hex: u32,
    title: &str,
    mut children: Vec<AnyElement>,
    actions: Vec<AnyElement>,
) -> AnyElement {
    if !actions.is_empty() {
        children.push(
            div()
                .mt(px(8.))
                .flex()
                .flex_row()
                .flex_wrap()
                .items_center()
                .gap(px(8.))
                .children(actions)
                .into_any_element(),
        );
    }
    div()
        .p(px(22.))
        .max_w(px(720.))
        .bg(color(palette.subtle))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(8.))
        .flex()
        .flex_row()
        .items_start()
        .gap(px(14.))
        .child(
            div()
                .size(px(36.))
                .flex_shrink_0()
                .flex()
                .items_center()
                .justify_center()
                .rounded(px(6.))
                .bg(color(palette.muted))
                .child(icon(icon_data, 18., icon_hex)),
        )
        .child(
            div()
                .flex_1()
                .min_w(px(0.))
                .flex()
                .flex_col()
                .gap(px(8.))
                .child(
                    div()
                        .text_size(px(18.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink))
                        .child(title.to_owned()),
                )
                .children(children),
        )
        .into_any_element()
}

fn loading_panel(palette: Palette, title: &str, body: &str) -> AnyElement {
    state_panel(
        palette,
        icons::REFRESH,
        palette.ink3,
        title,
        vec![paragraph(body, palette.ink2)],
        Vec::new(),
    )
}

fn loading_runs_panel(palette: Palette, repo: &str) -> AnyElement {
    let mut rows: Vec<AnyElement> = Vec::new();
    for index in 0..5 {
        rows.push(skeleton_row(palette, index));
    }
    state_panel(
        palette,
        icons::ACTIVITY,
        palette.ink3,
        &format!("Loading CI runs for {repo}"),
        vec![div()
            .flex()
            .flex_col()
            .gap(px(6.))
            .children(rows)
            .into_any_element()],
        Vec::new(),
    )
}

fn loading_detail_panel(run: Option<&RunInfo>, palette: Palette) -> AnyElement {
    let mut children: Vec<AnyElement> = Vec::new();
    if let Some(run) = run {
        let status = status_info(&run.status, run.conclusion.as_deref());
        children.push(
            div()
                .flex()
                .flex_col()
                .gap(px(6.))
                .child(
                    div()
                        .text_size(px(22.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink))
                        .child(run.title.clone()),
                )
                .child(
                    div()
                        .flex()
                        .flex_row()
                        .items_center()
                        .gap(px(8.))
                        .child(status_badge(&status, palette))
                        .child(format!("{} #{}", run.workflow, run.number)),
                )
                .into_any_element(),
        );
        children.push(
            div()
                .mt(px(16.))
                .h(px(140.))
                .rounded(px(8.))
                .bg(color(palette.field))
                .opacity(0.35)
                .into_any_element(),
        );
    }
    children.push(
        div()
            .mt(px(16.))
            .flex()
            .flex_row()
            .gap(px(12.))
            .children((0..3).map(|_| {
                div()
                    .flex_1()
                    .h(px(78.))
                    .rounded(px(8.))
                    .bg(color(palette.subtle))
                    .border_1()
                    .border_color(color(palette.border))
                    .into_any_element()
            }))
            .into_any_element(),
    );
    children.push(
        div()
            .mt(px(8.))
            .text_size(px(14.))
            .text_color(color(palette.ink3))
            .child("Reading job logs… Large runs can take a few seconds.")
            .into_any_element(),
    );
    div()
        .flex()
        .flex_col()
        .children(children)
        .into_any_element()
}

fn skeleton_row(palette: Palette, index: usize) -> AnyElement {
    let widths = [38.0, 46.0, 30.0, 42.0, 35.0];
    div()
        .flex()
        .flex_row()
        .items_center()
        .gap(px(12.))
        .py(px(8.))
        .border_t_1()
        .border_color(color(palette.border))
        .child(
            div()
                .w(px(78.))
                .h(px(14.))
                .rounded(px(4.))
                .bg(color(palette.muted))
                .opacity(0.75),
        )
        .child(
            div()
                .flex_1()
                .h(px(14.))
                .rounded(px(4.))
                .bg(color(palette.muted))
                .opacity(0.55 + (index % 3) as f32 * 0.1)
                .max_w(px(widths[index % widths.len()] * 4.5)),
        )
        .child(
            div()
                .w(px(70.))
                .h(px(12.))
                .rounded(px(4.))
                .bg(color(palette.muted))
                .opacity(0.6),
        )
        .into_any_element()
}

fn error_panel(
    error: &str,
    palette: Palette,
    copied: bool,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    div()
        .p(px(20.))
        .max_w(px(720.))
        .bg(color(palette.bad_bg))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(8.))
        .flex()
        .flex_row()
        .items_start()
        .gap(px(14.))
        .child(
            div()
                .size(px(36.))
                .flex_shrink_0()
                .flex()
                .items_center()
                .justify_center()
                .rounded(px(6.))
                .bg(color(palette.bg))
                .child(icon(icons::ALERT, 18., palette.bad)),
        )
        .child(
            div()
                .flex_1()
                .min_w(px(0.))
                .flex()
                .flex_col()
                .gap(px(8.))
                .child(
                    div()
                        .text_size(px(18.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink))
                        .child("Something went wrong"),
                )
                .child(
                    div()
                        .text_size(px(14.))
                        .line_height(px(21.))
                        .text_color(color(palette.ink2))
                        .child(error.to_owned()),
                )
                .child(
                    div()
                        .mt(px(4.))
                        .flex()
                        .flex_row()
                        .flex_wrap()
                        .items_center()
                        .gap(px(8.))
                        .child(primary_button(
                            "error-retry",
                            "Try again",
                            Some(icons::REFRESH),
                            palette,
                            cx,
                            |app, cx| app.refresh(cx),
                        ))
                        .child(copy_chip(
                            "error-copy",
                            error,
                            if copied { "Copied" } else { "Copy error" },
                            palette,
                            cx,
                        )),
                ),
        )
        .into_any_element()
}

pub(crate) fn callout(palette: Palette, kind: &str, children: Vec<AnyElement>) -> AnyElement {
    let (bg, icon_data, icon_hex) = match kind {
        "bad" => (palette.bad_bg, icons::ALERT, palette.bad),
        "ok" => (palette.ok_bg, icons::CHECK, palette.ok),
        _ => (palette.warn_bg, icons::INFO, palette.warn),
    };
    div()
        .p(px(10.))
        .flex()
        .flex_row()
        .items_start()
        .gap(px(8.))
        .bg(color(bg))
        .rounded(px(6.))
        .border_1()
        .border_color(color(palette.border))
        .child(icon(icon_data, 15., icon_hex))
        .child(
            div()
                .flex_1()
                .min_w(px(0.))
                .text_size(px(13.))
                .line_height(px(19.))
                .text_color(color(palette.ink2))
                .children(children)
                .into_any_element(),
        )
        .into_any_element()
}

fn info_callout(palette: Palette, text: &str) -> AnyElement {
    callout(
        palette,
        "info",
        vec![div().child(text.to_owned()).into_any_element()],
    )
}

pub(crate) fn secondary_button(
    id: &'static str,
    label: &str,
    icon_data: Option<&'static [u8]>,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
    action: impl Fn(&mut DashboardApp, &mut Context<DashboardApp>) + 'static,
) -> AnyElement {
    div()
        .id(id)
        .role(Role::Button)
        .aria_label(label.to_owned())
        .flex()
        .flex_row()
        .items_center()
        .justify_center()
        .gap(px(6.))
        .h(px(36.))
        .px(px(12.))
        .bg(color(palette.bg))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(6.))
        .cursor_pointer()
        .text_size(px(14.))
        .text_color(color(palette.ink))
        .hover(move |style| style.bg(color(palette.muted)))
        .on_click(cx.listener(move |this, _: &ClickEvent, _, cx| action(this, cx)))
        .when_some(icon_data, |d, data| d.child(icon(data, 15., palette.ink2)))
        .child(label.to_owned())
        .into_any_element()
}

pub(crate) fn primary_button(
    id: &'static str,
    label: &str,
    icon_data: Option<&'static [u8]>,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
    action: impl Fn(&mut DashboardApp, &mut Context<DashboardApp>) + 'static,
) -> AnyElement {
    div()
        .id(id)
        .role(Role::Button)
        .aria_label(label.to_owned())
        .flex()
        .flex_row()
        .items_center()
        .justify_center()
        .gap(px(6.))
        .h(px(36.))
        .px(px(12.))
        .bg(color(palette.field))
        .rounded(px(6.))
        .cursor_pointer()
        .text_size(px(14.))
        .font_weight(FontWeight::SEMIBOLD)
        .text_color(color(palette.hero_text))
        .hover(move |style| style.bg(color(palette.selected_hover)))
        .on_click(cx.listener(move |this, _: &ClickEvent, _, cx| action(this, cx)))
        .when_some(icon_data, |d, data| {
            d.child(icon(data, 15., palette.hero_text))
        })
        .child(label.to_owned())
        .into_any_element()
}

fn link_button(id: &'static str, label: &str, url: String, palette: Palette) -> AnyElement {
    div()
        .id(id)
        .role(Role::Link)
        .aria_label(label.to_owned())
        .flex()
        .flex_row()
        .items_center()
        .gap(px(6.))
        .h(px(36.))
        .px(px(12.))
        .bg(color(palette.bg))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(6.))
        .cursor_pointer()
        .text_size(px(14.))
        .text_color(color(palette.ink))
        .hover(move |style| style.bg(color(palette.muted)))
        .on_click(move |_: &ClickEvent, _: &mut Window, _: &mut gpui::App| {
            crate::format::open_url(&url);
        })
        .child(icon(icons::EXTERNAL, 15., palette.ink2))
        .child(label.to_owned())
        .into_any_element()
}

pub(crate) fn copy_chip(
    key: &str,
    text: &str,
    label: &str,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let key_owned = key.to_owned();
    let text_owned = text.to_owned();
    let is_copied = label == "Copied";
    div()
        .id(format!("copy-{key}"))
        .role(Role::Button)
        .aria_label("Copy to clipboard")
        .flex()
        .flex_row()
        .items_center()
        .gap(px(4.))
        .px(px(8.))
        .py(px(3.))
        .rounded(px(4.))
        .border_1()
        .border_color(color(palette.border))
        .bg(color(palette.bg))
        .cursor_pointer()
        .text_size(px(12.))
        .text_color(color(if is_copied { palette.ok } else { palette.ink2 }))
        .hover(move |style| style.bg(color(palette.muted)))
        .on_click(cx.listener(move |this, _: &ClickEvent, _, cx| {
            this.copy_to_clipboard(&text_owned, &key_owned, cx);
        }))
        .child(icon(
            if is_copied { icons::CHECK } else { icons::COPY },
            12.,
            if is_copied { palette.ok } else { palette.ink3 },
        ))
        .child(label.to_owned())
        .into_any_element()
}

pub(crate) fn code_with_copy(
    text: &str,
    key: &str,
    palette: Palette,
    copied: bool,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    div()
        .mt(px(4.))
        .p(px(12.))
        .bg(color(palette.bg))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(6.))
        .flex()
        .flex_col()
        .gap(px(8.))
        .child(
            div()
                .font_family(mono_font())
                .text_size(px(13.))
                .line_height(px(19.))
                .text_color(color(palette.ink2))
                .child(text.to_owned()),
        )
        .child(div().flex().flex_row().justify_end().child(copy_chip(
            key,
            text,
            if copied { "Copied" } else { "Copy" },
            palette,
            cx,
        )))
        .into_any_element()
}

pub(crate) fn paragraph(text: impl Into<String>, hex: u32) -> AnyElement {
    div()
        .max_w(px(660.))
        .text_size(px(15.))
        .line_height(px(22.))
        .text_color(color(hex))
        .child(text.into())
        .into_any_element()
}

fn error_paragraph(text: &str, palette: Palette) -> AnyElement {
    callout(
        palette,
        "bad",
        vec![div().child(text.to_owned()).into_any_element()],
    )
}

fn muted_line(text: &str, palette: Palette) -> AnyElement {
    div()
        .px(px(8.))
        .py(px(2.))
        .text_size(px(14.))
        .text_color(color(palette.ink3))
        .child(text.to_owned())
        .into_any_element()
}

fn link(id: impl Into<gpui::ElementId>, text: &str, url: String, palette: Palette) -> AnyElement {
    div()
        .id(id)
        .role(Role::Link)
        .aria_label(format!("{text} (opens in browser)"))
        .flex()
        .flex_row()
        .items_center()
        .gap(px(4.))
        .cursor_pointer()
        .text_size(px(14.))
        .text_color(color(palette.link))
        .underline()
        .hover(move |style| style.text_color(color(palette.field)))
        .on_click(move |_: &ClickEvent, _: &mut Window, _: &mut gpui::App| {
            crate::format::open_url(&url);
        })
        .child(text.to_owned())
        .child(icon(icons::EXTERNAL, 13., palette.link))
        .into_any_element()
}
