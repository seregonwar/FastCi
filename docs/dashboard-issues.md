# Dashboard issues and review notes

Static review of the original Python/JS dashboard (`tools/dashboard/dashboard.py`,
`app.js`, `index.html`, `style.css`, `test_dashboard.py`) and the Rust/GPUI
rewrite (`tools/dashboard/src/*.rs`). The FastCi log formats were checked against
`src/main.c:328-341` and `src/main.c:630-671`; the action workflow against
`action.yml:355-359`. This is a snapshot review of the CI-dashboard code while
the tree was being edited concurrently (around HEAD `2ba22be` plus the UI
polish that followed). Tests were reviewed statically and not executed here.
Concurrent remote-worker/Fleet work (`worker-net/`, `fleet.rs`, and the
associated `app.rs`/`main.rs`/`ui.rs` additions) is outside this review and can
shift line numbers in those three files; findings there still describe the
CI-dashboard code paths unless noted. Line numbers in `app.rs`, `main.rs` and
`ui.rs` are approximate; the named functions are authoritative.

## Original dashboard findings

| # | Severity | Finding and evidence | Impact | Status in rewrite |
| --- | --- | --- | --- | --- |
| 1 | High | **Blank token falls back to the active GitHub account.** `dashboard.py:142-143` returns `token_for()`'s stripped output without checking for empty; `gh()` uses `if token:` (`dashboard.py:112-117`) and all API callers pass that value (`152,164,194`). | If `gh auth token` exits 0 with blank output, `GH_TOKEN` is not set and `gh` falls back to the active stored account. A request for account A can display account B's private repositories, runs and logs. | **Fixed.** `gh.rs:346-366` rejects empty/whitespace tokens with `GhError::Auth`; test `empty_token_is_an_error_not_a_fallback`. |
| 2 | High | **One malformed `FastCi [...]` line fails the whole run request.** `dashboard.py:34-36` accepts any `[\d.]+` for wall/saved, then `dashboard.py:87-93` calls unguarded `float()`/`int()`. A value such as `wall=1.2.3ms` raises `ValueError`, which escapes `parse_log`/`job_data`/`pool.map` and is caught by `Handler` as a client error (`dashboard.py:243-248`), producing HTTP 400 for `/api/run`. Very long digit strings can also raise in Python's int conversion. | One bad line (or legacy/corrupt log line) hides every other job and FastCi number in that run. | **Fixed.** `log_parser.rs:42-51,158-177,183-204` validates each line individually and skips only the malformed one; tests `malformed_run_lines_are_ignored_without_losing_good_lines`, `huge_seconds_are_rejected`. |
| 3 | High | **Malformed or incomplete `gh` JSON crashes the handler or is misreported as a 400.** `dashboard.py:130-139,146-165,172-173,193-200` index upstream keys without validation. A JSON decode error is a `ValueError` and is returned as HTTP 400 with raw decoder text (`dashboard.py:243-248`); missing/wrong-typed fields raise `KeyError`/`TypeError`/`AttributeError`, which are not caught and terminate the request thread without an HTTP response. | A schema change, empty output or malformed API response turns into a dropped connection/"server not running" message or an unexplained 400 instead of a clear upstream error. | **Fixed.** `gh.rs:245-320,369-514` maps JSON/schema failures to `GhError::Protocol`; tests `accounts_are_parsed_and_old_gh_is_detected`, `repos_slurp_all_pages_and_deduplicate`, `runs_parsing_and_pagination_flag`, `run_detail_parses_jobs_logs_errors_and_retries_escape_sequences`. Remaining validation gaps are noted below. |
| 4 | Medium | **Permissive `fastci stats --json` parsing.** `dashboard.py:43-53`: `int()` accepts booleans, numeric strings, and truncates integral floats; negative counts are accepted; `str(raw["cache_dir"])` accepts numbers, booleans, `None` and lists; `int()` on reason counts has the same issues. Only the two float fields get a finiteness check. | Corrupted or hostile stats are silently accepted, producing wrong counts, negative split bars/legends and nonsense cache keys instead of discarding the snapshot. | **Fixed.** `log_parser.rs:55-89` requires typed strings/u64/f64, non-negative counts/reasons, finite seconds and a numeric bound; tests `malformed_stats_values_are_rejected`, `parse_stats_accepts_extra_fields_and_reasons`, `huge_seconds_are_rejected`. |
| 5 | Medium | **Overflow/non-finite numbers can leak invalid JSON to the browser.** `dashboard.py:79-80,91-103,253-254` can overflow/NaN from finite-looking inputs (for example `estimated_saved_s` near `1e308`); long digit strings in a pipeline line can make `float()` return infinity. `json.dumps()` allows `Infinity`/`NaN` by default, and `app.js:23` then fails `res.json()`. | One extreme value breaks the whole run detail response as invalid JSON. | **Fixed.** `log_parser.rs:20,42-51,122-140,217-222` bounds times, checks finite deltas and total, and rejects non-finite results; tests `huge_seconds_are_rejected`, `unknown_is_not_a_number`, `saved_total_excludes_unknown_and_includes_zero`. |
| 6 | Medium | **Unbounded parsed-log cache.** `_parsed` (`dashboard.py:168-190`) retains every parsed log for every account/repo/job viewed for the lifetime of the process; nested lists/dicts are shared into responses. | Long-running sessions grow memory without limit; stale/partial successful logs are never retried. | **Partially fixed.** `gh.rs:323-340,545-592` adds a `Mutex<HashMap>` and capacity (4096), with tests `cache_is_separate_per_account_and_bounded`, `parsed_logs_are_cached_but_failures_are_retried`; however the cache is cleared wholesale when full (`gh.rs:572-574`) and successful partial/empty logs are still kept forever. |
| 7 | Medium | **Unsynchronized cache check-then-fetch race.** `dashboard.py:177-189` checks `_parsed`, fetches the log outside any lock, then inserts into a global dict from HTTP threads and an 8-thread pool. | Concurrent requests for the same job can duplicate expensive `gh` log downloads. (CPython's GIL prevents dict corruption, but not this check/act race.) | **Partially fixed.** `gh.rs:550-575` protects individual get/insert operations with a `Mutex`, but the fetch at `gh.rs:562-568` happens outside the lock, so duplicate concurrent log fetches remain; no single-flight mechanism or concurrency test. |
| 8 | Medium | **"Load older runs" duplicates rows and has no page bound.** `app.js:158,173-184` appends page results without deduplicating run IDs; new runs shifting between page requests repeat rows (and can skip others). The client increments page numbers without a cap while the server accepts only 1..9999 (`dashboard.py:209`), so page 10000 returns 400. | Duplicate/incorrect run lists and a broken load-more button after the server rejects the page. | **Partially fixed.** `state.rs:381-430` deduplicates by run ID and caps `runs_more` at page 9999; test `runs_loading_more_dedupes_and_recovers_from_errors`. Offset pagination can still miss runs shifted across a page boundary, and the new stuck-loading bug below was introduced. |
| 9 | Medium | **Malformed URL hash throws and breaks filtering.** `app.js:63-67` calls `decodeURIComponent` without handling `URIError`. `render()` catches it inside its `try` (`app.js:85,125`) and shows a generic error, but `$('filter').oninput` calls `route()` at `app.js:317` outside `try`, so typing then throws uncaught; the bad hash persists. `href()` (`app.js:68`) also does not encode components. | A mistyped/deep-linked `%` sequence leaves the dashboard on an error screen and makes the filter input throw on every input event. | **Fixed by redesign / N/A.** Native UI has no URL hash routing or route decoder; `href` construction is gone. Deep-link/history support is lost (see follow-ups). |
| 10 | Medium | **Invalid timestamps render garbage instead of a fallback.** `app.js:30-40,44-45` formats `Invalid Date` / `NaN` as `NaN min NaN s` (or `Infinity h NaN min`); `date()` shows "Invalid Date"; `span()` can treat `null`/missing timestamps as epoch (`new Date(null)`); job duration (`app.js:281`) trusts `j.completed` truthiness. | Missing or malformed GitHub timestamps produce misleading durations/dates in list and detail views instead of a neutral placeholder. | **Fixed.** `format.rs:8-37,58-121` validates RFC 3339, checks finite values, clamps negative spans and returns `–`; tests `time_formatting_matches_the_web_dashboard`, `timestamps_parse_and_bad_ones_do_not_panic`, `run_and_job_durations_use_fallbacks`. |
| 11 | Medium | **Skipped jobs are described as having no FastCi data.** `job_data()` returns early for skipped jobs (`dashboard.py:172-175`) without a `uses_fastci` field; `app.js:263-267` falls into `!j.uses_fastci` and renders "No FastCi data in this job." | Skipped jobs are mislabeled as unsupported/missing data rather than intentionally skipped. | **Fixed.** `model.rs:165-171` adds `is_skipped()`, `ui.rs:1623` renders "This job was skipped.", `format.rs:110-113` shows `–` duration; parser test `run_detail_parses_jobs_logs_errors_and_retries_escape_sequences` verifies skipped jobs do not request logs; `run_and_job_durations_use_fallbacks` covers duration. No UI rendering test. |
| 12 | Low | **Old-`gh` detection is case-sensitive.** `dashboard.py:132-135` looks only for lowercase `"unknown flag"`; a mixed-case message is shown raw instead of the "update gh" hint. | Older/mixed-case `gh` installations get a cryptic error. | **Fixed.** `gh.rs:370-376` lowercases the message; test `accounts_are_parsed_and_old_gh_is_detected` includes `Unknown Flag`. |
| 13 | Low | **Out-of-range `--port` crashes and the server is not closed cleanly.** `dashboard.py:275-287` passes any integer port to `Server`; `bind()` can raise `OverflowError` (for example >65535), which is not caught by `except OSError`. Ctrl+C leaves without `server_close()`. | Bad CLI input produces a Python traceback instead of the helpful port error; socket cleanup relies on process exit. | **N/A by redesign.** Native desktop app has no dashboard HTTP port/server; its CLI no longer takes `--port` (it now also has the separate `worker` subcommand). |
| 14 | Medium | **Unbounded request concurrency and no server-side cancellation.** `ThreadingHTTPServer` (`dashboard.py:270-272`) spawns unlimited threads, and each `/api/run` creates a new 8-thread pool (`dashboard.py:195-200`). Browser `AbortController` (`app.js:76-77`) only cancels the HTTP fetch; server work and `gh` subprocesses continue. | Rapid refresh/navigation or a local caller can accumulate threads and `gh` processes and hold resources after the page moved on. | **Partially fixed / open.** `app.rs:381-590` uses epochs to discard stale results, and `refresh()` now refuses re-entry while loading (`app.rs:200-205`) with the header refresh button disabled (`render_main` in `ui.rs`). Other navigation actions still spawn detached, non-cancelable tasks; `gh.rs:507-543` creates up to 8 scoped OS threads per `run_detail`; `gh.rs:92-193` spawns two reader threads per `gh` call. No cancellation or concurrency cap. |
| 15 | Low | **Frontend assumes every response is JSON.** `app.js:15-25` calls `res.json()` outside its `try`; a non-JSON/truncated error response surfaces a raw `SyntaxError`, and a dropped connection (such as finding 3) is reported as "The dashboard server is not running." | Misleading errors when the server is alive but returned an unexpected response or its handler crashed. | **Fixed by architecture / N/A.** Native code uses typed `Result<T, GhError>` and string errors in state (`state.rs:489-498`); there is no HTTP JSON parsing. |
| 16 | Low | **Blocked `localStorage` can abort the entire page.** `app.js:329-335` reads `localStorage` without `try/catch` before `render()` at `app.js:338`; a `SecurityError` in privacy/sandboxed contexts prevents the dashboard from rendering at all, and theme writes can throw on click. | Blank/broken dashboard in environments where storage access is denied. | **Fixed.** `theme.rs:153-169` tolerates read/write I/O errors and falls back to OS appearance; tests only cover parsing/palette (`theme_names_round_trip`, `palettes_have_distinct_light_and_dark_surfaces`). |
| 17 | Low | **Unvalidated/unencoded link targets.** `app.js:59` assigns API-provided `html_url` directly to anchor `href` (`155-159,241,278`); `href()` at `app.js:68,150` does not encode components. | Malformed or compromised API data could create broken or dangerous links (`javascript:` is the main threat; CSP mitigates script execution but should not be the only defense). | **Fixed for opened links.** `format.rs:176-200` permits only `https://github.com/...` without control/whitespace and opens externally; test `url_validation_rejects_non_github_and_control_characters`. Native routing removes constructed hrefs. Rejected link clicks fail silently (minor UX). |
| 18 | Low | **Local page makes third-party Google Fonts requests.** `index.html:8` and CSP `dashboard.py:27-29` allow `fonts.googleapis.com`/`fonts.gstatic.com`; `docs/dashboard.md` frames the app as local. | Network/IP leak to Google, broken/fallback typography offline, extra CSP/network surface. | **Fixed/eliminated.** Native UI embeds the logo (`ui.rs:30` in the reviewed snapshot) and uses platform fonts (`ui.rs:32-45`); no external requests. |
| 19 | Low | **Original test suite misses most failure paths.** There are no tests for malformed pipeline lines, malformed/missing `gh` JSON, `accounts`/`runs`/`run` HTTP paths, URL-hash errors, or any JS (`app.js`) behavior; `test_dashboard.py` only covers a handful of parser/HTTP happy/error paths. | Regressions in the most failure-prone paths (parser errors, upstream schema, UI formatting) are not caught. | **Partially addressed.** Rust adds extensive parser/format/gh/state tests (`log_parser.rs`, `format.rs`, `gh.rs`, `state.rs`), but UI, `text_input`, theme I/O, CLI and concurrency/race paths remain untested (see below). |
| 20 | Low | **Ambient GitHub environment is only partly scrubbed.** `dashboard.py:112-117` removes `GH_TOKEN`, `GITHUB_TOKEN`, `GH_HOST`, and `GH_DEBUG`, but leaves `GH_ENTERPRISE_TOKEN` (and other `GH_*` knobs). | Low risk for github.com-only use, but violates the stated isolation guarantee that only the selected account's token reaches `gh`. | **Fixed/hardened.** `gh.rs:100-104` also removes `GH_ENTERPRISE_TOKEN`; token is only added for API calls via `GH_TOKEN` (`gh.rs:107-109`). |

## Rust rewrite review

Ordered by impact. Line references are to the current working-tree snapshot at
the time of this review.

1. **Medium — Opening a run while "Load older runs" is in flight can permanently
   wedge the runs list.** `state.rs:381-430` sets `runs_loading_more = true` when
   the request starts, but `apply_more_runs` returns `false` on an epoch mismatch
   (`state.rs:404-410`) before clearing it at `state.rs:411`. `open_run`
   (`state.rs:432-445`) increments the epoch without resetting the flag, and
   `back_to_runs` (`state.rs:497-516`) sees the already-loaded run list and does
   not reload it. The runs list (`render_runs` in `ui.rs`) then renders a
   disabled "Loading older runs…" button forever if `runs_more` was true;
   `begin_more_runs` will never return again. **Fix:** clear `runs_loading_more`/`runs_more_error` when leaving the
   runs screen (in `open_run`, or when scope changes), or arrange for stale
   `apply_more_runs` results for the same scope to clear the flag. Add a state
   test covering open-during-load-more then back.

2. **Medium — `CommandGhRunner` timeout does not bound pipe cleanup or child
   termination.** `gh.rs:125-181` starts reader threads that call `read_to_end`,
   then on timeout calls `child.kill()`/`child.wait()` (ignoring kill errors) and
   returns `Timeout` at `gh.rs:177-179` before joining the readers; on the normal
   path it joins both readers unconditionally (`gh.rs:180-181`). If `gh` spawns a
   helper that inherits stdout/stderr, a reader thread can stay blocked after
   timeout, and a normal child exit can hang the join past the 90-second
   deadline; if `kill()` fails, `wait()` can also block indefinitely. The test
   at `gh.rs:1220-1240` now invokes `ping`/`sleep` directly rather than through a
   child shell, so it does not cover inherited-pipe helpers. **Fix:** use a
   process-tree kill (Windows Job Object / Unix process group), bound
   `wait`/join with a deadline/channel, close/stop pipe readers on timeout, and
   test that no helper process/thread survives.

3. **Medium — Parsed-log cache eviction thrashes and concurrent misses still
   duplicate fetches.** `gh.rs:545-592`: capacity is enforced by
   `if cache.len() >= self.cache_capacity { cache.clear(); }`
   (`gh.rs:572-574`), so once 4096 entries exist every new log wipes all cached
   logs. The lookup (`gh.rs:551-558`) and insert (`gh.rs:571-575`) are separated
   by the network call, so parallel jobs/requests can fetch and parse the same
   log multiple times. Successful empty/partial logs are also cached
   permanently. **Fix:** evict one/LRU entry instead of `clear()`, add per-key
   in-flight deduplication (or process job batches with a shared cache once),
   and consider TTL/revalidation or not caching empty parses. The capacity test
   (`gh.rs:1147-1184`) only checks account separation with capacity 1.

4. **Medium — Background GitHub work is unbounded and cannot be cancelled.**
   Refresh is now guarded against re-entry while loading (`app.rs:200-205`,
   with a disabled header button in `render_main` in `ui.rs`), but account/repo/run
   navigation and load-more still spawn detached GPUI tasks
   (`app.rs:381-590`); each `run_detail` starts up to 8 scoped OS threads
   (`gh.rs:507-543`); each `gh` invocation starts two more reader threads
   (`gh.rs:92-193`). Epoch checks discard stale results but do not stop running
   `gh` processes, queued log requests, or threads. Rapidly switching
   repositories/accounts while loads are in flight can pile up subprocesses and
   readers. **Fix:** pass a cancellation token/generation into the client, kill
   child process trees on cancel/navigation, use a bounded worker pool or
   single-flight coalescing, and cap concurrent run-detail/log operations.

5. **Low/Medium — Saved theme is not applied to the native window appearance on
   startup.** `main.rs:320-345` loads `theme_override` and uses it for the
   custom palette, but `cx.set_window_appearance(...)` is only called when the
   user toggles the theme (`app.rs:643-653`). On a light OS with saved dark
   theme (or vice versa), the content is dark/light while the native
   titlebar/window appearance remains the OS setting until the first toggle.
   **Fix:** apply the effective appearance once the window exists (or use a
   window option if available) before showing content; test the initial
   appearance path if GPUI test support exposes it.

6. **Medium — Controls gained ARIA roles/labels and global shortcuts, but still
   cannot be focused or activated from the keyboard.** `ui.rs` now sets
   `Role::Button`/`Role::Link`/`aria_label`/`aria_expanded`/`aria_selected`
   (for example `ui.rs:293-309,449-451,483-505,550-600,986-1003,1079-1094,1536-1550`)
   and `app.rs:655-716` adds Esc, Ctrl/Cmd+R/F/T, F5 and `/` shortcuts. However
   every interactive control remains a `<div>` with mouse `on_click` (for
   example `ui.rs:258-260,304-310,501-505,573-579,593-599,907,996,1086,1544,1985,2478,2510,2535,2571,2696`)
   and there is no focus handle, tab order, Enter/Space handling or `.focusable()`/`.tab_index`
   anywhere on those controls; even the filter input is focused only by mouse
   (`ui.rs:116-125`) or the global shortcut. Keyboard-only users still cannot
   tab to Refresh/Theme/repos/runs/jobs/links and activate them. **Fix:** use
   focusable GPUI elements/actions with Tab order and Enter/Space activation,
   keep the ARIA metadata, and add keyboard interaction tests.

7. **Low — Account menu does not close on all outside clicks.** It closes on
   filter-box and main-body mouse-down (`ui.rs:124-133,1073-1077`), and on some
   actions, but clicking the brand, header blank space or theme button
   (`render_sidebar`/`render_main` in `ui.rs`; `app.rs:643-653`) leaves it open. The original
   document-level click handler closed `#accounts` whenever the click was
   outside it. **Fix:** centralize outside-click handling at the root/layer or
   close the menu in every header action; test interactions while it is open.

8. **Low/Medium — Filter input can paint outside its box and assumes valid
   UTF-16 ranges.** `text_input.rs:552-691` shapes and paints the full text with
   no clip/horizontal scroll offset, and the filter box (`ui.rs:99-127`) has no
   overflow clipping or scroll; long filter text/caret overflows the sidebar
   search box instead of scrolling like `<input>`. `range_from_utf16`
   (`text_input.rs:319-321`) does not normalize reversed ranges; reversed ranges
   can panic in `text_for_range` (`text_input.rs:340-351`) or `copy`/`cut`
   (`text_input.rs:226-241`) and corrupt replacement text in
   `replace_text_in_range`/`replace_and_mark_text_in_range`
   (`text_input.rs:397-462`). Mouse offsets (`text_input.rs:240-255`) are not
   clamped to current content length either. Also pasting CRLF turns each
   character into a space (double spaces; `text_input.rs:221,404,432`).
   **Fix:** clip/scroll the line to keep the caret visible, normalize/clamp all
   UTF-16 and mouse ranges, and add Unicode/IME/mouse tests.

9. **Low — Upstream parsing still leaves two validation gaps.**
   `accounts()` (`gh.rs:369-408`, login check at `gh.rs:395-398`) only tests
   `login.is_empty()` rather than `validate_account`; `repos()`
   (`gh.rs:433-441`) accepts any `full_name` string without `validate_repo`.
   A malformed `gh` fixture/API response can therefore populate a selectable
   account/repo that later fails with `invalid account`/`invalid repo` in
   `token_for`/`runs`, or produces broken generated links. **Fix:** validate/
   normalize logins and full names during parsing (or skip invalid entries with
   a diagnostic) and add tests.

10. **Low — Job pagination does not deduplicate jobs.** `gh.rs:486-501`
    appends every job from every page without checking `job.id`; a pagination
    shift (jobs added/completed while pages are fetched) can duplicate rows and
    duplicate per-job work. Runs are deduplicated by ID in `state.rs`, jobs are
    not. **Fix:** dedupe raw jobs by ID before `fetch_jobs`, similar to runs.

11. **Low — Theme config file I/O is unbounded/non-atomic.** `theme.rs:117-170`
    reads the whole config file with no size cap and overwrites it with a
    direct `fs::write`; a huge/corrupt file or interrupted write falls back to
    OS theme. **Fix:** cap read size, write a temporary file and rename, and add
    path/I/O-error tests (`theme.rs:175-196` currently tests only parsing/palette).

12. **Test coverage note.** Parser, formatting, GitHub client and pure state
    transitions have good unit coverage, but `app.rs:729-904` has only three
    GPUI tests plus one type-construction test using a single mock; there are no
    tests for `ui.rs`, `text_input.rs`, theme persistence, CLI parsing
    (`main.rs`), the stuck-load-more race in item 1, cancellation/pipe cleanup
    in item 2, or keyboard accessibility. The test named
    `stale_responses_are_discarded` (`app.rs:880-892`) calls `refresh()` twice
    synchronously, but the new `is_loading()` guard (`app.rs:200-204`) makes
    the second call return immediately, so the test no longer creates a stale
    epoch. **Fix:** add targeted tests alongside the fixes above, including a
    deterministic state test for item 1, a render/interaction test for the UI,
    and a timeout test that checks for surviving child processes/threads.

## Remaining limitations / follow-ups

- **Integration is incomplete.** The new Rust crate (`tools/dashboard/Cargo.toml`)
  is not wired into the CMake/release build or CI: `.github/workflows/ci.yml:173-174`
  still runs only the Python dashboard tests. `docs/dashboard.md:5-8` and
  `README.md:404` still instruct users to run `python tools/dashboard/dashboard.py`,
  and `docs/github-actions.md:18` still describes the Python dashboard workflow.
  Update docs/README/CI, add cross-platform `cargo test` jobs (including GPUI
  tests), and decide whether the Python implementation/`test_dashboard.py` stays
  as a legacy tool or is removed. The newly added Fleet/worker code also needs
  its own build, tests, docs and security review before shipping.
- **Remote-worker security is not covered by the original design or this native
  rewrite.** If the HTTP/dashboard concept is reused for the planned secure
  remote worker, do not reuse the original unauthenticated local-server model:
  require authenticated/authorized RPC (mTLS or strong bearer tokens), TLS,
  loopback-default binding, explicit caller→account authorization, constant-time
  token checks, no GitHub tokens in worker payloads/logs/errors, bounded request
  and log sizes, request timeouts, process-tree termination and worker sandboxing,
  rate/concurrency limits, and audit logging. Reuse `gh.rs`'s argument validation
  (`validate_account`/`validate_repo`) and escape-sequence retry, but map every
  upstream/schema failure to a typed error and redact `gh` stderr before exposing
  it. The concurrently added `tools/dashboard/worker-net/`, `fleet.rs` and Fleet
  UI/server code are outside this reviewed snapshot and need their own security
  audit (pairing/Noise identity, pin verification, registration authorization,
  command allowlist, sandboxing, path traversal, replay/DoS limits, secret
  storage and logging).
- **Capability regressions vs. the original browser dashboard:** no URL/hash
  routing, deep links, browser back/forward history, shareable run links, or
  mobile/narrow responsive layout (`main.rs` window options enforce a 1024×640
  minimum and fixed table columns); only the selected theme is persisted, not
  account/repo/run selection; there is no headless/browser-facing equivalent.
  The new CI UI does add a status bar, live run/job ticking (`app.rs:152-199`
  in the reviewed snapshot), contextual error retry/copy actions, keyboard
  shortcuts, and ARIA metadata.
- **UX/hardening follow-ups:** rejected link clicks still fail silently
  (`link_button`/`link` in `ui.rs` ignore `open_url`'s boolean); long pipeline
  names are truncated with no visual tooltip (`render_pipelines` in `ui.rs`); the filter input and
  account-menu items still need the clipping/focus work noted above; and
  `app.refresh()` intentionally ignores refresh requests while any load is in
  progress, so a request stuck for up to the 90-second `gh` timeout cannot be
  manually retried/cancelled from the UI.
- **Hardening/scale follow-ups:** cap memory/stream output from `gh`
  (`read_to_end` in `gh.rs:133-141` is unbounded; job logs can be large), bound
  background task queues, make cache eviction LRU/single-flight, validate all
  upstream fields, dedupe jobs, and fuzz the parser/JSON decoders. The parser
  still deliberately ignores ANSI-colored lines (`log_parser.rs:22-40,188-204`)
  and hard-caps durations at `1e15` seconds; document/test that contract against
  future `src/main.c` format changes.
- **Docs/action snippet mismatch:** the `SETUP` constant in `ui.rs` still shows two explicit
  `fastci stats --json` steps (before and after), while `action.yml:355-359`
  already records the pre-build snapshot and `docs/dashboard.md:47` says later
  action versions only need the trailing snapshot. Reconcile the snippet/version
  guidance so users do not add redundant steps or omit the final snapshot.
- **Testing follow-ups:** add UI/rendering snapshot or interaction tests,
  `text_input` Unicode/IME tests, theme I/O-error tests, CLI tests, real-`gh`
  integration/schema fixtures, and tests for all race/cancellation paths; verify
  the rewrite on Linux/macOS/Windows rather than relying only on Windows-built
  targets.
