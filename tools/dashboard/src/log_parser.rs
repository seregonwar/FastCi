//! Parses FastCi output out of GitHub Actions job logs.
//!
//! GitHub prefixes every log line with an RFC 3339 UTC timestamp and a space.
//! The parser recognises three kinds of lines:
//!
//! * `FastCi [name] PASS|FAIL | wall=...ms saved=...ms | ok=... cached=... failed=... skipped=...`
//! * `fastci stats --json` output (one JSON object per line)
//! * the Actions line that shows the FastCi action was downloaded

use std::collections::BTreeMap;
use std::sync::LazyLock;

use regex::Regex;
use serde_json::Value;

use crate::model::{CacheDelta, CacheWork, ParsedLog, Pipeline, StatsSnapshot};

/// Upper bound for durations read from a log. It keeps sums finite while being
/// far above any real build duration (about 31,000 years in seconds).
const MAX_SECONDS: f64 = 1.0e15;

static RUN_LINE: LazyLock<Regex> = LazyLock::new(|| {
    Regex::new(
        r"^\d{4}-\d\d-\d\dT[\d:.]+Z FastCi \[(.*)\] (PASS|FAIL) \| wall=([\d.]+)ms saved=([\d.]+)ms \| ok=(\d+) cached=(\d+) failed=(\d+) skipped=(\d+)",
    )
    .expect("valid run regex")
});

static STATS_LINE: LazyLock<Regex> = LazyLock::new(|| {
    Regex::new(r"^\d{4}-\d\d-\d\dT[\d:.]+Z (\{.*\})\s*$").expect("valid stats regex")
});

static ACTION_LINE: LazyLock<Regex> = LazyLock::new(|| {
    regex::RegexBuilder::new(
        r"^\d{4}-\d\d-\d\dT[\d:.]+Z Download action repository 'seregonwar/FastCi@",
    )
    .case_insensitive(true)
    .build()
    .expect("valid action regex")
});

fn parse_seconds(text: &str) -> Option<f64> {
    let value: f64 = text.parse().ok()?;
    (value.is_finite() && (0.0..=MAX_SECONDS).contains(&value)).then_some(value)
}

fn millis_to_seconds(text: &str) -> Option<f64> {
    let millis = parse_seconds(text)?;
    let seconds = millis / 1000.0;
    (seconds.is_finite() && (0.0..=MAX_SECONDS).contains(&seconds)).then_some(seconds)
}

/// Parses one `fastci stats --json` object. Returns `None` for anything that
/// is not a complete, well-typed, non-negative snapshot.
pub fn parse_stats(text: &str) -> Option<StatsSnapshot> {
    let value: Value = serde_json::from_str(text).ok()?;
    let object = value.as_object()?;

    let cache_dir = object.get("cache_dir")?.as_str()?.to_owned();
    let hits = object.get("hits")?.as_u64()?;
    let remote_hits = object.get("remote_hits")?.as_u64()?;
    let misses = object.get("misses")?.as_u64()?;
    let uncacheable = object.get("uncacheable")?.as_u64()?;
    let failed = object.get("failed")?.as_u64()?;

    let seconds = |key: &str| -> Option<f64> {
        let value = object.get(key)?.as_f64()?;
        (value.is_finite() && (0.0..=MAX_SECONDS).contains(&value)).then_some(value)
    };
    let miss_compile_s = seconds("miss_compile_s")?;
    let estimated_saved_s = seconds("estimated_saved_s")?;

    let mut reasons = BTreeMap::new();
    for (key, value) in object.get("uncacheable_reasons")?.as_object()? {
        reasons.insert(key.clone(), value.as_u64()?);
    }

    Some(StatsSnapshot {
        cache_dir,
        hits,
        remote_hits,
        misses,
        uncacheable,
        failed,
        miss_compile_s,
        estimated_saved_s,
        reasons,
    })
}

fn delta(first: &StatsSnapshot, last: &StatsSnapshot) -> CacheDelta {
    let subtract = |a: u64, b: u64| a.checked_sub(b);
    let (Some(hits), Some(remote_hits), Some(misses), Some(uncacheable), Some(failed)) = (
        subtract(last.hits, first.hits),
        subtract(last.remote_hits, first.remote_hits),
        subtract(last.misses, first.misses),
        subtract(last.uncacheable, first.uncacheable),
        subtract(last.failed, first.failed),
    ) else {
        return CacheDelta::Reset;
    };

    let mut reasons = BTreeMap::new();
    for (key, last_value) in &last.reasons {
        let first_value = first.reasons.get(key).copied().unwrap_or(0);
        if let Some(increase) = last_value.checked_sub(first_value) {
            if increase > 0 {
                reasons.insert(key.clone(), increase);
            }
        }
    }

    let first_hits = first.hits.saturating_add(first.remote_hits);
    let new_hits = hits.saturating_add(remote_hits);
    let saved_s = if new_hits == 0 {
        Some(0.0)
    } else if last.estimated_saved_s <= 0.0 || (first_hits > 0 && first.estimated_saved_s <= 0.0) {
        None
    } else {
        let average_miss = |snapshot: &StatsSnapshot| {
            if snapshot.misses == 0 {
                0.0
            } else {
                snapshot.miss_compile_s / snapshot.misses as f64
            }
        };
        let value = last.estimated_saved_s
            - first.estimated_saved_s
            - first_hits as f64 * (average_miss(last) - average_miss(first));
        value.is_finite().then_some(value)
    };

    CacheDelta::Work(CacheWork {
        hits,
        remote_hits,
        misses,
        uncacheable,
        failed,
        reasons,
        saved_s,
    })
}

/// What one job did, comparing two snapshots of the cumulative stats log.
pub fn cache_delta(first: &StatsSnapshot, last: &StatsSnapshot) -> CacheDelta {
    delta(first, last)
}

fn parse_pipeline(captures: &regex::Captures<'_>) -> Option<Pipeline> {
    let name = captures.get(1)?.as_str().to_owned();
    let ok = captures.get(2)?.as_str() == "PASS";
    let wall_s = millis_to_seconds(captures.get(3)?.as_str())?;
    let saved_s = millis_to_seconds(captures.get(4)?.as_str())?;
    let executed = captures.get(5)?.as_str().parse::<u64>().ok()?;
    let reused = captures.get(6)?.as_str().parse::<u64>().ok()?;
    let failed = captures.get(7)?.as_str().parse::<u64>().ok()?;
    let skipped = captures.get(8)?.as_str().parse::<u64>().ok()?;
    Some(Pipeline {
        name,
        ok,
        wall_s,
        saved_s,
        executed,
        reused,
        failed,
        skipped,
    })
}

/// Parses all FastCi data of one job log.
///
/// Bad lines are ignored individually; a single malformed line never discards
/// the rest of the log.
pub fn parse_log(log: &str) -> ParsedLog {
    let mut uses_fastci = false;
    let mut pipelines = Vec::new();
    let mut snapshots: BTreeMap<String, Vec<StatsSnapshot>> = BTreeMap::new();

    for raw_line in log.lines() {
        let line = raw_line.strip_prefix('\u{feff}').unwrap_or(raw_line);
        if let Some(captures) = RUN_LINE.captures(line) {
            if let Some(pipeline) = parse_pipeline(&captures) {
                pipelines.push(pipeline);
            }
        } else if let Some(captures) = STATS_LINE.captures(line) {
            if let Some(stats) = parse_stats(captures.get(1).map_or("", |m| m.as_str())) {
                snapshots
                    .entry(stats.cache_dir.clone())
                    .or_default()
                    .push(stats);
            }
        } else if ACTION_LINE.is_match(line) {
            uses_fastci = true;
        }
    }

    let mut caches = Vec::new();
    for series in snapshots.values() {
        if series.len() == 1 {
            caches.push(CacheDelta::Single);
        } else if let (Some(first), Some(last)) = (series.first(), series.last()) {
            caches.push(delta(first, last));
        }
    }

    let mut saved_values: Vec<f64> = pipelines.iter().map(|p| p.saved_s).collect();
    saved_values.extend(caches.iter().filter_map(CacheDelta::saved_s));
    let saved_s = if saved_values.is_empty() {
        None
    } else {
        let total: f64 = saved_values.iter().sum();
        total.is_finite().then_some(total)
    };

    ParsedLog {
        uses_fastci: uses_fastci || !pipelines.is_empty() || !caches.is_empty(),
        pipelines,
        caches,
        saved_s,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const T: &str = "2026-12-31T16:12:28.0445320Z ";

    fn stats(
        hits: u64,
        misses: u64,
        miss_s: f64,
        hit_s: f64,
        remote: u64,
        cache_dir: &str,
        reasons: &[(&str, u64)],
    ) -> String {
        let average = if misses == 0 {
            0.0
        } else {
            miss_s / misses as f64
        };
        let saved = ((average * (hits + remote) as f64) - hit_s).max(0.0);
        let reasons: serde_json::Map<String, Value> = reasons
            .iter()
            .map(|(k, v)| ((*k).to_owned(), Value::from(*v)))
            .collect();
        let uncacheable: u64 = reasons.values().filter_map(Value::as_u64).sum();
        let json = serde_json::json!({
            "cache_dir": cache_dir,
            "calls": 0,
            "hits": hits,
            "remote_hits": remote,
            "misses": misses,
            "uncacheable": uncacheable,
            "failed": 0,
            "hit_rate": 0,
            "miss_compile_s": miss_s,
            "uncacheable_compile_s": 0,
            "estimated_saved_s": saved,
            "uncacheable_reasons": reasons,
        });
        format!("{T}{json}")
    }

    fn plain(hits: u64, misses: u64, miss_s: f64, hit_s: f64, remote: u64) -> String {
        stats(hits, misses, miss_s, hit_s, remote, "/c", &[])
    }

    fn cache(log: &str) -> CacheDelta {
        parse_log(log).caches.into_iter().next().expect("one cache")
    }

    fn work(delta: &CacheDelta) -> &CacheWork {
        match delta {
            CacheDelta::Work(work) => work,
            other => panic!("expected Work, got {other:?}"),
        }
    }

    #[test]
    fn only_this_job_counts() {
        let line1 = stats(100, 10, 20.0, 5.0, 0, "/c", &[("link", 3)]);
        let line2 = stats(120, 20, 60.0, 6.5, 10, "/c", &[("link", 5)]);
        let delta = cache(&format!("{line1}\n{line2}"));
        let work = work(&delta);
        assert!((work.saved_s.unwrap() - (30.0 * 3.0 - 1.5)).abs() < 1e-9);
        assert_eq!((work.hits, work.remote_hits, work.misses), (20, 10, 10));
        assert_eq!(work.reasons.get("link"), Some(&2));
    }

    #[test]
    fn all_hits_use_the_older_misses() {
        let delta = cache(&format!(
            "{}\n{}",
            plain(0, 10, 20.0, 0.0, 0),
            plain(10, 10, 20.0, 1.0, 0)
        ));
        assert!((work(&delta).saved_s.unwrap() - 19.0).abs() < 1e-9);
    }

    #[test]
    fn slower_hits_are_negative() {
        let delta = cache(&format!(
            "{}\n{}",
            plain(10, 10, 20.0, 0.0, 0),
            plain(11, 10, 20.0, 5.0, 0)
        ));
        assert!((work(&delta).saved_s.unwrap() + 3.0).abs() < 1e-9);
    }

    #[test]
    fn no_new_hits_save_nothing() {
        let delta = cache(&format!(
            "{}\n{}",
            plain(100, 10, 20.0, 5.0, 0),
            plain(100, 20, 60.0, 5.0, 0)
        ));
        assert_eq!(work(&delta).saved_s, Some(0.0));
    }

    #[test]
    fn unknown_is_not_a_number() {
        let single = cache(&plain(9, 1, 2.0, 1.0, 0));
        assert_eq!(single, CacheDelta::Single);
        let reset = cache(&format!(
            "{}\n{}",
            plain(9, 1, 2.0, 1.0, 0),
            plain(3, 1, 2.0, 1.0, 0)
        ));
        assert_eq!(reset, CacheDelta::Reset);
        let no_misses = cache(&format!(
            "{}\n{}",
            plain(0, 0, 0.0, 0.0, 0),
            plain(5, 0, 0.0, 1.0, 0)
        ));
        assert_eq!(work(&no_misses).saved_s, None);
        let clamped = cache(&format!(
            "{}\n{}",
            plain(5, 1, 1.0, 9.0, 0),
            plain(50, 1, 1.0, 10.0, 0)
        ));
        assert_eq!(work(&clamped).saved_s, None);
    }

    #[test]
    fn reset_when_any_counter_or_remote_counter_decreases() {
        let remote_reset = cache(&format!(
            "{}\n{}",
            stats(10, 10, 20.0, 1.0, 5, "/c", &[]),
            stats(11, 10, 20.0, 1.0, 4, "/c", &[])
        ));
        assert_eq!(remote_reset, CacheDelta::Reset);

        let failed_reset = {
            let first = StatsSnapshot {
                cache_dir: "/c".into(),
                hits: 1,
                remote_hits: 0,
                misses: 1,
                uncacheable: 0,
                failed: 2,
                miss_compile_s: 1.0,
                estimated_saved_s: 0.0,
                reasons: BTreeMap::new(),
            };
            let last = StatsSnapshot {
                failed: 1,
                ..first.clone()
            };
            cache_delta(&first, &last)
        };
        assert_eq!(failed_reset, CacheDelta::Reset);
    }

    #[test]
    fn reasons_only_keep_positive_increases() {
        let first = stats(
            0,
            1,
            1.0,
            0.0,
            0,
            "/c",
            &[("link", 3), ("gone", 2), ("same", 1)],
        );
        let last = stats(
            0,
            1,
            1.0,
            0.0,
            0,
            "/c",
            &[("link", 2), ("gone", 5), ("same", 1), ("new", 4)],
        );
        let delta = cache(&format!("{first}\n{last}"));
        let work = work(&delta);
        assert_eq!(work.reasons.get("link"), None);
        assert_eq!(work.reasons.get("gone"), Some(&3));
        assert_eq!(work.reasons.get("same"), None);
        assert_eq!(work.reasons.get("new"), Some(&4));
    }

    #[test]
    fn pipeline_line_and_total() {
        let log = format!(
            "{}\n{T}FastCi [a [b]] PASS | wall=2.8ms saved=36.1ms | ok=1 cached=5 failed=0 skipped=2 | sc=33/1\n{}",
            plain(0, 10, 20.0, 0.0, 0),
            plain(10, 10, 20.0, 1.0, 0)
        );
        let job = parse_log(&log);
        assert!((job.saved_s.unwrap() - 19.0361).abs() < 1e-9);
        let pipeline = &job.pipelines[0];
        assert_eq!((pipeline.name.as_str(), pipeline.reused), ("a [b]", 5));
        assert_eq!(
            (pipeline.executed, pipeline.failed, pipeline.skipped),
            (1, 0, 2)
        );
        assert!(pipeline.ok);
    }

    #[test]
    fn logs_without_numbers() {
        assert!(!parse_log(&format!("{T}make all")).uses_fastci);
        let job = parse_log(&format!(
            "{T}Download action repository 'seregonwar/FastCi@v0.1.1' (SHA:5a87)"
        ));
        assert!(job.uses_fastci);
        assert_eq!(job.saved_s, None);
    }

    #[test]
    fn action_line_is_case_insensitive() {
        let job = parse_log(&format!(
            "{T}download action repository 'SeregonWar/fastci@v0.5.0' (SHA:abc)"
        ));
        assert!(job.uses_fastci);
    }

    #[test]
    fn bom_and_crlf_are_handled() {
        let log = format!(
            "\u{feff}{}\r\n",
            plain(0, 1, 1.0, 0.0, 0).trim_start_matches('\u{feff}')
        );
        let job = parse_log(&log);
        assert_eq!(job.caches, vec![CacheDelta::Single]);
    }

    #[test]
    fn stats_json_key_order_does_not_matter() {
        let line = format!(
            "{T}{{\"hits\":1,\"cache_dir\":\"/c\",\"remote_hits\":0,\"misses\":1,\"uncacheable\":0,\"failed\":0,\"miss_compile_s\":1.0,\"estimated_saved_s\":0.0,\"uncacheable_reasons\":{{}}}}"
        );
        let job = parse_log(&line);
        assert_eq!(job.caches, vec![CacheDelta::Single]);
    }

    #[test]
    fn bad_lines_are_ignored() {
        let good = plain(1, 1, 1.0, 0.0, 0);
        for bad in [
            format!("{T}\x1b[36;1m{}", &good[T.len()..]),
            format!("{T}{{\"cache_dir\":1}}"),
            format!("{T}{{\"cache_dir\":[}}"),
            good.replace("\"miss_compile_s\":1.0", "\"miss_compile_s\":NaN"),
            good.replace("\"hits\":1", "\"hits\":1e999"),
        ] {
            assert_ne!(bad, good);
            assert_eq!(parse_log(&bad).caches, Vec::new(), "{bad}");
        }
    }

    #[test]
    fn malformed_stats_values_are_rejected() {
        let base = plain(5, 2, 4.0, 1.0, 1);
        let json_text = &base[T.len()..];
        for (from, to) in [
            ("\"hits\":5", "\"hits\":-1"),
            ("\"hits\":5", "\"hits\":5.9"),
            ("\"hits\":5", "\"hits\":\"5\""),
            ("\"hits\":5", "\"hits\":true"),
            ("\"miss_compile_s\":4.0", "\"miss_compile_s\":-1.0"),
            ("\"miss_compile_s\":4.0", "\"miss_compile_s\":1e999"),
            ("\"estimated_saved_s\":11.0", "\"estimated_saved_s\":-0.1"),
            ("\"remote_hits\":1", "\"remote_hits\":-1"),
            ("\"uncacheable_reasons\":{}", "\"uncacheable_reasons\":[]"),
            (
                "\"uncacheable_reasons\":{}",
                "\"uncacheable_reasons\":{\"x\":-2}",
            ),
            (
                "\"uncacheable_reasons\":{}",
                "\"uncacheable_reasons\":{\"x\":1.5}",
            ),
            ("\"cache_dir\":\"/c\"", "\"cache_dir\":7"),
        ] {
            assert!(
                json_text.contains(from),
                "fixture lacks {from}: {json_text}"
            );
            let mutated = json_text.replace(from, to);
            assert!(
                parse_stats(&mutated).is_none(),
                "expected rejection for {to}: {mutated}"
            );
        }
    }

    #[test]
    fn malformed_run_lines_are_ignored_without_losing_good_lines() {
        let good = format!(
            "{T}FastCi [ok] PASS | wall=10.0ms saved=20.0ms | ok=1 cached=2 failed=0 skipped=0"
        );
        let bad_wall = format!(
            "{T}FastCi [bad] PASS | wall=1.2.3ms saved=20.0ms | ok=1 cached=2 failed=0 skipped=0"
        );
        let bad_overflow = format!(
            "{T}FastCi [huge] PASS | wall=10.0ms saved=20.0ms | ok=99999999999999999999999999 cached=2 failed=0 skipped=0"
        );
        let bad_count = format!(
            "{T}FastCi [neg] PASS | wall=10.0ms saved=20.0ms | ok=-1 cached=2 failed=0 skipped=0"
        );
        let job = parse_log(&format!("{bad_wall}\n{good}\n{bad_overflow}\n{bad_count}"));
        assert_eq!(job.pipelines.len(), 1);
        assert_eq!(job.pipelines[0].name, "ok");
        assert!((job.saved_s.unwrap() - 0.020).abs() < 1e-12);
    }

    #[test]
    fn multiple_cache_dirs_are_kept_separate() {
        let log = format!(
            "{}\n{}\n{}\n{}",
            stats(0, 1, 1.0, 0.0, 0, "/b", &[]),
            stats(1, 1, 1.0, 0.0, 0, "/b", &[]),
            stats(0, 1, 2.0, 0.0, 0, "/a", &[]),
            stats(2, 1, 2.0, 0.0, 0, "/a", &[]),
        );
        let job = parse_log(&log);
        assert_eq!(job.caches.len(), 2);
        match (&job.caches[0], &job.caches[1]) {
            (CacheDelta::Work(a), CacheDelta::Work(b)) => {
                assert_eq!(a.saved_s, Some(4.0));
                assert_eq!(b.saved_s, Some(1.0));
            }
            other => panic!("unexpected {other:?}"),
        }
    }

    #[test]
    fn saved_total_excludes_unknown_and_includes_zero() {
        let unknown_only = parse_log(&format!(
            "{}\n{}",
            plain(0, 0, 0.0, 0.0, 0),
            plain(5, 0, 0.0, 1.0, 0)
        ));
        assert_eq!(unknown_only.saved_s, None);
        let single_pipeline = parse_log(&format!(
            "{T}FastCi [x] FAIL | wall=5.0ms saved=0.0ms | ok=0 cached=0 failed=1 skipped=0"
        ));
        assert_eq!(single_pipeline.saved_s, Some(0.0));
        assert!(!single_pipeline.pipelines[0].ok);
    }

    #[test]
    fn huge_seconds_are_rejected() {
        let base = plain(1, 1, 1.0, 0.0, 0);
        let json_text = &base[T.len()..];
        let mutated = json_text.replace("\"miss_compile_s\":1.0", "\"miss_compile_s\":1e300");
        assert!(parse_stats(&mutated).is_none());
    }

    #[test]
    fn parse_stats_accepts_extra_fields_and_reasons() {
        let line = format!(
            "{T}{{\"cache_dir\":\"/c\",\"calls\":3,\"hits\":2,\"remote_hits\":1,\"misses\":4,\"uncacheable\":5,\"failed\":6,\"hit_rate\":0.5,\"miss_compile_s\":8.5,\"uncacheable_compile_s\":1.0,\"estimated_saved_s\":9.5,\"uncacheable_reasons\":{{\"reason\":7}},\"cas_entries\":1}}"
        );
        let snapshot = parse_stats(&line[T.len()..]).unwrap();
        assert_eq!(snapshot.cache_dir, "/c");
        assert_eq!(snapshot.hits, 2);
        assert_eq!(snapshot.remote_hits, 1);
        assert_eq!(snapshot.misses, 4);
        assert_eq!(snapshot.uncacheable, 5);
        assert_eq!(snapshot.failed, 6);
        assert_eq!(snapshot.miss_compile_s, 8.5);
        assert_eq!(snapshot.estimated_saved_s, 9.5);
        assert_eq!(snapshot.reasons.get("reason"), Some(&7));
    }
}
