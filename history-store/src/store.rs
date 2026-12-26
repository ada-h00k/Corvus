//! Encrypted chat-history store.
//!
//! File layout (all integers little endian):
//!
//! ```text
//! header (105 bytes)
//!   "SCQH" | version u8 | argon2 m_kib u32 | t u32 | p u32 | salt[16]   <- authenticated (AAD)
//!   wrap_nonce[24] | wrapped_dek[32 + 16 tag]
//! records, appended one after another
//!   len u32 | nonce[24] | ciphertext+tag      (len = 24 + ciphertext.len())
//! ```
//!
//! * A random 32 byte data key (DEK) encrypts all records with XChaCha20-Poly1305.
//! * The DEK is wrapped with a key derived from the passphrase via Argon2id.
//!   Changing the passphrase rotates the DEK and re-encrypts every record, so a
//!   backup taken before the change cannot decrypt data written after it.
//! * Every record is authenticated together with its sequence number, so
//!   reordering or removing records in the middle of the file is detected.
//!   (Removing records at the very end cannot be detected by an append-only log.)

use std::fmt;
use std::fs::{self, File, OpenOptions};
use std::io::{self, BufReader, Read, Write};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};

use std::collections::BTreeMap;

use argon2::{Algorithm, Argon2, Block, Params, Version};
use chacha20poly1305::aead::{Aead, KeyInit, Payload};
use chacha20poly1305::{Key, XChaCha20Poly1305, XNonce};

use crate::json::{self, Value};
use crate::rng;
use crate::secret::{self, Zeroizing};

const MAGIC: &[u8; 4] = b"SCQH";
const VERSION: u8 = 1;
const SALT_LEN: usize = 16;
const NONCE_LEN: usize = 24;
const KEY_LEN: usize = 32;
const TAG_LEN: usize = 16;
const AAD_LEN: usize = 4 + 1 + 12 + SALT_LEN; // magic, version, kdf params, salt
const HEADER_LEN: usize = AAD_LEN + NONCE_LEN + KEY_LEN + TAG_LEN;
const MAX_RECORD: usize = 16 * 1024 * 1024;
// Ceilings for the KDF parameters in the file header. Parsed before the
// passphrase is checked, so a crafted file must never be able to request
// gigabytes of memory or a long CPU burn.
const MAX_KDF_M_KIB: u32 = 512 * 1024;
const MAX_KDF_T: u32 = 10;
const MAX_KDF_P: u32 = 4;

/// Argon2id cost parameters.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct KdfParams {
    pub m_kib: u32,
    pub t: u32,
    pub p: u32,
}

impl Default for KdfParams {
    fn default() -> Self {
        // 64 MiB, 3 passes, 1 lane: well above the OWASP minimum for Argon2id.
        KdfParams { m_kib: 64 * 1024, t: 3, p: 1 }
    }
}

#[derive(Debug)]
pub enum StoreError {
    EmptyPassphrase,
    WrongPassphrase,
    Corrupt(String),
    AlreadyExists,
    Io(io::Error),
    Crypto(String),
    /// A single record exceeded `MAX_RECORD` and was refused before being written.
    /// (open() rejects such frames as Corrupt: writing them would make the file
    /// unreadable on the next start.)
    TooLarge(String),
}

impl fmt::Display for StoreError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            StoreError::EmptyPassphrase => write!(f, "a nonempty history secret is required"),
            StoreError::WrongPassphrase => write!(f, "wrong passphrase"),
            StoreError::Corrupt(m) => write!(f, "history file is corrupt: {m}"),
            StoreError::AlreadyExists => write!(f, "history file already exists"),
            StoreError::Io(e) => write!(f, "I/O error: {e}"),
            StoreError::Crypto(m) => write!(f, "crypto error: {m}"),
            StoreError::TooLarge(m) => write!(f, "record too large: {m}"),
        }
    }
}

impl std::error::Error for StoreError {}

impl From<io::Error> for StoreError {
    fn from(e: io::Error) -> Self {
        StoreError::Io(e)
    }
}

/// One logical entry of the history log.
///
/// Messages are identified by `(ts, au)`: timestamp in ms and author key.
/// Records written by older versions (without `au`/`d`) stay readable.
#[derive(Clone, Debug, PartialEq)]
pub enum Record {
    /// A chat message. `d` carries optional extras: `q` (quote) and `at` (attachments).
    Msg {
        c: String,
        ts: i64,
        s: String,
        x: String,
        o: bool,
        au: String,
        d: Value,
    },
    /// Display name learnt from an incoming message.
    Name { c: String, n: String },
    /// Locally assigned contact nickname.
    Nickname { c: String, n: String },
    /// Conversation deleted (only used if a log is not compacted).
    Del { c: String },
    /// Merge `d` into the extras of message `(ts, au)` (e.g. a late thumbnail).
    Upd { c: String, ts: i64, au: String, d: Value },
    /// Reaction `e` by `by` to message `(ts, au)`; empty `e` removes it.
    React { c: String, ts: i64, au: String, by: String, e: String },
    /// Archive state: `v` = archived here, `s` = last state seen from signal-cli.
    Archive { c: String, v: bool, s: bool },
    /// Local "mute notifications" flag of a conversation.
    Mute { c: String, v: bool },
    /// Signal disappearing-message timer in seconds (0 = disabled).
    Expiration { c: String, v: i64 },
    /// One vote on a poll by `by` on the poll message `(ts, au)`. `oi` holds the
    /// chosen option indexes (an empty list takes the vote back), `vc` the voter's
    /// sequence number and `vt` the vote timestamp.
    PollVote { c: String, ts: i64, au: String, by: String, oi: Vec<i64>, vc: i64, vt: i64 },
    /// A pinned message. `at` is when the pin was received/sent (local clock) and
    /// `d` its duration in seconds (-1 = forever); `rm` removes the pin again.
    /// Written by the Qt app at Records.cpp:pin.
    Pin { c: String, ts: i64, au: String, by: String, at: i64, d: i64, rm: bool },
    /// Conversation blocked (signal-cli "block" state synced from the phone).
    Blocked { c: String, v: bool },
    /// Message request declined (the conversation was never opened).
    Declined { c: String },
}

/// Incremental writer for one flat JSON object with a fixed key order.
struct ObjWriter(String);

impl ObjWriter {
    fn new(tag: &str) -> Self {
        let mut s = String::from("{\"t\":");
        json::write_str(&mut s, tag);
        ObjWriter(s)
    }
    fn key(&mut self, k: &str) {
        self.0.push(',');
        json::write_str(&mut self.0, k);
        self.0.push(':');
    }
    fn str(mut self, k: &str, v: &str) -> Self {
        self.key(k);
        json::write_str(&mut self.0, v);
        self
    }
    fn int(mut self, k: &str, v: i64) -> Self {
        self.key(k);
        self.0.push_str(&v.to_string());
        self
    }
    fn bool(mut self, k: &str, v: bool) -> Self {
        self.key(k);
        self.0.push_str(if v { "true" } else { "false" });
        self
    }
    fn val(mut self, k: &str, v: &Value) -> Self {
        self.key(k);
        v.write_to(&mut self.0);
        self
    }
    fn end(mut self) -> String {
        self.0.push('}');
        self.0
    }
}

type Fields = BTreeMap<String, Value>;

fn field<'a>(o: &'a Fields, k: &str) -> Result<&'a Value, json::Error> {
    o.get(k).ok_or_else(|| json::Error(format!("missing field `{k}`")))
}
fn f_str(o: &Fields, k: &str) -> Result<String, json::Error> {
    field(o, k)?.as_str().map(str::to_owned).ok_or_else(|| json::Error(format!("field `{k}` must be a string")))
}
fn f_i64(o: &Fields, k: &str) -> Result<i64, json::Error> {
    field(o, k)?.as_i64().ok_or_else(|| json::Error(format!("field `{k}` must be an integer")))
}
fn f_bool(o: &Fields, k: &str) -> Result<bool, json::Error> {
    field(o, k)?.as_bool().ok_or_else(|| json::Error(format!("field `{k}` must be a boolean")))
}
fn f_i64_arr(o: &Fields, k: &str) -> Result<Vec<i64>, json::Error> {
    let items = match field(o, k)? {
        Value::Arr(items) => items,
        _ => return Err(json::Error(format!("field `{k}` must be an array of integers"))),
    };
    items
        .iter()
        .map(Value::as_i64)
        .collect::<Option<Vec<i64>>>()
        .ok_or_else(|| json::Error(format!("field `{k}` must be an array of integers")))
}

impl Record {
    fn conversation(&self) -> &str {
        match self {
            Self::Msg { c, .. }
            | Self::Name { c, .. }
            | Self::Nickname { c, .. }
            | Self::Del { c }
            | Self::Upd { c, .. }
            | Self::React { c, .. }
            | Self::Archive { c, .. }
            | Self::Mute { c, .. }
            | Self::Expiration { c, .. }
            | Self::PollVote { c, .. }
            | Self::Pin { c, .. }
            | Self::Blocked { c, .. }
            | Self::Declined { c } => c,
        }
    }

    /// Compact JSON object; the tag `t` comes first.
    pub fn to_json(&self) -> String {
        match self {
            Record::Msg { c, ts, s, x, o, au, d } => {
                let w = ObjWriter::new("m").str("c", c).int("ts", *ts).str("s", s).str("x", x).bool("o", *o).str("au", au);
                let w = if d.is_null() { w } else { w.val("d", d) };
                w.end()
            }
            Record::Name { c, n } => ObjWriter::new("n").str("c", c).str("n", n).end(),
            Record::Nickname { c, n } => ObjWriter::new("p").str("c", c).str("n", n).end(),
            Record::Del { c } => ObjWriter::new("d").str("c", c).end(),
            Record::Upd { c, ts, au, d } => ObjWriter::new("u").str("c", c).int("ts", *ts).str("au", au).val("d", d).end(),
            Record::React { c, ts, au, by, e } => {
                ObjWriter::new("r").str("c", c).int("ts", *ts).str("au", au).str("by", by).str("e", e).end()
            }
            Record::Archive { c, v, s } => ObjWriter::new("a").str("c", c).bool("v", *v).bool("s", *s).end(),
            Record::Mute { c, v } => ObjWriter::new("k").str("c", c).bool("v", *v).end(),
            Record::Expiration { c, v } => ObjWriter::new("e").str("c", c).int("v", *v).end(),
            Record::PollVote { c, ts, au, by, oi, vc, vt } => {
                let oi: Vec<Value> = oi.iter().map(|&i| Value::from_i64(i)).collect();
                ObjWriter::new("pv")
                    .str("c", c)
                    .int("ts", *ts)
                    .str("au", au)
                    .str("by", by)
                    .val("oi", &Value::Arr(oi))
                    .int("vc", *vc)
                    .int("vt", *vt)
                    .end()
            }
            Record::Pin { c, ts, au, by, at, d, rm } => {
                // Records.cpp only writes "rm" for an actual unpin; keep the same shape.
                let w = ObjWriter::new("pi").str("c", c).int("ts", *ts).str("au", au).str("by", by).int("at", *at).int("d", *d);
                let w = if *rm { w.bool("rm", true) } else { w };
                w.end()
            }
            Record::Blocked { c, v } => ObjWriter::new("b").str("c", c).bool("v", *v).end(),
            Record::Declined { c } => ObjWriter::new("j").str("c", c).end(),
        }
    }

    /// Build a record from a parsed JSON object. Unknown extra keys are ignored;
    /// `au` and `d` of a message are optional (records of older versions).
    pub fn from_value(v: &Value) -> Result<Record, json::Error> {
        let Value::Obj(o) = v else {
            return Err(json::Error("record must be a JSON object".into()));
        };
        let tag = f_str(o, "t")?;
        Ok(match tag.as_str() {
            "m" => Record::Msg {
                c: f_str(o, "c")?,
                ts: f_i64(o, "ts")?,
                s: f_str(o, "s")?,
                x: f_str(o, "x")?,
                o: f_bool(o, "o")?,
                au: if o.contains_key("au") { f_str(o, "au")? } else { String::new() },
                d: o.get("d").cloned().unwrap_or(Value::Null),
            },
            "n" => Record::Name { c: f_str(o, "c")?, n: f_str(o, "n")? },
            "p" => Record::Nickname { c: f_str(o, "c")?, n: f_str(o, "n")? },
            "d" => Record::Del { c: f_str(o, "c")? },
            "u" => Record::Upd { c: f_str(o, "c")?, ts: f_i64(o, "ts")?, au: f_str(o, "au")?, d: field(o, "d")?.clone() },
            "r" => Record::React {
                c: f_str(o, "c")?,
                ts: f_i64(o, "ts")?,
                au: f_str(o, "au")?,
                by: f_str(o, "by")?,
                e: f_str(o, "e")?,
            },
            "a" => Record::Archive { c: f_str(o, "c")?, v: f_bool(o, "v")?, s: f_bool(o, "s")? },
            "k" => Record::Mute { c: f_str(o, "c")?, v: f_bool(o, "v")? },
            "e" => Record::Expiration { c: f_str(o, "c")?, v: f_i64(o, "v")? },
            "pv" => Record::PollVote {
                c: f_str(o, "c")?,
                ts: f_i64(o, "ts")?,
                au: f_str(o, "au")?,
                by: f_str(o, "by")?,
                oi: f_i64_arr(o, "oi")?,
                vc: f_i64(o, "vc")?,
                vt: f_i64(o, "vt")?,
            },
            "pi" => Record::Pin {
                c: f_str(o, "c")?,
                ts: f_i64(o, "ts")?,
                au: f_str(o, "au")?,
                by: f_str(o, "by")?,
                at: f_i64(o, "at")?,
                d: f_i64(o, "d")?,
                rm: o.get("rm").and_then(Value::as_bool).unwrap_or(false),
            },
            "b" => Record::Blocked { c: f_str(o, "c")?, v: f_bool(o, "v")? },
            "j" => Record::Declined { c: f_str(o, "c")? },
            other => return Err(json::Error(format!("unknown record type `{other}`"))),
        })
    }

    pub fn from_json(text: &str) -> Result<Record, json::Error> {
        Record::from_value(&Value::parse(text)?)
    }

    pub fn from_slice(bytes: &[u8]) -> Result<Record, json::Error> {
        Record::from_value(&Value::parse_slice(bytes)?)
    }

    /// Parse a JSON array of records.
    pub fn vec_from_json(text: &str) -> Result<Vec<Record>, json::Error> {
        match Value::parse(text)? {
            Value::Arr(items) => items.iter().map(Record::from_value).collect(),
            _ => Err(json::Error("expected a JSON array of records".into())),
        }
    }

    /// Serialize records as a JSON array.
    pub fn vec_to_json(records: &[Record]) -> String {
        let mut out = String::from("[");
        for (i, r) in records.iter().enumerate() {
            if i > 0 {
                out.push(',');
            }
            out.push_str(&r.to_json());
        }
        out.push(']');
        out
    }
}

#[derive(Clone)]
struct Header {
    params: KdfParams,
    salt: [u8; SALT_LEN],
    nonce: [u8; NONCE_LEN],
    wrapped: [u8; KEY_LEN + TAG_LEN],
}

impl Header {
    fn aad(&self) -> [u8; AAD_LEN] {
        let mut a = [0u8; AAD_LEN];
        a[..4].copy_from_slice(MAGIC);
        a[4] = VERSION;
        a[5..9].copy_from_slice(&self.params.m_kib.to_le_bytes());
        a[9..13].copy_from_slice(&self.params.t.to_le_bytes());
        a[13..17].copy_from_slice(&self.params.p.to_le_bytes());
        a[17..].copy_from_slice(&self.salt);
        a
    }

    fn to_bytes(&self) -> Vec<u8> {
        let mut v = Vec::with_capacity(HEADER_LEN);
        v.extend_from_slice(&self.aad());
        v.extend_from_slice(&self.nonce);
        v.extend_from_slice(&self.wrapped);
        v
    }

    fn parse(buf: &[u8]) -> Result<Header, StoreError> {
        if buf.len() < HEADER_LEN || &buf[..4] != MAGIC {
            return Err(StoreError::Corrupt("not a history file".into()));
        }
        if buf[4] != VERSION {
            return Err(StoreError::Corrupt(format!("unsupported version {}", buf[4])));
        }
        let rd = |o: usize| u32::from_le_bytes(buf[o..o + 4].try_into().unwrap());
        let params = KdfParams { m_kib: rd(5), t: rd(9), p: rd(13) };
        // Guard against absurd values in a crafted file.
        if params.m_kib < 8
            || params.m_kib > MAX_KDF_M_KIB
            || params.t == 0
            || params.t > MAX_KDF_T
            || params.p == 0
            || params.p > MAX_KDF_P
        {
            return Err(StoreError::Corrupt("implausible KDF parameters".into()));
        }
        // Slice the fixed-width fields straight out of `buf`. The HEADER_LEN
        // check above guarantees every slice has exactly the right length, so
        // these conversions cannot fail. No zero-initialized placeholder is
        // created (CodeQL rust/hard-coded-cryptographic-value).
        let salt: [u8; SALT_LEN] = buf[17..17 + SALT_LEN].try_into().expect("length checked above");
        let nonce: [u8; NONCE_LEN] =
            buf[AAD_LEN..AAD_LEN + NONCE_LEN].try_into().expect("length checked above");
        let wrapped: [u8; KEY_LEN + TAG_LEN] =
            buf[AAD_LEN + NONCE_LEN..HEADER_LEN].try_into().expect("length checked above");
        Ok(Header { params, salt, nonce, wrapped })
    }

    /// Create a fresh header that wraps `dek` under a key derived from `pass`.
    fn wrap_new(pass: &str, dek: &[u8; KEY_LEN], params: KdfParams) -> Result<Header, StoreError> {
        if pass.is_empty() {
            return Err(StoreError::EmptyPassphrase);
        }
        let mut salt = [0u8; SALT_LEN];
        rng::fill(&mut salt).map_err(|e| StoreError::Crypto(e.to_string()))?;
        let mut nonce = [0u8; NONCE_LEN];
        rng::fill(&mut nonce).map_err(|e| StoreError::Crypto(e.to_string()))?;
        let mut h = Header { params, salt, nonce, wrapped: [0; KEY_LEN + TAG_LEN] };
        let kek = derive_kek(pass, &h.salt, params)?;
        let cipher = XChaCha20Poly1305::new(key_ref(&kek[..])?);
        let aad = h.aad();
        let ct = cipher
            .encrypt(nonce_ref(&h.nonce)?, Payload { msg: dek, aad: &aad })
            .map_err(|_| StoreError::Crypto("key wrapping failed".into()))?;
        h.wrapped.copy_from_slice(&ct);
        Ok(h)
    }

    fn unwrap_dek(&self, pass: &str) -> Result<Zeroizing<[u8; KEY_LEN]>, StoreError> {
        let kek = derive_kek(pass, &self.salt, self.params)?;
        let cipher = XChaCha20Poly1305::new(key_ref(&kek[..])?);
        let aad = self.aad();
        let pt = cipher
            .decrypt(nonce_ref(&self.nonce)?, Payload { msg: &self.wrapped, aad: &aad })
            .map_err(|_| StoreError::WrongPassphrase)?;
        let pt = Zeroizing::new(pt);
        if pt.len() != KEY_LEN {
            return Err(StoreError::Corrupt("bad key length".into()));
        }
        let mut dek = Zeroizing::new([0u8; KEY_LEN]);
        dek.copy_from_slice(&pt);
        Ok(dek)
    }
}

/// Checked slice -> cipher key/nonce reference (replaces the deprecated `from_slice`).
fn key_ref(b: &[u8]) -> Result<&Key, StoreError> {
    <&Key>::try_from(b).map_err(|_| StoreError::Crypto("bad key length".into()))
}

fn nonce_ref(b: &[u8]) -> Result<&XNonce, StoreError> {
    <&XNonce>::try_from(b).map_err(|_| StoreError::Crypto("bad nonce length".into()))
}

fn derive_kek(pass: &str, salt: &[u8], p: KdfParams) -> Result<Zeroizing<[u8; KEY_LEN]>, StoreError> {
    let params = Params::new(p.m_kib, p.t, p.p, Some(KEY_LEN)).map_err(|e| StoreError::Crypto(e.to_string()))?;
    let argon = Argon2::new(Algorithm::Argon2id, Version::V0x13, params.clone());
    // The working memory is provided here instead of by argon2's `alloc` feature:
    // that feature drags the `password-hash`/`phc` crates into the dependency
    // graph. Allocation failure is reported instead of aborting, and the memory
    // (derived from the passphrase) is wiped afterwards.
    let n = params.block_count();
    let mut mem = Zeroizing::new(secret::BlockMem::default());
    mem.0.try_reserve_exact(n).map_err(|_| StoreError::Crypto("out of memory".into()))?;
    mem.0.resize(n, Block::default());
    let mut out = Zeroizing::new([0u8; KEY_LEN]);
    argon
        .hash_password_into_with_memory(pass.as_bytes(), salt, &mut out[..], &mut mem.0[..])
        .map_err(|e| StoreError::Crypto(e.to_string()))?;
    Ok(out)
}

fn record_aad(seq: u64) -> [u8; 16] {
    let mut a = [0u8; 16];
    a[..8].copy_from_slice(b"SCQH-rec");
    a[8..].copy_from_slice(&seq.to_le_bytes());
    a
}

fn encrypt_with(cipher: &XChaCha20Poly1305, seq: u64, rec: &Record) -> Result<Vec<u8>, StoreError> {
    let json = Zeroizing::new(rec.to_json().into_bytes());
    // Writing must never produce a record that open() would reject as Corrupt:
    // one oversized record (e.g. a message whose record carries all its
    // attachment thumbnails) used to make the whole history fail to open.
    if json.len() > MAX_RECORD {
        return Err(StoreError::TooLarge(format!("{} bytes (limit {MAX_RECORD})", json.len())));
    }
    let mut nonce = [0u8; NONCE_LEN];
    rng::fill(&mut nonce).map_err(|e| StoreError::Crypto(e.to_string()))?;
    let aad = record_aad(seq);
    let ct = cipher
        .encrypt(nonce_ref(&nonce)?, Payload { msg: &json, aad: &aad })
        .map_err(|_| StoreError::Crypto("encryption failed".into()))?;
    let mut buf = Vec::with_capacity(4 + NONCE_LEN + ct.len());
    buf.extend_from_slice(&((NONCE_LEN + ct.len()) as u32).to_le_bytes());
    buf.extend_from_slice(&nonce);
    buf.extend_from_slice(&ct);
    Ok(buf)
}

fn encrypt_record(dek: &[u8; KEY_LEN], seq: u64, rec: &Record) -> Result<Vec<u8>, StoreError> {
    let cipher = XChaCha20Poly1305::new(key_ref(&dek[..])?);
    encrypt_with(&cipher, seq, rec)
}

fn is_history_name(name: &str) -> bool {
    name == "history.corvus"
        || name
            .strip_prefix("history-")
            .and_then(|s| s.strip_suffix(".corvus"))
            .is_some_and(|s| s.len() == 16 && s.bytes().all(|b| b.is_ascii_hexdigit() && !b.is_ascii_uppercase()))
}

fn open_new(path: &Path) -> io::Result<File> {
    let mut o = OpenOptions::new();
    // `create_new` fails on an existing path (including a symlink) instead of
    // following it, so a planted symlink cannot redirect the write.
    o.write(true).create_new(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        o.mode(0o600);
    }
    o.open(path)
}

fn open_append(path: &Path) -> io::Result<File> {
    OpenOptions::new().append(true).open(path)
}

/// Remove group and other permissions from an existing history file.
fn restrict_file_permissions(path: &Path) {
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        if let Ok(meta) = fs::metadata(path) {
            let mode = meta.permissions().mode();
            if mode & 0o077 != 0 {
                let _ = fs::set_permissions(path, fs::Permissions::from_mode(mode & !0o077));
            }
        }
    }
    #[cfg(not(unix))]
    {
        let _ = path;
    }
}

/// Write via a unique temp file + rename so a crash never leaves a
/// half-written file and a fixed temp name cannot be pre-created.
fn write_atomic(path: &Path, data: &[u8]) -> io::Result<()> {
    static COUNTER: AtomicU64 = AtomicU64::new(0);
    let parent = path.parent().filter(|p| !p.as_os_str().is_empty()).unwrap_or_else(|| Path::new("."));
    let name = path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_else(|| "history".into());
    let mut last_error = None;
    for _ in 0..8 {
        let tmp = parent.join(format!(
            ".{name}.{}.{}.tmp",
            std::process::id(),
            COUNTER.fetch_add(1, Ordering::Relaxed)
        ));
        let mut f = match open_new(&tmp) {
            Ok(f) => f,
            Err(e) if e.kind() == io::ErrorKind::AlreadyExists => {
                last_error = Some(e);
                continue;
            }
            Err(e) => return Err(e),
        };
        let mut result = f.write_all(data).and_then(|_| f.sync_all());
        drop(f);
        if result.is_ok() {
            result = fs::rename(&tmp, path);
        }
        if result.is_err() {
            let _ = fs::remove_file(&tmp);
        }
        return result;
    }
    Err(last_error.unwrap_or_else(|| io::Error::new(io::ErrorKind::AlreadyExists, "could not create temporary file")))
}

pub struct Store {
    path: PathBuf,
    file: File,
    dek: Zeroizing<[u8; KEY_LEN]>,
    header: Header,
    seq: u64,
    len: u64,
}

impl Store {
    pub fn exists(path: &Path) -> bool {
        path.is_file()
    }

    pub fn create(path: &Path, pass: &str, params: KdfParams) -> Result<Store, StoreError> {
        if path.exists() {
            return Err(StoreError::AlreadyExists);
        }
        if let Some(dir) = path.parent() {
            let existed = dir.is_dir();
            fs::create_dir_all(dir)?;
            #[cfg(unix)]
            if !existed {
                use std::os::unix::fs::PermissionsExt;
                let _ = fs::set_permissions(dir, fs::Permissions::from_mode(0o700));
            }
        }
        let mut dek = Zeroizing::new([0u8; KEY_LEN]);
        rng::fill(&mut dek[..]).map_err(|e| StoreError::Crypto(e.to_string()))?;
        let header = Header::wrap_new(pass, &dek, params)?;
        let bytes = header.to_bytes();
        write_atomic(path, &bytes)?;
        let file = open_append(path)?;
        Ok(Store { path: path.to_path_buf(), file, dek, header, seq: 0, len: bytes.len() as u64 })
    }

    /// Open and fully decrypt the log. A partially written trailing record
    /// (crash during append) is dropped; any authentication failure is an error.
    pub fn open(path: &Path, pass: &str) -> Result<(Store, Vec<Record>), StoreError> {
        Self::open_checked(path, pass, true)
    }

    fn open_checked(path: &Path, pass: &str, repair_tail: bool) -> Result<(Store, Vec<Record>), StoreError> {
        if repair_tail {
            restrict_file_permissions(path);
        } else if !fs::symlink_metadata(path)?.is_file() {
            return Err(StoreError::AlreadyExists);
        }
        let file = File::open(path)?;
        let file_len = file.metadata()?.len();
        if file_len < HEADER_LEN as u64 {
            return Err(StoreError::Corrupt("not a history file".into()));
        }
        let mut reader = BufReader::new(file);
        let mut header_bytes = [0; HEADER_LEN];
        reader.read_exact(&mut header_bytes)?;
        let header = Header::parse(&header_bytes)?;
        let dek = header.unwrap_dek(pass)?;
        let cipher = XChaCha20Poly1305::new(key_ref(&dek[..])?);

        let mut records = Vec::new();
        let mut pos = HEADER_LEN as u64;
        let mut seq = 0u64;
        while pos < file_len {
            let remaining = file_len - pos;
            if remaining < 4 {
                break;
            }
            let mut len_bytes = [0; 4];
            reader.read_exact(&mut len_bytes)?;
            let len = u32::from_le_bytes(len_bytes) as usize;
            if !(NONCE_LEN + TAG_LEN..=MAX_RECORD).contains(&len) {
                return Err(StoreError::Corrupt(format!("bad length of record {seq}")));
            }
            if remaining - 4 < len as u64 {
                break; // partial tail
            }
            let mut frame = vec![0; len];
            reader.read_exact(&mut frame)?;
            let nonce = &frame[..NONCE_LEN];
            let ct = &frame[NONCE_LEN..];
            let aad = record_aad(seq);
            let pt = cipher
                .decrypt(nonce_ref(nonce)?, Payload { msg: ct, aad: &aad })
                .map_err(|_| StoreError::Corrupt(format!("record {seq} failed authentication")))?;
            let pt = Zeroizing::new(pt);
            let rec = Record::from_slice(&pt).map_err(|e| StoreError::Corrupt(format!("record {seq}: {e}")))?;
            records.push(rec);
            pos += 4 + len as u64;
            seq += 1;
        }
        if pos < file_len {
            if !repair_tail {
                return Err(StoreError::Corrupt("incomplete migration input".into()));
            }
            OpenOptions::new().write(true).open(path)?.set_len(pos as u64)?;
        }
        let file = open_append(path)?;
        let store = Store { path: path.to_path_buf(), file, dek, header, seq, len: pos as u64 };
        Ok((store, records))
    }

    /// The caller drains and closes the writers before entering this transaction.
    /// Keep a link to each original ciphertext until Qt commits the mode setting.
    /// A failed change or interrupted process can restore it without another KDF,
    /// another copy of the user's secret, or space for a second rewrite.
    pub(crate) fn rotate(dir: &Path, old: &str, new: &str, params: KdfParams) -> Result<(), StoreError> {
        if old.is_empty() || new.is_empty() {
            return Err(StoreError::EmptyPassphrase);
        }
        let mut paths = Vec::new();
        for entry in fs::read_dir(dir)? {
            let path = entry?.path();
            if !path.file_name().and_then(|s| s.to_str()).is_some_and(is_history_name) {
                continue;
            }
            if !fs::symlink_metadata(&path)?.is_file() {
                return Err(StoreError::AlreadyExists);
            }
            paths.push(path);
        }
        paths.sort();
        if paths.is_empty() {
            return Err(StoreError::Io(io::Error::from(io::ErrorKind::NotFound)));
        }
        for path in &paths {
            fs::hard_link(path, path.with_extension("corvus.rollback"))?;
        }
        #[cfg(unix)]
        File::open(dir)?.sync_all()?;
        for path in &paths {
            let (mut store, records) = Self::open_checked(path, old, false)?;
            store.change_passphrase(old, new, params)?;
            drop(store);
            if Self::open_checked(path, new, false)?.1 != records {
                return Err(StoreError::Corrupt("rotation verification failed".into()));
            }
        }
        #[cfg(unix)]
        File::open(dir)?.sync_all()?;
        Ok(())
    }

    /// The settings transaction decides whether to keep or restore the new files.
    /// Repeating either action after interruption is safe.
    pub(crate) fn finish_rotation(dir: &Path, commit: bool) -> Result<(), StoreError> {
        for entry in fs::read_dir(dir)? {
            let path = entry?.path();
            let Some(name) = path.file_name().and_then(|s| s.to_str()).and_then(|s| s.strip_suffix(".rollback")) else {
                continue;
            };
            if !is_history_name(name) {
                continue;
            }
            if !fs::symlink_metadata(&path)?.is_file() {
                return Err(StoreError::AlreadyExists);
            }
            if !commit {
                fs::rename(&path, dir.join(name))?;
                // POSIX rename is a no-op if both hard links still point at the same file.
                if !path.try_exists()? {
                    continue;
                }
            }
            fs::remove_file(path)?;
        }
        #[cfg(unix)]
        File::open(dir)?.sync_all()?;
        Ok(())
    }

    /// Discover every conversation without giving the normal writer a chance
    /// to repair a torn tail or sending message bodies through the UI.
    pub(crate) fn legacy_chats(path: &Path, pass: &str) -> Result<String, StoreError> {
        let (_, rows) = Self::open_checked(path, pass, false)?;
        let chats: std::collections::BTreeSet<_> = rows.iter().map(Record::conversation).collect();
        Ok(Value::Arr(chats.into_iter().map(|chat| Value::Str(chat.to_owned())).collect()).to_json())
    }

    /// Every output must be a complete, verified partition of the input. Existing
    /// identical files are accepted on restart, but never replaced or truncated.
    pub(crate) fn migrate(path: &Path, pass: &str, routes: &Fields, params: KdfParams) -> Result<(), StoreError> {
        let parent = path.parent().ok_or_else(|| StoreError::Corrupt("missing directory".into()))?;
        let (source, rows) = Self::open_checked(path, pass, false)?;
        let mut files: BTreeMap<PathBuf, Vec<Record>> = BTreeMap::new();
        for row in rows {
            let chat = row.conversation();
            let name = routes.get(chat).and_then(Value::as_str).unwrap_or_default();
            if chat.is_empty() || !is_history_name(name) || name == "history.corvus" {
                return Err(StoreError::Corrupt("unassigned legacy conversation".into()));
            }
            files.entry(parent.join(name)).or_default().push(row);
        }
        if files.is_empty() {
            // An empty legacy file can still be the only credential verifier.
            return Ok(());
        }

        let verify = |file: &Path, expected: &[Record]| -> Result<(), StoreError> {
            let (_, actual) = Self::open_checked(file, pass, false)?;
            if actual != expected {
                return Err(StoreError::AlreadyExists);
            }
            Ok(())
        };
        let mut pending = Vec::new();
        for (dest, records) in &files {
            if dest.try_exists()? {
                verify(dest, records)?;
            } else {
                let staged = dest.with_extension("corvus.migrate");
                if staged.try_exists()? {
                    verify(&staged, records)?;
                }
                pending.push((dest, staged, records));
            }
        }
        for (_, staged, records) in &pending {
            if !staged.try_exists()? {
                let mut writer = Self::create(staged, pass, params)?;
                if let Err(e) = writer.append_batch(records) {
                    drop(writer);
                    let _ = fs::remove_file(staged);
                    return Err(e);
                }
            }
            verify(staged, records)?;
        }
        // Linking within the same private directory publishes without clobbering
        // a destination that appeared since preflight. The source survives errors.
        for (dest, staged, _) in &pending {
            fs::hard_link(staged, dest)?;
            fs::remove_file(staged)?;
        }
        for (dest, records) in &files {
            verify(dest, records)?;
        }
        #[cfg(unix)]
        File::open(parent)?.sync_all()?;
        if fs::metadata(path)?.len() != source.len {
            return Err(StoreError::AlreadyExists);
        }
        drop(source);
        fs::remove_file(path)?;
        Ok(())
    }

    pub fn append(&mut self, rec: &Record) -> Result<(), StoreError> {
        let buf = encrypt_record(&self.dek, self.seq, rec)?;
        if let Err(e) = self.file.write_all(&buf).and_then(|_| self.file.sync_data()) {
            let _ = self.file.set_len(self.len); // never leave a torn record behind
            return Err(e.into());
        }
        self.seq += 1;
        self.len += buf.len() as u64;
        Ok(())
    }

    /// Encrypt and append several records with a single write and a single fsync.
    /// All-or-nothing: on failure the file is truncated back to its previous length.
    /// The on-disk format is identical to calling `append` once per record.
    pub fn append_batch(&mut self, recs: &[Record]) -> Result<(), StoreError> {
        if recs.is_empty() {
            return Ok(());
        }
        let mut buf = Vec::new();
        for (i, rec) in recs.iter().enumerate() {
            buf.extend_from_slice(&encrypt_record(&self.dek, self.seq + i as u64, rec)?);
        }
        if let Err(e) = self.file.write_all(&buf).and_then(|_| self.file.sync_data()) {
            let _ = self.file.set_len(self.len); // never leave a torn batch behind
            return Err(e.into());
        }
        self.seq += recs.len() as u64;
        self.len += buf.len() as u64;
        Ok(())
    }

    /// Replace the whole log (used for compaction after deleting data).
    pub fn rewrite(&mut self, records: &[Record]) -> Result<(), StoreError> {
        let mut data = self.header.to_bytes();
        for (i, r) in records.iter().enumerate() {
            data.extend_from_slice(&encrypt_record(&self.dek, i as u64, r)?);
        }
        write_atomic(&self.path, &data)?;
        self.file = open_append(&self.path)?;
        self.seq = records.len() as u64;
        self.len = data.len() as u64;
        Ok(())
    }

    /// Decrypt the records of the current file with the open store's data key.
    /// A partially written trailing record is dropped, like in `open()`; any other
    /// failure is an error. Used by the re-keying passphrase change.
    fn decrypt_all_records(&self) -> Result<Vec<Record>, StoreError> {
        let raw = fs::read(&self.path)?;
        if raw.len() < HEADER_LEN || &raw[..4] != MAGIC {
            return Err(StoreError::Corrupt("not a history file".into()));
        }
        let cipher = XChaCha20Poly1305::new(key_ref(&self.dek[..])?);
        let mut records = Vec::new();
        let mut pos = HEADER_LEN;
        let mut seq = 0u64;
        while pos + 4 <= raw.len() {
            let len = u32::from_le_bytes(raw[pos..pos + 4].try_into().unwrap()) as usize;
            if !(NONCE_LEN + TAG_LEN..=MAX_RECORD).contains(&len) {
                return Err(StoreError::Corrupt(format!("bad length of record {seq}")));
            }
            if pos + 4 + len > raw.len() {
                break; // partial tail
            }
            let frame = &raw[pos + 4..pos + 4 + len];
            let pt = cipher
                .decrypt(nonce_ref(&frame[..NONCE_LEN])?, Payload { msg: &frame[NONCE_LEN..], aad: &record_aad(seq) })
                .map_err(|_| StoreError::Corrupt(format!("record {seq} failed authentication")))?;
            records.push(Record::from_slice(&pt).map_err(|e| StoreError::Corrupt(format!("record {seq}: {e}")))?);
            pos += 4 + len;
            seq += 1;
        }
        Ok(records)
    }

    /// Change the passphrase and rotate the data key at the same time: all records
    /// are decrypted with the old key and re-encrypted with a fresh one, wrapped
    /// under the new passphrase. An old backup plus the old passphrase therefore no
    /// longer decrypts anything written after the change. The file is replaced
    /// atomically; on failure the old file is untouched.
    pub fn change_passphrase(&mut self, old: &str, new: &str, params: KdfParams) -> Result<(), StoreError> {
        let check = self.header.unwrap_dek(old)?;
        if check[..] != self.dek[..] {
            return Err(StoreError::Corrupt("key mismatch".into()));
        }
        let records = self.decrypt_all_records()?;

        let mut dek = Zeroizing::new([0u8; KEY_LEN]);
        rng::fill(&mut dek[..]).map_err(|e| StoreError::Crypto(e.to_string()))?;
        let header = Header::wrap_new(new, &dek, params)?;
        let cipher = XChaCha20Poly1305::new(key_ref(&dek[..])?);
        let mut data = header.to_bytes();
        for (i, rec) in records.iter().enumerate() {
            data.extend_from_slice(&encrypt_with(&cipher, i as u64, rec)?);
        }
        write_atomic(&self.path, &data)?;
        self.file = open_append(&self.path)?;
        self.dek = dek;
        self.header = header;
        self.seq = records.len() as u64;
        self.len = data.len() as u64;
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicU32, Ordering};

    const FAST: KdfParams = KdfParams { m_kib: 8, t: 1, p: 1 };
    static N: AtomicU32 = AtomicU32::new(0);

    fn tmp() -> PathBuf {
        let d = std::env::temp_dir().join(format!("sc-store-{}-{}", std::process::id(), N.fetch_add(1, Ordering::SeqCst)));
        fs::create_dir_all(&d).unwrap();
        d.join("h.corvus")
    }

    fn msg(i: i64) -> Record {
        Record::Msg {
            c: "+491".into(),
            ts: i,
            s: "Alice".into(),
            x: format!("secret text {i}"),
            o: i % 2 == 0,
            au: "+491".into(),
            d: Value::Null,
        }
    }

    #[test]
    fn roundtrip_and_no_plaintext_on_disk() {
        let p = tmp();
        let mut s = Store::create(&p, "pw", FAST).unwrap();
        for i in 0..5 {
            s.append(&msg(i)).unwrap();
        }
        drop(s);
        let raw = fs::read(&p).unwrap();
        assert!(!raw.windows(6).any(|w| w == b"secret"));
        assert!(!raw.windows(5).any(|w| w == b"Alice"));
        let (_, recs) = Store::open(&p, "pw").unwrap();
        assert_eq!(recs, (0..5).map(msg).collect::<Vec<_>>());
    }

    #[test]
    fn header_rejects_absurd_kdf_parameters() {
        let p = tmp();
        Store::create(&p, "pw", FAST).unwrap();
        let mut raw = fs::read(&p).unwrap();
        raw[5..9].copy_from_slice(&(MAX_KDF_M_KIB + 1).to_le_bytes());
        fs::write(&p, &raw).unwrap();
        assert!(matches!(
            Store::open(&p, "pw"),
            Err(StoreError::Corrupt(msg)) if msg.contains("implausible")
        ));
    }

    #[cfg(unix)]
    #[test]
    fn history_file_permissions_are_private() {
        use std::os::unix::fs::PermissionsExt;
        let p = tmp();
        Store::create(&p, "pw", FAST).unwrap();
        assert_eq!(fs::metadata(&p).unwrap().permissions().mode() & 0o077, 0);
    }

    #[test]
    fn interrupted_rotation_restores_original_ciphertext_and_completed_rotation_survives_restart() {
        let path = tmp().with_file_name("history-0000000000000001.corvus");
        let dir = path.parent().unwrap();
        let other = dir.join("history-0000000000000002.corvus");
        Store::create(&path, "old", FAST).unwrap().append(&msg(1)).unwrap();
        Store::create(&other, "different", FAST).unwrap().append(&msg(2)).unwrap();
        let before = fs::read(&path).unwrap();
        let second = fs::read(&other).unwrap();
        assert!(Store::rotate(dir, "old", "new", FAST).is_err());
        Store::finish_rotation(dir, false).unwrap();
        Store::finish_rotation(dir, false).unwrap();
        assert_eq!(fs::read(&path).unwrap(), before);
        assert_eq!(fs::read(&other).unwrap(), second);
        Store::open(&other, "different").unwrap().0.change_passphrase("different", "old", FAST).unwrap();
        Store::rotate(dir, "old", "new", FAST).unwrap();
        Store::finish_rotation(dir, false).unwrap();
        assert_eq!(fs::read(&path).unwrap(), before);
        Store::rotate(dir, "old", "new", FAST).unwrap();
        Store::finish_rotation(dir, true).unwrap();
        Store::finish_rotation(dir, true).unwrap();
        assert_eq!(Store::open(&path, "new").unwrap().1, vec![msg(1)]);
        assert_eq!(Store::open(&other, "new").unwrap().1, vec![msg(2)]);
        assert!(!path.with_extension("corvus.rollback").exists());
    }

    #[test]
    fn legacy_inventory_does_not_repair_a_torn_source() {
        let path = tmp();
        Store::create(&path, "test", FAST).unwrap().append_batch(&[msg(1), msg(2)]).unwrap();
        assert_eq!(Store::legacy_chats(&path, "test").unwrap(), r#"["+491"]"#);
        let mut bytes = fs::read(&path).unwrap();
        bytes.pop();
        fs::write(&path, &bytes).unwrap();
        assert!(Store::legacy_chats(&path, "test").is_err());
        assert_eq!(fs::read(&path).unwrap(), bytes);
    }

    #[test]
    fn migration_preserves_unassigned_records_and_never_clobbers_a_destination() {
        fn write_rows(path: &Path, rows: &[Record]) {
            Store::create(path, "test", FAST).unwrap().append_batch(rows).unwrap();
        }
        let path = tmp();
        let first = "history-0000000000000001.corvus";
        let second = "history-0000000000000002.corvus";
        let a = path.with_file_name(first);
        let b = path.with_file_name(second);
        let rows = [msg(1), Record::Nickname { c: "other".into(), n: "local".into() }, msg(2)];
        write_rows(&path, &rows);
        let original = fs::read(&path).unwrap();
        let mut routes = Fields::from([("+491".into(), Value::Str(first.into()))]);
        for invalid in [None, Some("../other"), Some("history.corvus")] {
            if let Some(name) = invalid {
                routes.insert("other".into(), Value::Str(name.into()));
            }
            assert!(Store::migrate(&path, "test", &routes, FAST).is_err());
            assert_eq!(fs::read(&path).unwrap(), original);
            assert!(!a.exists());
        }
        routes.insert("other".into(), Value::Str(second.into()));
        write_rows(&b, &[msg(9)]);
        let unrelated = fs::read(&b).unwrap();
        assert!(Store::migrate(&path, "test", &routes, FAST).is_err());
        assert_eq!(fs::read(&b).unwrap(), unrelated);
        assert_eq!(fs::read(&path).unwrap(), original);
        assert!(!a.exists());
        fs::remove_file(&b).unwrap();
        // Simulate a restart after one file was published.
        write_rows(&a, &[msg(1), msg(2)]);
        let published = fs::read(&a).unwrap();
        Store::migrate(&path, "test", &routes, FAST).unwrap();
        assert!(!path.exists());
        assert_eq!(fs::read(&a).unwrap(), published);
        assert_eq!(Store::open(&b, "test").unwrap().1, rows[1..2]);
    }

    #[test]
    fn new_history_headers_require_a_secret() {
        let p = tmp();
        assert!(matches!(Store::create(&p, "", FAST), Err(StoreError::EmptyPassphrase)));
        assert!(!p.exists());

        let mut store = Store::create(&p, "test", FAST).unwrap();
        let before = fs::read(&p).unwrap();
        assert!(matches!(store.change_passphrase("test", "", FAST), Err(StoreError::EmptyPassphrase)));
        assert_eq!(fs::read(&p).unwrap(), before);
    }

    #[test]
    fn wrong_passphrase() {
        let p = tmp();
        Store::create(&p, "right", FAST).unwrap();
        assert!(matches!(Store::open(&p, "wrong"), Err(StoreError::WrongPassphrase)));
    }

    #[test]
    fn create_refuses_to_overwrite() {
        let p = tmp();
        Store::create(&p, "a", FAST).unwrap();
        assert!(matches!(Store::create(&p, "b", FAST), Err(StoreError::AlreadyExists)));
    }

    #[test]
    fn tampering_is_detected() {
        let p = tmp();
        let mut s = Store::create(&p, "pw", FAST).unwrap();
        s.append(&msg(1)).unwrap();
        s.append(&msg(2)).unwrap();
        drop(s);
        let mut raw = fs::read(&p).unwrap();
        let i = HEADER_LEN + 4 + NONCE_LEN + 3;
        raw[i] ^= 1;
        fs::write(&p, &raw).unwrap();
        assert!(matches!(Store::open(&p, "pw"), Err(StoreError::Corrupt(_))));
    }

    #[test]
    fn reordering_is_detected() {
        let p = tmp();
        let mut s = Store::create(&p, "pw", FAST).unwrap();
        s.append(&msg(1)).unwrap();
        s.append(&msg(2)).unwrap();
        drop(s);
        let raw = fs::read(&p).unwrap();
        let body = &raw[HEADER_LEN..];
        let l1 = 4 + u32::from_le_bytes(body[..4].try_into().unwrap()) as usize;
        let mut swapped = raw[..HEADER_LEN].to_vec();
        swapped.extend_from_slice(&body[l1..]);
        swapped.extend_from_slice(&body[..l1]);
        fs::write(&p, &swapped).unwrap();
        assert!(matches!(Store::open(&p, "pw"), Err(StoreError::Corrupt(_))));
    }

    #[test]
    fn torn_tail_is_dropped() {
        let p = tmp();
        let mut s = Store::create(&p, "pw", FAST).unwrap();
        s.append(&msg(1)).unwrap();
        s.append(&msg(2)).unwrap();
        drop(s);
        let raw = fs::read(&p).unwrap();
        fs::write(&p, &raw[..raw.len() - 10]).unwrap();
        let (mut s, recs) = Store::open(&p, "pw").unwrap();
        assert_eq!(recs, vec![msg(1)]);
        s.append(&msg(3)).unwrap(); // log stays usable
        drop(s);
        let (_, recs) = Store::open(&p, "pw").unwrap();
        assert_eq!(recs, vec![msg(1), msg(3)]);
    }

    #[test]
    fn append_batch_matches_single_appends() {
        let p = tmp();
        let mut s = Store::create(&p, "pw", FAST).unwrap();
        s.append(&msg(0)).unwrap();
        s.append_batch(&[msg(1), msg(2), msg(3)]).unwrap();
        s.append_batch(&[]).unwrap(); // no-op
        s.append(&msg(4)).unwrap(); // seq continues correctly after a batch
        s.append_batch(&[msg(5)]).unwrap();
        drop(s);
        let (mut s, recs) = Store::open(&p, "pw").unwrap();
        assert_eq!(recs, (0..6).map(msg).collect::<Vec<_>>());
        s.append_batch(&[msg(6), msg(7)]).unwrap(); // and after reopening
        drop(s);
        let (_, recs) = Store::open(&p, "pw").unwrap();
        assert_eq!(recs, (0..8).map(msg).collect::<Vec<_>>());
    }

    #[test]
    fn append_batch_torn_tail_is_dropped() {
        let p = tmp();
        let mut s = Store::create(&p, "pw", FAST).unwrap();
        s.append(&msg(1)).unwrap();
        s.append_batch(&[msg(2), msg(3)]).unwrap();
        drop(s);
        let raw = fs::read(&p).unwrap();
        fs::write(&p, &raw[..raw.len() - 10]).unwrap();
        let (mut s, recs) = Store::open(&p, "pw").unwrap();
        assert_eq!(recs, vec![msg(1), msg(2)]);
        s.append_batch(&[msg(4)]).unwrap();
        drop(s);
        let (_, recs) = Store::open(&p, "pw").unwrap();
        assert_eq!(recs, vec![msg(1), msg(2), msg(4)]);
    }

    #[test]
    fn rewrite_compacts() {
        let p = tmp();
        let mut s = Store::create(&p, "pw", FAST).unwrap();
        for i in 0..4 {
            s.append(&msg(i)).unwrap();
        }
        s.rewrite(&[msg(9)]).unwrap();
        s.append(&msg(10)).unwrap();
        drop(s);
        let (_, recs) = Store::open(&p, "pw").unwrap();
        assert_eq!(recs, vec![msg(9), msg(10)]);
    }

    #[test]
    fn change_passphrase_keeps_data() {
        let p = tmp();
        let mut s = Store::create(&p, "old", FAST).unwrap();
        s.append(&msg(1)).unwrap();
        assert!(matches!(s.change_passphrase("nope", "new", FAST), Err(StoreError::WrongPassphrase)));
        s.change_passphrase("old", "new", FAST).unwrap();
        s.append(&msg(2)).unwrap();
        drop(s);
        assert!(matches!(Store::open(&p, "old"), Err(StoreError::WrongPassphrase)));
        let (_, recs) = Store::open(&p, "new").unwrap();
        assert_eq!(recs, vec![msg(1), msg(2)]);
    }

    /// The change rotates the data key: a backup taken before the change cannot
    /// decrypt the re-encrypted records, even though it still opens with the old
    /// passphrase.
    #[test]
    fn change_passphrase_rotates_the_data_key() {
        let p = tmp();
        let mut s = Store::create(&p, "old", FAST).unwrap();
        s.append(&msg(1)).unwrap();
        s.append(&msg(2)).unwrap();
        let backup = p.parent().unwrap().join("backup.corvus");
        fs::copy(&p, &backup).unwrap();

        s.change_passphrase("old", "new", FAST).unwrap();
        s.append(&msg(3)).unwrap(); // written under the new key
        drop(s);

        // The backup still opens with the old passphrase and holds the same records...
        let (_, backup_recs) = Store::open(&backup, "old").unwrap();
        assert_eq!(backup_recs, vec![msg(1), msg(2)]);
        // ...but the current file is rejected with the old passphrase and re-encrypted
        // with the new key (every record's ciphertext changed, not just the header).
        assert!(matches!(Store::open(&p, "old"), Err(StoreError::WrongPassphrase)));
        let (_, recs) = Store::open(&p, "new").unwrap();
        assert_eq!(recs, vec![msg(1), msg(2), msg(3)]);
        let backup_raw = fs::read(&backup).unwrap();
        let current_raw = fs::read(&p).unwrap();
        assert!(current_raw.len() > backup_raw.len());
        assert_ne!(backup_raw[HEADER_LEN..], current_raw[HEADER_LEN..backup_raw.len()]);
    }

    #[test]
    fn old_records_without_new_fields_still_parse() {
        let old = r#"{"t":"m","c":"+49","ts":5,"s":"A","x":"hi","o":true}"#;
        let r = Record::from_json(old).unwrap();
        assert_eq!(
            r,
            Record::Msg { c: "+49".into(), ts: 5, s: "A".into(), x: "hi".into(), o: true, au: String::new(), d: Value::Null }
        );
        // and null extras are not written back
        assert!(!r.to_json().contains("\"d\""));
    }

    /// The Qt app (Records.cpp) writes four tags the store used not to know: poll
    /// votes (`pv`), pins (`pi`), blocks (`b`) and declined requests (`j`). Before
    /// these variants existed, any of them made append fail and let a whole rewrite
    /// fail with SC_ERR_ARG, so deleting a conversation, deleting a message, a
    /// remote delete-for-everyone and disappearing-message expiry never scrubbed
    /// the old ciphertext from the history file.
    #[test]
    fn qt_only_record_kinds_roundtrip_through_the_store() {
        let p = tmp();
        let recs = vec![
            Record::PollVote { c: "+49".into(), ts: 10, au: "+49".into(), by: "+1".into(), oi: vec![0, 2], vc: 3, vt: 10 },
            Record::Pin { c: "+49".into(), ts: 10, au: "+1".into(), by: "+1".into(), at: 20, d: -1, rm: false },
            Record::Pin { c: "+49".into(), ts: 10, au: "+1".into(), by: "+1".into(), at: 21, d: 86400, rm: true },
            Record::Blocked { c: "+49".into(), v: true },
            Record::Declined { c: "+49".into() },
        ];
        // Exactly the JSON Records.cpp emits for these kinds parses into the variants.
        for (json, want) in [
            (
                r#"{"t":"pv","c":"+49","ts":10,"au":"+49","by":"+1","oi":[0,2],"vc":3,"vt":10}"#,
                recs[0].clone(),
            ),
            (
                r#"{"t":"pi","c":"+49","ts":10,"au":"+1","by":"+1","at":20,"d":-1}"#,
                recs[1].clone(),
            ),
            (
                r#"{"t":"pi","c":"+49","ts":10,"au":"+1","by":"+1","at":21,"d":86400,"rm":true}"#,
                recs[2].clone(),
            ),
            (r#"{"t":"b","c":"+49","v":true}"#, recs[3].clone()),
            (r#"{"t":"j","c":"+49"}"#, recs[4].clone()),
        ] {
            assert_eq!(Record::from_json(json).unwrap(), want);
        }

        let mut s = Store::create(&p, "pw", FAST).unwrap();
        for r in &recs {
            s.append(r).unwrap();
        }
        // The compaction path (delete/expiry) must keep these records, not choke on them.
        s.rewrite(&recs).unwrap();
        drop(s);
        let (_, back) = Store::open(&p, "pw").unwrap();
        assert_eq!(back, recs);
    }

    /// One oversized record used to be written and then made the file fail to open
    /// (open rejects frames over MAX_RECORD as Corrupt). It must be refused at write
    /// time, and the log must stay usable afterwards.
    #[test]
    fn append_rejects_records_over_max() {
        let p = tmp();
        let mut s = Store::create(&p, "pw", FAST).unwrap();
        let huge = Record::Msg {
            c: "+49".into(),
            ts: 1,
            s: "A".into(),
            x: "x".repeat(MAX_RECORD + 1024),
            o: false,
            au: "+49".into(),
            d: Value::Null,
        };
        assert!(matches!(s.append(&huge), Err(StoreError::TooLarge(_))));
        assert!(matches!(s.rewrite(&[huge]), Err(StoreError::TooLarge(_))));
        s.append(&msg(1)).unwrap();
        drop(s);
        let (_, recs) = Store::open(&p, "pw").unwrap();
        assert_eq!(recs, vec![msg(1)]);
    }

    #[test]
    fn new_record_kinds_roundtrip_through_the_store() {
        let p = tmp();
        let recs = vec![
            Record::Msg {
                c: "+49".into(),
                ts: 10,
                s: "Bob".into(),
                x: "look".into(),
                o: false,
                au: "+49".into(),
                d: Value::parse(r#"{"q": {"id": 3, "a": "+1", "t": "quoted"}, "at": [{"id": "abc", "ct": "image/png"}]}"#).unwrap(),
            },
            Record::Nickname { c: "+49".into(), n: "Bobby".into() },
            Record::Upd { c: "+49".into(), ts: 10, au: "+49".into(), d: Value::parse(r#"{"at": [{"id": "abc", "th": "AAAA"}]}"#).unwrap() },
            Record::React { c: "+49".into(), ts: 10, au: "+49".into(), by: "+1".into(), e: "👍".into() },
            Record::Archive { c: "+49".into(), v: true, s: false },
            Record::Mute { c: "+49".into(), v: true },
            Record::Expiration { c: "+49".into(), v: 300 },
        ];
        let mut s = Store::create(&p, "pw", FAST).unwrap();
        for r in &recs {
            s.append(r).unwrap();
        }
        drop(s);
        let (_, back) = Store::open(&p, "pw").unwrap();
        assert_eq!(back, recs);
    }
}
