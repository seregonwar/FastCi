//! FastCi dashboard: a native GPUI app for GitHub Actions runs and the time
//! FastCi saved in them.
//!
//! The crate is split into pure, testable modules (`model`, `log_parser`,
//! `gh`, `format`, `state`, `theme`) and the GPUI front end (`text_input`,
//! `app`, `ui`).

pub mod app;
pub mod avatar;
pub mod fastci_cli;
pub mod fleet;
pub mod format;
pub mod gh;
pub mod icons;
pub mod local_repo;
pub mod log_parser;
pub mod model;
pub mod pipeline;
pub mod state;
pub mod text_input;
pub mod theme;
pub mod ui;
pub(crate) mod ui_fleet;
pub(crate) mod ui_pipeline;
