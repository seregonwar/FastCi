//! Static identities, pairing codes, fingerprints and pin verification.
//!
//! Everything here is pure Rust: randomness comes from the OS via `getrandom`,
//! X25519 public keys are derived with `curve25519-dalek` (the same primitive
//! `snow` uses for `25519`) and hashing uses BLAKE2s.

use std::fmt;
use std::fs::{self, OpenOptions};
use std::io::Write;
use std::path::Path;

use blake2::{Blake2s256, Digest};
use curve25519_dalek::montgomery::MontgomeryPoint;

use crate::error::{Error, Result};

/// Noise protocol name used for every connection.
pub const NOISE_PATTERN: &str = "Noise_XXpsk3_25519_ChaChaPoly_BLAKE2s";

/// Crockford Base32 alphabet (no `I`, `L`, `O` or `U`).
const CROCKFORD_ALPHABET: &[u8; 32] = b"0123456789ABCDEFGHJKMNPQRSTVWXYZ";

/// Number of random bytes in a pairing code (128 bits).
pub const PAIRING_CODE_BYTES: usize = 16;
/// Number of Crockford Base32 symbols in a pairing code.
pub const PAIRING_CODE_LEN: usize = 26;

const PSK_DOMAIN: &[u8] = b"fastci-worker-net/pairing-psk/v1\0";
const FINGERPRINT_DOMAIN: &[u8] = b"fastci-worker-net/static-fingerprint/v1\0";
const KEY_BYTES: usize = 32;

/// A persistent X25519 static key pair.
///
/// The server uses one long-lived [`ServerIdentity`]; each worker has its own
/// [`WorkerIdentity`]. The private key is never printed by `Debug`.
///
/// [`ServerIdentity`]: crate::ServerIdentity
/// [`WorkerIdentity`]: crate::WorkerIdentity
#[derive(Clone)]
pub struct StaticKey {
    private: [u8; KEY_BYTES],
    public: [u8; KEY_BYTES],
}

impl fmt::Debug for StaticKey {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("StaticKey")
            .field("public_key_hex", &self.public_key_hex())
            .field("fingerprint", &self.fingerprint())
            .field("private", &"<redacted>")
            .finish()
    }
}

impl StaticKey {
    /// Generates a fresh key pair from the operating system RNG.
    pub fn generate() -> Result<Self> {
        let private = random_array::<KEY_BYTES>()?;
        Ok(Self::from_private_bytes(private))
    }

    /// Reconstructs a key pair from a 64-character hex private key.
    ///
    /// This accepts the format written by [`StaticKey::load_or_create`].
    pub fn from_private_key_hex(value: &str) -> Result<Self> {
        let trimmed = value.trim();
        let bytes = hex::decode(trimmed)
            .map_err(|e| Error::Identity(format!("private key is not valid hexadecimal: {e}")))?;
        if bytes.len() != KEY_BYTES {
            return Err(Error::Identity(format!(
                "private key must be {KEY_BYTES} bytes ({} hex characters), got {} bytes",
                KEY_BYTES * 2,
                bytes.len()
            )));
        }
        let mut private = [0u8; KEY_BYTES];
        private.copy_from_slice(&bytes);
        Ok(Self::from_private_bytes(private))
    }

    fn from_private_bytes(private: [u8; KEY_BYTES]) -> Self {
        // Matches snow's Curve25519 resolver: MontgomeryPoint::mul_base_clamped(privkey).
        let public = MontgomeryPoint::mul_base_clamped(private).to_bytes();
        Self { private, public }
    }

    /// The private key as 64 lowercase hex characters.
    ///
    /// Treat this as a secret: persist it with restrictive file permissions.
    pub fn private_key_hex(&self) -> String {
        hex::encode(self.private)
    }

    pub(crate) fn private_key_bytes(&self) -> &[u8; KEY_BYTES] {
        &self.private
    }

    /// The X25519 public key bytes.
    pub fn public_key(&self) -> [u8; KEY_BYTES] {
        self.public
    }

    /// The X25519 public key as 64 lowercase hex characters.
    pub fn public_key_hex(&self) -> String {
        hex::encode(self.public)
    }

    /// Compact lowercase fingerprint hex (32 characters, 128 bits).
    pub fn fingerprint_hex(&self) -> String {
        hex::encode(fingerprint_bytes(&self.public))
    }

    /// Human-friendly grouped fingerprint, for example `A1B2-C3D4-...`.
    ///
    /// This is a 128-bit BLAKE2s digest of the public key with domain
    /// separation, rendered as 8 groups of 4 uppercase hex characters.
    pub fn fingerprint(&self) -> String {
        format_fingerprint(&fingerprint_bytes(&self.public))
    }

    /// Loads a private key from `path`, or creates a new one (mode `0600` on
    /// Unix) if the file does not exist.
    ///
    /// The file contains the private key as one line of hexadecimal text. A
    /// new key is fully written and synced to a same-directory temporary file
    /// and then published without clobbering, so concurrent processes never
    /// observe a partially written key file.
    pub fn load_or_create(path: impl AsRef<Path>) -> Result<Self> {
        let path = path.as_ref();
        match fs::read_to_string(path) {
            Ok(contents) => Self::from_private_key_hex(&contents),
            Err(err) if err.kind() == std::io::ErrorKind::NotFound => {
                if let Some(parent) = path.parent() {
                    if !parent.as_os_str().is_empty() {
                        fs::create_dir_all(parent)?;
                    }
                }
                let key = Self::generate()?;
                let contents = format!("{}\n", key.private_key_hex());
                if Self::publish_new_key(path, contents.as_bytes())? {
                    Ok(key)
                } else {
                    let contents = fs::read_to_string(path)?;
                    Self::from_private_key_hex(&contents)
                }
            }
            Err(err) => Err(Error::Io(err)),
        }
    }

    /// Atomically publishes `contents` at `path` without clobbering an existing
    /// file. Returns `Ok(true)` if this call created the file, `Ok(false)` if
    /// another process won the race.
    fn publish_new_key(path: &Path, contents: &[u8]) -> Result<bool> {
        let parent = path
            .parent()
            .filter(|parent| !parent.as_os_str().is_empty())
            .unwrap_or_else(|| Path::new("."));
        let file_name = path
            .file_name()
            .and_then(|name| name.to_str())
            .unwrap_or("key");
        let mut last_collision = None;
        for _ in 0..16u32 {
            let nonce = hex::encode(random_array::<8>()?);
            let tmp = parent.join(format!(".{file_name}.{nonce}.tmp"));
            let mut options = OpenOptions::new();
            options.write(true).create_new(true);
            #[cfg(unix)]
            {
                use std::os::unix::fs::OpenOptionsExt;
                options.mode(0o600);
            }
            let mut file = match options.open(&tmp) {
                Ok(file) => file,
                Err(err) if err.kind() == std::io::ErrorKind::AlreadyExists => {
                    last_collision = Some(err);
                    continue;
                }
                Err(err) => return Err(Error::Io(err)),
            };
            let write_result = file
                .write_all(contents)
                .and_then(|()| file.sync_all());
            drop(file);
            if let Err(err) = write_result {
                let _ = fs::remove_file(&tmp);
                return Err(Error::Io(err));
            }
            let publish = match fs::hard_link(&tmp, path) {
                Ok(()) => Ok(true),
                Err(err) if err.kind() == std::io::ErrorKind::AlreadyExists => Ok(false),
                Err(err) if err.kind() == std::io::ErrorKind::Unsupported => {
                    // Filesystem without hard links: fall back to direct
                    // create_new (still never clobbers an existing key).
                    let mut options = OpenOptions::new();
                    options.write(true).create_new(true);
                    #[cfg(unix)]
                    {
                        use std::os::unix::fs::OpenOptionsExt;
                        options.mode(0o600);
                    }
                    match options.open(path) {
                        Ok(mut final_file) => final_file
                            .write_all(contents)
                            .and_then(|()| final_file.sync_all())
                            .map(|()| true)
                            .map_err(Error::Io),
                        Err(err) if err.kind() == std::io::ErrorKind::AlreadyExists => Ok(false),
                        Err(err) => Err(Error::Io(err)),
                    }
                }
                Err(err) => Err(Error::Io(err)),
            };
            let _ = fs::remove_file(&tmp);
            return publish;
        }
        Err(Error::Io(last_collision.unwrap_or_else(|| {
            std::io::Error::new(
                std::io::ErrorKind::AlreadyExists,
                "could not allocate a temporary key file",
            )
        })))
    }
}

/// Long-lived controller (server) static identity.
pub type ServerIdentity = StaticKey;
/// Per-worker static identity.
pub type WorkerIdentity = StaticKey;

fn fingerprint_bytes(public_key: &[u8; KEY_BYTES]) -> [u8; 16] {
    let mut hasher = Blake2s256::new();
    hasher.update(FINGERPRINT_DOMAIN);
    hasher.update(public_key);
    let digest = hasher.finalize();
    let mut out = [0u8; 16];
    out.copy_from_slice(&digest[..16]);
    out
}

fn format_fingerprint(bytes: &[u8]) -> String {
    let hex = hex::encode_upper(bytes);
    hex.as_bytes()
        .chunks(4)
        .map(|chunk| std::str::from_utf8(chunk).expect("hex is ASCII"))
        .collect::<Vec<_>>()
        .join("-")
}

/// Fingerprint of an arbitrary X25519 public key, in grouped display form.
pub fn fingerprint_for_public_key(public_key: &[u8; KEY_BYTES]) -> String {
    format_fingerprint(&fingerprint_bytes(public_key))
}

/// Compact lowercase fingerprint hex of an arbitrary X25519 public key.
pub fn fingerprint_hex_for_public_key(public_key: &[u8; KEY_BYTES]) -> String {
    hex::encode(fingerprint_bytes(public_key))
}

/// Returns `true` when `pin` is a syntactically valid fingerprint or public key pin.
///
/// Accepted forms (case-insensitive, `-`, `:`, and whitespace ignored):
/// - the 32-character fingerprint hex (an optional `blake2s:` prefix is allowed), or
/// - the full 64-character server public key hex.
pub fn is_valid_pin(pin: &str) -> bool {
    normalize_pin(pin).is_some()
}

fn normalize_pin(pin: &str) -> Option<String> {
    let lower = pin.trim().to_ascii_lowercase();
    let body = lower.strip_prefix("blake2s:").unwrap_or(&lower);
    let compact: String = body
        .chars()
        .filter(|c| !c.is_whitespace() && *c != '-' && *c != ':')
        .collect();
    if (compact.len() == 32 || compact.len() == 64)
        && compact.bytes().all(|b| b.is_ascii_hexdigit())
    {
        Some(compact)
    } else {
        None
    }
}

/// Checks a pin (fingerprint or full public key hex) against a server public key.
///
/// Comparison is constant-time with respect to the decoded bytes.
pub fn pin_matches(pin: &str, public_key: &[u8; KEY_BYTES]) -> bool {
    let Some(compact) = normalize_pin(pin) else {
        return false;
    };
    let expected: Vec<u8> = if compact.len() == 32 {
        fingerprint_bytes(public_key).to_vec()
    } else {
        public_key.to_vec()
    };
    match hex::decode(&compact) {
        Ok(actual) if actual.len() == expected.len() => {
            let diff = actual
                .iter()
                .zip(expected.iter())
                .fold(0u8, |acc, (a, b)| acc | (a ^ b));
            diff == 0
        }
        _ => false,
    }
}

/// Normalizes a human-typed pairing code.
///
/// Removes dashes and whitespace, uppercases ASCII letters, and maps the
/// Crockford ambiguous characters `O` → `0` and `I`/`L` → `1`.
pub fn normalize_pairing_code(input: &str) -> String {
    input
        .chars()
        .filter(|c| !c.is_whitespace() && *c != '-')
        .map(|c| match c.to_ascii_uppercase() {
            'O' => '0',
            'I' | 'L' => '1',
            other => other,
        })
        .collect()
}

/// Returns `true` when the input normalizes to a 26-symbol Crockford Base32 code.
pub fn is_valid_pairing_code(input: &str) -> bool {
    let normalized = normalize_pairing_code(input);
    normalized.len() == PAIRING_CODE_LEN
        && normalized.bytes().all(|b| CROCKFORD_ALPHABET.contains(&b))
}

/// Generates a fresh 128-bit pairing code using the operating system RNG.
///
/// The returned code is grouped with dashes, for example
/// `7K3M-9Q2A-XV4T-0B6H-1N8P-5RJC-2D`.
pub fn try_generate_pairing_code() -> Result<String> {
    let bytes = random_array::<PAIRING_CODE_BYTES>()?;
    Ok(encode_pairing_code(&bytes))
}

/// Generates a fresh pairing code, panicking only if the OS RNG is unavailable.
///
/// [`try_generate_pairing_code`] is the non-panicking variant used internally
/// by the server.
pub fn generate_pairing_code() -> String {
    try_generate_pairing_code()
        .expect("operating system RNG unavailable while generating pairing code")
}

fn encode_pairing_code(bytes: &[u8; PAIRING_CODE_BYTES]) -> String {
    let total_bits = bytes.len() * 8;
    let groups = total_bits.div_ceil(5);
    let mut raw = String::with_capacity(groups);
    for group in 0..groups {
        let start = group * 5;
        let mut value = 0u8;
        for offset in 0..5 {
            let bit_index = start + offset;
            let bit = if bit_index < total_bits {
                let byte = bytes[bit_index / 8];
                (byte >> (7 - (bit_index % 8))) & 1
            } else {
                0
            };
            value = (value << 1) | bit;
        }
        raw.push(CROCKFORD_ALPHABET[value as usize] as char);
    }
    format_pairing_code(&raw)
}

fn format_pairing_code(raw: &str) -> String {
    raw.as_bytes()
        .chunks(4)
        .map(|chunk| std::str::from_utf8(chunk).expect("Crockford alphabet is ASCII"))
        .collect::<Vec<_>>()
        .join("-")
}

/// Derives the 32-byte Noise PSK from a pairing code.
///
/// Returns [`Error::InvalidConfig`] if the code is not a valid 26-symbol
/// Crockford Base32 pairing code after normalization.
pub(crate) fn pairing_psk(code: &str) -> Result<[u8; KEY_BYTES]> {
    let normalized = normalize_pairing_code(code);
    if !is_valid_pairing_code(&normalized) {
        return Err(Error::InvalidConfig(
            "pairing code must be a valid 26-symbol Crockford Base32 code generated by the server"
                .to_string(),
        ));
    }
    Ok(derive_psk(&normalized))
}

pub(crate) fn derive_psk(normalized_code: &str) -> [u8; KEY_BYTES] {
    let mut hasher = Blake2s256::new();
    hasher.update(PSK_DOMAIN);
    hasher.update(normalized_code.as_bytes());
    let digest = hasher.finalize();
    let mut psk = [0u8; KEY_BYTES];
    psk.copy_from_slice(&digest);
    psk
}

/// Random bytes helper backed by the OS RNG.
pub(crate) fn random_array<const N: usize>() -> Result<[u8; N]> {
    let mut bytes = [0u8; N];
    getrandom::fill(&mut bytes).map_err(|e| Error::Random(e.to_string()))?;
    Ok(bytes)
}

/// Generates a random 128-bit worker id rendered as 32 lowercase hex characters.
pub fn generate_worker_id() -> Result<String> {
    Ok(hex::encode(random_array::<16>()?))
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicU64, Ordering};

    static NEXT_FILE: AtomicU64 = AtomicU64::new(0);

    fn temp_path(label: &str) -> std::path::PathBuf {
        let id = NEXT_FILE.fetch_add(1, Ordering::Relaxed);
        std::env::temp_dir()
            .join("fastci-worker-net-unit-tests")
            .join(format!("{label}-{}-{id}.key", std::process::id()))
    }

    #[test]
    fn pairing_codes_are_valid_grouped_and_unique() {
        let a = try_generate_pairing_code().unwrap();
        let b = try_generate_pairing_code().unwrap();
        assert_ne!(a, b);
        assert_eq!(a, format_pairing_code(&normalize_pairing_code(&a)));
        assert!(is_valid_pairing_code(&a));
        let compact = normalize_pairing_code(&a);
        assert_eq!(compact.len(), 26);
        assert_eq!(compact.chars().filter(|c| *c == '-').count(), 0);
        // 26 symbols grouped in 4s: 6 groups of 4 plus a final group of 2.
        let groups: Vec<&str> = a.split('-').collect();
        assert_eq!(groups.len(), 7);
        assert_eq!(groups[5].len(), 4);
        assert_eq!(groups[6].len(), 2);
    }

    #[test]
    fn pairing_code_normalization_handles_case_spacing_and_ambiguity() {
        let raw = "7K3M9Q2AXV4T0B6H1N8P5RJC2D";
        assert_eq!(raw.len(), 26);
        let formatted = format_pairing_code(raw);
        assert_eq!(normalize_pairing_code(&formatted.to_lowercase()), raw);
        assert_eq!(normalize_pairing_code(" 7k3m 9q2a "), "7K3M9Q2A");
        // O -> 0, I/L -> 1, dashes/whitespace removed.
        assert_eq!(normalize_pairing_code("o0-i1-l1 - 7k3m"), "0011117K3M");
        assert!(!is_valid_pairing_code("short"));
        assert!(!is_valid_pairing_code("UUUU-UUUU-UUUU-UUUU-UUUU-UUUU-UU"));
    }

    #[test]
    fn pairing_psk_is_deterministic_and_code_mismatch_changes_psk() {
        let code = generate_pairing_code();
        let psk1 = pairing_psk(&code).unwrap();
        let psk2 = pairing_psk(&normalize_pairing_code(&code).to_lowercase()).unwrap();
        let other = generate_pairing_code();
        let psk3 = pairing_psk(&other).unwrap();
        assert_eq!(psk1, psk2);
        assert_ne!(psk1, psk3);
        assert!(pairing_psk("not-a-code").is_err());
    }

    #[test]
    fn static_key_roundtrip_and_fingerprint() {
        let key = StaticKey::generate().unwrap();
        let restored = StaticKey::from_private_key_hex(&key.private_key_hex()).unwrap();
        assert_eq!(restored.private_key_hex(), key.private_key_hex());
        assert_eq!(restored.public_key(), key.public_key());
        assert_eq!(restored.fingerprint(), key.fingerprint());
        assert_eq!(key.fingerprint().len(), 8 * 4 + 7);
        assert_eq!(key.fingerprint_hex().len(), 32);
        assert_eq!(key.public_key_hex().len(), 64);
        assert!(!format!("{key:?}").contains(&key.private_key_hex()));
        assert!(StaticKey::from_private_key_hex("zz").is_err());
        assert!(StaticKey::from_private_key_hex("00").is_err());
    }

    #[test]
    fn load_or_create_persists_identity() {
        let path = temp_path("identity");
        let _ = fs::remove_file(&path);
        let first = StaticKey::load_or_create(&path).unwrap();
        let second = StaticKey::load_or_create(&path).unwrap();
        assert_eq!(first.public_key(), second.public_key());
        assert_eq!(first.private_key_hex(), second.private_key_hex());
        let contents = fs::read_to_string(&path).unwrap();
        assert_eq!(contents.trim(), first.private_key_hex());
        let _ = fs::remove_file(&path);
    }

    #[test]
    fn concurrent_load_or_create_publishes_one_complete_key_atomically() {
        let dir = temp_path("atomic").with_extension("dir");
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        let path = dir.join("worker.key");
        let barrier = std::sync::Arc::new(std::sync::Barrier::new(8));
        let mut handles = Vec::new();
        for _ in 0..8 {
            let barrier = std::sync::Arc::clone(&barrier);
            let path = path.clone();
            handles.push(std::thread::spawn(move || {
                barrier.wait();
                StaticKey::load_or_create(&path).unwrap()
            }));
        }
        let keys: Vec<StaticKey> = handles
            .into_iter()
            .map(|handle| handle.join().unwrap())
            .collect();
        let hex = keys[0].private_key_hex();
        for key in &keys {
            assert_eq!(key.private_key_hex(), hex);
        }
        let entries: Vec<String> = fs::read_dir(&dir)
            .unwrap()
            .map(|entry| entry.unwrap().file_name().to_string_lossy().into_owned())
            .collect();
        assert_eq!(entries, vec!["worker.key".to_string()]);
        let loaded = StaticKey::load_or_create(&path).unwrap();
        assert_eq!(loaded.private_key_hex(), hex);
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn pins_accept_fingerprint_and_public_key_hex_but_reject_others() {
        let key = StaticKey::generate().unwrap();
        let other = StaticKey::generate().unwrap();
        assert!(pin_matches(&key.fingerprint(), &key.public_key()));
        assert!(pin_matches(&key.fingerprint_hex(), &key.public_key()));
        assert!(pin_matches(&key.public_key_hex(), &key.public_key()));
        assert!(pin_matches(
            &format!(
                "BLAKE2S:{}",
                key.fingerprint().to_lowercase().replace('-', ":")
            ),
            &key.public_key()
        ));
        assert!(pin_matches(
            &key.public_key_hex().to_uppercase(),
            &key.public_key()
        ));
        assert!(!pin_matches(&other.fingerprint(), &key.public_key()));
        assert!(!pin_matches(&other.public_key_hex(), &key.public_key()));
        assert!(!pin_matches("deadbeef", &key.public_key()));
        assert!(!is_valid_pin("deadbeef"));
        assert!(is_valid_pin(&key.fingerprint()));
        assert!(is_valid_pin(&key.public_key_hex()));
    }

    #[test]
    fn worker_ids_are_random_hex() {
        let a = generate_worker_id().unwrap();
        let b = generate_worker_id().unwrap();
        assert_eq!(a.len(), 32);
        assert_ne!(a, b);
        assert!(a.bytes().all(|b| b.is_ascii_hexdigit()));
    }
}
