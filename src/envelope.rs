// presage Content -> signal-cli "receive" envelope JSON, in the shape corvus parses
// (src/Envelope.cpp parseEnvelope, src/SignalCli.cpp envelopeFromNotification).

use std::collections::HashMap;

use base64::prelude::*;
use presage::libsignal_service::content::{Content, ContentBody, Metadata};
use presage::libsignal_service::prelude::{GroupMasterKey, GroupSecretParams, Uuid};
use presage::proto::attachment_pointer::AttachmentIdentifier;
use presage::proto::data_message::{Flags, Quote, Reaction, UnpinMessage, pin_message::PinDuration, PinMessage};
use presage::proto::data_message::{contact::{Avatar as ContactAvatar, Name as ContactName, Phone as ContactPhone}, Contact, PollCreate, PollTerminate, PollVote};
use presage::proto::receipt_message::Type as ReceiptType;
use presage::proto::sync_message::{Content as SyncContent, Sent};
use presage::proto::typing_message::Action;
use presage::proto::body_range::AssociatedValue;
use presage::proto::{AttachmentPointer, BodyRange, DataMessage, EditMessage, GroupContextV2};
use serde_json::{json, Map, Value};
use tracing::warn;

use crate::textstyle;

/// What corvus knows a person by: phone number (preferred key) and display name.
#[derive(Debug, Clone, Default)]
pub struct Person {
    pub number: Option<String>,
    pub name: Option<String>,
}

/// uuid -> Person, refreshed from the presage store when contacts or profiles change.
#[derive(Debug, Default)]
pub struct Directory {
    pub people: HashMap<Uuid, Person>,
}

impl Directory {
    pub fn get(&self, uuid: &Uuid) -> Person {
        self.people.get(uuid).cloned().unwrap_or_default()
    }

    /// Fills "<prefix>", "<prefix>Number" and "<prefix>Uuid" like signal-cli does for addresses.
    fn address(&self, out: &mut Map<String, Value>, prefix: &str, uuid: Uuid) {
        let person = self.get(&uuid);
        let uuid = uuid.to_string();
        out.insert(prefix.into(), json!(person.number.clone().unwrap_or_else(|| uuid.clone())));
        out.insert(format!("{prefix}Number"), json!(person.number));
        out.insert(format!("{prefix}Uuid"), json!(uuid));
    }
}

/// signal-cli's group id: base64 of the group identifier derived from the master key.
pub fn group_id(master_key: &[u8]) -> Option<String> {
    let bytes: [u8; 32] = master_key.try_into().ok()?;
    let params = GroupSecretParams::derive_from_master_key(GroupMasterKey::new(bytes));
    Some(BASE64_STANDARD.encode(params.get_group_identifier()))
}

/// Stable id for a received attachment: its CDN key/id, restricted to file-name-safe characters.
pub fn attachment_id(pointer: &AttachmentPointer) -> Option<String> {
    let raw = match pointer.attachment_identifier.as_ref()? {
        AttachmentIdentifier::CdnKey(key) => key.clone(),
        AttachmentIdentifier::CdnId(id) => id.to_string(),
    };
    let id: String = raw
        .chars()
        .map(|c| if c.is_ascii_alphanumeric() || c == '-' || c == '_' { c } else { '_' })
        .collect();
    (!id.is_empty()).then_some(id)
}

/// Parses the 16-byte form, else the string form of an ACI (newer clients may only send one of them).
fn aci(binary: Option<&[u8]>, text: Option<&str>) -> Option<Uuid> {
    binary
        .and_then(|b| Uuid::from_slice(b).ok())
        .or_else(|| text.and_then(|t| Uuid::parse_str(t).ok()))
}

fn attachment_json(pointer: &AttachmentPointer) -> Value {
    json!({
        "id": attachment_id(pointer),
        "contentType": pointer.content_type.as_deref().unwrap_or("application/octet-stream"),
        "filename": pointer.file_name,
        "size": pointer.size,
        "width": pointer.width,
        "height": pointer.height,
        "caption": pointer.caption,
        "voiceNote": pointer.flags.unwrap_or(0) & 1 != 0,
    })
}

fn group_info(ctx: Option<&GroupContextV2>) -> Option<Value> {
    let id = group_id(ctx?.master_key.as_deref()?)?;
    // signal-cli: a message carrying a group change is an UPDATE.
    let kind = if ctx?.group_change.as_ref().is_some_and(|c| !c.is_empty()) { "UPDATE" } else { "DELIVER" };
    Some(json!({"groupId": id, "type": kind, "revision": ctx?.revision}))
}

/// Mentions of a message as signal-cli's `mentions` array. Offsets are UTF-16 code units; the
/// message body holds a U+FFFC placeholder at each of them. Without this array the client cannot
/// tell who was mentioned.
/// ACI bytes: the raw 16-byte form, or the 17-byte ServiceId form (a 0x00 ACI / 0x01 PNI
/// type byte followed by the uuid) that some senders use in mentionAciBinary.
fn aci_binary(bytes: &[u8]) -> Option<Uuid> {
    Uuid::from_slice(bytes).ok().or_else(|| match bytes {
        [tag, rest @ ..] if (*tag == 0 || *tag == 1) && rest.len() == 16 => Uuid::from_slice(rest).ok(),
        _ => None,
    })
}

fn mentions_json(dir: &Directory, ranges: &[BodyRange]) -> Vec<Value> {
    ranges
        .iter()
        .filter_map(|r| {
            // Newer clients send mentionAciBinary (16-byte or 17-byte ServiceId form), older
            // ones the mentionAci string form; style ranges carry no mention value at all.
            let uuid = match &r.associated_value {
                Some(AssociatedValue::MentionAci(text)) => aci(None, Some(text.as_str())),
                Some(AssociatedValue::MentionAciBinary(bytes)) => aci_binary(bytes),
                _ => return None,
            };
            let Some(uuid) = uuid else {
                warn!(start = r.start.unwrap_or(0), length = r.length.unwrap_or(0),
                      "dropped an undecodable mention range (no usable ACI)");
                return None;
            };
            let Some(length) = r.length.filter(|l| *l > 0) else { return None };
            let person = dir.get(&uuid);
            Some(json!({
                "start": r.start.unwrap_or(0),
                "length": length,
                "uuid": uuid.to_string(),
                "number": person.number,
            }))
        })
        .collect()
}

fn quote_json(dir: &Directory, quote: &Quote) -> Value {
    let mut out = Map::new();
    out.insert("id".into(), json!(quote.id));
    if let Some(author) = aci(quote.author_aci_binary.as_deref(), quote.author_aci.as_deref()) {
        dir.address(&mut out, "author", author);
    }
    out.insert("text".into(), json!(quote.text));
    out.insert(
        "attachments".into(),
        quote
            .attachments
            .iter()
            .map(|a| json!({"contentType": a.content_type, "filename": a.file_name}))
            .collect(),
    );
    Value::Object(out)
}

fn reaction_json(dir: &Directory, reaction: &Reaction) -> Value {
    let mut out = Map::new();
    out.insert("emoji".into(), json!(reaction.emoji));
    if let Some(author) = aci(reaction.target_author_aci_binary.as_deref(), reaction.target_author_aci.as_deref()) {
        dir.address(&mut out, "targetAuthor", author);
    }
    out.insert("targetSentTimestamp".into(), json!(reaction.target_sent_timestamp));
    out.insert("isRemove".into(), json!(reaction.remove.unwrap_or(false)));
    Value::Object(out)
}

/// signal-cli's pinDurationSeconds convention: -1 = forever, 0 = unspecified, else seconds.
fn pin_json(dir: &Directory, pin: &PinMessage) -> Value {
    let mut out = Map::new();
    if let Some(author) = aci(pin.target_author_aci_binary.as_deref(), None) {
        dir.address(&mut out, "targetAuthor", author);
    }
    out.insert("targetSentTimestamp".into(), json!(pin.target_sent_timestamp));
    let seconds = match pin.pin_duration {
        Some(PinDuration::PinDurationSeconds(s)) => s as i64,
        Some(PinDuration::PinDurationForever(true)) => -1,
        _ => 0,
    };
    out.insert("pinDurationSeconds".into(), json!(seconds));
    Value::Object(out)
}

fn unpin_json(dir: &Directory, unpin: &UnpinMessage) -> Value {
    let mut out = Map::new();
    if let Some(author) = aci(unpin.target_author_aci_binary.as_deref(), None) {
        dir.address(&mut out, "targetAuthor", author);
    }
    out.insert("targetSentTimestamp".into(), json!(unpin.target_sent_timestamp));
    Value::Object(out)
}

/// signal-cli's poll JSON: pollCreate / pollVote / pollTerminate of a dataMessage
/// (src/main/java/org/asamk/signal/json/JsonPollCreate.java and friends).
fn poll_create_json(poll: &PollCreate) -> Value {
    json!({
        "question": poll.question,
        "allowMultiple": poll.allow_multiple.unwrap_or(false),
        "options": poll.options,
    })
}

fn poll_vote_json(dir: &Directory, vote: &PollVote) -> Value {
    let mut out = Map::new();
    if let Some(author) = aci(vote.target_author_aci_binary.as_deref(), None) {
        dir.address(&mut out, "author", author);
    }
    out.insert("targetSentTimestamp".into(), json!(vote.target_sent_timestamp));
    out.insert("optionIndexes".into(), json!(vote.option_indexes));
    out.insert("voteCount".into(), json!(vote.vote_count.unwrap_or(0)));
    Value::Object(out)
}

fn poll_terminate_json(terminate: &PollTerminate) -> Value {
    json!({"targetSentTimestamp": terminate.target_sent_timestamp})
}

/// corvus-cli's contact JSON (since 1.5.0): the Contact cards of a dataMessage.
/// The name is the displayName (here the given name Corvus sends), the number is the
/// first Phone entry, the uuid is the optional serviceId (since 1.6.0, carried as the
/// 16-byte aciBinary field exactly like the official clients do) and the avatar is
/// reported like any attachment pointer. signal-cli has no equivalent, so Corvus sees
/// these only via corvus-cli.
fn contact_json(contact: &Contact) -> Value {
    let mut out = Map::new();
    if let Some(name) = &contact.name {
        out.insert("name".into(), json!(name.given_name));
    }
    if let Some(first) = contact.number.first() {
        out.insert("number".into(), json!(first.value));
    }
    if let Some(aci) = &contact.aci_binary {
        if let Ok(id) = Uuid::from_slice(aci) {
            out.insert("uuid".into(), json!(id.to_string()));
        }
    }
    if let Some(pointer) = contact.avatar.as_ref().and_then(|avatar| avatar.avatar.as_ref()) {
        out.insert("avatar".into(), attachment_json(pointer));
    }
    Value::Object(out)
}

/// The members of a signal-cli dataMessage, also used inside syncMessage.sentMessage.
fn data_message_fields(dir: &Directory, dm: &DataMessage, out: &mut Map<String, Value>) {
    out.insert("timestamp".into(), json!(dm.timestamp));
    out.insert("message".into(), json!(dm.body));
    out.insert("expiresInSeconds".into(), json!(dm.expire_timer.unwrap_or(0)));
    out.insert("viewOnce".into(), json!(dm.is_view_once.unwrap_or(false)));
    if dm.flags.unwrap_or(0) & Flags::ExpirationTimerUpdate as u32 != 0 {
        out.insert("isExpirationUpdate".into(), json!(true));
    }
    if let Some(info) = group_info(dm.group_v2.as_ref()) {
        out.insert("groupInfo".into(), info);
    }
    if !dm.attachments.is_empty() {
        out.insert("attachments".into(), dm.attachments.iter().map(attachment_json).collect());
    }
    let styles = textstyle::to_strings(&dm.body_ranges);
    if !styles.is_empty() {
        out.insert("textStyle".into(), json!(styles));
    }
    let mentions = mentions_json(dir, &dm.body_ranges);
    if !mentions.is_empty() {
        out.insert("mentions".into(), json!(mentions));
    }
    if let Some(quote) = &dm.quote {
        out.insert("quote".into(), quote_json(dir, quote));
    }
    if let Some(reaction) = &dm.reaction {
        out.insert("reaction".into(), reaction_json(dir, reaction));
    }
    if let Some(ts) = dm.delete.as_ref().and_then(|d| d.target_sent_timestamp) {
        out.insert("remoteDelete".into(), json!({"timestamp": ts}));
    }
    if let Some(pin) = &dm.pin_message {
        out.insert("pinMessage".into(), pin_json(dir, pin));
    }
    if let Some(unpin) = &dm.unpin_message {
        out.insert("unpinMessage".into(), unpin_json(dir, unpin));
    }
    if let Some(sticker) = &dm.sticker {
        out.insert(
            "sticker".into(),
            json!({
                "packId": sticker.pack_id.as_deref().map(hex),
                "stickerId": sticker.sticker_id,
                "emoji": sticker.emoji,
                // The id the image of this sticker is stored under (F5): Corvus fetches received
                // sticker images with getAttachment, so a sender cannot choose another chat's
                // sticker image by claiming a popular pack.
                "attachmentId": sticker.data.as_ref().and_then(attachment_id),
            }),
        );
    }
    if let Some(poll) = &dm.poll_create {
        out.insert("pollCreate".into(), poll_create_json(poll));
    }
    if let Some(vote) = &dm.poll_vote {
        out.insert("pollVote".into(), poll_vote_json(dir, vote));
    }
    if let Some(terminate) = &dm.poll_terminate {
        out.insert("pollTerminate".into(), poll_terminate_json(terminate));
    }
    if !dm.contact.is_empty() {
        out.insert(
            "contacts".into(),
            Value::Array(dm.contact.iter().map(contact_json).collect()),
        );
    }
    if !dm.preview.is_empty() {
        let previews: Vec<Value> = dm
            .preview
            .iter()
            .map(|p| {
                json!({
                    "url": p.url,
                    "title": p.title,
                    "description": p.description,
                    "image": p.image.as_ref().map(attachment_json),
                })
            })
            .collect();
        out.insert("previews".into(), json!(previews));
    }
}

fn data_message_json(dir: &Directory, dm: &DataMessage) -> Value {
    let mut out = Map::new();
    data_message_fields(dir, dm, &mut out);
    Value::Object(out)
}

fn edit_json(dir: &Directory, edit: &EditMessage) -> Value {
    json!({
        "targetSentTimestamp": edit.target_sent_timestamp,
        "dataMessage": edit.data_message.as_ref().map(|dm| data_message_json(dir, dm)),
    })
}

fn sent_json(dir: &Directory, sent: &Sent) -> Value {
    let mut out = Map::new();
    if let Some(dest) = aci(sent.destination_service_id_binary.as_deref(), sent.destination_service_id.as_deref()) {
        dir.address(&mut out, "destination", dest);
    } else if let Some(e164) = &sent.destination_e164 {
        out.insert("destination".into(), json!(e164));
        out.insert("destinationNumber".into(), json!(e164));
    }
    if let Some(edit) = &sent.edit_message {
        out.insert("editMessage".into(), edit_json(dir, edit));
        out.insert("timestamp".into(), json!(sent.timestamp));
    } else if let Some(dm) = &sent.message {
        data_message_fields(dir, dm, &mut out);
    }
    Value::Object(out)
}

fn hex(bytes: &[u8]) -> String {
    bytes.iter().map(|b| format!("{b:02x}")).collect()
}

fn header(dir: &Directory, meta: &Metadata) -> Map<String, Value> {
    let mut env = Map::new();
    let uuid = meta.sender.raw_uuid();
    dir.address(&mut env, "source", uuid);
    env.insert("sourceName".into(), json!(dir.get(&uuid).name));
    env.insert("sourceDevice".into(), json!(u32::from(meta.sender_device)));
    env.insert("timestamp".into(), json!(meta.client_timestamp.timestamp_millis()));
    env.insert("serverReceivedTimestamp".into(), json!(meta.server_timestamp.timestamp_millis()));
    env
}

/// Marks an envelope as coming from an identity the user has not accepted (a changed safety
/// number, L6): sends to it are blocked, and with the mark Corvus can warn about the incoming
/// side too, when the message arrives.
pub fn set_untrusted(envelope: &mut Value) {
    if let Value::Object(env) = envelope {
        env.insert("untrustedIdentity".into(), json!(true));
    }
}

/// The envelope for one received message, or None for content corvus has no use for
/// (null messages, calls, stories, decryption error reports, unhandled sync messages).
pub fn to_envelope(dir: &Directory, content: &Content) -> Option<Value> {
    let mut env = header(dir, &content.metadata);
    match &content.body {
        ContentBody::DataMessage(dm) => {
            env.insert("dataMessage".into(), data_message_json(dir, dm));
        }
        ContentBody::EditMessage(edit) => {
            env.insert("editMessage".into(), edit_json(dir, edit));
        }
        ContentBody::ReceiptMessage(receipt) => {
            let kind = receipt.r#type.and_then(|t| ReceiptType::try_from(t).ok()).unwrap_or(ReceiptType::Delivery);
            env.insert(
                "receiptMessage".into(),
                json!({
                    "when": content.metadata.client_timestamp.timestamp_millis(),
                    "isDelivery": kind == ReceiptType::Delivery,
                    "isRead": kind == ReceiptType::Read,
                    "isViewed": kind == ReceiptType::Viewed,
                    "timestamps": receipt.timestamp,
                }),
            );
        }
        ContentBody::TypingMessage(typing) => {
            let started = typing.action.and_then(|a| Action::try_from(a).ok()) != Some(Action::Stopped);
            // TypingMessage carries the group identifier itself, not the master key.
            let group = typing.group_id.as_deref().map(|g| BASE64_STANDARD.encode(g));
            env.insert(
                "typingMessage".into(),
                json!({
                    "action": if started { "STARTED" } else { "STOPPED" },
                    "timestamp": typing.timestamp,
                    "groupId": group,
                }),
            );
        }
        ContentBody::SynchronizeMessage(sync) => {
            let Some(SyncContent::Sent(sent)) = &sync.content else { return None };
            env.insert("syncMessage".into(), json!({"sentMessage": sent_json(dir, sent)}));
        }
        _ => return None,
    }
    Some(Value::Object(env))
}

#[cfg(test)]
mod tests {
    use super::*;
    use presage::proto::body_range::{AssociatedValue, Style};
    use presage::libsignal_service::protocol::ServiceId;
    use presage::proto::{BodyRange, ReceiptMessage, SyncMessage, TypingMessage};

    const ALICE: &str = "11111111-1111-4111-8111-111111111111";

    fn dir() -> Directory {
        let mut d = Directory::default();
        d.people.insert(
            Uuid::parse_str(ALICE).unwrap(),
            Person { number: Some("+491111".into()), name: Some("Alice".into()) },
        );
        d
    }

    fn content(body: ContentBody) -> Content {
        let meta = Metadata {
            sender: ServiceId::Aci(Uuid::parse_str(ALICE).unwrap().into()),
            destination: ServiceId::Aci(Uuid::nil().into()),
            sender_device: 1u8.try_into().unwrap(),
            pni_verified: None,
            client_timestamp: chrono::DateTime::from_timestamp_millis(1_700_000_000_000).unwrap(),
            server_timestamp: chrono::DateTime::from_timestamp_millis(1_700_000_000_100).unwrap(),
            needs_receipt: false,
            unidentified_sender: true,
            was_plaintext: false,
            server_guid: None,
        };
        Content { metadata: meta, body }
    }

    #[test]
    fn mentions_are_reported_with_uuid_and_number() {
        let placeholder = "\u{fffc}";
        let dm = DataMessage {
            body: Some(format!("{placeholder} hi")),
            timestamp: Some(1_700_000_000_000),
            body_ranges: vec![
                BodyRange {
                    start: Some(0),
                    length: Some(1),
                    associated_value: Some(AssociatedValue::MentionAci(ALICE.into())),
                },
                // not a UUID, or empty: dropped instead of producing a broken mention
                BodyRange { start: Some(2), length: Some(1), associated_value: Some(AssociatedValue::MentionAci("x".into())) },
                BodyRange { start: Some(3), length: Some(0), associated_value: Some(AssociatedValue::MentionAci(ALICE.into())) },
            ],
            ..Default::default()
        };
        let env = to_envelope(&dir(), &content(ContentBody::DataMessage(dm))).unwrap();
        let mentions = env["dataMessage"]["mentions"].as_array().unwrap();
        assert_eq!(mentions.len(), 1);
        assert_eq!(mentions[0]["start"], 0);
        assert_eq!(mentions[0]["length"], 1);
        assert_eq!(mentions[0]["uuid"], ALICE);
        assert_eq!(mentions[0]["number"], "+491111");
    }

    #[test]
    fn binary_mentions_are_reported_too() {
        let alice = Uuid::parse_str(ALICE).unwrap();
        let dm = DataMessage {
            body: Some("\u{fffc} hi".into()),
            timestamp: Some(1_700_000_000_000),
            body_ranges: vec![
                BodyRange {
                    start: Some(0),
                    length: Some(1),
                    associated_value: Some(AssociatedValue::MentionAciBinary(alice.as_bytes().to_vec())),
                },
                // wrong length: dropped
                BodyRange { start: Some(2), length: Some(1), associated_value: Some(AssociatedValue::MentionAciBinary(vec![1, 2, 3])) },
            ],
            ..Default::default()
        };
        let env = to_envelope(&dir(), &content(ContentBody::DataMessage(dm))).unwrap();
        let mentions = env["dataMessage"]["mentions"].as_array().unwrap();
        assert_eq!(mentions.len(), 1);
        assert_eq!(mentions[0]["uuid"], ALICE);
        assert_eq!(mentions[0]["number"], "+491111");
    }

    #[test]
    fn text_message_with_style_and_attachment() {
        let dm = DataMessage {
            body: Some("hello world".into()),
            timestamp: Some(1_700_000_000_000),
            body_ranges: vec![BodyRange {
                start: Some(0),
                length: Some(5),
                associated_value: Some(AssociatedValue::Style(Style::Bold as i32)),
            }],
            attachments: vec![AttachmentPointer {
                attachment_identifier: Some(AttachmentIdentifier::CdnKey("ab/c+d".into())),
                content_type: Some("image/png".into()),
                file_name: Some("x.png".into()),
                size: Some(42),
                width: Some(10),
                height: Some(20),
                ..Default::default()
            }],
            ..Default::default()
        };
        let env = to_envelope(&dir(), &content(ContentBody::DataMessage(dm))).unwrap();
        assert_eq!(env["sourceNumber"], "+491111");
        assert_eq!(env["sourceUuid"], ALICE);
        assert_eq!(env["sourceName"], "Alice");
        assert_eq!(env["timestamp"], 1_700_000_000_000i64);
        let d = &env["dataMessage"];
        assert_eq!(d["message"], "hello world");
        assert_eq!(d["textStyle"], json!(["0:5:BOLD"]));
        assert_eq!(d["attachments"][0]["id"], "ab_c_d");
        assert_eq!(d["attachments"][0]["contentType"], "image/png");
        assert_eq!(d["attachments"][0]["size"], 42);
    }

    #[test]
    fn reaction_uses_binary_aci() {
        let dm = DataMessage {
            reaction: Some(Reaction {
                emoji: Some("👍".into()),
                remove: Some(false),
                target_author_aci_binary: Some(Uuid::parse_str(ALICE).unwrap().as_bytes().to_vec()),
                target_sent_timestamp: Some(5),
                ..Default::default()
            }),
            ..Default::default()
        };
        let env = to_envelope(&dir(), &content(ContentBody::DataMessage(dm))).unwrap();
        let r = &env["dataMessage"]["reaction"];
        assert_eq!(r["targetAuthorNumber"], "+491111");
        assert_eq!(r["targetAuthorUuid"], ALICE);
        assert_eq!(r["targetSentTimestamp"], 5);
        assert_eq!(r["isRemove"], false);
    }

    #[test]
    fn pin_and_unpin_durations() {
        let dir = dir();
        let alice = Uuid::parse_str(ALICE).unwrap().as_bytes().to_vec();
        let pin_seconds = DataMessage {
            pin_message: Some(PinMessage {
                target_author_aci_binary: Some(alice.clone()),
                target_sent_timestamp: Some(5),
                pin_duration: Some(PinDuration::PinDurationSeconds(604_800)),
            }),
            ..Default::default()
        };
        let env = to_envelope(&dir, &content(ContentBody::DataMessage(pin_seconds))).unwrap();
        let p = &env["dataMessage"]["pinMessage"];
        assert_eq!(p["targetAuthorNumber"], "+491111");
        assert_eq!(p["targetAuthorUuid"], ALICE);
        assert_eq!(p["targetSentTimestamp"], 5);
        assert_eq!(p["pinDurationSeconds"], 604800);

        let pin_forever = DataMessage {
            pin_message: Some(PinMessage {
                target_author_aci_binary: Some(alice.clone()),
                target_sent_timestamp: Some(6),
                pin_duration: Some(PinDuration::PinDurationForever(true)),
            }),
            ..Default::default()
        };
        let env = to_envelope(&dir, &content(ContentBody::DataMessage(pin_forever))).unwrap();
        assert_eq!(env["dataMessage"]["pinMessage"]["pinDurationSeconds"], -1);

        // No duration given: "unspecified" (0), like signal-cli reports it.
        let pin_plain = DataMessage {
            pin_message: Some(PinMessage {
                target_author_aci_binary: Some(alice.clone()),
                target_sent_timestamp: Some(7),
                ..Default::default()
            }),
            ..Default::default()
        };
        let env = to_envelope(&dir, &content(ContentBody::DataMessage(pin_plain))).unwrap();
        assert_eq!(env["dataMessage"]["pinMessage"]["pinDurationSeconds"], 0);

        let unpin = DataMessage {
            unpin_message: Some(UnpinMessage {
                target_author_aci_binary: Some(alice),
                target_sent_timestamp: Some(5),
            }),
            ..Default::default()
        };
        let env = to_envelope(&dir, &content(ContentBody::DataMessage(unpin))).unwrap();
        let u = &env["dataMessage"]["unpinMessage"];
        assert_eq!(u["targetAuthorUuid"], ALICE);
        assert_eq!(u["targetSentTimestamp"], 5);
        assert!(u.get("pinDurationSeconds").is_none());
    }

    #[test]
    fn receipt_and_typing() {
        let receipt = ReceiptMessage { r#type: Some(ReceiptType::Read as i32), timestamp: vec![1, 2] };
        let env = to_envelope(&dir(), &content(ContentBody::ReceiptMessage(receipt))).unwrap();
        assert_eq!(env["receiptMessage"]["isRead"], true);
        assert_eq!(env["receiptMessage"]["timestamps"], json!([1, 2]));

        let typing = TypingMessage { timestamp: Some(1), action: Some(Action::Stopped as i32), group_id: Some(vec![1, 2, 3]) };
        let env = to_envelope(&dir(), &content(ContentBody::TypingMessage(typing))).unwrap();
        assert_eq!(env["typingMessage"]["action"], "STOPPED");
        assert_eq!(env["typingMessage"]["groupId"], "AQID");
    }

    #[test]
    fn poll_create_vote_and_terminate() {
        let create = DataMessage {
            poll_create: Some(PollCreate {
                question: Some("Where to eat?".into()),
                allow_multiple: Some(true),
                options: vec!["Pizza".into(), "Sushi".into()],
            }),
            timestamp: Some(1_700_000_000_000),
            ..Default::default()
        };
        let env = to_envelope(&dir(), &content(ContentBody::DataMessage(create))).unwrap();
        let d = &env["dataMessage"];
        assert_eq!(d["pollCreate"]["question"], "Where to eat?");
        assert_eq!(d["pollCreate"]["allowMultiple"], true);
        assert_eq!(d["pollCreate"]["options"], json!(["Pizza", "Sushi"]));

        let vote = DataMessage {
            poll_vote: Some(PollVote {
                target_author_aci_binary: Some(Uuid::parse_str(ALICE).unwrap().as_bytes().to_vec()),
                target_sent_timestamp: Some(5),
                option_indexes: vec![1],
                vote_count: Some(2),
            }),
            timestamp: Some(1_700_000_000_000),
            ..Default::default()
        };
        let env = to_envelope(&dir(), &content(ContentBody::DataMessage(vote))).unwrap();
        let v = &env["dataMessage"]["pollVote"];
        assert_eq!(v["authorNumber"], "+491111");
        assert_eq!(v["authorUuid"], ALICE);
        assert_eq!(v["targetSentTimestamp"], 5);
        assert_eq!(v["optionIndexes"], json!([1]));
        assert_eq!(v["voteCount"], 2);

        // A vote without a voteCount (older sender) is reported as the first vote.
        let plain_vote = DataMessage {
            poll_vote: Some(PollVote {
                target_author_aci_binary: Some(Uuid::parse_str(ALICE).unwrap().as_bytes().to_vec()),
                target_sent_timestamp: Some(6),
                ..Default::default()
            }),
            timestamp: Some(1_700_000_000_000),
            ..Default::default()
        };
        let env = to_envelope(&dir(), &content(ContentBody::DataMessage(plain_vote))).unwrap();
        let v = &env["dataMessage"]["pollVote"];
        assert_eq!(v["optionIndexes"], json!([]));
        assert_eq!(v["voteCount"], 0);

        let terminate = DataMessage {
            poll_terminate: Some(PollTerminate { target_sent_timestamp: Some(5) }),
            timestamp: Some(1_700_000_000_000),
            ..Default::default()
        };
        let env = to_envelope(&dir(), &content(ContentBody::DataMessage(terminate))).unwrap();
        assert_eq!(env["dataMessage"]["pollTerminate"]["targetSentTimestamp"], 5);
    }

    #[test]
    fn contact_card_with_avatar() {
    let card = DataMessage {
        contact: vec![Contact {
            name: Some(ContactName { given_name: Some("Alice".into()), ..Default::default() }),
            number: vec![ContactPhone { value: Some("+49111".into()), ..Default::default() }],
            avatar: Some(ContactAvatar {
                avatar: Some(AttachmentPointer {
                    attachment_identifier: Some(AttachmentIdentifier::CdnId(987654321)),
                    content_type: Some("image/png".into()),
                    ..Default::default()
                }),
                is_profile: None,
            }),
            ..Default::default()
        }],
        timestamp: Some(1_700_000_000_000),
        ..Default::default()
    };
        let env = to_envelope(&dir(), &content(ContentBody::DataMessage(card))).unwrap();
        let c = &env["dataMessage"]["contacts"][0];
        assert_eq!(c["name"], "Alice");
        assert_eq!(c["number"], "+49111");
        assert_eq!(c["avatar"]["contentType"], "image/png");
        assert_eq!(c["avatar"]["id"], "987654321");
        assert_eq!(env["dataMessage"]["message"], Value::Null);
    }

    #[test]
    fn sync_sent_edit() {
        let sent = Sent {
            destination_service_id: Some(ALICE.into()),
            timestamp: Some(9),
            edit_message: Some(EditMessage {
                target_sent_timestamp: Some(7),
                data_message: Some(DataMessage { body: Some("fixed".into()), timestamp: Some(9), ..Default::default() }),
            }),
            ..Default::default()
        };
        let sync = SyncMessage { content: Some(SyncContent::Sent(sent)), ..Default::default() };
        let env = to_envelope(&dir(), &content(ContentBody::SynchronizeMessage(sync))).unwrap();
        let s = &env["syncMessage"]["sentMessage"];
        assert_eq!(s["destinationNumber"], "+491111");
        assert_eq!(s["editMessage"]["targetSentTimestamp"], 7);
        assert_eq!(s["editMessage"]["dataMessage"]["message"], "fixed");
    }

    #[test]
    fn group_id_is_stable_base64() {
        let id = group_id(&[7u8; 32]).unwrap();
        assert_eq!(BASE64_STANDARD.decode(&id).unwrap().len(), 32);
        assert_eq!(group_id(&[7u8; 32]), Some(id));
        assert_eq!(group_id(&[1u8; 3]), None);
    }
}
