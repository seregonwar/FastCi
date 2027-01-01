//! Real project pipeline graphs built from a local `fastci.json` manifest.
//!
//! The website demo shows a small build graph with sources, cached/compiled
//! steps and artifacts. This module builds an equivalent graph from the
//! manifest of an actual project clone: jobs (with matrix expansion), their
//! input/output files, `needs` dependencies and implicit producer/consumer
//! relationships. It is pure data so layout, validation and inspection are
//! easy to test; the GPUI rendering lives in `ui_pipeline`.

use std::collections::{BTreeMap, HashMap, HashSet, VecDeque};
use std::path::Path;

use serde_json::Value;

pub const MAX_GRAPH_JOBS: usize = 160;
pub const MAX_GRAPH_FILES: usize = 256;

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum JobCommand {
    Direct(Vec<String>),
    Shell(String),
}

impl JobCommand {
    pub fn display(&self) -> String {
        match self {
            JobCommand::Direct(argv) => argv
                .iter()
                .map(|arg| {
                    if arg.is_empty() || arg.chars().any(|ch| ch.is_whitespace()) {
                        format!("\"{}\"", arg.replace('"', "\\\""))
                    } else {
                        arg.clone()
                    }
                })
                .collect::<Vec<_>>()
                .join(" "),
            JobCommand::Shell(command) => command.clone(),
        }
    }
}

#[derive(Debug, Clone, PartialEq)]
pub struct ManifestJob {
    pub id: String,
    pub name: Option<String>,
    pub command: JobCommand,
    pub needs: Vec<String>,
    pub inputs: Vec<String>,
    pub critical_inputs: Vec<String>,
    pub outputs: Vec<String>,
    pub scan_deps: Vec<String>,
    pub cacheable: bool,
    pub allow_failure: bool,
    pub timeout_ms: u64,
    pub retries: u64,
    pub cpu_slots: u64,
    pub mem_mb: u64,
    pub matrix: BTreeMap<String, String>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct PipelineManifest {
    pub name: Option<String>,
    pub cache_dir: Option<String>,
    pub remote_cache: Option<String>,
    pub verify_inputs: Option<String>,
    pub jobs: Vec<ManifestJob>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum PipelineNodeKind {
    File { produced: bool },
    Job { cacheable: bool },
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PipelineNode {
    pub id: String,
    pub kind: PipelineNodeKind,
    pub label: String,
    pub subtitle: String,
    pub detail: Vec<(String, String)>,
    pub column: usize,
    pub row: usize,
    /// File nodes: `Some(true/false)` when the path was checked on disk,
    /// `None` for globs or dynamic paths.
    pub exists: Option<bool>,
    /// Job nodes: number of literal inputs missing on disk.
    pub missing_inputs: usize,
}

impl PipelineNode {
    pub fn is_job(&self) -> bool {
        matches!(self.kind, PipelineNodeKind::Job { .. })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum PipelineEdgeKind {
    Input,
    Output,
    Needs,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PipelineEdge {
    pub from: String,
    pub to: String,
    pub kind: PipelineEdgeKind,
}

#[derive(Debug, Clone, PartialEq)]
pub struct PipelineGraph {
    pub name: Option<String>,
    pub cache_dir: Option<String>,
    pub remote_cache: Option<String>,
    pub verify_inputs: Option<String>,
    pub nodes: Vec<PipelineNode>,
    pub edges: Vec<PipelineEdge>,
    pub columns: usize,
    pub total_jobs: usize,
    pub cacheable_jobs: usize,
    pub uncached_jobs: usize,
    pub file_count: usize,
    pub present_files: usize,
    pub missing_files: usize,
    pub missing_inputs: usize,
    pub truncated: bool,
}

impl PipelineGraph {
    pub fn node(&self, id: &str) -> Option<&PipelineNode> {
        self.nodes.iter().find(|node| node.id == id)
    }

    pub fn connected_to(&self, id: &str) -> HashSet<String> {
        let mut connected = HashSet::new();
        connected.insert(id.to_owned());
        for edge in &self.edges {
            if edge.from == id {
                connected.insert(edge.to.clone());
            } else if edge.to == id {
                connected.insert(edge.from.clone());
            }
        }
        connected
    }

    pub fn direct_dependencies(&self, id: &str) -> Vec<&PipelineNode> {
        self.edges
            .iter()
            .filter(|edge| edge.to == id)
            .filter_map(|edge| self.node(&edge.from))
            .collect()
    }

    pub fn direct_dependents(&self, id: &str) -> Vec<&PipelineNode> {
        self.edges
            .iter()
            .filter(|edge| edge.from == id)
            .filter_map(|edge| self.node(&edge.to))
            .collect()
    }
}

fn invalid(message: impl Into<String>) -> String {
    message.into()
}

fn string_field(
    object: &serde_json::Map<String, Value>,
    key: &str,
) -> Result<Option<String>, String> {
    match object.get(key) {
        None | Some(Value::Null) => Ok(None),
        Some(Value::String(value)) => Ok(Some(value.clone())),
        Some(_) => Err(invalid(format!("{key} must be a string"))),
    }
}

fn bool_field(object: &serde_json::Map<String, Value>, key: &str) -> Result<Option<bool>, String> {
    match object.get(key) {
        None | Some(Value::Null) => Ok(None),
        Some(Value::Bool(value)) => Ok(Some(*value)),
        Some(_) => Err(invalid(format!("{key} must be a boolean"))),
    }
}

fn u64_field(object: &serde_json::Map<String, Value>, key: &str) -> Result<Option<u64>, String> {
    match object.get(key) {
        None | Some(Value::Null) => Ok(None),
        Some(Value::Number(number)) => number
            .as_u64()
            .map(Some)
            .ok_or_else(|| invalid(format!("{key} must be a non-negative integer"))),
        Some(_) => Err(invalid(format!("{key} must be a non-negative integer"))),
    }
}

fn string_array(object: &serde_json::Map<String, Value>, key: &str) -> Result<Vec<String>, String> {
    match object.get(key) {
        None | Some(Value::Null) => Ok(Vec::new()),
        Some(Value::Array(items)) => items
            .iter()
            .map(|item| {
                item.as_str()
                    .map(str::to_owned)
                    .ok_or_else(|| invalid(format!("{key} entries must be strings")))
            })
            .collect(),
        Some(_) => Err(invalid(format!("{key} must be an array of strings"))),
    }
}

fn expand_string(template: &str, matrix: &BTreeMap<String, String>) -> String {
    let mut out = template.to_owned();
    for (key, value) in matrix {
        out = out.replace(&format!("${{matrix.{key}}}"), value);
    }
    out
}

fn expand_list(values: Vec<String>, matrix: &BTreeMap<String, String>) -> Vec<String> {
    values
        .into_iter()
        .map(|value| expand_string(&value, matrix))
        .collect()
}

fn expand_matrix(
    matrix: &BTreeMap<String, Vec<String>>,
) -> Result<Vec<BTreeMap<String, String>>, String> {
    let mut combinations = vec![BTreeMap::new()];
    for (key, values) in matrix {
        if values.is_empty() {
            return Err(invalid(format!("matrix.{key} must not be empty")));
        }
        let mut next = Vec::new();
        for combination in &combinations {
            for value in values {
                if next.len() >= 256 {
                    return Err(invalid("matrix expands to more than 256 jobs"));
                }
                let mut expanded = combination.clone();
                expanded.insert(key.clone(), value.clone());
                next.push(expanded);
            }
        }
        combinations = next;
    }
    Ok(combinations)
}

fn validate_job_dag(jobs: &[ManifestJob]) -> Result<(), String> {
    let mut indices = HashMap::new();
    for (index, job) in jobs.iter().enumerate() {
        if indices.insert(job.id.clone(), index).is_some() {
            return Err(invalid(format!("duplicate job id '{}'", job.id)));
        }
    }
    let mut dependents: Vec<Vec<usize>> = vec![Vec::new(); jobs.len()];
    let mut indegree = vec![0usize; jobs.len()];
    for (index, job) in jobs.iter().enumerate() {
        let mut seen = HashSet::new();
        for need in &job.needs {
            let Some(&dependency) = indices.get(need) else {
                return Err(invalid(format!(
                    "job '{}' needs unknown job '{need}'",
                    job.id
                )));
            };
            if seen.insert(dependency) {
                dependents[dependency].push(index);
                indegree[index] += 1;
            }
        }
    }
    let mut queue: VecDeque<usize> = indegree
        .iter()
        .enumerate()
        .filter_map(|(index, &degree)| (degree == 0).then_some(index))
        .collect();
    let mut visited = 0usize;
    while let Some(index) = queue.pop_front() {
        visited += 1;
        for &next in &dependents[index] {
            indegree[next] -= 1;
            if indegree[next] == 0 {
                queue.push_back(next);
            }
        }
    }
    if visited != jobs.len() {
        return Err(invalid("job dependencies contain a cycle"));
    }
    Ok(())
}

/// Parses and validates a `fastci.json` manifest, expanding matrix jobs.
pub fn parse_manifest(text: &str) -> Result<PipelineManifest, String> {
    let root: Value =
        serde_json::from_str(text).map_err(|error| invalid(format!("invalid JSON: {error}")))?;
    let object = root
        .as_object()
        .ok_or_else(|| invalid("manifest root must be an object"))?;
    let name = string_field(object, "name")?;
    let cache_dir = string_field(object, "cache_dir")?;
    let remote_cache = string_field(object, "remote_cache")?;
    let verify_inputs = string_field(object, "verify_inputs")?;
    // The manifest accepts `jobs` either as an array of objects with explicit
    // `id`s or as an object map keyed by job id (the key becomes the fallback
    // id when the entry omits `id`), matching the FastCi CLI parser.
    let raw_jobs: Vec<(Option<String>, &Value)> = match object.get("jobs") {
        Some(Value::Array(items)) => items.iter().map(|item| (None, item)).collect(),
        Some(Value::Object(map)) => map
            .iter()
            .map(|(key, item)| (Some(key.clone()), item))
            .collect(),
        _ => return Err(invalid("manifest is missing the jobs array")),
    };
    if raw_jobs.is_empty() {
        return Err(invalid("manifest jobs array is empty"));
    }
    let mut jobs = Vec::new();
    for (raw_index, (fallback_id, raw_job)) in raw_jobs.iter().enumerate() {
        let job = raw_job
            .as_object()
            .ok_or_else(|| invalid(format!("jobs[{raw_index}] must be an object")))?;
        let raw_id = match string_field(job, "id")? {
            Some(id) => id,
            None => fallback_id
                .clone()
                .ok_or_else(|| invalid(format!("jobs[{raw_index}] is missing id")))?,
        };
        if raw_id.is_empty() {
            return Err(invalid(format!("jobs[{raw_index}] has an empty id")));
        }
        let raw_name = string_field(job, "name")?;
        let cmd = string_array(job, "cmd")?;
        let shell = string_field(job, "shell")?;
        if cmd.is_empty() && shell.is_none() {
            return Err(invalid(format!("job '{raw_id}' needs cmd or shell")));
        }
        if !cmd.is_empty() && shell.is_some() {
            return Err(invalid(format!(
                "job '{raw_id}' cannot have both cmd and shell"
            )));
        }
        let needs = string_array(job, "needs")?;
        let inputs = string_array(job, "inputs")?;
        let critical_inputs = string_array(job, "critical_inputs")?;
        let outputs = string_array(job, "outputs")?;
        let mut scan_deps = string_array(job, "scan_deps")?;
        scan_deps.extend(string_array(job, "scan_c_deps")?);
        let cache = bool_field(job, "cache")?;
        let allow_failure = bool_field(job, "allow_failure")?.unwrap_or(false);
        let timeout_ms = u64_field(job, "timeout_ms")?.unwrap_or(0);
        let retries = u64_field(job, "retries")?.unwrap_or(0);
        let cpu_slots = u64_field(job, "cpu_slots")?.unwrap_or(1);
        let mem_mb = u64_field(job, "mem_mb")?
            .or(u64_field(job, "ram_mb")?)
            .unwrap_or(256);
        let matrix = match job.get("matrix") {
            None | Some(Value::Null) => BTreeMap::new(),
            Some(Value::Object(entries)) => {
                let mut matrix = BTreeMap::new();
                for (key, value) in entries {
                    let values = value
                        .as_array()
                        .ok_or_else(|| invalid(format!("matrix.{key} must be an array")))?
                        .iter()
                        .map(|item| match item {
                            Value::String(value) => Ok(value.clone()),
                            Value::Number(number) if number.is_i64() || number.is_u64() => {
                                Ok(number.to_string())
                            }
                            _ => Err(invalid(format!(
                                "matrix.{key} values must be strings or integers"
                            ))),
                        })
                        .collect::<Result<Vec<_>, _>>()?;
                    matrix.insert(key.clone(), values);
                }
                matrix
            }
            Some(_) => return Err(invalid(format!("job '{raw_id}' matrix must be an object"))),
        };
        let combinations = if matrix.is_empty() {
            vec![BTreeMap::new()]
        } else {
            expand_matrix(&matrix)?
        };
        for combination in combinations {
            if jobs.len() >= 1024 {
                return Err(invalid("manifest expands to more than 1024 jobs"));
            }
            let mut id = expand_string(&raw_id, &combination);
            // Mirror the CLI: matrix jobs whose id does not embed a matrix
            // variable get `-<value>` appended per axis so expanded ids stay
            // unique and match `needs` entries.
            if !combination.is_empty() && !raw_id.contains("${matrix.") {
                for value in combination.values() {
                    id.push('-');
                    id.push_str(value);
                }
            }
            if id.is_empty() {
                return Err(invalid(format!("job '{raw_id}' expands to an empty id")));
            }
            let name = raw_name
                .as_deref()
                .map(|name| expand_string(name, &combination));
            let command = if !cmd.is_empty() {
                JobCommand::Direct(expand_list(cmd.clone(), &combination))
            } else {
                JobCommand::Shell(expand_string(
                    shell.as_deref().unwrap_or_default(),
                    &combination,
                ))
            };
            let needs = expand_list(needs.clone(), &combination);
            let inputs = expand_list(inputs.clone(), &combination);
            let critical_inputs = expand_list(critical_inputs.clone(), &combination);
            let outputs = expand_list(outputs.clone(), &combination);
            let scan_deps = expand_list(scan_deps.clone(), &combination);
            let cacheable = match cache {
                Some(value) => value,
                None => {
                    !inputs.is_empty()
                        || !critical_inputs.is_empty()
                        || !outputs.is_empty()
                        || !scan_deps.is_empty()
                }
            };
            jobs.push(ManifestJob {
                id,
                name,
                command,
                needs,
                inputs,
                critical_inputs,
                outputs,
                scan_deps,
                cacheable,
                allow_failure,
                timeout_ms,
                retries,
                cpu_slots,
                mem_mb,
                matrix: combination,
            });
        }
    }
    validate_job_dag(&jobs)?;
    Ok(PipelineManifest {
        name,
        cache_dir,
        remote_cache,
        verify_inputs,
        jobs,
    })
}

fn normalize_path(path: &str) -> String {
    let mut normalized = path.trim().replace('\\', "/");
    while let Some(rest) = normalized.strip_prefix("./") {
        normalized = rest.to_owned();
    }
    while normalized.contains("//") {
        normalized = normalized.replace("//", "/");
    }
    normalized.trim_end_matches('/').to_owned()
}

fn is_pattern_or_dynamic(path: &str) -> bool {
    path.contains('*')
        || path.contains('?')
        || path.contains('[')
        || path.contains("${")
        || path.starts_with('!')
}

fn display_name(path: &str) -> String {
    path.rsplit('/')
        .next()
        .filter(|name| !name.is_empty())
        .unwrap_or(path)
        .to_owned()
}

fn dedupe(values: Vec<String>) -> Vec<String> {
    let mut seen = HashSet::new();
    let mut result = Vec::new();
    for value in values {
        if seen.insert(value.clone()) {
            result.push(value);
        }
    }
    result
}

struct FileAggregate {
    path: String,
    produced: bool,
    consumed: bool,
    producers: Vec<usize>,
    consumers: Vec<usize>,
}

/// Builds a visual graph from a parsed manifest and a workspace root used to
/// report which literal input/output paths exist on disk.
pub fn build_graph(manifest: &PipelineManifest, workspace: &Path) -> PipelineGraph {
    let truncated = manifest.jobs.len() > MAX_GRAPH_JOBS;
    let jobs = &manifest.jobs[..manifest.jobs.len().min(MAX_GRAPH_JOBS)];
    let job_ids: HashMap<&str, usize> = jobs
        .iter()
        .enumerate()
        .map(|(index, job)| (job.id.as_str(), index))
        .collect();

    let mut files: Vec<FileAggregate> = Vec::new();
    let mut file_index: HashMap<String, usize> = HashMap::new();
    let mut job_inputs: Vec<Vec<usize>> = vec![Vec::new(); jobs.len()];
    let mut job_outputs: Vec<Vec<usize>> = vec![Vec::new(); jobs.len()];

    let register_file = |raw: &str,
                         produced: bool,
                         consumed: bool,
                         job_index: usize,
                         files: &mut Vec<FileAggregate>,
                         file_index: &mut HashMap<String, usize>|
     -> Option<usize> {
        let path = normalize_path(raw);
        if path.is_empty() || path.starts_with('!') {
            return None;
        }
        let index = match file_index.get(&path) {
            Some(&index) => index,
            None => {
                let index = files.len();
                files.push(FileAggregate {
                    path: path.clone(),
                    produced: false,
                    consumed: false,
                    producers: Vec::new(),
                    consumers: Vec::new(),
                });
                file_index.insert(path, index);
                index
            }
        };
        let entry = &mut files[index];
        entry.produced |= produced;
        entry.consumed |= consumed;
        let list = if produced {
            &mut entry.producers
        } else {
            &mut entry.consumers
        };
        if !list.contains(&job_index) {
            list.push(job_index);
        }
        Some(index)
    };

    for (job_index, job) in jobs.iter().enumerate() {
        let mut inputs = job.inputs.clone();
        inputs.extend(job.critical_inputs.iter().cloned());
        inputs.extend(job.scan_deps.iter().cloned());
        for input in dedupe(inputs) {
            if let Some(index) =
                register_file(&input, false, true, job_index, &mut files, &mut file_index)
            {
                if !job_inputs[job_index].contains(&index) {
                    job_inputs[job_index].push(index);
                }
            }
        }
        for output in dedupe(job.outputs.clone()) {
            if let Some(index) =
                register_file(&output, true, false, job_index, &mut files, &mut file_index)
            {
                if !job_outputs[job_index].contains(&index) {
                    job_outputs[job_index].push(index);
                }
            }
        }
    }

    // Keep the graph bounded while preserving source/artifact files that are
    // directly referenced by the included jobs.
    let file_limit = files.len().min(MAX_GRAPH_FILES);
    let files_truncated = files.len() > file_limit;
    files.truncate(file_limit);
    job_inputs
        .iter_mut()
        .for_each(|list| list.retain(|index| *index < file_limit));
    job_outputs
        .iter_mut()
        .for_each(|list| list.retain(|index| *index < file_limit));

    let mut nodes: Vec<PipelineNode> = Vec::new();
    let mut file_node_ids: Vec<String> = Vec::with_capacity(file_limit);
    for (index, file) in files.iter().enumerate() {
        let display = file.path.clone();
        let exists = if is_pattern_or_dynamic(&file.path) {
            None
        } else {
            Some(workspace.join(&file.path).exists())
        };
        let role = match (file.produced, file.consumed) {
            (true, true) => "artifact / input",
            (true, false) => "artifact",
            (false, _) => "input",
        };
        let status = match exists {
            Some(true) => "present",
            Some(false) if file.produced => "not built",
            Some(false) => "missing",
            None => "pattern",
        };
        let mut detail = vec![
            ("Path".to_owned(), file.path.clone()),
            ("Role".to_owned(), role.to_owned()),
            ("On disk".to_owned(), status.to_owned()),
        ];
        if !file.producers.is_empty() {
            let producers = file
                .producers
                .iter()
                .filter_map(|&job| jobs.get(job))
                .map(|job| job.id.clone())
                .collect::<Vec<_>>()
                .join(", ");
            detail.push(("Produced by".to_owned(), producers));
        }
        if !file.consumers.is_empty() {
            let consumers = file
                .consumers
                .iter()
                .filter_map(|&job| jobs.get(job))
                .map(|job| job.id.clone())
                .collect::<Vec<_>>()
                .join(", ");
            detail.push(("Consumed by".to_owned(), consumers));
        }
        let id = format!("file:{index}");
        file_node_ids.push(id.clone());
        nodes.push(PipelineNode {
            id,
            kind: PipelineNodeKind::File {
                produced: file.produced,
            },
            label: display_name(&display),
            subtitle: if file.produced {
                format!("artifact · {status}")
            } else {
                format!("input · {status}")
            },
            detail,
            column: 0,
            row: 0,
            exists,
            missing_inputs: 0,
        });
    }

    let mut missing_inputs_total = 0usize;
    let mut cacheable_jobs = 0usize;
    let mut uncached_jobs = 0usize;
    let mut job_node_ids = Vec::with_capacity(jobs.len());
    for (job_index, job) in jobs.iter().enumerate() {
        let mut missing = 0usize;
        for &file in &job_inputs[job_index] {
            // Artifacts that have not been built yet are expected before a
            // run; only missing source inputs are warnings.
            if !files[file].produced && nodes[file].exists == Some(false) {
                missing += 1;
            }
        }
        missing_inputs_total += missing;
        if job.cacheable {
            cacheable_jobs += 1;
        } else {
            uncached_jobs += 1;
        }
        let subtitle = if missing > 0 {
            if missing == 1 {
                "missing input".to_owned()
            } else {
                format!("{missing} missing inputs")
            }
        } else if job.cacheable {
            "cacheable".to_owned()
        } else {
            "runs every time".to_owned()
        };
        let mut detail = vec![
            ("Job".to_owned(), job.id.clone()),
            ("Command".to_owned(), job.command.display()),
            (
                "Cache".to_owned(),
                if job.cacheable {
                    "enabled".to_owned()
                } else {
                    "disabled (runs every time)".to_owned()
                },
            ),
        ];
        if let Some(name) = &job.name {
            detail.insert(1, ("Name".to_owned(), name.clone()));
        }
        if !job.matrix.is_empty() {
            let matrix = job
                .matrix
                .iter()
                .map(|(key, value)| format!("{key}={value}"))
                .collect::<Vec<_>>()
                .join(", ");
            detail.push(("Matrix".to_owned(), matrix));
        }
        if !job.needs.is_empty() {
            detail.push(("Needs".to_owned(), job.needs.join(", ")));
        }
        if !job.inputs.is_empty() || !job.critical_inputs.is_empty() || !job.scan_deps.is_empty() {
            let mut inputs = job.inputs.clone();
            inputs.extend(job.critical_inputs.iter().cloned());
            inputs.extend(job.scan_deps.iter().cloned());
            detail.push(("Inputs".to_owned(), dedupe(inputs).join(", ")));
        }
        if !job.outputs.is_empty() {
            detail.push(("Outputs".to_owned(), job.outputs.join(", ")));
        }
        if job.timeout_ms > 0 {
            detail.push(("Timeout".to_owned(), format!("{} ms", job.timeout_ms)));
        }
        if job.retries > 0 {
            detail.push(("Retries".to_owned(), job.retries.to_string()));
        }
        detail.push((
            "Resources".to_owned(),
            format!("{} CPU · {} MiB", job.cpu_slots, job.mem_mb),
        ));
        if job.allow_failure {
            detail.push(("Allow failure".to_owned(), "yes".to_owned()));
        }
        if missing > 0 {
            detail.push(("Missing inputs".to_owned(), missing.to_string()));
        }
        let id = format!("job:{job_index}");
        job_node_ids.push(id.clone());
        nodes.push(PipelineNode {
            id,
            kind: PipelineNodeKind::Job {
                cacheable: job.cacheable,
            },
            label: job.id.clone(),
            subtitle,
            detail,
            column: 0,
            row: 0,
            exists: None,
            missing_inputs: missing,
        });
    }

    // Determine which job pairs are already connected through a file, so an
    // explicit `needs` edge does not duplicate that relationship.
    let mut file_connected: HashSet<(usize, usize)> = HashSet::new();
    for file in &files {
        for &producer in &file.producers {
            for &consumer in &file.consumers {
                file_connected.insert((producer, consumer));
            }
        }
    }

    let mut edges: Vec<PipelineEdge> = Vec::new();
    let mut edge_keys: HashSet<(String, String, PipelineEdgeKind)> = HashSet::new();
    let mut push_edge =
        |from: String, to: String, kind: PipelineEdgeKind, edges: &mut Vec<PipelineEdge>| {
            if edge_keys.insert((from.clone(), to.clone(), kind)) {
                edges.push(PipelineEdge { from, to, kind });
            }
        };
    for (job_index, job) in jobs.iter().enumerate() {
        let job_id = job_node_ids[job_index].clone();
        for &file in &job_inputs[job_index] {
            push_edge(
                file_node_ids[file].clone(),
                job_id.clone(),
                PipelineEdgeKind::Input,
                &mut edges,
            );
        }
        for &file in &job_outputs[job_index] {
            push_edge(
                job_id.clone(),
                file_node_ids[file].clone(),
                PipelineEdgeKind::Output,
                &mut edges,
            );
        }
        let mut seen_needs = HashSet::new();
        for need in &job.needs {
            let Some(&needed_index) = job_ids.get(need.as_str()) else {
                // Only possible for jobs dropped after the graph cap.
                continue;
            };
            if !seen_needs.insert(needed_index)
                || file_connected.contains(&(needed_index, job_index))
            {
                continue;
            }
            push_edge(
                job_node_ids[needed_index].clone(),
                job_id.clone(),
                PipelineEdgeKind::Needs,
                &mut edges,
            );
        }
    }

    // Lay out nodes in columns using longest-path layers over the combined
    // file/job DAG. Any remaining cycle (implicit output/input loops) is
    // placed after the acyclic part.
    let mut index_by_id: HashMap<&str, usize> = HashMap::new();
    for (index, node) in nodes.iter().enumerate() {
        index_by_id.insert(node.id.as_str(), index);
    }
    let mut indegree = vec![0usize; nodes.len()];
    let mut outgoing: Vec<Vec<usize>> = vec![Vec::new(); nodes.len()];
    for edge in &edges {
        let (Some(&from), Some(&to)) = (
            index_by_id.get(edge.from.as_str()),
            index_by_id.get(edge.to.as_str()),
        ) else {
            continue;
        };
        outgoing[from].push(to);
        indegree[to] += 1;
    }
    let mut layer = vec![0usize; nodes.len()];
    let mut queue: VecDeque<usize> = indegree
        .iter()
        .enumerate()
        .filter_map(|(index, &degree)| (degree == 0).then_some(index))
        .collect();
    let mut processed = vec![false; nodes.len()];
    while let Some(index) = queue.pop_front() {
        processed[index] = true;
        let next_layer = layer[index] + 1;
        for &next in &outgoing[index] {
            layer[next] = layer[next].max(next_layer);
            indegree[next] -= 1;
            if indegree[next] == 0 {
                queue.push_back(next);
            }
        }
    }
    let max_layer = layer.iter().copied().max().unwrap_or(0);
    for (index, node) in nodes.iter_mut().enumerate() {
        if !processed[index] {
            // Cycle fallback: place it one column after the acyclic part.
            layer[index] = max_layer + 1;
        }
        node.column = layer[index];
    }
    let columns = nodes.iter().map(|node| node.column + 1).max().unwrap_or(0);
    // Columns list source files first (ordered by their first consuming job),
    // then jobs in manifest order, then artifacts (ordered by producer).
    let mut column_entries: Vec<Vec<usize>> = vec![Vec::new(); columns];
    for index in 0..nodes.len() {
        column_entries[nodes[index].column].push(index);
    }
    for entries in column_entries.iter_mut() {
        entries.sort_by_key(|&index| {
            if nodes[index].is_job() {
                (0usize, index)
            } else {
                let file_index = nodes[index]
                    .id
                    .strip_prefix("file:")
                    .and_then(|raw| raw.parse::<usize>().ok())
                    .unwrap_or(usize::MAX);
                let first_job = files
                    .get(file_index)
                    .map(|file| {
                        file.producers
                            .iter()
                            .chain(file.consumers.iter())
                            .copied()
                            .min()
                            .unwrap_or(usize::MAX)
                    })
                    .unwrap_or(usize::MAX);
                (1usize, first_job * 1024 + file_index)
            }
        });
        for (row, &index) in entries.iter().enumerate() {
            nodes[index].row = row;
        }
    }

    let present_files = files
        .iter()
        .enumerate()
        .filter(|(index, _)| nodes[*index].exists == Some(true))
        .count();
    let missing_files = files
        .iter()
        .enumerate()
        .filter(|(index, file)| !file.produced && nodes[*index].exists == Some(false))
        .count();

    PipelineGraph {
        name: manifest.name.clone(),
        cache_dir: manifest.cache_dir.clone(),
        remote_cache: manifest.remote_cache.clone(),
        verify_inputs: manifest.verify_inputs.clone(),
        nodes,
        edges,
        columns,
        total_jobs: manifest.jobs.len(),
        cacheable_jobs,
        uncached_jobs,
        file_count: files.len(),
        present_files,
        missing_files,
        missing_inputs: missing_inputs_total,
        truncated: truncated || files_truncated,
    }
}

/// Reads `fastci.json` from a workspace root and builds its graph.
/// Returns `Ok(None)` when the manifest does not exist.
pub fn load_graph(workspace: &Path) -> Result<Option<PipelineGraph>, String> {
    let manifest_path = workspace.join("fastci.json");
    if !manifest_path.is_file() {
        return Ok(None);
    }
    let text = std::fs::read_to_string(&manifest_path)
        .map_err(|error| format!("could not read fastci.json: {error}"))?;
    let manifest = parse_manifest(&text)?;
    Ok(Some(build_graph(&manifest, workspace)))
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::fs;

    fn temp_workspace(label: &str) -> std::path::PathBuf {
        let unique = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let dir = std::env::temp_dir().join(format!(
            "fastci-pipeline-{label}-{}-{unique}",
            std::process::id()
        ));
        fs::create_dir_all(&dir).unwrap();
        dir
    }

    #[test]
    fn parses_matrix_dependencies_and_cache_defaults() {
        let manifest = parse_manifest(
            r#"{
                "name": "demo",
                "cache_dir": ".fastci/cache",
                "jobs": [
                    {
                        "id": "compile-${matrix.src}",
                        "matrix": {"src": ["a", "b"]},
                        "cmd": ["cc", "-c", "${matrix.src}.c"],
                        "inputs": ["${matrix.src}.c"],
                        "outputs": ["${matrix.src}.o"]
                    },
                    {
                        "id": "link",
                        "needs": ["compile-a", "compile-b"],
                        "cmd": ["cc", "a.o", "b.o", "-o", "app"],
                        "inputs": ["a.o", "b.o"],
                        "outputs": ["app"]
                    },
                    {
                        "id": "test",
                        "needs": ["link"],
                        "shell": "./app",
                        "cache": false
                    }
                ]
            }"#,
        )
        .unwrap();
        assert_eq!(manifest.name.as_deref(), Some("demo"));
        assert_eq!(manifest.jobs.len(), 4);
        assert_eq!(manifest.jobs[0].id, "compile-a");
        assert_eq!(manifest.jobs[1].id, "compile-b");
        assert!(manifest.jobs[0].cacheable);
        assert_eq!(
            manifest.jobs[0].matrix.get("src").map(String::as_str),
            Some("a")
        );
        let test = manifest.jobs.last().unwrap();
        assert_eq!(test.command, JobCommand::Shell("./app".into()));
        assert!(!test.cacheable);
        let link = manifest.jobs.iter().find(|job| job.id == "link").unwrap();
        assert_eq!(link.needs, vec!["compile-a", "compile-b"]);
    }

    #[test]
    fn rejects_invalid_manifests() {
        assert!(parse_manifest("not json").is_err());
        assert!(parse_manifest("{}").is_err());
        assert!(parse_manifest(r#"{"jobs":[]}"#).is_err());
        assert!(parse_manifest(r#"{"jobs":[{"id":"a"}]}"#).is_err());
        assert!(parse_manifest(r#"{"jobs":[{"id":"a","cmd":["x"],"shell":"x"}]}"#).is_err());
        assert!(
            parse_manifest(r#"{"jobs":[{"id":"a","cmd":["x"],"needs":["missing"]}]}"#).is_err()
        );
        assert!(parse_manifest(
            r#"{"jobs":[
                {"id":"a","cmd":["x"],"needs":["b"]},
                {"id":"b","cmd":["x"],"needs":["a"]}
            ]}"#
        )
        .is_err());
        assert!(parse_manifest(
            r#"{"jobs":[{"id":"${matrix.x}","matrix":{"x":["a","a"]},"cmd":["x"]}]}"#
        )
        .is_err());
        assert!(parse_manifest(r#"{"jobs":[{"id":"a","cmd":["x"],"matrix":{"x":[]}}]}"#).is_err());
    }

    #[test]
    fn builds_graph_with_files_jobs_layers_and_presence() {
        let root = temp_workspace("graph");
        fs::write(root.join("main.c"), "int main(){}").unwrap();
        fs::write(root.join("util.c"), "").unwrap();
        fs::write(root.join("app"), "binary").unwrap();
        let manifest = parse_manifest(
            r#"{
                "name": "small",
                "cache_dir": ".fastci/cache",
                "jobs": [
                    {
                        "id": "compile-main",
                        "cmd": ["cc", "-c", "main.c"],
                        "inputs": ["main.c"],
                        "outputs": ["main.o"]
                    },
                    {
                        "id": "compile-util",
                        "cmd": ["cc", "-c", "util.c"],
                        "inputs": ["util.c"],
                        "outputs": ["util.o"]
                    },
                    {
                        "id": "link",
                        "needs": ["compile-main", "compile-util"],
                        "cmd": ["cc", "main.o", "util.o", "-o", "app"],
                        "inputs": ["main.o", "util.o"],
                        "outputs": ["app"]
                    },
                    {
                        "id": "test",
                        "needs": ["link"],
                        "cmd": ["./app"],
                        "cache": false
                    }
                ]
            }"#,
        )
        .unwrap();
        let graph = build_graph(&manifest, &root);
        assert_eq!(graph.name.as_deref(), Some("small"));
        assert_eq!(graph.total_jobs, 4);
        assert_eq!(graph.cacheable_jobs, 3);
        assert_eq!(graph.uncached_jobs, 1);
        assert!(!graph.truncated);
        assert_eq!(graph.file_count, 5);
        // main.c, util.c and app present; main.o/util.o are artifacts not built
        // yet and therefore do not count as missing source inputs.
        assert_eq!(graph.present_files, 3);
        assert_eq!(graph.missing_files, 0);
        assert_eq!(graph.missing_inputs, 0);

        let node_id = |label: &str, job: bool| -> String {
            graph
                .nodes
                .iter()
                .find(|node| node.label == label && node.is_job() == job)
                .unwrap()
                .id
                .clone()
        };
        let main_o = node_id("main.o", false);
        assert_eq!(
            graph.node(&main_o).unwrap().subtitle,
            "artifact · not built"
        );
        let util_o = node_id("util.o", false);
        let link = node_id("link", true);
        let test = node_id("test", true);
        let compile_main = node_id("compile-main", true);
        assert!(graph
            .edges
            .iter()
            .any(|edge| edge.from == main_o && edge.to == link));
        assert!(graph
            .edges
            .iter()
            .any(|edge| edge.from == util_o && edge.to == link));
        // `link` needs compile-main, but they are already connected through main.o.
        assert!(!graph.edges.iter().any(|edge| edge.from == compile_main
            && edge.to == link
            && edge.kind == PipelineEdgeKind::Needs));
        assert!(graph.edges.iter().any(|edge| edge.from == link
            && edge.to == test
            && edge.kind == PipelineEdgeKind::Needs));

        let column = |id: &str| graph.node(id).unwrap().column;
        let main_c = node_id("main.c", false);
        assert_eq!(column(&main_c), 0);
        assert_eq!(column(&compile_main), 1);
        assert_eq!(column(&main_o), 2);
        assert_eq!(column(&link), 3);
        assert_eq!(column(&test), 4);
        assert_eq!(graph.columns, 5);
        assert_eq!(graph.connected_to(&link).len(), 5);

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn marks_missing_inputs_and_missing_manifest() {
        let root = temp_workspace("missing");
        let manifest = parse_manifest(
            r#"{"jobs":[{"id":"build","cmd":["cc","gone.c"],"inputs":["gone.c","*.h"],"outputs":["out"]}]}"#,
        )
        .unwrap();
        let graph = build_graph(&manifest, &root);
        let job = graph.nodes.iter().find(|node| node.is_job()).unwrap();
        assert_eq!(job.missing_inputs, 1);
        assert_eq!(job.subtitle, "missing input");
        let pattern = graph.nodes.iter().find(|node| node.label == "*.h").unwrap();
        assert_eq!(pattern.exists, None);
        assert_eq!(pattern.subtitle, "input · pattern");
        assert_eq!(load_graph(&root).unwrap(), None);
        assert!(load_graph(&root).unwrap().is_none());
        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn parses_refined_init_manifests_with_globs_and_kernel_build() {
        let root = temp_workspace("refined");
        for dir in ["arch", "kernel", "scripts", "include"] {
            fs::create_dir_all(root.join(dir)).unwrap();
        }
        fs::write(root.join("Makefile"), "VERSION = 6\n").unwrap();
        fs::write(root.join("Kconfig"), "").unwrap();

        let kernel = parse_manifest(
            r#"{
                "version": "1",
                "name": "fastci-pipeline",
                "cache_dir": ".fastci/cache",
                "jobs": [{
                    "id": "linux-kernel-build",
                    "shell": "make O=.fastci-kernel-build defconfig && make O=.fastci-kernel-build -j$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)",
                    "inputs": [
                        "Makefile", "Kconfig", "arch", "kernel", "scripts", "include"
                    ],
                    "outputs": [".fastci-kernel-build"],
                    "lang": "c"
                }]
            }"#,
        )
        .unwrap();
        assert_eq!(kernel.jobs.len(), 1);
        assert!(kernel.jobs[0].cacheable);
        assert_eq!(kernel.jobs[0].outputs, vec![".fastci-kernel-build"]);
        let kernel_graph = build_graph(&kernel, &root);
        assert_eq!(kernel_graph.total_jobs, 1);
        assert_eq!(kernel_graph.cacheable_jobs, 1);
        assert_eq!(kernel_graph.missing_inputs, 0);
        assert!(kernel_graph
            .nodes
            .iter()
            .any(|node| node.label == ".fastci-kernel-build" && !node.is_job()));

        let refined = parse_manifest(
            r#"{
                "version": "1",
                "jobs": [
                    {
                        "id": "rust-build",
                        "shell": "cargo build --release",
                        "inputs": [
                            "**/Cargo.toml", "Cargo.lock", "**/*.rs", "!**/target/**"
                        ],
                        "outputs": ["target/release"],
                        "lang": "rust"
                    },
                    {
                        "id": "python-test",
                        "shell": "pytest -q",
                        "inputs": [
                            "pyproject.toml", "**/*.py", "!**/__pycache__/**", "!**/.venv/**"
                        ],
                        "lang": "python"
                    },
                    {
                        "id": "java-build",
                        "shell": "mvn -B -T 1C test-compile",
                        "inputs": ["pom.xml", "**/*.java", "!**/target/**"],
                        "outputs": ["target"],
                        "lang": "java"
                    }
                ]
            }"#,
        )
        .unwrap();
        assert_eq!(refined.jobs.len(), 3);
        assert!(refined.jobs.iter().all(|job| job.cacheable));
        assert_eq!(refined.jobs[2].outputs, vec!["target"]);
        let refined_graph = build_graph(&refined, &root);
        assert_eq!(refined_graph.total_jobs, 3);
        assert_eq!(refined_graph.cacheable_jobs, 3);
        // Literal ``Cargo.lock``, ``pyproject.toml`` and ``pom.xml`` are absent;
        // glob and negation patterns do not count as missing literal inputs.
        assert_eq!(refined_graph.missing_inputs, 3);
        assert!(refined_graph
            .nodes
            .iter()
            .any(|node| node.label == "*.rs" && !node.is_job() && node.exists.is_none()));
        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn graph_is_bounded_for_large_manifests() {
        let mut jobs = Vec::new();
        for index in 0..(MAX_GRAPH_JOBS + 5) {
            jobs.push(serde_json::json!({
                "id": format!("job-{index}"),
                "cmd": ["true"],
                "cache": false
            }));
        }
        let manifest = parse_manifest(&serde_json::json!({"jobs": jobs}).to_string()).unwrap();
        let graph = build_graph(&manifest, Path::new("."));
        assert!(graph.truncated);
        assert_eq!(graph.total_jobs, MAX_GRAPH_JOBS + 5);
        assert_eq!(graph.nodes.len(), MAX_GRAPH_JOBS);
    }

    #[test]
    fn max_schema_manifest_is_parsed_and_graphed_within_bounds() {
        let mut jobs = Vec::with_capacity(1024);
        for index in 0..1024 {
            let mut job = serde_json::json!({
                "id": format!("job-{index:04}"),
                "cmd": ["cc", "-c", format!("src/{index}.c")],
                "inputs": [format!("src/{index}.c")],
                "outputs": [format!("out/{index}.o")]
            });
            if index > 0 {
                job["needs"] = serde_json::json!([format!("job-{:04}", index - 1)]);
            }
            jobs.push(job);
        }
        let text = serde_json::json!({"name": "huge", "jobs": jobs}).to_string();
        let started = std::time::Instant::now();
        let manifest = parse_manifest(&text).unwrap();
        assert_eq!(manifest.jobs.len(), 1024);
        let graph = build_graph(&manifest, Path::new("."));
        let elapsed = started.elapsed();
        assert!(graph.truncated);
        assert_eq!(graph.total_jobs, 1024);
        assert_eq!(
            graph.nodes.iter().filter(|node| node.is_job()).count(),
            MAX_GRAPH_JOBS
        );
        assert!(graph.nodes.len() <= MAX_GRAPH_JOBS + MAX_GRAPH_FILES);
        assert_eq!(graph.nodes.len(), MAX_GRAPH_JOBS + MAX_GRAPH_FILES);
        assert!(graph.edges.len() < 2000);
        assert!(
            elapsed < std::time::Duration::from_secs(5),
            "parsing + graphing 1024 jobs took {elapsed:?}"
        );
        eprintln!(
            "1024-job manifest parsed and graphed in {elapsed:?}: {} nodes, {} edges",
            graph.nodes.len(),
            graph.edges.len()
        );
    }

    #[test]
    fn matches_cli_manifest_matrix_suffix_integers_and_jobs_map() {
        let manifest = parse_manifest(
            r#"{
                "jobs": {
                    "build": {
                        "matrix": {"arch": ["x86", "arm"], "level": [1, 2]},
                        "cmd": ["cc", "-DLEVEL=${matrix.level}", "${matrix.arch}.c"],
                        "inputs": ["${matrix.arch}.c"]
                    },
                    "link": {
                        "id": "link-all",
                        "needs": [
                            "build-x86-1", "build-x86-2",
                            "build-arm-1", "build-arm-2"
                        ],
                        "cmd": ["cc", "-o", "app"]
                    }
                }
            }"#,
        )
        .unwrap();
        let ids: Vec<&str> = manifest.jobs.iter().map(|job| job.id.as_str()).collect();
        assert_eq!(
            ids,
            vec![
                "build-x86-1",
                "build-x86-2",
                "build-arm-1",
                "build-arm-2",
                "link-all"
            ]
        );
        assert_eq!(
            manifest.jobs[0].command,
            JobCommand::Direct(vec![
                "cc".into(),
                "-DLEVEL=1".into(),
                "x86.c".into()
            ])
        );
        assert_eq!(manifest.jobs[0].matrix.get("level").map(String::as_str), Some("1"));
        assert_eq!(manifest.jobs[4].needs.len(), 4);

        // An explicit matrix variable in the id is not auto-suffixed.
        let manifest = parse_manifest(
            r#"{"jobs": [{"id": "build-${matrix.arch}", "matrix": {"arch": ["x86", "arm"]}, "cmd": ["x"]}]}"#,
        )
        .unwrap();
        assert_eq!(
            manifest
                .jobs
                .iter()
                .map(|job| job.id.as_str())
                .collect::<Vec<_>>(),
            vec!["build-x86", "build-arm"]
        );
    }
}
