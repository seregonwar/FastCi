//! Formatting and status helpers shared by the UI and its tests.

use chrono::{DateTime, FixedOffset, Local, Utc};

use crate::model::RunInfo;

/// Formats seconds the same way the original dashboard did.
pub fn format_time(seconds: f64) -> String {
    if !seconds.is_finite() {
        return "–".to_owned();
    }
    if seconds < 0.0 {
        return format!("\u{2212}{}", format_time(-seconds));
    }
    if seconds == 0.0 {
        return "0 s".to_owned();
    }
    if seconds < 0.9995 {
        let millis = seconds * 1000.0;
        return if seconds < 0.01 {
            format!("{millis:.1} ms")
        } else {
            format!("{millis:.0} ms")
        };
    }
    if seconds < 59.95 {
        return format!("{seconds:.1} s");
    }
    let total = seconds.round() as u64;
    let hours = total / 3600;
    let minutes = (total / 60) % 60;
    if hours > 0 {
        format!("{hours} h {minutes} min")
    } else {
        format!("{minutes} min {} s", total % 60)
    }
}

/// `1,234` style grouping used for counts.
pub fn commas(value: u64) -> String {
    let digits = value.to_string();
    let mut out = String::with_capacity(digits.len() + digits.len() / 3);
    for (index, ch) in digits.chars().enumerate() {
        if index > 0 && (digits.len() - index) % 3 == 0 {
            out.push(',');
        }
        out.push(ch);
    }
    out
}

/// `1 job` / `2 jobs`, with comma-grouped numbers.
pub fn count(n: u64, one: &str) -> String {
    let many = format!("{one}s");
    format!(
        "{} {}",
        commas(n),
        if n == 1 { one.to_owned() } else { many }
    )
}

pub fn parse_timestamp(text: &str) -> Option<DateTime<FixedOffset>> {
    DateTime::parse_from_rfc3339(text.trim()).ok()
}

/// Medium date + short time in the local timezone. Falls back to an en dash for
/// invalid timestamps instead of showing "Invalid Date".
pub fn format_date(iso: &str) -> String {
    match parse_timestamp(iso) {
        Some(dt) => dt
            .with_timezone(&Local)
            .format("%b %-d, %Y, %-I:%M %p")
            .to_string(),
        None => "–".to_owned(),
    }
}

fn seconds_between(start: DateTime<FixedOffset>, end: DateTime<FixedOffset>) -> f64 {
    let millis = (end - start).num_milliseconds();
    if millis <= 0 {
        0.0
    } else {
        millis as f64 / 1000.0
    }
}

/// Duration between two timestamps, clamped at zero. `None` if either is bad.
pub fn span_seconds(from: &str, to: &str) -> Option<f64> {
    let start = parse_timestamp(from)?;
    let end = parse_timestamp(to)?;
    Some(seconds_between(start, end))
}

/// Wall-clock duration of a run. Completed runs stop at `updated`; active runs
/// stop at `now`.
pub fn run_duration(run: &RunInfo, now: DateTime<Utc>) -> String {
    let Some(start) = parse_timestamp(&run.started) else {
        return "–".to_owned();
    };
    let end_millis = if run.status == "completed" {
        match parse_timestamp(&run.updated) {
            Some(end) => end.timestamp_millis(),
            None => return "–".to_owned(),
        }
    } else {
        now.timestamp_millis()
    };
    let millis = end_millis.saturating_sub(start.timestamp_millis()).max(0);
    format_time(millis as f64 / 1000.0)
}

/// Duration of one job, shown as an en dash while it is not finished or was
/// skipped.
pub fn job_duration(job: &crate::model::Job) -> String {
    if !job.is_completed() || job.is_skipped() {
        return "–".to_owned();
    }
    match (job.started.as_deref(), job.completed.as_deref()) {
        (Some(start), Some(end)) => match span_seconds(start, end) {
            Some(seconds) => format_time(seconds),
            None => "–".to_owned(),
        },
        _ => "–".to_owned(),
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum StatusKind {
    Ok,
    Bad,
    Run,
    Off,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct StatusInfo {
    pub kind: StatusKind,
    pub icon: &'static str,
    pub label: String,
}

/// Status/conclusion badge text and colour class.
pub fn status_info(status: &str, conclusion: Option<&str>) -> StatusInfo {
    let done = status == "completed";
    let state = if done {
        conclusion.unwrap_or("unknown")
    } else {
        status
    };
    let (kind, icon) = if !done {
        (StatusKind::Run, "●")
    } else {
        match state {
            "success" => (StatusKind::Ok, "✓"),
            "failure" | "timed_out" | "startup_failure" => (StatusKind::Bad, "✕"),
            _ => (StatusKind::Off, "–"),
        }
    };
    StatusInfo {
        kind,
        icon,
        label: state.replace('_', " "),
    }
}

pub fn event_label(event: &str) -> String {
    event.replace('_', " ")
}

/// Rounded percentage of cacheable calls that were hits.
pub fn cache_hit_percent(hits: u64, cacheable: u64) -> Option<u64> {
    if cacheable == 0 {
        return None;
    }
    let hits = hits as u128;
    let cacheable = cacheable as u128;
    Some(((hits * 100 + cacheable / 2) / cacheable) as u64)
}

/// Only links to github.com are ever passed to the operating system.
pub fn is_safe_github_url(url: &str) -> bool {
    let Some(rest) = url.strip_prefix("https://github.com/") else {
        return false;
    };
    if rest.is_empty() || rest.starts_with('/') {
        return false;
    }
    !url.chars().any(|c| c.is_control() || c.is_whitespace())
}

/// Opens a validated GitHub link in the default browser. Failures are logged,
/// not fatal.
pub fn open_url(url: &str) -> bool {
    if !is_safe_github_url(url) {
        return false;
    }
    match open::that_detached(url) {
        Ok(()) => true,
        Err(error) => {
            eprintln!("fastci-dashboard: could not open {url}: {error}");
            false
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::model::Job;

    #[test]
    fn time_formatting_matches_the_web_dashboard() {
        assert_eq!(format_time(0.0), "0 s");
        assert_eq!(format_time(-0.0), "0 s");
        assert_eq!(format_time(-1.5), "\u{2212}1.5 s");
        assert_eq!(format_time(0.0004), "0.4 ms");
        assert_eq!(format_time(0.0005), "0.5 ms");
        assert_eq!(format_time(0.001), "1.0 ms");
        assert_eq!(format_time(0.009), "9.0 ms");
        assert_eq!(format_time(0.01), "10 ms");
        assert_eq!(format_time(0.9994), "999 ms");
        assert_eq!(format_time(0.9995), "1.0 s");
        assert_eq!(format_time(1.0), "1.0 s");
        assert_eq!(format_time(59.94), "59.9 s");
        assert_eq!(format_time(59.95), "1 min 0 s");
        assert_eq!(format_time(60.0), "1 min 0 s");
        assert_eq!(format_time(61.5), "1 min 2 s");
        assert_eq!(format_time(3600.0), "1 h 0 min");
        assert_eq!(format_time(3661.0), "1 h 1 min");
        assert_eq!(format_time(f64::NAN), "–");
        assert_eq!(format_time(f64::INFINITY), "–");
    }

    #[test]
    fn numbers_and_plurals() {
        assert_eq!(commas(0), "0");
        assert_eq!(commas(999), "999");
        assert_eq!(commas(1000), "1,000");
        assert_eq!(commas(1_234_567), "1,234,567");
        assert_eq!(count(0, "job"), "0 jobs");
        assert_eq!(count(1, "job"), "1 job");
        assert_eq!(count(2, "job"), "2 jobs");
        assert_eq!(count(1234, "cacheable call"), "1,234 cacheable calls");
    }

    #[test]
    fn cache_hit_percentage_rounds() {
        assert_eq!(cache_hit_percent(0, 0), None);
        assert_eq!(cache_hit_percent(0, 5), Some(0));
        assert_eq!(cache_hit_percent(1, 2), Some(50));
        assert_eq!(cache_hit_percent(1, 3), Some(33));
        assert_eq!(cache_hit_percent(2, 3), Some(67));
        assert_eq!(cache_hit_percent(5, 5), Some(100));
        assert_eq!(cache_hit_percent(1, 200), Some(1));
    }

    #[test]
    fn status_kinds_and_labels() {
        let ok = status_info("completed", Some("success"));
        assert_eq!(
            (ok.kind, ok.icon, ok.label.as_str()),
            (StatusKind::Ok, "✓", "success")
        );
        let bad = status_info("completed", Some("timed_out"));
        assert_eq!(
            (bad.kind, bad.icon, bad.label.as_str()),
            (StatusKind::Bad, "✕", "timed out")
        );
        let cancelled = status_info("completed", Some("cancelled"));
        assert_eq!(
            (cancelled.kind, cancelled.label.as_str()),
            (StatusKind::Off, "cancelled")
        );
        let running = status_info("in_progress", None);
        assert_eq!(
            (running.kind, running.icon, running.label.as_str()),
            (StatusKind::Run, "●", "in progress")
        );
        let unknown = status_info("completed", None);
        assert_eq!(
            (unknown.kind, unknown.label.as_str()),
            (StatusKind::Off, "unknown")
        );
        for conclusion in ["failure", "startup_failure"] {
            assert_eq!(
                status_info("completed", Some(conclusion)).kind,
                StatusKind::Bad
            );
        }
        assert_eq!(event_label("workflow_dispatch"), "workflow dispatch");
    }

    #[test]
    fn url_validation_rejects_non_github_and_control_characters() {
        assert!(is_safe_github_url(
            "https://github.com/owner/repo/actions/runs/1"
        ));
        assert!(!is_safe_github_url("http://github.com/owner/repo"));
        assert!(!is_safe_github_url(
            "https://github.com.evil.example/owner/repo"
        ));
        assert!(!is_safe_github_url("https://github.com@evil.example/"));
        assert!(!is_safe_github_url("javascript:alert(1)"));
        assert!(!is_safe_github_url("file:///etc/passwd"));
        assert!(!is_safe_github_url("https://github.com/"));
        assert!(!is_safe_github_url("https://github.com//double"));
        assert!(!is_safe_github_url("https://github.com/a b"));
        assert!(!is_safe_github_url("https://github.com/a\nb"));
    }

    #[test]
    fn timestamps_parse_and_bad_ones_do_not_panic() {
        let start = "2026-12-31T16:12:28.0445320Z";
        let end = "2026-12-31T16:13:28.0445320Z";
        assert!((span_seconds(start, end).unwrap() - 60.0).abs() < 1e-9);
        assert_eq!(span_seconds(end, start), Some(0.0));
        assert_eq!(span_seconds("not-a-date", end), None);
        assert_eq!(span_seconds(start, ""), None);
        assert_eq!(format_date("not-a-date"), "–");
        assert!(!format_date(start).contains("Invalid"));
    }

    #[test]
    fn run_and_job_durations_use_fallbacks() {
        let run = RunInfo {
            id: 1,
            title: "t".into(),
            workflow: "w".into(),
            number: 1,
            branch: None,
            event: "push".into(),
            status: "completed".into(),
            conclusion: Some("success".into()),
            started: "2026-12-31T16:00:00Z".into(),
            updated: "2026-12-31T16:00:05Z".into(),
            url: String::new(),
        };
        assert_eq!(run_duration(&run, Utc::now()), "5.0 s");
        let mut running = run.clone();
        running.status = "in_progress".into();
        let now = DateTime::parse_from_rfc3339("2026-12-31T16:00:06.500Z")
            .unwrap()
            .with_timezone(&Utc);
        assert_eq!(run_duration(&running, now), "6.5 s");
        let mut bad = run.clone();
        bad.started = "nope".into();
        assert_eq!(run_duration(&bad, now), "–");
        let mut future = run.clone();
        future.updated = "2026-12-31T15:00:00Z".into();
        assert_eq!(run_duration(&future, now), "0 s");

        let mut job = Job::from_raw(crate::model::RawJob {
            id: 4,
            name: "build".into(),
            status: "completed".into(),
            conclusion: Some("failure".into()),
            started: Some("2026-12-31T16:00:00Z".into()),
            completed: Some("2026-12-31T16:00:12.5Z".into()),
            url: String::new(),
        });
        assert_eq!(job_duration(&job), "12.5 s");
        job.conclusion = Some("skipped".into());
        assert_eq!(job_duration(&job), "–");
        job.conclusion = Some("success".into());
        job.completed = None;
        assert_eq!(job_duration(&job), "–");
    }
}
