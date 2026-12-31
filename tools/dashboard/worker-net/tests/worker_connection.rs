mod common;

use std::collections::BTreeMap;
use std::io::{Read, Write};
use std::net::TcpStream;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::{Duration, Instant};

use common::{
    cleanup_dir, echo_both_spec, start_test_server, test_worker_config, wait_for_worker,
    wait_until, EventLog, WorkerGuard,
};
use worker_net::{
    generate_pairing_code, is_valid_pairing_code, run_worker, run_worker_observed,
    run_worker_session, Error, JobSpec, ServerConfig, ServerEvent, ServerIdentity, WorkerConfig,
    WorkerEvent, WorkerRole, MAX_FRAME_LEN,
};

fn raw_response(stream: &mut TcpStream) -> Vec<u8> {
    let mut response = Vec::new();
    let mut buffer = [0u8; 256];
    loop {
        match stream.read(&mut buffer) {
            Ok(0) => break,
            Ok(n) => response.extend_from_slice(&buffer[..n]),
            Err(err) if err.kind() == std::io::ErrorKind::Interrupted => continue,
            Err(_) => break,
        }
    }
    response
}

fn error_text_from_response(response: &[u8]) -> String {
    assert!(response.len() >= 5, "short response: {:?}", response);
    let len = u32::from_be_bytes(response[..4].try_into().unwrap()) as usize;
    assert_eq!(len + 4, response.len(), "unexpected response framing");
    assert_eq!(response[4], 0x7F, "expected handshake error frame");
    String::from_utf8_lossy(&response[5..]).into_owned()
}

#[test]
fn worker_registers_with_pinned_fingerprint_and_registration_fields() {
    let test = start_test_server();
    let code = test.server.pairing_code();
    assert!(is_valid_pairing_code(&code));

    let mut config = test_worker_config(
        test.addr,
        &code,
        "mac-mini-m2",
        vec![WorkerRole::Compile, WorkerRole::Publish],
    );
    config.capabilities = vec!["xcode".to_string(), "rust".to_string()];
    config.labels = BTreeMap::from([
        ("arch".to_string(), "arm64".to_string()),
        ("os".to_string(), "macos".to_string()),
    ]);
    config.pinned_server_key = Some(test.server.fingerprint());
    let worker_id = config.worker_id.clone();
    let worker_fingerprint = config.identity.fingerprint();
    let work_dir = config.work_dir.clone();

    let guard = WorkerGuard::spawn(config);
    let snapshot = wait_for_worker(&test, &worker_id, Duration::from_secs(5));

    assert_eq!(snapshot.id, worker_id);
    assert_eq!(snapshot.name, "mac-mini-m2");
    assert_eq!(
        snapshot.roles,
        vec![WorkerRole::Compile, WorkerRole::Publish]
    );
    // Registration metadata is canonicalized (sorted) by the controller.
    assert_eq!(snapshot.capabilities, vec!["rust", "xcode"]);
    assert_eq!(
        snapshot.labels.get("arch").map(String::as_str),
        Some("arm64")
    );
    assert_eq!(snapshot.labels.get("os").map(String::as_str), Some("macos"));
    assert!(
        snapshot.remote_addr.starts_with("127.0.0.1:"),
        "unexpected remote address {}",
        snapshot.remote_addr
    );
    assert_eq!(snapshot.fingerprint, worker_fingerprint);
    assert!(snapshot.connected_at_ms > 0);
    assert!(snapshot.last_seen_ms >= snapshot.connected_at_ms);
    assert!(!snapshot.busy);
    assert!(snapshot.current_job.is_none());
    assert_eq!(snapshot.jobs_succeeded, 0);
    assert_eq!(snapshot.jobs_failed, 0);
    assert_eq!(snapshot.jobs_timed_out, 0);
    assert_eq!(snapshot.jobs_rejected, 0);

    assert_eq!(test.server.workers().len(), 1);
    assert_eq!(test.server.workers()[0].id, worker_id);

    // Heartbeat pings keep last_seen fresh.
    let first_seen = snapshot.last_seen_ms;
    assert!(
        wait_until(Duration::from_secs(3), || {
            test.server
                .worker(&worker_id)
                .map(|worker| worker.last_seen_ms > first_seen)
                .unwrap_or(false)
        }),
        "worker never answered a heartbeat ping"
    );

    guard.stop().expect("worker stops cleanly");
    assert!(
        wait_until(Duration::from_secs(3), || test
            .server
            .worker(&worker_id)
            .is_none()),
        "worker was not removed after stopping"
    );
    let disconnected = test
        .events
        .wait_for(Duration::from_secs(3), |event| {
            matches!(event, ServerEvent::WorkerDisconnected { worker_id: id, .. } if id == &worker_id)
        })
        .expect("WorkerDisconnected event");
    match disconnected {
        ServerEvent::WorkerDisconnected {
            worker_id: id,
            name,
            reason,
        } => {
            assert_eq!(id, worker_id);
            assert_eq!(name, "mac-mini-m2");
            assert!(!reason.is_empty());
        }
        _ => unreachable!(),
    }
    assert!(test.server.workers().is_empty());
    cleanup_dir(&work_dir);
}

#[test]
fn wrong_pairing_code_is_rejected_cleanly() {
    let test = start_test_server();
    let wrong_code = loop {
        let candidate = generate_pairing_code();
        if candidate != test.server.pairing_code() {
            break candidate;
        }
    };
    let config = test_worker_config(
        test.addr,
        &wrong_code,
        "intruder",
        vec![WorkerRole::Compile],
    );
    let work_dir = config.work_dir.clone();

    let started = Instant::now();
    let result = run_worker_session(&config, Arc::new(AtomicBool::new(false)));
    let elapsed = started.elapsed();
    match result {
        Err(Error::PairingRejected(reason)) => {
            assert!(reason.contains("pairing code"), "reason: {reason}");
        }
        other => panic!("expected PairingRejected, got {other:?}"),
    }
    assert!(
        elapsed < Duration::from_secs(3),
        "wrong pairing code should fail fast, took {elapsed:?}"
    );
    assert!(test.server.workers().is_empty());
    assert!(test.server.is_running());

    let rejected = test
        .events
        .wait_for(Duration::from_secs(3), |event| {
            matches!(event, ServerEvent::PairingRejected { .. })
        })
        .expect("PairingRejected event");
    match rejected {
        ServerEvent::PairingRejected {
            remote_addr,
            reason,
        } => {
            assert!(remote_addr.starts_with("127.0.0.1:"));
            assert!(reason.contains("pairing"), "reason: {reason}");
        }
        _ => unreachable!(),
    }
    assert_eq!(
        test.events
            .count(|event| matches!(event, ServerEvent::WorkerConnected { .. })),
        0
    );
    cleanup_dir(&work_dir);
}

#[test]
fn pairing_code_rotation_rejects_old_code_and_accepts_new_code() {
    let test = start_test_server();
    let old_code = test.server.pairing_code();

    // A worker paired with the old code stays connected across rotation.
    let old_worker_config = test_worker_config(
        test.addr,
        &old_code,
        "existing-worker",
        vec![WorkerRole::Compile],
    );
    let existing_id = old_worker_config.worker_id.clone();
    let existing_dir = old_worker_config.work_dir.clone();
    let existing_guard = WorkerGuard::spawn(old_worker_config);
    wait_for_worker(&test, &existing_id, Duration::from_secs(5));

    let new_code = test.server.rotate_pairing_code().expect("rotate code");
    assert_ne!(old_code, new_code);
    assert!(is_valid_pairing_code(&new_code));
    assert_eq!(test.server.pairing_code(), new_code);
    assert!(
        test.events
            .wait_for(Duration::from_secs(3), |event| {
                matches!(event, ServerEvent::PairingCodeRotated { pairing_code } if pairing_code == &new_code)
            })
            .is_some(),
        "missing PairingCodeRotated event"
    );
    assert!(test.server.worker(&existing_id).is_some());

    // The old code is rejected immediately for new handshakes.
    let stale_config = test_worker_config(
        test.addr,
        &old_code,
        "stale-worker",
        vec![WorkerRole::Compile],
    );
    let stale_dir = stale_config.work_dir.clone();
    let stale_result = run_worker_session(&stale_config, Arc::new(AtomicBool::new(false)));
    assert!(
        matches!(stale_result, Err(Error::PairingRejected(_))),
        "old pairing code should be rejected, got {stale_result:?}"
    );
    assert_eq!(test.server.workers().len(), 1);
    assert!(test.server.worker(&existing_id).is_some());

    // The new code works, including lowercase / omitted dashes normalization.
    let formatted_new = new_code.clone();
    let typed_new = formatted_new
        .chars()
        .filter(|c| *c != '-')
        .collect::<String>()
        .to_lowercase();
    let new_worker_config = test_worker_config(
        test.addr,
        &typed_new,
        "new-worker",
        vec![WorkerRole::Compile],
    );
    let new_id = new_worker_config.worker_id.clone();
    let new_dir = new_worker_config.work_dir.clone();
    let new_guard = WorkerGuard::spawn(new_worker_config);
    wait_for_worker(&test, &new_id, Duration::from_secs(5));
    assert_eq!(test.server.workers().len(), 2);

    existing_guard.stop().expect("existing worker stops");
    new_guard.stop().expect("new worker stops");
    cleanup_dir(&existing_dir);
    cleanup_dir(&stale_dir);
    cleanup_dir(&new_dir);
}

#[test]
fn fingerprint_pin_mismatch_aborts_before_registration() {
    let test = start_test_server();
    let wrong_pin = ServerIdentity::generate()
        .expect("generate other identity")
        .fingerprint();
    let mut config = test_worker_config(
        test.addr,
        &test.server.pairing_code(),
        "pinned-worker",
        vec![WorkerRole::Compile],
    );
    config.pinned_server_key = Some(wrong_pin.clone());
    let work_dir = config.work_dir.clone();

    let started = Instant::now();
    let result = run_worker_session(&config, Arc::new(AtomicBool::new(false)));
    match result {
        Err(Error::FingerprintMismatch { expected, actual }) => {
            assert_eq!(expected, wrong_pin);
            assert_eq!(actual, test.server.fingerprint());
        }
        other => panic!("expected FingerprintMismatch, got {other:?}"),
    }
    assert!(started.elapsed() < Duration::from_secs(3));
    assert!(test.server.workers().is_empty());

    // The controller sees the aborted connection as a failed handshake and
    // never emits WorkerConnected.
    assert!(
        test.events
            .wait_for(Duration::from_secs(3), |event| {
                matches!(event, ServerEvent::PairingRejected { .. })
            })
            .is_some(),
        "expected PairingRejected after aborted handshake"
    );
    assert_eq!(
        test.events
            .count(|event| matches!(event, ServerEvent::WorkerConnected { .. })),
        0
    );

    // An invalid pin is a configuration error and fails without connecting.
    let mut bad_config = test_worker_config(
        test.addr,
        &test.server.pairing_code(),
        "bad-pin-worker",
        vec![WorkerRole::Compile],
    );
    bad_config.pinned_server_key = Some("not-a-valid-pin".to_string());
    let bad_result = run_worker(bad_config, Arc::new(AtomicBool::new(false)));
    assert!(
        matches!(bad_result, Err(Error::InvalidConfig(_))),
        "invalid pin should fail configuration validation, got {bad_result:?}"
    );
    cleanup_dir(&work_dir);
}

#[test]
fn oversized_and_invalid_raw_frames_are_rejected_and_server_stays_healthy() {
    let test = start_test_server();

    // 1. Declared frame length larger than the 1 MiB ceiling.
    let mut raw = TcpStream::connect(test.addr).expect("connect raw");
    raw.set_nodelay(true).unwrap();
    raw.set_read_timeout(Some(Duration::from_secs(3))).unwrap();
    raw.write_all(&((MAX_FRAME_LEN as u32) + 1).to_be_bytes())
        .unwrap();
    raw.flush().unwrap();
    let response = raw_response(&mut raw);
    let text = error_text_from_response(&response);
    assert!(text.contains("frame too large"), "response: {text}");
    drop(raw);
    let rejected = test
        .events
        .wait_for(Duration::from_secs(3), |event| {
            matches!(event, ServerEvent::PairingRejected { reason, .. } if reason.contains("exceeds limit"))
        })
        .expect("PairingRejected for oversized frame");
    match rejected {
        ServerEvent::PairingRejected { reason, .. } => {
            assert!(reason.contains("bytes"), "{reason}");
        }
        _ => unreachable!(),
    }

    // 2. Well-sized frame with an invalid handshake type byte.
    let mut raw = TcpStream::connect(test.addr).expect("connect raw");
    raw.set_nodelay(true).unwrap();
    raw.set_read_timeout(Some(Duration::from_secs(3))).unwrap();
    raw.write_all(&4u32.to_be_bytes()).unwrap();
    raw.write_all(&[0x42, 0x01, 0x02, 0x03]).unwrap();
    raw.flush().unwrap();
    let response = raw_response(&mut raw);
    let text = error_text_from_response(&response);
    assert!(
        text.contains("unexpected handshake frame type"),
        "response: {text}"
    );
    drop(raw);
    assert!(
        test.events
            .wait_for(Duration::from_secs(3), |event| {
                matches!(event, ServerEvent::PairingRejected { reason, .. } if reason.contains("unexpected handshake frame type"))
            })
            .is_some(),
        "PairingRejected for invalid frame type"
    );

    // 3. The listener is still healthy and accepts a legitimate worker.
    assert!(test.server.is_running());
    let config = test_worker_config(
        test.addr,
        &test.server.pairing_code(),
        "after-garbage",
        vec![WorkerRole::Compile],
    );
    let worker_id = config.worker_id.clone();
    let work_dir = config.work_dir.clone();
    let guard = WorkerGuard::spawn(config);
    wait_for_worker(&test, &worker_id, Duration::from_secs(5));
    guard.stop().expect("worker stops");
    cleanup_dir(&work_dir);
}

#[test]
fn worker_reports_disconnect_and_retries_with_backoff_until_stopped() {
    let test = start_test_server();
    let config = test_worker_config(
        test.addr,
        &test.server.pairing_code(),
        "reconnecting-worker",
        vec![WorkerRole::Compile],
    );
    let worker_id = config.worker_id.clone();
    let work_dir = config.work_dir.clone();

    let log: Arc<Mutex<Vec<WorkerEvent>>> = Arc::new(Mutex::new(Vec::new()));
    let log_thread = Arc::clone(&log);
    let stop = Arc::new(AtomicBool::new(false));
    let stop_thread = Arc::clone(&stop);
    let handle = thread::spawn(move || {
        run_worker_observed(config, stop_thread, move |event| {
            log_thread.lock().unwrap().push(event);
        })
    });

    wait_for_worker(&test, &worker_id, Duration::from_secs(5));

    // Stop the controller: the established session ends and the worker keeps
    // retrying with backoff while the stop flag is false.
    test.server.stop();
    assert!(!test.server.is_running());
    assert!(test.server.workers().is_empty());
    assert!(
        wait_until(Duration::from_secs(4), || {
            let events = log.lock().unwrap();
            let disconnected = events
                .iter()
                .any(|event| matches!(event, WorkerEvent::Disconnected { .. }));
            let retries = events
                .iter()
                .filter(|event| matches!(event, WorkerEvent::ReconnectScheduled { .. }))
                .count();
            disconnected && retries >= 2
        }),
        "worker did not report disconnect/reconnect attempts: {:?}",
        log.lock().unwrap()
    );

    let events = log.lock().unwrap().clone();
    let disconnect_index = events
        .iter()
        .position(|event| matches!(event, WorkerEvent::Disconnected { .. }))
        .expect("Disconnected event");
    assert!(
        events[disconnect_index + 1..]
            .iter()
            .any(|event| matches!(event, WorkerEvent::AttemptFailed { .. })),
        "expected failed reconnect attempts after disconnect: {events:?}"
    );
    assert!(events.iter().any(|event| matches!(
        event,
        WorkerEvent::Connected { worker_id: id, .. } if id == &worker_id
    )));

    stop.store(true, Ordering::SeqCst);
    let stop_started = Instant::now();
    let result = handle.join().expect("worker loop thread joins");
    assert!(result.is_ok(), "worker loop returned {result:?}");
    assert!(
        stop_started.elapsed() < Duration::from_secs(3),
        "stop should interrupt backoff quickly"
    );
    cleanup_dir(&work_dir);
}

#[test]
fn server_stop_is_idempotent_and_rejects_new_dispatch() {
    let test = start_test_server();
    let config = test_worker_config(
        test.addr,
        &test.server.pairing_code(),
        "stop-worker",
        vec![WorkerRole::Compile],
    );
    let worker_id = config.worker_id.clone();
    let work_dir = config.work_dir.clone();
    let guard = WorkerGuard::spawn(config);
    wait_for_worker(&test, &worker_id, Duration::from_secs(5));

    let stop_started = Instant::now();
    test.server.stop();
    assert!(
        stop_started.elapsed() < Duration::from_secs(3),
        "server.stop() should be quick with a connected worker"
    );
    assert!(!test.server.is_running());
    assert!(
        test.server.workers().is_empty(),
        "server.stop() must join connection threads that remove workers"
    );
    assert!(
        test.events
            .wait_for(Duration::from_secs(3), |event| {
                matches!(event, ServerEvent::WorkerDisconnected { worker_id: id, .. } if id == &worker_id)
            })
            .is_some(),
        "expected WorkerDisconnected during stop"
    );

    // Calling stop twice is safe.
    test.server.stop();

    let spec: JobSpec = echo_both_spec(WorkerRole::Compile, "never", "never-err");
    let result = test.server.dispatch_to_idle(spec);
    assert!(
        matches!(result, Err(Error::ServerStopped)),
        "dispatch after stop should fail with ServerStopped, got {result:?}"
    );

    guard.stop().expect("worker stops retrying");
    cleanup_dir(&work_dir);
}

#[test]
fn server_stop_is_prompt_with_default_heartbeat_interval() {
    // Default heartbeat is 5 seconds; stop() must wake the monitor immediately
    // instead of waiting for the next heartbeat tick.
    let identity = ServerIdentity::generate().expect("generate identity");
    let (server, _events) =
        worker_net::Server::start(ServerConfig::new("127.0.0.1:0".parse().unwrap(), identity))
            .expect("start default-config server");
    assert!(server.is_running());
    let started = Instant::now();
    server.stop();
    let elapsed = started.elapsed();
    assert!(
        elapsed < Duration::from_secs(1),
        "stop with a 5s heartbeat took {elapsed:?}"
    );
    assert!(!server.is_running());
    assert!(server.workers().is_empty());
}

#[test]
fn invalid_configurations_are_rejected() {
    let test = start_test_server();
    let code = test.server.pairing_code();

    let mut bad_code = test_worker_config(test.addr, &code, "bad-code", vec![WorkerRole::Compile]);
    let bad_dir = bad_code.work_dir.clone();
    bad_code.pairing_code = "too-short".to_string();
    assert!(matches!(
        run_worker(bad_code, Arc::new(AtomicBool::new(false))),
        Err(Error::InvalidConfig(_))
    ));

    let mut no_roles = test_worker_config(test.addr, &code, "no-roles", vec![WorkerRole::Compile]);
    let no_roles_dir = no_roles.work_dir.clone();
    no_roles.roles.clear();
    assert!(matches!(
        run_worker(no_roles, Arc::new(AtomicBool::new(false))),
        Err(Error::InvalidConfig(_))
    ));

    let mut port_zero =
        test_worker_config(test.addr, &code, "port-zero", vec![WorkerRole::Compile]);
    let port_zero_dir = port_zero.work_dir.clone();
    port_zero.server_addr = "127.0.0.1:0".parse().unwrap();
    assert!(matches!(
        run_worker(port_zero, Arc::new(AtomicBool::new(false))),
        Err(Error::InvalidConfig(_))
    ));

    // Server configuration validation: worker_timeout must exceed heartbeat_interval.
    let identity = ServerIdentity::generate().unwrap();
    let mut bad_server = ServerConfig::new("127.0.0.1:0".parse().unwrap(), identity);
    bad_server.heartbeat_interval = Duration::from_millis(500);
    bad_server.worker_timeout = Duration::from_millis(100);
    assert!(matches!(
        worker_net::Server::start(bad_server),
        Err(Error::InvalidConfig(_))
    ));

    // The valid server was never touched by the invalid workers.
    assert!(test.server.workers().is_empty());
    cleanup_dir(&bad_dir);
    cleanup_dir(&no_roles_dir);
    cleanup_dir(&port_zero_dir);
}

// Keep imports used on all platforms (the helper modules use cfg-specific commands).
#[allow(dead_code)]
fn _type_checks(_: &EventLog, _: &WorkerConfig) {}
