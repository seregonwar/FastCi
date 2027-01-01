//! Wire protocol: framed Noise `XXpsk3` handshake and encrypted JSON transport.
//!
//! # Framing
//!
//! Every frame is a 4-byte big-endian payload length followed by that many
//! bytes. The first payload byte is a frame type:
//!
//! | type | direction | meaning |
//! |------|-----------|---------|
//! | `0x01` | worker → controller | handshake message 1 or 3 |
//! | `0x02` | controller → worker | handshake message 2 |
//! | `0x04` | controller → worker | encrypted transport message |
//! | `0x05` | worker → controller | encrypted transport message |
//! | `0x7f` | controller → worker | plaintext handshake error (short reason) |
//!
//! Handshake frames are capped at [`HANDSHAKE_MAX_FRAME_LEN`]. The hard wire
//! frame ceiling is [`MAX_FRAME_LEN`] (1 MiB) and any larger declared frame is
//! rejected before allocation. Noise itself limits one ciphertext to
//! [`MAX_NOISE_MESSAGE_LEN`] (65,535) bytes, so authenticated transport frames
//! are additionally capped at [`MAX_TRANSPORT_FRAME_LEN`] (65,536 bytes
//! including the type byte). A configured `max_frame_len` can only lower these
//! limits.
//!
//! # Handshake
//!
//! The pattern is `Noise_XXpsk3_25519_ChaChaPoly_BLAKE2s`. The PSK is derived
//! from the pairing code with BLAKE2s and domain separation. The controller
//! proves knowledge of the PSK when it successfully decrypts message 3; it
//! then sends an encrypted acknowledgement, which the worker verifies before
//! considering the handshake complete. If message 3 fails authentication the
//! controller sends a plaintext `0x7f` error frame so the worker reports
//! `PairingRejected` instead of hanging or seeing an opaque decryption error.

use std::io::{self, ErrorKind, Read, Write};
use std::net::TcpStream;
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use serde::de::DeserializeOwned;
use serde::{Deserialize, Serialize};
use snow::params::NoiseParams;
use snow::{Builder, HandshakeState, TransportState};

use crate::crypto::{fingerprint_for_public_key, pin_matches, NOISE_PATTERN};
use crate::error::{Error, Result};
use crate::lock;
use crate::types::{JobAssignment, JobResult, OutputStream, WorkerRegistration};

/// Hard upper bound for any frame on the wire (1 MiB).
pub const MAX_FRAME_LEN: usize = 1024 * 1024;
/// Lowest accepted value for a configured `max_frame_len`.
pub const MIN_FRAME_LEN: usize = 1024;
/// Maximum size of a handshake frame, including its type byte.
pub const HANDSHAKE_MAX_FRAME_LEN: usize = 4096;
/// Maximum Noise transport ciphertext size allowed by the Noise specification.
pub const MAX_NOISE_MESSAGE_LEN: usize = 65535;
/// Maximum authenticated transport frame size including the one-byte frame type.
pub const MAX_TRANSPORT_FRAME_LEN: usize = 1 + MAX_NOISE_MESSAGE_LEN;
/// Maximum JSON plaintext that fits into one Noise transport message.
pub const MAX_PLAINTEXT_LEN: usize = MAX_NOISE_MESSAGE_LEN - FRAME_TAG_LEN;
/// Maximum length of a plaintext handshake error reason.
const MAX_HANDSHAKE_ERROR_LEN: usize = 256;
const FRAME_TAG_LEN: usize = 16;

const TYPE_HANDSHAKE_INIT: u8 = 0x01;
const TYPE_HANDSHAKE_RESP: u8 = 0x02;
const TYPE_TRANSPORT_RESP: u8 = 0x04;
const TYPE_TRANSPORT_INIT: u8 = 0x05;
const TYPE_HANDSHAKE_ERROR: u8 = 0x7F;

const HANDSHAKE_ACK: &[u8] = b"fastci-worker-net/handshake-ok/v1";

/// Messages sent by a worker to the controller over the encrypted channel.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "type", rename_all = "snake_case")]
pub enum ClientMessage {
    /// First encrypted message: register this worker.
    Register(WorkerRegistration),
    /// Reply to a controller [`ServerMessage::Ping`].
    Pong {
        /// Nonce copied from the ping.
        nonce: u64,
    },
    /// The worker accepted an assigned job.
    JobAccepted {
        /// Job id.
        job_id: String,
    },
    /// The worker refused an assigned job (role mismatch, busy, invalid spec).
    JobRejected {
        /// Job id.
        job_id: String,
        /// Reason reported to the controller.
        reason: String,
    },
    /// One streaming stdout/stderr chunk.
    JobOutput {
        /// Job id.
        job_id: String,
        /// Source stream.
        stream: OutputStream,
        /// UTF-8 lossy chunk of output.
        data: String,
    },
    /// Final result of a job.
    JobFinished(JobResult),
}

/// Messages sent by the controller to a worker over the encrypted channel.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "type", rename_all = "snake_case")]
pub enum ServerMessage {
    /// Sent once after a successful registration.
    Welcome {
        /// Assigned worker id (echoes the registration).
        worker_id: String,
        /// Controller heartbeat period in milliseconds.
        heartbeat_interval_ms: u64,
    },
    /// Liveness probe; the worker must answer with [`ClientMessage::Pong`].
    Ping {
        /// Monotonic ping nonce.
        nonce: u64,
    },
    /// Ask the worker to execute a job.
    Job(JobAssignment),
    /// Refuse registration or report a fatal protocol condition.
    Error {
        /// Stable machine-readable code.
        code: String,
        /// Human-readable message.
        message: String,
    },
}

#[derive(Debug)]
pub(crate) struct ServerHandshake {
    pub transport: TransportState,
    pub remote_static: [u8; 32],
}

#[derive(Debug)]
pub(crate) struct ClientHandshake {
    pub transport: TransportState,
    pub server_fingerprint: String,
}

fn build_handshake(
    identity: &crate::StaticKey,
    psk: &[u8; 32],
    initiator: bool,
) -> Result<HandshakeState> {
    let params: NoiseParams = NOISE_PATTERN.parse().map_err(Error::Noise)?;
    let builder = Builder::new(params)
        .local_private_key(identity.private_key_bytes())
        .map_err(Error::Noise)?
        .psk(3, psk)
        .map_err(Error::Noise)?;
    if initiator {
        builder.build_initiator().map_err(Error::Noise)
    } else {
        builder.build_responder().map_err(Error::Noise)
    }
}

fn deadline_after(timeout: Duration) -> Result<Instant> {
    Instant::now()
        .checked_add(timeout)
        .ok_or_else(|| Error::InvalidConfig("timeout duration is too large".to_string()))
}

fn remaining(deadline: Instant) -> Result<Duration> {
    let now = Instant::now();
    if now >= deadline {
        Err(Error::HandshakeTimeout)
    } else {
        Ok(deadline - now)
    }
}

fn is_io_timeout(err: &io::Error) -> bool {
    matches!(err.kind(), ErrorKind::WouldBlock | ErrorKind::TimedOut)
}

fn map_handshake_io(err: io::Error) -> Error {
    if is_io_timeout(&err) {
        Error::HandshakeTimeout
    } else {
        Error::Io(err)
    }
}

fn read_handshake_frame(stream: &mut TcpStream, deadline: Instant) -> Result<Vec<u8>> {
    let mut header = [0u8; 4];
    let mut got = 0;
    while got < header.len() {
        stream.set_read_timeout(Some(remaining(deadline)?))?;
        match stream.read(&mut header[got..]) {
            Ok(0) => {
                return Err(if got == 0 {
                    Error::ConnectionClosed
                } else {
                    Error::InvalidFrame("connection closed mid-header".to_string())
                });
            }
            Ok(n) => got += n,
            Err(err) if err.kind() == ErrorKind::Interrupted => continue,
            Err(err) => return Err(map_handshake_io(err)),
        }
    }
    let len = u32::from_be_bytes(header) as usize;
    if len == 0 {
        return Err(Error::InvalidFrame("empty frame".to_string()));
    }
    if len > HANDSHAKE_MAX_FRAME_LEN {
        return Err(Error::FrameTooLarge {
            len,
            max: HANDSHAKE_MAX_FRAME_LEN,
        });
    }
    let mut payload = vec![0u8; len];
    let mut got = 0;
    while got < len {
        stream.set_read_timeout(Some(remaining(deadline)?))?;
        match stream.read(&mut payload[got..]) {
            Ok(0) => {
                return Err(Error::InvalidFrame(
                    "connection closed mid-frame".to_string(),
                ));
            }
            Ok(n) => got += n,
            Err(err) if err.kind() == ErrorKind::Interrupted => continue,
            Err(err) => return Err(map_handshake_io(err)),
        }
    }
    Ok(payload)
}

fn write_handshake_frame(stream: &mut TcpStream, payload: &[u8], deadline: Instant) -> Result<()> {
    if payload.is_empty() {
        return Err(Error::InvalidFrame("empty frame".to_string()));
    }
    if payload.len() > HANDSHAKE_MAX_FRAME_LEN {
        return Err(Error::FrameTooLarge {
            len: payload.len(),
            max: HANDSHAKE_MAX_FRAME_LEN,
        });
    }
    let mut frame = Vec::with_capacity(4 + payload.len());
    frame.extend_from_slice(&(payload.len() as u32).to_be_bytes());
    frame.extend_from_slice(payload);
    stream.set_write_timeout(Some(remaining(deadline)?))?;
    stream.write_all(&frame).map_err(map_handshake_io)?;
    Ok(())
}

fn error_frame(reason: &str) -> Vec<u8> {
    let reason: String = reason.chars().take(MAX_HANDSHAKE_ERROR_LEN).collect();
    let mut payload = Vec::with_capacity(1 + reason.len());
    payload.push(TYPE_HANDSHAKE_ERROR);
    payload.extend_from_slice(reason.as_bytes());
    payload
}

fn send_handshake_error(stream: &mut TcpStream, deadline: Instant, reason: &str) {
    if Instant::now() >= deadline {
        return;
    }
    let payload = error_frame(reason);
    let _ = write_handshake_frame(stream, &payload, deadline);
}

fn decode_error_reason(bytes: &[u8]) -> String {
    let text = String::from_utf8_lossy(bytes);
    let reason: String = text.trim().chars().take(MAX_HANDSHAKE_ERROR_LEN).collect();
    if reason.is_empty() {
        "handshake rejected".to_string()
    } else {
        reason
    }
}

fn handshake_error_reason(err: &Error) -> Option<&'static str> {
    match err {
        Error::FrameTooLarge { .. } => Some("frame too large"),
        Error::InvalidFrame(_) => Some("invalid frame"),
        _ => None,
    }
}

/// Runs the controller (responder) side of the Noise handshake.
///
/// On success the returned transport has already sent the encrypted
/// acknowledgement (nonce 0); the returned stream has no read/write timeout.
pub(crate) fn server_handshake(
    stream: &mut TcpStream,
    identity: &crate::StaticKey,
    psk: &[u8; 32],
    timeout: Duration,
) -> Result<ServerHandshake> {
    let deadline = deadline_after(timeout)?;
    let mut handshake = build_handshake(identity, psk, false)?;

    let first = match read_handshake_frame(stream, deadline) {
        Ok(frame) => frame,
        Err(err) => {
            if let Some(reason) = handshake_error_reason(&err) {
                send_handshake_error(stream, deadline, reason);
            }
            return Err(err);
        }
    };
    if first[0] != TYPE_HANDSHAKE_INIT {
        send_handshake_error(stream, deadline, "unexpected handshake frame type");
        return Err(Error::InvalidFrame(format!(
            "unexpected handshake frame type 0x{:02x}",
            first[0]
        )));
    }
    let mut scratch = [0u8; HANDSHAKE_MAX_FRAME_LEN];
    if let Err(err) = handshake.read_message(&first[1..], &mut scratch) {
        send_handshake_error(stream, deadline, "invalid handshake message");
        return Err(Error::PairingRejected(format!(
            "invalid handshake message: {err}"
        )));
    }

    let mut buf = [0u8; HANDSHAKE_MAX_FRAME_LEN];
    let n = handshake.write_message(&[], &mut buf)?;
    let mut second = Vec::with_capacity(1 + n);
    second.push(TYPE_HANDSHAKE_RESP);
    second.extend_from_slice(&buf[..n]);
    write_handshake_frame(stream, &second, deadline)?;

    let third = match read_handshake_frame(stream, deadline) {
        Ok(frame) => frame,
        Err(err) => {
            if let Some(reason) = handshake_error_reason(&err) {
                send_handshake_error(stream, deadline, reason);
            }
            return Err(err);
        }
    };
    if third[0] != TYPE_HANDSHAKE_INIT {
        send_handshake_error(stream, deadline, "unexpected handshake frame type");
        return Err(Error::InvalidFrame(format!(
            "unexpected handshake frame type 0x{:02x}",
            third[0]
        )));
    }
    if let Err(err) = handshake.read_message(&third[1..], &mut scratch) {
        send_handshake_error(stream, deadline, "pairing code does not match");
        return Err(Error::PairingRejected(format!(
            "pairing code does not match or handshake failed: {err}"
        )));
    }
    if !handshake.is_handshake_finished() {
        send_handshake_error(stream, deadline, "handshake did not finish");
        return Err(Error::Protocol("handshake did not finish".to_string()));
    }

    let mut transport = handshake.into_transport_mode()?;
    let remote = transport
        .get_remote_static()
        .ok_or_else(|| Error::Protocol("worker did not present a static key".to_string()))?;
    if remote.len() != 32 {
        return Err(Error::Protocol(
            "unexpected worker static key length".to_string(),
        ));
    }
    let mut remote_static = [0u8; 32];
    remote_static.copy_from_slice(remote);

    // Encrypted acknowledgement: proves to the worker that the controller
    // derived the same transport keys (and therefore knows the pairing code).
    let ack_n = transport.write_message(HANDSHAKE_ACK, &mut buf)?;
    let mut ack = Vec::with_capacity(1 + ack_n);
    ack.push(TYPE_TRANSPORT_RESP);
    ack.extend_from_slice(&buf[..ack_n]);
    write_handshake_frame(stream, &ack, deadline)?;

    let _ = stream.set_read_timeout(None);
    let _ = stream.set_write_timeout(None);
    Ok(ServerHandshake {
        transport,
        remote_static,
    })
}

/// Runs the worker (initiator) side of the Noise handshake.
///
/// When `pinned_server_key` is `Some`, the controller's static public key
/// (sent in message 2) is checked before message 3 is written. A mismatch
/// returns [`Error::FingerprintMismatch`] and the connection is abandoned.
/// Wrong pairing codes surface as [`Error::PairingRejected`] thanks to the
/// controller's plaintext `0x7f` error frame.
pub(crate) fn client_handshake(
    stream: &mut TcpStream,
    identity: &crate::StaticKey,
    psk: &[u8; 32],
    pinned_server_key: Option<&str>,
    timeout: Duration,
) -> Result<ClientHandshake> {
    let deadline = deadline_after(timeout)?;
    let mut handshake = build_handshake(identity, psk, true)?;
    let mut buf = [0u8; HANDSHAKE_MAX_FRAME_LEN];
    let mut scratch = [0u8; HANDSHAKE_MAX_FRAME_LEN];

    let n = handshake.write_message(&[], &mut buf)?;
    let mut first = Vec::with_capacity(1 + n);
    first.push(TYPE_HANDSHAKE_INIT);
    first.extend_from_slice(&buf[..n]);
    write_handshake_frame(stream, &first, deadline)?;

    let second = read_handshake_frame(stream, deadline)?;
    match second[0] {
        TYPE_HANDSHAKE_ERROR => {
            return Err(Error::PairingRejected(decode_error_reason(&second[1..])));
        }
        TYPE_HANDSHAKE_RESP => {}
        other => {
            return Err(Error::InvalidFrame(format!(
                "unexpected handshake frame type 0x{other:02x}"
            )));
        }
    }
    if let Err(err) = handshake.read_message(&second[1..], &mut scratch) {
        return Err(Error::PairingRejected(format!(
            "invalid handshake response: {err}"
        )));
    }
    let remote = handshake
        .get_remote_static()
        .ok_or_else(|| Error::Protocol("controller did not present a static key".to_string()))?;
    if remote.len() != 32 {
        return Err(Error::Protocol(
            "unexpected controller static key length".to_string(),
        ));
    }
    let mut server_static = [0u8; 32];
    server_static.copy_from_slice(remote);
    let server_fingerprint = fingerprint_for_public_key(&server_static);

    if let Some(pin) = pinned_server_key {
        if !pin_matches(pin, &server_static) {
            // Abort before proving anything about the PSK or worker identity.
            return Err(Error::FingerprintMismatch {
                expected: pin.trim().to_string(),
                actual: server_fingerprint,
            });
        }
    }

    let n = handshake.write_message(&[], &mut buf)?;
    let mut third = Vec::with_capacity(1 + n);
    third.push(TYPE_HANDSHAKE_INIT);
    third.extend_from_slice(&buf[..n]);
    write_handshake_frame(stream, &third, deadline)?;

    let mut transport = handshake.into_transport_mode()?;

    // Wait for the controller's encrypted acknowledgement. A wrong pairing code
    // makes the controller reject message 3 and answer with a plaintext 0x7f
    // error frame, which is recognized here before any Noise decryption.
    let ack = read_handshake_frame(stream, deadline)?;
    match ack[0] {
        TYPE_HANDSHAKE_ERROR => {
            return Err(Error::PairingRejected(decode_error_reason(&ack[1..])));
        }
        TYPE_TRANSPORT_RESP => {
            let mut plaintext = [0u8; 128];
            let n = transport
                .read_message(&ack[1..], &mut plaintext)
                .map_err(|_| Error::PairingRejected("handshake confirmation failed".to_string()))?;
            if &plaintext[..n] != HANDSHAKE_ACK {
                return Err(Error::InvalidFrame(
                    "invalid handshake acknowledgement".to_string(),
                ));
            }
        }
        other => {
            return Err(Error::InvalidFrame(format!(
                "unexpected handshake frame type 0x{other:02x}"
            )));
        }
    }

    let _ = stream.set_read_timeout(None);
    let _ = stream.set_write_timeout(None);
    Ok(ClientHandshake {
        transport,
        server_fingerprint,
    })
}

fn apply_read_deadline(stream: &TcpStream, deadline: Option<Instant>) -> Result<()> {
    if let Some(deadline) = deadline {
        let remaining = deadline
            .checked_duration_since(Instant::now())
            .filter(|duration| !duration.is_zero())
            .ok_or(Error::Timeout)?;
        stream.set_read_timeout(Some(remaining))?;
    }
    Ok(())
}

/// Reads one length-prefixed frame from an established connection.
///
/// A timeout before the first byte is reported as [`Error::Timeout`] so the
/// worker can poll its stop flag. A timeout or EOF in the middle of a frame is
/// fatal: the stream is left at an unknown position and must be closed.
fn read_frame(stream: &TcpStream, max_len: usize) -> Result<Vec<u8>> {
    read_frame_inner(stream, max_len, None)
}

/// Reads one frame while enforcing an absolute deadline across all partial
/// reads, recomputing the socket timeout before each read so a slow trickle
/// cannot extend the total wait.
fn read_frame_inner(
    stream: &TcpStream,
    max_len: usize,
    deadline: Option<Instant>,
) -> Result<Vec<u8>> {
    let mut reader = stream;
    let mut header = [0u8; 4];

    loop {
        apply_read_deadline(stream, deadline)?;
        match reader.read(&mut header[..1]) {
            Ok(0) => return Err(Error::ConnectionClosed),
            Ok(_) => break,
            Err(err) if err.kind() == ErrorKind::Interrupted => continue,
            Err(err) if is_io_timeout(&err) => return Err(Error::Timeout),
            Err(err) => return Err(Error::Io(err)),
        }
    }
    let mut got = 1;
    while got < header.len() {
        apply_read_deadline(stream, deadline)?;
        match reader.read(&mut header[got..]) {
            Ok(0) => {
                return Err(Error::InvalidFrame(
                    "connection closed mid-header".to_string(),
                ));
            }
            Ok(n) => got += n,
            Err(err) if err.kind() == ErrorKind::Interrupted => continue,
            Err(err) if is_io_timeout(&err) && deadline.is_some() => {
                return Err(Error::Timeout);
            }
            Err(err) => return Err(Error::Io(err)),
        }
    }
    let len = u32::from_be_bytes(header) as usize;
    if len == 0 {
        return Err(Error::InvalidFrame("empty frame".to_string()));
    }
    if len > max_len {
        return Err(Error::FrameTooLarge { len, max: max_len });
    }
    let mut payload = vec![0u8; len];
    let mut got = 0;
    while got < len {
        apply_read_deadline(stream, deadline)?;
        match reader.read(&mut payload[got..]) {
            Ok(0) => {
                return Err(Error::InvalidFrame(
                    "connection closed mid-frame".to_string(),
                ));
            }
            Ok(n) => got += n,
            Err(err) if err.kind() == ErrorKind::Interrupted => continue,
            Err(err) if is_io_timeout(&err) && deadline.is_some() => {
                return Err(Error::Timeout);
            }
            Err(err) => return Err(Error::Io(err)),
        }
    }
    Ok(payload)
}

fn write_frame(stream: &TcpStream, payload: &[u8], max_len: usize) -> Result<()> {
    if payload.is_empty() {
        return Err(Error::InvalidFrame("empty frame".to_string()));
    }
    if payload.len() > max_len {
        return Err(Error::FrameTooLarge {
            len: payload.len(),
            max: max_len,
        });
    }
    let mut frame = Vec::with_capacity(4 + payload.len());
    frame.extend_from_slice(&(payload.len() as u32).to_be_bytes());
    frame.extend_from_slice(payload);
    let mut writer = stream;
    writer.write_all(&frame)?;
    Ok(())
}

/// An authenticated, encrypted JSON channel over TCP.
///
/// Reads happen on a cloned socket handle outside the cipher lock, so one
/// thread may block in `recv` while other threads call `send`. Sends are
/// serialized by the cipher lock; writes are never interleaved on the wire.
pub(crate) struct SecureChannel {
    read_stream: TcpStream,
    write_stream: TcpStream,
    transport: Mutex<TransportState>,
    send_kind: u8,
    recv_kind: u8,
    /// Effective frame limit (configured limit clamped to the Noise maximum).
    max_frame_len: usize,
}

impl SecureChannel {
    pub(crate) fn new(
        stream: &TcpStream,
        transport: TransportState,
        max_frame_len: usize,
    ) -> Result<Arc<Self>> {
        if !(MIN_FRAME_LEN..=MAX_FRAME_LEN).contains(&max_frame_len) {
            return Err(Error::InvalidConfig(format!(
                "max_frame_len must be between {MIN_FRAME_LEN} and {MAX_FRAME_LEN} bytes"
            )));
        }
        let initiator = transport.is_initiator();
        let read_stream = stream.try_clone()?;
        let write_stream = stream.try_clone()?;
        let (send_kind, recv_kind) = if initiator {
            (TYPE_TRANSPORT_INIT, TYPE_TRANSPORT_RESP)
        } else {
            (TYPE_TRANSPORT_RESP, TYPE_TRANSPORT_INIT)
        };
        Ok(Arc::new(Self {
            read_stream,
            write_stream,
            transport: Mutex::new(transport),
            send_kind,
            recv_kind,
            max_frame_len: max_frame_len.min(MAX_TRANSPORT_FRAME_LEN),
        }))
    }

    /// Serializes, encrypts and writes one message.
    pub(crate) fn send<T: Serialize>(&self, message: &T) -> Result<()> {
        let plaintext = serde_json::to_vec(message)?;
        let frame_len = plaintext.len().saturating_add(1 + FRAME_TAG_LEN);
        if plaintext.len() > MAX_PLAINTEXT_LEN || frame_len > self.max_frame_len {
            return Err(Error::FrameTooLarge {
                len: frame_len,
                max: self.max_frame_len,
            });
        }
        let mut transport = lock(&self.transport);
        let mut ciphertext = vec![0u8; plaintext.len() + FRAME_TAG_LEN + 16];
        let n = transport.write_message(&plaintext, &mut ciphertext)?;
        ciphertext.truncate(n);
        let mut frame = Vec::with_capacity(1 + n);
        frame.push(self.send_kind);
        frame.extend_from_slice(&ciphertext);
        // Keep the cipher lock across the write so nonce order equals wire order.
        write_frame(&self.write_stream, &frame, self.max_frame_len)?;
        Ok(())
    }

    /// Reads, authenticates, decrypts and deserializes one message.
    pub(crate) fn recv<T: DeserializeOwned>(&self) -> Result<T> {
        let frame = read_frame(&self.read_stream, self.max_frame_len)?;
        self.decode_frame(frame)
    }

    /// Like [`Self::recv`], but enforces an absolute deadline across all
    /// partial socket reads of the frame.
    pub(crate) fn recv_deadline<T: DeserializeOwned>(&self, deadline: Instant) -> Result<T> {
        let frame = read_frame_inner(&self.read_stream, self.max_frame_len, Some(deadline))?;
        self.decode_frame(frame)
    }

    fn decode_frame<T: DeserializeOwned>(&self, frame: Vec<u8>) -> Result<T> {
        let kind = frame[0];
        if kind != self.recv_kind {
            return Err(Error::Protocol(format!(
                "unexpected frame type 0x{kind:02x} (expected 0x{:02x})",
                self.recv_kind
            )));
        }
        let ciphertext = &frame[1..];
        if ciphertext.len() < FRAME_TAG_LEN || ciphertext.len() > MAX_NOISE_MESSAGE_LEN {
            return Err(Error::Protocol(format!(
                "invalid encrypted frame length {}",
                ciphertext.len()
            )));
        }
        let mut transport = lock(&self.transport);
        let mut plaintext = vec![0u8; ciphertext.len()];
        let n = transport
            .read_message(ciphertext, &mut plaintext)
            .map_err(|err| Error::Protocol(format!("decryption failed: {err}")))?;
        plaintext.truncate(n);
        serde_json::from_slice(&plaintext)
            .map_err(|err| Error::Protocol(format!("invalid message payload: {err}")))
    }

    /// Largest raw stdout/stderr chunk that is guaranteed to fit into one
    /// encrypted `JobOutput` frame even if every byte needs JSON escaping.
    pub(crate) fn max_output_chunk_len(&self) -> usize {
        let overhead = 1 + FRAME_TAG_LEN + 512;
        let available = self.max_frame_len.saturating_sub(overhead);
        (available / 6).clamp(64, 8192)
    }

    pub(crate) fn set_read_timeout(&self, timeout: Option<Duration>) -> Result<()> {
        self.read_stream.set_read_timeout(timeout)?;
        Ok(())
    }

    pub(crate) fn set_write_timeout(&self, timeout: Option<Duration>) -> Result<()> {
        self.write_stream.set_write_timeout(timeout)?;
        Ok(())
    }

    /// Shuts down the underlying socket; blocked `recv` calls wake up promptly.
    pub(crate) fn shutdown(&self) {
        let _ = self.read_stream.shutdown(std::net::Shutdown::Both);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::crypto::derive_psk;
    use crate::StaticKey;
    use std::net::TcpListener;
    use std::thread;

    fn test_psk(label: &str) -> [u8; 32] {
        derive_psk(label)
    }

    fn write_raw_frame(stream: &mut TcpStream, payload: &[u8]) {
        stream
            .write_all(&(payload.len() as u32).to_be_bytes())
            .unwrap();
        stream.write_all(payload).unwrap();
        stream.flush().unwrap();
    }

    fn write_raw_header(stream: &mut TcpStream, len: u32) {
        stream.write_all(&len.to_be_bytes()).unwrap();
        stream.flush().unwrap();
    }

    fn read_raw_frame(stream: &mut TcpStream) -> Vec<u8> {
        let mut header = [0u8; 4];
        stream.read_exact(&mut header).unwrap();
        let len = u32::from_be_bytes(header) as usize;
        let mut payload = vec![0u8; len];
        stream.read_exact(&mut payload).unwrap();
        payload
    }

    fn raw_client(
        addr: std::net::SocketAddr,
        identity: &StaticKey,
        psk: &[u8; 32],
    ) -> (TcpStream, TransportState) {
        let mut stream = TcpStream::connect(addr).unwrap();
        stream.set_nodelay(true).unwrap();
        stream
            .set_read_timeout(Some(Duration::from_secs(3)))
            .unwrap();
        let handshake =
            client_handshake(&mut stream, identity, psk, None, Duration::from_secs(3)).unwrap();
        (stream, handshake.transport)
    }

    fn encrypt_raw_client_frame(
        transport: &mut TransportState,
        message: &ClientMessage,
    ) -> Vec<u8> {
        let plaintext = serde_json::to_vec(message).unwrap();
        let mut ciphertext = vec![0u8; plaintext.len() + 32];
        let n = transport
            .write_message(&plaintext, &mut ciphertext)
            .unwrap();
        let mut frame = Vec::with_capacity(1 + n);
        frame.push(TYPE_TRANSPORT_INIT);
        frame.extend_from_slice(&ciphertext[..n]);
        frame
    }

    fn start_raw_server<F>(
        psk: [u8; 32],
        action: F,
    ) -> (
        StaticKey,
        std::net::SocketAddr,
        thread::JoinHandle<Result<ClientMessage>>,
    )
    where
        F: FnOnce(Arc<SecureChannel>) -> Result<ClientMessage> + Send + 'static,
    {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let identity = StaticKey::generate().unwrap();
        let server_identity = identity.clone();
        let handle = thread::spawn(move || {
            let (mut stream, _) = listener.accept().unwrap();
            stream.set_nodelay(true).unwrap();
            let hs = server_handshake(&mut stream, &server_identity, &psk, Duration::from_secs(3))?;
            let channel = SecureChannel::new(&stream, hs.transport, MAX_FRAME_LEN)?;
            action(channel)
        });
        (identity, addr, handle)
    }

    #[test]
    fn handshake_with_pinned_fingerprint_and_transport_roundtrip() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let server_identity = StaticKey::generate().unwrap();
        let client_identity = StaticKey::generate().unwrap();
        let expected_server_public = server_identity.public_key();
        let expected_client_public = client_identity.public_key();
        let psk = test_psk("roundtrip-pairing-code");
        let server_identity_for_thread = server_identity.clone();

        let server_thread = thread::spawn(move || -> Result<()> {
            let (mut stream, _) = listener.accept().unwrap();
            stream.set_nodelay(true).unwrap();
            let hs = server_handshake(
                &mut stream,
                &server_identity_for_thread,
                &psk,
                Duration::from_secs(3),
            )?;
            assert_eq!(hs.remote_static, expected_client_public);
            let channel = SecureChannel::new(&stream, hs.transport, MAX_FRAME_LEN)?;
            let _ = channel.set_read_timeout(Some(Duration::from_secs(3)));
            channel.send(&ServerMessage::Ping { nonce: 7 })?;
            let reply = channel.recv::<ClientMessage>()?;
            assert_eq!(reply, ClientMessage::Pong { nonce: 7 });
            Ok(())
        });

        let mut stream = TcpStream::connect(addr).unwrap();
        stream.set_nodelay(true).unwrap();
        let pin = server_identity.fingerprint();
        let hs = client_handshake(
            &mut stream,
            &client_identity,
            &psk,
            Some(&pin),
            Duration::from_secs(3),
        )
        .unwrap();
        assert_eq!(hs.server_fingerprint, pin);
        assert_eq!(fingerprint_for_public_key(&expected_server_public), pin);
        let channel = SecureChannel::new(&stream, hs.transport, MAX_FRAME_LEN).unwrap();
        channel
            .set_read_timeout(Some(Duration::from_secs(3)))
            .unwrap();
        let ping = channel.recv::<ServerMessage>().unwrap();
        assert_eq!(ping, ServerMessage::Ping { nonce: 7 });
        channel.send(&ClientMessage::Pong { nonce: 7 }).unwrap();
        server_thread.join().unwrap().unwrap();
    }

    #[test]
    fn send_rejects_plaintext_larger_than_one_noise_message() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let server_identity = StaticKey::generate().unwrap();
        let client_identity = StaticKey::generate().unwrap();
        let psk = test_psk("oversized-plaintext");

        let server_thread = thread::spawn(move || -> Arc<SecureChannel> {
            let (mut stream, _) = listener.accept().unwrap();
            let hs = server_handshake(&mut stream, &server_identity, &psk, Duration::from_secs(3))
                .unwrap();
            SecureChannel::new(&stream, hs.transport, MAX_FRAME_LEN).unwrap()
        });

        let mut stream = TcpStream::connect(addr).unwrap();
        let hs = client_handshake(
            &mut stream,
            &client_identity,
            &psk,
            None,
            Duration::from_secs(3),
        )
        .unwrap();
        let channel = SecureChannel::new(&stream, hs.transport, MAX_FRAME_LEN).unwrap();
        let _server_channel = server_thread.join().unwrap();

        let huge = ClientMessage::JobOutput {
            job_id: "job-1".to_string(),
            stream: OutputStream::Stdout,
            data: "x".repeat(MAX_PLAINTEXT_LEN),
        };
        match channel.send(&huge) {
            Err(Error::FrameTooLarge { len, max }) => {
                assert!(len > max);
                assert_eq!(max, MAX_TRANSPORT_FRAME_LEN);
            }
            other => panic!("expected FrameTooLarge, got {other:?}"),
        }
    }

    #[test]
    fn wrong_psk_is_rejected_cleanly_on_both_sides() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let server_identity = StaticKey::generate().unwrap();
        let client_identity = StaticKey::generate().unwrap();
        let server_psk = test_psk("server-code");
        let client_psk = test_psk("different-code");

        let server_thread = thread::spawn(move || {
            let (mut stream, _) = listener.accept().unwrap();
            server_handshake(
                &mut stream,
                &server_identity,
                &server_psk,
                Duration::from_secs(3),
            )
        });

        let mut stream = TcpStream::connect(addr).unwrap();
        let client_result = client_handshake(
            &mut stream,
            &client_identity,
            &client_psk,
            None,
            Duration::from_secs(3),
        );
        match client_result {
            Err(Error::PairingRejected(reason)) => {
                assert!(
                    reason.contains("pairing code"),
                    "unexpected reason: {reason}"
                );
            }
            other => panic!("expected client PairingRejected, got {:?}", other.err()),
        }
        drop(stream);
        match server_thread.join().unwrap() {
            Err(Error::PairingRejected(reason)) => {
                assert!(
                    reason.contains("pairing code"),
                    "unexpected reason: {reason}"
                );
            }
            other => panic!("expected server PairingRejected, got {:?}", other.err()),
        }
    }

    #[test]
    fn pinned_key_mismatch_aborts_handshake_before_third_message() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let server_identity = StaticKey::generate().unwrap();
        let other_identity = StaticKey::generate().unwrap();
        let client_identity = StaticKey::generate().unwrap();
        let psk = test_psk("pin-mismatch");
        let actual_fingerprint = server_identity.fingerprint();
        let wrong_pin = other_identity.fingerprint();

        let server_thread = thread::spawn(move || {
            let (mut stream, _) = listener.accept().unwrap();
            server_handshake(&mut stream, &server_identity, &psk, Duration::from_secs(1))
        });

        let mut stream = TcpStream::connect(addr).unwrap();
        let result = client_handshake(
            &mut stream,
            &client_identity,
            &psk,
            Some(&wrong_pin),
            Duration::from_secs(3),
        );
        match result {
            Err(Error::FingerprintMismatch { expected, actual }) => {
                assert_eq!(expected, wrong_pin);
                assert_eq!(actual, actual_fingerprint);
            }
            other => panic!("expected FingerprintMismatch, got {:?}", other.err()),
        }
        // Dropping the socket makes the waiting controller see EOF instead of message 3.
        drop(stream);
        let server_result = server_thread.join().unwrap();
        assert!(
            server_result.is_err(),
            "server must not accept an unproven client"
        );
    }

    #[test]
    fn server_handshake_times_out_on_silent_client() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let server_identity = StaticKey::generate().unwrap();
        let psk = test_psk("server-timeout");
        let server_thread = thread::spawn(move || {
            let (mut stream, _) = listener.accept().unwrap();
            server_handshake(
                &mut stream,
                &server_identity,
                &psk,
                Duration::from_millis(80),
            )
        });
        let stream = TcpStream::connect(addr).unwrap();
        let started = Instant::now();
        let result = server_thread.join().unwrap();
        assert!(
            matches!(result, Err(Error::HandshakeTimeout)),
            "{:?}",
            result.err()
        );
        assert!(started.elapsed() < Duration::from_secs(2));
        drop(stream);
    }

    #[test]
    fn client_handshake_times_out_on_silent_server() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let client_identity = StaticKey::generate().unwrap();
        let psk = test_psk("client-timeout");
        let server_thread = thread::spawn(move || {
            let (stream, _) = listener.accept().unwrap();
            // Hold the connection open without answering.
            thread::sleep(Duration::from_millis(250));
            drop(stream);
        });
        let mut stream = TcpStream::connect(addr).unwrap();
        let started = Instant::now();
        let result = client_handshake(
            &mut stream,
            &client_identity,
            &psk,
            None,
            Duration::from_millis(80),
        );
        assert!(
            matches!(result, Err(Error::HandshakeTimeout)),
            "{:?}",
            result.err()
        );
        assert!(started.elapsed() < Duration::from_secs(2));
        drop(stream);
        server_thread.join().unwrap();
    }

    #[test]
    fn deadline_read_rejects_slow_trickled_frame_at_absolute_deadline() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let writer = thread::spawn(move || {
            let (mut stream, _) = listener.accept().unwrap();
            for byte in [0u8, 0, 0, 4] {
                if stream.write_all(&[byte]).is_err() {
                    break;
                }
                let _ = stream.flush();
                thread::sleep(Duration::from_millis(60));
            }
        });
        let stream = TcpStream::connect(addr).unwrap();
        let deadline = Instant::now() + Duration::from_millis(100);
        let started = Instant::now();
        let result = read_frame_inner(&stream, 1024, Some(deadline));
        let elapsed = started.elapsed();
        assert!(
            matches!(result, Err(Error::Timeout)),
            "expected deadline timeout, got {:?}",
            result.err()
        );
        assert!(
            elapsed >= Duration::from_millis(70) && elapsed < Duration::from_millis(300),
            "deadline read took {elapsed:?}"
        );
        drop(stream);
        let _ = writer.join();
    }

    #[test]
    fn oversized_and_invalid_handshake_frames_are_rejected() {
        let psk = test_psk("handshake-frames");
        let identity = StaticKey::generate().unwrap();
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let server_identity = identity.clone();
        let server_thread = thread::spawn(move || {
            let (mut stream, _) = listener.accept().unwrap();
            server_handshake(&mut stream, &server_identity, &psk, Duration::from_secs(2))
        });
        let mut client = TcpStream::connect(addr).unwrap();
        client
            .set_read_timeout(Some(Duration::from_secs(2)))
            .unwrap();
        let declared = (MAX_FRAME_LEN as u32) + 1;
        write_raw_header(&mut client, declared);
        let error_frame = read_raw_frame(&mut client);
        assert_eq!(error_frame[0], TYPE_HANDSHAKE_ERROR);
        let text = String::from_utf8_lossy(&error_frame[1..]);
        assert!(text.contains("frame too large"), "{text}");
        drop(client);
        match server_thread.join().unwrap() {
            Err(Error::FrameTooLarge { len, max }) => {
                assert_eq!(len, declared as usize);
                assert_eq!(max, HANDSHAKE_MAX_FRAME_LEN);
            }
            other => panic!("expected FrameTooLarge, got {:?}", other.err()),
        }

        // Valid small length, but the first payload byte is not a handshake type.
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let server_identity = identity.clone();
        let server_thread = thread::spawn(move || {
            let (mut stream, _) = listener.accept().unwrap();
            server_handshake(&mut stream, &server_identity, &psk, Duration::from_secs(2))
        });
        let mut client = TcpStream::connect(addr).unwrap();
        client
            .set_read_timeout(Some(Duration::from_secs(2)))
            .unwrap();
        write_raw_frame(&mut client, &[0x42, 1, 2, 3]);
        let error_frame = read_raw_frame(&mut client);
        assert_eq!(error_frame[0], TYPE_HANDSHAKE_ERROR);
        assert!(
            String::from_utf8_lossy(&error_frame[1..]).contains("unexpected handshake frame type")
        );
        drop(client);
        match server_thread.join().unwrap() {
            Err(Error::InvalidFrame(reason)) => {
                assert!(
                    reason.contains("unexpected handshake frame type"),
                    "{reason}"
                )
            }
            other => panic!("expected InvalidFrame, got {:?}", other.err()),
        }
    }

    #[test]
    fn transport_rejects_corrupt_ciphertext() {
        let psk = test_psk("corrupt-ciphertext");
        let (_server_id, addr, server_thread) = start_raw_server(psk, |channel| {
            let _ = channel.set_read_timeout(Some(Duration::from_secs(2)));
            channel.recv::<ClientMessage>()
        });
        let client_identity = StaticKey::generate().unwrap();
        let (mut stream, _transport) = raw_client(addr, &client_identity, &psk);
        let mut frame = vec![TYPE_TRANSPORT_INIT];
        frame.extend_from_slice(&[0u8; 48]); // plausible length, invalid Poly1305 tag
        write_raw_frame(&mut stream, &frame);
        match server_thread.join().unwrap() {
            Err(Error::Protocol(reason)) => {
                assert!(reason.contains("decryption failed"), "{reason}")
            }
            other => panic!("expected decryption failure, got {other:?}"),
        }
    }

    #[test]
    fn transport_rejects_wrong_direction_empty_and_oversized_frames() {
        // Wrong frame type for the client -> controller direction.
        let psk = test_psk("wrong-direction");
        let (_server_id, addr, server_thread) = start_raw_server(psk, |channel| {
            let _ = channel.set_read_timeout(Some(Duration::from_secs(2)));
            channel.recv::<ClientMessage>()
        });
        let client_identity = StaticKey::generate().unwrap();
        let (mut stream, _transport) = raw_client(addr, &client_identity, &psk);
        write_raw_frame(&mut stream, &[TYPE_TRANSPORT_RESP, 0, 1, 2, 3]);
        match server_thread.join().unwrap() {
            Err(Error::Protocol(reason)) => {
                assert!(reason.contains("unexpected frame type"), "{reason}")
            }
            other => panic!("expected wrong-direction error, got {other:?}"),
        }
        drop(stream);

        // Zero-length frame.
        let (_server_id, addr, server_thread) = start_raw_server(psk, |channel| {
            let _ = channel.set_read_timeout(Some(Duration::from_secs(2)));
            channel.recv::<ClientMessage>()
        });
        let (mut stream, _transport) = raw_client(addr, &client_identity, &psk);
        write_raw_header(&mut stream, 0);
        match server_thread.join().unwrap() {
            Err(Error::InvalidFrame(reason)) => assert!(reason.contains("empty frame"), "{reason}"),
            other => panic!("expected empty-frame error, got {other:?}"),
        }
        drop(stream);

        // Declared frame larger than the 1 MiB ceiling (and larger than Noise's limit).
        let (_server_id, addr, server_thread) = start_raw_server(psk, |channel| {
            let _ = channel.set_read_timeout(Some(Duration::from_secs(2)));
            channel.recv::<ClientMessage>()
        });
        let (mut stream, _transport) = raw_client(addr, &client_identity, &psk);
        let declared = (MAX_FRAME_LEN as u32) + 1;
        write_raw_header(&mut stream, declared);
        match server_thread.join().unwrap() {
            Err(Error::FrameTooLarge { len, max }) => {
                assert_eq!(len, declared as usize);
                assert_eq!(max, MAX_TRANSPORT_FRAME_LEN);
            }
            other => panic!("expected FrameTooLarge, got {other:?}"),
        }
    }

    #[test]
    fn transport_rejects_replayed_ciphertext() {
        let psk = test_psk("replay");
        let (_server_id, addr, server_thread) = start_raw_server(psk, |channel| {
            let _ = channel.set_read_timeout(Some(Duration::from_secs(2)));
            let first = channel
                .recv::<ClientMessage>()
                .expect("first frame is valid");
            match first {
                ClientMessage::Pong { nonce } => assert_eq!(nonce, 99),
                other => panic!("unexpected first message: {other:?}"),
            }
            // The exact same ciphertext is replayed; the receive nonce advanced
            // so the authentication tag must fail.
            channel.recv::<ClientMessage>()
        });
        let client_identity = StaticKey::generate().unwrap();
        let (mut stream, mut transport) = raw_client(addr, &client_identity, &psk);
        let frame = encrypt_raw_client_frame(&mut transport, &ClientMessage::Pong { nonce: 99 });
        write_raw_frame(&mut stream, &frame);
        write_raw_frame(&mut stream, &frame);
        match server_thread.join().unwrap() {
            Err(Error::Protocol(reason)) => {
                assert!(reason.contains("decryption failed"), "{reason}")
            }
            other => panic!("expected replay to fail decryption, got {other:?}"),
        }
    }
}
