//! Best-effort GitHub avatar loading.
//!
//! Avatars are public images served by GitHub's avatar CDN. They are fetched
//! without any token and only used for the account switcher; when the request
//! fails the UI falls back to the initial letter. Images are masked to a
//! smoothly anti-aliased circle in software so the avatar matches GitHub's
//! circular presentation independently of GPU clipping.

use std::io::{Cursor, Read};
use std::time::Duration;

use gpui::{Image, ImageFormat};
use ureq::Agent;

const MAX_AVATAR_BYTES: u64 = 512 * 1024;
const MAX_AVATAR_DIMENSION: u64 = 2048;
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

fn decode_limited(bytes: &[u8]) -> Result<image::DynamicImage, String> {
    let format =
        match detect_image_format(bytes).ok_or_else(|| "unsupported avatar format".to_owned())? {
            ImageFormat::Png => image::ImageFormat::Png,
            ImageFormat::Jpeg => image::ImageFormat::Jpeg,
            ImageFormat::Gif => image::ImageFormat::Gif,
            ImageFormat::Webp => image::ImageFormat::WebP,
            _ => return Err("unsupported avatar format".into()),
        };
    let mut reader = image::ImageReader::new(Cursor::new(bytes));
    reader.set_format(format);
    let mut limits = image::Limits::default();
    limits.max_image_width = Some(MAX_AVATAR_DIMENSION as u32);
    limits.max_image_height = Some(MAX_AVATAR_DIMENSION as u32);
    limits.max_alloc = Some(32 * 1024 * 1024);
    reader.limits(limits);
    reader
        .decode()
        .map_err(|error| format!("could not decode avatar: {error}"))
}

/// Applies an anti-aliased circular alpha mask to a square RGBA image.
fn circular_mask(mut image: image::RgbaImage) -> image::RgbaImage {
    let side = image.width().min(image.height());
    let center = side as f32 / 2.0;
    let radius = center;
    // 4x4 supersampling gives a clean edge at any avatar resolution.
    const SAMPLES: u32 = 4;
    for y in 0..side {
        for x in 0..side {
            let mut covered = 0u32;
            for sy in 0..SAMPLES {
                let py = y as f32 + (sy as f32 + 0.5) / SAMPLES as f32;
                for sx in 0..SAMPLES {
                    let px = x as f32 + (sx as f32 + 0.5) / SAMPLES as f32;
                    let dx = px - center;
                    let dy = py - center;
                    if dx * dx + dy * dy <= radius * radius {
                        covered += 1;
                    }
                }
            }
            let coverage = covered * 255 / (SAMPLES * SAMPLES);
            let pixel = image.get_pixel_mut(x, y);
            pixel[3] = ((pixel[3] as u32 * coverage + 127) / 255) as u8;
        }
    }
    image
}

/// Decodes downloaded avatar bytes and returns a clean circular PNG for GPUI.
pub fn decode_avatar(bytes: Vec<u8>) -> Result<Image, String> {
    if bytes.len() as u64 > MAX_AVATAR_BYTES {
        return Err("avatar is too large".into());
    }
    let raw = decode_limited(&bytes)?;
    let (width, height) = (raw.width(), raw.height());
    let side = width.min(height);
    if side == 0 {
        return Err("avatar image is empty".into());
    }
    let left = (width - side) / 2;
    let top = (height - side) / 2;
    let square = raw.crop_imm(left, top, side, side).to_rgba8();
    let masked = circular_mask(square);
    let mut png = Vec::new();
    image::DynamicImage::ImageRgba8(masked)
        .write_to(&mut Cursor::new(&mut png), image::ImageFormat::Png)
        .map_err(|error| format!("could not encode avatar: {error}"))?;
    Ok(Image::from_bytes(ImageFormat::Png, png))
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

    fn sample_png(width: u32, height: u32) -> Vec<u8> {
        let image =
            image::RgbaImage::from_pixel(width, height, image::Rgba([0xff, 0x80, 0x5d, 255]));
        let mut png = Vec::new();
        image::DynamicImage::ImageRgba8(image)
            .write_to(&mut Cursor::new(&mut png), image::ImageFormat::Png)
            .unwrap();
        png
    }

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
    fn decode_avatar_masks_to_an_anti_aliased_circle() {
        let image = decode_avatar(sample_png(40, 40)).unwrap();
        assert_eq!(image.format, ImageFormat::Png);
        let decoded = image::load_from_memory(&image.bytes).unwrap().to_rgba8();
        assert_eq!(decoded.dimensions(), (40, 40));
        // Center is fully opaque; the corners are transparent; the edge has
        // partial coverage pixels (anti-aliasing).
        assert_eq!(decoded.get_pixel(20, 20)[3], 255);
        assert_eq!(decoded.get_pixel(0, 0)[3], 0);
        assert_eq!(decoded.get_pixel(39, 39)[3], 0);
        let partial = (0..40).any(|y| {
            (0..40).any(|x| {
                let alpha = decoded.get_pixel(x, y)[3];
                alpha > 0 && alpha < 255
            })
        });
        assert!(partial, "circle edge should be anti-aliased");
        // Non-square images are center-cropped to a square before masking.
        let cropped = decode_avatar(sample_png(60, 40)).unwrap();
        let decoded = image::load_from_memory(&cropped.bytes).unwrap().to_rgba8();
        assert_eq!(decoded.dimensions(), (40, 40));
        assert_eq!(decoded.get_pixel(20, 20)[3], 255);
        assert_eq!(decoded.get_pixel(0, 0)[3], 0);
    }

    #[test]
    fn decode_avatar_rejects_invalid_or_oversized_data() {
        assert!(decode_avatar(b"not an image".to_vec()).is_err());
        assert!(decode_avatar(b"\x89PNG\r\n\x1a\nfake".to_vec()).is_err());
        assert!(decode_avatar(vec![0; MAX_AVATAR_BYTES as usize + 1]).is_err());
    }
}
