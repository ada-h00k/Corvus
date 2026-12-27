//! Text handling for the corvus-cli backend.
//!
//! The backend speaks JSON-RPC over stdout. Three pieces of that are pure text
//! policy and live here, away from Qt:
//!
//! * [`normalize_notification`] turns a `receive` / `receiveTyping` JSON-RPC
//!   notification into the envelope shape the rest of the application expects.
//!   signal-cli documents `params.envelope`, but wrappers nest it differently
//!   (under `result` or `payload`), put typing events next to the envelope, or
//!   rename `typingMessage` to `typing`; the same event should always reach the
//!   parser in one shape.
//! * [`parse_accounts`] reads the account list out of `corvus-cli listAccounts`,
//!   which is JSON when the backend answers cleanly and plain text (possibly
//!   preceded by warnings) otherwise.
//! * [`mask_numbers`] replaces phone numbers with a masked form before anything
//!   is written to the log file.
//!
//! JSON is the boundary here: the widget front end has no `QJsonValue` mapping
//! across the CXX-Qt bridge, so a notification is handed over and returned as
//! JSON text.

use serde_json::{Map, Value};

/// Older clients saved the detected executable, including the temporary
/// mount directory. A later launch must never run a file from that old mount.
pub fn is_appimage_backend(path: &str, program: &str) -> bool {
    let Some((root, name)) = path.rsplit_once("/usr/bin/") else {
        return false;
    };
    if !path.starts_with('/') || name != program || path.split('/').any(|p| p == ".." || p == ".") {
        return false;
    }
    let mount = root.rsplit('/').next().unwrap_or_default();
    [".mount_", "appimage_extracted_"]
        .iter()
        .any(|prefix| mount.strip_prefix(prefix).is_some_and(|id| !id.is_empty()))
}

/// One JSON object, as the JSON-RPC layer uses it.
type Obj = Map<String, Value>;

/// The envelope keys that identify an object as an incoming event.
const ENVELOPE_KEYS: [&str; 10] = [
    "source",
    "sourceNumber",
    "sourceUuid",
    "typingMessage",
    "typing",
    "action",
    "type",
    "receiptMessage",
    "dataMessage",
    "syncMessage",
];

/// Sender metadata that wrappers sometimes put next to the envelope instead of
/// inside it.
const ENVELOPE_METADATA_KEYS: [&str; 6] =
    ["source", "sourceNumber", "sourceUuid", "sourceName", "timestamp", "groupId"];

/// The same keys without `groupId`: a typing notification carries its group.
const TYPING_METADATA_KEYS: [&str; 5] = ["source", "sourceNumber", "sourceUuid", "sourceName", "timestamp"];

/// Normalizes one JSON-RPC notification.
///
/// Returns `"{}"` when the notification carries no envelope (everything that is
/// not a `receive` / `receiveTyping` event, and empty events). When the input is
/// not JSON at all the input is returned unchanged, so a caller that already
/// parsed it never loses an event to the re-serialization.
pub fn normalize_notification(notification: &str) -> String {
    let Ok(root) = serde_json::from_str::<Value>(notification) else {
        return notification.to_owned();
    };
    let Some(root) = as_object(Some(&root)) else {
        return "{}".to_owned();
    };
    Value::Object(normalize(&root)).to_string()
}

fn normalize(notification: &Obj) -> Obj {
    let method = str_value(notification.get("method"));
    let params = object_value(notification.get("params"));
    let result = object_value(params.and_then(|p| p.get("result")));
    let payload = object_value(params.and_then(|p| p.get("payload")));

    // signal-cli's documented shape is params.envelope; the same envelope can
    // also be nested under result/payload, or be the parameters themselves.
    let mut envelope = object_value(params.and_then(|p| p.get("envelope")))
        .or_else(|| object_value(result.and_then(|r| r.get("envelope"))))
        .or_else(|| object_value(payload.and_then(|p| p.get("envelope"))))
        .cloned()
        .unwrap_or_default();
    if envelope.is_empty() {
        if let Some(found) = [result, payload, params].into_iter().flatten().find(|o| looks_like_envelope(o)) {
            envelope = (*found).clone();
        }
    }

    if method == "receive" {
        if envelope.is_empty() {
            return Obj::new();
        }
        // signal-cli's standard form is params.envelope.typingMessage; some
        // wrappers put it alongside the envelope or rename it to `typing`.
        let typing = first_non_empty_object([
            envelope.get("typingMessage"),
            envelope.get("typing"),
            params.and_then(|p| p.get("typingMessage")),
            result.and_then(|r| r.get("typingMessage")),
            payload.and_then(|p| p.get("typingMessage")),
            params.and_then(|p| p.get("typing")),
            result.and_then(|r| r.get("typing")),
            payload.and_then(|p| p.get("typing")),
        ])
        .or_else(|| params.filter(|p| p.contains_key("action") || p.contains_key("type")));
        if let Some(typing) = typing {
            let mut typing = typing.clone();
            if !typing.contains_key("action") {
                if let Some(action) = typing.get("type").cloned() {
                    typing.insert("action".to_owned(), action);
                }
            }
            if !typing.contains_key("groupId") {
                if let Some(group) = first_non_empty_string_group([
                    Some(&envelope),
                    params,
                    result,
                    payload,
                ]) {
                    typing.insert("groupId".to_owned(), Value::String(group.to_owned()));
                }
            }
            envelope.remove("typing");
            envelope.insert("typingMessage".to_owned(), Value::Object(typing));
        }
        fill_metadata(
            &mut envelope,
            &[params, result, payload, Some(notification)],
            &ENVELOPE_METADATA_KEYS,
        );
        return envelope;
    }

    if method != "receiveTyping" {
        return Obj::new();
    }

    // Some adapters expose typing as a separate notification. They variously
    // use typingMessage, typing, or put action/type directly in the parameters.
    let typing = first_non_empty_object([
        envelope.get("typingMessage"),
        params.and_then(|p| p.get("typingMessage")),
        result.and_then(|r| r.get("typingMessage")),
        payload.and_then(|p| p.get("typingMessage")),
        envelope.get("typing"),
        params.and_then(|p| p.get("typing")),
        result.and_then(|r| r.get("typing")),
        payload.and_then(|p| p.get("typing")),
    ])
    .or_else(|| params.filter(|p| p.contains_key("action") || p.contains_key("type")))
    .or_else(|| result.filter(|r| r.contains_key("action") || r.contains_key("type")));
    let Some(typing) = typing else {
        return Obj::new();
    };
    let mut typing = typing.clone();

    // Start with envelope metadata if present, otherwise take the parameters.
    if envelope.is_empty() {
        envelope = params.cloned().unwrap_or_default();
    }
    fill_metadata(
        &mut envelope,
        &[params, result, payload, Some(notification)],
        &TYPING_METADATA_KEYS,
    );
    if !typing.contains_key("groupId") {
        if let Some(group) =
            first_non_empty_string_group([Some(&envelope), params, result, payload])
        {
            typing.insert("groupId".to_owned(), Value::String(group.to_owned()));
        }
    }
    envelope.insert("typingMessage".to_owned(), Value::Object(typing));
    envelope
}

/// Fills the metadata keys the envelope does not carry yet from the surrounding
/// JSON-RPC containers, first match wins.
fn fill_metadata(envelope: &mut Obj, containers: &[Option<&Obj>], keys: &[&str]) {
    for key in keys {
        let missing = match envelope.get(*key) {
            None | Some(Value::Null) => true,
            Some(Value::String(text)) => text.is_empty(),
            _ => false,
        };
        if !missing {
            continue;
        }
        for container in containers.iter().flatten() {
            let Some(value) = container.get(*key) else { continue };
            if value.is_null() || matches!(value, Value::String(text) if text.is_empty()) {
                continue;
            }
            envelope.insert((*key).to_owned(), value.clone());
            break;
        }
    }
}

fn looks_like_envelope(object: &Obj) -> bool {
    ENVELOPE_KEYS.iter().any(|key| object.contains_key(*key))
}

/// The group of a typing event must be a non-empty string (a number would not be
/// a group id); first match wins.
fn first_non_empty_string_group<'a>(
    containers: impl IntoIterator<Item = Option<&'a Obj>>,
) -> Option<&'a str> {
    containers.into_iter().flatten().find_map(|container| {
        match container.get("groupId") {
            Some(Value::String(group)) if !group.is_empty() => Some(group.as_str()),
            _ => None,
        }
    })
}

fn first_non_empty_object<'a>(
    values: impl IntoIterator<Item = Option<&'a Value>>,
) -> Option<&'a Obj> {
    values.into_iter().find_map(|value| match value {
        Some(Value::Object(object)) if !object.is_empty() => Some(object),
        _ => None,
    })
}

fn as_object(value: Option<&Value>) -> Option<&Obj> {
    match value {
        Some(Value::Object(object)) => Some(object),
        _ => None,
    }
}

fn object_value(value: Option<&Value>) -> Option<&Obj> {
    as_object(value)
}

fn str_value(value: Option<&Value>) -> &str {
    match value {
        Some(Value::String(text)) => text.as_str(),
        _ => "",
    }
}

/// Accounts out of `corvus-cli listAccounts`.
///
/// A clean answer is a JSON array of account objects or plain numbers. Backends
/// that print warnings in front of the JSON are read with a plain "scan for
/// `+` and at least five digits" pass, which also covers a human readable
/// `Number: +49…` listing.
pub fn parse_accounts(output: &str) -> Vec<String> {
    let mut accounts: Vec<String> = Vec::new();
    if let Ok(Value::Array(items)) = serde_json::from_str::<Value>(output) {
        for item in items {
            let account = match item {
                Value::String(text) => text,
                Value::Object(object) => match object.get("number") {
                    Some(Value::String(text)) => text.clone(),
                    _ => String::new(),
                },
                _ => String::new(),
            };
            push_unique(&mut accounts, &account);
        }
        return accounts;
    }
    for (start, len) in phone_number_runs(output.as_bytes()) {
        push_unique(&mut accounts, &output[start..start + len]);
    }
    accounts
}

fn push_unique(accounts: &mut Vec<String>, account: &str) {
    if !account.is_empty() && !accounts.iter().any(|known| known == account) {
        accounts.push(account.to_owned());
    }
}

/// Every `+` followed by at least five digits.
fn phone_number_runs(bytes: &[u8]) -> Vec<(usize, usize)> {
    let mut runs = Vec::new();
    let mut index = 0;
    while index < bytes.len() {
        if bytes[index] != b'+' {
            index += 1;
            continue;
        }
        let digits = digit_count(&bytes[index + 1..]);
        if digits >= 5 {
            runs.push((index, digits + 1));
            index += digits + 1;
        } else {
            index += 1;
        }
    }
    runs
}

/// Replaces phone numbers with a masked form (`+4915112345678` -> `+49…78`), so
/// the log file never holds a full number.
///
/// Same rule as the log helper always used: an optional leading `+`, two digits,
/// at least five more, and the last two kept.
pub fn mask_numbers(text: &str) -> String {
    let bytes = text.as_bytes();
    let mut masked = String::with_capacity(text.len());
    let mut index = 0;
    while index < bytes.len() {
        if let Some(run) = masked_run(bytes, index) {
            masked.push('+');
            masked.push_str(&text[run.first]);
            masked.push('…');
            masked.push_str(&text[run.last]);
            index = run.end;
            continue;
        }
        // Not a match: copy one character (a byte walk would split UTF-8).
        let character = text[index..].chars().next().unwrap_or('\u{fffd}');
        masked.push(character);
        index += character.len_utf8();
    }
    masked
}

struct MaskedRun {
    first: std::ops::Range<usize>,
    last: std::ops::Range<usize>,
    end: usize,
}

/// One phone number starting at `start`: the two leading digits, the two
/// trailing ones, and where the number ends. `None` if there is no match.
fn masked_run(bytes: &[u8], start: usize) -> Option<MaskedRun> {
    let digits_start = if bytes.get(start) == Some(&b'+') { start + 1 } else { start };
    let digits = digit_count(&bytes[digits_start..]);
    if digits < 9 {
        return None;
    }
    let end = digits_start + digits;
    Some(MaskedRun {
        first: digits_start..digits_start + 2,
        last: end - 2..end,
        end,
    })
}

fn digit_count(bytes: &[u8]) -> usize {
    bytes.iter().take_while(|byte| byte.is_ascii_digit()).count()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_relocate_the_same_backend_from_a_temporary_appimage() {
        for mount in ["/tmp/.mount_corvusAb1234", "/run/user/1000/appimage_extracted_x7"] {
            for name in ["corvus-cli", "corvus-matrix", "corvus-irc", "corvus-xmpp", "corvus-gram"] {
                assert!(is_appimage_backend(&format!("{mount}/usr/bin/{name}"), name));
            }
        }
        for path in [
            "/usr/bin/corvus-cli",
            "/opt/Custom/usr/bin/corvus-cli",
            "/tmp/.mount_example/usr/bin/corvus-irc",
            "/tmp/.mount_example/usr/bin/corvus-cli-other",
            "/tmp/.mount_example/other/usr/bin/corvus-cli",
            "/tmp/../.mount_example/usr/bin/corvus-cli",
            ".mount_example/usr/bin/corvus-cli",
            "/tmp/.mount_/usr/bin/corvus-cli",
        ] {
            assert!(!is_appimage_backend(path, "corvus-cli"), "{path}");
        }
    }
    use serde_json::json;

    fn normalize_value(notification: Value) -> Value {
        let text = normalize_notification(&notification.to_string());
        serde_json::from_str(&text).expect("normalized text is JSON")
    }

    #[test]
    fn keeps_the_standard_receive_envelope_unchanged() {
        let envelope = json!({
            "sourceNumber": "+49222",
            "timestamp": 1_790_000_001_500i64,
            "typingMessage": {"action": "STOPPED"}
        });
        let notification = json!({"method": "receive", "params": {"envelope": envelope}});
        assert_eq!(normalize_value(notification), envelope);
    }

    #[test]
    fn normalizes_a_separate_typing_notification() {
        let notification = json!({
            "method": "receiveTyping",
            "params": {
                "sourceNumber": "+49111",
                "sourceUuid": "peer-uuid",
                "sourceName": "Alice",
                "timestamp": 1_790_000_001_234i64,
                "action": "STARTED",
                "groupId": "opaque-group-id"
            }
        });
        let envelope = normalize_value(notification);
        assert_eq!(envelope["sourceNumber"], json!("+49111"));
        assert_eq!(envelope["sourceUuid"], json!("peer-uuid"));
        assert_eq!(envelope["sourceName"], json!("Alice"));
        assert_eq!(envelope["timestamp"], json!(1_790_000_001_234i64));
        assert_eq!(
            envelope["typingMessage"],
            json!({
                "sourceNumber": "+49111",
                "sourceUuid": "peer-uuid",
                "sourceName": "Alice",
                "timestamp": 1_790_000_001_234i64,
                "action": "STARTED",
                "groupId": "opaque-group-id"
            })
        );
    }

    #[test]
    fn normalizes_typing_from_a_payload_wrapper() {
        let notification = json!({
            "method": "receiveTyping",
            "params": {
                "sourceNumber": "+49333",
                "sourceUuid": "payload-peer-uuid",
                "sourceName": "Bob",
                "payload": {"typingMessage": {"action": "STARTED", "groupId": "group-opaque"}}
            }
        });
        let envelope = normalize_value(notification);
        assert_eq!(envelope["sourceName"], json!("Bob"));
        assert_eq!(
            envelope["typingMessage"],
            json!({"action": "STARTED", "groupId": "group-opaque"})
        );
    }

    #[test]
    fn normalizes_typing_that_sits_beside_the_envelope_as_an_alias() {
        let notification = json!({
            "method": "receive",
            "params": {
                "source": "+49555",
                "sourceUuid": "alias-peer-uuid",
                "timestamp": 1_790_000_001_800i64,
                "envelope": {"source": "+49555", "sourceUuid": "alias-peer-uuid"},
                "typing": {"type": "STARTED"}
            }
        });
        let envelope = normalize_value(notification);
        assert_eq!(envelope["source"], json!("+49555"));
        assert_eq!(envelope["timestamp"], json!(1_790_000_001_800i64));
        assert_eq!(envelope["typingMessage"], json!({"type": "STARTED", "action": "STARTED"}));
        assert!(envelope.get("typing").is_none());
    }

    #[test]
    fn fills_missing_sender_metadata_from_the_siblings() {
        let notification = json!({
            "method": "receive",
            "params": {
                "sourceNumber": "+49123",
                "sourceName": "Carol",
                "envelope": {"timestamp": 42i64, "typingMessage": {"action": "STOPPED"}}
            }
        });
        let envelope = normalize_value(notification);
        assert_eq!(envelope["sourceNumber"], json!("+49123"));
        assert_eq!(envelope["sourceName"], json!("Carol"));
        assert_eq!(envelope["timestamp"], json!(42i64));
    }

    #[test]
    fn passes_a_receipt_envelope_through_unchanged() {
        let envelope = json!({
            "sourceNumber": "+49111",
            "timestamp": 1_790_000_000_999i64,
            "receiptMessage": {"isRead": true, "timestamps": [1_790_000_000_123i64]}
        });
        let notification = json!({
            "jsonrpc": "2.0",
            "method": "receive",
            "params": {"envelope": envelope}
        });
        assert_eq!(normalize_value(notification), envelope);
    }

    #[test]
    fn finds_the_envelope_nested_under_result() {
        let envelope = json!({"sourceUuid": "peer", "dataMessage": {"message": "hi"}});
        let notification = json!({"method": "receive", "params": {"result": {"envelope": envelope}}});
        assert_eq!(normalize_value(notification), envelope);
    }

    #[test]
    fn ignores_notifications_that_carry_no_envelope() {
        for notification in [
            json!({"method": "receive", "params": {}}),
            json!({"method": "attachmentDownloaded", "params": {"id": "abc"}}),
            json!({"method": "receiveTyping", "params": {"unrelated": 1}}),
            json!({"id": 3, "result": {}}),
        ] {
            let text = normalize_notification(&notification.to_string());
            assert_eq!(text, "{}", "unexpected envelope for {notification}");
        }
    }

    #[test]
    fn passes_unparseable_text_through() {
        assert_eq!(normalize_notification("not json"), "not json");
    }

    #[test]
    fn reads_accounts_from_json() {
        assert_eq!(
            parse_accounts(r#"[{"number":"+49123456789"}]"#),
            vec!["+49123456789".to_owned()]
        );
        assert!(parse_accounts("[]").is_empty());
        assert_eq!(
            parse_accounts(r#"[{"number":"+49111111"},{"number":"+49222222"}]"#).len(),
            2
        );
        // Plain number strings are accepted too.
        assert_eq!(parse_accounts(r#"["+4912345678"]"#), vec!["+4912345678".to_owned()]);
    }

    #[test]
    fn reads_accounts_from_text_with_warnings() {
        assert_eq!(
            parse_accounts("Number: +4915112345678\n"),
            vec!["+4915112345678".to_owned()]
        );
        assert_eq!(
            parse_accounts("WARNING: something\n[{\"number\":\"+49123456\"}]"),
            vec!["+49123456".to_owned()]
        );
        assert!(parse_accounts("garbage without numbers").is_empty());
    }

    #[test]
    fn masks_phone_numbers() {
        assert_eq!(mask_numbers("account +4915112345678 ok"), "account +49…78 ok");
        assert!(!mask_numbers("account +4915112345678 ok").contains("15112345"));
        // Shorter runs are left alone, longer text is untouched.
        assert_eq!(mask_numbers("+49123456"), "+49123456");
        assert_eq!(mask_numbers("no numbers here"), "no numbers here");
        assert_eq!(mask_numbers("Grüße ☎ +4915112345678!"), "Grüße ☎ +49…78!");
        // Non-ASCII after a digit run keeps the byte walk on character boundaries.
        assert_eq!(mask_numbers("+4915112345678ü"), "+49…78ü");
    }
}

// ---- JSON-RPC framing and dispatch ----------------------------------------

/// Frames one JSON-RPC request: `{"jsonrpc":"2.0","method":…,"id":…}` plus the
/// parameters when there are any.
pub fn frame_request(method: &str, params_json: &str, id: i32) -> String {
    let mut object = serde_json::Map::new();
    object.insert("jsonrpc".into(), serde_json::json!("2.0"));
    object.insert("method".into(), serde_json::json!(method));
    object.insert("id".into(), serde_json::json!(id));
    if let Ok(params) = serde_json::from_str::<serde_json::Value>(params_json) {
        if params.as_object().is_some_and(|params| !params.is_empty()) {
            object.insert("params".into(), params);
        }
    }
    serde_json::Value::Object(object).to_string()
}

/// What one line of the backend's stdout is.
pub struct Classified {
    /// `log` (not JSON), `response` (an answer to a call), `envelope` (an
    /// incoming message or a typing notice), `attachment` (a download finished)
    /// or `other`.
    pub kind: &'static str,
    /// The request id of a `response`.
    pub id: i32,
    /// The error message of a failed `response`; empty when it succeeded.
    pub error: String,
    /// The `result` of a successful `response`.
    pub result: serde_json::Value,
    /// The normalized envelope of an `envelope` line.
    pub envelope: serde_json::Value,
    /// The attachment id of an `attachment` line.
    pub attachment_id: String,
}

/// Classifies one stdout line. An object with an id and without a method is the
/// answer to a call; `receive`/`receiveTyping`/`attachmentDownloaded` are
/// notifications; anything else is logged.
pub fn classify(line: &str) -> String {
    let value: serde_json::Value = match serde_json::from_str(line) {
        Ok(value @ serde_json::Value::Object(_)) => value,
        _ => return serde_json::json!({"kind": "log"}).to_string(),
    };
    let object = value.as_object().expect("checked above");
    let method = object.get("method").and_then(|m| m.as_str()).unwrap_or("");
    if method == "receive" || method == "receiveTyping" {
        let normalized = normalize_notification(line);
        if normalized.is_empty() {
            return serde_json::json!({"kind": "other"}).to_string();
        }
        let envelope = serde_json::from_str::<serde_json::Value>(&normalized)
            .unwrap_or(serde_json::Value::Null);
        return serde_json::json!({"kind": "envelope", "envelope": envelope}).to_string();
    }
    if method == "verification" {
        // Device verification progress of a backend (Matrix). Corvus follows the
        // flow with a dialog, so the update is passed on unchanged.
        let update = object.get("params").cloned().unwrap_or(serde_json::Value::Null);
        return serde_json::json!({"kind": "verification", "update": update}).to_string();
    }
    if method == "roomsChanged" {
        // A backend's room list changed (an invitation arrived, or one was
        // accepted or declined on another device). Corvus reads it again.
        return serde_json::json!({"kind": "roomsChanged"}).to_string();
    }
    if method == "contactsChanged" {
        // A backend's contact or request list changed (for example an XMPP
        // subscription request arrived). Corvus reads it again.
        return serde_json::json!({"kind": "contactsChanged"}).to_string();
    }
    if method == "attachmentDownloaded" {
        let id = object
            .get("params")
            .and_then(|p| p.as_object())
            .and_then(|p| p.get("id"))
            .and_then(|id| id.as_str())
            .unwrap_or("");
        return serde_json::json!({"kind": "attachment", "id": id}).to_string();
    }
    let id = match object.get("id") {
        Some(serde_json::Value::Number(number)) => number.as_i64().unwrap_or(0) as i32,
        Some(serde_json::Value::String(text)) => text.parse().unwrap_or(0),
        _ => return serde_json::json!({"kind": "other"}).to_string(),
    };
    if object.contains_key("method") {
        return serde_json::json!({"kind": "other"}).to_string();
    }
    // `error` present (even null) is a failure, like the C++ side always read it.
    let error = match object.get("error") {
        None => String::new(),
        Some(serde_json::Value::Null) => "Unknown error".to_owned(),
        Some(serde_json::Value::Object(error)) => {
            let message = error.get("message").and_then(|m| m.as_str()).unwrap_or("");
            if message.is_empty() { "Unknown error".to_owned() } else { message.to_owned() }
        }
        Some(_) => "Unknown error".to_owned(),
    };
    serde_json::json!({
        "kind": "response",
        "id": id,
        "error": error,
        "result": object.get("result").cloned().unwrap_or(serde_json::Value::Null),
    })
    .to_string()
}

#[cfg(test)]
mod dispatch_tests {
    use super::*;
    use serde_json::{json, Value};

    fn classify_value(line: &str) -> Value {
        serde_json::from_str(&classify(line)).expect("the classification is JSON")
    }

    #[test]
    fn a_request_carries_the_protocol_method_and_id() {
        let request: Value = serde_json::from_str(&frame_request("send", "{\"recipients\":[\"+49\"]}", 7)).unwrap();
        assert_eq!(request["jsonrpc"], json!("2.0"));
        assert_eq!(request["method"], json!("send"));
        assert_eq!(request["id"], json!(7));
        assert_eq!(request["params"]["recipients"], json!(["+49"]));

        // No parameters at all, or an empty object: the key is left out.
        assert!(serde_json::from_str::<Value>(&frame_request("version", "", 1)).unwrap().get("params").is_none());
        assert!(serde_json::from_str::<Value>(&frame_request("version", "{}", 1)).unwrap().get("params").is_none());
        // One line, compact.
        assert!(!frame_request("version", "", 1).contains('\n'));
    }

    #[test]
    fn an_answer_is_recognised_by_its_id() {
        let answer = classify_value("{\"jsonrpc\":\"2.0\",\"id\":3,\"result\":{\"timestamp\":9}}");
        assert_eq!(answer["kind"], json!("response"));
        assert_eq!(answer["id"], json!(3));
        assert_eq!(answer["error"], json!(""));
        assert_eq!(answer["result"]["timestamp"], json!(9));

        let failed = classify_value("{\"id\":4,\"error\":{\"code\":-1,\"message\":\"no such account\"}}");
        assert_eq!(failed["kind"], json!("response"));
        assert_eq!(failed["error"], json!("no such account"));
        // An error without a message is still a failure.
        let unnamed = classify_value("{\"id\":5,\"error\":null}");
        assert_eq!(unnamed["error"], json!("Unknown error"));
    }

    #[test]
    fn a_typing_notice_is_normalized_like_a_receive() {
        let typing = classify_value(
            "{\"method\":\"receiveTyping\",\"params\":{\"result\":{\"typingMessage\":{\"action\":\"STARTED\"},\
             \"sourceNumber\":\"+49111\",\"timestamp\":5}}}",
        );
        assert_eq!(typing["kind"], json!("envelope"));
        assert_eq!(typing["envelope"]["typingMessage"]["action"], json!("STARTED"));
        assert_eq!(typing["envelope"]["sourceNumber"], json!("+49111"));

        let message = classify_value("{\"method\":\"receive\",\"params\":{\"envelope\":{\"sourceNumber\":\"+49222\",\"timestamp\":7}}}");
        assert_eq!(message["kind"], json!("envelope"));
        assert_eq!(message["envelope"]["sourceNumber"], json!("+49222"));
    }

    #[test]
    fn a_verification_update_is_passed_on() {
        let update = classify_value(
            "{\"method\":\"verification\",\"params\":{\"state\":\"compare\",\"flowId\":\"f1\"}}",
        );
        assert_eq!(update["kind"], json!("verification"));
        assert_eq!(update["update"]["state"], json!("compare"));
        assert_eq!(update["update"]["flowId"], json!("f1"));
    }

    #[test]
    fn a_rooms_changed_notice_is_recognised() {
        let notice = classify_value("{\"method\":\"roomsChanged\",\"params\":{}}");
        assert_eq!(notice["kind"], json!("roomsChanged"));
    }

    #[test]
    fn a_contacts_changed_notice_is_recognised() {
        let notice = classify_value("{\"method\":\"contactsChanged\",\"params\":{}}");
        assert_eq!(notice["kind"], json!("contactsChanged"));
    }

    #[test]
    fn an_attachment_notice_is_recognised() {
        let notice = classify_value("{\"method\":\"attachmentDownloaded\",\"params\":{\"id\":\"att-1\"}}");
        assert_eq!(notice["kind"], json!("attachment"));
        assert_eq!(notice["id"], json!("att-1"));
    }

    #[test]
    fn everything_else_is_logged() {
        assert_eq!(classify_value("not json")["kind"], json!("log"));
        assert_eq!(classify_value("[1,2]")["kind"], json!("log"));
        assert_eq!(classify_value("{}")["kind"], json!("other"));
        // A notification with an id is not an answer.
        assert_eq!(classify_value("{\"id\":1,\"method\":\"otherMethod\"}")["kind"], json!("other"));
    }
}
