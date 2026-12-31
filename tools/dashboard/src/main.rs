#![cfg_attr(
    all(target_os = "windows", not(debug_assertions)),
    windows_subsystem = "windows"
)]

use std::collections::{BTreeMap, HashSet};
use std::net::{SocketAddr, ToSocketAddrs};
use std::path::PathBuf;
use std::sync::atomic::AtomicBool;
use std::sync::Arc;

use fastci_dashboard::app::DashboardApp;
use fastci_dashboard::gh::{CommandGhRunner, GithubClient};
use fastci_dashboard::{text_input, theme};
use gpui::{
    px, size, AppContext, Bounds, TaskExt, TitlebarOptions, WindowAppearance, WindowBounds,
    WindowOptions,
};
use gpui_platform::application;
use worker_net::{run_worker_observed, WorkerConfig, WorkerEvent, WorkerIdentity, WorkerRole};

fn usage() -> &'static str {
    "FastCi dashboard\n\
     \n\
     USAGE:\n\
     \x20   fastci-dashboard [--help] [--version]\n\
     \x20   fastci-dashboard worker --connect HOST:PORT --code CODE [OPTIONS]\n\
     \n\
     The desktop view shows GitHub Actions runs that use FastCi and the time\n\
     FastCi saved in each run. It uses the github.com accounts already stored in\n\
     the GitHub CLI (`gh auth login`, gh 2.81 or newer). It also contains a\n\
     secure private-LAN worker server; run `fastci-dashboard worker` on another\n\
     machine to pair it as a Compile or Publish worker.\n\
     \n\
     OPTIONS (desktop):\n\
     \x20   -h, --help       Show this help\n\
     \x20   -V, --version    Show the version\n\
     \n\
     WORKER OPTIONS:\n\
     \x20   --connect ADDR   Controller address, IP:PORT (required)\n\
     \x20   --code CODE      Pairing code shown by the controller (required)\n\
     \x20   --name NAME      Display name (default: hostname)\n\
     \x20   --roles LIST     Comma list of roles: compile, publish (default: compile)\n\
     \x20   --capability C   Repeatable capability label (or comma list)\n\
     \x20   --label K=V      Repeatable key=value label\n\
     \x20   --work DIR       Scratch directory (default: .fastci/dashboard-worker)\n\
     \x20   --identity FILE  Worker static key file (default: dashboard config dir)\n\
     \x20   --pin KEY        Pin controller fingerprint or public key, then verify\n\
     \x20                    it matches the fingerprint shown in the dashboard\n\
     \x20   -q, --quiet      Only print connection errors\n"
}

fn worker_usage() -> &'static str {
    "USAGE:\n\
     \x20   fastci-dashboard worker --connect HOST:PORT --code CODE [OPTIONS]\n\
     \n\
     The worker opens one encrypted, authenticated Noise connection to the\n\
     dashboard's worker server (default port 8788) and reconnects with backoff\n\
     if the network drops. Jobs run without a shell in a fresh scratch\n\
     directory with a sanitized environment and a timeout.\n\
     \n\
     OPTIONS:\n\
     \x20   --connect ADDR   Controller address, IP:PORT (required)\n\
     \x20   --code CODE      Pairing code shown by the controller (required)\n\
     \x20   --name NAME      Display name (default: hostname)\n\
     \x20   --roles LIST     Comma list: compile, publish (default: compile)\n\
     \x20   --capability C   Repeatable capability label (or comma list)\n\
     \x20   --label K=V      Repeatable key=value label\n\
     \x20   --work DIR       Scratch directory (default: .fastci/dashboard-worker)\n\
     \x20   --identity FILE  Worker static key file\n\
     \x20   --pin KEY        Pin controller fingerprint (recommended)\n\
     \x20   -q, --quiet      Only print connection errors\n"
}

fn default_hostname() -> String {
    std::env::var("COMPUTERNAME")
        .or_else(|_| std::env::var("HOSTNAME"))
        .ok()
        .filter(|name| !name.trim().is_empty())
        .unwrap_or_else(|| "fastci-worker".to_owned())
}

fn parse_roles(input: &str) -> Result<Vec<WorkerRole>, String> {
    let mut roles = Vec::new();
    for part in input.split(',') {
        let part = part.trim();
        if part.is_empty() {
            continue;
        }
        let role: WorkerRole = part
            .parse()
            .map_err(|_| format!("unknown role '{part}' (expected compile or publish)"))?;
        if !roles.contains(&role) {
            roles.push(role);
        }
    }
    if roles.is_empty() {
        return Err("at least one role is required (compile or publish)".to_owned());
    }
    Ok(roles)
}

fn resolve_address(input: &str) -> Result<SocketAddr, String> {
    let trimmed = input.trim();
    if trimmed.is_empty() {
        return Err("--connect must not be empty".to_owned());
    }
    if trimmed.contains("://") {
        return Err(format!(
            "use IP:PORT without a scheme for --connect, got '{trimmed}'"
        ));
    }
    let mut resolved = trimmed
        .to_socket_addrs()
        .map_err(|error| format!("could not resolve '{trimmed}': {error}"))?;
    resolved
        .next()
        .ok_or_else(|| format!("'{trimmed}' did not resolve to an address"))
}

fn run_worker_cli(args: &[String]) -> i32 {
    let mut connect: Option<String> = None;
    let mut code: Option<String> = None;
    let mut name: Option<String> = None;
    let mut roles_text = "compile".to_owned();
    let mut capabilities: Vec<String> = Vec::new();
    let mut labels: BTreeMap<String, String> = BTreeMap::new();
    let mut work_dir: Option<PathBuf> = None;
    let mut identity_path: Option<PathBuf> = None;
    let mut pin: Option<String> = None;
    let mut quiet = false;

    let mut index = 0;
    while index < args.len() {
        let option = args[index].clone();
        let mut next_value = || -> Result<String, String> {
            index += 1;
            args.get(index)
                .cloned()
                .ok_or_else(|| format!("missing value for {option}"))
        };
        macro_rules! value {
            () => {
                match next_value() {
                    Ok(value) => value,
                    Err(error) => {
                        eprintln!("fastci-dashboard worker: {error}");
                        return 2;
                    }
                }
            };
        }
        match option.as_str() {
            "-h" | "--help" => {
                print!("{}", worker_usage());
                return 0;
            }
            "-q" | "--quiet" => quiet = true,
            "--connect" | "--scheduler" => {
                connect = Some(value!());
            }
            "--code" | "--pairing-code" => {
                code = Some(value!());
            }
            "--name" => {
                name = Some(value!());
            }
            "--roles" | "--role" => {
                roles_text = value!();
            }
            "--capability" | "--capabilities" => {
                let value = value!();
                for item in value.split(',') {
                    let item = item.trim();
                    if !item.is_empty() {
                        capabilities.push(item.to_owned());
                    }
                }
            }
            "--label" => {
                let value = value!();
                let Some((key, label)) = value.split_once('=') else {
                    eprintln!(
                        "fastci-dashboard worker: --label expects KEY=VALUE, got '{value}'"
                    );
                    return 2;
                };
                if key.trim().is_empty() {
                    eprintln!("fastci-dashboard worker: --label key must not be empty");
                    return 2;
                }
                labels.insert(key.trim().to_owned(), label.to_owned());
            }
            "--work" => {
                work_dir = Some(PathBuf::from(value!()));
            }
            "--identity" => {
                identity_path = Some(PathBuf::from(value!()));
            }
            "--pin" | "--server-key" => {
                pin = Some(value!());
            }
            other => {
                eprintln!("fastci-dashboard worker: unknown option '{other}'\n");
                eprint!("{}", worker_usage());
                return 2;
            }
        }
        index += 1;
    }

    let Some(connect) = connect else {
        eprintln!("fastci-dashboard worker: --connect HOST:PORT is required\n");
        eprint!("{}", worker_usage());
        return 2;
    };
    let Some(code) = code else {
        eprintln!("fastci-dashboard worker: --code CODE is required\n");
        eprint!("{}", worker_usage());
        return 2;
    };
    let roles = match parse_roles(&roles_text) {
        Ok(roles) => roles,
        Err(error) => {
            eprintln!("fastci-dashboard worker: {error}");
            return 2;
        }
    };
    let server_addr = match resolve_address(&connect) {
        Ok(address) => address,
        Err(error) => {
            eprintln!("fastci-dashboard worker: {error}");
            return 2;
        }
    };
    let name = name
        .map(|name| name.trim().to_owned())
        .filter(|name| !name.is_empty())
        .unwrap_or_else(default_hostname);
    let work_dir = work_dir.unwrap_or_else(|| {
        std::env::current_dir()
            .unwrap_or_else(|_| PathBuf::from("."))
            .join(".fastci")
            .join("dashboard-worker")
    });
    let identity_path = identity_path.unwrap_or_else(|| {
        theme::config_dir()
            .unwrap_or_else(|| work_dir.clone())
            .join("worker.key")
    });
    let identity = match WorkerIdentity::load_or_create(&identity_path) {
        Ok(identity) => identity,
        Err(error) => {
            eprintln!(
                "fastci-dashboard worker: could not load or create identity at {}: {error}",
                identity_path.display()
            );
            return 1;
        }
    };
    let mut seen = HashSet::new();
    capabilities.retain(|capability| seen.insert(capability.clone()));
    let mut config = match WorkerConfig::new(server_addr, code, name, roles, work_dir) {
        Ok(config) => config,
        Err(error) => {
            eprintln!("fastci-dashboard worker: {error}");
            return 1;
        }
    };
    config = config.with_identity(identity);
    config.capabilities = capabilities;
    config.labels = labels;
    if let Some(pin) = pin {
        config = config.with_pinned_server_key(pin);
    }

    let stop = Arc::new(AtomicBool::new(false));
    let result = run_worker_observed(config, stop, |event| match event {
        WorkerEvent::Connecting { server_addr } => {
            if !quiet {
                eprintln!("Connecting to {server_addr}…");
            }
        }
        WorkerEvent::Connected {
            worker_id,
            worker_name,
            server_fingerprint,
        } => {
            if !quiet {
                eprintln!(
                    "Connected as {worker_name} ({worker_id}); controller fingerprint {server_fingerprint}"
                );
            }
        }
        WorkerEvent::Disconnected { reason } => {
            eprintln!("Connection lost: {reason}");
        }
        WorkerEvent::AttemptFailed { error } => {
            eprintln!("Connection attempt failed: {error}");
        }
        WorkerEvent::ReconnectScheduled { delay_ms } => {
            if !quiet {
                eprintln!("Reconnecting in {delay_ms} ms…");
            }
        }
    });
    match result {
        Ok(()) => 0,
        Err(error) => {
            eprintln!("fastci-dashboard worker: {error}");
            1
        }
    }
}

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    match args.first().map(String::as_str) {
        Some("worker") => std::process::exit(run_worker_cli(&args[1..])),
        Some("-h" | "--help") => {
            print!("{}", usage());
            return;
        }
        Some("-V" | "--version") => {
            println!("fastci-dashboard {}", env!("CARGO_PKG_VERSION"));
            return;
        }
        Some(other) => {
            eprintln!("fastci-dashboard: unknown argument '{other}'\n");
            eprint!("{}", usage());
            std::process::exit(2);
        }
        None => {}
    }

    let theme_override = theme::load_theme_override();
    let client = Arc::new(GithubClient::new(Arc::new(CommandGhRunner::new())));

    application().run(move |cx| {
        if let Some(dark) = theme_override {
            cx.set_window_appearance(Some(if dark {
                WindowAppearance::Dark
            } else {
                WindowAppearance::Light
            }));
        }
        cx.bind_keys(text_input::key_bindings());
        cx.on_window_closed(|cx, _window_id| {
            if cx.windows().is_empty() {
                cx.quit();
            }
        })
        .detach();

        let bounds = Bounds::centered(None, size(px(1280.), px(840.)), cx);
        let options = WindowOptions {
            window_bounds: Some(WindowBounds::Windowed(bounds)),
            window_min_size: Some(size(px(1024.), px(640.))),
            titlebar: Some(TitlebarOptions {
                title: Some("FastCi Dashboard".into()),
                ..Default::default()
            }),
            ..Default::default()
        };
        cx.open_window(options, move |_window, cx| {
            let app = cx.new(|cx| DashboardApp::new(cx, client.clone(), theme_override));
            app.update(cx, |app, cx| app.refresh(cx));
            app
        })
        .detach_and_log_err(cx);
        cx.activate(true);
    });
}
