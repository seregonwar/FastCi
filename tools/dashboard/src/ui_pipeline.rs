//! Pipeline graph view: a visual DAG of a real local project's `fastci.json`
//! manifest, with clickable job/file nodes, curved dependency edges and an
//! inspector for the selected node.

use std::collections::HashMap;
use std::sync::Arc;

use gpui::{
    canvas, div, point, prelude::*, px, AnyElement, ClickEvent, Context, FontWeight, PathBuilder,
    Role,
};

use crate::app::{AppView, DashboardApp, FastCiInitStatus, PipelineLoad};
use crate::icons;
use crate::pipeline::{PipelineEdgeKind, PipelineGraph, PipelineNode, PipelineNodeKind};
use crate::theme::Palette;
use crate::ui::{
    callout, color, icon, mono_font, paragraph, primary_button, secondary_button, state_panel,
};

const NODE_WIDTH: f32 = 160.0;
const NODE_HEIGHT: f32 = 56.0;
const COLUMN_GAP: f32 = 46.0;
const ROW_GAP: f32 = 12.0;
const PADDING: f32 = 18.0;

struct GraphLayout {
    width: f32,
    height: f32,
    positions: HashMap<String, (f32, f32)>,
}

fn layout_graph(graph: &PipelineGraph) -> GraphLayout {
    let columns = graph.columns.max(1);
    let mut rows_per_column = vec![0usize; columns];
    for node in &graph.nodes {
        if node.column < columns {
            rows_per_column[node.column] = rows_per_column[node.column].max(node.row + 1);
        }
    }
    let max_rows = rows_per_column.iter().copied().max().unwrap_or(1).max(1);
    let width =
        PADDING * 2.0 + columns as f32 * NODE_WIDTH + columns.saturating_sub(1) as f32 * COLUMN_GAP;
    let height = (PADDING * 2.0
        + max_rows as f32 * NODE_HEIGHT
        + max_rows.saturating_sub(1) as f32 * ROW_GAP)
        .max(150.0);
    let mut positions = HashMap::with_capacity(graph.nodes.len());
    for node in &graph.nodes {
        if node.column >= columns {
            continue;
        }
        let x = PADDING + node.column as f32 * (NODE_WIDTH + COLUMN_GAP);
        let y = PADDING + node.row as f32 * (NODE_HEIGHT + ROW_GAP);
        positions.insert(node.id.clone(), (x, y));
    }
    GraphLayout {
        width,
        height,
        positions,
    }
}

struct EdgePaint {
    x1: f32,
    y1: f32,
    x2: f32,
    y2: f32,
    hex: u32,
    width: f32,
}

fn edge_paints(
    graph: &PipelineGraph,
    layout: &GraphLayout,
    selected: Option<&str>,
    connected: Option<&std::collections::HashSet<String>>,
    palette: Palette,
) -> Vec<EdgePaint> {
    let mut paints = Vec::new();
    for edge in &graph.edges {
        let (Some(&(fx, fy)), Some(&(tx, ty))) = (
            layout.positions.get(&edge.from),
            layout.positions.get(&edge.to),
        ) else {
            continue;
        };
        let touches_selected =
            selected.is_some_and(|selected| edge.from == selected || edge.to == selected);
        let dimmed = match (selected, connected) {
            (Some(_), Some(connected)) => {
                !connected.contains(&edge.from) || !connected.contains(&edge.to)
            }
            _ => false,
        };
        let (hex, width) = if dimmed {
            (palette.border, 1.5)
        } else if selected.is_some() {
            if touches_selected {
                (palette.brand, 2.4)
            } else {
                (palette.ink3, 1.8)
            }
        } else {
            let hex = match edge.kind {
                PipelineEdgeKind::Needs => palette.ink3,
                PipelineEdgeKind::Input | PipelineEdgeKind::Output => palette.miss,
            };
            (hex, 1.8)
        };
        paints.push(EdgePaint {
            x1: fx + NODE_WIDTH,
            y1: fy + NODE_HEIGHT / 2.0,
            x2: tx,
            y2: ty + NODE_HEIGHT / 2.0,
            hex,
            width,
        });
    }
    paints
}

pub(crate) fn render_graph(
    app: &DashboardApp,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let state = &app.state;
    let Some((_login, repo)) = state.current_scope() else {
        return state_panel(
            palette,
            icons::GRAPH,
            palette.ink3,
            "Choose a local project",
            vec![paragraph(
                "Select a project in the sidebar to inspect its fastci.json build graph. The graph is built from a local clone and updates as you switch projects.",
                palette.ink2,
            )],
            Vec::new(),
        );
    };
    let local = app.local_repo(&repo).cloned();
    let Some(pipeline) = app.pipeline() else {
        return state_panel(
            palette,
            icons::REFRESH,
            palette.ink3,
            "Reading pipeline.",
            vec![paragraph(
                "Loading fastci.json and checking local files.",
                palette.ink2,
            )],
            Vec::new(),
        );
    };
    match &pipeline.state {
        PipelineLoad::Loading => state_panel(
            palette,
            icons::REFRESH,
            palette.ink3,
            "Reading pipeline.",
            vec![paragraph(
                "Loading fastci.json and checking local files.",
                palette.ink2,
            )],
            Vec::new(),
        ),
        PipelineLoad::MissingClone => {
            let mut body = vec![paragraph(
                "This project is not among the local clones found on disk. Clone it under a scanned folder (for example ~/source/repos) or set FASTCI_REPO_DIRS, then refresh.",
                palette.ink2,
            )];
            if app.local_scan_pending() {
                body.push(paragraph(
                    "Local clone scanning is still running in the background.",
                    palette.ink3,
                ));
            }
            state_panel(
                palette,
                icons::FOLDER,
                palette.ink3,
                "No local clone found",
                body,
                Vec::new(),
            )
        }
        PipelineLoad::MissingManifest => {
            let path = local
                .as_ref()
                .map(|local| local.path.display().to_string())
                .unwrap_or_default();
            let init = app.fastci_init_status(&repo);
            let mut body = vec![paragraph(
                "This clone has no fastci.json manifest yet. Add one describing the jobs, inputs and outputs to see its real build graph here.",
                palette.ink2,
            )];
            if !path.is_empty() {
                body.push(
                    div()
                        .font_family(mono_font())
                        .text_size(px(12.))
                        .text_color(color(palette.ink3))
                        .child(path)
                        .into_any_element(),
                );
            }
            body.push(paragraph(
                "The dashboard runs the existing FastCi CLI (`fastci init`) in the clone root to detect the build system and generate fastci.json. Set FASTCI_BIN if FastCi is installed in a custom location.",
                palette.ink3,
            ));
            let mut actions: Vec<AnyElement> = Vec::new();
            match init {
                Some(FastCiInitStatus::Running) => {
                    body.push(
                        div()
                            .flex()
                            .flex_row()
                            .items_center()
                            .gap(px(8.))
                            .text_size(px(13.))
                            .text_color(color(palette.warn))
                            .child("Running fastci init…")
                            .into_any_element(),
                    );
                }
                Some(FastCiInitStatus::Failed(error)) => {
                    body.push(callout(
                        palette,
                        "bad",
                        vec![div().child(error.clone()).into_any_element()],
                    ));
                    actions.push(primary_button(
                        "init-fastci-project",
                        "Try Add FastCi again",
                        Some(icons::PLUS),
                        palette,
                        cx,
                        |app, cx| app.initialize_fastci_project(cx),
                    ));
                }
                None => {
                    actions.push(primary_button(
                        "init-fastci-project",
                        "Add FastCi",
                        Some(icons::PLUS),
                        palette,
                        cx,
                        |app, cx| app.initialize_fastci_project(cx),
                    ));
                }
            }
            state_panel(
                palette,
                icons::GRAPH,
                palette.ink3,
                "No fastci.json in this project",
                body,
                actions,
            )
        }
        PipelineLoad::Error(error) => state_panel(
            palette,
            icons::ALERT,
            palette.warn,
            "Could not read fastci.json",
            vec![
                paragraph(
                    "Fix the manifest and press Refresh to reload the graph.",
                    palette.ink2,
                ),
                div()
                    .p(px(10.))
                    .bg(color(palette.bad_bg))
                    .rounded(px(6.))
                    .text_size(px(12.))
                    .text_color(color(palette.bad))
                    .child(error.clone())
                    .into_any_element(),
            ],
            Vec::new(),
        ),
        PipelineLoad::Ready(graph) => {
            let selected = pipeline.selected_node.as_deref();
            let connected = selected.map(|id| graph.connected_to(id));
            let mut children: Vec<AnyElement> = Vec::new();
            if let Some(notice) = app
                .pipeline_notice
                .as_ref()
                .filter(|notice| notice.repo.eq_ignore_ascii_case(&repo))
            {
                children.push(render_pipeline_notice(&notice.message, palette, cx));
            }
            children.push(render_graph_header(
                graph,
                &repo,
                local.as_ref(),
                palette,
                cx,
            ));
            children.push(render_canvas(
                graph,
                selected,
                connected.as_ref(),
                palette,
                cx,
            ));
            children.push(render_inspector(graph, selected, palette, cx));
            div()
                .flex()
                .flex_col()
                .gap(px(14.))
                .children(children)
                .into_any_element()
        }
    }
}

fn render_pipeline_notice(
    notice: &str,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    div()
        .p(px(12.))
        .bg(color(palette.ok_bg))
        .border_1()
        .border_color(color(palette.ok))
        .rounded(px(8.))
        .flex()
        .flex_row()
        .items_start()
        .gap(px(10.))
        .child(div().mt(px(2.)).child(icon(icons::CHECK, 15., palette.ok)))
        .child(
            div()
                .flex_1()
                .min_w(px(0.))
                .flex()
                .flex_col()
                .gap(px(4.))
                .child(
                    div()
                        .text_size(px(13.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink))
                        .child("FastCi initialized"),
                )
                .child(
                    div()
                        .font_family(mono_font())
                        .text_size(px(12.))
                        .line_height(px(18.))
                        .text_color(color(palette.ink2))
                        .whitespace_normal()
                        .child(notice.to_owned()),
                ),
        )
        .child(secondary_button(
            "dismiss-pipeline-notice",
            "Dismiss",
            Some(icons::X),
            palette,
            cx,
            |app, cx| app.dismiss_pipeline_notice(cx),
        ))
        .into_any_element()
}

fn chip(label: String, palette: Palette) -> AnyElement {
    div()
        .px(px(7.))
        .py(px(2.))
        .rounded(px(4.))
        .bg(color(palette.muted))
        .text_size(px(12.))
        .text_color(color(palette.ink2))
        .child(label)
        .into_any_element()
}

fn render_graph_header(
    graph: &PipelineGraph,
    repo: &str,
    local: Option<&crate::local_repo::LocalRepo>,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let title = graph.name.clone().unwrap_or_else(|| repo.to_owned());
    let open_path = local.map(|local| local.path.clone());
    let mut chips: Vec<AnyElement> = vec![
        chip(format!("{} jobs", graph.total_jobs), palette),
        chip(format!("{} cacheable", graph.cacheable_jobs), palette),
        chip(format!("{} always run", graph.uncached_jobs), palette),
        chip(format!("{} files", graph.file_count), palette),
    ];
    if graph.missing_inputs > 0 {
        chips.push(
            div()
                .px(px(7.))
                .py(px(2.))
                .rounded(px(4.))
                .bg(color(palette.bad_bg))
                .text_size(px(12.))
                .text_color(color(palette.bad))
                .child(format!("{} missing inputs", graph.missing_inputs))
                .into_any_element(),
        );
    }
    if graph.missing_files > 0 {
        chips.push(
            div()
                .px(px(7.))
                .py(px(2.))
                .rounded(px(4.))
                .bg(color(palette.bad_bg))
                .text_size(px(12.))
                .text_color(color(palette.bad))
                .child(format!("{} missing files", graph.missing_files))
                .into_any_element(),
        );
    }
    if let Some(cache_dir) = &graph.cache_dir {
        chips.push(chip(format!("cache: {cache_dir}"), palette));
    }
    if let Some(verify) = &graph.verify_inputs {
        chips.push(chip(format!("verify: {verify}"), palette));
    }
    let mut header = div()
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
                .gap(px(10.))
                .child(icon(icons::GRAPH, 18., palette.ink2))
                .child(
                    div()
                        .text_size(px(18.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink))
                        .child(title),
                )
                .child(div().flex_1())
                .child(secondary_button(
                    "reload-pipeline",
                    "Reload",
                    Some(icons::REFRESH),
                    palette,
                    cx,
                    |app, cx| app.reload_pipeline(cx),
                ))
                .when_some(open_path, |d, path| {
                    d.child(secondary_button(
                        "open-pipeline-folder",
                        "Open folder",
                        Some(icons::FOLDER),
                        palette,
                        cx,
                        move |_app, _cx| {
                            let _ = open::that_detached(&path);
                        },
                    ))
                }),
        )
        .child(
            div()
                .flex()
                .flex_row()
                .flex_wrap()
                .gap(px(6.))
                .children(chips),
        )
        .child(
            div()
                .flex()
                .flex_row()
                .items_center()
                .flex_wrap()
                .gap(px(14.))
                .text_size(px(12.))
                .text_color(color(palette.ink3))
                .child(legend_item(palette.ok_bg, "cacheable step", palette))
                .child(legend_item(palette.field, "runs every time", palette))
                .child(legend_item(palette.subtle, "source / artifact", palette))
                .child(legend_item(palette.bad_bg, "missing input", palette)),
        );
    if let Some(local) = local {
        let label = format!("{} · branch {}", local.path.display(), local.branch_label());
        header = header.child(
            div()
                .font_family(mono_font())
                .text_size(px(11.))
                .text_color(color(palette.ink3))
                .truncate()
                .child(label),
        );
    }
    if graph.truncated {
        header = header.child(
            div()
                .text_size(px(12.))
                .text_color(color(palette.warn))
                .child(format!(
                    "Large manifest: showing the first {} jobs and files.",
                    graph.nodes.iter().filter(|node| node.is_job()).count()
                )),
        );
    }
    header.into_any_element()
}

fn legend_item(hex: u32, label: &str, palette: Palette) -> AnyElement {
    div()
        .flex()
        .flex_row()
        .items_center()
        .gap(px(5.))
        .child(
            div()
                .size(px(9.))
                .rounded(px(2.))
                .bg(color(hex))
                .border_1()
                .border_color(color(palette.border)),
        )
        .child(label.to_owned())
        .into_any_element()
}

fn render_canvas(
    graph: &PipelineGraph,
    selected: Option<&str>,
    connected: Option<&std::collections::HashSet<String>>,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let layout = Arc::new(layout_graph(graph));
    let paints = edge_paints(graph, &layout, selected, connected, palette);
    let width = layout.width;
    let height = layout.height;
    let edge_layer = {
        let paints = paints;
        canvas(
            move |_, _, _| {},
            move |bounds, _, window, _| {
                let origin = bounds.origin;
                for edge in &paints {
                    let mut builder = PathBuilder::stroke(px(edge.width));
                    let start = point(origin.x + px(edge.x1), origin.y + px(edge.y1));
                    let end = point(origin.x + px(edge.x2), origin.y + px(edge.y2));
                    let delta = edge.x2 - edge.x1;
                    let offset = if delta.abs() < 24.0 {
                        if delta < 0.0 {
                            -24.0
                        } else {
                            24.0
                        }
                    } else {
                        delta * 0.5
                    };
                    let control_a = point(start.x + px(offset), start.y);
                    let control_b = point(end.x - px(offset), end.y);
                    builder.move_to(start);
                    builder.cubic_bezier_to(end, control_a, control_b);
                    if let Ok(path) = builder.build() {
                        window.paint_path(path, color(edge.hex));
                    }
                }
            },
        )
        .absolute()
        .top(px(0.))
        .left(px(0.))
        .w(px(width))
        .h(px(height))
    };

    let mut nodes: Vec<AnyElement> = Vec::new();
    for node in &graph.nodes {
        let Some(&(x, y)) = layout.positions.get(&node.id) else {
            continue;
        };
        let node_selected = selected == Some(node.id.as_str());
        let dimmed = match (selected, connected) {
            (Some(_), Some(connected)) => !connected.contains(&node.id),
            _ => false,
        };
        nodes.push(render_node(node, x, y, node_selected, dimmed, palette, cx));
    }

    let graph_area = div()
        .relative()
        .w(px(width))
        .h(px(height))
        .flex_shrink_0()
        .child(edge_layer)
        .children(nodes);

    div()
        .id("pipeline-graph-scroll")
        .w_full()
        .min_w(px(0.))
        .overflow_x_scroll()
        .bg(color(palette.subtle))
        .border_1()
        .border_color(color(palette.border))
        .rounded(px(8.))
        .p(px(2.))
        .child(graph_area)
        .into_any_element()
}

fn render_node(
    node: &PipelineNode,
    x: f32,
    y: f32,
    selected: bool,
    dimmed: bool,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let (bg, border, label_color, subtitle_color) = match node.kind {
        PipelineNodeKind::Job { cacheable } => {
            if node.missing_inputs > 0 {
                (
                    palette.bad_bg,
                    if selected { palette.ink } else { palette.bad },
                    palette.ink,
                    palette.bad,
                )
            } else if cacheable {
                (
                    palette.ok_bg,
                    if selected { palette.ink } else { palette.ok },
                    palette.ink,
                    palette.ok,
                )
            } else {
                (
                    palette.field,
                    if selected { palette.ink } else { palette.field },
                    palette.hero_text,
                    palette.hero_text,
                )
            }
        }
        PipelineNodeKind::File { produced } => {
            let missing_source = !produced && node.exists == Some(false);
            if missing_source {
                (
                    palette.bad_bg,
                    if selected { palette.ink } else { palette.bad },
                    palette.ink,
                    palette.bad,
                )
            } else if produced && node.exists == Some(true) {
                (
                    palette.ok_bg,
                    if selected { palette.ink } else { palette.ok },
                    palette.ink,
                    palette.ok,
                )
            } else {
                (
                    palette.bg,
                    if selected {
                        palette.ink
                    } else {
                        palette.border
                    },
                    palette.ink,
                    palette.ink3,
                )
            }
        }
    };
    let kind_name = match node.kind {
        PipelineNodeKind::Job { .. } => "Job",
        PipelineNodeKind::File { .. } => "File",
    };
    let node_id = node.id.clone();
    let mut element = div()
        .id(format!("pipeline-node-{}", node.id))
        .role(Role::Button)
        .aria_label(format!("{kind_name} {}: {}", node.label, node.subtitle))
        .aria_selected(selected)
        .absolute()
        .left(px(x))
        .top(px(y))
        .w(px(NODE_WIDTH))
        .h(px(NODE_HEIGHT))
        .px(px(12.))
        .py(px(8.))
        .bg(color(bg))
        .border_1()
        .border_color(color(border))
        .rounded(px(6.))
        .flex()
        .flex_col()
        .justify_center()
        .gap(px(2.))
        .cursor_pointer()
        .hover(move |style| style.border_color(color(palette.ink3)))
        .on_click(cx.listener(move |this, _: &ClickEvent, _, cx| {
            this.toggle_pipeline_node(node_id.clone(), cx)
        }))
        .child(
            div()
                .font_family(mono_font())
                .text_size(px(13.))
                .font_weight(FontWeight::SEMIBOLD)
                .text_color(color(label_color))
                .truncate()
                .child(node.label.clone()),
        )
        .child(
            div()
                .text_size(px(11.5))
                .text_color(color(subtitle_color))
                .truncate()
                .child(node.subtitle.clone()),
        );
    if dimmed {
        element = element.opacity(0.35);
    }
    element.into_any_element()
}

fn render_inspector(
    graph: &PipelineGraph,
    selected: Option<&str>,
    palette: Palette,
    cx: &mut Context<DashboardApp>,
) -> AnyElement {
    let Some(node) = selected.and_then(|id| graph.node(id)) else {
        return div()
            .p(px(12.))
            .bg(color(palette.subtle))
            .border_1()
            .border_color(color(palette.border))
            .rounded(px(8.))
            .text_size(px(13.))
            .text_color(color(palette.ink3))
            .child(
                "Click a job or file node to inspect its command, inputs, outputs and relationships. Press Esc to clear the selection.",
            )
            .into_any_element();
    };
    let kind = match node.kind {
        PipelineNodeKind::Job { cacheable } => {
            if cacheable {
                "Job · cacheable"
            } else {
                "Job · runs every time"
            }
        }
        PipelineNodeKind::File { produced } => {
            if produced {
                "Artifact"
            } else {
                "Source input"
            }
        }
    };
    let mut details: Vec<AnyElement> = Vec::new();
    for (key, value) in &node.detail {
        details.push(
            div()
                .flex()
                .flex_row()
                .items_start()
                .gap(px(10.))
                .child(
                    div()
                        .w(px(110.))
                        .flex_shrink_0()
                        .text_size(px(12.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink3))
                        .child(key.clone()),
                )
                .child(
                    div()
                        .flex_1()
                        .min_w(px(0.))
                        .when(matches!(key.as_str(), "Command" | "Path" | "Job"), |d| {
                            d.font_family(mono_font())
                        })
                        .text_size(px(13.))
                        .line_height(px(19.))
                        .text_color(color(palette.ink2))
                        .whitespace_normal()
                        .child(value.clone()),
                )
                .into_any_element(),
        );
    }
    let dependencies = graph
        .direct_dependencies(&node.id)
        .into_iter()
        .map(|dep| dep.label.clone())
        .collect::<Vec<_>>();
    let dependents = graph
        .direct_dependents(&node.id)
        .into_iter()
        .map(|dep| dep.label.clone())
        .collect::<Vec<_>>();
    if !dependencies.is_empty() {
        details.push(
            div()
                .flex()
                .flex_row()
                .items_start()
                .gap(px(10.))
                .child(
                    div()
                        .w(px(110.))
                        .flex_shrink_0()
                        .text_size(px(12.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink3))
                        .child("Connected from"),
                )
                .child(
                    div()
                        .flex_1()
                        .text_size(px(13.))
                        .text_color(color(palette.ink2))
                        .child(dependencies.join(", "))
                        .into_any_element(),
                )
                .into_any_element(),
        );
    }
    if !dependents.is_empty() {
        details.push(
            div()
                .flex()
                .flex_row()
                .items_start()
                .gap(px(10.))
                .child(
                    div()
                        .w(px(110.))
                        .flex_shrink_0()
                        .text_size(px(12.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink3))
                        .child("Connected to"),
                )
                .child(
                    div()
                        .flex_1()
                        .text_size(px(13.))
                        .text_color(color(palette.ink2))
                        .child(dependents.join(", "))
                        .into_any_element(),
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
                .flex()
                .flex_row()
                .items_center()
                .flex_wrap()
                .gap(px(8.))
                .child(
                    div()
                        .font_family(mono_font())
                        .text_size(px(15.))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(color(palette.ink))
                        .child(node.label.clone()),
                )
                .child(chip(kind.to_owned(), palette))
                .child(chip(node.subtitle.clone(), palette))
                .child(div().flex_1())
                .child(secondary_button(
                    "clear-pipeline-node",
                    "Clear selection",
                    Some(icons::X),
                    palette,
                    cx,
                    |app, cx| app.clear_pipeline_selection(cx),
                )),
        )
        .child(div().flex().flex_col().gap(px(6.)).children(details))
        .into_any_element()
}

/// Keeps the graph view tied to the CI view's selected project even when the
/// shared header is rendered elsewhere.
pub(crate) fn graph_header_subtitle(app: &DashboardApp) -> String {
    if app.view != AppView::Graph {
        return String::new();
    }
    match app.state.current_scope() {
        Some((_login, repo)) => format!("{repo} · fastci.json pipeline"),
        None => "Select a local project".to_owned(),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn layout_stays_finite_and_bounded_for_max_size_graphs() {
        let mut nodes = Vec::new();
        for row in 0..256 {
            nodes.push(PipelineNode {
                id: format!("file:{row}"),
                kind: PipelineNodeKind::File { produced: false },
                label: format!("file-{row}.c"),
                subtitle: "input · present".into(),
                detail: Vec::new(),
                column: 0,
                row,
                exists: Some(true),
                missing_inputs: 0,
            });
        }
        for row in 0..160 {
            nodes.push(PipelineNode {
                id: format!("job:{row}"),
                kind: PipelineNodeKind::Job { cacheable: true },
                label: format!("job-{row}"),
                subtitle: "cacheable".into(),
                detail: Vec::new(),
                column: 1,
                row,
                exists: None,
                missing_inputs: 0,
            });
        }
        let graph = PipelineGraph {
            name: Some("huge".into()),
            cache_dir: None,
            remote_cache: None,
            verify_inputs: None,
            nodes,
            edges: Vec::new(),
            columns: 2,
            total_jobs: 1024,
            cacheable_jobs: 160,
            uncached_jobs: 0,
            file_count: 256,
            present_files: 256,
            missing_files: 0,
            missing_inputs: 0,
            truncated: true,
        };
        let layout = layout_graph(&graph);
        assert_eq!(layout.positions.len(), 416);
        assert!(layout.width.is_finite() && layout.width > 0.0);
        assert!(layout.width < 1000.0);
        assert!(layout.height.is_finite() && layout.height > 0.0);
        assert!(layout.height > 256.0 * NODE_HEIGHT * 0.9);
        for node in &graph.nodes {
            let &(x, y) = layout.positions.get(&node.id).unwrap();
            assert!(x >= 0.0 && y >= 0.0);
            assert!(x + NODE_WIDTH <= layout.width);
            assert!(y + NODE_HEIGHT <= layout.height);
        }
    }
}
