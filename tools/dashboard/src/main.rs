#![cfg_attr(
    all(target_os = "windows", not(debug_assertions)),
    windows_subsystem = "windows"
)]

use std::sync::Arc;

use fastci_dashboard::app::DashboardApp;
use fastci_dashboard::gh::{CommandGhRunner, GithubClient};
use fastci_dashboard::{text_input, theme};
use gpui::{px, size, AppContext, Bounds, TaskExt, TitlebarOptions, WindowBounds, WindowOptions};
use gpui_platform::application;

fn usage() -> &'static str {
    "FastCi dashboard\n\
     \n\
     USAGE:\n\
     \x20   fastci-dashboard [--help] [--version]\n\
     \n\
     A native desktop view of GitHub Actions runs that use FastCi, and the time\n\
     FastCi saved in each run. It uses the github.com accounts already stored in\n\
     the GitHub CLI (`gh auth login`, gh 2.81 or newer).\n\
     \n\
     OPTIONS:\n\
     \x20   -h, --help       Show this help\n\
     \x20   -V, --version    Show the version\n"
}

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    match args.first().map(String::as_str) {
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
