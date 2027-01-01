mod common;

use std::env;
use std::fs;
use std::path::PathBuf;
use std::thread;
use std::time::{Duration, Instant};

use common::{
    busy_process_spec, cleanup_dir, collected_output, descendant_pipe_holder_spec,
    descendant_timeout_spec, echo_both_spec, echo_literal_spec, exit_7_spec, long_process_spec,
    scratch_and_env_spec, scratch_only_spec, start_test_server, start_test_server_with,
    test_worker_config, wait_for_job_result, wait_for_worker, wait_until, EventLog, WorkerGuard,
};
use worker_net::{Error, JobSpec, OutputStream, ServerEvent, WorkerRole};

fn finished_worker_id(events: &EventLog, job_id: &str) -> String {
    match events.wait_for(
        Duration::from_secs(2),
        |event| matches!(event, ServerEvent::JobFinished { job_id: id, .. } if id == job_id),
    ) {
        Some(ServerEvent::JobFinished { worker_id, .. }) => worker_id,
        _ => panic!("missing JobFinished for {job_id}"),
    }
}

#[test]
fn compile_job_streams_stdout_and_stderr_and_finishes() {
    let test = start_test_server();
    let config = test_worker_config(
        test.addr,
        &test.server.pairing_code(),
        "compile-worker",
        vec![WorkerRole::Compile],
    );
    let worker_id = config.worker_id.clone();
    let work_dir = config.work_dir.clone();
    let guard = WorkerGuard::spawn(config);
    wait_for_worker(&test, &worker_id, Duration::from_secs(5));

    let spec = echo_both_spec(
        WorkerRole::Compile,
        "compile-stdout-marker",
        "compile-stderr-marker",
    );
    let job_id = test
        .server
        .dispatch_job(&worker_id, spec)
        .expect("dispatch compile job");
    let result = wait_for_job_result(&test.events, &job_id, Duration::from_secs(10));

    assert_eq!(result.job_id, job_id);
    assert!(result.is_success(), "job should succeed: {result:?}");
    assert_eq!(result.exit_code, Some(0));
    assert!(!result.timed_out);
    assert!(!result.output_truncated);
    assert!(result.error.is_none());
    assert!(result.duration_ms < 5_000);

    let events = test.events.snapshot();
    let started_index = events
        .iter()
        .position(|event| {
            matches!(
                event,
                ServerEvent::JobStarted { job_id: id, worker_id: worker, role: WorkerRole::Compile, .. }
                    if id == &job_id && worker == &worker_id
            )
        })
        .expect("JobStarted event");
    let finished_index = events
        .iter()
        .position(
            |event| matches!(event, ServerEvent::JobFinished { job_id: id, .. } if id == &job_id),
        )
        .expect("JobFinished event");
    assert!(started_index < finished_index);
    let output_indices: Vec<usize> = events
        .iter()
        .enumerate()
        .filter_map(|(index, event)| match event {
            ServerEvent::JobOutput { job_id: id, .. } if id == &job_id => Some(index),
            _ => None,
        })
        .collect();
    assert!(
        !output_indices.is_empty(),
        "expected streaming JobOutput events"
    );
    assert!(output_indices
        .iter()
        .all(|index| *index > started_index && *index < finished_index));

    let stdout = collected_output(&test.events, &job_id, OutputStream::Stdout);
    let stderr = collected_output(&test.events, &job_id, OutputStream::Stderr);
    assert!(
        stdout.contains("compile-stdout-marker"),
        "stdout missing marker: {stdout:?}"
    );
    assert!(
        stderr.contains("compile-stderr-marker"),
        "stderr missing marker: {stderr:?}"
    );

    let snapshot = test.server.worker(&worker_id).expect("worker snapshot");
    assert!(!snapshot.busy);
    assert!(snapshot.current_job.is_none());
    assert_eq!(snapshot.jobs_succeeded, 1);
    assert_eq!(snapshot.jobs_failed, 0);
    assert_eq!(snapshot.jobs_timed_out, 0);
    assert_eq!(snapshot.jobs_rejected, 0);

    // The per-job scratch directory is removed after completion, leaving the
    // configured work_dir empty.
    assert!(work_dir.exists(), "work_dir should have been created");
    assert_eq!(
        fs::read_dir(&work_dir).unwrap().count(),
        0,
        "scratch directories must be cleaned up"
    );

    guard.stop().expect("worker stops");
    cleanup_dir(&work_dir);
}

#[test]
fn dispatch_enforces_roles_and_matches_idle_workers() {
    let test = start_test_server();
    let code = test.server.pairing_code();

    let compile_config =
        test_worker_config(test.addr, &code, "compile-a", vec![WorkerRole::Compile]);
    let compile_id = compile_config.worker_id.clone();
    let compile_dir = compile_config.work_dir.clone();
    let compile_guard = WorkerGuard::spawn(compile_config);

    let publish_config =
        test_worker_config(test.addr, &code, "publish-a", vec![WorkerRole::Publish]);
    let publish_id = publish_config.worker_id.clone();
    let publish_dir = publish_config.work_dir.clone();
    let publish_guard = WorkerGuard::spawn(publish_config);

    wait_for_worker(&test, &compile_id, Duration::from_secs(5));
    wait_for_worker(&test, &publish_id, Duration::from_secs(5));

    let compile_spec = echo_both_spec(WorkerRole::Compile, "compile-role-out", "compile-role-err");
    let publish_spec = echo_both_spec(WorkerRole::Publish, "publish-role-out", "publish-role-err");

    // Role mismatches are rejected before anything is sent or marked busy.
    match test.server.dispatch_job(&compile_id, publish_spec.clone()) {
        Err(Error::RoleMismatch { worker_id, role }) => {
            assert_eq!(worker_id, compile_id);
            assert_eq!(role, WorkerRole::Publish);
        }
        other => panic!("expected RoleMismatch, got {other:?}"),
    }
    match test.server.dispatch_job(&publish_id, compile_spec.clone()) {
        Err(Error::RoleMismatch { worker_id, role }) => {
            assert_eq!(worker_id, publish_id);
            assert_eq!(role, WorkerRole::Compile);
        }
        other => panic!("expected RoleMismatch, got {other:?}"),
    }
    for worker_id in [&compile_id, &publish_id] {
        let snapshot = test.server.worker(worker_id).expect("worker snapshot");
        assert!(!snapshot.busy);
        assert!(snapshot.current_job.is_none());
        assert_eq!(snapshot.jobs_succeeded, 0);
        assert_eq!(snapshot.jobs_failed, 0);
        assert_eq!(snapshot.jobs_rejected, 0);
    }
    assert_eq!(
        test.events
            .count(|event| matches!(event, ServerEvent::JobStarted { .. })),
        0,
        "role-rejected dispatches must not emit JobStarted"
    );

    // Publish job goes to the publish worker even though the compile worker is
    // idle as well.
    let publish_job = test
        .server
        .dispatch_to_idle(publish_spec)
        .expect("dispatch publish job");
    let publish_result = wait_for_job_result(&test.events, &publish_job, Duration::from_secs(10));
    assert!(publish_result.is_success(), "{publish_result:?}");
    assert_eq!(finished_worker_id(&test.events, &publish_job), publish_id);
    assert!(
        collected_output(&test.events, &publish_job, OutputStream::Stdout)
            .contains("publish-role-out")
    );
    assert!(
        collected_output(&test.events, &publish_job, OutputStream::Stderr)
            .contains("publish-role-err")
    );

    // Compile job goes to the compile worker.
    let compile_job = test
        .server
        .dispatch_to_idle(compile_spec)
        .expect("dispatch compile job");
    let compile_result = wait_for_job_result(&test.events, &compile_job, Duration::from_secs(10));
    assert!(compile_result.is_success(), "{compile_result:?}");
    assert_eq!(finished_worker_id(&test.events, &compile_job), compile_id);
    assert!(
        collected_output(&test.events, &compile_job, OutputStream::Stdout)
            .contains("compile-role-out")
    );

    // A worker advertising both roles executes jobs of either role.
    let both_config = test_worker_config(
        test.addr,
        &code,
        "both-a",
        vec![WorkerRole::Compile, WorkerRole::Publish],
    );
    let both_id = both_config.worker_id.clone();
    let both_dir = both_config.work_dir.clone();
    let both_guard = WorkerGuard::spawn(both_config);
    wait_for_worker(&test, &both_id, Duration::from_secs(5));

    let both_compile_job = test
        .server
        .dispatch_job(
            &both_id,
            echo_both_spec(WorkerRole::Compile, "both-compile", "both-compile-err"),
        )
        .expect("dispatch compile to both-roles worker");
    let result = wait_for_job_result(&test.events, &both_compile_job, Duration::from_secs(10));
    assert!(result.is_success(), "{result:?}");
    assert_eq!(finished_worker_id(&test.events, &both_compile_job), both_id);

    let both_publish_job = test
        .server
        .dispatch_job(
            &both_id,
            echo_both_spec(WorkerRole::Publish, "both-publish", "both-publish-err"),
        )
        .expect("dispatch publish to both-roles worker");
    let result = wait_for_job_result(&test.events, &both_publish_job, Duration::from_secs(10));
    assert!(result.is_success(), "{result:?}");
    assert_eq!(finished_worker_id(&test.events, &both_publish_job), both_id);
    assert!(
        collected_output(&test.events, &both_publish_job, OutputStream::Stdout)
            .contains("both-publish")
    );

    let both_snapshot = test.server.worker(&both_id).expect("both snapshot");
    assert_eq!(
        both_snapshot.roles,
        vec![WorkerRole::Compile, WorkerRole::Publish]
    );
    assert_eq!(both_snapshot.jobs_succeeded, 2);
    assert!(!both_snapshot.busy);

    compile_guard.stop().expect("compile worker stops");
    publish_guard.stop().expect("publish worker stops");
    both_guard.stop().expect("both worker stops");
    cleanup_dir(&compile_dir);
    cleanup_dir(&publish_dir);
    cleanup_dir(&both_dir);
}

#[test]
fn busy_worker_rejects_dispatch_until_idle_again() {
    let test = start_test_server();
    let config = test_worker_config(
        test.addr,
        &test.server.pairing_code(),
        "busy-worker",
        vec![WorkerRole::Compile],
    );
    let worker_id = config.worker_id.clone();
    let work_dir = config.work_dir.clone();
    let guard = WorkerGuard::spawn(config);
    wait_for_worker(&test, &worker_id, Duration::from_secs(5));

    let first_job = test
        .server
        .dispatch_to_idle(busy_process_spec(WorkerRole::Compile))
        .expect("dispatch long-running job");

    // While the only compile worker is busy, neither idle routing nor direct
    // addressing may send another job to it.
    let second_spec = echo_both_spec(WorkerRole::Compile, "must-not-run", "must-not-run-err");
    match test.server.dispatch_to_idle(second_spec.clone()) {
        Err(Error::NoEligibleWorker(role)) => assert_eq!(role, WorkerRole::Compile),
        other => panic!("expected NoEligibleWorker, got {other:?}"),
    }
    match test.server.dispatch_job(&worker_id, second_spec.clone()) {
        Err(Error::WorkerBusy { worker_id: id }) => assert_eq!(id, worker_id),
        other => panic!("expected WorkerBusy, got {other:?}"),
    }

    let snapshot = test.server.worker(&worker_id).expect("worker snapshot");
    assert!(snapshot.busy);
    let current = snapshot.current_job.as_ref().expect("current job");
    assert_eq!(current.job_id, first_job);
    assert_eq!(current.role, WorkerRole::Compile);
    assert!(current.started_at_ms > 0);

    let first_result = wait_for_job_result(&test.events, &first_job, Duration::from_secs(10));
    assert!(first_result.is_success(), "{first_result:?}");

    // Once idle again, the worker accepts a new job through idle routing.
    let third_job = test
        .server
        .dispatch_to_idle(echo_both_spec(
            WorkerRole::Compile,
            "after-busy",
            "after-busy-err",
        ))
        .expect("dispatch after idle");
    let third_result = wait_for_job_result(&test.events, &third_job, Duration::from_secs(10));
    assert!(third_result.is_success(), "{third_result:?}");
    assert!(
        collected_output(&test.events, &third_job, OutputStream::Stdout).contains("after-busy")
    );

    assert_eq!(
        test.events
            .count(|event| matches!(event, ServerEvent::JobStarted { .. })),
        2,
        "rejected dispatches must not emit JobStarted or reach the worker"
    );
    assert_eq!(
        test.events.count(|event| matches!(
            event,
            ServerEvent::JobOutput { data, .. } if data.contains("must-not-run")
        )),
        0
    );

    let snapshot = test.server.worker(&worker_id).expect("worker snapshot");
    assert!(!snapshot.busy);
    assert!(snapshot.current_job.is_none());
    assert_eq!(snapshot.jobs_succeeded, 2);
    assert_eq!(snapshot.jobs_rejected, 0);

    guard.stop().expect("worker stops");
    cleanup_dir(&work_dir);
}

#[test]
fn non_zero_exit_spawn_failure_and_empty_program_behavior() {
    let test = start_test_server();
    let config = test_worker_config(
        test.addr,
        &test.server.pairing_code(),
        "failure-worker",
        vec![WorkerRole::Compile],
    );
    let worker_id = config.worker_id.clone();
    let work_dir = config.work_dir.clone();
    let guard = WorkerGuard::spawn(config);
    wait_for_worker(&test, &worker_id, Duration::from_secs(5));

    // Empty / whitespace-only programs are denied synchronously and nothing is sent.
    for program in ["", "   ", "\t\n"] {
        match test
            .server
            .dispatch_job(&worker_id, JobSpec::new(WorkerRole::Compile, program))
        {
            Err(Error::InvalidJob(reason)) => {
                assert!(reason.contains("program must not be empty"), "{reason}")
            }
            other => panic!("expected InvalidJob for {program:?}, got {other:?}"),
        }
    }
    let snapshot = test.server.worker(&worker_id).expect("worker snapshot");
    assert!(!snapshot.busy);
    assert_eq!(snapshot.jobs_succeeded, 0);
    assert_eq!(snapshot.jobs_failed, 0);
    assert_eq!(
        test.events
            .count(|event| matches!(event, ServerEvent::JobStarted { .. })),
        0
    );

    // Non-zero exit code is reported as a failed job (not a transport error).
    let exit_job = test
        .server
        .dispatch_job(&worker_id, exit_7_spec(WorkerRole::Compile))
        .expect("dispatch exit 7 job");
    let exit_result = wait_for_job_result(&test.events, &exit_job, Duration::from_secs(10));
    assert_eq!(exit_result.exit_code, Some(7));
    assert!(!exit_result.is_success());
    assert!(!exit_result.timed_out);
    assert!(exit_result.error.is_none(), "{exit_result:?}");
    let snapshot = test.server.worker(&worker_id).expect("worker snapshot");
    assert_eq!(snapshot.jobs_failed, 1);
    assert_eq!(snapshot.jobs_succeeded, 0);
    assert!(!snapshot.busy);

    // A missing executable is reported as a spawn error with no exit code.
    let mut missing_spec = JobSpec::new(
        WorkerRole::Compile,
        "fastci-worker-net-definitely-missing-binary-xyz",
    );
    missing_spec.timeout_ms = 5_000;
    let missing_job = test
        .server
        .dispatch_job(&worker_id, missing_spec)
        .expect("dispatch missing program");
    let missing_result = wait_for_job_result(&test.events, &missing_job, Duration::from_secs(10));
    assert_eq!(missing_result.exit_code, None);
    assert!(!missing_result.is_success());
    assert!(!missing_result.timed_out);
    assert!(
        missing_result
            .error
            .as_deref()
            .unwrap_or("")
            .contains("failed to spawn"),
        "{missing_result:?}"
    );
    let snapshot = test.server.worker(&worker_id).expect("worker snapshot");
    assert_eq!(snapshot.jobs_failed, 2);
    assert_eq!(snapshot.jobs_timed_out, 0);
    assert!(!snapshot.busy);

    guard.stop().expect("worker stops");
    cleanup_dir(&work_dir);
}

#[test]
fn timed_out_job_is_killed_and_worker_stays_usable() {
    let test = start_test_server();
    let config = test_worker_config(
        test.addr,
        &test.server.pairing_code(),
        "timeout-worker",
        vec![WorkerRole::Compile],
    );
    let worker_id = config.worker_id.clone();
    let work_dir = config.work_dir.clone();
    let guard = WorkerGuard::spawn(config);
    wait_for_worker(&test, &worker_id, Duration::from_secs(5));

    let started = Instant::now();
    let job_id = test
        .server
        .dispatch_job(&worker_id, long_process_spec(WorkerRole::Compile, 150))
        .expect("dispatch long job");
    let result = wait_for_job_result(&test.events, &job_id, Duration::from_secs(5));
    let elapsed = started.elapsed();

    assert!(result.timed_out, "expected timeout: {result:?}");
    assert!(!result.is_success());
    assert!(
        result
            .error
            .as_deref()
            .unwrap_or("")
            .contains("timed out after 150 ms"),
        "{result:?}"
    );
    assert!(result.duration_ms >= 100, "duration too short: {result:?}");
    assert!(
        elapsed < Duration::from_secs(4),
        "killing a timed-out process took too long: {elapsed:?}"
    );

    let snapshot = test.server.worker(&worker_id).expect("worker snapshot");
    assert!(!snapshot.busy);
    assert!(snapshot.current_job.is_none());
    assert_eq!(snapshot.jobs_timed_out, 1);
    assert_eq!(snapshot.jobs_failed, 0);
    assert_eq!(snapshot.jobs_succeeded, 0);

    // The worker session survived the kill and still executes follow-up jobs.
    let follow_up = test
        .server
        .dispatch_job(
            &worker_id,
            echo_both_spec(WorkerRole::Compile, "alive-after-timeout", "alive-err"),
        )
        .expect("dispatch follow-up job");
    let result = wait_for_job_result(&test.events, &follow_up, Duration::from_secs(10));
    assert!(result.is_success(), "{result:?}");
    assert!(
        collected_output(&test.events, &follow_up, OutputStream::Stdout)
            .contains("alive-after-timeout")
    );
    let snapshot = test.server.worker(&worker_id).expect("worker snapshot");
    assert_eq!(snapshot.jobs_succeeded, 1);
    assert_eq!(snapshot.jobs_timed_out, 1);
    assert!(!snapshot.busy);

    guard.stop().expect("worker stops");
    cleanup_dir(&work_dir);
}

#[test]
fn timeout_kills_descendants_holding_output_pipes() {
    let test = start_test_server();
    let config = test_worker_config(
        test.addr,
        &test.server.pairing_code(),
        "tree-timeout-worker",
        vec![WorkerRole::Compile],
    );
    let worker_id = config.worker_id.clone();
    let work_dir = config.work_dir.clone();
    let guard = WorkerGuard::spawn(config);
    wait_for_worker(&test, &worker_id, Duration::from_secs(5));

    let started = Instant::now();
    let job_id = test
        .server
        .dispatch_job(
            &worker_id,
            descendant_timeout_spec(WorkerRole::Compile, 400),
        )
        .expect("dispatch job with descendant");
    let result = wait_for_job_result(&test.events, &job_id, Duration::from_secs(5));
    let elapsed = started.elapsed();

    assert!(result.timed_out, "expected timeout: {result:?}");
    assert!(
        elapsed < Duration::from_secs(4),
        "descendant kept the timed-out job alive: {elapsed:?}"
    );
    let snapshot = test.server.worker(&worker_id).expect("worker snapshot");
    assert!(!snapshot.busy);
    assert_eq!(snapshot.jobs_timed_out, 1);

    guard.stop().expect("worker stops");
    cleanup_dir(&work_dir);
}

#[test]
fn completed_job_with_background_descendant_finishes_promptly() {
    let test = start_test_server();
    let config = test_worker_config(
        test.addr,
        &test.server.pairing_code(),
        "tree-exit-worker",
        vec![WorkerRole::Compile],
    );
    let worker_id = config.worker_id.clone();
    let work_dir = config.work_dir.clone();
    let guard = WorkerGuard::spawn(config);
    wait_for_worker(&test, &worker_id, Duration::from_secs(5));

    let started = Instant::now();
    let job_id = test
        .server
        .dispatch_job(
            &worker_id,
            descendant_pipe_holder_spec(WorkerRole::Compile, 10_000),
        )
        .expect("dispatch job with background descendant");
    let result = wait_for_job_result(&test.events, &job_id, Duration::from_secs(5));
    let elapsed = started.elapsed();

    assert!(result.is_success(), "job should succeed: {result:?}");
    assert!(!result.timed_out);
    assert!(
        elapsed < Duration::from_secs(4),
        "background descendant delayed JobFinished: {elapsed:?}"
    );
    assert!(
        collected_output(&test.events, &job_id, OutputStream::Stdout).contains("parent-exit"),
        "missing direct child output"
    );
    assert_eq!(
        fs::read_dir(&work_dir).unwrap().count(),
        0,
        "scratch directory must be removed after the job"
    );
    let snapshot = test.server.worker(&worker_id).expect("worker snapshot");
    assert!(!snapshot.busy);
    assert_eq!(snapshot.jobs_succeeded, 1);

    guard.stop().expect("worker stops");
    cleanup_dir(&work_dir);
}

#[test]
fn stopping_worker_during_job_kills_process_cleans_scratch_and_notifies_controller() {
    let test = start_test_server();
    let config = test_worker_config(
        test.addr,
        &test.server.pairing_code(),
        "cancel-worker",
        vec![WorkerRole::Compile],
    );
    let worker_id = config.worker_id.clone();
    let work_dir = config.work_dir.clone();
    let guard = WorkerGuard::spawn(config);
    wait_for_worker(&test, &worker_id, Duration::from_secs(5));

    let job_id = test
        .server
        .dispatch_job(&worker_id, long_process_spec(WorkerRole::Compile, 10_000))
        .expect("dispatch long job");
    assert!(
        test.events
            .wait_for(Duration::from_secs(3), |event| {
                matches!(event, ServerEvent::JobStarted { job_id: id, .. } if id == &job_id)
            })
            .is_some(),
        "JobStarted event"
    );
    // Give the job thread time to create the scratch directory and spawn.
    thread::sleep(Duration::from_millis(80));

    let stop_started = Instant::now();
    guard.stop().expect("worker stops cleanly during a job");
    assert!(
        stop_started.elapsed() < Duration::from_secs(4),
        "stopping a worker with an active job took {:?}",
        stop_started.elapsed()
    );

    // The controller synthesizes a JobFinished error for the vanished worker.
    let result = wait_for_job_result(&test.events, &job_id, Duration::from_secs(3));
    assert!(!result.is_success(), "{result:?}");
    assert!(!result.timed_out, "{result:?}");
    assert!(
        result
            .error
            .as_deref()
            .unwrap_or("")
            .contains("worker disconnected"),
        "{result:?}"
    );
    assert!(
        test.events
            .wait_for(Duration::from_secs(3), |event| {
                matches!(event, ServerEvent::WorkerDisconnected { worker_id: id, .. } if id == &worker_id)
            })
            .is_some(),
        "WorkerDisconnected event"
    );
    assert!(test.server.worker(&worker_id).is_none());
    assert!(
        wait_until(Duration::from_secs(3), || {
            !work_dir.exists()
                || fs::read_dir(&work_dir)
                    .map(|mut entries| entries.next().is_none())
                    .unwrap_or(false)
        }),
        "scratch directory was not removed after cancelling the job"
    );
    cleanup_dir(&work_dir);
}

#[test]
fn jobs_use_fresh_scratch_directories_and_sanitized_environment() {
    let test = start_test_server();
    let config = test_worker_config(
        test.addr,
        &test.server.pairing_code(),
        "sandbox-worker",
        vec![WorkerRole::Compile],
    );
    let worker_id = config.worker_id.clone();
    let work_dir = config.work_dir.clone();
    let guard = WorkerGuard::spawn(config);
    wait_for_worker(&test, &worker_id, Duration::from_secs(5));

    // A secret in the worker's own environment must not reach job processes.
    const SECRET_NAME: &str = "FASTCI_WORKER_NET_TEST_SECRET";
    const SECRET_VALUE: &str = "worker-net-super-secret-value";
    env::set_var(SECRET_NAME, SECRET_VALUE);

    let first_job = test
        .server
        .dispatch_job(
            &worker_id,
            scratch_and_env_spec(WorkerRole::Compile, "explicit-ok"),
        )
        .expect("dispatch env/scratch job");
    let first_result = wait_for_job_result(&test.events, &first_job, Duration::from_secs(10));
    assert!(first_result.is_success(), "{first_result:?}");
    let output = collected_output(&test.events, &first_job, OutputStream::Stdout);
    assert!(
        !output.contains(SECRET_VALUE),
        "worker secret leaked into job environment: {output:?}"
    );
    assert!(
        output.contains("explicit=explicit-ok"),
        "explicit job environment missing: {output:?}"
    );
    #[cfg(not(windows))]
    assert!(output.contains("secret=unset"), "{output:?}");

    let first_line = output
        .lines()
        .next()
        .expect("scratch directory line")
        .trim()
        .to_string();
    let first_scratch = PathBuf::from(&first_line);
    assert!(
        first_scratch
            .file_name()
            .and_then(|name| name.to_str())
            .map(|name| name.starts_with("job-"))
            .unwrap_or(false),
        "unexpected scratch path output: {output:?}"
    );
    let canonical_work_dir = fs::canonicalize(&work_dir).expect("canonical work_dir");
    assert_eq!(
        fs::canonicalize(first_scratch.parent().expect("scratch parent")).unwrap(),
        canonical_work_dir,
        "scratch directory must live directly inside work_dir"
    );
    assert!(
        !first_scratch.exists(),
        "scratch directory should be removed after the job"
    );
    assert_eq!(
        fs::read_dir(&work_dir).unwrap().count(),
        0,
        "work_dir should be empty after cleanup"
    );

    // A second job gets a different fresh scratch directory.
    let second_job = test
        .server
        .dispatch_job(&worker_id, scratch_only_spec(WorkerRole::Compile))
        .expect("dispatch second scratch job");
    let second_result = wait_for_job_result(&test.events, &second_job, Duration::from_secs(10));
    assert!(second_result.is_success(), "{second_result:?}");
    let second_output = collected_output(&test.events, &second_job, OutputStream::Stdout);
    let second_line = second_output
        .lines()
        .next()
        .expect("second scratch directory line")
        .trim()
        .to_string();
    assert_ne!(
        first_line, second_line,
        "each job needs a fresh scratch directory"
    );
    let second_scratch = PathBuf::from(&second_line);
    assert_eq!(
        fs::canonicalize(second_scratch.parent().expect("scratch parent")).unwrap(),
        canonical_work_dir
    );
    assert_eq!(fs::read_dir(&work_dir).unwrap().count(), 0);

    env::remove_var(SECRET_NAME);
    guard.stop().expect("worker stops");
    cleanup_dir(&work_dir);
}

#[test]
fn output_is_truncated_at_controller_and_worker_limits() {
    let long_text = "A".repeat(256);

    // Controller-side relay budget (drops chunks beyond the limit).
    let server_capped = start_test_server_with(|config| {
        config.max_job_output_bytes = 16;
    });
    let config = test_worker_config(
        server_capped.addr,
        &server_capped.server.pairing_code(),
        "controller-cap-worker",
        vec![WorkerRole::Compile],
    );
    let worker_id = config.worker_id.clone();
    let work_dir = config.work_dir.clone();
    let guard = WorkerGuard::spawn(config);
    wait_for_worker(&server_capped, &worker_id, Duration::from_secs(5));

    let job_id = server_capped
        .server
        .dispatch_job(
            &worker_id,
            echo_literal_spec(WorkerRole::Compile, &long_text),
        )
        .expect("dispatch server-capped job");
    let result = wait_for_job_result(&server_capped.events, &job_id, Duration::from_secs(10));
    assert!(
        result.is_success(),
        "truncation must not fail the job: {result:?}"
    );
    assert!(
        result.output_truncated,
        "controller truncation must be reported"
    );
    let stdout = collected_output(&server_capped.events, &job_id, OutputStream::Stdout);
    assert!(
        stdout.len() <= 16,
        "controller relayed {} bytes, limit was 16",
        stdout.len()
    );
    assert!(
        wait_until(Duration::from_secs(3), || {
            server_capped
                .server
                .worker(&worker_id)
                .map(|worker| !worker.busy && worker.jobs_succeeded == 1)
                .unwrap_or(false)
        }),
        "worker snapshot did not settle"
    );
    guard.stop().expect("worker stops");
    cleanup_dir(&work_dir);

    // Worker-side output budget (stops forwarding and flags the result).
    let test = start_test_server();
    let mut config = test_worker_config(
        test.addr,
        &test.server.pairing_code(),
        "worker-cap-worker",
        vec![WorkerRole::Compile],
    );
    config.max_output_bytes = 32;
    let worker_id = config.worker_id.clone();
    let work_dir = config.work_dir.clone();
    let guard = WorkerGuard::spawn(config);
    wait_for_worker(&test, &worker_id, Duration::from_secs(5));

    let job_id = test
        .server
        .dispatch_job(
            &worker_id,
            echo_literal_spec(WorkerRole::Compile, &long_text),
        )
        .expect("dispatch worker-capped job");
    let result = wait_for_job_result(&test.events, &job_id, Duration::from_secs(10));
    assert!(
        result.is_success(),
        "truncation must not fail the job: {result:?}"
    );
    assert!(
        result.output_truncated,
        "worker truncation must be reported"
    );
    let stdout = collected_output(&test.events, &job_id, OutputStream::Stdout);
    assert!(
        stdout.len() <= 32,
        "worker relayed {} bytes, limit was 32",
        stdout.len()
    );
    assert!(!stdout.contains(&long_text));

    guard.stop().expect("worker stops");
    cleanup_dir(&work_dir);
}
