//! Best-effort GitHub avatar loading.
//!
//! Avatars are public images served by GitHub's avatar CDN. They are fetched
//! without any token and only used for the account switcher; when the request
//! fails the UI falls back to the initial letter.

use std::io::Read;
use std::time::Duration;

use gpui::{Image, ImageFormat};
use ureq::Agent;

const MAX_AVATAR_BYTES: u64 = 512 * 1024;
const AVATAR_TIMEOUT: Duration = Duration::from_secs(8);

/// URL of the public avatar for a validated GitHub login.
pub fn avatar_url(login: &str) -> Result<String, String> {
    crate::gh::validate_account(login).map_err(|error| error.to_string())?;
    Ok(format!("https://github.com/{login}.png?size=96"))
}

/// Detects the image format from magic bytes.
pub fn detect_image_format(bytes: &[u8]) -> Option<ImageFormat> {
    if bytes.starts_with(b"\x89PNG\r\n\x1a\n") {
        return Some(ImageFormat::Png);
    }
    if bytes.starts_with(&[0xff, 0xd8, 0xff]) {
        return Some(ImageFormat::Jpeg);
    }
    if bytes.starts_with(b"GIF87a") || bytes.starts_with(b"GIF89a") {
        return Some(ImageFormat::Gif);
    }
    if bytes.len() >= 12 && bytes.starts_with(b"RIFF") && &bytes[8..12] == b"WEBP" {
        return Some(ImageFormat::Webp);
    }
    None
}

/// Wraps already downloaded bytes into a GPUI image.
pub fn decode_avatar(bytes: Vec<u8>) -> Result<Image, String> {
    if bytes.len() as u64 > MAX_AVATAR_BYTES {
        return Err("avatar is too large".into());
    }
    let format =
        detect_image_format(&bytes).ok_or_else(|| "unsupported avatar format".to_owned())?;
    Ok(Image::from_bytes(format, bytes))
}

/// Downloads the public avatar of a GitHub account.
pub fn fetch_avatar_bytes(login: &str) -> Result<Vec<u8>, String> {
    let url = avatar_url(login)?;
    let agent: Agent = ureq::AgentBuilder::new()
        .timeout(AVATAR_TIMEOUT)
        .user_agent(concat!("fastci-dashboard/", env!("CARGO_PKG_VERSION")))
        .build();
    let response = agent
        .get(&url)
        .call()
        .map_err(|error| format!("avatar request failed: {error}"))?;
    if response.status() != 200 {
        return Err(format!(
            "avatar request returned HTTP {}",
            response.status()
        ));
    }
    let mut bytes = Vec::new();
    response
        .into_reader()
        .take(MAX_AVATAR_BYTES + 1)
        .read_to_end(&mut bytes)
        .map_err(|error| format!("could not read avatar: {error}"))?;
    if bytes.len() as u64 > MAX_AVATAR_BYTES {
        return Err("avatar is too large".into());
    }
    Ok(bytes)
}

/// Downloads and prepares the avatar for a GitHub login.
pub fn load_avatar(login: &str) -> Result<Image, String> {
    decode_avatar(fetch_avatar_bytes(login)?)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn avatar_urls_require_valid_logins() {
        assert_eq!(
            avatar_url("octocat").unwrap(),
            "https://github.com/octocat.png?size=96"
        );
        assert!(avatar_url("../evil").is_err());
        assert!(avatar_url("bad login").is_err());
        assert!(avatar_url("").is_err());
    }

    #[test]
    fn image_formats_are_detected_from_magic_bytes() {
        assert_eq!(
            detect_image_format(b"\x89PNG\r\n\x1a\nrest"),
            Some(ImageFormat::Png)
        );
        assert_eq!(
            detect_image_format(&[0xff, 0xd8, 0xff, 0xe0]),
            Some(ImageFormat::Jpeg)
        );
        assert_eq!(detect_image_format(b"GIF89a"), Some(ImageFormat::Gif));
        assert_eq!(
            detect_image_format(b"RIFF\x00\x00\x00\x00WEBP"),
            Some(ImageFormat::Webp)
        );
        assert_eq!(detect_image_format(b"<svg></svg>"), None);
    }

    #[test]
    fn decode_avatar_handles_supported_and_invalid_data() {
        let image = decode_avatar(b"\x89PNG\r\n\x1a\nfake".to_vec()).unwrap();
        assert_eq!(image.format, ImageFormat::Png);
        assert!(decode_avatar(b"not an image".to_vec()).is_err());
        assert!(decode_avatar(vec![0; MAX_AVATAR_BYTES as usize + 1]).is_err());
    }
}
