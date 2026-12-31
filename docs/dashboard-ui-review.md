# FastCi Dashboard (GPUI) — UI/UX review & polish plan

Reviewed files: `tools/dashboard/src/{ui,theme,text_input,app,state,model,format,main}.rs`, against `tools/dashboard/{style.css,index.html,app.js}` and `docs/distributed.md`.
Scope: native dashboard parity + the new private-LAN Workers/Fleet feature. No source edits in this review.

**Current state in one paragraph.** The GPUI port is a faithful structural port of the web dashboard (280 px sidebar, 56 px header, 1100 px content column, hero/tiles/jobs/cache/pipelines/method) and the state/epoch layer is solid. The gaps are mostly *interaction and finish*: no focusable controls or focus rings, no keyboard shortcuts beyond Escape, unbranded fonts/cursor colors, a few hard-coded colors that break contrast/theming, no loading skeletons or retry actions, frozen in-progress durations, and no Workers/Fleet area. Details and exact fixes below.

---

## 1. Design system

### 1.1 Tokens to add (`theme.rs`)

Current `Palette` covers surfaces/text/status/brand/field/miss/none. Add these fields (keep `Palette` plain `u32` so unit tests stay GPUI-free):

| Token | Light | Dark | Use |
| --- | --- | --- | --- |
| `bar_hit` | `#D1441B` | `#FF805D` | Job bars and cache-hit segment. `brand` is 2.47:1 on white (fails 3:1 non-text); `field` is 4.61:1. Keep `brand` for dark where it is 7.02:1. |
| `selected_hover` | `#B83A14` | `#B83A14` | Hover on selected project row. White text contrast 5.75:1 (current `field` is 4.61:1). |
| `ok_bg` | `#E6F2EA` | `#1F3327` | Success banners/callouts (text stays `ink`/`ok`). |
| `warn_bg` | `#F7EEDD` | `#3A2D1B` | Warnings, stale/backlog banners. |
| `bad_bg` | `#F8E7E4` | `#3D2220` | Error callouts/destructive confirmation. |
| `scrim` | `#1C1A18` @ 45% | `#000000` @ 60% | Modal/drawer backdrop (use `hsla`/`rgba` helper since palette stores RGB). |

Fix existing values and hard-coded uses:

- `none`: `#CBBFAE` on light is **1.81:1**, `#5A5249` on dark is **2.26:1** — invisible as a bar segment. Raise to light `#9C8F7C` (3.16:1) and dark `#7A7064` (3.56:1), and wrap split bars in a 1 px `border` container.
- In `ui.rs`, replace literal `0xFFFFFF` (selected repo title/meta, avatar) with `palette.hero_text`; replace `meta_separator()`'s `0x808080` with `palette.ink3` (5.8:1 light / 6.6:1 dark, themed).
- `text_input.rs` hard-codes `gpui::blue()` cursor and `rgba(0x3311ff30)` selection. Pass cursor/selection colors into `FilterInput` (e.g. `palette.link` cursor, `field`/`link` at 25% alpha selection) so the input matches the brand in both themes.
- Never put text on `brand` (white on `#FF805D` = 2.47:1). Publish role chip uses `field` background + `hero_text`, or `subtle` background + `field` border/text.

Other tokens for Fleet: online = `ok`, busy = `field` (with white label on solid badge or colored dot), draining/backlog = `warn`, offline/revoked = `ink3` / `bad`. Reuse semantic tokens; do not add a second blue/green palette.

### 1.2 Spacing, sizes, radii, elevation

Use a 4 px grid with constants in `theme.rs` (e.g. `SPACE_1..SPACE_12 = 4,8,12,16,20,24,32,40,48`) and replace the scattered literals (`px(6.)`, `px(10.)`, `px(14.)` etc. where they are layout, not optical tweaks).

| Group | Values |
| --- | --- |
| Layout | Sidebar 280; header 56 (padding 12×24, controls 36 high); main padding 20 24 48; content max-width 1100; status bar 28; min window 1024×640 (keep) |
| Controls | Button/input height 36; small icon button 32×32 (dialogs/footer triggers may use 28×28 with 8 px gap); row height runs 44, jobs 44; section gap 24–32; card grid gap 12 |
| Radii | `xs 3` (inline code, swatches), `sm 4` (tags, chips, code blocks, menu rows), `md 6` (buttons, inputs, cards, hero, tiles, rows), `lg 8` (dialogs, drawers, state panels); no pill radii except status dots/counters |
| Borders | 1 px `border` everywhere; 2 px `link` for focus ring (plus 2 px offset simulated by outer padding/ring wrapper — see 4.1); selected project row no border |
| Elevation | Menus/popovers: `BoxShadow(0, 8, 24, blur 24, black @ .18)` existing — add `border` (already present). Dialogs/drawers: `BoxShadow(0, 16, 48, blur 48, black @ .28)` light, `.45` dark, plus 1 px border. Cards/tiles never use shadows. |

### 1.3 Typography

- **Fonts**: bundle `Archivo` (variable TTF) and `JetBrains Mono` (Regular + SemiBold TTF/OTF, OFL) under `tools/dashboard/assets/fonts/` and load once in `main.rs` before `open_window`: `cx.text_system().add_fonts(vec![Cow::Borrowed(include_bytes!(...)), ...])`. Root `font_family("Archivo")`; `mono_font()` returns `"JetBrains Mono"` (GPUI falls back for missing glyphs). WOFF2 is not usable; do not rely on system-installed fonts. If bundling is rejected, explicitly document system-UI fallback and stop claiming Archivo parity.
- **Ramp** (px / line-height, weight):

| Role | Spec | Notes |
| --- | --- | --- |
| Hero number | 64/68, Bold (750 if variable), tracking −0.02em | Shrink to 44/48 when content width < 560; `whitespace_nowrap` |
| Detail title | 24/31, SemiBold, tracking −0.01em | Wrap long titles; max 2 lines before truncation? Prefer wrap |
| Section / panel title | 18/24, SemiBold | "Jobs", "Jobs (4)", "Workers" |
| Card heading / hero label | 16/22, SemiBold | "Time saved by FastCi" |
| Body | 15/22, Regular (`ink2`); strong `ink` 600 | Default root text |
| Row primary | 15/20, SemiBold `ink` | Run title, project name, job name |
| Secondary / meta | 13/18, Regular `ink3`/`ink2` | Row subtitle, table heads, tile notes, footer |
| Micro / badge | 12/16, SemiBold, tracking +0.04em uppercase for eyebrows only | Status labels stay sentence case ("in progress", not "IN PROGRESS") |
| Code / mono | 13/20, JetBrains Mono | Branch, job/run URLs, pipeline table, snippets, IDs, logs |
| Numeric | tabular | Durations, counts, sizes, slot meters. Use monospace for columns or `.font_features(FontFeatures(Arc::new(vec![("tnum".into(), 1)])))`; right-align numeric columns |

- Status `in_progress`: show "in progress" (replace `_` with space everywhere, as conclusions already do). Workflow/event labels stay sentence case.

### 1.4 Interaction states (must be explicit on every interactive element)

| State | Buttons / controls | List rows (projects, runs, jobs, workers) | Links |
| --- | --- | --- | --- |
| Default | `bg`, 1 px `border`, `ink`, radius 6, 36 h | transparent | `link`, underlined |
| Hover | bg `muted` (+150 ms optional) | bg `subtle` (main) / `muted` (sidebar); selected stays `field`, hover `selected_hover` | color `field` (light) / `brand` (dark), keep underline |
| Active/pressed | bg `muted` darkened 4% or `border` bg; 1 px translate-free (GPUI has no transform needed) | bg `muted` | — |
| Selected | primary action uses `field` bg + `hero_text` from now on (e.g. "Pair worker" is primary) | selected project: `field` + `hero_text`; expanded job: `subtle` + top/bottom border; focused run in Fleet queue: `subtle` + 2 px left `field` bar | — |
| Focus-visible | 2 px `link` ring, 2 px offset, radius 6 (use `.track_focus(&handle)` + `.focus_visible(|s| s.border_2().border_color(color(palette.link)))` on a wrapper; keep inner border for layout) | same ring inset by 2 px, radius 6 | same ring, radius 4 |
| Disabled | opacity 0.55, `cursor_default`, no hover/click handler; `aria_label` ends with "unavailable" and reason (no `aria_disabled` helper on `div`) | — | — |
| Loading | label + 12 px spinner, disabled | skeleton shimmer/placeholder row | — |

GPUI 0.3 note: `div` has `.hover`, `.active`, `.focus_visible`, `.track_focus`, `.tab_index`, `.role`, `.aria_*`, `.on_mouse_down_out`, `.with_animation`; it does **not** have `.selected`/`.pressed` styling — use `.when(selected, |d| d.bg(...))`. Primary button = `field` bg + `hero_text`, hover `selected_hover`.

### 1.5 Icons, badges, status semantics

- Replace Unicode glyph icons (`⇅`, `▸`, `▾`, `←`, `✓/✕/●/–`, `·`) with a small embedded SVG icon set (16 px stroke 1.5, `gpui::svg().data(ICON).size(px(16.)).text_color(color(palette.ink3))`; confirmed tint support). Needed: chevron-right/down, chevron-left, search, x/clear, refresh, sun, moon, external-link, copy, check, alert-triangle, info, folder, lock, server/cpu, play/stop, clock, wifi/heartbeat, terminal, plus. Keep text fallbacks only where an SVG is overkill (the `/` shortcut cap, count badges).
- Status badges are **dot/icon + colored text**, not solid colored pills (matches web; keeps contrast on `bg`/`subtle`): `Ok` = `ok` + check-circle, `Bad` = `bad` + x-circle, `Run` = `warn` + spinner-dot, `Off` = `ink3` + dash-circle. For `Run`, animate the dot with a 1.2 s pulse (reduced-motion: static).
- Status table:

| Domain | State | Token | Label |
| --- | --- | --- | --- |
| CI run/job | completed + success | `ok` | success |
| | completed + failure/timed_out/startup_failure | `bad` | failure / timed out / startup failed |
| | completed + cancelled/skipped/neutral/stale | `ink3` | cancelled / skipped / neutral / stale |
| | queued/waiting/in_progress/requested/pending | `warn` | queued / waiting / in progress / requested / pending |
| Worker | online (idle) | `ok` | Online |
| | busy (all/any slot active, heartbeat fresh) | `field` dot; label `ink` | Busy · 2/4 slots |
| | draining | `warn` | Draining — no new jobs |
| | stale heartbeat (10–25 s) | `warn` | Stale · last seen 14 s ago |
| | offline (>25 s) | `ink3` | Offline · last seen 3 min ago |
| | revoked | `bad` | Revoked |
| | error/needs attention | `bad` | Error |

- Role badges: **Compile** = `muted` bg, 1 px `border`, `ink` text, cpu icon. **Publish** = `field` bg, `hero_text` text, lock icon (high-emphasis because publish workers hold release trust). Both 12/16 SemiBold, 4 px radius, padding 2×6.
- Capability chips (OS/arch/compiler/tag): 12 px mono or sans on `muted`, radius 4, gap 4, wrap.

### 1.6 Responsive / min-window layout, scrolling

Window min is 1024×640 → sidebar 280 leaves 744 px; minus 48 px main padding = **696 px content**. Fixed run columns total 562 px + title + 64 px gaps, leaving ~70 px for the title; job rows leave ~136 px for the job name; pipeline table is 926 px wide with a 920 px wrapper (currently clipped by 6 px). So the port is *not* responsive at its own minimum size.

- Compute `collapse = content_width < 760` from `window.viewport_size().width - 280 - 48` (or `bounds.size.width` where available) and pass it to renderers.
  - Runs list (`collapse`): hide the column header row; row becomes 2-row grid like web `@media (max-width:1000px)`: line 1 = status + title + chevron; line 2 = workflow #, branch chip, duration, started; title spans two rows or truncates cleanly.
  - Jobs rows (`collapse`): line 1 = chevron + status + name; line 2 = duration · bar · saved (bar max width shrinks to 96 px).
  - Tiles: 3 columns when content ≥ 600; wrap to 1 column below (already wraps via `min_w(190)` — good).
  - Pipeline table: keep horizontal scroll; fix total width to the computed sum; add `min_w(0)` on the scroll container so it doesn't force the page wider.
  - Fleet: worker grid 2 columns ≥ 900 content, 1 column below; queue table drops Capability/Submitted columns below 820 and shows them as meta under Job; job inspector stacks below queue when content < 980.
- Header/sidebar stay fixed; only main scrolls. Reset scroll to top on screen changes by giving scroll containers per-view IDs: `main-scroll-runs`, `main-scroll-detail-{run_id}`, `main-scroll-fleet`, while keeping the same ID across refreshes of the same screen (preserves position). Sidebar project list keeps its own scroll; expanded job should not jump scroll (content grows below; acceptable).
- Horizontal scroll: only pipeline table and long code blocks; wrap everything else. Give code blocks `overflow_x_scroll` rather than wrapping commands mid-token.
- Sidebar cannot collapse below 1024; no mobile drawer needed. Optionally allow dragging sidebar width 240–320 in P2 (skip for now).

---

## 2. Screen-by-screen polish

### 2.1 Window & header

Current: static window title "FastCi Dashboard" (`main.rs`), header shows `state.title()` (repo or account), plain "Refresh"/"Theme" buttons with no loading/disabled/tooltip state, no back button in header, no Fleet affordance.

- Sync native window title: in render/update call `window.set_window_title(&title)` guarded by a cached `last_window_title` field. CI list: `{repo} — FastCi`; detail: `{run.workflow} #{run.number} — FastCi`; Fleet: `Workers — FastCi`.
- Header layout (56 high, px 24, border-bottom, gap 8): left cluster = optional 32×32 back icon button (detail, and Fleet when a job inspector is open on narrow widths) + title block (title 16–18 SemiBold ink, truncate; optional 13 px `ink3` subtitle below: account/login on ChooseProject, `workflow #N · branch` on detail, connection summary on Fleet). Right = view-specific primary action, then Refresh icon+label button (36 h, 12 px h-padding, icon 16 + "Refresh", tooltip "Refresh (Ctrl+R)"), Theme 36×36 icon button (sun/moon, `.aria_label("Switch to light/dark theme")`, tooltip "Theme (Ctrl+Shift+T)").
- Refresh states: disabled + spinner + "Refreshing…" while `accounts_loading` or current-view load is in progress; never queue two refreshes. In Fleet, Refresh refreshes the active view only.
- Header is fixed; give it `aria` heading role on title, and focus it after navigation to announce screen changes to screen readers (move focus to header/title or set `aria_label`).
- Detail header: title = run title (truncated) or `Run #number`, subtitle = `owner/repo · workflow #N`; breadcrumb in content is fine, avoid duplicating "All runs" both in header and body.

### 2.2 Sidebar

**Structure (CI view)**: brand (logo 28 + "FastCi" 18 Bold; keep), **view switcher** (new, see §3.1), filter box, project list (`flex_1`), account footer. Brand row currently 56 high — keep.

- **Project filter**:
  - Wrapper border switches to `link` + 1 px extra light ring when the input is focused; add a leading search icon (16 px `ink3`) and a trailing clear button (28×28 hit area, `x` icon, visible only when text non-empty, `.aria_label("Clear project filter")`). Clicking clear calls `filter_input.update(cx, |i, cx| i.clear(window, cx))` and returns focus to input.
  - Placeholder `Filter projects`; add a subtle `/` keycap (`kbd` 11 px mono on `muted`, border) on the right when empty and unfocused. Shortcut `/` or Ctrl/Cmd+F focuses the field and selects all existing text.
  - Show result count only while filtering: a 12 px `ink3` line above the list `3 of 12 projects` (right-aligned, 4 px margin). Use `filtered_repos`.
  - When accounts are loading/not loaded or no account: render list message "Sign in to see projects" / hide filter interaction (disabled opacity) instead of the current misleading "No projects." (`render_repos_pane` runs before `repos_loading` is ever set).
- **Project rows**:
  - Selected: `field` bg, `hero_text` both lines (no literal white); hover selected `selected_hover`; non-selected hover `muted`. Radius 6, padding `6 10`.
  - Meta line: `owner` or `owner · private`; replace text "private" with a 12 px lock SVG + "Private" (sentence case) so visibility scans at a glance.
  - Add right chevron on hover/selected? Keep clean; add focus ring and `.aria_selected`; row is a `Role::Button` (or `Role::ListItem` inside a `ListBox`); Enter/Space activates.
  - Tooltip/full name `title` not available; set `.aria_label` to full `owner/name` plus `, private repository, selected`.
  - Empty states: no projects at all → "No projects yet" + muted "Repositories you can access appear here."; no match → "No project matches “{filter}”" + link-style "Clear filter" button.
- **Account switcher**:
  - Trigger: avatar 30 (`field`, white initial), login 15 SemiBold, status line 12 `ink3` when `!ok`: warning icon + "Sign in again with gh" (use `warn` icon), chevron up/down (SVG) that rotates when open. 56–60 px tall, hover `muted`, focus ring.
  - Menu: wrap trigger + menu in a `.relative()` container and position the menu `.absolute().bottom(relative(1.)).mb(px(8.)).left(px(8.)).right(px(8.))` (or use `deferred(anchored()…)`) instead of hard-coded `bottom(px(54.))`, which drifts when the login wraps or the unhealthy subtitle is present. Add dismissal via `.on_mouse_down_out` on the footer wrapper and Escape; restore focus to trigger on close; keep click inside menu from closing.
  - Items: 36–40 h, avatar 24, login 14–15 SemiBold, second line for unhealthy, trailing check SVG on current with `aria_selected(true)`. Hover `muted`; focus ring. Add divider (`border_t_1`) before footer hint.
  - Footer hint: "Add an account with `gh auth login`, then refresh." Render `gh auth login` as a copy chip (button, copies command, shows "Copied" for 2 s) — no shell integration needed.
  - Empty/no-account trigger: "No account" + chevron; "Sign in…" copy command. Menu max height `min(340, 60vh)`, scrollable.
  - Account switching must keep focus on the trigger after selection, close menu; title updates via state.

### 2.3 Loading / empty / error states

Replace ad-hoc `message(...)` calls in `render_main` with one `state_panel(palette, spec)` helper: `subtle` bg, 1 px `border`, radius 8, padding 20×24, max-width 660, flex-col gap 8; 20 px icon in a 36×36 rounded-6 `muted` tile; title 18 SemiBold `ink`; body 15/22 `ink2` max 60ch; actions row gap 8 (primary button + secondary button/link); optional details/code.

| Screen | Kind | Spec |
| --- | --- | --- |
| LoadingAccounts | skeleton/inline | 16 px spinner + "Loading accounts…" in panel; appears immediately (local gh call is usually fast). |
| LoadingProjects | inline | Spinner + "Loading projects for {login}…"; sidebar shows "Loading projects…" too (exists). |
| LoadingRuns | skeleton | Panel header stays ("owner/repo"), body shows 5 skeleton rows: status pill 80×16, title bar 40% width, meta 24%, branch chip, duration; 1.2 s subtle opacity pulse. Avoids layout jump. |
| LoadingRun | skeleton + header | Use `RunInfo` already in `state.runs` (match `selected_run`) to render the real title/meta/status immediately; skeleton hero (140 h) + 3 tiles + 3 job rows; caption "Reading job logs… Large runs can take a few seconds." Removes the blank wait. |
| NoAccount | empty + action | Title "No GitHub account"; body "The dashboard uses accounts stored in GitHub CLI."; code block `gh auth login` with Copy button; primary "I've signed in — Refresh" (calls refresh); secondary link "Install GitHub CLI". |
| NoProjects | empty | Title "No projects for {login}"; body "This account has no repositories you can access."; note about org SSO/`gh auth refresh`; primary "Refresh". |
| ChooseProject | hint | Keep small panel; add 16 px folder icon and body "Pick a project in the sidebar to see its CI runs." Maybe show keyboard hint "Tip: press / to filter projects." |
| NoRuns | empty + action | Title "No CI runs yet"; body "GitHub Actions has not run for {repo}."; primary "Open Actions on GitHub" (link component, validated URL `https://github.com/{repo}/actions`) + secondary Refresh. |
| Error | error + retry | Title specific: "Couldn't load CI runs" / "Couldn't read job logs" / "Couldn't load projects" / "GitHub CLI error". Body = mapped friendly message + next step (see §5.4). Actions: primary "Try again" (re-runs the failed step, not always full refresh where possible; full refresh acceptable for P1), secondary "Open GitHub" when relevant. Put raw `gh` error in monospace collapsible `<details>`-equivalent with Copy button, max 3 lines + scroll. If `state.runs` is still loaded, show the error as an inline banner above stale content instead of replacing everything (Fleet/refresh case). Panel uses `bad_bg`, 3 px `bad` left bar or `bad` icon; body text remains `ink`/`ink2` for contrast. |

### 2.4 CI runs list (`render_runs`, `render_run_row`)

- **Header row**: keep 5 columns (Status 112 / Run flex / Branch 170 / Duration 110 / Started 170, gap 16, px 12) at full width; 13 px `ink3` labels; `Duration` and `Started` right-aligned; add `aria_label` or hide decorative header from AT (rows carry full labels). Sticky within scroll container optional P2.
- **Rows**: height 44 (py 8–10), border-top `border`, hover `subtle`, focus ring, cursor pointer, trailing 16 px chevron-right in `ink3` on hover (affordance) — or always at 40% opacity; no layout shift on hover. Status badge = dot + label, no fixed 112 clipping (in progress text is ~95 px at 13 px; allow w 112 with truncate + tooltip). Title 15 SemiBold `ink` truncate; meta 12/13 `ink3` `workflow #number · event` (event is currently missing in list; adds useful context). Branch as 13 px mono chip-less or with subtle `muted` bg, max width 170 truncate, `.aria_label` full branch. Duration `format_time` in tabular numerals; right align. Started: absolute `format_date` truncated? 170 px fits "Dec 31, 2026, 4:00 PM" (~150 px at 13–14). Use 13 px `ink2`; on hover show relative age via tooltip; add `aria_label` full local date and ISO. In-progress rows: Duration ticks every second (§2.5 ticker) and status dot pulses.
- **Row semantics**: `Role::Button` (or ListItem) with `aria_label`: `"{title}, {workflow} number {n}, {status}, branch {branch}, duration {d}, started {date}"`; Enter opens; keyboard list navigation optional P2.
- **Loading older runs**: center the button under the list (currently left-aligned), full-width hairline or 36 px secondary button "Load older runs" with `chevron-down`; loading state: disabled, opacity 0.7, spinner + "Loading older runs…" (currently text-only "Loading…"). Error: inline `bad_bg` callout with `bad` icon, message and "Try again" button calling `load_more_runs` (currently only text above the button; also clears error on retry — state already does). Keep existing rows. Optional: show count line "Showing 50 runs" when `runs_more`, "50 runs" when done (needs no API change).
- **Empty filter**: N/A. **NoRuns** handled by state panel above.
- **Refresh**: while initial runs load, skeleton rows; while refresh with existing data, keep rows dimmed 0.6 + top progress bar rather than blank (state currently clears runs in `begin_refresh` — consider preserving `runs` until new page arrives; if too invasive, use LoadingRuns skeleton).

### 2.5 Run detail (`render_detail`)

- **Ticker for live data**: `render_detail` calls `run_duration(run, Utc::now())` and `render_tiles` calls `run_duration(run, Utc::now())`; nothing re-renders on a timer, so active durations freeze. Add a 1 s ticker in `DashboardApp`: while any displayed run/job is not completed, spawn a background loop (`cx.background_executor().timer(Duration::from_secs(1)).await`) that calls `cx.notify()`; stop the loop when nothing is active (guard with a `ticker_active: bool`) and restart it when opening a running run/repo or Fleet job. Reuse for Fleet heartbeat ages/elapsed timers.
- **Back + title**: back icon+label "All runs" in header (32×32 icon button or link with chevron-left, focusable, tooltip "Back to runs (Alt+Left)"). Content title 24/31 SemiBold `ink` wraps (no truncation) — add `min_w(0)` and allow wrapping; long branch/repo names wrap in meta row.
- **Meta row**: status badge pill/dot, `workflow #number`, branch mono chip, event label, date, external link "Open on GitHub ↗". Separators `·` in `ink3`. All items wrap with row gap 6/8. Each item non-wrapping individually (`whitespace_nowrap` on date/branch).
- **Hero estimate** (`render_hero`): keep `field` bg, white text, radius 6→8, padding 24. Label row: 16 SemiBold "Time saved by FastCi" + "Estimate" tag (12 SemiBold, 1 px white 70% border, bg white 12%, radius 4, padding 2×8). Big number 64/68 Bold, tabular, non-wrapping; shrink to 44 px when collapsed. Note text 15/22 white at 92% opacity max 65ch; include unread-job sentence (exists). If `saved_s` is negative, format `−x s` and append "(hits were slower than compiling)" — rare but avoid "saved −2.5 s" confusion. Do not stretch glyphs via font-stretch; Archivo variable width axis is optional.
- **Metric tiles** (`render_tiles`): 3 tiles, equal width (`flex_1 basis 0 min_w 190`), padding 16, `subtle`, radius 6→8, label 14 `ink2`, value 24/30 SemiBold `ink` tabular, note 13 `ink3`. Wrap on narrow. Add a tiny 16 px icon top-right (`clock`, `database`, `layers`) in `ink3` for scannability. Tile semantics: group with `aria_label("Run duration: 2 min 10 s")` etc. For running run, duration updates via ticker.
- **Jobs section heading**: row with "Jobs" 18 SemiBold + count `ink3` `(4)` and a right-aligned mini legend "Bar = estimated time saved" (replaces the long hint sentence; keep hint at 13 px `ink3` below title at full width). Add a column header row above job rows (same 96/flex/96/160/120 grid, 13 px `ink3`): Status, Job, Duration, Saved (bar column unlabeled). Aligns with row grid and aids scanning; hide in collapsed mode.
- **Job rows** (`render_job`):
  - Add a 16 px chevron before status (rotate 90° when expanded; `transition` via `with_animation` optional P2); clicking anywhere toggles; Enter/Space toggles when focused; `aria_expanded`.
  - Grid: 16 chevron + 96 status + flex name + 96 right duration + 160 bar + 120 right saved; gap 12–16; px 12; min-height 44. Expanded: `subtle` bg + border-bottom `border` on summary; hover `subtle`; non-expanded hover `subtle`; focus ring.
  - Name: 15 SemiBold `ink`, `.truncate()` (currently missing → long job names overflow/wrap unpredictably), `.aria_label` full name; tooltip or wrap in expanded body.
  - Duration: 14 `ink2` right, tabular; skipped/unfinished shows `–` (already).
  - Bar: 160×12 track with 1 px left baseline `ink3`; fill `bar_hit` (new token), rounded right 2–4 px (web `0 4px 4px 0`); width `max(2, 160*saved/max)` when saved > 0; zero/negative/unknown = empty track with faint `none` hairline or `–`. `aria_label`: "Saved 12.5 s, 45% of largest job saving" (or "No saving data").
  - Saved text: right-aligned 14 `ink2` when known, `ink3` "No data" when absent (currently lowercase "no data"); negative saved: neutral `ink3` "−2.5 s saved" with tooltip "Estimate is negative: cache hits took longer than compiling." Keep 120 px min; "12 min 30 s saved" fits at 14 px (~105 px).
- **Expanded job body**: padding `4 12 16 44` (indent aligns under job name after chevron+status) or at narrow widths `4 12 16 12`; gap 10; background stays `bg` (contrast against `subtle` summary) or `subtle` at 50%? Use `bg` for body. Top-right "Open job on GitHub ↗" link in body, bottom divider; error in `bad_bg` callout with `bad` icon, message + "Open log on GitHub" (the job URL) + Retry detail action. Non-FastCi messages styled as 13–15 `ink2` with info icon.
- **Compiler cache block** (`render_cache_work`):
  - Heading "Compiler cache" 15 SemiBold `ink`, margin-top 8.
  - Split bar: height 12, gap 2, container 1 px `border` with radius 4 + 2 px padding (so light `none` segments are visible), segments flex-grow counts, min-width 3, radius 2; colors: hits `bar_hit`, misses `miss`, not cacheable `none` (darkened), failed `ink`. If all counts are zero: hide bar and show "No compiler invocations recorded."
  - Legend: items 13 px, swatch 10×10 radius 2, label `ink2`, number SemiBold `ink` tabular, gap 4×20; keep "(N remote)" as a muted sub-note `ink3` after hits (better than 13 px parenthetical crowding); only show remote note when `remote_hits > 0`. Legend should be a semantic list (`aria_label` on container: "Cache calls: 12 hits, 3 remote; 4 misses; 2 not cacheable; 0 failed").
  - Savings line: "Estimated time saved: **12.5 s**" where the number is `ink` SemiBold; unknown case uses `warn_bg` info callout with info icon, 13–15 px `ink2` text (keep `UNKNOWN_SAVED` copy, sentence case).
  - Reasons: replace comma prose with a labeled wrapped chip list: label "Why not cacheable" 13 `ink3`; chips `name` + count (`muted` bg, radius 4, 12/16, count SemiBold), sorted desc by count then name (as now); if > 8 reasons show first 8 + "+N more" expander. Map known backend reason codes to human labels if any (`header not found` etc. are presumably readable; leave unknown strings untouched).
  - `CacheDelta::Single`/`Reset` notes: render as 13–15 `ink2` info rows with `info` icon and max 70ch, not bare paragraphs lost between sections.
- **Pipeline table** (`render_pipelines`):
  - Fix widths: total = `220+80+82+74+72+78+90+90 + 7*20 = 926`; wrapper is `w(px(920.))` → set wrapper width to the computed sum (or flex with `min_w`), or let the inner row size itself with `w_full().min_w(px(926.))`. Ensure the outer `overflow_x_scroll` container has `min_w(0)` and `w_full()`.
  - Header row 13 `ink3`; body rows 14 `ink2`, height 32, border-top `border` (subtle separators) or zebra `subtle` on even rows; numeric columns right-aligned tabular; first column 220 truncate + tooltip/`aria_label` full pipeline name (mono? pipeline names like `build-linux` read better in 13–14 mono or sans SemiBold; keep sans 14).
  - Result column: `pass` → `ok` dot+text, `fail` → `bad` dot+text (currently plain text, failures don't stand out). Saved column: SemiBold `ink`; negative saved in `ink3` with minus sign. Header labels: "Pipeline" instead of "fastci run" is clearer; keep "Executed, Reused, Failed, Skipped, Took, Saved".
  - Horizontal scroll is acceptable; add subtle right-edge fade or 1 px border + radius 6 around the scroll area with padding 8 so it reads as a table card.
- **Method disclosure** (`render_method`): render as bordered `subtle` panel (radius 6/8, margin-top 24) with a 44 px header row button (full-width click target, hover `muted`, focus ring, `aria_expanded`): chevron + "How this estimate is made" 15 SemiBold `link`/`ink` (use `ink` text, chevron `ink3`; links reserved for navigation). Body padding `4 16 16`, list items 14/22 `ink2` max 80ch, strong lead-ins `ink`; bullets as 4 px dots. Only shown when any job has data (current behavior, keep).
- **Links** (`link`): make focusable (`track_focus`/`tab_index(0)`, `Role::Link`), styled `link` + underline, hover `field`/`brand` + ↗ 12 px icon; Enter/Space activates; `.aria_label("{text} (opens in browser)")`. `open_url` already validates github.com; if `open::that_detached` fails, copy the URL to clipboard and surface a transient inline toast/status: "Couldn't open your browser — link copied." (don't only `eprintln!`). Never pass non-GitHub URLs to `open_url`. For GitHub repo Actions links (`https://github.com/{repo}/actions`) ensure they pass `is_safe_github_url` (they do).

### 2.6 Footer / status bar (new)

Add a 28 px bar at the bottom of the main column (inside the right pane, below the scroll body, `border_t_1`, px 24, 12/16 `ink3`):
- Left: active context — CI: `{login} · {repo or "No project"}`; Fleet: `Fleet · {endpoint or "Not connected"}`. Truncate with ellipsis.
- Right: when CI: "Updated just now" / "Updated 2 min ago" (from last successful `apply_*` timestamp; add `last_loaded_at: Option<Instant>` to state) + 12 px spinner while loading + `FastCi Dashboard v0.5.0`. When Fleet: link status dot (`ok`/`warn`/`bad`/`ink3`) + "Scheduler connected · 3 workers · 1 busy" + queue count. Hide version below 900 content width.

---

## 3. Workers / Fleet (new)

Fleet is a separate top-level view, not a CI screen extension. Keep `state.rs::Screen` and its tests untouched for CI; add `View` and `FleetState` alongside.

### 3.1 Navigation & state model (does not disturb CI)

- Add `pub enum View { Ci, Fleet }` (persisted? optional P2; default Ci) and put the switcher in the sidebar directly under the brand: two equal tabs in a `muted` rounded-6 track (padding 3, height 36): `CI runs` (list icon) and `Fleet` (server icon). Selected tab = `bg` + 1 px `border` + `ink` SemiBold + subtle shadow none; unselected = transparent + `ink2`, hover `bg` at 50%. `Role::Tab`/`TabList`, `aria_selected`, shortcuts Ctrl/Cmd+1 / Ctrl/Cmd+2. Fleet tab shows a 6 px status dot when connected (ok/warn/ink3) and optional count.
- When `View::Fleet`:
  - Sidebar body below tabs becomes Fleet-specific: **connection card** (scheduler URL truncated, status badge, "Pair worker" small button or "Connect…" when unconfigured), **role filter chips** `All · Compile · Publish` with counts (single-select, `aria_selected`), **worker mini-list** (8 px status dot, name, role icon, `2/4` slots; click selects/scrolls to card in main, `aria_selected`), and a muted "CI runs" hint is not needed. If no scheduler is configured, sidebar shows a 3-step mini checklist instead of filters (see §3.7). Account footer stays at the bottom (gh still needed for dispatching/CI).
  - Switching views never clears `selected_repo`, `selected_run`, `detail`, filter text, scroll IDs, or bumps the CI epoch; CI requests in flight continue and land in state; returning to CI shows the exact previous screen.
  - `render_main` branches first on `view`; header title/actions per view (§2.1, §3.2). CI `Screen::Error` never replaces Fleet and vice versa.
- `FleetState` (new fields, pure and testable like `DashboardState`):
  - `view` in `DashboardApp` or state.
  - `endpoint: Option<String>`, `link: LinkState` (`Unconfigured`, `Connecting`, `Connected { since, scheduler_version, fingerprint }`, `Unauthorized(String)`, `Unreachable(String)`, `Error(String)`), `epoch: u64`, `last_success: Option<Instant>`, `last_error: Option<String>`, `retry_delay_ms`.
  - `pairing: Option<PairingSession { code: String, role: WorkerRole, expires_at: Instant, state: Waiting | Paired { worker_id } | Expired | Cancelled }>`.
  - `workers: Vec<Worker { id, name, role: WorkerRole, os, arch, agent_version, status: WorkerStatus, capabilities: Vec<String>, slots_total, slots_busy, last_heartbeat: DateTime<Utc>, active_jobs: Vec<ActiveJob>, queued: u32, token_prefix, paired_at, tags }>`; `WorkerStatus = Online | Busy | Draining { until? } | Stale { since } | Offline { since } | Revoked | Error(String)`. Derive display status from heartbeat age + reported state (online <10 s, stale 10–25 s, offline >25 s).
  - `queue: Vec<FleetJob { id, name, role, status: Queued | Running | Succeeded | Failed(String) | Cancelled | Expired, worker_id, capability, created_at, started_at, ended_at, exit_code, attempts, progress: Option<f32>, log: LogTail }>`; `LogTail { lines: VecDeque<String>, truncated: bool, follow: bool, wrap: bool }`.
  - `selected_worker: Option<String>`, `selected_job: Option<String>`, `role_filter: Option<WorkerRole>`, `dispatch: DispatchDraft { role, worker: Auto | Pinned(String), name, target, args, priority }`, `dispatch_error: Option<FieldErrors>`, `dispatch_submitting: bool`.
  - `client: Arc<dyn FleetClient>` trait (like `GhRunner`) with methods `status`, `workers`, `pair(role)`, `cancel_pairing`, `revoke(worker)`, `drain(worker, bool)`, `queue`, `cancel(job)`, `retry(job)`, `dispatch(draft)`, `log(job_id, after_line) -> tail`; fake impl for unit/GPUI tests. Poll every 2 s only while `view == Fleet` and connected, with exponential backoff on failure (1→2→4→10 s max); pause on window blur optional P2. All apply functions gated by epoch like CI.

### 3.2 Fleet screen layout & header

Header: title "Workers", subtitle "Private-LAN compile and publish fleet"; right: `Refresh` (secondary) + `Pair worker` (primary `field` bg, `hero_text`, plus icon, hidden/disabled with tooltip when scheduler unconfigured). Content order:

```
[ Security / connection banner        ]  (only when warning / unreachable / unauthorized)
[ Summary strip: 4 stat tiles         ]  Workers online 2/3 · Busy slots 3/6 · Queue 2 queued / 1 running · Publish workers 1/1
[ Workers section: header + grid      ]  cards 2-col ≥900, 1-col below
[ Job queue section: tabs + table     ]  + selected job inspector (side-by-side ≥980 content, stacked below otherwise)
[ Dispatch panel / modal             ]  (button "Dispatch job" in Job queue header opens panel or dialog)
[ Setup guide disclosure             ]  "How pairing works" + CLI snippets (collapsed by default once connected)
```

Summary strip tiles reuse the CI `tile` component (`subtle`, radius 8, padding 14×16): label 13–14 `ink2`, value 24 SemiBold `ink` tabular, note 13 `ink3` (e.g. "3 of 6 slots busy", "oldest waiting 41 s", "1 offline"). Show "—" when disconnected/stale, not 0.

### 3.3 Dashboard server & pairing panel

Two modes, same visual component (bordered card / modal `bg`, radius 8, padding 20–24, max-width 560, shadow modal + scrim, `occlude()`):

**A. Dashboard/server address card** (shown in Fleet empty state and in Pair dialog when no endpoint):
- Fields: "Scheduler address" text input with placeholder `http://192.168.1.20:8981` (new `TextInput` instance or reuse `FilterInput` generalized to accept placeholder + validation; select-all on focus), optional "Pairing / access token" password-style field (if not using code flow), and if the dashboard can host the server: toggle "Run scheduler on this computer" with port field default 8981 and bind selector `This computer only (127.0.0.1)` / `Private LAN (auto-detect 192.168.x.x)`.
- Server status card (when embedded): status dot Online/Stopped, address list (one row per LAN interface IP, each with Copy button), port, version, "Rotate access token" (danger confirmation: all paired workers must re-pair), "Stop server" (confirm if workers busy).
- LAN check: parse host; if loopback/LAN/`.local` show green "Private network address"; if public/unknown show `warn_bg`/`bad_bg` warning "This address is not on a private network. Workers should only be paired over a trusted LAN or VPN." and disable Connect until a checkbox "I understand this is not a private address" is ticked. Empty invalid URL shows inline field error "Enter a full address starting with http:// or https://". Never auto-connect to public hosts.
- Connect button: disabled until valid; loading "Connecting…"; errors mapped in-place (unreachable → "No scheduler answered at this address. Check the address, that the scheduler is running, and your firewall." with Retry; 401/403 → "Pairing expired or token rejected. Pair again." with Re-pair).

**B. Pairing code modal** (opened by "Pair worker"):
- Header: "Pair a worker" 18–20 SemiBold + close 32×32 icon button; step indicator 1 Role · 2 Run command · 3 Done (13 px, current `field`, done `ok` with check).
- Step 1 role: two selectable cards (min 180 h? compact 72 each): **Compile worker** — cpu icon, "Runs compiler jobs (C/C++/Rust) from CI and queued dispatches." **Publish worker** — lock icon + `field` border when selected, "Signs and uploads release artifacts. Only pair on a machine you trust with publishing." Radio semantics, `aria_selected`; default Compile.
- Step 2: on "Create pairing code" call `client.pair(role)` → show:
  - **Pairing code panel**: `subtle` bg, `border`, radius 8, padding 16, centered code in 32/40 JetBrains Mono SemiBold tracking 0.12em, grouped `XXXX-XXXX`, with Copy code button (24 px icon + "Copy"; shows "Copied" 2 s) and expiry line "Expires in 9:41" (13 `ink3`, switches to `warn` under 2 min, then code blurs/replaces with "Code expired" + "Create new code"). Regenerate invalidates previous code (confirm if already scanned? just rotate; backend single active code).
  - Scheduler address row with Copy button + lock/fingerprint note for TLS; if `http://` show amber note "Traffic is not encrypted. Use only on a trusted private network or VPN." If `https://`, show "Certificate fingerprint SHA-256: A1:B2:…" in mono with Copy and a "Verify this matches the worker prompt" hint.
  - CLI snippet (see §3.7) with OS tabs `macOS` / `Linux` / `Windows` and Copy button; placeholders already filled with endpoint + pairing code; token never placed in argv (pair command reads env or prompt).
  - While waiting: 12 px spinner + "Waiting for the worker to connect…" + "Cancel pairing" secondary link/button; cancelled → closes and invalidates code.
- Step 3 success: `ok` icon, "**{worker name}** joined as a Compile worker", detail line `macOS 15 · arm64 · 4 slots`, actions: primary "Done" (closes, focuses new card), secondary "Dispatch a job". If pairing times out after 10 min show "Code expired — create a new code" with button.
- Closing modal (X, Esc, backdrop click if no code created; require confirmation if a code is active so users don't accidentally leave an open pairing): invalidates pending code via `cancel_pairing`, restores focus to the "Pair worker" button. Trap focus within modal (initial focus on primary/first control; Tab cycles inside; implement via `tab_group` + explicit `focus_next` cycling among modal handles).

### 3.4 Worker cards

Card: `bg` (on main `bg` use `subtle` surface like tiles; border `border`; radius 8; padding 16; gap 12; min-width 320; 2-col grid `flex_row flex_wrap gap 12` with cards `flex_1 basis(px(360.))` or `w-[calc(50%-6px)]` equivalents). Selected/focused card border `field` 1 px + focus ring. Layout top→bottom:

1. **Row 1**: 8 px status dot (token per §1.5) + name 15 SemiBold `ink` truncate + role badge right (`Compile`/`Publish` with lock).
2. **Row 2 (meta)**: OS + arch chips (`macOS 15`, `arm64`), agent `v0.5.0`, worker ID short mono `a91c` with Copy ID icon (optional). 12/16 `ink3`.
3. **Status line**: status badge text + relative heartbeat `Heartbeat 3 s ago` (`ink3`; stale `warn`; offline `bad`? offline is `ink3` text with `bad` only for error states) updated by the 1 s/2 s ticker. For offline: "Offline · last seen 14 min ago · check firewall/OLED sleep" in a 13 px `ink3`/`warn` line.
4. **Slots meter**: `Slots 2 / 4` (13 `ink2`, numbers SemiBold tabular) + 4 segments 8×6 radius 2 gap 2: busy `field`, free `none`/`muted` with 1 px border. `aria_label("2 of 4 slots busy")`. If `queued > 0`, trailing 12 `ink3` "· 1 queued".
5. **Active jobs** (when busy): up to 2 rows, each: 12 px spinner + job name/id 13 SemiBold `ink` truncate, source `owner/repo #123` 12 `ink3` truncate, elapsed `00:42` mono right; thin 3 px progress bar when `progress: Some` (rounded 2, `field` fill on `muted` track) else indeterminate shimmering 3 px bar; below, last log line 12 mono `ink2` truncate in `bg` code strip + "View log →" button (opens inspector for that job). If >2 active: "+N more active jobs" link scrolls to queue filtered by worker. When idle: single muted line "Idle — waiting for jobs" (13 `ink3`) and last job summary "Last: build #128 · 2 min ago" if available.
6. **Capabilities**: label-less wrapped chips (compilers + toolchain tag + hash prefix), e.g. `clang 17`, `rustc 1.84`, `ubuntu24-v1`, `toolchain a1b2c3d4` (hash in mono, tooltip "Full hash copied on click"). If a queued job's capability cannot be satisfied by any online worker, add a `warn` inline note on the queue (not card).
7. **Actions row** (border-top `border`, padding-top 10, gap 8, buttons 32 h 13 px secondary): `Pause new jobs` / `Resume` (drain toggle; `Drain` is clearer: "Drain" button, when draining shows `Resume`), `Revoke` (danger text `bad`; opens confirm dialog: "Revoke {name}? The worker's token stops working immediately and its running jobs are cancelled." — Cancel / Revoke worker), overflow `⋯` not needed. While offline, Drain disabled with tooltip; Revoke enabled. All buttons focusable with aria-labels incl. worker name.
8. **Revoked worker** card stays visible in a separate collapsed "Revoked / removed" list or until next refresh with `ink3` styling and no actions beyond "Dismiss"; don't silently vanish (trust feedback).

Worker sort: Busy → Online → Draining → Stale → Offline → Error; stable by name within group. Offline cards remain visible (opacity 0.85, not hidden) so users understand fleet capacity. Empty/long capability lists wrap.

### 3.5 Job queue, active job progress, logs

- **Section header**: "Job queue" 18 SemiBold + count; right: segment tabs `Active (2)` / `Queued (3)` / `Recent (12)` (or single table with status filter chips; tabs reduce noise) + secondary "Dispatch job" button. Empty tabs: `Active`: "No jobs running. The fleet is idle."; `Queued`: "Queue is empty."; `Recent`: "No finished jobs yet."
- **Table columns** (full): Status (96) · Job (flex, name 14 SemiBold + id mono 12 `ink3` second line) · Role (badge, 90) · Capabilities (mono 12 truncated, 150) · Worker (120, dot + name or `—`) · Waiting / Duration (100 right, tabular: queue wait for queued, elapsed/running time for active, total for done) · Actions (icon buttons 28×28: View log, Cancel for queued/running, Retry for failed/cancelled; tooltips + aria_labels). Row height 44; hover `subtle`; selected row `subtle` + 2 px left `field` border; focus ring. Collapsed (<820 content): two-line row like runs list; actions remain icons.
- **Statuses**: Queued (dot `ink3`, "Queued"), Running (spinner `warn`/`field`, "Running"), Succeeded (`ok`, "Succeeded"), Failed (`bad`, "Failed"), Cancelled (`ink3`, "Cancelled"), Expired (`warn`/`ink3`, "Expired — no worker matched"). Show failure reason inline in expanded/job inspector (`bad_bg` callout with exit code + last error line).
- **Inspector / log viewer**: selecting a row opens a 420 px right-side panel (full-width below when narrow): header job name + id + status + close; metadata definition grid (Role, Worker, Capabilities, Queued, Started, Ended, Exit code, Attempts, Job ID mono with Copy); actions `Cancel job` (confirm for running publish jobs: "Cancel running publish job? Partial uploads may need cleanup."), `Retry`, `Copy log`; log viewer: `bg` (or `#12110F`-like dark terminal in both themes? keep `bg` with `border` for consistency; mono 12/18), max-height 360–420, `overflow_y_scroll`, `px 12 py 10`, radius 6, header strip with line count, toggles `Wrap lines` and `Follow output` (checkbox/toggle buttons 28 h), `Copy log` and `Download…` (optional P2; needs file dialog). Empty: "No output yet."; truncated: banner "Showing the last 2,000 lines."; follow auto-scrolls only when enabled, turning follow off when the user scrolls up (if scroll handle available) or provide explicit toggle; keep scroll position when follow off. `aria_label` on log region, updates should not steal focus.
- **Active job progress on cards**: elapsed time ticks every second (ticker §2.5); progress bar only if backend reports progress, otherwise indeterminate animation + spinner; never fake percentages.

### 3.6 Dispatch form

Entry points: "Dispatch job" button in Job queue header (opens modal 520 px or inline collapsible panel above queue — modal preferred to keep queue visible after submit) and "Dispatch to this worker" in card actions menu? Keep primary entry in Job queue header; card action optional "Dispatch here" prefills worker + role.

- Fields (top to bottom, 12 px gap, labels 13 SemiBold `ink2`, 36 h controls, inline errors 12 `bad` below field):
  1. **Role** segmented control Compile / Publish (Publish adds `warn_bg` info line: "Publish jobs can release artifacts to users. They run only on Publish workers.").
  2. **Worker** select: default `Auto — best available` (shows "2 slots free across 2 Compile workers" or "No Compile worker online" below); options list online idle/busy workers matching role with slots and status dot; offline/draining workers listed disabled with reason; if selected worker goes offline while form open, inline error + Dispatch disabled.
  3. **Job name** text input (required, 1–64 chars, placeholder e.g. `linux-rust-release`), validation on blur/submit.
  4. **Target / Task** select or text (e.g. repo ref `owner/repo@main`, or preset `build` / `publish`; backend-specific — use a combobox with free text if presets unknown) + **Arguments** optional single-line text (mono, placeholder `--profile release`), never a shell string: label note "Passed as arguments, not run through a shell."
  5. Optional **Priority** toggle Normal / High (High shows warn note "High priority jumps the queue and may starve other jobs.") only if backend supports; omit otherwise.
- Footer: secondary Cancel + primary `Dispatch job` (Publish: `Dispatch publish job` with lock icon). Validation: disable submit until required fields valid; on submit spinner "Dispatching…", disable form; success closes modal, shows transient inline banner above queue "Job {id} queued for {role} worker" with "View job" button that selects the row and focuses inspector; failure keeps values, shows `bad_bg` error callout at top of form with Retry. Publish submit opens a final confirmation summary (role, worker/Auto, job name, target): "Publish jobs can publish release artifacts. Dispatch?" Confirm/Cancel.
- If backend lacks manual dispatch: hide the button; show disabled "Dispatch job" with tooltip "The connected scheduler does not accept manual jobs" (version-gated).

### 3.7 Pairing instructions, CLI snippets, onboarding

- **Setup guide / step-by-step** (shown in Fleet empty state when unconfigured; also collapsible "Setup guide" at bottom of Fleet when connected):
  1. **Start a scheduler** (or "Run scheduler on this computer" button). Code block (mono 13/20, `bg`, border, radius 6, padding 12, copy button top-right, horizontal scroll):
     - POSIX: `export FASTCI_DIST_TOKEN="<shared-secret>"` / `fastci dist-serve --port 8981 --state-file ~/.fastci/sched-state.json`
     - Windows PowerShell: `$env:FASTCI_DIST_TOKEN = "<shared-secret>"` / `fastci dist-serve --port 8981 --state-file "$env:LOCALAPPDATA\fastci\sched-state.json"`
     - Note: "Secrets go in environment variables, not flags (`--token` is visible in process lists)."
  2. **Pair a worker**: button "Pair worker" opens modal (§3.3).
  3. **Dispatch or run CI**: "Queued jobs appear above. CI uses the fleet automatically only when a matching worker is online; otherwise it compiles locally." (Reflects `docs/distributed.md`: scheduler with no workers falls back locally.)
- **Pairing snippet** in modal step 2 (per OS tabs, filled with endpoint + code):
  - macOS/Linux:
    ```sh
    export FASTCI_DIST_URL="http://192.168.1.20:8981"
    fastci dist-worker pair --code "ABCD-EFGH" --role compile
    # then start the worker (token saved by pair, not shown):
    fastci dist-worker --scheduler "$FASTCI_DIST_URL" --id "$(hostname -s)" --slots 4 --cc /usr/bin/clang
    ```
  - Windows PowerShell equivalent with `$env:FASTCI_DIST_URL` and `$env:COMPUTERNAME`.
  - Mark clearly in the review/implementation that exact subcommand names (`dist-worker pair`, role flags) must be reconciled with the backend CLI before release; if pairing exchanges the code for a long-lived token, show:
    `export FASTCI_DIST_TOKEN="<token-from-pairing>"` only if the token is not persisted; never print the token in UI/history. Use placeholders for worker-specific compiler paths and slots (`--cc`, `--slots 4`, `--toolchain-tag`).
  - "Copy all" copies the active OS tab's snippet; `Copied` feedback replaces label for 2 s.
- Provide copy buttons on every code block (`Copy` icon+label or 28×28 icon button in top-right; clipboard via `cx.write_to_clipboard(ClipboardItem::new_string(...))`) and on the pairing code/server address; no text-selection support needed in GPUI divs, so copy must always be present.
- Copywriting: "worker" (not "node/agent"), "scheduler" (the dashboard server), "pair" (not "enroll/register"), "slots" not "threads". Role labels capitalized "Compile" / "Publish" in badges, sentence case in prose ("compile worker").

### 3.8 Security warnings & copy (Fleet)

- Persistent subtle line in Fleet footer/metadata: "Workers connect directly on your private network. This dashboard only talks to the scheduler; no remote shell is opened." (Keep honest: UI reads stats/dispatches jobs.)
- LAN warning: prominent `warn_bg` banner when endpoint is not private (RFC1918 `10/8`, `172.16/12`, `192.168/16`, link-local `169.254/16`, IPv6 `fc00::/7`, `fe80::/10`, `.local`): "This address is not on a private network. Traffic may cross the internet. Use a trusted LAN or VPN." Require explicit checkbox before connecting; never suggest port-forwarding.
- Unencrypted `http://` note: amber info line in Pair modal and connection details: "Traffic is not encrypted. Use only on a trusted private network." For `https://`, show SHA-256 fingerprint with Copy and "Compare this fingerprint with the one printed by the scheduler." On mismatch, block connect with `bad` explanation.
- Token hygiene copy: pairing code is single-use, expires in 10 minutes, and is invalidated on Cancel/regenerate. After pairing, show only a masked token prefix (`fc_…a91c`), issued/last-used timestamps — never a reveal/copy token action. Revoking a worker takes effect immediately; confirmation states running jobs are cancelled.
- Publish workers: warning in role picker and on cards (lock badge); publish dispatch requires confirmation; if backend supports approvals, show "Requires approval" chip on publish jobs (P2).
- Dashboard never persists scheduler bearer tokens in plain text if avoidable: prefer `FASTCI_DASHBOARD_FLEET_TOKEN` env var or in-memory session token from pairing; if persisted, store under app config with owner-only permissions and label "Saved on this computer". Never log tokens, pairing codes, or full logs at `info`; redact `Authorization` in errors.

### 3.9 Fleet empty / error / stale states

| State | UI |
| --- | --- |
| Unconfigured | Onboarding panel (§3.7 step list) + "Connect to scheduler" / "Run scheduler here" actions; sidebar shows checklist. No worker grid. |
| Connecting | Header status "Connecting…" with spinner; cards skeleton (2 placeholder cards); cancel after 5 s to Unreachable. |
| Connected, 0 workers | Summary zeros + empty panel "No workers paired yet": body "Pair a Mac or Linux machine to offload compiles. CI falls back to local builds until a matching worker is online."; primary "Pair worker"; secondary "Setup guide". |
| Stale link (poll failing) | Keep last known cards/queue at 0.7 opacity with `warn_bg` banner: "Connection lost — showing data from 32 s ago. Retrying…" + "Retry now" + "Change address"; heartbeat ages recompute and drift to Stale/Offline. Never blank the screen on transient failure. |
| Unauthorized 401/403 | `bad_bg` banner: "Pairing expired or access was revoked." + primary "Re-pair"; stop polling until user acts. Worker cards dimmed/disabled. |
| Unreachable / scheduler down | Empty panel with address, "No scheduler answered.", steps: check scheduler is running (`fastci dist-serve`), check address/port, check firewall allows the port on the LAN. Primary "Retry", secondary "Edit address". |
| Version mismatch | `warn_bg` banner: "Scheduler v0.5.2 is newer than this dashboard (v0.5.0). Some fields may be missing." Continue best-effort; unknown fields render "—". |
| 429 / quota | `warn_bg` inline: "Scheduler is at its job limit. Retrying in 4 s." |
| No matching worker for queue | `warn_bg` banner above queue: "2 queued rustc jobs have no online matching worker." + list required capability chips. |
| All workers offline | `warn_bg` banner at top of Workers: "All workers are offline. Jobs stay queued until a worker returns; CI compiles locally." |

### 3.10 CI isolation checklist

- Fleet state, errors, polling, ticker, and dialogs live beside CI state; `Screen` enum and CI snapshot functions unchanged.
- Switching to Fleet does not abort or invalidate CI fetches; returning to CI does not refetch if data is still valid (existing epoch logic keeps this).
- Header title/actions/Refresh contextual per view; window title sync uses active view.
- Toasts for Fleet actions (copied, dispatched, revoked) appear within Fleet (top-right banner or status bar), not over CI screens.
- Unit tests: extend state tests with Fleet transitions (pairing expiry, stale heartbeat classification, queue dedupe/ordering, unauthorized stops polling, view switch preserves CI state) using a fake `FleetClient`, mirroring `state.rs` tests.

---

## 4. Accessibility & keyboard UX

GPUI exposes AccessKit on `div` (verified in gpui 0.3): `.role(Role::…)`, `.aria_label`, `.aria_description`, `.aria_selected`, `.aria_expanded`, `.aria_toggled`, `.aria_value`, `.aria_numeric_value`, `.aria_keyshortcuts`, `.aria_placeholder`; focus via `.track_focus(&handle)`, `.tab_index(i)`, `.tab_stop(bool)`, `.tab_group()`, `.focus_visible(|s| …)`. `Role` is re-exported by gpui (`use gpui::Role;` — no direct `accesskit` dependency needed). Note `aria_toggled` takes `gpui::Toggled`.

### 4.1 Tab order

Suggested order (all reachable with Tab, visible 2 px `link` ring):
1. Sidebar: view tabs → project filter (text input already focusable) → clear-filter button (when visible) → project rows (each tab stop) → account trigger → (when menu open) menu rows → copy-command chip.
2. Header: back button (detail) → primary action (Fleet) → Refresh → Theme.
3. Main: per-row interactive items in DOM order (run rows; in detail: back link, Open on GitHub, job summary rows, per-job links, method toggle, load older/retry); Fleet: worker actions, queue row/actions, inspector toggles.
4. Modals/drawers: focus trapped; Esc closes; on close return focus to opener. Use `.tab_group()` containers per region and explicit `window.focus(&handle, cx)` on open.

Implementation: `div` with `on_click` is **not** keyboard-operable by default in GPUI; every clickable row/button/link needs a `FocusHandle` (store per dynamic row in a `HashMap<ElementId, FocusHandle>` or use `tab_index(0)` + root `.on_key_down` checking focus id; simplest reliable pattern: wrap each interactive element in a small helper component `focus_button(id, handle, …)` with `.track_focus(&handle).tab_index(0).role(Role::Button)` and `.on_key_down` / action for Enter/Space). Add Enter/Space activation via `on_key_down` on the focused element (check `keystroke.key == "enter" || "space"`). Without this, keyboard users can only use the filter, which is the largest a11y gap in the current build.

### 4.2 Shortcut map (`actions!` + `KeyBinding::new`, bound in `main.rs`, handlers on root `on_action`)

| Action | Shortcut (macOS / Win-Linux) | Notes |
| --- | --- | --- |
| Refresh active view | `secondary-r` (Cmd-R / Ctrl-R) | In `FilterInput`, Ctrl/Cmd-R isn't bound so bubbles; show spinner |
| Toggle theme | `secondary-shift-t` | Don't hijack text input copy/paste; theme button tooltip shows shortcut |
| Focus project filter (CI view) | `secondary-f` and `/` (when not typing in input) | `/` only when no text input focused; select-all existing text |
| Show CI runs / Fleet | `secondary-1` / `secondary-2` | Also clickable sidebar tabs |
| Close modal / menu / clear filter | `Escape` | Chain: modal → account menu → clear filter & keep focus → blur filter. In Fleet also closes log inspector if open outside modal |
| Activate focused row/button | `Enter` / `Space` | On focused interactive element |
| Expand/collapse job or method | `Enter`/`Space` on focused summary; optional `←/→` | Chevron + `aria_expanded` |
| Back to runs | `Alt+Left` (both OSes) | Same as header back button |
| Copy focused code/snippet/pairing code | `secondary-c` when a copy-enabled block has focus; or button | Doesn't conflict with FilterInput context (`FilterInput` keybindings scoped to `FilterInput`) |
| Load older runs | `End`? no dedicated shortcut needed | Button focusable |
| Worker card / queue navigation | Optional roving arrows P2 | Enter opens inspector |

`secondary-` resolves to Cmd on macOS and Ctrl on Windows/Linux in GPUI (`Keystroke::parse_with_os`); filter bindings already use explicit `cmd-*`/`ctrl-*` in `FilterInput` context, so `secondary-*` global bindings won't steal copy/paste while typing. Keep `text_input::key_bindings()` registered; add dashboard bindings after them.

### 4.3 Screen-reader labels (AccessKit)

- Set `.role(Role::Heading)` on titles (or `Role::Label` + heading level if available), `Role::Button`/`Link`/`Tab`/`CheckBox` on controls, `Role::Dialog` on modals, `Role::Alert` on error banners (AccessKit announces live changes where supported; at minimum move focus to the error panel or heading on failure), `Role::List`/`ListItem` for projects/runs/jobs/workers/queue.
- Icon-only buttons: `aria_label` includes action + target ("Clear project filter", "Copy pairing code", "Revoke worker MacBook Pro", "Cancel job build-linux #128"). Decorative icons/SVGs get no text alternative (don't include their text in labels).
- Composite summaries: status badges `aria_label` combined run/job context ("Job build: success, 42.1 s, saved 12.5 s"); bars `aria_value` numeric or label; cache split `aria_label` with all four counts; slots meter `aria_label("2 of 4 slots busy")`; heartbeat `aria_label("Last heartbeat 3 seconds ago")`.
- Dynamic content: when a load completes or Fleet job finishes, update window title/status bar and focus the new heading or panel so screen readers announce it (GPUI `window.focus` on a `FocusHandle` attached to panel container with `aria_label`); avoid announcing every 1 s ticker update — set `aria_label` on the duration text but keep it out of live announcements; only notify on state transitions.
- Don't rely on color: icons/labels for every status, underlined links, focus rings, Publish role has lock + text.

### 4.4 Contrast (measured on current tokens)

| Pair | Ratio | Action |
| --- | --- | --- |
| `brand` on white / subtle | 2.47 / 2.26 | Job bars + cache hit use `bar_hit` (`#D1441B` 4.61 on white); never text on brand |
| `none` light #CBBFAE / dark #5A5249 | 1.81 / 2.26 | Raise to #9C8F7C (3.16) / #7A7064 (3.56) + bar container border |
| `miss` light #8C8072 | 3.86 | OK for non-text, keep |
| white on `field` #D1441B | 4.61 | Passes AA normal text, narrow; use SemiBold ≥12 px; hover selected #B83A14 → 5.75 |
| `#808080` separator | 3.95 / 4.39 | Decorative; use `ink3` token anyway |
| `link`, `ok`, `warn`, `bad`, `ink3`, `ink2` | 5.0–9.4 | Pass |

---

## 5. Motion, onboarding, copy, localization, errors

- **Motion**: keep it sparse and fast. 12 px spinner (SVG arc, `with_animation(("spinner", generation), Animation::new(700 ms).repeat(), …)`), status-dot pulse for in-progress, chevron rotation on disclosure (120–150 ms), skeleton pulse 1.2 s, copy button "Copied" 2 s swap, Fleet job row highlight on arrival (fade `ok`/`field` bg to transparent 600 ms), indeterminate progress bar. No layout-shifting hover animations; no animation on initial page load except skeleton; if reduce-motion is detectable via platform appearance omit pulses/rotation (GPUI has no global reduce-motion API; at least keep animations non-essential).
- **Onboarding**: CI first run (NoAccount/NoProjects/ChooseProject) is the onboarding; add the "3 steps" framing in ChooseProject? Only one line needed. Add sidebar hint on first launch: step 1 filter not relevant until repos load. Fleet onboarding is the 3-step panel in §3.7. Persist "setup guide collapsed" per user only via existing config dir (P2).
- **Tone & copy**: sentence case everywhere ("Load older runs", "Time saved by FastCi", "How this estimate is made"); second person sparingly ("Pick a project to see its CI runs."); buttons are verbs ("Pair worker", "Dispatch job", "Try again", "Revoke worker"); statuses are adjectives ("in progress", "No data"). Replace "Theme" with tooltip + accessible label "Switch to light/dark theme"; if keeping visible label use "Dark mode" with a toggle state (`aria_toggled`). Ellipsis as single `…`; en dash `–` for missing values; Unicode minus `−` for negatives consistently (`format_time` already uses `−`). Unit spacing: current `12.5 s`, `1 min 0 s`, `1 h 0 min`, `0 s` — keep, add non-breaking space in UI strings so units don't wrap (`12.5\u{00a0}s`). Timezone label: append local zone abbreviation or use tooltip "Local time (Europe/Rome)" so users know timestamps are local; relative times ("3 min ago") for Fleet heartbeat/poll freshness, absolute for CI runs (with relative tooltip).
- **Localization / units**: all copy is hard-coded English across `ui.rs`/`format.rs`/state errors. P2: move user-facing strings to a `copy` module (or `strings.rs`) with format helpers; dates via chrono `Local` with `%b %-d, %Y, %-I:%M %p` (works on Windows; verify `%-I`/`%-d` on Windows — chrono handles it, but test); future locales need 12/24 h and date order; durations use `s/ms/min/h` symbols unchanged across locales (SI), numbers use `commas` (dot vs comma grouping is locale-dependent — document English-only until i18n). GitHub API strings (workflow names, event names, conclusions) stay raw from API; map known conclusion labels to sentence case.
- **Error message quality**: map errors at the presentation layer with "what happened + what to do", keep raw detail available:

| Situation | Current | Improved |
| --- | --- | --- |
| `gh` missing | raw spawn error in red | "GitHub CLI (gh) isn't installed or isn't on PATH." / "Install gh 2.81+ and reopen the dashboard." + Copy `gh auth login`? No: link to cli.github.com. |
| Not logged in | raw "not logged in" | "No GitHub account is signed in to gh." + `gh auth login` + "I've signed in — Refresh". |
| Token expired (`!ok` account) | "Sign in again with gh" under login (good) | Banner when selected account unhealthy: "The token for {login} expired. Run `gh auth login` and refresh." |
| Offline / DNS | raw reqwest/gh message | "Can't reach GitHub. Check your internet connection and try again." |
| Rate limit (403/429) | raw | "GitHub rate limit reached. Try again at {time} (or run `gh auth refresh` for a higher limit)." |
| Repo removed / 404 | raw | "This repository is no longer available to {login}." + "Choose another project". |
| Logs expired / 404 | raw in job.error | "Job logs are no longer available (GitHub deletes logs after retention)." + link to job on GitHub. |
| Log parse failure | raw | "We couldn't read this job's FastCi lines. Open the log on GitHub to inspect it." |
| Fleet unreachable / unauthorized / mismatch | — | Copy per §3.9. |

Raw errors: monospace, selectable? (GPUI text not selectable) provide Copy details button.

---

## 6. Prioritized checklist

### P0 — correctness, accessibility, and Fleet foundation

- [ ] **Fonts** (`main.rs`, `theme.rs`): add Archivo + JetBrains Mono TTF/OTF assets, `cx.text_system().add_fonts(...)`, root `.font_family("Archivo")`, `mono_font() -> "JetBrains Mono"`, shared type constants.
- [ ] **Tokens/contrast** (`theme.rs`, `ui.rs`, `text_input.rs`): add `bar_hit`, `selected_hover`, `ok_bg`, `warn_bg`, `bad_bg`, `scrim`; adjust `none`; use `bar_hit` in job bars and cache hits; replace literal `0xFFFFFF`/`0x808080`/`gpui::blue()`/`0x3311ff30`; wrap split bar in `border` container.
- [ ] **Interactive focusability & tab order** (`ui.rs`, `app.rs`): helper `focus_button` with `FocusHandle` + `.track_focus().tab_index().role(Role::Button).focus_visible(...)`; apply to header buttons, project rows, account trigger/menu, run rows, back, job summaries, links, load older, method toggle; Enter/Space activation; visible 2 px `link` focus ring everywhere.
- [ ] **Keyboard shortcuts & Escape chain** (`app.rs`, `main.rs`): `actions!` + `KeyBinding::new("secondary-r", Refresh, None)`, `secondary-shift-t`, `secondary-f`, `/`, `secondary-1/2`, `Alt+Left`, Escape chain modal → menu → clear filter → blur. Conflict-check FilterInput copy/paste.
- [ ] **Scroll reset & view identity** (`ui.rs`): unique scroll container ids per CI screen/run (`main-scroll-runs`, `main-scroll-detail-{id}`) and Fleet (`fleet-scroll`); stable id within same screen on refresh; prevent detail→runs keeping old offset.
- [ ] **Filter input polish** (`ui.rs`, `text_input.rs`): focus border, search icon, clear button, `/` keycap, "N of M projects" while filtering, hide misleading "No projects." pre-load, disabled state without account.
- [ ] **Ticker** (`app.rs`): 1 s timer loop while any visible run/job or Fleet job/heartbeat needs updating; gate with `ticker_active`; stops when idle.
- [ ] **Fleet state & client** (`state.rs`/new `fleet.rs`): `View`, `FleetState`, `FleetScreen`, `FleetClient` trait + fake, epoch/backoff polling scoped to Fleet view, heartbeat status derivation (<10 s online, 10–25 s stale, >25 s offline), pairing session expiry, queue/log/dispatch state; unit tests; CI untouched.
- [ ] **Fleet shell & navigation** (`app.rs`, `ui.rs`): sidebar CI/Fleet tab switcher (status dot + shortcuts), view-specific header (title, Refresh, Pair worker), Fleet sidebar connection card/role filter/worker list, CI state preserved across switches.
- [ ] **Fleet core screens**: summary strip; worker cards (role badge, OS/arch/capability chips, status, heartbeat age, slot meter, active job progress/last log line, Drain/Revoke actions + confirm); pairing modal (role cards, code panel with expiry/copy/rotate, LAN-only check, wait/cancel/success states); queue table with status filters + inspector/log viewer (follow/wrap/copy, truncation note, empty text); dispatch modal with validation, confirmation for Publish, success/failure states; empty/unconfigured/unreachable/unauthorized/stale/no-workers panels per §3.9.
- [ ] **Security copy & guards**: LAN address detection + warning/checkbox, `http://` amber note, `https://` fingerprint display, masked tokens, single-use code semantics, env-var-not-argv CLI snippets, publish-role warnings; no token/code logging.

### P1 — completeness and polish

- [ ] **State panels** (`ui.rs`): shared `state_panel`; skeleton rows for LoadingRuns, header+skeleton hero/tiles/jobs for LoadingRun (use RunInfo from `state.runs`); error panels with stage-specific title, mapped message, primary Retry, collapsible raw detail + Copy; CTA empty states (NoAccount with copyable `gh auth login` + Refresh, NoRuns with Open Actions on GitHub, ChooseProject hint).
- [ ] **Header/window chrome**: sync `window.set_window_title`, header subtitle/crumbs, Refresh loading/disabled state + tooltip, Theme icon 36×36 with aria label + tooltip, back button in header, primary action per view.
- [ ] **Sidebar/account menu**: anchor menu above trigger (no hard-coded `bottom(54)`), `on_mouse_down_out` + Escape close, focus return, selected check, copyable `gh auth login` chip, lock icon + "Private", empty-filter message + "Clear filter", account status banner when `!ok`.
- [ ] **Runs list**: responsive collapsed layout below 760 content, right-aligned tabular Duration/Started, started + event meta, hover chevron, status dot badges, in-progress ticking duration, centered Load older with spinner + inline error retry, row/badge aria labels.
- [ ] **Detail polish**: job column header, chevron disclosure + expanded styling + full-name truncate/tooltip, saved formatting ("No data", negative neutral + tooltip), bar aria + baseline, cache legend/chip reasons/unknown callout, pipeline width fix (926 vs 920), Result pass/fail colored, row separators, pipeline header "Pipeline", code/pairing copy buttons, method as bordered disclosure panel, links hover + ↗ + focusable + copy-on-browser-failure feedback.
- [ ] **Status bar** (§2.6): context + last updated relative time + loading spinner + version/Fleet connection summary.
- [ ] **Fleet polishing**: capability-mismatch and all-offline banners, queue inspector side-by-side/stacked responsive, confirm cancel for running publish jobs, retry/cancel buttons per row, worker sort order, revoked list handling, version-mismatch banner, stale-link dimming, max log lines + "Showing last N lines", dispatch field errors and offline-worker validation, setup guide disclosure with OS tabs and Copy all.
- [ ] **Copy & dates**: map `in_progress` → "in progress", sentence case audit, unit non-breaking spaces, relative times with absolute tooltips, error-message mapping table in §5, raw-detail copy.
- [ ] **Responsive min window**: verify every screen at 1024×640 and 1280×840: runs collapse, jobs collapse, tiles wrap, pipeline horizontal scroll only, Fleet cards 1-col/below-900 and queue columns drop, modal max-height with internal scroll and 24 px viewport margins.

### P2 — delight and structure

- [ ] **Motion**: spinner via `with_animation(..., Animation::repeat())`, status dot pulse, chevron rotate 150 ms, skeleton pulse, "Copied" swap, new-job row highlight fade, reduced-motion guard where available.
- [ ] **Theme**: tri-state Auto / Light / Dark (persist `"auto"` / remove override file) or keep toggle but show current mode; tooltip explains "Following system" when auto.
- [ ] **Onboarding/persistence**: remember last view, last repo and window bounds (0600-style config file under existing config dir), optional auto-refresh CI every 60 s while window focused (pause when hidden), Fleet setup-guide collapsed state.
- [ ] **Navigation**: roving tabindex/arrow keys for project/run/job/worker lists, `FocusHandle` table for dynamic rows, focus trap utility for modals/drawers (`tab_group` + wrap), command palette (`Ctrl/Cmd+K`) if the shortcut surface grows.
- [ ] **String/i18n module**: move copy to `copy.rs` with helpers, locale-aware date/number abstraction, document English-only limitation; add string tests.
- [ ] **Icons/visual**: replace remaining Unicode glyphs with embedded 16 px SVG set, ensure `svg().text_color` tinting in both themes, verify logo contrast on dark/light, optional subtle hero texture.
- [ ] **Fleet extras**: dispatch presets/history, download log to file (rfd/native dialog), queue age sorting, worker labels editing (if backend supports), publish approvals indicator, per-worker token rotation.

---

### Quick reference: new GPUI vocabulary used in this plan

- Focus/keyboard: `track_focus(&handle)`, `tab_index(i)`, `tab_stop(bool)`, `tab_group()`, `focus_visible(|s| …)`, `with_animation(id, Animation::new(dur).repeat(), |el, delta| …)`, `on_action`, `KeyBinding::new("secondary-r", Refresh, None)`.
- A11y: `.role(gpui::Role::Button | Link | Tab | Dialog | Heading | List | ListItem | Alert)`, `.aria_label`, `.aria_description`, `.aria_selected`, `.aria_expanded`, `.aria_toggled`, `.aria_value`, `.aria_numeric_value`, `.aria_keyshortcuts`, `.aria_placeholder` (GPUI 0.3 exposes these on `div`; `Role` and `Toggled` are re-exported by `gpui`).
- Overlays/anchors: `.on_mouse_down_out`, `.occlude()`, `deferred(anchored()…)` or `.relative()` + `.absolute().bottom(relative(1.))`, `.shadow(vec![BoxShadow::new(...)])`.
- Text: `.font_family`, `.font_weight`, `.font_features(FontFeatures(Arc::new(vec![("tnum".into(), 1)])))`, `.line_clamp(n)`, `.truncate()`, `.whitespace_nowrap()`; `cx.text_system().add_fonts(vec![Cow::Borrowed(...)])`; `window.set_window_title(&str)`.
- Clipboard: `cx.write_to_clipboard(ClipboardItem::new_string(s))`.
