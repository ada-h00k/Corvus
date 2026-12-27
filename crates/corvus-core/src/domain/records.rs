//! The JSON records of the encrypted history store.
//!
//! `src/Records.cpp` used to build every record by hand and read it back — the
//! file format of the history lived in C++, next to the widgets, and a change
//! there could corrupt a history that an older build then failed to open. The
//! format is here now: one record type per file, one reader, both unit tested.
//!
//! The store's on-disk shape (see `history-store/include/history_store.h`) is
//! deliberately compact, because it is written on every message and encrypted
//! as a whole:
//!
//! | tag | meaning |
//! | --- | --- |
//! | `m` | a message |
//! | `u` | new extras for an existing message (`(ts, au)` identifies it) |
//! | `r` | reaction |
//! | `pv` | one poll vote |
//! | `pi` | a pin |
//! | `a` / `b` / `k` / `e` / `j` | conversation state: archive, block, mute, timer, declined |
//! | `n` / `p` | learnt display name / local nickname |
//!
//! A message carries its optional parts in `d` ("extras"): a quote, attachments,
//! a link preview, a poll, a contact card, the edit state, receipts, and the
//! flags of a deleted or view-once message. Older builds ignore what they do not
//! know, which is why an edit is an `u` record with an `ed` extra rather than a
//! record type of its own.
//!
//! Between the widget side and this module a message crosses as JSON
//! (`Message::from_json`/`to_json`), because `QList<Message>` has no CXX-Qt
//! mapping. That is an adapter cost paid once per record, not per accessor.

use serde_json::{json, Map, Value};

/// Thumbnails of all attachments of one message share one record; a record that
/// outgrows the store's limit could be written but never read back (the file
/// would fail to open), so the previews are capped well below it.
const MAX_THUMB_BASE64_PER_RECORD: usize = 8 * 1024 * 1024;

#[derive(Default, Clone)]
pub struct TextStyle {
    pub start: i32,
    pub length: i32,
    pub style: String,
}

#[derive(Default, Clone)]
pub struct Mention {
    pub start: i32,
    pub length: i32,
    pub uuid: String,
}

#[derive(Default, Clone)]
pub struct Attachment {
    pub id: String,
    pub content_type: String,
    pub filename: String,
    pub path: String,
    pub size: i64,
    pub width: i32,
    pub height: i32,
    /// Base64 of the preview image.
    pub thumb: String,
}

#[derive(Default, Clone)]
pub struct Quote {
    pub valid: bool,
    pub id: i64,
    pub author_key: String,
    pub text: String,
    pub attachment_note: String,
}

#[derive(Default, Clone)]
pub struct LinkPreview {
    pub url: String,
    pub title: String,
    pub description: String,
    pub image_id: String,
    pub image_content_type: String,
    pub image_filename: String,
    pub image_size: i64,
    /// Base64 of the cached image.
    pub image_thumb: String,
}

#[derive(Default, Clone)]
pub struct Poll {
    pub question: String,
    pub options: Vec<String>,
    pub allow_multiple: bool,
    pub terminated: bool,
}

#[derive(Default, Clone)]
pub struct Receipt {
    pub status: i32,
    pub delivered_at_ms: i64,
    pub read_at_ms: i64,
}

/// One message as the widget side knows it (see `src/Model.h`).
#[derive(Default, Clone)]
pub struct Message {
    pub ts: i64,
    pub sender: String,
    pub text: String,
    pub outgoing: bool,
    pub author_key: String,
    pub order_ts: i64,
    pub receipt_status: i32,
    pub edit_ts: i64,
    pub edit_count: i32,
    pub expires_in_seconds: i32,
    pub expiration_start_ms: i64,
    pub deleted: bool,
    pub view_once: bool,
    pub view_once_viewed: bool,
    pub view_once_expired: bool,
    pub has_poll: bool,
    pub has_contact: bool,
    pub text_styles: Vec<TextStyle>,
    pub mentions: Vec<Mention>,
    pub recipient_receipts: Vec<(String, Receipt)>,
    pub quote: Quote,
    pub link_preview: LinkPreview,
    pub attachments: Vec<Attachment>,
    pub poll: Poll,
    pub contact_name: String,
    pub contact_number: String,
    pub contact_uuid: String,
    pub contact_avatar_id: String,
    pub contact_avatar: String,
}

impl Message {
    /// Reads the JSON the widget side sends.
    pub fn from_json(value: &Value) -> Message {
        let o = object(value);
        let mut message = Message {
            ts: long(o.get("ts")),
            sender: text(o.get("sender")).to_owned(),
            text: text(o.get("text")).to_owned(),
            outgoing: boolean(o.get("outgoing")),
            author_key: text(o.get("authorKey")).to_owned(),
            order_ts: long(o.get("orderTs")),
            receipt_status: int(o.get("receiptStatus")),
            edit_ts: long(o.get("editTs")),
            edit_count: int(o.get("editCount")),
            expires_in_seconds: int(o.get("expiresInSeconds")),
            expiration_start_ms: long(o.get("expirationStartMs")),
            deleted: boolean(o.get("deleted")),
            view_once: boolean(o.get("viewOnce")),
            view_once_viewed: boolean(o.get("viewOnceViewed")),
            view_once_expired: boolean(o.get("viewOnceExpired")),
            has_poll: boolean(o.get("hasPoll")),
            has_contact: boolean(o.get("hasContact")),
            contact_name: text(o.get("contactName")).to_owned(),
            contact_number: text(o.get("contactNumber")).to_owned(),
            contact_uuid: text(o.get("contactUuid")).to_owned(),
            contact_avatar_id: text(o.get("contactAvatarId")).to_owned(),
            contact_avatar: text(o.get("contactAvatar")).to_owned(),
            ..Message::default()
        };
        for value in array(o.get("textStyles")) {
            let style = object(value);
            message.text_styles.push(TextStyle {
                start: int(style.get("start")),
                length: int(style.get("length")),
                style: text(style.get("style")).to_owned(),
            });
        }
        for value in array(o.get("mentions")) {
            let mention = object(value);
            message.mentions.push(Mention {
                start: int(mention.get("start")),
                length: int(mention.get("length")),
                uuid: text(mention.get("uuid")).to_owned(),
            });
        }
        for value in array(o.get("attachments")) {
            let a = object(value);
            message.attachments.push(Attachment {
                id: text(a.get("id")).to_owned(),
                content_type: text(a.get("contentType")).to_owned(),
                filename: text(a.get("filename")).to_owned(),
                path: text(a.get("path")).to_owned(),
                size: long(a.get("size")),
                width: int(a.get("width")),
                height: int(a.get("height")),
                thumb: text(a.get("thumb")).to_owned(),
            });
        }
        let receipts = object_of(o.get("recipientReceipts"));
        for (key, value) in receipts {
            let receipt = object(value);
            message.recipient_receipts.push((
                key.clone(),
                Receipt {
                    status: int(receipt.get("status")),
                    delivered_at_ms: long(receipt.get("deliveredAtMs")),
                    read_at_ms: long(receipt.get("readAtMs")),
                },
            ));
        }
        let quote = object_of(o.get("quote"));
        message.quote = Quote {
            valid: boolean(quote.get("valid")),
            id: long(quote.get("id")),
            author_key: text(quote.get("authorKey")).to_owned(),
            text: text(quote.get("text")).to_owned(),
            attachment_note: text(quote.get("attachmentNote")).to_owned(),
        };
        let preview = object_of(o.get("linkPreview"));
        message.link_preview = LinkPreview {
            url: text(preview.get("url")).to_owned(),
            title: text(preview.get("title")).to_owned(),
            description: text(preview.get("description")).to_owned(),
            image_id: text(preview.get("imageId")).to_owned(),
            image_content_type: text(preview.get("imageContentType")).to_owned(),
            image_filename: text(preview.get("imageFilename")).to_owned(),
            image_size: long(preview.get("imageSize")),
            image_thumb: text(preview.get("imageThumb")).to_owned(),
        };
        let poll = object_of(o.get("poll"));
        message.poll = Poll {
            question: text(poll.get("question")).to_owned(),
            options: array(poll.get("options")).iter().map(|v| text(Some(v)).to_owned()).collect(),
            allow_multiple: boolean(poll.get("allowMultiple")),
            terminated: boolean(poll.get("terminated")),
        };
        message
    }

    /// The shape the widget side reads back.
    pub fn to_json(&self) -> Value {
        let mut receipts = Map::new();
        for (key, receipt) in &self.recipient_receipts {
            receipts.insert(
                key.clone(),
                json!({
                    "status": receipt.status,
                    "deliveredAtMs": receipt.delivered_at_ms,
                    "readAtMs": receipt.read_at_ms,
                }),
            );
        }
        json!({
            "ts": self.ts,
            "sender": self.sender,
            "text": self.text,
            "outgoing": self.outgoing,
            "authorKey": self.author_key,
            "orderTs": self.order_ts,
            "receiptStatus": self.receipt_status,
            "editTs": self.edit_ts,
            "editCount": self.edit_count,
            "expiresInSeconds": self.expires_in_seconds,
            "expirationStartMs": self.expiration_start_ms,
            "deleted": self.deleted,
            "viewOnce": self.view_once,
            "viewOnceViewed": self.view_once_viewed,
            "viewOnceExpired": self.view_once_expired,
            "hasPoll": self.has_poll,
            "hasContact": self.has_contact,
            "contactName": self.contact_name,
            "contactNumber": self.contact_number,
            "contactUuid": self.contact_uuid,
            "contactAvatarId": self.contact_avatar_id,
            "contactAvatar": self.contact_avatar,
            "textStyles": self.text_styles.iter().map(|s| json!({
                "start": s.start, "length": s.length, "style": s.style
            })).collect::<Vec<_>>(),
            "mentions": self.mentions.iter().map(|m| json!({
                "start": m.start, "length": m.length, "uuid": m.uuid
            })).collect::<Vec<_>>(),
            "attachments": self.attachments.iter().map(|a| json!({
                "id": a.id, "contentType": a.content_type, "filename": a.filename,
                "path": a.path, "size": a.size, "width": a.width, "height": a.height,
                "thumb": a.thumb
            })).collect::<Vec<_>>(),
            "recipientReceipts": receipts,
            "quote": {
                "valid": self.quote.valid,
                "id": self.quote.id,
                "authorKey": self.quote.author_key,
                "text": self.quote.text,
                "attachmentNote": self.quote.attachment_note,
            },
            "linkPreview": {
                "url": self.link_preview.url,
                "title": self.link_preview.title,
                "description": self.link_preview.description,
                "imageId": self.link_preview.image_id,
                "imageContentType": self.link_preview.image_content_type,
                "imageFilename": self.link_preview.image_filename,
                "imageSize": self.link_preview.image_size,
                "imageThumb": self.link_preview.image_thumb,
            },
            "poll": {
                "question": self.poll.question,
                "options": self.poll.options,
                "allowMultiple": self.poll.allow_multiple,
                "terminated": self.poll.terminated,
            },
        })
    }
}

// ---- the record builders ---------------------------------------------------

/// The record of a message, including everything it carries.
pub fn message(conv: &str, message: &Message) -> Value {
    let mut extras = Map::new();
    if message.order_ts > 0 {
        extras.insert("ot".into(), json!(message.order_ts));
    }
    if message.deleted {
        extras.insert("dl".into(), json!(true)); // placeholder only: no quote, attachments or edit state
    }
    if message.expires_in_seconds > 0 {
        extras.insert("ex".into(), json!(message.expires_in_seconds));
        extras.insert("es".into(), json!(message.expiration_start_ms));
    }
    if super::model::link_preview_is_valid(&message.link_preview.url, &message.link_preview.title)
        && !message.deleted
    {
        extras.insert("lp".into(), link_preview_to_json(&message.link_preview));
    }
    if message.outgoing && message.receipt_status > 0 {
        extras.insert("rs".into(), json!(message.receipt_status));
    }
    if message.outgoing && !message.recipient_receipts.is_empty() {
        extras.insert("rr".into(), receipts_to_json(&message.recipient_receipts));
    }
    if message.view_once {
        extras.insert("vo".into(), json!(true));
        if message.view_once_viewed {
            extras.insert("vv".into(), json!(true));
        }
        if message.view_once_expired {
            extras.insert("ve".into(), json!(true));
        }
    }
    if message.quote.valid && !message.deleted {
        extras.insert(
            "q".into(),
            json!({
                "id": message.quote.id,
                "a": message.quote.author_key,
                "t": message.quote.text,
                "n": message.quote.attachment_note,
            }),
        );
    }
    if message.has_poll && !message.deleted {
        extras.insert("pl".into(), poll_to_json(&message.poll));
        if message.poll.terminated {
            extras.insert("pt".into(), json!(true));
        }
    }
    if message.has_contact && !message.deleted {
        let mut card = json!({
            "n": message.contact_name,
            "num": message.contact_number,
        });
        if !message.contact_uuid.is_empty() {
            card["u"] = json!(message.contact_uuid);
        }
        if !message.contact_avatar_id.is_empty() {
            card["av"] = json!(message.contact_avatar_id);
        }
        if !message.contact_avatar.is_empty() {
            card["avb"] = json!(message.contact_avatar);
        }
        extras.insert("cc".into(), card);
    }
    // Never keep sent or consumed View Once media in the local history: for an
    // unopened incoming item only the opaque attachment reference is persisted.
    let keep_view_once_ref =
        !message.view_once || (!message.outgoing && !message.view_once_viewed && !message.view_once_expired);
    if !message.attachments.is_empty() && !message.deleted && keep_view_once_ref {
        let mut attachments: Vec<Attachment> = message.attachments.clone();
        if message.view_once {
            for attachment in &mut attachments {
                attachment.thumb.clear();
                attachment.path.clear();
            }
        }
        extras.insert("at".into(), attachments_to_json(&attachments));
    }
    if !message.text_styles.is_empty() && !message.deleted {
        extras.insert("st".into(), text_styles_to_json(&message.text_styles));
    }
    if !message.mentions.is_empty() && !message.deleted {
        extras.insert("mn".into(), mentions_to_json(&message.mentions));
    }
    if message.edit_count > 0 && !message.deleted {
        extras.insert("ed".into(), edit_to_json(message));
    }

    let mut record = Map::new();
    record.insert("t".into(), json!("m"));
    record.insert("c".into(), json!(conv));
    record.insert("ts".into(), json!(message.ts));
    record.insert("s".into(), json!(message.sender));
    record.insert("x".into(), json!(if message.deleted { "" } else { &message.text }));
    record.insert("o".into(), json!(message.outgoing));
    record.insert("au".into(), json!(message.author_key));
    if !extras.is_empty() {
        record.insert("d".into(), Value::Object(extras));
    }
    Value::Object(record)
}

/// An edit: an update record with the `ed` extra (and an empty `lp`, which
/// clears the preview the edit replaced). Older builds ignore `ed`.
pub fn edit(conv: &str, message: &Message) -> Value {
    update(
        conv,
        message,
        json!({"ed": edit_to_json(message), "lp": json!({})}),
    )
}

/// Marks a message as deleted for everyone.
pub fn deletion(conv: &str, message: &Message) -> Value {
    update(conv, message, json!({"dl": true}))
}

/// The disappearing-message timer of a message.
pub fn expiration_update(conv: &str, message: &Message) -> Value {
    update(
        conv,
        message,
        json!({"ex": message.expires_in_seconds, "es": message.expiration_start_ms}),
    )
}

/// Replaces the attachments (and their previews) of a message.
pub fn attachments_update(conv: &str, message: &Message) -> Value {
    update(conv, message, json!({"at": attachments_to_json(&message.attachments)}))
}

/// Replaces the link preview of a message (e.g. once its image was fetched).
pub fn link_preview_update(conv: &str, message: &Message) -> Value {
    update(conv, message, json!({"lp": link_preview_to_json(&message.link_preview)}))
}

/// A View Once item was opened or expired: its attachment reference goes away.
pub fn view_once_update(conv: &str, message: &Message) -> Value {
    update(
        conv,
        message,
        json!({"vv": message.view_once_viewed, "ve": message.view_once_expired, "at": []}),
    )
}

/// Delivery/read state of our own message.
pub fn receipt_status_update(conv: &str, message: &Message) -> Value {
    let bounded = message.receipt_status.clamp(0, 2);
    let mut extras = json!({"rs": bounded});
    if !message.recipient_receipts.is_empty() {
        extras["rr"] = receipts_to_json(&message.recipient_receipts);
    }
    update(conv, message, extras)
}

/// The author ended a poll early.
pub fn poll_terminate(conv: &str, message: &Message) -> Value {
    update(conv, message, json!({"pt": true}))
}

/// Conversation state records. They carry no message, just one value.
pub fn archive(conv: &str, archived: bool, sig_archived: bool) -> Value {
    json!({"t": "a", "c": conv, "v": archived, "s": sig_archived})
}

pub fn blocked(conv: &str, blocked: bool) -> Value {
    json!({"t": "b", "c": conv, "v": blocked})
}

pub fn request_declined(conv: &str) -> Value {
    json!({"t": "j", "c": conv})
}

pub fn mute(conv: &str, muted: bool) -> Value {
    json!({"t": "k", "c": conv, "v": muted})
}

pub fn expiration(conv: &str, seconds: i32) -> Value {
    json!({"t": "e", "c": conv, "v": seconds})
}

pub fn name(conv: &str, name: &str) -> Value {
    json!({"t": "n", "c": conv, "n": name})
}

pub fn nickname(conv: &str, nickname: &str) -> Value {
    json!({"t": "p", "c": conv, "n": nickname})
}

/// One vote on a poll: `(ts, au)` is the poll message, `by` the voter, `oi` the
/// chosen option indexes (empty takes the vote back), `vc` the per-voter
/// sequence number and `vt` the timestamp of the vote.
pub fn poll_vote(
    conv: &str,
    ts: i64,
    author: &str,
    by: &str,
    option_indexes: &[i32],
    vote_count: i64,
    vote_ts: i64,
) -> Value {
    json!({
        "t": "pv", "c": conv, "ts": ts, "au": author, "by": by,
        "oi": option_indexes, "vc": vote_count, "vt": vote_ts
    })
}

pub fn reaction(conv: &str, ts: i64, author: &str, by: &str, emoji: &str) -> Value {
    json!({"t": "r", "c": conv, "ts": ts, "au": author, "by": by, "e": emoji})
}

/// A pin (`rm` = false) or the removal of one; `d` is the duration in seconds
/// (-1 = forever).
pub fn pin(
    conv: &str,
    ts: i64,
    author: &str,
    by: &str,
    pinned_at_ms: i64,
    duration_seconds: i64,
    removed: bool,
) -> Value {
    let mut record = json!({
        "t": "pi", "c": conv, "ts": ts, "au": author, "by": by,
        "at": pinned_at_ms, "d": duration_seconds
    });
    if removed {
        record["rm"] = json!(true);
    }
    record
}

fn update(conv: &str, message: &Message, extras: Value) -> Value {
    json!({
        "t": "u",
        "c": conv,
        "ts": message.ts,
        "au": message.author_key,
        "d": extras,
    })
}

fn edit_to_json(message: &Message) -> Value {
    let mut edit = json!({"x": message.text, "et": message.edit_ts, "ec": message.edit_count});
    if !message.text_styles.is_empty() {
        edit["st"] = text_styles_to_json(&message.text_styles);
    }
    if !message.mentions.is_empty() {
        edit["mn"] = mentions_to_json(&message.mentions);
    }
    edit
}

fn text_styles_to_json(styles: &[TextStyle]) -> Value {
    Value::Array(
        styles
            .iter()
            .filter(|r| r.start >= 0 && r.length > 0 && !r.style.is_empty())
            .map(|r| json!(format!("{}:{}:{}", r.start, r.length, r.style)))
            .collect(),
    )
}

fn mentions_to_json(mentions: &[Mention]) -> Value {
    Value::Array(
        mentions
            .iter()
            .filter(|m| m.start >= 0 && m.length > 0)
            .map(|m| {
                let mut item = json!({"s": m.start, "l": m.length});
                if !m.uuid.is_empty() {
                    item["u"] = json!(m.uuid);
                }
                item
            })
            .collect(),
    )
}

fn receipts_to_json(receipts: &[(String, Receipt)]) -> Value {
    let mut object = Map::new();
    for (key, receipt) in receipts {
        object.insert(
            key.clone(),
            json!({
                "s": receipt.status.clamp(0, 2),
                "d": receipt.delivered_at_ms,
                "r": receipt.read_at_ms,
            }),
        );
    }
    Value::Object(object)
}

fn attachment_to_json(attachment: &Attachment) -> Value {
    let mut o = Map::new();
    if !attachment.id.is_empty() {
        o.insert("id".into(), json!(attachment.id));
    }
    if !attachment.content_type.is_empty() {
        o.insert("ct".into(), json!(attachment.content_type));
    }
    if !attachment.filename.is_empty() {
        o.insert("fn".into(), json!(attachment.filename));
    }
    if !attachment.path.is_empty() {
        o.insert("p".into(), json!(attachment.path));
    }
    if attachment.size > 0 {
        o.insert("sz".into(), json!(attachment.size));
    }
    if attachment.width > 0 {
        o.insert("w".into(), json!(attachment.width));
    }
    if attachment.height > 0 {
        o.insert("h".into(), json!(attachment.height));
    }
    if !attachment.thumb.is_empty() {
        o.insert("th".into(), json!(attachment.thumb));
    }
    Value::Object(o)
}

fn attachments_to_json(attachments: &[Attachment]) -> Value {
    // One record carries the previews of all attachments of a message; a
    // thumbnail of a noisy RGBA image is up to ~1.2 MB once base64 encoded, so
    // the ones that would push the record over the store's limit are dropped
    // (the first attachments keep theirs).
    let mut thumb_bytes = 0usize;
    Value::Array(
        attachments
            .iter()
            .map(|attachment| {
                let mut o = attachment_to_json(attachment);
                if let Some(thumb) = o.get("th").and_then(|value| value.as_str()) {
                    thumb_bytes += thumb.len();
                    if thumb_bytes > MAX_THUMB_BASE64_PER_RECORD {
                        o.as_object_mut().expect("an attachment is an object").remove("th");
                    }
                }
                o
            })
            .collect(),
    )
}

fn attachment_from_json(o: &Map<String, Value>) -> Attachment {
    Attachment {
        id: text(o.get("id")).to_owned(),
        content_type: text(o.get("ct")).to_owned(),
        filename: text(o.get("fn")).to_owned(),
        path: text(o.get("p")).to_owned(),
        size: long(o.get("sz")),
        width: int(o.get("w")),
        height: int(o.get("h")),
        thumb: text(o.get("th")).to_owned(),
    }
}

fn link_preview_to_json(preview: &LinkPreview) -> Value {
    let mut o = Map::new();
    if !preview.url.is_empty() {
        o.insert("u".into(), json!(preview.url));
    }
    if !preview.title.is_empty() {
        o.insert("t".into(), json!(preview.title));
    }
    if !preview.description.is_empty() {
        o.insert("d".into(), json!(preview.description));
    }
    if !preview.image_id.is_empty() {
        o.insert("id".into(), json!(preview.image_id));
    }
    if !preview.image_content_type.is_empty() {
        o.insert("ct".into(), json!(preview.image_content_type));
    }
    if !preview.image_filename.is_empty() {
        o.insert("fn".into(), json!(preview.image_filename));
    }
    if preview.image_size > 0 {
        o.insert("sz".into(), json!(preview.image_size));
    }
    if !preview.image_thumb.is_empty() {
        o.insert("th".into(), json!(preview.image_thumb));
    }
    Value::Object(o)
}

fn link_preview_from_json(o: &Map<String, Value>) -> LinkPreview {
    let preview = LinkPreview {
        url: text(o.get("u")).to_owned(),
        title: text(o.get("t")).to_owned(),
        description: text(o.get("d")).to_owned(),
        image_id: text(o.get("id")).to_owned(),
        image_content_type: text(o.get("ct")).to_owned(),
        image_filename: text(o.get("fn")).to_owned(),
        image_size: long(o.get("sz")),
        image_thumb: text(o.get("th")).to_owned(),
    };
    if !super::model::link_preview_is_valid(&preview.url, &preview.title) {
        return LinkPreview::default();
    }
    preview
}

fn poll_to_json(poll: &Poll) -> Value {
    json!({"q": poll.question, "m": poll.allow_multiple, "o": poll.options})
}

fn poll_from_json(o: &Map<String, Value>) -> Poll {
    Poll {
        question: text(o.get("q")).to_owned(),
        allow_multiple: boolean(o.get("m")),
        options: array(o.get("o")).iter().map(|v| text(Some(v)).to_owned()).collect(),
        terminated: false,
    }
}

fn text_styles_from_json(values: &[Value]) -> Vec<TextStyle> {
    let mut styles = Vec::new();
    for value in values {
        let text_value = text(Some(value));
        let parts: Vec<&str> = text_value.split(':').collect();
        if parts.len() != 3 {
            continue;
        }
        let (Ok(start), Ok(length)) = (parts[0].parse::<i32>(), parts[1].parse::<i32>()) else {
            continue;
        };
        if start >= 0 && length > 0 && !parts[2].is_empty() {
            styles.push(TextStyle { start, length, style: parts[2].to_owned() });
        }
    }
    styles
}

fn mentions_from_json(values: &[Value]) -> Vec<Mention> {
    let mut mentions = Vec::new();
    for value in values {
        let o = object(value);
        let start = int(o.get("s"));
        let length = int(o.get("l"));
        if start >= 0 && length > 0 {
            mentions.push(Mention { start, length, uuid: text(o.get("u")).to_owned() });
        }
    }
    mentions
}

fn receipts_from_json(o: &Map<String, Value>) -> Vec<(String, Receipt)> {
    let mut receipts = Vec::new();
    for (key, value) in o {
        if key.is_empty() {
            continue;
        }
        let receipt = object(value);
        receipts.push((
            key.clone(),
            Receipt {
                status: int(receipt.get("s")).clamp(0, 2),
                delivered_at_ms: long(receipt.get("d")),
                read_at_ms: long(receipt.get("r")),
            },
        ));
    }
    receipts
}

// ---- reading the history back ---------------------------------------------

/// A message out of its record (including the extras of later `u` records).
pub fn message_from_record(record: &Value) -> Message {
    let o = object(record);
    let mut message = Message {
        ts: long(o.get("ts")),
        sender: text(o.get("s")).to_owned(),
        text: text(o.get("x")).to_owned(),
        outgoing: boolean(o.get("o")),
        author_key: text(o.get("au")).to_owned(),
        ..Message::default()
    };
    apply_extras(&mut message, o.get("d").unwrap_or(&Value::Null));
    message
}

/// Merges one extras object into a message, in the same order the records were
/// written. `dl` comes last: a deleted message wins over anything else in the
/// same record.
pub fn apply_extras(message: &mut Message, extras: &Value) {
    let d = object(extras);
    if d.is_empty() {
        return;
    }
    if d.contains_key("ot") {
        message.order_ts = long(d.get("ot"));
    }
    if d.contains_key("rs") && message.outgoing {
        message.receipt_status = int(d.get("rs")).clamp(0, 2);
    }
    if d.contains_key("rr") && message.outgoing {
        message.recipient_receipts = receipts_from_json(object_of(d.get("rr")));
    }
    if let Some(q) = d.get("q").map(|v| object(v)) {
        message.quote = Quote {
            valid: true,
            id: long(q.get("id")),
            author_key: text(q.get("a")).to_owned(),
            text: text(q.get("t")).to_owned(),
            attachment_note: text(q.get("n")).to_owned(),
        };
    }
    if let Some(e) = d.get("ed").map(|v| object(v)) {
        if e.contains_key("x") {
            message.text = text(e.get("x")).to_owned();
        }
        if e.contains_key("st") {
            message.text_styles = text_styles_from_json(array(e.get("st")));
        }
        if e.contains_key("mn") {
            message.mentions = mentions_from_json(array(e.get("mn")));
        }
        message.edit_ts = long(e.get("et"));
        message.edit_count = int(e.get("ec"));
    }
    if d.contains_key("ex") {
        message.expires_in_seconds = int(d.get("ex"));
        message.expiration_start_ms = long(d.get("es"));
    }
    if let Some(preview) = d.get("lp") {
        message.link_preview = link_preview_from_json(object(preview));
    }
    if let Some(poll) = d.get("pl") {
        message.has_poll = true;
        message.poll = poll_from_json(object(poll));
    }
    if let Some(terminated) = d.get("pt") {
        message.poll.terminated = boolean(Some(terminated));
    }
    if let Some(card) = d.get("cc").map(|v| object(v)) {
        message.has_contact = true;
        message.contact_name = text(card.get("n")).to_owned();
        message.contact_number = text(card.get("num")).to_owned();
        message.contact_uuid = text(card.get("u")).to_owned();
        message.contact_avatar_id = text(card.get("av")).to_owned();
        message.contact_avatar = text(card.get("avb")).to_owned();
    }
    if let Some(view_once) = d.get("vo") {
        message.view_once = boolean(Some(view_once));
    }
    if let Some(viewed) = d.get("vv") {
        message.view_once_viewed = boolean(Some(viewed));
    }
    if let Some(expired) = d.get("ve") {
        message.view_once_expired = boolean(Some(expired));
    }
    if let Some(styles) = d.get("st") {
        message.text_styles = text_styles_from_json(array(Some(styles)));
    }
    if let Some(mentions) = d.get("mn") {
        message.mentions = mentions_from_json(array(Some(mentions)));
    }
    if let Some(attachments) = d.get("at") {
        message.attachments = array(Some(attachments)).iter().map(|v| attachment_from_json(object(v))).collect();
    }
    if message.view_once && (message.view_once_viewed || message.view_once_expired) {
        message.attachments.clear();
    }
    if boolean(d.get("dl")) {
        message.deleted = true;
        message.text.clear();
        message.text_styles.clear();
        message.mentions.clear();
        message.attachments.clear();
        message.quote = Quote::default();
        message.link_preview = LinkPreview::default();
        message.has_poll = false;
        message.poll = Poll::default();
        message.has_contact = false;
        message.contact_name.clear();
        message.contact_number.clear();
        message.contact_avatar_id.clear();
        message.contact_avatar.clear();
        message.view_once = false;
        message.view_once_viewed = false;
        message.view_once_expired = false;
    }
}

// ---- JSON accessors -------------------------------------------------------

pub(super) fn object(value: &Value) -> &Map<String, Value> {
    match value {
        Value::Object(o) => o,
        _ => empty_object(),
    }
}

fn object_of(value: Option<&Value>) -> &Map<String, Value> {
    match value {
        Some(value) => object(value),
        None => empty_object(),
    }
}

fn empty_object() -> &'static Map<String, Value> {
    static EMPTY: std::sync::OnceLock<Map<String, Value>> = std::sync::OnceLock::new();
    EMPTY.get_or_init(Map::new)
}

fn array(value: Option<&Value>) -> &[Value] {
    match value {
        Some(Value::Array(values)) => values,
        _ => &[],
    }
}

fn text(value: Option<&Value>) -> &str {
    match value {
        Some(Value::String(text)) => text,
        _ => "",
    }
}

fn boolean(value: Option<&Value>) -> bool {
    matches!(value, Some(Value::Bool(true)))
}

fn long(value: Option<&Value>) -> i64 {
    match value {
        Some(Value::Number(number)) => number.as_i64().or_else(|| number.as_f64().map(|f| f as i64)).unwrap_or(0),
        Some(Value::String(text)) => text.trim().parse().unwrap_or(0),
        _ => 0,
    }
}

fn int(value: Option<&Value>) -> i32 {
    match value {
        Some(Value::Number(number)) => number
            .as_i64()
            .map(|v| v.clamp(i32::MIN as i64, i32::MAX as i64) as i32)
            .or_else(|| number.as_f64().map(|f| f as i32))
            .unwrap_or(0),
        Some(Value::String(text)) => text.trim().parse().unwrap_or(0),
        _ => 0,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn message_with_text(text: &str) -> Message {
        Message { ts: 1_700_000_000_000, sender: "Alice".into(), text: text.into(), author_key: "+49111".into(), ..Message::default() }
    }

    #[test]
    fn a_message_survives_a_round_trip_through_its_record() {
        let mut msg = message_with_text("hello");
        msg.text_styles = vec![TextStyle { start: 0, length: 5, style: "BOLD".into() }];
        msg.mentions = vec![Mention { start: 0, length: 5, uuid: "peer".into() }];
        msg.attachments = vec![Attachment {
            id: "a1".into(),
            content_type: "image/png".into(),
            filename: "x.png".into(),
            path: "/tmp/x.png".into(),
            size: 12,
            width: 3,
            height: 4,
            thumb: "dGh1bWI=".into(),
        }];
        msg.quote = Quote { valid: true, id: 5, author_key: "peer".into(), text: "q".into(), attachment_note: "image/png".into() };
        msg.link_preview = LinkPreview {
            url: "https://example.com".into(),
            title: "Title".into(),
            description: "d".into(),
            image_id: "img".into(),
            image_content_type: "image/jpeg".into(),
            image_filename: "i.jpg".into(),
            image_size: 99,
            image_thumb: "aW1n".into(),
        };
        msg.order_ts = 42;
        msg.expires_in_seconds = 3600;
        msg.expiration_start_ms = 7;

        let record = message("c", &msg);
        assert_eq!(record["t"], json!("m"));
        assert_eq!(record["c"], json!("c"));
        assert_eq!(record["x"], json!("hello"));
        assert_eq!(record["au"], json!("+49111"));

        let read = message_from_record(&record);
        assert_eq!(read.text, "hello");
        assert_eq!(read.ts, msg.ts);
        assert_eq!(read.order_ts, 42);
        assert_eq!(read.expires_in_seconds, 3600);
        assert_eq!(read.expiration_start_ms, 7);
        assert_eq!(read.text_styles.len(), 1);
        assert_eq!(read.text_styles[0].style, "BOLD");
        assert_eq!(read.mentions[0].uuid, "peer");
        assert_eq!(read.attachments[0].filename, "x.png");
        assert_eq!(read.attachments[0].thumb, "dGh1bWI=");
        assert_eq!(read.attachments[0].width, 3);
        assert!(read.quote.valid);
        assert_eq!(read.quote.attachment_note, "image/png");
        assert_eq!(read.link_preview.title, "Title");
        assert_eq!(read.link_preview.image_thumb, "aW1n");
    }

    #[test]
    fn receipts_are_only_persisted_for_our_own_messages() {
        let mut msg = message_with_text("x");
        msg.outgoing = true;
        msg.receipt_status = 2;
        msg.recipient_receipts = vec![("+49111".into(), Receipt { status: 2, delivered_at_ms: 1, read_at_ms: 2 })];
        assert_eq!(message("c", &msg)["d"]["rs"], json!(2));
        assert_eq!(message("c", &msg)["d"]["rr"]["+49111"]["s"], json!(2));

        msg.outgoing = false;
        let record = message("c", &msg);
        assert!(record["d"].get("rs").is_none());
        assert!(record["d"].get("rr").is_none());
    }

    #[test]
    fn a_deleted_message_keeps_nothing_but_the_placeholder() {
        let mut msg = message_with_text("secret");
        msg.deleted = true;
        msg.has_poll = true;
        msg.quote = Quote { valid: true, ..Quote::default() };
        msg.attachments = vec![Attachment::default()];
        msg.edit_count = 2;
        let record = message("c", &msg);
        assert_eq!(record["x"], json!(""), "the text of a deleted message is gone");
        assert_eq!(record["d"], json!({"dl": true}));
    }

    #[test]
    fn an_edit_is_an_update_record_that_clears_the_preview() {
        let mut msg = message_with_text("edited");
        msg.edit_count = 1;
        msg.edit_ts = 5;
        let record = edit("c", &msg);
        assert_eq!(record["t"], json!("u"));
        assert_eq!(record["d"]["ed"]["x"], json!("edited"));
        assert_eq!(record["d"]["ed"]["et"], json!(5));
        assert_eq!(record["d"]["ed"]["ec"], json!(1));
        assert_eq!(record["d"]["lp"], json!({}));

        let mut read = message_with_text("original");
        read.link_preview = LinkPreview { url: "https://example.com".into(), title: "T".into(), ..LinkPreview::default() };
        apply_extras(&mut read, &record["d"]);
        assert_eq!(read.text, "edited");
        assert_eq!(read.edit_count, 1);
        assert!(!crate::domain::model::link_preview_is_valid(&read.link_preview.url, &read.link_preview.title), "the edit cleared the preview");
    }

    #[test]
    fn view_once_media_never_reaches_the_history() {
        // An outgoing View Once item loses the media entirely.
        let mut msg = message_with_text("once");
        msg.outgoing = true;
        msg.view_once = true;
        msg.attachments = vec![Attachment { id: "a".into(), thumb: "dA==".into(), path: "/tmp/a".into(), ..Attachment::default() }];
        let record = message("c", &msg);
        assert!(record["d"].get("at").is_none(), "no attachment reference for sent View Once media");
        assert_eq!(record["d"]["vo"], json!(true));

        // An unopened incoming one keeps only the reference.
        msg.outgoing = false;
        let record = message("c", &msg);
        assert_eq!(record["d"]["at"][0]["id"], json!("a"));
        assert!(record["d"]["at"][0].get("th").is_none());
        assert!(record["d"]["at"][0].get("p").is_none());

        // Opened: the reference goes away, and so do the attachments on read.
        msg.view_once_viewed = true;
        let record = message("c", &msg);
        assert!(record["d"].get("at").is_none());
        let read = message_from_record(&record);
        assert!(read.attachments.is_empty());
        assert!(read.view_once);
    }

    #[test]
    fn thumbnails_of_a_huge_message_are_dropped_instead_of_breaking_the_record() {
        let big = "A".repeat(5 * 1024 * 1024);
        let mut msg = message_with_text("many images");
        msg.attachments = (0..3)
            .map(|i| Attachment { id: format!("a{i}"), thumb: big.clone(), ..Attachment::default() })
            .collect();
        let record = message("c", &msg);
        let attachments = record["d"]["at"].as_array().unwrap();
        assert!(attachments[0]["th"].as_str().is_some(), "the first keeps its preview");
        assert!(attachments[1].get("th").is_none(), "the one that would push the record over the limit loses its preview");
        assert!(attachments[2].get("th").is_none());
    }

    #[test]
    fn deletion_wins_over_everything_else_in_the_same_extras() {
        let extras = json!({
            "q": {"id": 1, "a": "x", "t": "quoted", "n": ""},
            "at": [{"id": "a"}],
            "pl": {"q": "poll", "o": ["a"], "m": true},
            "cc": {"n": "Bob", "num": "+49"},
            "vo": true,
            "dl": true
        });
        let mut msg = message_with_text("text");
        apply_extras(&mut msg, &extras);
        assert!(msg.deleted);
        assert!(msg.text.is_empty());
        assert!(msg.attachments.is_empty());
        assert!(!msg.quote.valid);
        assert!(!msg.has_poll);
        assert!(!msg.has_contact);
        assert!(!msg.view_once);
    }

    #[test]
    fn a_poll_and_a_contact_card_both_round_trip() {
        let mut msg = message_with_text("");
        msg.has_poll = true;
        msg.poll = Poll { question: "Tea?".into(), options: vec!["yes".into(), "no".into()], allow_multiple: true, terminated: true };
        msg.has_contact = true;
        msg.contact_name = "Bob".into();
        msg.contact_number = "+49333".into();
        msg.contact_uuid = "bob".into();
        msg.contact_avatar_id = "avatar".into();
        msg.contact_avatar = "YXZhdGFy".into();

        let record = message("c", &msg);
        assert_eq!(record["d"]["pl"]["q"], json!("Tea?"));
        assert_eq!(record["d"]["pl"]["o"], json!(["yes", "no"]));
        assert_eq!(record["d"]["pl"]["m"], json!(true));
        assert_eq!(record["d"]["pt"], json!(true));
        assert_eq!(record["d"]["cc"]["n"], json!("Bob"));
        assert_eq!(record["d"]["cc"]["av"], json!("avatar"));

        let read = message_from_record(&record);
        assert!(read.has_poll);
        assert!(read.poll.allow_multiple);
        assert!(read.poll.terminated);
        assert_eq!(read.poll.options, vec!["yes".to_string(), "no".to_string()]);
        assert!(read.has_contact);
        assert_eq!(read.contact_avatar, "YXZhdGFy");
    }

    #[test]
    fn the_small_records_keep_their_shape() {
        assert_eq!(reaction("c", 5, "au", "by", "👍"), json!({"t": "r", "c": "c", "ts": 5, "au": "au", "by": "by", "e": "👍"}));
        assert_eq!(
            poll_vote("c", 5, "au", "by", &[0, 1], 3, 9),
            json!({"t": "pv", "c": "c", "ts": 5, "au": "au", "by": "by", "oi": [0, 1], "vc": 3, "vt": 9})
        );
        assert_eq!(
            pin("c", 5, "au", "by", 11, -1, false),
            json!({"t": "pi", "c": "c", "ts": 5, "au": "au", "by": "by", "at": 11, "d": -1})
        );
        assert_eq!(pin("c", 5, "au", "by", 11, 7, true)["rm"], json!(true));
        assert_eq!(archive("c", true, false), json!({"t": "a", "c": "c", "v": true, "s": false}));
        assert_eq!(blocked("c", true), json!({"t": "b", "c": "c", "v": true}));
        assert_eq!(mute("c", false), json!({"t": "k", "c": "c", "v": false}));
        assert_eq!(expiration("c", 3600), json!({"t": "e", "c": "c", "v": 3600}));
        assert_eq!(name("c", "N"), json!({"t": "n", "c": "c", "n": "N"}));
        assert_eq!(nickname("c", "P"), json!({"t": "p", "c": "c", "n": "P"}));
        assert_eq!(request_declined("c"), json!({"t": "j", "c": "c"}));
        assert_eq!(view_once_update("c", &Message { ts: 3, author_key: "au".into(), view_once_viewed: true, ..Message::default() })["d"]["at"], json!([]));
        assert_eq!(attachments_update("c", &Message { ts: 3, ..Message::default() })["d"]["at"], json!([]));
        assert_eq!(poll_terminate("c", &Message { ts: 3, ..Message::default() })["d"], json!({"pt": true}));
    }

    #[test]
    fn a_message_from_a_legacy_record_has_no_order_timestamp() {
        let record = json!({"t": "m", "c": "c", "ts": 5, "s": "Alice", "x": "hi", "o": false, "au": "+49111"});
        let read = message_from_record(&record);
        assert_eq!(read.order_ts, 0);
        assert_eq!(read.text, "hi");
        assert_eq!(read.sender, "Alice");
    }

    #[test]
    fn the_json_schema_round_trips_through_the_adapter() {
        let mut msg = message_with_text("schema");
        msg.recipient_receipts = vec![("+49".into(), Receipt { status: 1, delivered_at_ms: 2, read_at_ms: 0 })];
        msg.poll.terminated = true;
        let json = msg.to_json();
        let back = Message::from_json(&json);
        assert_eq!(back.text, "schema");
        assert_eq!(back.recipient_receipts[0].0, "+49");
        assert_eq!(back.recipient_receipts[0].1.delivered_at_ms, 2);
        assert!(back.poll.terminated);
    }
}
