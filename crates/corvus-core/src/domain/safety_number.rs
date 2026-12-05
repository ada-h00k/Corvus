//! Safety numbers as reported by the Signal backend (`listIdentities`).
//!
//! This is the Rust home of `src/SafetyNumber.cpp`. Everything here works on
//! plain Rust strings and byte slices so the rules can be tested without Qt;
//! `crate::ffi::safety_number` is the thin CXX-Qt adapter that the Qt Widgets
//! front end calls.

/// Number of digits of a Signal safety number.
pub const DIGITS: usize = 60;

/// What a comparison of the remembered safety number with the current one means.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Change {
    None,
    Changed,
}

/// Keeps the digits only ("12345 67890 …" -> "1234567890…").
pub fn digits_only(text: &str) -> String {
    // QString holds UTF-16 and the original compared against '0'..='9', so only
    // ASCII digits count; non-ASCII digits must not sneak in through char::is_numeric.
    text.chars().filter(char::is_ascii_digit).collect()
}

/// 60 digits -> 12 groups of five, four groups per line (like the official clients).
/// Anything else is returned unchanged.
pub fn format(safety_number: &str) -> String {
    let digits = digits_only(safety_number);
    if digits.len() != DIGITS {
        return safety_number.to_owned();
    }
    let mut out = String::with_capacity(DIGITS + 15);
    for (i, group) in digits.as_bytes().chunks(5).enumerate() {
        if i > 0 {
            out.push(if i % 4 == 0 { '\n' } else { ' ' });
        }
        out.push_str(std::str::from_utf8(group).expect("digits are ASCII"));
    }
    out
}

/// Both texts hold the same 60 digits (spaces, line breaks and other separators
/// are ignored).
pub fn matches(a: &str, b: &str) -> bool {
    let da = digits_only(a);
    da.len() == DIGITS && da == digits_only(b)
}

/// A value usable as a safety number: exactly 60 digits.
pub fn has_safety_number(safety_number: &str) -> bool {
    digits_only(safety_number).len() == DIGITS
}

pub fn is_verified(trust_level: &str) -> bool {
    trust_level == "TRUSTED_VERIFIED"
}

pub fn is_untrusted(trust_level: &str) -> bool {
    trust_level == "UNTRUSTED"
}

/// The bytes the official apps put into (and read from) their QR code;
/// the backend reports them base64-encoded. Empty if the text is not valid base64.
///
/// Mirrors `QByteArray::fromBase64Encoding(text, Base64Encoding | AbortOnBase64DecodingErrors)`:
/// surrounding whitespace is trimmed, inner whitespace and any other character
/// outside the alphabet is an error, trailing padding may be omitted but a
/// partial `=` padding is rejected.
pub fn scannable_bytes(base64: &str) -> Vec<u8> {
    let text = base64.trim();
    if text.is_empty() {
        return Vec::new();
    }
    let bytes = text.as_bytes();
    let mut out = Vec::with_capacity(bytes.len() * 3 / 4);
    let mut quad = [0u8; 4];
    let mut filled = 0usize;
    let mut padding = 0usize;
    let mut padded_group = false;

    for &byte in bytes {
        if padded_group {
            return Vec::new(); // nothing may follow a padded group
        }
        if byte == b'=' {
            // Padding only closes a group that already holds data, and at most
            // two of them close a group.
            if filled < 2 || padding == 2 {
                return Vec::new();
            }
            quad[filled] = 0;
            filled += 1;
            padding += 1;
        } else {
            let Some(value) = base64_value(byte) else {
                return Vec::new();
            };
            quad[filled] = value;
            filled += 1;
        }

        if filled == 4 {
            match padding {
                0 => out.extend_from_slice(&decode_quad(&quad)),
                1 => {
                    out.push((quad[0] << 2) | (quad[1] >> 4));
                    out.push((quad[1] << 4) | (quad[2] >> 2));
                }
                2 => out.push((quad[0] << 2) | (quad[1] >> 4)),
                _ => return Vec::new(),
            }
            padded_group = padding > 0;
            filled = 0;
            padding = 0;
        }
    }

    match (filled, padding) {
        // A group left with padding never completed: "YQ=" and friends.
        (_, 1..) => Vec::new(),
        // Unpadded tail: two or three symbols are fine, a lone symbol is not.
        (2, _) => {
            out.push((quad[0] << 2) | (quad[1] >> 4));
            out
        }
        (3, _) => {
            out.push((quad[0] << 2) | (quad[1] >> 4));
            out.push((quad[1] << 4) | (quad[2] >> 2));
            out
        }
        (0, _) => out,
        _ => Vec::new(),
    }
}

fn base64_value(byte: u8) -> Option<u8> {
    match byte {
        b'A'..=b'Z' => Some(byte - b'A'),
        b'a'..=b'z' => Some(byte - b'a' + 26),
        b'0'..=b'9' => Some(byte - b'0' + 52),
        b'+' => Some(62),
        b'/' => Some(63),
        _ => None,
    }
}

fn decode_quad(quad: &[u8; 4]) -> [u8; 3] {
    [
        (quad[0] << 2) | (quad[1] >> 4),
        (quad[1] << 4) | (quad[2] >> 2),
        (quad[2] << 6) | quad[3],
    ]
}

/// Has the safety number of a contact changed since we last saw (or the user
/// last accepted) it?
///
/// `stored_digits` is the number remembered for the contact, empty if we have
/// never seen one. A key that replaced a trusted one arrives as `UNTRUSTED`,
/// which counts as a change even when nothing is remembered yet.
pub fn evaluate(stored_digits: &str, now_safety_number: &str, now_trust_level: &str) -> Change {
    if !has_safety_number(now_safety_number) {
        return Change::None;
    }
    if stored_digits.is_empty() {
        return if is_untrusted(now_trust_level) {
            Change::Changed
        } else {
            Change::None
        };
    }
    if digits_only(stored_digits) == digits_only(now_safety_number) {
        Change::None
    } else {
        Change::Changed
    }
}

/// Backend refusals that mean "the safety number must be confirmed first",
/// e.g. `Untrusted Identity for "+49…"`.
pub fn is_untrusted_identity_error(error: &str) -> bool {
    error.to_lowercase().contains("untrusted identity")
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sixty(group: u32) -> String {
        format!("{group:05}").repeat(12)
    }

    #[test]
    fn digits_only_strips_separators() {
        assert_eq!(digits_only("12345 67890\n12345"), "123456789012345");
        assert_eq!(digits_only(""), "");
        // Non-ASCII digits are not safety-number digits.
        assert_eq!(digits_only("١٢٣ 45"), "45");
    }

    #[test]
    fn format_groups_by_five_and_four_groups_per_line() {
        let digits: String = (0..60).map(|i| char::from(b'0' + (i % 10) as u8)).collect();
        let formatted = format(&digits);
        let lines: Vec<&str> = formatted.split('\n').collect();
        assert_eq!(lines.len(), 3);
        for line in &lines {
            let groups: Vec<&str> = line.split(' ').collect();
            assert_eq!(groups.len(), 4);
            for group in groups {
                assert_eq!(group.len(), 5);
            }
        }
        assert_eq!(formatted.replace([' ', '\n'], ""), digits);
    }

    #[test]
    fn format_returns_input_unchanged_unless_it_has_sixty_digits() {
        assert_eq!(format("12345 67890"), "12345 67890");
        assert_eq!(format(""), "");
        assert_eq!(format(&sixty(12345)), format(&sixty(12345)));
    }

    #[test]
    fn matches_needs_sixty_digits() {
        let a = sixty(12345);
        assert!(matches(&format(&a), &a));
        assert!(!matches("12345", "12345"));
        assert!(!matches(&a, &sixty(12346)));
    }

    #[test]
    fn scannable_bytes_follow_qt_base64_rules() {
        assert_eq!(scannable_bytes(""), Vec::<u8>::new());
        assert_eq!(scannable_bytes("YWJj"), b"abc");
        assert_eq!(scannable_bytes("YWJjZA=="), b"abcd");
        assert_eq!(scannable_bytes("YWJjZA"), b"abcd"); // padding omitted
        assert_eq!(scannable_bytes("YQ"), b"a");
        assert_eq!(scannable_bytes("  YWJj  "), b"abc"); // trimmed
        // What corvus-cli actually sends: 108 bytes, closed by a padded quartet.
        assert_eq!(
            scannable_bytes(
                "CAEKAA3/GgABAgMEBQYHCAkKCwwNDg8QERITFBUWFxgZGhscHR4fICEiIyQlJicoKSorLC0uLzAxMjM0NTY3ODk6\
                 Ozw9Pj9AQUJDREVGR0hJSktMTU5PUFFSU1RVVldYWVpbXF1eX2BhYmM="
            ),
            [&[8u8, 1, 10, 0, 13, 255, 26][..], &(0u8..100).collect::<Vec<_>>()].concat()
        );
        // Rejected input yields no bytes at all.
        assert!(scannable_bytes("YWJjZA=").is_empty()); // partial padding
        assert!(scannable_bytes("YQ=").is_empty());
        assert!(scannable_bytes("YWJjZA==YWJj").is_empty()); // data after padding
        assert!(scannable_bytes("YW Jj").is_empty()); // inner whitespace
        assert!(scannable_bytes("YWJj!!").is_empty());
        assert!(scannable_bytes("Y").is_empty()); // lone symbol
    }

    #[test]
    fn evaluate_detects_changes() {
        let now = sixty(55555);
        assert_eq!(evaluate("", &now, "TRUSTED_UNVERIFIED"), Change::None);
        assert_eq!(evaluate("", &now, "UNTRUSTED"), Change::Changed);
        assert_eq!(evaluate(&now, &now, "TRUSTED_UNVERIFIED"), Change::None);
        assert_eq!(evaluate(&format(&now), &now, "TRUSTED_VERIFIED"), Change::None);
        assert_eq!(evaluate(&sixty(44444), &now, "TRUSTED_UNVERIFIED"), Change::Changed);
        // Without a usable safety number there is nothing to compare.
        assert_eq!(evaluate(&sixty(44444), "123", "UNTRUSTED"), Change::None);
    }

    #[test]
    fn trust_levels() {
        assert!(is_verified("TRUSTED_VERIFIED"));
        assert!(!is_verified("TRUSTED_UNVERIFIED"));
        assert!(is_untrusted("UNTRUSTED"));
        assert!(!is_untrusted("TRUSTED_VERIFIED"));
    }

    #[test]
    fn untrusted_identity_error_matches_case_insensitively() {
        assert!(is_untrusted_identity_error("Untrusted Identity for \"+49123\""));
        assert!(is_untrusted_identity_error("send failed: UNTRUSTED IDENTITY"));
        assert!(!is_untrusted_identity_error("not registered"));
    }
}
