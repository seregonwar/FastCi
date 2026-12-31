//! Colour palette and persisted light/dark preference.
//!
//! Colours mirror the FastCi website palette used by the original dashboard.

use std::fs;
use std::path::PathBuf;

/// Colours are stored as RGB hex values and converted with `gpui::rgb` at use
/// sites. Keeping plain integers makes the palette testable without GPUI.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Palette {
    pub dark: bool,
    pub bg: u32,
    pub subtle: u32,
    pub muted: u32,
    pub border: u32,
    pub ink: u32,
    pub ink2: u32,
    pub ink3: u32,
    pub link: u32,
    pub ok: u32,
    pub warn: u32,
    pub bad: u32,
    pub brand: u32,
    pub field: u32,
    pub miss: u32,
    pub none: u32,
    pub hero_text: u32,
    pub bar_hit: u32,
    pub selected_hover: u32,
    pub ok_bg: u32,
    pub warn_bg: u32,
    pub bad_bg: u32,
}

impl Palette {
    pub const fn light() -> Self {
        Self {
            dark: false,
            bg: 0xFFFFFF,
            subtle: 0xFAF4E9,
            muted: 0xF3EADB,
            border: 0xE6DCCB,
            ink: 0x1C1A18,
            ink2: 0x45403A,
            ink3: 0x6C645A,
            link: 0xB53A17,
            ok: 0x1F7A45,
            warn: 0xA85B00,
            bad: 0xB3261E,
            brand: 0xFF805D,
            field: 0xD1441B,
            miss: 0x8C8072,
            none: 0x9C8F7C,
            hero_text: 0xFFFFFF,
            bar_hit: 0xD1441B,
            selected_hover: 0xB83A14,
            ok_bg: 0xE6F2EA,
            warn_bg: 0xF7EEDD,
            bad_bg: 0xF8E7E4,
        }
    }

    pub const fn dark() -> Self {
        Self {
            dark: true,
            bg: 0x1C1A18,
            subtle: 0x26231F,
            muted: 0x332F2A,
            border: 0x3B3630,
            ink: 0xFAF4E9,
            ink2: 0xD8CEBF,
            ink3: 0xA99E8F,
            link: 0xFF9A7D,
            ok: 0x6FD19A,
            warn: 0xF0B45C,
            bad: 0xFF8A80,
            brand: 0xFF805D,
            field: 0xD1441B,
            miss: 0x8F8578,
            none: 0x7A7064,
            hero_text: 0xFFFFFF,
            bar_hit: 0xFF805D,
            selected_hover: 0xB83A14,
            ok_bg: 0x1F3327,
            warn_bg: 0x3A2D1B,
            bad_bg: 0x3D2220,
        }
    }

    pub const fn for_dark(dark: bool) -> Self {
        if dark {
            Self::dark()
        } else {
            Self::light()
        }
    }
}

/// Parses the persisted theme name.
pub fn parse_theme_override(text: &str) -> Option<bool> {
    match text.trim() {
        "dark" => Some(true),
        "light" => Some(false),
        _ => None,
    }
}

pub fn theme_name(dark: bool) -> &'static str {
    if dark {
        "dark"
    } else {
        "light"
    }
}

/// Per-user configuration directory for dashboard preferences and keys.
pub fn config_dir() -> Option<PathBuf> {
    #[cfg(target_os = "windows")]
    {
        std::env::var_os("APPDATA")
            .filter(|value| !value.is_empty())
            .map(|value| PathBuf::from(value).join("fastci-dashboard"))
    }
    #[cfg(target_os = "macos")]
    {
        std::env::var_os("HOME")
            .filter(|value| !value.is_empty())
            .map(|value| {
                PathBuf::from(value)
                    .join("Library")
                    .join("Application Support")
                    .join("fastci-dashboard")
            })
    }
    #[cfg(all(unix, not(target_os = "macos")))]
    {
        std::env::var_os("XDG_CONFIG_HOME")
            .filter(|value| !value.is_empty())
            .map(PathBuf::from)
            .or_else(|| {
                std::env::var_os("HOME")
                    .filter(|value| !value.is_empty())
                    .map(|value| PathBuf::from(value).join(".config"))
            })
            .map(|base| base.join("fastci-dashboard"))
    }
}

fn theme_path() -> Option<PathBuf> {
    config_dir().map(|dir| dir.join("theme"))
}

pub fn load_theme_override() -> Option<bool> {
    let path = theme_path()?;
    let metadata = fs::metadata(&path).ok()?;
    if metadata.len() > 64 {
        return None;
    }
    let text = fs::read_to_string(path).ok()?;
    parse_theme_override(&text)
}

/// Stores the selected theme. I/O errors are intentionally ignored: the
/// dashboard still works when the home/config directory is read-only. The
/// write goes through a temporary file in the same directory and is renamed.
pub fn save_theme_override(dark: bool) {
    let Some(path) = theme_path() else {
        return;
    };
    let Some(parent) = path.parent() else {
        return;
    };
    if fs::create_dir_all(parent).is_err() {
        return;
    }
    let temporary = parent.join(format!(
        ".theme.{}.tmp",
        std::process::id()
    ));
    let content = format!("{}\n", theme_name(dark));
    if fs::write(&temporary, &content).is_ok() {
        if fs::rename(&temporary, &path).is_ok() {
            return;
        }
        let _ = fs::remove_file(&temporary);
    }
    let _ = fs::write(&path, content);
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn palettes_have_distinct_light_and_dark_surfaces() {
        let light = Palette::light();
        let dark = Palette::dark();
        assert!(!light.dark);
        assert!(dark.dark);
        assert_ne!(light.bg, dark.bg);
        assert_ne!(light.ink, dark.ink);
        assert_eq!(light.brand, dark.brand);
        assert_eq!(light.field, dark.field);
        assert_eq!(Palette::for_dark(false), light);
        assert_eq!(Palette::for_dark(true), dark);
    }

    #[test]
    fn theme_names_round_trip() {
        for dark in [true, false] {
            let name = theme_name(dark);
            assert_eq!(parse_theme_override(name), Some(dark));
            assert_eq!(parse_theme_override(&format!("{name}\r\n")), Some(dark));
        }
        assert_eq!(parse_theme_override("blue"), None);
        assert_eq!(parse_theme_override(""), None);
    }
}
