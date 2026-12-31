//! Workers / Fleet view: encrypted private-LAN worker management, pairing,
//! dispatch and job log inspector.
//!
//! The page is intentionally split into two focused sub-tabs (Workers and
//! Jobs). Pairing details collapse once workers are connected and activity /
//! security details live behind an explicit toggle, so the common workflow
//! stays compact.

use std::time::{SystemTime, UNIX_EPOCH};

use gpui::{div, prelude::*, px, AnyElement, ClickEvent, Context, FontWeight, Role};
use worker_net::WorkerRole;

use crate::app::{DashboardApp, FleetTab};
use crate::fleet::{self, FleetJob, JobState};
use crate::format::format_time;
use crate::icons;
use crate::text_input::FilterInput;
use crate::theme::Palette;
use crate::ui::{
    callout, color, copy_chip, icon, mono_font, paragraph, primary_button, secondary_button,
    state_panel,
};

fn now_ms_local() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|duration| duration.as_millis().min(u64::MAX as u128) as u64)
        .unwrap_or(0)
}

fn format_age_ms(timestamp_ms: u64, now_ms: u64) -> String {
    let seconds = now_ms.saturating_sub(timestamp_ms) / 1000;
    if seconds < 1 {
        "just now".to_owned()
    } else if seconds < 60 {
        format!("{seconds} s ago")
    } else if seconds < 3600 {
        format!("{} min ago", seconds / 60)
    } else {
        format!("{} h {} min ago", seconds / 3600, (seconds % 3600) / 60)
    }
}

fn format_duration_ms(ms: u64) -> String {
    format_time(ms as f64 / 1000.0)
}

fn short_id(id: &str, max: usize) -> String {
    if id.chars().count() <= max {
        id.to_owned()
    } else {
        let prefix: String = id.chars().take(max).collect();
        format!("{prefix}…")
    }
}

pub(crate) fn render_fleet(
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let fleet = &app.fleet;
    let mut children: Vec<AnyElement> = Vec::new();
    if let Some(error) = &fleet.server_error {
        children.push(callout(
            palette,
            "bad",
            vec![div().child(error.clone()).into_any_element()],
        ));
    }
    if !fleet.is_running() {
        children.push(state_panel(
            palette,
            icons::SERVER,
            palette.ink3,
            "Worker server is stopped",
            vec![paragraph(
                "Start the server to pair Compile and Publish workers on this private network. All worker channels are encrypted with Noise XXpsk3.",
                palette.ink2,
            )],
            vec![primary_button(
                "start-fleet-server",
                "Start worker server",
                Some(icons::POWER),
                palette,
                cx,
                |app, cx| app.start_fleet_server(cx),
            )],
        ));
        return div()
            .flex()
            .flex_col()
            .gap(px(14.))
            .children(children)
            .into_any_element();
    }

    children.push(render_server_bar(app, palette, cx));
    children.push(render_fleet_tabs(app, palette, cx));
    match app.fleet_tab {
        FleetTab::Workers => {
            if app.fleet_pairing_open || fleet.workers.is_empty() {
                children.push(render_pairing_panel(app, palette, cx));
            }
            children.push(render_workers_section(app, palette, cx));
            children.push(render_dispatch_panel(app, palette, cx));
            if app.fleet_activity_open {
                children.push(render_fleet_activity(app, palette));
            }
        }
        FleetTab::Jobs => {
            children.push(render_jobs_section(app, palette, cx));
        }
    }
    div()
        .flex()
        .flex_col()
        .gap(px(14.))
        .children(children)
        .into_any_element()
}

fn render_server_bar(
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let fleet = &app.fleet;
    let bind = fleet
        .local_addr()
        .unwrap_or_else(|| "0.0.0.0:8788".parse().unwrap());
    let endpoint = fleet::display_endpoint(bind, None);
    let workers = fleet.workers.len();
    let busy = fleet.workers.iter().filter(|worker| worker.busy).count();
    let jobs = fleet.jobs.len();
    let copied_endpoint = app.copied.as_deref() == Some("server-endpoint");

    div()
        .p(px(14.))
        .bg(color(palette.subtle))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(8.))
        .flex()
        .flex_row()
        .items_center()
        .flex_wrap()
        .gap(px(10.))
        .child(div().size(px(9.)).rounded(px(5.)).bg(color(palette.ok)))
        .child(
            div()
                .text_size(px(15.))
                .font_weight(FontWeight::SEMIBOLD)
                .text_color(color(palette.ink))
                .child("Server running"),
        )
        .child(
            div()
                .flex()
                .flex_row()
                .items_center()
                .gap(px(6.))
                .px(px(8.))
                .py(px(3.))
                .bg(color(palette.bg))
                .border_1()
                .border_color(color(palette.border))
                .rounded(px(4.))
                .font_family(mono_font())
                .text_size(px(12.))
                .text_color(color(palette.ink2))
                .child(endpoint.clone())
                .child(copy_chip(
                    "server-endpoint",
                    &endpoint,
                    if copied_endpoint { "Copied" } else { "Copy" },
                    palette,
                    cx,
                )),
        )
        .child(
            div()
                .text_size(px(12.))
                .text_color(color(palette.ink3))
                .child(format!(
                    "{workers} online · {busy} busy · {jobs} job{}",
                    if jobs == 1 { "" } else { "s" }
                )),
        )
        .child(div().flex_1())
        .child(secondary_button(
            "stop-fleet-server",
            "Stop server",
            Some(icons::STOP),
            palette,
            cx,
            |app, cx| app.stop_fleet_server(cx),
        ))
        .into_any_element()
}

fn compact_button(
    id: String,
    label: String,
    icon_data: Option<&'static [u8]>,
    active: bool,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
    action: impl Fn(&mut DashboardApp, &mut Context<DashboardApp>) + 'static,
) -> AnyElement {
    let mut button = div()
        .id(id)
        .role(Role::Button)
        .aria_label(label.clone())
        .cursor_pointer()
        .flex()
        .flex_row()
        .items_center()
        .gap(px(5.))
        .h(px(30.))
        .px(px(9.))
        .rounded(px(6.))
        .border_1()
        .border_color(color(if active {
            palette.border
        } else {
            palette.subtle
        }))
        .bg(color(if active { palette.bg } else { palette.subtle }))
        .hover(move |style| style.bg(color(palette.bg)))
        .text_size(px(13.))
        .font_weight(FontWeight::MEDIUM)
        .text_color(color(if active { palette.ink } else { palette.ink2 }))
        .on_click(cx.listener(move |this, _: &ClickEvent, _, cx| action(this, cx)));
    if let Some(icon_data) = icon_data {
        button = button.child(icon(
            icon_data,
            13.,
            if active { palette.ink } else { palette.ink3 },
        ));
    }
    button.child(label).into_any_element()
}

fn render_fleet_tabs(
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let fleet = &app.fleet;
    let tab = |id: &'static str,
               label: &'static str,
               count: usize,
               target: FleetTab,
               selected: bool,
               palette: Palette,
               cx: &mut Context<DashboardApp>| {
        div()
            .id(id)
            .role(Role::Tab)
            .aria_label(label)
            .aria_selected(selected)
            .cursor_pointer()
            .flex()
            .flex_row()
            .items_center()
            .gap(px(5.))
            .h(px(30.))
            .px(px(10.))
            .rounded(px(6.))
            .text_size(px(13.))
            .font_weight(if selected {
                FontWeight::SEMIBOLD
            } else {
                FontWeight::MEDIUM
            })
            .text_color(color(if selected { palette.ink } else { palette.ink2 }))
            .when(selected, move |d| {
                d.bg(color(palette.bg))
                    .border_1()
                    .border_color(color(palette.border))
            })
            .when(!selected, move |d| {
                d.hover(move |style| style.bg(color(palette.bg)))
            })
            .on_click(
                cx.listener(move |this, _: &ClickEvent, _, cx| this.set_fleet_tab(target, cx)),
            )
            .child(label)
            .child(
                div()
                    .px(px(5.))
                    .rounded(px(4.))
                    .bg(color(palette.muted))
                    .text_size(px(11.))
                    .font_weight(FontWeight::SEMIBOLD)
                    .text_color(color(palette.ink3))
                    .child(count.to_string()),
            )
            .into_any_element()
    };

    let mut row = div()
        .flex()
        .flex_row()
        .items_center()
        .gap(px(6.))
        .child(tab(
            "fleet-tab-workers",
            "Workers",
            fleet.workers.len(),
            FleetTab::Workers,
            app.fleet_tab == FleetTab::Workers,
            palette,
            cx,
        ))
        .child(tab(
            "fleet-tab-jobs",
            "Jobs",
            fleet.jobs.len(),
            FleetTab::Jobs,
            app.fleet_tab == FleetTab::Jobs,
            palette,
            cx,
        ))
        .child(div().flex_1());
    if app.fleet_tab == FleetTab::Workers {
        if !fleet.workers.is_empty() {
            row = row.child(compact_button(
                "toggle-fleet-pairing".to_owned(),
                if app.fleet_pairing_open {
                    "Hide pairing"
                } else {
                    "Pair another worker"
                }
                .to_owned(),
                Some(icons::PLUS),
                app.fleet_pairing_open,
                palette,
                cx,
                |app, cx| app.toggle_fleet_pairing(cx),
            ));
        }
        row = row.child(compact_button(
            "toggle-fleet-activity".to_owned(),
            "Activity & security".to_owned(),
            Some(icons::INFO),
            app.fleet_activity_open,
            palette,
            cx,
            |app, cx| app.toggle_fleet_activity(cx),
        ));
    }
    row.into_any_element()
}

fn render_pairing_panel(
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let fleet = &app.fleet;
    let bind = fleet
        .local_addr()
        .unwrap_or_else(|| "0.0.0.0:8788".parse().unwrap());
    let endpoint = fleet::display_endpoint(bind, None);
    let code = fleet.pairing_code().unwrap_or_default();
    let fingerprint = fleet.fingerprint().unwrap_or_default();
    let compile_command = format!(
        "fastci-dashboard worker --connect {endpoint} --code {code} --pin {fingerprint} --name my-compile-worker --roles compile"
    );
    let publish_command = format!(
        "fastci-dashboard worker --connect {endpoint} --code {code} --pin {fingerprint} --name my-publish-worker --roles publish"
    );
    let copied_code = app.copied.as_deref() == Some("pairing-code");
    let copied_fp = app.copied.as_deref() == Some("server-fingerprint");
    let copied_compile = app.copied.as_deref() == Some("worker-command-compile");
    let copied_publish = app.copied.as_deref() == Some("worker-command-publish");

    let copy_command = |id: &'static str,
                        key: &'static str,
                        text: String,
                        label: &'static str,
                        copied: bool,
                        palette: Palette,
                        cx: &mut Context<DashboardApp>| {
        div()
            .id(id)
            .role(Role::Button)
            .aria_label(label.to_owned())
            .cursor_pointer()
            .flex()
            .flex_row()
            .items_center()
            .gap(px(6.))
            .h(px(32.))
            .px(px(10.))
            .rounded(px(6.))
            .border_1()
            .border_color(color(palette.border))
            .bg(color(palette.bg))
            .hover(move |style| style.bg(color(palette.muted)))
            .text_size(px(13.))
            .font_weight(FontWeight::MEDIUM)
            .text_color(color(if copied { palette.ok } else { palette.ink2 }))
            .on_click(cx.listener(move |this, _: &ClickEvent, _, cx| {
                this.copy_to_clipboard(&text, key, cx)
            }))
            .child(icon(
                if copied { icons::CHECK } else { icons::COPY },
                13.,
                if copied { palette.ok } else { palette.ink3 },
            ))
            .child(if copied { "Copied" } else { label }.to_owned())
            .into_any_element()
    };

    div()
        .p(px(16.))
        .bg(color(palette.subtle))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(8.))
        .flex()
        .flex_col()
        .gap(px(10.))
        .child(
            div()
                .flex()
                .flex_row()
                .items_center()
                .flex_wrap()
                .gap(px(8.))
                .child(
                    div()
                        .text_size(px(15.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink))
                        .child("Pair a worker"),
                )
                .child(
                    div()
                        .text_size(px(13.))
                        .text_color(color(palette.ink3))
                        .child("Run a command on the other machine on this private network."),
                )
                .child(div().flex_1())
                .child(compact_button(
                    "rotate-pairing-code".to_owned(),
                    "Rotate code".to_owned(),
                    Some(icons::REFRESH),
                    false,
                    palette,
                    cx,
                    |app, cx| app.rotate_fleet_pairing_code(cx),
                )),
        )
        .child(
            div()
                .p(px(12.))
                .bg(color(palette.bg))
                .border_1()
                .border_color(color(palette.border))
                .rounded(px(6.))
                .flex()
                .flex_col()
                .gap(px(4.))
                .child(
                    div()
                        .text_size(px(11.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink3))
                        .child("PAIRING CODE"),
                )
                .child(
                    div()
                        .flex()
                        .flex_row()
                        .items_center()
                        .flex_wrap()
                        .gap(px(10.))
                        .child(
                            div()
                                .font_family(mono_font())
                                .text_size(px(20.))
                                .font_weight(FontWeight::SEMIBOLD)
                                .text_color(color(palette.ink))
                                .child(code.clone()),
                        )
                        .child(copy_chip(
                            "pairing-code",
                            &code,
                            if copied_code { "Copied" } else { "Copy code" },
                            palette,
                            cx,
                        )),
                )
                .child(
                    div()
                        .text_size(px(12.))
                        .text_color(color(palette.ink3))
                        .child("Anyone with this code can connect a worker until you rotate it."),
                ),
        )
        .child(
            div()
                .flex()
                .flex_row()
                .items_center()
                .flex_wrap()
                .gap(px(8.))
                .child(copy_command(
                    "copy-worker-command-compile",
                    "worker-command-compile",
                    compile_command,
                    "Copy Compile command",
                    copied_compile,
                    palette,
                    cx,
                ))
                .child(copy_command(
                    "copy-worker-command-publish",
                    "worker-command-publish",
                    publish_command,
                    "Copy Publish command",
                    copied_publish,
                    palette,
                    cx,
                ))
                .child(
                    div()
                        .flex_1()
                        .min_w(px(180.))
                        .text_size(px(12.))
                        .text_color(color(palette.ink3))
                        .child("Use Publish only on a release-trusted machine."),
                ),
        )
        .child(
            div()
                .flex()
                .flex_row()
                .items_center()
                .flex_wrap()
                .gap(px(6.))
                .text_size(px(12.))
                .text_color(color(palette.ink3))
                .child("Controller fingerprint")
                .child(
                    div()
                        .font_family(mono_font())
                        .text_size(px(11.))
                        .text_color(color(palette.ink2))
                        .child(fingerprint.clone()),
                )
                .child(copy_chip(
                    "server-fingerprint",
                    &fingerprint,
                    if copied_fp { "Copied" } else { "Copy" },
                    palette,
                    cx,
                )),
        )
        .into_any_element()
}

fn role_badge(role: WorkerRole, palette: Palette) -> AnyElement {
    match role {
        WorkerRole::Compile => div()
            .flex()
            .flex_row()
            .items_center()
            .gap(px(4.))
            .px(px(6.))
            .py(px(2.))
            .bg(color(palette.muted))
            .border_1()
            .border_color(color(palette.border))
            .rounded(px(4.))
            .text_size(px(11.))
            .font_weight(FontWeight::SEMIBOLD)
            .text_color(color(palette.ink))
            .child(icon(icons::CPU, 11., palette.ink2))
            .child("Compile")
            .into_any_element(),
        WorkerRole::Publish => div()
            .flex()
            .flex_row()
            .items_center()
            .gap(px(4.))
            .px(px(6.))
            .py(px(2.))
            .bg(color(palette.field))
            .rounded(px(4.))
            .text_size(px(11.))
            .font_weight(FontWeight::SEMIBOLD)
            .text_color(color(palette.hero_text))
            .child(icon(icons::LOCK, 11., palette.hero_text))
            .child("Publish")
            .into_any_element(),
    }
}

fn render_workers_section(
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let fleet = &app.fleet;
    let mut children: Vec<AnyElement> = Vec::new();
    children.push(
        div()
            .flex()
            .flex_row()
            .items_baseline()
            .gap(px(8.))
            .child(
                div()
                    .text_size(px(17.))
                    .font_weight(FontWeight::SEMIBOLD)
                    .text_color(color(palette.ink))
                    .child("Workers"),
            )
            .child(
                div()
                    .text_size(px(13.))
                    .text_color(color(palette.ink3))
                    .child(format!("({})", fleet.workers.len())),
            )
            .into_any_element(),
    );
    if fleet.workers.is_empty() {
        children.push(
            div()
                .p(px(16.))
                .bg(color(palette.subtle))
                .border_1()
                .border_color(color(palette.border))
                .rounded(px(8.))
                .flex()
                .flex_row()
                .items_center()
                .gap(px(10.))
                .child(icon(icons::USERS, 18., palette.ink3))
                .child(
                    div()
                        .flex()
                        .flex_col()
                        .gap(px(2.))
                        .child(
                            div()
                                .text_size(px(14.))
                                .font_weight(FontWeight::SEMIBOLD)
                                .text_color(color(palette.ink))
                                .child("No workers connected"),
                        )
                        .child(
                            div()
                                .text_size(px(13.))
                                .text_color(color(palette.ink2))
                                .child(
                                    "Copy a pairing command above and run it on the other machine.",
                                ),
                        ),
                )
                .into_any_element(),
        );
    } else {
        let mut workers: Vec<_> = fleet.workers.clone();
        workers.sort_by(|a, b| {
            b.busy
                .cmp(&a.busy)
                .then_with(|| a.name.to_lowercase().cmp(&b.name.to_lowercase()))
        });
        let now = now_ms_local();
        let cards: Vec<AnyElement> = workers
            .iter()
            .map(|worker| render_worker_card(worker, now, app, palette, cx))
            .collect();
        children.push(
            div()
                .flex()
                .flex_row()
                .flex_wrap()
                .gap(px(10.))
                .children(cards)
                .into_any_element(),
        );
    }
    div()
        .flex()
        .flex_col()
        .gap(px(8.))
        .children(children)
        .into_any_element()
}

fn render_worker_card(
    worker: &worker_net::WorkerSnapshot,
    now_ms: u64,
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let selected = app.fleet.selected_worker.as_deref() == Some(worker.id.as_str());
    let stale = now_ms.saturating_sub(worker.last_seen_ms) > 10_000;
    let dot_color = if worker.busy {
        palette.field
    } else if stale {
        palette.warn
    } else {
        palette.ok
    };
    let worker_id_for_click = worker.id.clone();
    let mut card = div()
        .id(format!("worker-card-{}", worker.id))
        .role(Role::Group)
        .aria_label(format!(
            "Worker {}, {}",
            worker.name,
            fleet::role_list(&worker.roles)
        ))
        .flex()
        .flex_1()
        .min_w(px(310.))
        .p(px(14.))
        .bg(color(palette.subtle))
        .border_1()
        .border_color(color(if selected {
            palette.field
        } else {
            palette.border
        }))
        .rounded(px(8.))
        .flex()
        .flex_col()
        .gap(px(7.))
        .cursor_pointer()
        .hover(move |style| style.bg(color(palette.bg)))
        .on_click(cx.listener(move |this, _: &ClickEvent, _, cx| {
            this.select_fleet_worker(Some(worker_id_for_click.clone()), cx)
        }))
        .child(
            div()
                .flex()
                .flex_row()
                .items_center()
                .gap(px(8.))
                .child(div().size(px(9.)).rounded(px(5.)).bg(color(dot_color)))
                .child(
                    div()
                        .flex_1()
                        .min_w(px(0.))
                        .text_size(px(15.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink))
                        .truncate()
                        .child(worker.name.clone()),
                )
                .children(worker.roles.iter().map(|role| role_badge(*role, palette))),
        );

    let status = if worker.busy {
        let elapsed = worker
            .current_job
            .as_ref()
            .map(|job| format_duration_ms(now_ms.saturating_sub(job.started_at_ms)))
            .unwrap_or_else(|| "…".to_owned());
        format!("Busy · {elapsed}")
    } else if stale {
        let seconds = now_ms.saturating_sub(worker.last_seen_ms) / 1000;
        format!("Heartbeat delayed · {} s", seconds)
    } else {
        "Idle".to_owned()
    };
    let status_color = if stale && !worker.busy {
        palette.warn
    } else {
        palette.ink3
    };
    card = card.child(
        div()
            .text_size(px(12.))
            .text_color(color(status_color))
            .child(status),
    );

    if let Some(current) = &worker.current_job {
        let job_id = current.job_id.clone();
        let job_id_for_click = job_id.clone();
        let exists_in_list = app.fleet.jobs.iter().any(|job| job.id == job_id);
        let mut active = div()
            .flex()
            .flex_row()
            .items_center()
            .flex_wrap()
            .gap(px(6.))
            .px(px(8.))
            .py(px(5.))
            .bg(color(palette.bg))
            .border_1()
            .border_color(color(palette.border))
            .rounded(px(6.))
            .text_size(px(12.))
            .child(
                div()
                    .flex()
                    .flex_row()
                    .items_center()
                    .gap(px(4.))
                    .text_color(color(palette.warn))
                    .font_weight(FontWeight::SEMIBOLD)
                    .child(icon(icons::ACTIVITY, 12., palette.warn))
                    .child("Running"),
            )
            .child(role_badge(current.role, palette))
            .child(
                div()
                    .flex_1()
                    .min_w(px(80.))
                    .font_family(mono_font())
                    .text_color(color(palette.ink2))
                    .truncate()
                    .child(current.program.clone()),
            );
        if exists_in_list {
            active = active.child(
                div()
                    .id(format!("worker-view-job-{}", worker.id))
                    .role(Role::Button)
                    .aria_label("View running job output")
                    .cursor_pointer()
                    .text_size(px(12.))
                    .font_weight(FontWeight::SEMIBOLD)
                    .text_color(color(palette.link))
                    .hover(move |style| style.underline())
                    .on_click(cx.listener(move |this, _: &ClickEvent, _, cx| {
                        this.select_fleet_job(job_id_for_click.clone(), cx)
                    }))
                    .child("View output"),
            );
        }
        card = card.child(active);
    }

    if !worker.capabilities.is_empty() || !worker.labels.is_empty() {
        let mut chips: Vec<AnyElement> = Vec::new();
        for capability in &worker.capabilities {
            chips.push(
                div()
                    .px(px(6.))
                    .py(px(2.))
                    .bg(color(palette.bg))
                    .border_1()
                    .border_color(color(palette.border))
                    .rounded(px(4.))
                    .text_size(px(11.))
                    .text_color(color(palette.ink2))
                    .child(capability.clone())
                    .into_any_element(),
            );
        }
        for (key, value) in &worker.labels {
            chips.push(
                div()
                    .px(px(6.))
                    .py(px(2.))
                    .bg(color(palette.muted))
                    .rounded(px(4.))
                    .text_size(px(11.))
                    .text_color(color(palette.ink2))
                    .child(format!("{key}: {value}"))
                    .into_any_element(),
            );
        }
        card = card.child(
            div()
                .flex()
                .flex_row()
                .flex_wrap()
                .gap(px(5.))
                .children(chips),
        );
    }

    if worker.jobs_succeeded + worker.jobs_failed + worker.jobs_timed_out > 0 {
        card = card.child(
            div()
                .text_size(px(11.))
                .text_color(color(palette.ink3))
                .child(format!(
                    "{} succeeded · {} failed · {} timed out",
                    worker.jobs_succeeded, worker.jobs_failed, worker.jobs_timed_out
                )),
        );
    }
    card.into_any_element()
}

fn render_dispatch_panel(
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let fleet = &app.fleet;
    let program_input = app.fleet_program_input.clone();
    let args_input = app.fleet_args_input.clone();
    let timeout_input = app.fleet_timeout_input.clone();
    let program_click = program_input.clone();
    let args_click = args_input.clone();
    let timeout_click = timeout_input.clone();

    let mut role_buttons: Vec<AnyElement> = Vec::new();
    for role in WorkerRole::ALL {
        let selected = fleet.dispatch_role == role;
        let role_label = fleet::role_label(role);
        let icon_data = match role {
            WorkerRole::Compile => icons::CPU,
            WorkerRole::Publish => icons::LOCK,
        };
        role_buttons.push(
            div()
                .id(format!("dispatch-role-{}", role.as_str()))
                .role(Role::RadioButton)
                .aria_label(format!("Dispatch {role_label} job"))
                .aria_selected(selected)
                .flex()
                .flex_row()
                .items_center()
                .gap(px(6.))
                .px(px(10.))
                .h(px(32.))
                .rounded(px(6.))
                .cursor_pointer()
                .text_size(px(13.))
                .font_weight(FontWeight::SEMIBOLD)
                .when(selected, move |d| {
                    d.bg(color(palette.field))
                        .text_color(color(palette.hero_text))
                })
                .when(!selected, move |d| {
                    d.bg(color(palette.bg))
                        .border_1()
                        .border_color(color(palette.border))
                        .text_color(color(palette.ink2))
                        .hover(move |style| style.bg(color(palette.muted)))
                })
                .on_click(
                    cx.listener(move |this, _: &ClickEvent, _, cx| {
                        this.select_fleet_role(role, cx)
                    }),
                )
                .child(icon(
                    icon_data,
                    13.,
                    if selected {
                        palette.hero_text
                    } else {
                        palette.ink2
                    },
                ))
                .child(role_label)
                .into_any_element(),
        );
    }

    let mut target_chips: Vec<AnyElement> = Vec::new();
    let auto_selected = fleet.dispatch_target.is_none();
    let idle_count = fleet.idle_workers_with_role(fleet.dispatch_role);
    target_chips.push(
        div()
            .id("dispatch-target-auto")
            .role(Role::RadioButton)
            .aria_label("Dispatch to any idle matching worker")
            .aria_selected(auto_selected)
            .flex()
            .flex_row()
            .items_center()
            .gap(px(5.))
            .px(px(8.))
            .py(px(4.))
            .rounded(px(5.))
            .cursor_pointer()
            .text_size(px(12.))
            .font_weight(FontWeight::SEMIBOLD)
            .when(auto_selected, move |d| {
                d.bg(color(palette.field))
                    .text_color(color(palette.hero_text))
            })
            .when(!auto_selected, move |d| {
                d.bg(color(palette.bg))
                    .border_1()
                    .border_color(color(palette.border))
                    .text_color(color(palette.ink2))
                    .hover(move |style| style.bg(color(palette.muted)))
            })
            .on_click(cx.listener(|this, _: &ClickEvent, _, cx| this.select_fleet_target(None, cx)))
            .child("Auto")
            .child(format!("({idle_count} idle)"))
            .into_any_element(),
    );
    for worker in &fleet.workers {
        let lacks_role = !worker.roles.contains(&fleet.dispatch_role);
        let selected = fleet.dispatch_target.as_deref() == Some(worker.id.as_str());
        let worker_id = worker.id.clone();
        let label = format!(
            "{}{}{}",
            worker.name,
            if worker.busy { " · busy" } else { "" },
            if lacks_role {
                " · no matching role"
            } else {
                ""
            }
        );
        let mut chip = div()
            .id(format!("dispatch-target-{}", worker.id))
            .role(Role::RadioButton)
            .aria_label(format!("Dispatch to worker {}", worker.name))
            .aria_selected(selected)
            .flex()
            .flex_row()
            .items_center()
            .gap(px(5.))
            .px(px(8.))
            .py(px(4.))
            .rounded(px(5.))
            .text_size(px(12.))
            .when(selected, move |d| {
                d.bg(color(palette.field))
                    .text_color(color(palette.hero_text))
            })
            .when(!selected, move |d| {
                d.bg(color(palette.bg))
                    .border_1()
                    .border_color(color(palette.border))
                    .text_color(color(palette.ink2))
            });
        if lacks_role {
            chip = chip.opacity(0.5);
        } else {
            chip =
                chip.cursor_pointer()
                    .on_click(cx.listener(move |this, _: &ClickEvent, _, cx| {
                        this.select_fleet_target(Some(worker_id.clone()), cx)
                    }));
        }
        target_chips.push(chip.child(label).into_any_element());
    }

    let mut panel = div()
        .p(px(16.))
        .bg(color(palette.subtle))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(8.))
        .flex()
        .flex_col()
        .gap(px(10.))
        .child(
            div()
                .flex()
                .flex_row()
                .items_center()
                .gap(px(8.))
                .child(icon(icons::TERMINAL, 15., palette.ink2))
                .child(
                    div()
                        .text_size(px(15.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink))
                        .child("Dispatch a job"),
                )
                .child(
                    div()
                        .text_size(px(12.))
                        .text_color(color(palette.ink3))
                        .child("Runs directly in a fresh directory — no shell."),
                ),
        )
        .child(
            div()
                .flex()
                .flex_col()
                .gap(px(6.))
                .child(
                    div()
                        .text_size(px(11.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink3))
                        .child("ROLE"),
                )
                .child(div().flex().flex_row().gap(px(6.)).children(role_buttons)),
        );
    if fleet.dispatch_role == WorkerRole::Publish {
        panel = panel.child(callout(
            palette,
            "warn",
            vec![div()
                .child("Publish jobs run only on Publish workers and can release artifacts. Confirm the worker and command before dispatching.")
                .into_any_element()],
        ));
    }
    panel = panel
        .child(
            div()
                .flex()
                .flex_col()
                .gap(px(6.))
                .child(
                    div()
                        .text_size(px(11.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink3))
                        .child("TARGET WORKER"),
                )
                .child(
                    div()
                        .flex()
                        .flex_row()
                        .flex_wrap()
                        .gap(px(6.))
                        .children(target_chips),
                ),
        )
        .child(
            div()
                .flex()
                .flex_row()
                .flex_wrap()
                .items_end()
                .gap(px(10.))
                .child(fleet_input_field(
                    "fleet-program",
                    "Program",
                    program_input,
                    program_click,
                    px(160.),
                    palette,
                    cx,
                ))
                .child(fleet_input_field(
                    "fleet-args",
                    "Arguments (passed verbatim)",
                    args_input,
                    args_click,
                    px(220.),
                    palette,
                    cx,
                ))
                .child(fleet_input_field(
                    "fleet-timeout",
                    "Timeout (s)",
                    timeout_input,
                    timeout_click,
                    px(90.),
                    palette,
                    cx,
                )),
        );
    if let Some(error) = &fleet.dispatch_error {
        panel = panel.child(callout(
            palette,
            "bad",
            vec![div().child(error.clone()).into_any_element()],
        ));
    }
    panel
        .child(
            div()
                .flex()
                .flex_row()
                .items_center()
                .flex_wrap()
                .gap(px(10.))
                .child(
                    div()
                        .flex_1()
                        .min_w(px(180.))
                        .text_size(px(12.))
                        .text_color(color(palette.ink3))
                        .child(format!(
                            "{} idle {} worker{} · Ctrl+Enter to dispatch",
                            idle_count,
                            fleet::role_label(fleet.dispatch_role).to_lowercase(),
                            if idle_count == 1 { "" } else { "s" }
                        )),
                )
                .child(primary_button(
                    "dispatch-job",
                    "Dispatch job",
                    Some(icons::PLAY),
                    palette,
                    cx,
                    |app, cx| app.dispatch_fleet_job(cx),
                )),
        )
        .into_any_element()
}

fn fleet_input_field(
    id: &'static str,
    label: &str,
    input: gpui::Entity<FilterInput>,
    input_for_click: gpui::Entity<FilterInput>,
    min_width: gpui::Pixels,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    div()
        .flex_1()
        .min_w(min_width)
        .flex()
        .flex_col()
        .gap(px(4.))
        .child(
            div()
                .text_size(px(11.))
                .font_weight(FontWeight::SEMIBOLD)
                .text_color(color(palette.ink3))
                .child(label.to_owned()),
        )
        .child(
            div()
                .id(id)
                .flex()
                .flex_row()
                .items_center()
                .h(px(34.))
                .px(px(10.))
                .bg(color(palette.bg))
                .border_1()
                .border_color(color(palette.border))
                .rounded(px(6.))
                .overflow_hidden()
                .text_size(px(14.))
                .line_height(px(20.))
                .text_color(color(palette.ink))
                .on_mouse_down(
                    gpui::MouseButton::Left,
                    cx.listener(move |this, _: &gpui::MouseDownEvent, window, cx| {
                        let handle = input_for_click.read(cx).focus_handle();
                        window.focus(&handle, cx);
                        this.close_account_menu(cx);
                    }),
                )
                .child(input),
        )
        .into_any_element()
}

fn job_state_badge(state: JobState, palette: Palette) -> AnyElement {
    let (label, hex, bg, glyph) = match state {
        JobState::Running => ("running", palette.warn, palette.warn_bg, "●"),
        JobState::Succeeded => ("succeeded", palette.ok, palette.ok_bg, "✓"),
        JobState::Failed => ("failed", palette.bad, palette.bad_bg, "✕"),
        JobState::TimedOut => ("timed out", palette.bad, palette.bad_bg, "✕"),
        JobState::Rejected => ("rejected", palette.bad, palette.bad_bg, "✕"),
    };
    div()
        .flex()
        .flex_row()
        .items_center()
        .gap(px(4.))
        .px(px(7.))
        .py(px(2.))
        .bg(color(bg))
        .rounded(px(4.))
        .text_size(px(12.))
        .font_weight(FontWeight::SEMIBOLD)
        .text_color(color(hex))
        .whitespace_nowrap()
        .child(glyph)
        .child(label)
        .into_any_element()
}

fn render_jobs_section(
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let fleet = &app.fleet;
    let mut children: Vec<AnyElement> = Vec::new();
    if fleet.jobs.is_empty() {
        children.push(
            div()
                .p(px(16.))
                .bg(color(palette.subtle))
                .border_1()
                .border_color(color(palette.border))
                .rounded(px(8.))
                .flex()
                .flex_row()
                .items_center()
                .gap(px(10.))
                .child(icon(icons::TERMINAL, 18., palette.ink3))
                .child(
                    div()
                        .flex()
                        .flex_col()
                        .gap(px(2.))
                        .child(
                            div()
                                .text_size(px(14.))
                                .font_weight(FontWeight::SEMIBOLD)
                                .text_color(color(palette.ink))
                                .child("No jobs dispatched yet"),
                        )
                        .child(
                            div()
                                .text_size(px(13.))
                                .text_color(color(palette.ink2))
                                .child(
                                    "Dispatch a Compile or Publish command from the Workers tab.",
                                ),
                        ),
                )
                .into_any_element(),
        );
        return div()
            .flex()
            .flex_col()
            .gap(px(10.))
            .children(children)
            .into_any_element();
    }
    let now = now_ms_local();
    let mut rows: Vec<AnyElement> = Vec::new();
    for job in fleet.jobs.iter().rev() {
        let selected = fleet.selected_job.as_deref() == Some(job.id.as_str());
        let job_id = job.id.clone();
        let worker_name = fleet
            .workers
            .iter()
            .find(|worker| worker.id == job.worker_id)
            .map(|worker| worker.name.clone())
            .unwrap_or_else(|| short_id(&job.worker_id, 8));
        let elapsed_ms = job
            .result
            .as_ref()
            .map(|result| result.duration_ms)
            .unwrap_or_else(|| now.saturating_sub(job.started_ms));
        let mut row = div()
            .id(format!("fleet-job-{}", job.id))
            .role(Role::Button)
            .aria_label(format!("Job {} on {}", job.id, worker_name))
            .aria_selected(selected)
            .flex()
            .flex_row()
            .items_center()
            .gap(px(10.))
            .px(px(12.))
            .py(px(8.))
            .border_t_1()
            .border_color(color(palette.border))
            .cursor_pointer()
            .when(selected, move |d| d.bg(color(palette.subtle)))
            .hover(move |style| style.bg(color(palette.subtle)))
            .on_click(cx.listener(move |this, _: &ClickEvent, _, cx| {
                this.select_fleet_job(job_id.clone(), cx)
            }))
            .child(job_state_badge(job.state, palette))
            .child(role_badge(job.role, palette))
            .child(
                div()
                    .font_family(mono_font())
                    .text_size(px(12.))
                    .text_color(color(palette.ink3))
                    .child(short_id(&job.id, 10)),
            )
            .child(
                div()
                    .flex_1()
                    .min_w(px(0.))
                    .font_family(mono_font())
                    .text_size(px(13.))
                    .text_color(color(palette.ink2))
                    .truncate()
                    .child(job.command_line()),
            )
            .child(
                div()
                    .w(px(120.))
                    .flex_shrink_0()
                    .text_size(px(13.))
                    .text_color(color(palette.ink3))
                    .truncate()
                    .child(worker_name),
            )
            .child(
                div()
                    .w(px(70.))
                    .flex_shrink_0()
                    .text_right()
                    .text_size(px(12.))
                    .text_color(color(palette.ink2))
                    .whitespace_nowrap()
                    .child(format_duration_ms(elapsed_ms)),
            );
        if let Some(result) = &job.result {
            if let Some(code) = result.exit_code {
                row = row.child(
                    div()
                        .w(px(52.))
                        .flex_shrink_0()
                        .text_right()
                        .text_size(px(12.))
                        .text_color(color(if code == 0 { palette.ink3 } else { palette.bad }))
                        .child(format!("exit {code}")),
                );
            }
        }
        rows.push(row.into_any_element());
    }
    children.push(
        div()
            .border_1()
            .border_color(color(palette.border))
            .rounded(px(8.))
            .overflow_hidden()
            .child(div().flex().flex_col().children(rows))
            .into_any_element(),
    );
    if let Some(job) = fleet
        .selected_job
        .as_deref()
        .and_then(|id| fleet.jobs.iter().find(|job| job.id == id))
    {
        children.push(render_job_inspector(job, app, palette, cx));
    }
    div()
        .flex()
        .flex_col()
        .gap(px(10.))
        .children(children)
        .into_any_element()
}

fn render_job_inspector(
    job: &FleetJob,
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let now = now_ms_local();
    let worker = app
        .fleet
        .workers
        .iter()
        .find(|worker| worker.id == job.worker_id);
    let worker_name = worker
        .map(|worker| worker.name.clone())
        .unwrap_or_else(|| short_id(&job.worker_id, 12));
    let elapsed_ms = job
        .result
        .as_ref()
        .map(|result| result.duration_ms)
        .unwrap_or_else(|| now.saturating_sub(job.started_ms));
    let log_key = format!("fleet-log-{}", job.id);
    let log_copied = app.copied.as_deref() == Some(log_key.as_str());
    let meta = |label: &'static str, value: String| -> AnyElement {
        div()
            .flex()
            .flex_col()
            .gap(px(1.))
            .min_w(px(110.))
            .child(
                div()
                    .text_size(px(11.))
                    .font_weight(FontWeight::SEMIBOLD)
                    .text_color(color(palette.ink3))
                    .child(label),
            )
            .child(
                div()
                    .text_size(px(13.))
                    .text_color(color(palette.ink))
                    .child(value),
            )
            .into_any_element()
    };
    let mut children: Vec<AnyElement> = Vec::new();
    children.push(
        div()
            .flex()
            .flex_row()
            .items_center()
            .flex_wrap()
            .gap(px(8.))
            .child(
                div()
                    .text_size(px(16.))
                    .font_weight(FontWeight::SEMIBOLD)
                    .text_color(color(palette.ink))
                    .child(format!("Job {}", short_id(&job.id, 16))),
            )
            .child(job_state_badge(job.state, palette))
            .child(role_badge(job.role, palette))
            .child(div().flex_1())
            .when(!job.log.is_empty(), |d| {
                d.child(copy_chip(
                    &log_key,
                    &job.log,
                    if log_copied { "Copied" } else { "Copy log" },
                    palette,
                    cx,
                ))
            })
            .child(secondary_button(
                "close-job-inspector",
                "Close",
                Some(icons::X),
                palette,
                cx,
                |app, cx| app.close_fleet_job(cx),
            ))
            .into_any_element(),
    );
    children.push(
        div()
            .p(px(10.))
            .bg(color(palette.bg))
            .border_1()
            .border_color(color(palette.border))
            .rounded(px(6.))
            .font_family(mono_font())
            .text_size(px(12.))
            .line_height(px(18.))
            .text_color(color(palette.ink2))
            .child(job.command_line())
            .into_any_element(),
    );
    children.push(
        div()
            .flex()
            .flex_row()
            .flex_wrap()
            .gap(px(16.))
            .child(meta("WORKER", worker_name))
            .child(meta("WORKER ID", short_id(&job.worker_id, 16)))
            .child(meta("STARTED", format_age_ms(job.started_ms, now)))
            .child(meta("DURATION", format_duration_ms(elapsed_ms)))
            .child(meta(
                "EXIT CODE",
                job.result
                    .as_ref()
                    .and_then(|result| result.exit_code)
                    .map(|code| code.to_string())
                    .unwrap_or_else(|| "–".to_owned()),
            ))
            .child(meta(
                "OUTPUT",
                if job.output_truncated {
                    "truncated".to_owned()
                } else {
                    format!("{} bytes", job.log.len())
                },
            ))
            .into_any_element(),
    );
    if let Some(error) = &job.error {
        children.push(callout(
            palette,
            "bad",
            vec![div().child(error.clone()).into_any_element()],
        ));
    }
    if job.output_truncated {
        children.push(callout(
            palette,
            "warn",
            vec![div()
                .child("Output exceeded the configured limit and was truncated.")
                .into_any_element()],
        ));
    }
    let log_body: AnyElement = if job.log.is_empty() {
        div()
            .text_size(px(13.))
            .text_color(color(palette.ink3))
            .child("No output yet.")
            .into_any_element()
    } else {
        div()
            .font_family(mono_font())
            .text_size(px(12.))
            .line_height(px(18.))
            .text_color(color(palette.ink2))
            .whitespace_normal()
            .child(job.log.clone())
            .into_any_element()
    };
    children.push(
        div()
            .flex()
            .flex_col()
            .gap(px(4.))
            .child(
                div()
                    .text_size(px(11.))
                    .font_weight(FontWeight::SEMIBOLD)
                    .text_color(color(palette.ink3))
                    .child("OUTPUT"),
            )
            .child(
                div()
                    .id(format!("fleet-log-scroll-{}", job.id))
                    .max_h(px(340.))
                    .overflow_y_scroll()
                    .p(px(10.))
                    .bg(color(palette.bg))
                    .border_1()
                    .border_color(color(palette.border))
                    .rounded(px(6.))
                    .child(log_body),
            )
            .into_any_element(),
    );
    div()
        .p(px(16.))
        .bg(color(palette.subtle))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(8.))
        .flex()
        .flex_col()
        .gap(px(12.))
        .children(children)
        .into_any_element()
}

fn render_fleet_activity(app: &DashboardApp, palette: Palette) -> AnyElement {
    let fleet = &app.fleet;
    let mut activity: Vec<AnyElement> = Vec::new();
    for line in fleet.activity.iter().rev().take(10) {
        activity.push(
            div()
                .text_size(px(12.))
                .text_color(color(palette.ink2))
                .child(line.clone())
                .into_any_element(),
        );
    }
    if activity.is_empty() {
        activity.push(
            div()
                .text_size(px(12.))
                .text_color(color(palette.ink3))
                .child("No activity yet.")
                .into_any_element(),
        );
    }
    let security = [
        "Noise XXpsk3 handshake with X25519, ChaCha20-Poly1305 and BLAKE2s; the 128-bit pairing code is required to connect.",
        "Workers pin the controller fingerprint (--pin) so a different server on the LAN cannot impersonate it.",
        "Pairing codes can be rotated at any time; already paired workers stay connected.",
        "Jobs run without a shell in a fresh scratch directory, with a sanitized environment, a timeout and an output size cap.",
    ];
    let mut security_items: Vec<AnyElement> = Vec::new();
    for item in security {
        security_items.push(
            div()
                .flex()
                .flex_row()
                .items_start()
                .gap(px(6.))
                .child(icon(icons::LOCK, 13., palette.ink3))
                .child(
                    div()
                        .text_size(px(12.))
                        .line_height(px(18.))
                        .text_color(color(palette.ink2))
                        .child(item),
                )
                .into_any_element(),
        );
    }
    div()
        .p(px(16.))
        .bg(color(palette.subtle))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(8.))
        .flex()
        .flex_col()
        .gap(px(10.))
        .child(
            div()
                .text_size(px(14.))
                .font_weight(FontWeight::SEMIBOLD)
                .text_color(color(palette.ink))
                .child("Activity"),
        )
        .child(div().flex().flex_col().gap(px(4.)).children(activity))
        .child(
            div()
                .mt(px(4.))
                .pt(px(10.))
                .border_t_1()
                .border_color(color(palette.border))
                .flex()
                .flex_col()
                .gap(px(6.))
                .child(
                    div()
                        .text_size(px(13.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink))
                        .child("How the worker channel is protected"),
                )
                .children(security_items),
        )
        .into_any_element()
}
