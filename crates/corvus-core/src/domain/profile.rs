//! Contact profile data as reported by the backends (`getContactProfile`).
//!
//! The Qt front end shows the "View profile" dialog for a contact or a group
//! member. Each backend answers with the fields its protocol knows; this module
//! turns that answer into one neutral shape (`name`, `username`, `address`,
//! `about`) so the widgets never parse backend JSON themselves.

use serde_json::{Map, Value};

/// The four fields of a profile card. Empty strings mean "not known".
#[derive(Debug, Default, Clone, PartialEq, Eq)]
pub struct Profile {
    pub name: String,
    pub username: String,
    pub address: String,
    pub about: String,
}

impl Profile {
    pub fn to_json(&self) -> Value {
        let mut out = Map::new();
        out.insert("name".into(), Value::String(self.name.clone()));
        out.insert("username".into(), Value::String(self.username.clone()));
        out.insert("address".into(), Value::String(self.address.clone()));
        out.insert("about".into(), Value::String(self.about.clone()));
        Value::Object(out)
    }
}

fn trimmed(value: Option<&Value>) -> String {
    match value {
        Some(Value::String(text)) => text.trim().to_owned(),
        Some(Value::Number(number)) => number.to_string(),
        _ => String::new(),
    }
}

fn first(value: &Map<String, Value>, keys: &[&str]) -> String {
    for key in keys {
        let text = trimmed(value.get(*key));
        if !text.is_empty() {
            return text;
        }
    }
    String::new()
}

fn joined_name(value: &Map<String, Value>) -> String {
    let given = trimmed(value.get("givenName"));
    let family = trimmed(value.get("familyName"));
    match (given.is_empty(), family.is_empty()) {
        (true, true) => String::new(),
        (false, true) => given,
        (true, false) => family,
        (false, false) => format!("{given} {family}"),
    }
}

/// Reads the backend's answer. Missing or unknown fields become empty strings;
/// unknown input (not a JSON object) becomes an all-empty profile.
pub fn parse(raw: &str) -> Profile {
    let value: Value = match serde_json::from_str(raw) {
        Ok(value) => value,
        Err(_) => return Profile::default(),
    };
    let Some(object) = value.as_object() else {
        return Profile::default();
    };
    let mut profile = Profile {
        name: first(object, &["name"]),
        username: first(object, &["username"]),
        address: first(object, &["address", "phone", "number"]),
        about: first(object, &["about", "bio"]),
    };
    if profile.name.is_empty() {
        profile.name = joined_name(object);
    }
    profile
}

/// `parse` as compact JSON for the CXX-Qt bridge (JSON crosses as text).
pub fn normalize(raw: &str) -> String {
    parse(raw).to_json().to_string()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reads_flat_fields() {
        let p = parse(
            r#"{"name":"Alice","username":"alice.42","address":"@alice:example.org","about":"Hi there"}"#,
        );
        assert_eq!(
            p,
            Profile {
                name: "Alice".into(),
                username: "alice.42".into(),
                address: "@alice:example.org".into(),
                about: "Hi there".into(),
            }
        );
    }

    #[test]
    fn trims_and_falls_back_to_protocol_fields() {
        let p = parse(
            r#"{"givenName":" Bob ","familyName":" Example ","number":"+49222","bio":"  Hello  "}"#,
        );
        assert_eq!(p.name, "Bob Example");
        assert_eq!(p.username, "");
        assert_eq!(p.address, "+49222");
        assert_eq!(p.about, "Hello");
    }

    #[test]
    fn name_wins_over_parts_and_phone_alias_works() {
        let p = parse(r#"{"name":"Alice","givenName":"Other","phone":12345,"status":"ignored"}"#);
        assert_eq!(p.name, "Alice");
        assert_eq!(p.address, "12345");
        assert_eq!(p.about, "");
    }

    #[test]
    fn missing_or_invalid_input_is_empty() {
        assert_eq!(parse(""), Profile::default());
        assert_eq!(parse("not json"), Profile::default());
        assert_eq!(parse("[1,2]"), Profile::default());
        assert_eq!(parse("{}"), Profile::default());
        assert_eq!(
            normalize("null"),
            r#"{"about":"","address":"","name":"","username":""}"#
        );
    }

    #[test]
    fn normalize_returns_json_text() {
        let text = normalize(r#"{"name":"Carol","username":"carol"}"#);
        let value: Value = serde_json::from_str(&text).unwrap();
        assert_eq!(value["name"], "Carol");
        assert_eq!(value["username"], "carol");
        assert_eq!(value["address"], "");
        assert_eq!(value["about"], "");
    }
}
