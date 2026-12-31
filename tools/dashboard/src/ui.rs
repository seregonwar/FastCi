//! Rendering for the native GPUI dashboard.

use chrono::Utc;
use gpui::{
    div, hsla, prelude::*, px, rgb, AnyElement, BoxShadow, ClickEvent, Context, FontWeight,
    IntoElement, KeyDownEvent, MouseButton, MouseDownEvent, Render, Window,
};

use crate::app::DashboardApp;
use crate::format::{
    cache_hit_percent, commas, count, event_label, format_date, format_time, job_duration,
    run_duration, status_info, StatusInfo, StatusKind,
};
use crate::model::{CacheDelta, CacheWork, Job, Pipeline, RunInfo};
use crate::state::Screen;
use crate::text_input::FilterInput;
use crate::theme::Palette;

const SETUP: &str = "- uses: seregonwar/FastCi@v0.5.0\n  with:\n    enable-cmake-launcher: 'true'\n- run: fastci stats --json   # before the build\n# ... build steps ...\n- run: fastci stats --json   # after the build\n  if: always()";

const NOTE_SINGLE: &str = "Only one cache snapshot in the log. Its totals cover every run that shared the cache, so this run cannot be told apart.";
const NOTE_RESET: &str = "The cache statistics were reset during the job, so this run cannot be told apart.";
const UNKNOWN_SAVED: &str = "Time saved is unknown: the cache has no compile times to compare the hits with, or hits took longer than compiling.";

const LOGO: &[u8] = include_bytes!("../../../assets/logo.svg");

fn mono_font() -> &'static str {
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

fn color(hex: u32) -> gpui::Rgba {
    rgb(hex)
}

impl Render for DashboardApp {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        render_app(self, window, cx)
    }
}

fn render_app(
    app: &DashboardApp,
    window: &mut Window,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let palette = Palette::for_dark(app.is_dark(window));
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
        .on_key_down(cx.listener(|this, event: &KeyDownEvent, window, cx| {
            this.on_key_down(event, window, cx)
        }))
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
        .px(px(10.))
        .flex()
        .items_center()
        .bg(color(palette.bg))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(6.))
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
        .child(filter_input);

    let brand = div()
        .flex()
        .flex_row()
        .items_center()
        .gap(px(10.))
        .px(px(16.))
        .py(px(14.))
        .child(gpui::svg().data(LOGO).size(px(28.)).flex_shrink_0())
        .child(
            div()
                .text_size(px(18.))
                .font_weight(FontWeight::BOLD)
                .text_color(color(palette.ink))
                .child("FastCi"),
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
            .child(avatar(login, palette))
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
                            .child(login.clone()),
                    )
                    .when(!ok, |d| {
                        d.child(
                            div()
                                .text_size(px(12.))
                                .text_color(color(palette.ink3))
                                .child("Sign in again with gh"),
                        )
                    }),
            )
            .child(div().text_color(color(palette.ink)).child("\u{21C5}"))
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
            .child(div().text_color(color(palette.ink)).child("\u{21C5}"))
            .into_any_element()
    };

    let account_footer = div()
        .border_t_1()
        .border_color(color(palette.border))
        .child(
            div()
                .id("account-trigger")
                .cursor_pointer()
                .px(px(16.))
                .py(px(12.))
                .hover(move |style| style.bg(color(palette.muted)))
                .on_click(cx.listener(|this, _: &ClickEvent, _, cx| this.toggle_account_menu(cx)))
                .child(account_trigger_content),
        );

    let menu = if app.account_menu_open {
        Some(render_account_menu(app, palette, cx))
    } else {
        None
    };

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
        .child(brand)
        .child(filter_box)
        .child(repos)
        .child(account_footer)
        .children(menu)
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
            .flex()
            .flex_row()
            .items_center()
            .gap(px(10.))
            .p(px(8.))
            .rounded(px(4.))
            .cursor_pointer()
            .hover(move |style| style.bg(color(palette.muted)))
            .on_click(
                cx.listener(move |this, _: &ClickEvent, _, cx| {
                    this.select_account(login.clone(), cx)
                }),
            )
            .child(avatar(&account.login, palette))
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
                d.child(
                    div()
                        .text_color(color(palette.link))
                        .font_weight(FontWeight::BOLD)
                        .child("✓"),
                )
            });
        rows.push(row.into_any_element());
    }
    rows.push(
        div()
            .px(px(8.))
            .py(px(6.))
            .flex()
            .flex_row()
            .flex_wrap()
            .items_center()
            .gap(px(4.))
            .text_size(px(13.))
            .text_color(color(palette.ink3))
            .child("Add an account with")
            .child(
                div()
                    .font_family(mono_font())
                    .text_size(px(12.))
                    .px(px(4.))
                    .bg(color(palette.subtle))
                    .rounded(px(3.))
                    .child("gh auth login"),
            )
            .child(", then refresh.")
            .into_any_element(),
    );
    div()
        .id("account-menu")
        .absolute()
        .left(px(8.))
        .right(px(8.))
        .bottom(px(54.))
        .max_h(px(340.))
        .overflow_y_scroll()
        .p(px(6.))
        .bg(color(palette.bg))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(6.))
        .shadow(vec![BoxShadow::new(px(0.), px(8.), hsla(0., 0., 0., 0.18))
            .blur_radius(px(24.))])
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
    if state.repos_loading {
        rows.push(muted_line("Loading projects…", palette));
    } else if state.repos_error.is_some() {
        rows.push(muted_line("Projects could not be loaded.", palette));
    } else {
        let repos = state.filtered_repos(&app.filter_text);
        if repos.is_empty() {
            rows.push(muted_line(
                if state.repos.is_empty() {
                    "No projects."
                } else {
                    "No project matches."
                },
                palette,
            ));
        } else {
            for repo in repos {
                let selected = state.selected_repo.as_deref() == Some(repo.name.as_str());
                let (owner, name) = repo
                    .name
                    .split_once('/')
                    .unwrap_or((repo.name.as_str(), repo.name.as_str()));
                let meta = if repo.private {
                    format!("{owner} · private")
                } else {
                    owner.to_owned()
                };
                let full_name = repo.name.clone();
                let title_color = if selected { 0xFFFFFF } else { palette.ink };
                let meta_color = if selected { 0xFFFFFF } else { palette.ink3 };
                let row = div()
                    .id(format!("repo-{}", repo.name))
                    .flex()
                    .flex_col()
                    .gap(px(1.))
                    .px(px(10.))
                    .py(px(6.))
                    .rounded(px(6.))
                    .cursor_pointer()
                    .when(selected, |d| d.bg(color(palette.field)))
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
                            .text_size(px(12.))
                            .text_color(color(meta_color))
                            .truncate()
                            .child(meta),
                    );
                rows.push(row.into_any_element());
            }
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

fn render_main(
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let state = &app.state;
    let title = state.title();

    let refresh_button = div()
        .id("refresh-button")
        .flex()
        .items_center()
        .justify_center()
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
        .on_click(cx.listener(|this, _: &ClickEvent, _, cx| this.refresh(cx)))
        .child("Refresh");

    let theme_button = div()
        .id("theme-button")
        .flex()
        .items_center()
        .justify_center()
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
        .on_click(cx.listener(|this, _: &ClickEvent, window, cx| {
            this.toggle_theme(window, cx)
        }))
        .child("Theme");

    let header = div()
        .flex()
        .flex_row()
        .items_center()
        .gap(px(8.))
        .px(px(24.))
        .py(px(10.))
        .border_b_1()
        .border_color(color(palette.border))
        .child(
            div()
                .flex_1()
                .min_w(px(0.))
                .text_size(px(18.))
                .font_weight(FontWeight::SEMIBOLD)
                .text_color(color(palette.ink))
                .truncate()
                .child(title),
        )
        .child(refresh_button)
        .child(theme_button);

    let screen = state.screen();
    let content: AnyElement = match screen {
        Screen::LoadingAccounts => message(palette, "Loading accounts…", Vec::new()),
        Screen::NoAccount => message(
            palette,
            "No GitHub account",
            vec![
                paragraph(
                    "The dashboard uses the accounts of GitHub CLI. Sign in from a terminal, then refresh.",
                    palette.ink2,
                ),
                code_block("gh auth login", palette),
            ],
        ),
        Screen::LoadingProjects => message(palette, "Loading projects…", Vec::new()),
        Screen::NoProjects => {
            let login = state.current_login().unwrap_or_default();
            message(
                palette,
                "No projects",
                vec![paragraph(
                    format!("{login} has no repositories on GitHub."),
                    palette.ink2,
                )],
            )
        }
        Screen::ChooseProject => message(
            palette,
            "Choose a project",
            vec![paragraph("Its CI runs appear here.", palette.ink2)],
        ),
        Screen::LoadingRuns => message(palette, "Loading CI runs…", Vec::new()),
        Screen::NoRuns => message(
            palette,
            "No CI runs",
            vec![paragraph(
                "GitHub Actions has not run in this project yet.",
                palette.ink2,
            )],
        ),
        Screen::Runs => render_runs(app, palette, cx),
        Screen::LoadingRun => message(
            palette,
            "Reading job logs…",
            vec![paragraph(
                "Large runs can take a few seconds.",
                palette.ink2,
            )],
        ),
        Screen::RunDetail => match &state.detail {
            Some(detail) => render_detail(app, detail, palette, cx),
            None => message(
                palette,
                "Reading job logs…",
                vec![paragraph(
                    "Large runs can take a few seconds.",
                    palette.ink2,
                )],
            ),
        },
        Screen::Error(error) => message(
            palette,
            "Something went wrong",
            vec![div()
                .max_w(px(660.))
                .text_size(px(15.))
                .text_color(color(palette.bad))
                .child(error)
                .into_any_element()],
        ),
    };

    let body = div()
        .id("main-scroll")
        .flex_1()
        .min_h(px(0.))
        .overflow_y_scroll()
        .px(px(24.))
        .pt(px(20.))
        .pb(px(48.))
        .on_mouse_down(
            MouseButton::Left,
            cx.listener(|this, _: &MouseDownEvent, _, cx| this.close_account_menu(cx)),
        )
        .child(div().w_full().max_w(px(1100.)).child(content));

    div()
        .flex()
        .flex_col()
        .flex_1()
        .min_w(px(0.))
        .h_full()
        .bg(color(palette.bg))
        .child(header)
        .child(body)
        .into_any_element()
}

fn render_runs(
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let state = &app.state;
    let mut children: Vec<AnyElement> = Vec::new();
    children.push(runs_header(palette));
    let now = Utc::now();
    for run in &state.runs {
        children.push(render_run_row(run, now, palette, cx));
    }
    if let Some(error) = &state.runs_more_error {
        children.push(
            div()
                .text_size(px(15.))
                .text_color(color(palette.bad))
                .mt(px(8.))
                .child(error.clone())
                .into_any_element(),
        );
    }
    if state.runs_more || state.runs_loading_more {
        let label = if state.runs_loading_more {
            "Loading…"
        } else {
            "Load older runs"
        };
        let mut button = div()
            .id("load-more-runs")
            .flex()
            .items_center()
            .justify_center()
            .h(px(36.))
            .px(px(12.))
            .bg(color(palette.bg))
            .border_1()
            .border_color(color(palette.border))
            .rounded(px(6.))
            .text_size(px(14.))
            .text_color(color(palette.ink));
        if state.runs_loading_more {
            button = button.opacity(0.6);
        } else {
            button = button
                .cursor_pointer()
                .hover(move |style| style.bg(color(palette.muted)))
                .on_click(cx.listener(|this, _: &ClickEvent, _, cx| this.load_more_runs(cx)));
        }
        children.push(div().mt(px(8.)).child(button.child(label)).into_any_element());
    }
    div().flex().flex_col().children(children).into_any_element()
}

fn runs_header(palette: Palette) -> AnyElement {
    let cell = |text: &'static str, width: Option<f32>| -> AnyElement {
        let mut cell = div()
            .text_size(px(13.))
            .text_color(color(palette.ink3))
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
        .py(px(10.))
        .child(cell("Status", Some(112.)))
        .child(cell("Run", None))
        .child(cell("Branch", Some(170.)))
        .child(cell("Duration", Some(110.)))
        .child(cell("Started", Some(170.)))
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
        .flex()
        .flex_row()
        .items_center()
        .gap(px(16.))
        .px(px(12.))
        .py(px(10.))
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
                .gap(px(2.))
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
                        .child(format!("{} #{}", run.workflow, run.number)),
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
                .text_size(px(14.))
                .text_color(color(palette.ink2))
                .whitespace_nowrap()
                .child(duration),
        )
        .child(
            div()
                .w(px(170.))
                .flex_shrink_0()
                .text_size(px(14.))
                .text_color(color(palette.ink2))
                .whitespace_nowrap()
                .child(started),
        )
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
        .cursor_pointer()
        .text_size(px(15.))
        .text_color(color(palette.link))
        .underline()
        .on_click(cx.listener(|this, _: &ClickEvent, _, cx| this.back_to_runs(cx)))
        .child("← All runs")
        .into_any_element();
    children.push(back);

    let status = status_info(&run.status, run.conclusion.as_deref());
    let branch = run.branch.clone().unwrap_or_else(|| "–".to_owned());
    let mut meta: Vec<AnyElement> = Vec::new();
    meta.push(status_badge(&status, palette));
    meta.push(meta_separator());
    meta.push(
        div()
            .text_size(px(15.))
            .text_color(color(palette.ink2))
            .child(format!("{} #{}", run.workflow, run.number))
            .into_any_element(),
    );
    meta.push(meta_separator());
    meta.push(
        div()
            .font_family(mono_font())
            .text_size(px(13.))
            .text_color(color(palette.ink2))
            .child(branch)
            .into_any_element(),
    );
    meta.push(meta_separator());
    meta.push(
        div()
            .text_size(px(15.))
            .text_color(color(palette.ink2))
            .child(event_label(&run.event))
            .into_any_element(),
    );
    meta.push(meta_separator());
    meta.push(
        div()
            .text_size(px(15.))
            .text_color(color(palette.ink2))
            .child(format_date(&run.started))
            .into_any_element(),
    );
    meta.push(meta_separator());
    meta.push(link("open-run", "Open on GitHub", run.url.clone(), palette));

    children.push(
        div()
            .mt(px(12.))
            .mb(px(20.))
            .flex()
            .flex_col()
            .gap(px(6.))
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
                    .gap(px(6.))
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
                    "The dashboard reads the job logs. To see savings here, use fastci run, or print the cache statistics before and after the build:".to_owned()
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
                "The dashboard reads the job logs. To see savings here, use fastci run, or print the cache statistics before and after the build:".to_owned(),
            )
        };
        let mut content = vec![paragraph(body, palette.ink2)];
        if summary.unread_count == 0 && run.status == "completed" {
            content.push(code_block(SETUP, palette));
        }
        children.push(message(palette, title, content));
    }

    children.push(render_tiles(run, &summary, palette));

    children.push(
        div()
            .text_size(px(18.))
            .font_weight(FontWeight::SEMIBOLD)
            .text_color(color(palette.ink))
            .child("Jobs")
            .into_any_element(),
    );
    children.push(
        div()
            .mt(px(8.))
            .mb(px(8.))
            .text_size(px(15.))
            .text_color(color(palette.ink3))
            .child(if summary.with_data_count > 0 {
                "Bars show the time saved in each job. Open a job for its details."
            } else {
                "Open a job for its details."
            })
            .into_any_element(),
    );

    let mut jobs: Vec<AnyElement> = Vec::new();
    for job in detail.ordered_jobs() {
        jobs.push(render_job(job, summary.max_saved_s, app, palette, cx));
    }
    children.push(div().flex().flex_col().children(jobs).into_any_element());

    if summary.with_data_count > 0 {
        children.push(render_method(app, palette, cx));
    }
    div().flex().flex_col().children(children).into_any_element()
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
    div()
        .p(px(24.))
        .bg(color(palette.field))
        .rounded(px(6.))
        .flex()
        .flex_col()
        .child(
            div()
                .flex()
                .flex_row()
                .items_center()
                .gap(px(6.))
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
                        .border_1()
                        .border_color(color(palette.hero_text))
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
                .child(format_time(saved)),
        )
        .child(
            div()
                .mt(px(8.))
                .max_w(px(640.))
                .text_size(px(15.))
                .text_color(color(palette.hero_text))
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
    let reused_note = (summary.steps > 0).then(|| {
        format!(
            "in {}",
            count(summary.pipelines_count as u64, "fastci run")
        )
    });
    div()
        .flex()
        .flex_row()
        .flex_wrap()
        .gap(px(12.))
        .mt(px(12.))
        .mb(px(32.))
        .child(tile(
            "Run duration",
            run_duration(run, Utc::now()),
            None,
            palette,
        ))
        .child(tile(
            "Compiler cache hits",
            hit_value,
            hit_note,
            palette,
        ))
        .child(tile(
            "Pipeline steps reused",
            reused_value,
            reused_note,
            palette,
        ))
        .into_any_element()
}

fn tile(label: &'static str, value: String, note: Option<String>, palette: Palette) -> AnyElement {
    div()
        .flex_1()
        .min_w(px(190.))
        .p(px(16.))
        .bg(color(palette.subtle))
        .rounded(px(6.))
        .flex()
        .flex_col()
        .child(
            div()
                .text_size(px(14.))
                .text_color(color(palette.ink2))
                .child(label),
        )
        .child(
            div()
                .text_size(px(24.))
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
        None => "no data".to_owned(),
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
        .children(bar_width.map(|width| {
            div()
                .h_full()
                .w(px(width))
                .bg(color(palette.brand))
                .rounded(px(2.))
                .into_any_element()
        }));

    let summary_row = div()
        .id(format!("job-summary-{}", id))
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
                .text_size(px(15.))
                .font_weight(FontWeight::SEMIBOLD)
                .text_color(color(palette.ink))
                .child(job.name.clone()),
        )
        .child(
            div()
                .w(px(96.))
                .flex_shrink_0()
                .text_right()
                .text_size(px(14.))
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
                .text_size(px(14.))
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

fn render_job_body(job: &Job, palette: Palette, cx: &mut Context<DashboardApp>) -> AnyElement {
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
            .mt(px(4.))
            .child(link(
                format!("job-link-{}", job.id),
                "Open job on GitHub",
                job.url.clone(),
                palette,
            ))
            .into_any_element(),
    );
    let _ = cx;
    div()
        .px(px(12.))
        .pt(px(8.))
        .pb(px(16.))
        .flex()
        .flex_col()
        .gap(px(6.))
        .children(children)
        .into_any_element()
}

fn render_cache(cache: &CacheDelta, palette: Palette) -> Vec<AnyElement> {
    match cache {
        CacheDelta::Single => vec![paragraph(NOTE_SINGLE, palette.ink2)],
        CacheDelta::Reset => vec![paragraph(NOTE_RESET, palette.ink2)],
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
        ("Hits", hits, palette.brand),
        ("Misses", work.misses, palette.miss),
        ("Not cacheable", work.uncacheable, palette.none),
        ("Failed", work.failed, palette.ink),
    ];
    let mut segments: Vec<AnyElement> = Vec::new();
    for (_, amount, hex) in parts {
        if amount > 0 {
            segments.push(
                div()
                    .flex_grow(amount as f32)
                    .min_w(px(3.))
                    .h_full()
                    .bg(color(hex))
                    .rounded(px(3.))
                    .into_any_element(),
            );
        }
    }
    out.push(
        div()
            .flex()
            .flex_row()
            .gap(px(2.))
            .h(px(12.))
            .mt(px(10.))
            .mb(px(10.))
            .children(segments)
            .into_any_element(),
    );

    let mut legend: Vec<AnyElement> = Vec::new();
    for (name, amount, hex) in parts {
        let remote = work.remote_hits;
        legend.push(
            div()
                .flex()
                .flex_row()
                .items_center()
                .gap(px(4.))
                .child(
                    div()
                        .size(px(10.))
                        .flex_shrink_0()
                        .rounded(px(2.))
                        .bg(color(hex)),
                )
                .child(
                    div()
                        .text_color(color(palette.ink2))
                        .child(format!("{name} ")),
                )
                .child(
                    div()
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink))
                        .child(commas(amount)),
                )
                .when(name == "Hits" && remote > 0, move |d| {
                    d.child(
                        div()
                            .text_color(color(palette.ink2))
                            .child(format!("({} remote)", commas(remote))),
                    )
                })
                .into_any_element(),
        );
    }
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
        Some(saved) => out.push(paragraph(
            format!("Estimated time saved: {}", format_time(saved)),
            palette.ink2,
        )),
        None => out.push(paragraph(UNKNOWN_SAVED, palette.ink2)),
    }

    if !work.reasons.is_empty() {
        let mut reasons: Vec<(&String, &u64)> = work.reasons.iter().collect();
        reasons.sort_by(|a, b| b.1.cmp(a.1).then_with(|| a.0.cmp(b.0)));
        let joined = reasons
            .iter()
            .map(|(reason, amount)| format!("{reason} ({})", commas(**amount)))
            .collect::<Vec<_>>()
            .join(", ");
        out.push(paragraph(
            format!("Why not cacheable: {joined}"),
            palette.ink2,
        ));
    }
    out
}

fn render_pipelines(pipelines: &[Pipeline], palette: Palette) -> AnyElement {
    let columns: [(&'static str, f32); 8] = [
        ("fastci run", 220.),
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
                .text_size(px(13.))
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
    for pipeline in pipelines {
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
                div()
                    .w(px(columns[index].1))
                    .flex_shrink_0()
                    .text_size(px(14.))
                    .text_color(color(palette.ink2))
                    .when(index == 0, |d| d.truncate())
                    .when(index >= 2, |d| d.text_right())
                    .child(value)
                    .into_any_element()
            })
            .collect();
        rows.push(
            div()
                .flex()
                .flex_row()
                .gap(px(20.))
                .py(px(6.))
                .children(cells)
                .into_any_element(),
        );
    }
    div()
        .id("pipeline-scroll")
        .overflow_x_scroll()
        .mt(px(4.))
        .child(div().flex().flex_col().w(px(920.)).children(rows))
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
            .mt(px(24.))
            .flex()
            .flex_row()
            .items_center()
            .gap(px(6.))
            .cursor_pointer()
            .text_size(px(15.))
            .text_color(color(palette.link))
            .on_click(cx.listener(|this, _: &ClickEvent, _, cx| this.toggle_method(cx)))
            .child(if app.method_open { "▾" } else { "▸" })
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
                            .text_color(color(palette.ink2))
                            .child(body),
                    ),
                None => div()
                    .flex_1()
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
                    .max_w(px(820.))
                    .child(
                        div()
                            .flex_shrink_0()
                            .text_color(color(palette.ink2))
                            .child("•"),
                    )
                    .child(text_block)
                    .into_any_element(),
            );
        }
    }
    div().flex().flex_col().children(children).into_any_element()
}

fn status_badge(status: &StatusInfo, palette: Palette) -> AnyElement {
    let hex = match status.kind {
        StatusKind::Ok => palette.ok,
        StatusKind::Bad => palette.bad,
        StatusKind::Run => palette.warn,
        StatusKind::Off => palette.ink3,
    };
    div()
        .text_size(px(13.))
        .font_weight(FontWeight::SEMIBOLD)
        .text_color(color(hex))
        .whitespace_nowrap()
        .truncate()
        .child(format!("{} {}", status.icon, status.label))
        .into_any_element()
}

fn meta_separator() -> AnyElement {
    div().text_color(color(0x808080)).child("·").into_any_element()
}

fn avatar(login: &str, palette: Palette) -> AnyElement {
    let initial = login
        .chars()
        .next()
        .and_then(|ch| ch.to_uppercase().next())
        .unwrap_or('?');
    div()
        .size(px(30.))
        .flex_shrink_0()
        .flex()
        .items_center()
        .justify_center()
        .rounded(px(6.))
        .bg(color(palette.field))
        .font_weight(FontWeight::BOLD)
        .text_size(px(15.))
        .text_color(color(0xFFFFFF))
        .child(initial.to_string())
        .into_any_element()
}

fn message(palette: Palette, title: &str, children: Vec<AnyElement>) -> AnyElement {
    div()
        .p(px(20.))
        .bg(color(palette.subtle))
        .rounded(px(6.))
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
        .children(children)
        .into_any_element()
}

fn paragraph(text: impl Into<String>, hex: u32) -> AnyElement {
    div()
        .max_w(px(660.))
        .text_size(px(15.))
        .text_color(color(hex))
        .child(text.into())
        .into_any_element()
}

fn error_paragraph(text: &str, palette: Palette) -> AnyElement {
    div()
        .max_w(px(660.))
        .text_size(px(15.))
        .text_color(color(palette.bad))
        .child(text.to_owned())
        .into_any_element()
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

fn code_block(text: &str, palette: Palette) -> AnyElement {
    div()
        .mt(px(4.))
        .p(px(12.))
        .bg(color(palette.bg))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(4.))
        .font_family(mono_font())
        .text_size(px(13.))
        .line_height(px(19.))
        .text_color(color(palette.ink2))
        .child(text.to_owned())
        .into_any_element()
}

fn link(
    id: impl Into<gpui::ElementId>,
    text: &str,
    url: String,
    palette: Palette,
) -> AnyElement {
    div()
        .id(id)
        .cursor_pointer()
        .text_size(px(15.))
        .text_color(color(palette.link))
        .underline()
        .on_click(move |_: &ClickEvent, _: &mut Window, _: &mut gpui::App| {
            crate::format::open_url(&url);
        })
        .child(text.to_owned())
        .into_any_element()
}
