//! Plain data types shared by the GitHub client, the log parser and the UI.

use std::cmp::Ordering;
use std::collections::BTreeMap;

/// A github.com account stored in the GitHub CLI.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Account {
    pub login: String,
    pub active: bool,
    /// False when `gh` reports that the stored token no longer works.
    pub ok: bool,
}

/// A repository returned by `user/repos`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Repo {
    /// Full name, `owner/name`.
    pub name: String,
    pub private: bool,
}

/// Metadata of one GitHub Actions workflow run.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RunInfo {
    pub id: u64,
    pub title: String,
    pub workflow: String,
    pub number: u64,
    pub branch: Option<String>,
    pub event: String,
    pub status: String,
    pub conclusion: Option<String>,
    /// RFC 3339 timestamp from GitHub.
    pub started: String,
    /// RFC 3339 timestamp from GitHub.
    pub updated: String,
    pub url: String,
}

/// One page of workflow runs.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RunsPage {
    pub runs: Vec<RunInfo>,
    pub more: bool,
}

/// A parsed `fastci stats --json` snapshot.
#[derive(Debug, Clone, PartialEq)]
pub struct StatsSnapshot {
    pub cache_dir: String,
    pub hits: u64,
    pub remote_hits: u64,
    pub misses: u64,
    pub uncacheable: u64,
    pub failed: u64,
    pub miss_compile_s: f64,
    pub estimated_saved_s: f64,
    pub reasons: BTreeMap<String, u64>,
}

/// One `fastci run` summary line.
#[derive(Debug, Clone, PartialEq)]
pub struct Pipeline {
    pub name: String,
    pub ok: bool,
    pub wall_s: f64,
    pub saved_s: f64,
    pub executed: u64,
    pub reused: u64,
    pub failed: u64,
    pub skipped: u64,
}

/// Compiler-cache work between two snapshots of the same cache directory.
#[derive(Debug, Clone, PartialEq)]
pub struct CacheWork {
    pub hits: u64,
    pub remote_hits: u64,
    pub misses: u64,
    pub uncacheable: u64,
    pub failed: u64,
    pub reasons: BTreeMap<String, u64>,
    /// `None` when the estimate is unknown (no compile time to compare with).
    pub saved_s: Option<f64>,
}

/// What one job did with one compiler cache.
#[derive(Debug, Clone, PartialEq)]
pub enum CacheDelta {
    Work(CacheWork),
    /// Only one snapshot was present: its totals cover many runs.
    Single,
    /// Counters went backwards: the statistics were reset during the job.
    Reset,
}

impl CacheDelta {
    pub fn saved_s(&self) -> Option<f64> {
        match self {
            CacheDelta::Work(work) => work.saved_s,
            CacheDelta::Single | CacheDelta::Reset => None,
        }
    }
}

/// Everything the dashboard understands from one job log.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct ParsedLog {
    pub uses_fastci: bool,
    pub pipelines: Vec<Pipeline>,
    pub caches: Vec<CacheDelta>,
    /// Sum of the known pipeline and compiler-cache savings, if any was known.
    pub saved_s: Option<f64>,
}

/// A job as returned by the GitHub API, before its log is read.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RawJob {
    pub id: u64,
    pub name: String,
    pub status: String,
    pub conclusion: Option<String>,
    pub started: Option<String>,
    pub completed: Option<String>,
    pub url: String,
}

/// A job with everything the dashboard knows about it.
#[derive(Debug, Clone, PartialEq)]
pub struct Job {
    pub id: u64,
    pub name: String,
    pub status: String,
    pub conclusion: Option<String>,
    pub started: Option<String>,
    pub completed: Option<String>,
    pub url: String,
    /// Why the job log could not be read, if it failed.
    pub error: Option<String>,
    pub uses_fastci: bool,
    pub pipelines: Vec<Pipeline>,
    pub caches: Vec<CacheDelta>,
    pub saved_s: Option<f64>,
}

impl Job {
    pub fn from_raw(raw: RawJob) -> Self {
        Self {
            id: raw.id,
            name: raw.name,
            status: raw.status,
            conclusion: raw.conclusion,
            started: raw.started,
            completed: raw.completed,
            url: raw.url,
            error: None,
            uses_fastci: false,
            pipelines: Vec::new(),
            caches: Vec::new(),
            saved_s: None,
        }
    }

    pub fn is_completed(&self) -> bool {
        self.status == "completed"
    }

    pub fn is_skipped(&self) -> bool {
        self.is_completed() && self.conclusion.as_deref() == Some("skipped")
    }

    pub fn with_parsed(mut self, parsed: ParsedLog) -> Self {
        self.uses_fastci = parsed.uses_fastci;
        self.pipelines = parsed.pipelines;
        self.caches = parsed.caches;
        self.saved_s = parsed.saved_s;
        self
    }
}

/// One run and all of its jobs.
#[derive(Debug, Clone, PartialEq)]
pub struct RunDetail {
    pub run: RunInfo,
    pub jobs: Vec<Job>,
}

/// Aggregated numbers shown at the top of the run detail page.
#[derive(Debug, Clone, PartialEq)]
pub struct DetailSummary {
    /// Number of jobs whose saved time is known (may be zero seconds).
    pub with_data_count: usize,
    pub unread_count: usize,
    /// Sum of `Job::saved_s` over jobs with data; `None` when no job has data.
    pub saved_s: Option<f64>,
    pub hits: u64,
    pub cacheable: u64,
    pub reused: u64,
    pub steps: u64,
    pub pipelines_count: usize,
    pub max_saved_s: f64,
    pub uses_fastci: bool,
}

impl RunDetail {
    /// Jobs ordered by estimated saving, jobs without data last.
    pub fn ordered_jobs(&self) -> Vec<&Job> {
        let mut jobs: Vec<&Job> = self.jobs.iter().collect();
        jobs.sort_by(|a, b| {
            let left = a.saved_s.unwrap_or(f64::NEG_INFINITY);
            let right = b.saved_s.unwrap_or(f64::NEG_INFINITY);
            right.partial_cmp(&left).unwrap_or(Ordering::Equal)
        });
        jobs
    }

    pub fn summary(&self) -> DetailSummary {
        let mut with_data_count = 0usize;
        let mut unread_count = 0usize;
        let mut saved = 0.0f64;
        let mut hits = 0u64;
        let mut misses = 0u64;
        let mut reused = 0u64;
        let mut steps = 0u64;
        let mut pipelines_count = 0usize;
        let mut max_saved_s = 0.0f64;
        let mut uses_fastci = false;

        for job in &self.jobs {
            if job.error.is_some() {
                unread_count += 1;
            }
            if let Some(job_saved) = job.saved_s {
                with_data_count += 1;
                saved += job_saved;
                max_saved_s = max_saved_s.max(job_saved);
            }
            uses_fastci |= job.uses_fastci;
            pipelines_count += job.pipelines.len();
            for pipeline in &job.pipelines {
                reused = reused.saturating_add(pipeline.reused);
                steps = steps
                    .saturating_add(pipeline.reused)
                    .saturating_add(pipeline.executed)
                    .saturating_add(pipeline.failed);
            }
            for cache in &job.caches {
                if let CacheDelta::Work(work) = cache {
                    let job_hits = work.hits.saturating_add(work.remote_hits);
                    hits = hits.saturating_add(job_hits);
                    misses = misses.saturating_add(work.misses);
                }
            }
        }

        let cacheable = hits.saturating_add(misses);
        DetailSummary {
            with_data_count,
            unread_count,
            saved_s: (with_data_count > 0).then_some(saved),
            hits,
            cacheable,
            reused,
            steps,
            pipelines_count,
            max_saved_s,
            uses_fastci,
        }
    }
}
