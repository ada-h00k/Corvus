// BodyRange <-> signal-cli's "start:length:STYLE" strings. Offsets are UTF-16 code units on both sides.

use presage::libsignal_service::prelude::Uuid;
use presage::proto::body_range::{AssociatedValue, Style};
use presage::proto::BodyRange;

/// One @mention of Corvus's "mention" send parameter ("start:length:ID"). The id is a
/// UUID or a phone number — the GUI prefers the number from the group member list, and
/// signal-cli's own mention option accepts both; the daemon resolves it to an ACI.
pub struct Mention {
    pub start: u32,
    pub length: u32,
    pub id: String,
}

/// A mention whose id the daemon has resolved to an ACI.
pub struct ResolvedMention {
    pub start: u32,
    pub length: u32,
    pub uuid: Uuid,
}

fn style_name(style: Style) -> Option<&'static str> {
    match style {
        Style::None => None,
        Style::Bold => Some("BOLD"),
        Style::Italic => Some("ITALIC"),
        Style::Spoiler => Some("SPOILER"),
        Style::Strikethrough => Some("STRIKETHROUGH"),
        Style::Monospace => Some("MONOSPACE"),
    }
}

fn style_from_name(name: &str) -> Option<Style> {
    match name.trim().to_ascii_uppercase().as_str() {
        "BOLD" => Some(Style::Bold),
        "ITALIC" => Some(Style::Italic),
        "SPOILER" => Some(Style::Spoiler),
        "STRIKETHROUGH" => Some(Style::Strikethrough),
        "MONOSPACE" => Some(Style::Monospace),
        _ => None,
    }
}

/// Style ranges of a message as signal-cli strings; mentions are not styles and are skipped.
pub fn to_strings(ranges: &[BodyRange]) -> Vec<String> {
    ranges
        .iter()
        .filter_map(|r| {
            let Some(AssociatedValue::Style(s)) = r.associated_value else { return None };
            let name = style_name(Style::try_from(s).ok()?)?;
            let length = r.length?;
            (length > 0).then(|| format!("{}:{}:{}", r.start.unwrap_or(0), length, name))
        })
        .collect()
}

/// Parses "start:length:STYLE"; malformed entries are an error so the caller learns about them.
pub fn from_strings<'a>(items: impl IntoIterator<Item = &'a str>) -> Result<Vec<BodyRange>, String> {
    items
        .into_iter()
        .map(|item| {
            let parts: Vec<&str> = item.split(':').collect();
            let [start, length, style] = parts[..] else {
                return Err(format!("invalid text style '{item}'"));
            };
            let start: u32 = start.parse().map_err(|_| format!("invalid text style '{item}'"))?;
            let length: u32 = length.parse().map_err(|_| format!("invalid text style '{item}'"))?;
            let style = style_from_name(style).ok_or_else(|| format!("unknown text style '{style}'"))?;
            Ok(BodyRange {
                start: Some(start),
                length: Some(length),
                associated_value: Some(AssociatedValue::Style(style as i32)),
            })
        })
        .collect()
}

/// Parses "start:length:ID"; malformed entries are an error so the caller learns about them.
/// The id (UUID or phone number) is kept verbatim; resolving it is the daemon's job.
pub fn mentions_from_strings<'a>(items: impl IntoIterator<Item = &'a str>) -> Result<Vec<Mention>, String> {
    items
        .into_iter()
        .map(|item| {
            let parts: Vec<&str> = item.split(':').collect();
            let [start, length, id] = parts[..] else {
                return Err(format!("invalid mention '{item}'"));
            };
            let start: u32 = start.parse().map_err(|_| format!("invalid mention '{item}'"))?;
            let length: u32 = length.parse().map_err(|_| format!("invalid mention '{item}'"))?;
            let id = id.trim().to_owned();
            if length == 0 || id.is_empty() {
                return Err(format!("invalid mention '{item}'"));
            }
            Ok(Mention { start, length, id })
        })
        .collect()
}

/// Byte offset for a UTF-16 code-unit offset in `s`; errors if it splits a surrogate pair.
fn byte_offset_for_utf16(s: &str, want: u32) -> Result<usize, String> {
    let mut units = 0u32;
    for (idx, ch) in s.char_indices() {
        if units == want {
            return Ok(idx);
        }
        if units > want {
            return Err(format!("mention offset {want} splits a character"));
        }
        units += ch.len_utf16() as u32;
    }
    if units == want {
        return Ok(s.len());
    }
    Err(format!("mention offset {want} is outside the message"))
}

/// Rewrites the outgoing body to the official mention wire format: each mention's name
/// text becomes a single U+FFFC, and the BodyRange carries the uuid with length 1 over
/// it (exactly what Signal Desktop and the phone send; offsets are UTF-16 code units).
///
/// Style ranges overlapping a mention are dropped: the composer formats mentions
/// DemiBold, which reaches the daemon as a BOLD range over the name; the official
/// clients style mentions themselves, and after the replacement the leftover range
/// would bleed into the text that now follows the shorter U+FFFC. Ranges starting at
/// or after the mention shift left by (length - 1), because the body loses that many
/// code units there — that also moves mention ranges pushed for earlier mentions,
/// which is exactly the offset adjustment they need.
pub fn apply_mentions_to_body(body: &mut String, ranges: &mut Vec<BodyRange>, mentions: Vec<ResolvedMention>) -> Result<(), String> {
    let mut mentions = mentions;
    mentions.sort_by_key(|m| std::cmp::Reverse(m.start));
    for mention in mentions {
        let end = mention.start.checked_add(mention.length).ok_or("mention range overflows")?;
        ranges.retain(|r| {
            let start = r.start.unwrap_or(0);
            let r_end = start.saturating_add(r.length.unwrap_or(0));
            // [start, r_end) and [mention.start, end) do not overlap.
            !(start < end && mention.start < r_end)
        });
        let shift = mention.length - 1;
        if shift > 0 {
            for r in ranges.iter_mut() {
                if r.start.is_some_and(|s| s >= end) {
                    r.start = Some(r.start.unwrap() - shift);
                }
            }
        }
        let from = byte_offset_for_utf16(body, mention.start)?;
        let to = byte_offset_for_utf16(body, end)?;
        body.replace_range(from..to, "\u{FFFC}");
        ranges.push(BodyRange {
            start: Some(mention.start),
            length: Some(1),
            associated_value: Some(AssociatedValue::MentionAci(mention.uuid.to_string())),
        });
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn round_trip() {
        let ranges = from_strings(["0:4:BOLD", "5:3:italic", "9:2:MONOSPACE"]).unwrap();
        assert_eq!(to_strings(&ranges), ["0:4:BOLD", "5:3:ITALIC", "9:2:MONOSPACE"]);
    }

    #[test]
    fn rejects_malformed() {
        assert!(from_strings(["0:4"]).is_err());
        assert!(from_strings(["a:4:BOLD"]).is_err());
        assert!(from_strings(["0:4:SHOUTING"]).is_err());
    }

    #[test]
    fn skips_mentions_and_empty_ranges() {
        let ranges = vec![
            BodyRange { start: Some(0), length: Some(1), associated_value: Some(AssociatedValue::MentionAci("x".into())) },
            BodyRange { start: Some(2), length: Some(0), associated_value: Some(AssociatedValue::Style(Style::Bold as i32)) },
        ];
        assert!(to_strings(&ranges).is_empty());
    }

    const ALICE: &str = "11111111-1111-4111-8111-111111111111";

    /// Resolves a parsed mention with a UUID id the way the daemon does before conversion.
    fn resolved(mention: &Mention) -> ResolvedMention {
        ResolvedMention { start: mention.start, length: mention.length, uuid: Uuid::parse_str(&mention.id).unwrap() }
    }

    #[test]
    fn parses_mentions() {
        let mentions = mentions_from_strings([format!("0:5:{ALICE}").as_str()]).unwrap();
        assert_eq!(mentions.len(), 1);
        assert_eq!(mentions[0].start, 0);
        assert_eq!(mentions[0].length, 5);
        assert_eq!(mentions[0].id, ALICE);
    }

    #[test]
    fn parses_number_mentions() {
        // The GUI prefers the phone number from the group member list as the mention id.
        let mentions = mentions_from_strings(["0:5:+4917612345678"]).unwrap();
        assert_eq!(mentions[0].id, "+4917612345678");
    }

    #[test]
    fn rejects_malformed_mentions() {
        assert!(mentions_from_strings(["0:4"]).is_err()); // missing id
        assert!(mentions_from_strings(["a:4:BOLD"]).is_err()); // bad start
        assert!(mentions_from_strings([format!("0:0:{ALICE}").as_str()]).is_err()); // empty range
        assert!(mentions_from_strings(["0:2:"]).is_err()); // empty id
    }

    #[test]
    fn mentions_become_fffc_with_length_one() {
        // The composer sends the body without the '@': "😀 Alice hi", mention over "Alice".
        // Offsets are UTF-16 code units, so the emoji before it counts as two.
        let mut body = "\u{1F600} Alice hi".to_string();
        let mut ranges = Vec::new();
        let mentions: Vec<ResolvedMention> =
            mentions_from_strings([format!("3:5:{ALICE}").as_str()]).unwrap().iter().map(resolved).collect();
        apply_mentions_to_body(&mut body, &mut ranges, mentions).unwrap();
        assert_eq!(body, "\u{1F600} \u{FFFC} hi");
        assert_eq!(ranges.len(), 1);
        assert_eq!(ranges[0].start, Some(3));
        assert_eq!(ranges[0].length, Some(1));
        assert_eq!(ranges[0].associated_value, Some(AssociatedValue::MentionAci(ALICE.into())));
    }

    const BOB: &str = "22222222-2222-4222-8222-222222222222";

    fn bold(start: u32, length: u32) -> BodyRange {
        BodyRange { start: Some(start), length: Some(length), associated_value: Some(AssociatedValue::Style(Style::Bold as i32)) }
    }

    #[test]
    fn mention_drops_stale_bold_and_shifts_later_styles() {
        // Composer state after the '@' removal: "Alice Bob bye" with BOLD over "Alice"
        // (0:5, from the DemiBold mention format) and over "bye" (10:3).
        let mut body = "Alice Bob bye".to_string();
        let mut ranges = vec![bold(0, 5), bold(10, 3)];
        let mentions: Vec<ResolvedMention> = mentions_from_strings(
            [format!("0:5:{ALICE}").as_str(), format!("6:3:{BOB}").as_str()],
        )
        .unwrap()
        .iter()
        .map(resolved)
        .collect();
        apply_mentions_to_body(&mut body, &mut ranges, mentions).unwrap();
        assert_eq!(body, "\u{FFFC} \u{FFFC} bye");
        // The BOLD over the mention is gone; the one over "bye" moved from 10 to 4.
        assert_eq!(ranges.len(), 3);
        assert!(ranges.contains(&BodyRange { start: Some(0), length: Some(1), associated_value: Some(AssociatedValue::MentionAci(ALICE.into())) }));
        assert!(ranges.contains(&BodyRange { start: Some(2), length: Some(1), associated_value: Some(AssociatedValue::MentionAci(BOB.into())) }));
        assert!(ranges.contains(&bold(4, 3)));
    }

    #[test]
    fn mention_offset_inside_a_surrogate_pair_is_an_error() {
        let mut body = "\u{1F600} Alice hi".to_string();
        let mut ranges = Vec::new();
        // Offset 1 is inside the emoji's surrogate pair: not a valid UTF-16 boundary.
        let mentions: Vec<ResolvedMention> =
            mentions_from_strings([format!("1:5:{ALICE}").as_str()]).unwrap().iter().map(resolved).collect();
        assert!(apply_mentions_to_body(&mut body, &mut ranges, mentions).is_err());
    }
}
