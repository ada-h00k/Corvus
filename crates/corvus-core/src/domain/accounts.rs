//! Multiple messenger accounts: opaque keys, composite conversation keys and
//! the account registry.
//!
//! A backend can own more than one account. The account id never appears in a
//! file name or a conversation key; it is replaced by a SHA-256 prefix. The
//! registry maps the opaque key back to backend and account id and is stored as
//! JSON by the settings layer.

use serde_json::{json, Value};

const BACKENDS: [&str; 5] = ["signal", "matrix", "irc", "xmpp", "telegram"];

/// SHA-256 of `data`, as 32 bytes (FIPS 180-4).
pub fn sha256(data: &[u8]) -> [u8; 32] {
    const K: [u32; 64] = [
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
    ];
    let mut h: [u32; 8] = [
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
    ];
    let mut padded = data.to_vec();
    let bit_len = (data.len() as u64).wrapping_mul(8);
    padded.push(0x80);
    while padded.len() % 64 != 56 {
        padded.push(0);
    }
    padded.extend_from_slice(&bit_len.to_be_bytes());
    for chunk in padded.chunks_exact(64) {
        let mut w = [0u32; 64];
        for (i, word) in w.iter_mut().take(16).enumerate() {
            *word = u32::from_be_bytes([chunk[4 * i], chunk[4 * i + 1], chunk[4 * i + 2], chunk[4 * i + 3]]);
        }
        for i in 16..64 {
            let s0 = w[i - 15].rotate_right(7) ^ w[i - 15].rotate_right(18) ^ (w[i - 15] >> 3);
            let s1 = w[i - 2].rotate_right(17) ^ w[i - 2].rotate_right(19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16].wrapping_add(s0).wrapping_add(w[i - 7]).wrapping_add(s1);
        }
        let [mut a, mut b, mut c, mut d, mut e, mut f, mut g, mut hh] = h;
        for i in 0..64 {
            let s1 = e.rotate_right(6) ^ e.rotate_right(11) ^ e.rotate_right(25);
            let ch = (e & f) ^ ((!e) & g);
            let temp1 = hh.wrapping_add(s1).wrapping_add(ch).wrapping_add(K[i]).wrapping_add(w[i]);
            let s0 = a.rotate_right(2) ^ a.rotate_right(13) ^ a.rotate_right(22);
            let maj = (a & b) ^ (a & c) ^ (b & c);
            let temp2 = s0.wrapping_add(maj);
            hh = g;
            g = f;
            f = e;
            e = d.wrapping_add(temp1);
            d = c;
            c = b;
            b = a;
            a = temp1.wrapping_add(temp2);
        }
        h[0] = h[0].wrapping_add(a);
        h[1] = h[1].wrapping_add(b);
        h[2] = h[2].wrapping_add(c);
        h[3] = h[3].wrapping_add(d);
        h[4] = h[4].wrapping_add(e);
        h[5] = h[5].wrapping_add(f);
        h[6] = h[6].wrapping_add(g);
        h[7] = h[7].wrapping_add(hh);
    }
    let mut out = [0u8; 32];
    for (i, word) in h.iter().enumerate() {
        out[4 * i..4 * i + 4].copy_from_slice(&word.to_be_bytes());
    }
    out
}

fn hex16(bytes: &[u8]) -> String {
    let mut out = String::with_capacity(16);
    for byte in bytes.iter().take(8) {
        out.push_str(&format!("{byte:02x}"));
    }
    out
}

fn valid_backend(backend: &str) -> bool {
    BACKENDS.contains(&backend)
}

/// Stable opaque key for one account: `<backend>:<16 hex>`.
pub fn account_key(backend: &str, account_id: &str) -> String {
    if !valid_backend(backend) || account_id.trim().is_empty() {
        return String::new();
    }
    let digest = sha256(format!("{backend}\0{account_id}").as_bytes());
    format!("{backend}:{}", hex16(&digest))
}

/// The backend part of a valid account key, or an empty string.
pub fn backend_of_account(account_key: &str) -> &str {
    let Some((backend, hash)) = account_key.split_once(':') else {
        return "";
    };
    if !valid_backend(backend) {
        return "";
    }
    if hash.len() != 16 || !hash.bytes().all(|b| b.is_ascii_hexdigit() && !b.is_ascii_uppercase()) {
        return "";
    }
    backend
}

pub fn is_account_key(account_key: &str) -> bool {
    !backend_of_account(account_key).is_empty()
}

/// Combines an account key and a local conversation key. A bare key (older
/// callers, tests) stays unchanged.
pub fn chat_key(account_key: &str, local_key: &str) -> String {
    if local_key.is_empty() {
        return String::new();
    }
    if is_chat_key(local_key) || account_key.is_empty() {
        return local_key.to_owned();
    }
    format!("{account_key}|{local_key}")
}

pub fn is_chat_key(key: &str) -> bool {
    let Some((account, local)) = key.split_once('|') else {
        return false;
    };
    is_account_key(account) && !local.is_empty()
}

pub fn chat_account_key(key: &str) -> String {
    if !is_chat_key(key) {
        return String::new();
    }
    key.split_once('|').map(|(a, _)| a.to_owned()).unwrap_or_default()
}

pub fn chat_local_key(key: &str) -> String {
    if is_chat_key(key) {
        key.split_once('|').map(|(_, l)| l.to_owned()).unwrap_or_default()
    } else {
        key.to_owned()
    }
}

/// True for a group conversation key (local part starts with `g:`).
pub fn is_group_key(key: &str) -> bool {
    chat_local_key(key).starts_with("g:")
}

/// `history-<hash16>.corvus` for an account key; the legacy file name for a bare key.
pub fn history_file_name(account_key: &str) -> String {
    let backend = backend_of_account(account_key);
    if backend.is_empty() {
        return "history.corvus".to_owned();
    }
    let hash = account_key.split_once(':').map(|(_, h)| h).unwrap_or("");
    format!("history-{hash}.corvus")
}

/// The old heuristic for bare conversation keys (before account keys existed):
/// Matrix direct chats start with `@` and contain `:`, Matrix groups with `g:!`.
/// IRC direct chats start with `irc:` and IRC channels with `g:#` or `g:&`.
pub fn legacy_backend(key: &str) -> &'static str {
    if key.starts_with("g:!") || (key.starts_with('@') && key.contains(':')) {
        "matrix"
    } else if key.starts_with("irc:") || key.starts_with("g:#") || key.starts_with("g:&") {
        "irc"
    } else if key.starts_with("tg:") || key.starts_with("g:tg:") {
        "telegram"
    } else if key.starts_with("xmpp:") || (key.starts_with("g:") && key[2..].contains('@')) {
        "xmpp"
    } else {
        "signal"
    }
}

/// Backend of a conversation key: from its account prefix, else the legacy heuristic.
pub fn conversation_backend(key: &str) -> &'static str {
    let account = chat_account_key(key);
    match backend_of_account(&account) {
        "signal" => "signal",
        "matrix" => "matrix",
        "irc" => "irc",
        "xmpp" => "xmpp",
        "telegram" => "telegram",
        _ => legacy_backend(key),
    }
}

// ---------------------------------------------------------------- records

fn qualify_value(value: &mut Value, account_key: &str) {
    if let Some(text) = value.as_str() {
        if !text.is_empty() && !is_chat_key(text) {
            *value = Value::String(chat_key(account_key, text));
        }
    }
}

fn qualify_nested(value: &mut Value, account_key: &str) {
    let Some(object) = value.as_object_mut() else {
        return;
    };
    for field in ["au", "by"] {
        if let Some(v) = object.get_mut(field) {
            qualify_value(v, account_key);
        }
    }
    if let Some(extras) = object.get_mut("d").and_then(Value::as_object_mut) {
        if let Some(quote) = extras.get_mut("q").and_then(Value::as_object_mut) {
            if let Some(v) = quote.get_mut("a") {
                qualify_value(v, account_key);
            }
        }
        if let Some(card) = extras.get_mut("cc").and_then(Value::as_object_mut) {
            for field in ["num", "u"] {
                if let Some(v) = card.get_mut(field) {
                    qualify_value(v, account_key);
                }
            }
        }
        if let Some(mentions) = extras.get_mut("mn").and_then(Value::as_array_mut) {
            for mention in mentions {
                if let Some(uuid) = mention.get_mut("uuid") {
                    qualify_value(uuid, account_key);
                }
            }
        }
        if let Some(receipts) = extras.get_mut("rr").and_then(Value::as_object_mut) {
            let mut moved = Vec::new();
            let keys: Vec<String> = receipts.keys().cloned().collect();
            for key in keys {
                if let Some(v) = receipts.remove(&key) {
                    moved.push((chat_key(account_key, &key), v));
                }
            }
            for (key, value) in moved {
                receipts.insert(key, value);
            }
        }
    }
}

/// Adds the account prefix to a record's keys (conversation, author, voters, ...).
pub fn qualify_record(record: &Value, account_key: &str) -> Value {
    let Some(object) = record.as_object() else {
        return record.clone();
    };
    let mut out = object.clone();
    if let Some(local) = object.get("c").and_then(Value::as_str) {
        out.insert("c".to_owned(), Value::String(chat_key(account_key, local)));
    }
    let mut value = Value::Object(out);
    qualify_nested(&mut value, account_key);
    value
}

fn localize_value(value: &mut Value, account_key: &str) {
    let Some(text) = value.as_str() else { return };
    let owner = chat_account_key(text);
    if !owner.is_empty() && owner == account_key {
        *value = Value::String(chat_local_key(text));
    }
}

fn localize_nested(value: &mut Value, account_key: &str) {
    let Some(object) = value.as_object_mut() else {
        return;
    };
    for field in ["au", "by"] {
        if let Some(v) = object.get_mut(field) {
            localize_value(v, account_key);
        }
    }
    if let Some(extras) = object.get_mut("d").and_then(Value::as_object_mut) {
        if let Some(quote) = extras.get_mut("q").and_then(Value::as_object_mut) {
            if let Some(v) = quote.get_mut("a") {
                localize_value(v, account_key);
            }
        }
        if let Some(card) = extras.get_mut("cc").and_then(Value::as_object_mut) {
            for field in ["num", "u"] {
                if let Some(v) = card.get_mut(field) {
                    localize_value(v, account_key);
                }
            }
        }
        if let Some(mentions) = extras.get_mut("mn").and_then(Value::as_array_mut) {
            for mention in mentions {
                if let Some(uuid) = mention.get_mut("uuid") {
                    localize_value(uuid, account_key);
                }
            }
        }
        if let Some(receipts) = extras.get_mut("rr").and_then(Value::as_object_mut) {
            let mut moved = Vec::new();
            let keys: Vec<String> = receipts.keys().cloned().collect();
            for key in keys {
                let owner = chat_account_key(&key);
                if !owner.is_empty() && owner == account_key {
                    if let Some(v) = receipts.remove(&key) {
                        moved.push((chat_local_key(&key), v));
                    }
                }
            }
            for (key, value) in moved {
                receipts.insert(key, value);
            }
        }
    }
}

/// Removes the account prefix from a record's keys (for the file of that account);
/// records of another account are left untouched.
pub fn localize_record(record: &Value, account_key: &str) -> Value {
    let Some(object) = record.as_object() else {
        return record.clone();
    };
    let mut out = object.clone();
    if let Some(key) = object.get("c").and_then(Value::as_str) {
        let owner = chat_account_key(key);
        if owner.is_empty() || owner == account_key {
            *out.entry("c".to_owned()).or_insert_with(|| Value::Null) = Value::String(chat_local_key(key));
        } else {
            return record.clone();
        }
    }
    let mut value = Value::Object(out);
    localize_nested(&mut value, account_key);
    value
}

// ---------------------------------------------------------------- registry

fn parse_registry(registry: &Value) -> Vec<Value> {
    registry
        .as_array()
        .map(|rows| {
            rows.iter()
                .filter(|row| {
                    row.get("key")
                        .and_then(Value::as_str)
                        .map(is_account_key)
                        .unwrap_or(false)
                })
                .cloned()
                .collect()
        })
        .unwrap_or_default()
}

/// A legacy file contains local conversations only. Resolve all owners before
/// the writer creates any files. An empty map rejects the entire migration.
pub fn legacy_routes(registry: &Value, remembered: &Value, chats: &Value) -> Value {
    let rows = parse_registry(registry);
    let mut routes = serde_json::Map::new();
    let Some(keys) = chats.as_array() else { return Value::Null };
    for key in keys {
        let Some(chat) = key.as_str() else { return Value::Null };
        if chat.is_empty() || is_chat_key(chat) {
            return Value::Null;
        }
        if routes.contains_key(chat) {
            continue;
        }
        let backend = legacy_backend(chat);
        let id = remembered[backend].as_str().unwrap_or_default();
        let mut candidates =
            rows.iter().filter(|row| row["backend"] == backend && (id.is_empty() || row["accountId"] == id));
        let Some(owner) = candidates.next() else { return Value::Null };
        let account = owner["accountId"].as_str().unwrap_or_default();
        let expected = account_key(backend, account);
        if candidates.next().is_some() || expected.is_empty() || owner["key"] != expected {
            return Value::Null;
        }
        routes.insert(chat.to_owned(), Value::String(history_file_name(&expected)));
    }
    Value::Object(routes)
}

fn registry_json(rows: Vec<Value>) -> Value {
    Value::Array(rows)
}

pub fn registry_key(registry: &Value, backend: &str, account_id: &str) -> String {
    let key = account_key(backend, account_id);
    if parse_registry(registry).iter().any(|row| row["key"] == key.as_str()) {
        key
    } else {
        String::new()
    }
}

pub fn registry_add(registry: &Value, backend: &str, account_id: &str, enabled: bool) -> Value {
    let key = account_key(backend, account_id);
    if key.is_empty() {
        return registry_json(parse_registry(registry));
    }
    let mut rows = parse_registry(registry);
    if !rows.iter().any(|row| row["key"] == key.as_str()) {
        rows.push(json!({
            "key": key,
            "backend": backend,
            "accountId": account_id,
            "enabled": enabled,
        }));
    }
    registry_json(rows)
}

pub fn registry_remove(registry: &Value, account_key: &str) -> Value {
    let mut rows = parse_registry(registry);
    rows.retain(|row| row["key"] != account_key);
    registry_json(rows)
}

pub fn registry_set_enabled(registry: &Value, account_key: &str, enabled: bool) -> Value {
    let mut rows = parse_registry(registry);
    for row in &mut rows {
        if row["key"] == account_key {
            row["enabled"] = Value::Bool(enabled);
        }
    }
    registry_json(rows)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sha256_matches_the_standard_vectors() {
        assert_eq!(
            sha256(b"abc").iter().map(|b| format!("{b:02x}")).collect::<String>(),
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
        );
        assert_eq!(
            sha256(b"").iter().map(|b| format!("{b:02x}")).collect::<String>(),
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
        );
    }

    #[test]
    fn account_keys_are_opaque_and_unique() {
        let signal = account_key("signal", "+491234567");
        let other = account_key("signal", "+491234568");
        let matrix = account_key("matrix", "+491234567");
        assert!(is_account_key(&signal));
        assert_eq!(backend_of_account(&signal), "signal");
        assert_eq!(backend_of_account(&matrix), "matrix");
        assert_ne!(signal, other);
        assert_ne!(signal, matrix);
        assert!(!signal.contains("491234567"));
        assert_eq!(account_key("slack", "x"), "");
        assert_eq!(account_key("signal", ""), "");
    }

    #[test]
    fn chat_keys_do_not_collide_across_accounts() {
        let a = account_key("signal", "+49111");
        let b = account_key("signal", "+49222");
        let ka = chat_key(&a, "+49333");
        let kb = chat_key(&b, "+49333");
        assert_ne!(ka, kb);
        assert_eq!(chat_account_key(&ka), a);
        assert_eq!(chat_local_key(&ka), "+49333");
        assert_eq!(conversation_backend(&ka), "signal");
        assert!(is_group_key(&chat_key(&a, "g:GROUP")));
        assert!(!is_group_key(&chat_key(&a, "+49333")));
        // Bare keys stay compatible.
        assert_eq!(chat_key(&a, "+49333"), ka);
        assert_eq!(chat_account_key("+49333"), "");
        assert_eq!(chat_local_key("+49333"), "+49333");
    }

    #[test]
    fn history_file_names_are_opaque() {
        let key = account_key("signal", "+491234567");
        let name = history_file_name(&key);
        assert!(name.starts_with("history-"));
        assert!(name.ends_with(".corvus"));
        assert!(!name.contains("491234567"));
        assert_eq!(name.len(), "history-".len() + 16 + ".corvus".len());
        assert_eq!(history_file_name("+491234567"), "history.corvus");
    }

    #[test]
    fn records_can_be_qualified_and_localized() {
        let account = account_key("signal", "+491234567");
        let record = json!({"t": "m", "c": "+49333", "x": 1});
        let qualified = qualify_record(&record, &account);
        assert_eq!(qualified["c"], chat_key(&account, "+49333"));
        assert_eq!(qualified["x"], 1);
        let localized = localize_record(&qualified, &account);
        assert_eq!(localized, record);
        let full = json!({"t": "m", "c": "+49333", "au": "+49333", "d": {"q": {"a": "+49444"}}});
        let q = qualify_record(&full, &account);
        assert_eq!(q["au"], chat_key(&account, "+49333"));
        assert_eq!(q["d"]["q"]["a"], chat_key(&account, "+49444"));
        assert_eq!(localize_record(&q, &account), full);
        // A record of another account is not rewritten.
        let other = account_key("signal", "+49999");
        assert_eq!(localize_record(&qualified, &other), qualified);
    }

    #[test]
    fn legacy_migration_requires_one_known_owner_per_chat() {
        let one = registry_add(&json!([]), "signal", "one", true);
        let both = registry_add(&one, "signal", "two", false);
        let mixed = json!(["local", "@peer:example.org"]);
        for chats in [mixed.clone(), json!([""]), json!([chat_key(&account_key("signal", "one"), "peer")])] {
            assert!(legacy_routes(&one, &json!({}), &chats).is_null());
        }
        assert!(legacy_routes(&both, &json!({}), &json!(["local"])).is_null());
        assert!(legacy_routes(&one, &json!({"signal":"absent"}), &json!(["local"])).is_null());
        let registry = registry_add(&both, "matrix", "three", true);
        let routes = legacy_routes(&registry, &json!({"signal":"two"}), &mixed);
        assert_eq!(routes["local"], history_file_name(&account_key("signal", "two")));
        assert_eq!(routes["@peer:example.org"], history_file_name(&account_key("matrix", "three")));
    }

    #[test]
    fn registry_add_remove_and_enable() {
        let mut registry = json!([]);
        registry = registry_add(&registry, "signal", "+49111", true);
        registry = registry_add(&registry, "matrix", "@a:example.org", true);
        registry = registry_add(&registry, "signal", "+49111", true);
        assert_eq!(registry.as_array().unwrap().len(), 2);
        let key = account_key("signal", "+49111");
        assert_eq!(registry_key(&registry, "signal", "+49111"), key);
        registry = registry_set_enabled(&registry, &key, false);
        assert_eq!(registry.as_array().unwrap()[0]["enabled"], false);
        registry = registry_remove(&registry, &key);
        assert_eq!(registry.as_array().unwrap().len(), 1);
        assert_eq!(registry_key(&registry, "signal", "+49111"), "");
    }

    #[test]
    fn legacy_keys_use_the_old_heuristics() {
        assert_eq!(conversation_backend("@alice:example.org"), "matrix");
        assert_eq!(conversation_backend("g:!room:example.org"), "matrix");
        assert_eq!(conversation_backend("+49111"), "signal");
        assert_eq!(conversation_backend("g:GROUP"), "signal");
        assert_eq!(conversation_backend("irc:bob"), "irc");
        assert_eq!(conversation_backend("g:#corvus"), "irc");
        assert_eq!(conversation_backend("g:&local"), "irc");
        assert_eq!(conversation_backend("xmpp:bob@example.org"), "xmpp");
        assert_eq!(conversation_backend("g:room@conference.example.org"), "xmpp");
        assert_eq!(conversation_backend("tg:12345"), "telegram");
        assert_eq!(conversation_backend("g:tg:-100123"), "telegram");
    }

    #[test]
    fn irc_accounts_use_their_own_backend() {
        let key = account_key("irc", "alice@irc.example.org");
        assert_eq!(backend_of_account(&key), "irc");
        assert_eq!(conversation_backend(&chat_key(&key, "irc:bob")), "irc");
        assert_eq!(conversation_backend(&chat_key(&key, "g:#corvus")), "irc");
        let registry = registry_add(&json!([]), "irc", "alice@irc.example.org", true);
        assert_eq!(registry_key(&registry, "irc", "alice@irc.example.org"), key);
    }

    #[test]
    fn xmpp_accounts_use_their_own_backend() {
        let key = account_key("xmpp", "alice@example.org");
        assert_eq!(backend_of_account(&key), "xmpp");
        assert_eq!(conversation_backend(&chat_key(&key, "xmpp:bob@example.org")), "xmpp");
        assert_eq!(conversation_backend(&chat_key(&key, "g:room@conference.example.org")), "xmpp");
        let registry = registry_add(&json!([]), "xmpp", "alice@example.org", true);
        assert_eq!(registry_key(&registry, "xmpp", "alice@example.org"), key);
    }

    #[test]
    fn telegram_accounts_use_their_own_backend() {
        let key = account_key("telegram", "tg:123456");
        assert_eq!(backend_of_account(&key), "telegram");
        assert_eq!(conversation_backend(&chat_key(&key, "tg:123456")), "telegram");
        assert_eq!(conversation_backend(&chat_key(&key, "g:tg:-100123")), "telegram");
        let registry = registry_add(&json!([]), "telegram", "tg:123456", true);
        assert_eq!(registry_key(&registry, "telegram", "tg:123456"), key);
    }
}
