//! The receive side of the backend: one signal-cli envelope reduced to what the
//! GUI needs.
//!
//! `signal-cli` (and the `corvus-cli` wrapper around it) puts a message, a
//! reaction, an edit, a delete, a pin, a poll vote, a receipt or a typing
//! indicator into one JSON object, and every one of those lives somewhere else
//! in that object. All of those variants are recognised here; [`parse`] always
//! returns the same shape, so the widget side has exactly one case analysis
//! (`ParsedEnvelope::kind`).
//!
//! Two details are Qt-shaped and handled without Qt:
//!
//! * **Offsets are UTF-16.** signal-cli reports text styles and mention ranges
//!   in UTF-16 code units, like JavaScript and Qt's own `QString`. All arithmetic
//!   here runs on `Vec<u16>`, never on `str` byte offsets, so a message with
//!   emoji keeps its ranges.
//! * **Times are epoch milliseconds**, not a date type. Zero means "the backend
//!   did not send one"; the caller substitutes the current time.
//!
//! The result crosses to the GUI as JSON text (`QJsonObject` has no CXX-Qt
//! mapping), which the adapter in `src/Envelope.cpp` reads into the struct the
//! widgets use.

use serde_json::{json, Map, Value};

/// A text style range (`BOLD`, `ITALIC`, …) in UTF-16 units.
pub struct TextStyle {
    pub start: i32,
    pub length: i32,
    pub style: String,
}

/// A mention range in UTF-16 units; `uuid` is empty for a bare placeholder.
pub struct Mention {
    pub start: i32,
    pub length: i32,
    pub uuid: String,
}

pub struct Attachment {
    pub id: String,
    pub content_type: String,
    pub filename: String,
    pub size: i64,
    pub width: i32,
    pub height: i32,
}

pub struct Quote {
    pub valid: bool,
    pub id: i64,
    pub author_key: String,
    pub text: String,
    pub attachment_note: String,
}

pub struct LinkPreview {
    pub url: String,
    pub title: String,
    pub description: String,
    pub image_id: String,
    pub image_content_type: String,
    pub image_filename: String,
    pub image_size: i64,
}

pub struct Poll {
    pub question: String,
    pub options: Vec<String>,
    pub allow_multiple: bool,
}

#[derive(Default)]
pub struct Message {
    pub time_ms: i64,
    pub text: String,
    pub text_styles: Vec<TextStyle>,
    pub mentions: Vec<Mention>,
    pub outgoing: bool,
    pub attachments: Vec<Attachment>,
    pub quote: Quote,
    pub link_preview: LinkPreview,
    pub has_poll: bool,
    pub poll: Poll,
    pub has_contact: bool,
    pub contact_name: String,
    pub contact_number: String,
    pub contact_uuid: String,
    pub contact_avatar_id: String,
    pub view_once: bool,
    pub expires_in_seconds: i32,
}

impl Default for Quote {
    fn default() -> Self {
        Quote { valid: false, id: 0, author_key: String::new(), text: String::new(), attachment_note: String::new() }
    }
}

impl Default for LinkPreview {
    fn default() -> Self {
        LinkPreview {
            url: String::new(),
            title: String::new(),
            description: String::new(),
            image_id: String::new(),
            image_content_type: String::new(),
            image_filename: String::new(),
            image_size: 0,
        }
    }
}

impl Default for Poll {
    fn default() -> Self {
        Poll { question: String::new(), options: Vec::new(), allow_multiple: false }
    }
}

/// The kinds the GUI distinguishes. Spelled as the C++ enum member names are,
/// so the adapter can map them without a table.
pub const KIND_NONE: &str = "None";
pub const KIND_MESSAGE: &str = "Message";
pub const KIND_REACTION: &str = "Reaction";
pub const KIND_EDIT: &str = "Edit";
pub const KIND_DELETE: &str = "Delete";
pub const KIND_PIN: &str = "Pin";
pub const KIND_UNPIN: &str = "Unpin";
pub const KIND_POLL_VOTE: &str = "PollVote";
pub const KIND_POLL_TERMINATE: &str = "PollTerminate";
pub const KIND_EXPIRATION_UPDATE: &str = "ExpirationUpdate";
pub const KIND_RECEIPT: &str = "Receipt";
pub const KIND_TYPING: &str = "Typing";

pub struct Parsed {
    pub kind: &'static str,
    pub outgoing: bool,
    pub src: String,
    pub src_name: String,
    pub src_uuid: String,
    pub destination: String,
    pub group_id: String,
    /// The room name of a group, when the backend knows one: a chat that only
    /// exists because a message arrived gets its real title this way.
    pub group_name: String,
    pub expiration_seconds: i32,
    pub untrusted_identity: bool,
    pub msg: Message,
    pub read_receipt: bool,
    pub delivery_receipt: bool,
    pub receipt_time_ms: i64,
    pub receipt_timestamps: Vec<i64>,
    pub typing_started: bool,
    pub emoji: String,
    pub remove: bool,
    pub target_number: String,
    pub target_uuid: String,
    pub target_ts: i64,
    pub pin_duration_seconds: i32,
    pub poll_option_indexes: Vec<i32>,
    pub poll_vote_count: i32,
}

impl Default for Parsed {
    fn default() -> Self {
        Parsed {
            kind: KIND_NONE,
            outgoing: false,
            src: String::new(),
            src_name: String::new(),
            src_uuid: String::new(),
            destination: String::new(),
            group_id: String::new(),
            group_name: String::new(),
            expiration_seconds: 0,
            untrusted_identity: false,
            msg: Message::default(),
            read_receipt: false,
            delivery_receipt: false,
            receipt_time_ms: 0,
            receipt_timestamps: Vec::new(),
            typing_started: false,
            emoji: String::new(),
            remove: false,
            target_number: String::new(),
            target_uuid: String::new(),
            target_ts: 0,
            pin_duration_seconds: -1,
            poll_option_indexes: Vec::new(),
            poll_vote_count: 0,
        }
    }
}

/// Parses one envelope and returns it as JSON text (see [`Parsed::to_json`]).
///
/// Text that is not a JSON object yields the empty result: the caller shows it
/// in the log instead.
pub fn parse(envelope: &str) -> String {
    match serde_json::from_str::<Value>(envelope) {
        Ok(Value::Object(object)) => Parsed::from_envelope(&object).to_json().to_string(),
        _ => Parsed::default().to_json().to_string(),
    }
}

impl Parsed {
    fn from_envelope(env: &Map<String, Value>) -> Parsed {
        let mut out = Parsed::default();
        out.src = first_text(env, &["sourceNumber", "sourceUuid", "source"]).to_owned();
        out.src_name = text(env.get("sourceName")).to_owned();
        out.src_uuid = text(env.get("sourceUuid")).to_owned();
        out.untrusted_identity = boolean(env.get("untrustedIdentity"));
        let envelope_ts = long(env.get("timestamp"));

        // Receipts and typing indicators are envelope members of their own; they
        // are not data messages and must be recognised before the empty-message
        // filter inside parse_body.
        if let Some(receipt) = object(env.get("receiptMessage")) {
            out.kind = KIND_RECEIPT;
            out.receipt_time_ms = envelope_ts;
            out.read_receipt = boolean(receipt.get("isRead")) || boolean(receipt.get("isViewed"));
            out.delivery_receipt = boolean(receipt.get("isDelivery"));
            for value in array(receipt.get("timestamps")) {
                let timestamp = match value {
                    Value::String(text) => text.parse::<i64>().unwrap_or(0),
                    other => long(Some(other)),
                };
                if timestamp > 0 {
                    out.receipt_timestamps.push(timestamp);
                }
            }
            return out;
        }

        if let Some(typing) = object(env.get("typingMessage")) {
            out.kind = KIND_TYPING;
            // Some typing notifications carry the number in the legacy source field.
            if text(env.get("sourceNumber")).is_empty() && text(env.get("source")).starts_with('+') {
                out.src = text(env.get("source")).to_owned();
            }
            let action = typing.get("action").or_else(|| typing.get("type"));
            let action = text(action).to_uppercase();
            out.typing_started = action == "STARTED" || action == "START";
            out.group_id = text(typing.get("groupId")).to_owned();
            if out.group_id.is_empty() {
                out.group_id = object(env.get("groupInfo")).map(|g| text(g.get("groupId"))).unwrap_or("").to_owned();
            }
            if out.group_id.is_empty() {
                out.group_id = text(env.get("groupId")).to_owned();
            }
            return out;
        }

        if let Some(data_message) = object(env.get("dataMessage")) {
            out.parse_body(data_message, envelope_ts);
            return out;
        }

        if let Some(edit) = object(env.get("editMessage")) {
            out.parse_edit(edit, envelope_ts);
            return out;
        }

        let sent = object(env.get("syncMessage")).and_then(|sync| object(sync.get("sentMessage")));
        if let Some(sent) = sent {
            out.outgoing = true;
            out.destination = first_text(sent, &["destinationNumber", "destination", "destinationUuid"]).to_owned();
            match object(sent.get("editMessage")) {
                Some(edit) => out.parse_edit(edit, envelope_ts),
                None => out.parse_body(object(sent.get("dataMessage")).unwrap_or(sent), envelope_ts),
            }
            out.msg.outgoing = true;
        }
        out
    }

    /// The body of a `dataMessage` — also used for a `sentMessage` of our own
    /// other devices, which has the same shape.
    fn parse_body(&mut self, data_message: &Map<String, Value>, envelope_ts: i64) {
        let group_info = object(data_message.get("groupInfo"));
        self.group_id = group_info.map(|g| text(g.get("groupId"))).unwrap_or("").to_owned();
        self.group_name = group_info.map(|g| text(g.get("groupName"))).unwrap_or("").to_owned();
        self.expiration_seconds = int(data_message.get("expiresInSeconds"), 0);
        if boolean(data_message.get("isExpirationUpdate")) {
            self.kind = KIND_EXPIRATION_UPDATE;
            return;
        }
        // {"remoteDelete": {"timestamp": <sent timestamp of the deleted message>}}
        if let Some(delete) = object(data_message.get("remoteDelete")) {
            self.target_ts = long(delete.get("timestamp"));
            if self.target_ts > 0 {
                self.kind = KIND_DELETE;
            }
            return;
        }
        if let Some(reaction) = object(data_message.get("reaction")) {
            self.kind = KIND_REACTION;
            self.emoji = text(reaction.get("emoji")).to_owned();
            self.remove = boolean(reaction.get("isRemove"));
            self.target_number = first_text(reaction, &["targetAuthorNumber", "targetAuthor"]).to_owned();
            self.target_uuid = text(reaction.get("targetAuthorUuid")).to_owned();
            self.target_ts = long(reaction.get("targetSentTimestamp"));
            return;
        }
        // A pin/unpin has no body and must not fall through to the empty-message
        // filter below.
        if let Some(pin) = object(data_message.get("pinMessage")) {
            self.kind = KIND_PIN;
            self.target_number = first_text(pin, &["targetAuthorNumber", "targetAuthor"]).to_owned();
            self.target_uuid = text(pin.get("targetAuthorUuid")).to_owned();
            self.target_ts = long(pin.get("targetSentTimestamp"));
            self.pin_duration_seconds = int(pin.get("pinDurationSeconds"), -1);
            if self.pin_duration_seconds == 0 {
                self.pin_duration_seconds = -1; // unspecified: keep it pinned
            }
            return;
        }
        if let Some(unpin) = object(data_message.get("unpinMessage")) {
            self.kind = KIND_UNPIN;
            self.target_number = first_text(unpin, &["targetAuthorNumber", "targetAuthor"]).to_owned();
            self.target_uuid = text(unpin.get("targetAuthorUuid")).to_owned();
            self.target_ts = long(unpin.get("targetSentTimestamp"));
            return;
        }
        // A vote or the early end references an existing poll message; the poll
        // itself also has no body and must survive the empty-message filter.
        if let Some(vote) = object(data_message.get("pollVote")) {
            self.kind = KIND_POLL_VOTE;
            self.target_number = first_text(vote, &["authorNumber", "author"]).to_owned();
            self.target_uuid = text(vote.get("authorUuid")).to_owned();
            self.target_ts = long(vote.get("targetSentTimestamp"));
            for value in array(vote.get("optionIndexes")) {
                let index = int(Some(value), -1);
                if index >= 0 {
                    self.poll_option_indexes.push(index);
                }
            }
            self.poll_vote_count = int(vote.get("voteCount"), 0);
            return;
        }
        if let Some(terminate) = object(data_message.get("pollTerminate")) {
            self.kind = KIND_POLL_TERMINATE;
            self.target_ts = long(terminate.get("targetSentTimestamp"));
            return;
        }
        if let Some(poll) = object(data_message.get("pollCreate")) {
            self.msg.has_poll = true;
            self.msg.poll.question = text(poll.get("question")).to_owned();
            self.msg.poll.allow_multiple = boolean(poll.get("allowMultiple"));
            for value in array(poll.get("options")) {
                self.msg.poll.options.push(text(Some(value)).to_owned());
            }
        }
        // Contact cards: the first card is shown, like the official clients do
        // for a single shared contact. The avatar rides as an attachment id and
        // is fetched later.
        if let Some(card) = array(data_message.get("contacts")).first().and_then(|value| object(Some(value))) {
            self.msg.has_contact = true;
            self.msg.contact_name = text(card.get("name")).to_owned();
            self.msg.contact_number = text(card.get("number")).to_owned();
            self.msg.contact_uuid = text(card.get("uuid")).to_owned();
            if let Some(avatar) = object(card.get("avatar")) {
                let attachment = object(avatar.get("avatar")).unwrap_or(avatar);
                self.msg.contact_avatar_id = text(attachment.get("id")).to_owned();
            }
        }

        self.msg.view_once = boolean(data_message.get("viewOnce"));
        self.msg.text = text(data_message.get("message")).to_owned();
        self.msg.text_styles = parse_text_styles(array(data_message.get("textStyle")));
        self.msg.mentions = parse_mentions(data_message, &self.msg.text);
        self.msg.attachments = parse_attachments(data_message);
        self.msg.link_preview = if self.msg.view_once { LinkPreview::default() } else { parse_link_preview(data_message) };
        if let Some(sticker) = object(data_message.get("sticker")) {
            if let Some(attachment) = parse_sticker(sticker) {
                self.msg.attachments.push(attachment);
            }
        }
        self.msg.quote = parse_quote(data_message);
        self.msg.expires_in_seconds = self.expiration_seconds;
        if self.msg.text.is_empty()
            && self.msg.attachments.is_empty()
            && !self.msg.has_poll
            && !self.msg.has_contact
        {
            return; // receipts, typing, sessions, …
        }
        let mut ts = long(data_message.get("timestamp"));
        if ts <= 0 {
            ts = envelope_ts;
        }
        self.msg.time_ms = ts; // 0 = the caller uses the current time
        self.kind = KIND_MESSAGE;
    }

    /// `{"editMessage": {"targetSentTimestamp": …, "dataMessage": {…}}}` — top
    /// level for incoming edits, inside `syncMessage.sentMessage` for our own
    /// other devices. Only the text is taken over, like the official clients.
    fn parse_edit(&mut self, edit: &Map<String, Value>, envelope_ts: i64) {
        let Some(data_message) = object(edit.get("dataMessage")) else { return };
        let target = long(edit.get("targetSentTimestamp"));
        let text_value = text(data_message.get("message"));
        if target <= 0 || text_value.is_empty() {
            return;
        }
        let mut ts = long(data_message.get("timestamp"));
        if ts <= 0 {
            ts = envelope_ts;
        }
        self.kind = KIND_EDIT;
        self.target_ts = target;
        self.msg.text = text_value.to_owned();
        self.msg.text_styles = parse_text_styles(array(data_message.get("textStyle")));
        self.msg.mentions = parse_mentions(data_message, &self.msg.text);
        self.msg.time_ms = ts;
        let group_info = object(data_message.get("groupInfo"));
        self.group_id = group_info.map(|g| text(g.get("groupId"))).unwrap_or("").to_owned();
        self.group_name = group_info.map(|g| text(g.get("groupName"))).unwrap_or("").to_owned();
    }

    /// The shape the adapter in `src/Envelope.cpp` reads back.
    pub fn to_json(&self) -> Value {
        json!({
            "kind": self.kind,
            "outgoing": self.outgoing,
            "src": self.src,
            "srcName": self.src_name,
            "srcUuid": self.src_uuid,
            "destination": self.destination,
            "groupId": self.group_id,
            "groupName": self.group_name,
            "expirationSeconds": self.expiration_seconds,
            "untrustedIdentity": self.untrusted_identity,
            "msg": {
                "timeMs": self.msg.time_ms,
                "text": self.msg.text,
                "outgoing": self.msg.outgoing,
                "hasPoll": self.msg.has_poll,
                "hasContact": self.msg.has_contact,
                "contactName": self.msg.contact_name,
                "contactNumber": self.msg.contact_number,
                "contactUuid": self.msg.contact_uuid,
                "contactAvatarId": self.msg.contact_avatar_id,
                "viewOnce": self.msg.view_once,
                "expiresInSeconds": self.msg.expires_in_seconds,
                "textStyles": self.msg.text_styles.iter().map(|s| json!({
                    "start": s.start, "length": s.length, "style": s.style
                })).collect::<Vec<_>>(),
                "mentions": self.msg.mentions.iter().map(|m| json!({
                    "start": m.start, "length": m.length, "uuid": m.uuid
                })).collect::<Vec<_>>(),
                "attachments": self.msg.attachments.iter().map(|a| json!({
                    "id": a.id, "contentType": a.content_type, "filename": a.filename,
                    "size": a.size, "width": a.width, "height": a.height
                })).collect::<Vec<_>>(),
                "quote": {
                    "valid": self.msg.quote.valid,
                    "id": self.msg.quote.id,
                    "authorKey": self.msg.quote.author_key,
                    "text": self.msg.quote.text,
                    "attachmentNote": self.msg.quote.attachment_note,
                },
                "linkPreview": {
                    "url": self.msg.link_preview.url,
                    "title": self.msg.link_preview.title,
                    "description": self.msg.link_preview.description,
                    "imageId": self.msg.link_preview.image_id,
                    "imageContentType": self.msg.link_preview.image_content_type,
                    "imageFilename": self.msg.link_preview.image_filename,
                    "imageSize": self.msg.link_preview.image_size,
                },
                "poll": {
                    "question": self.msg.poll.question,
                    "options": self.msg.poll.options,
                    "allowMultiple": self.msg.poll.allow_multiple,
                },
            },
            "readReceipt": self.read_receipt,
            "deliveryReceipt": self.delivery_receipt,
            "receiptTimeMs": self.receipt_time_ms,
            "receiptTimestamps": self.receipt_timestamps,
            "typingStarted": self.typing_started,
            "emoji": self.emoji,
            "remove": self.remove,
            "targetNumber": self.target_number,
            "targetUuid": self.target_uuid,
            "targetTs": self.target_ts,
            "pinDurationSeconds": self.pin_duration_seconds,
            "pollOptionIndexes": self.poll_option_indexes,
            "pollVoteCount": self.poll_vote_count,
        })
    }
}

fn parse_text_styles(values: &[Value]) -> Vec<TextStyle> {
    let mut styles = Vec::new();
    for value in values {
        let text_value = text(Some(value));
        let parts: Vec<&str> = text_value.split(':').collect();
        if parts.len() != 3 {
            continue;
        }
        let Ok(start) = parts[0].parse::<i32>() else { continue };
        let Ok(length) = parts[1].parse::<i32>() else { continue };
        let style = parts[2];
        if start >= 0 && length > 0 && !style.is_empty() {
            styles.push(TextStyle { start, length, style: style.to_owned() });
        }
    }
    styles
}

fn parse_attachments(data_message: &Map<String, Value>) -> Vec<Attachment> {
    let mut list = Vec::new();
    for value in array(data_message.get("attachments")) {
        let Some(o) = object(Some(value)) else { continue };
        list.push(Attachment {
            id: text(o.get("id")).to_owned(),
            content_type: text(o.get("contentType")).to_owned(),
            filename: text(o.get("filename")).to_owned(),
            size: long(o.get("size")),
            width: int(o.get("width"), 0),
            height: int(o.get("height"), 0),
        });
    }
    list
}

/// The first preview that is a valid HTTPS link with a title; the widget side
/// shows at most one.
fn parse_link_preview(data_message: &Map<String, Value>) -> LinkPreview {
    for value in array(data_message.get("previews")) {
        let Some(o) = object(Some(value)) else { continue };
        let image = object(o.get("image"));
        let preview = LinkPreview {
            url: text(o.get("url")).to_owned(),
            title: text(o.get("title")).to_owned(),
            description: text(o.get("description")).to_owned(),
            image_id: image.map(|i| text(i.get("id"))).unwrap_or("").to_owned(),
            image_content_type: image.map(|i| text(i.get("contentType"))).unwrap_or("").to_owned(),
            image_filename: image.map(|i| text(i.get("filename"))).unwrap_or("").to_owned(),
            image_size: image.map(|i| long(i.get("size"))).unwrap_or(0),
        };
        if super::model::link_preview_is_valid(&preview.url, &preview.title) {
            return preview;
        }
    }
    LinkPreview::default()
}

fn parse_quote(data_message: &Map<String, Value>) -> Quote {
    let Some(o) = object(data_message.get("quote")) else { return Quote::default() };
    let mut quote = Quote { valid: true, ..Quote::default() };
    quote.id = long(o.get("id"));
    quote.author_key = first_text(o, &["authorNumber", "authorUuid", "author"]).to_owned();
    quote.text = text(o.get("text")).to_owned();
    if let Some(first) = array(o.get("attachments")).first() {
        quote.attachment_note = object(Some(first)).map(|a| text(a.get("contentType"))).unwrap_or("").to_owned();
    }
    quote
}

/// A received sticker becomes an attachment whose file name is the pack
/// reference; `corvus-cli` 1.6 additionally reports the attachment id that
/// carries the image (so a sender cannot decide what a popular pack looks like).
fn parse_sticker(sticker: &Map<String, Value>) -> Option<Attachment> {
    let mut pack_id = text(sticker.get("packId"));
    if pack_id.is_empty() {
        pack_id = text(sticker.get("packID"));
    }
    if pack_id.is_empty() {
        pack_id = text(sticker.get("pack_id"));
    }
    let value = sticker.get("stickerId").or_else(|| sticker.get("sticker_id")).or_else(|| sticker.get("id"));
    let mut id_ok = false;
    let mut sticker_id = int(value, -1);
    if sticker_id < 0 {
        if let Some(Value::String(text_value)) = value {
            match text_value.parse::<i32>() {
                Ok(parsed) => {
                    sticker_id = parsed;
                    id_ok = true;
                }
                Err(_) => return None,
            }
        }
    } else {
        id_ok = true;
    }
    if !id_ok || sticker_id < 0 || pack_id.is_empty() {
        return None;
    }
    let mut id = text(sticker.get("attachmentId")).to_owned();
    if id.is_empty() {
        id = text(sticker.get("attachment_id")).to_owned();
    }
    Some(Attachment {
        id,
        content_type: "image/webp".to_owned(),
        filename: format!("signal-sticker:{pack_id}:{sticker_id}.webp"),
        size: 0,
        width: 0,
        height: 0,
    })
}

/// Mention ranges, in UTF-16 code units like signal-cli reports them.
///
/// Backends disagree on the key and on where the identity sits (`uuid`,
/// `recipient` as a string or an object, `mention.aci`, …), so every known
/// spelling is tried. A bare Object Replacement Character without metadata is
/// kept as a range with no identity, so the UI can render a generic label.
fn parse_mentions(data_message: &Map<String, Value>, message: &str) -> Vec<Mention> {
    let utf16: Vec<u16> = message.encode_utf16().collect();
    let length_of_text = utf16.len() as i32;
    let mut ranges = array(data_message.get("mentions")).to_vec();
    if ranges.is_empty() {
        ranges = array(data_message.get("bodyRanges")).to_vec();
    }
    let mut mentions: Vec<Mention> = Vec::new();
    for value in ranges {
        let Some(entry) = object(Some(&value)) else { continue };
        let start = int(entry.get("start"), -1);
        let mut length = int(entry.get("length"), 0);
        let mut uuid = String::new();
        for key in [
            "uuid",
            "recipient",
            "recipientUuid",
            "recipientNumber",
            "mentionUuid",
            "aci",
            "mentionAci",
            "number",
        ] {
            if !uuid.is_empty() {
                break;
            }
            uuid = text(entry.get(key)).to_owned();
        }
        if uuid.is_empty() {
            if let Some(recipient) = entry.get("recipient").and_then(|value| object(Some(value))) {
                uuid = first_text(recipient, &["uuid", "number"]).to_owned();
            }
        }
        if uuid.is_empty() {
            if let Some(nested) = entry.get("mention").and_then(|value| object(Some(value))) {
                uuid = first_text(nested, &["uuid", "aci", "number"]).to_owned();
            }
        }
        if start >= 0 && length > 0 && start < length_of_text {
            length = length.min(length_of_text - start);
            mentions.push(Mention { start, length, uuid });
        }
    }

    // Some builds expose the placeholder but omit the metadata.
    for position in 0..utf16.len() {
        if utf16[position] != 0xFFFC {
            continue;
        }
        let position = position as i32;
        let covered = mentions.iter().any(|range| position >= range.start && position < range.start + range.length);
        if !covered {
            mentions.push(Mention { start: position, length: 1, uuid: String::new() });
        }
    }
    mentions.sort_by_key(|range| range.start);
    mentions
}

// ---- small JSON accessors, matching QJsonValue's coercion rules ------------

fn object(value: Option<&Value>) -> Option<&Map<String, Value>> {
    match value {
        Some(Value::Object(object)) if !object.is_empty() => Some(object),
        _ => None,
    }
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

/// The first of `keys` that holds a non-empty string.
fn first_text<'a>(object: &'a Map<String, Value>, keys: &[&str]) -> &'a str {
    for key in keys {
        let value = text(object.get(*key));
        if !value.is_empty() {
            return value;
        }
    }
    ""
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

fn int(value: Option<&Value>, default: i32) -> i32 {
    match value {
        Some(Value::Number(number)) => number
            .as_i64()
            .map(|v| v.clamp(i32::MIN as i64, i32::MAX as i64) as i32)
            .or_else(|| number.as_f64().map(|f| f as i32))
            .unwrap_or(default),
        Some(Value::String(text)) => text.trim().parse().unwrap_or(default),
        _ => default,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn parse_value(envelope: Value) -> Value {
        let text = parse(&envelope.to_string());
        serde_json::from_str(&text).expect("the parsed envelope is JSON")
    }

    fn kind(parsed: &Value) -> &str {
        parsed["kind"].as_str().unwrap()
    }

    #[test]
    fn reads_a_plain_data_message() {
        let parsed = parse_value(json!({
            "sourceNumber": "+49111",
            "sourceName": "Alice",
            "sourceUuid": "peer-uuid",
            "timestamp": 1_790_000_000_000i64,
            "dataMessage": {
                "message": "hello",
                "timestamp": 1_790_000_000_500i64,
                "groupInfo": {"groupId": "group-1", "groupName": "Team"},
                "expiresInSeconds": 3600,
                "textStyle": ["0:5:BOLD"],
                "attachments": [{"id": "a1", "contentType": "image/png", "filename": "x.png",
                                 "size": 1234, "width": 10, "height": 20}]
            }
        }));
        assert_eq!(kind(&parsed), KIND_MESSAGE);
        assert_eq!(parsed["src"], json!("+49111"));
        assert_eq!(parsed["srcName"], json!("Alice"));
        assert_eq!(parsed["srcUuid"], json!("peer-uuid"));
        assert_eq!(parsed["groupId"], json!("group-1"));
        assert_eq!(parsed["groupName"], json!("Team"));
        assert_eq!(parsed["expirationSeconds"], json!(3600));
        assert_eq!(parsed["msg"]["timeMs"], json!(1_790_000_000_500i64));
        assert_eq!(parsed["msg"]["text"], json!("hello"));
        assert_eq!(parsed["msg"]["expiresInSeconds"], json!(3600));
        assert_eq!(parsed["msg"]["textStyles"], json!([{"start": 0, "length": 5, "style": "BOLD"}]));
        assert_eq!(parsed["msg"]["attachments"][0]["id"], json!("a1"));
        assert_eq!(parsed["msg"]["attachments"][0]["size"], json!(1234));
        assert_eq!(parsed["msg"]["attachments"][0]["width"], json!(10));
    }

    #[test]
    fn falls_back_to_the_uuid_then_the_plain_source() {
        let parsed = parse_value(json!({"sourceUuid": "u", "dataMessage": {"message": "x"}}));
        assert_eq!(parsed["src"], json!("u"));
        let parsed = parse_value(json!({"source": "+49999", "dataMessage": {"message": "x"}}));
        assert_eq!(parsed["src"], json!("+49999"));
    }

    #[test]
    fn reads_a_reaction() {
        let parsed = parse_value(json!({
            "sourceNumber": "+49111",
            "timestamp": 42i64,
            "dataMessage": {"reaction": {
                "emoji": "👍", "isRemove": true,
                "targetAuthorNumber": "+49222", "targetAuthorUuid": "author-uuid",
                "targetSentTimestamp": 99i64
            }}
        }));
        assert_eq!(kind(&parsed), KIND_REACTION);
        assert_eq!(parsed["emoji"], json!("👍"));
        assert_eq!(parsed["remove"], json!(true));
        assert_eq!(parsed["targetNumber"], json!("+49222"));
        assert_eq!(parsed["targetUuid"], json!("author-uuid"));
        assert_eq!(parsed["targetTs"], json!(99));
    }

    #[test]
    fn reads_an_edit_and_a_delete() {
        let parsed = parse_value(json!({
            "sourceNumber": "+49111",
            "timestamp": 7i64,
            "editMessage": {"targetSentTimestamp": 5i64,
                            "dataMessage": {"message": "new text", "timestamp": 8i64}}
        }));
        assert_eq!(kind(&parsed), KIND_EDIT);
        assert_eq!(parsed["targetTs"], json!(5));
        assert_eq!(parsed["msg"]["text"], json!("new text"));
        assert_eq!(parsed["msg"]["timeMs"], json!(8));

        let parsed = parse_value(json!({"dataMessage": {"remoteDelete": {"timestamp": 11i64}}}));
        assert_eq!(kind(&parsed), KIND_DELETE);
        assert_eq!(parsed["targetTs"], json!(11));

        // A delete without a target timestamp is not a delete.
        let parsed = parse_value(json!({"dataMessage": {"remoteDelete": {"timestamp": 0}}}));
        assert_eq!(kind(&parsed), KIND_NONE);
    }

    #[test]
    fn reads_telegram_edit_and_reaction_envelopes() {
        // Shapes produced by corvus-gram 1.1.0.
        let own_edit = json!({
            "source": "tg:1", "sourceUuid": "tg:1", "sourceName": "", "timestamp": 200i64,
            "encrypted": false,
            "syncMessage": {"sentMessage": {
                "destination": "tg:2",
                "editMessage": {
                    "targetSentTimestamp": 100i64,
                    "dataMessage": {
                        "timestamp": 200i64, "message": "fixed", "expiresInSeconds": 0,
                        "groupInfo": {"groupId": "tg:-100", "groupName": "Friends"}
                    }
                }
            }}
        });
        let parsed = parse_value(own_edit);
        assert_eq!(kind(&parsed), KIND_EDIT);
        assert_eq!(parsed["outgoing"], json!(true));
        assert_eq!(parsed["destination"], json!("tg:2"));
        assert_eq!(parsed["groupId"], json!("tg:-100"));
        assert_eq!(parsed["targetTs"], json!(100));
        assert_eq!(parsed["msg"]["text"], json!("fixed"));
        assert_eq!(parsed["msg"]["timeMs"], json!(200));

        let group_reaction = json!({
            "source": "tg:2", "sourceName": "Alice", "timestamp": 900i64, "encrypted": false,
            "dataMessage": {
                "timestamp": 900i64, "expiresInSeconds": 0,
                "reaction": {
                    "emoji": "👍", "isRemove": false,
                    "targetAuthor": "tg:1", "targetAuthorNumber": "tg:1", "targetAuthorUuid": "tg:1",
                    "targetSentTimestamp": 500i64
                },
                "groupInfo": {"groupId": "tg:-100", "groupName": "Friends"}
            }
        });
        let parsed = parse_value(group_reaction);
        assert_eq!(kind(&parsed), KIND_REACTION);
        assert_eq!(parsed["groupId"], json!("tg:-100"));
        assert_eq!(parsed["targetNumber"], json!("tg:1"));
        assert_eq!(parsed["targetUuid"], json!("tg:1"));
        assert_eq!(parsed["emoji"], json!("👍"));
        assert_eq!(parsed["remove"], json!(false));
        assert_eq!(parsed["targetTs"], json!(500));

        let own_reaction = json!({
            "source": "tg:1", "sourceUuid": "tg:1", "sourceName": "", "timestamp": 901i64,
            "encrypted": false,
            "syncMessage": {"sentMessage": {
                "destination": "tg:-100", "timestamp": 901i64, "expiresInSeconds": 0,
                "reaction": {
                    "emoji": "", "isRemove": true,
                    "targetAuthor": "tg:1", "targetAuthorNumber": "tg:1", "targetAuthorUuid": "tg:1",
                    "targetSentTimestamp": 500i64
                },
                "groupInfo": {"groupId": "tg:-100", "groupName": "Friends"}
            }}
        });
        let parsed = parse_value(own_reaction);
        assert_eq!(kind(&parsed), KIND_REACTION);
        assert_eq!(parsed["outgoing"], json!(true));
        assert_eq!(parsed["destination"], json!("tg:-100"));
        assert_eq!(parsed["groupId"], json!("tg:-100"));
        assert_eq!(parsed["remove"], json!(true));
    }

    #[test]
    fn reads_pins_and_unpins() {
        let parsed = parse_value(json!({"dataMessage": {"pinMessage": {
            "targetAuthorNumber": "+49222", "targetSentTimestamp": 5i64, "pinDurationSeconds": 86_400
        }}}));
        assert_eq!(kind(&parsed), KIND_PIN);
        assert_eq!(parsed["pinDurationSeconds"], json!(86_400));
        assert_eq!(parsed["targetTs"], json!(5));

        // An unspecified duration (0) means "keep it pinned".
        let parsed = parse_value(json!({"dataMessage": {"pinMessage": {"targetSentTimestamp": 5i64, "pinDurationSeconds": 0}}}));
        assert_eq!(parsed["pinDurationSeconds"], json!(-1));

        let parsed = parse_value(json!({"dataMessage": {"unpinMessage": {"targetSentTimestamp": 6i64}}}));
        assert_eq!(kind(&parsed), KIND_UNPIN);
        assert_eq!(parsed["targetTs"], json!(6));
    }

    #[test]
    fn reads_polls_votes_and_their_end() {
        let parsed = parse_value(json!({"dataMessage": {"pollCreate": {
            "question": "Tea?", "allowMultiple": true, "options": ["yes", "no"]
        }}}));
        assert_eq!(kind(&parsed), KIND_MESSAGE, "a poll is a message without a body");
        assert_eq!(parsed["msg"]["hasPoll"], json!(true));
        assert_eq!(parsed["msg"]["poll"]["question"], json!("Tea?"));
        assert_eq!(parsed["msg"]["poll"]["allowMultiple"], json!(true));
        assert_eq!(parsed["msg"]["poll"]["options"], json!(["yes", "no"]));

        let parsed = parse_value(json!({"dataMessage": {"pollVote": {
            "authorNumber": "+49222", "authorUuid": "poll-author", "targetSentTimestamp": 3i64,
            "optionIndexes": [0, 2, -1], "voteCount": 4
        }}}));
        assert_eq!(kind(&parsed), KIND_POLL_VOTE);
        assert_eq!(parsed["targetNumber"], json!("+49222"));
        assert_eq!(parsed["targetUuid"], json!("poll-author"));
        assert_eq!(parsed["pollOptionIndexes"], json!([0, 2]));
        assert_eq!(parsed["pollVoteCount"], json!(4));

        let parsed = parse_value(json!({"dataMessage": {"pollTerminate": {"targetSentTimestamp": 9i64}}}));
        assert_eq!(kind(&parsed), KIND_POLL_TERMINATE);
        assert_eq!(parsed["targetTs"], json!(9));
    }

    #[test]
    fn reads_receipts_and_typing_indications() {
        let parsed = parse_value(json!({
            "timestamp": 100i64,
            "receiptMessage": {"isRead": true, "isDelivery": true, "timestamps": [1i64, 2i64, "3"]}
        }));
        assert_eq!(kind(&parsed), KIND_RECEIPT);
        assert_eq!(parsed["receiptTimeMs"], json!(100));
        assert_eq!(parsed["readReceipt"], json!(true));
        assert_eq!(parsed["deliveryReceipt"], json!(true));
        assert_eq!(parsed["receiptTimestamps"], json!([1, 2, 3]));

        let parsed = parse_value(json!({
            "sourceNumber": "+49111",
            "typingMessage": {"type": "started"}, "groupId": "from-envelope"
        }));
        assert_eq!(kind(&parsed), KIND_TYPING);
        assert_eq!(parsed["typingStarted"], json!(true));
        assert_eq!(parsed["groupId"], json!("from-envelope"));

        let parsed = parse_value(json!(
            {"sourceNumber": "+49111", "typingMessage": {"action": "STOPPED"}}
        ));
        assert_eq!(parsed["typingStarted"], json!(false));
    }

    #[test]
    fn reads_our_own_sent_message() {
        let parsed = parse_value(json!({
            "syncMessage": {"sentMessage": {
                "destinationNumber": "+49222", "message": "from my phone", "timestamp": 55i64
            }}
        }));
        assert_eq!(kind(&parsed), KIND_MESSAGE);
        assert_eq!(parsed["outgoing"], json!(true));
        assert_eq!(parsed["destination"], json!("+49222"));
        assert_eq!(parsed["msg"]["outgoing"], json!(true));
        assert_eq!(parsed["msg"]["text"], json!("from my phone"));
    }

    /// A Matrix user id is the destination of our own message, so the sender can
    /// be a user id too and not only a phone number.
    #[test]
    fn reads_a_sent_message_of_a_matrix_backend() {
        let parsed = parse_value(json!({
            "timestamp": 1_700_000_000_000i64,
            "sourceUuid": "@me:example.org",
            "source": "@me:example.org",
            "syncMessage": {"sentMessage": {
                "timestamp": 1_700_000_000_000i64,
                "destinationNumber": "@alice:example.org",
                "message": "hi from matrix",
                "expiresInSeconds": 0
            }}
        }));
        assert_eq!(kind(&parsed), KIND_MESSAGE);
        assert_eq!(parsed["outgoing"], json!(true));
        assert_eq!(parsed["destination"], json!("@alice:example.org"));
        assert_eq!(parsed["msg"]["outgoing"], json!(true));
        assert_eq!(parsed["msg"]["text"], json!("hi from matrix"));
    }

    #[test]
    fn reads_an_expiration_update() {
        let parsed = parse_value(json!({"dataMessage": {"isExpirationUpdate": true, "expiresInSeconds": 60}}));
        assert_eq!(kind(&parsed), KIND_EXPIRATION_UPDATE);
        assert_eq!(parsed["expirationSeconds"], json!(60));
    }

    #[test]
    fn mention_and_style_offsets_are_utf16() {
        // "a🎉b" is 4 UTF-16 units long (the emoji is a surrogate pair) but 6
        // bytes; the range must be clamped against the UTF-16 length, not the
        // byte length.
        let parsed = parse_value(json!({"dataMessage": {
            "message": "a🎉b",
            "mentions": [{"start": 2, "length": 2, "uuid": "peer"}]
        }}));
        assert_eq!(parsed["msg"]["mentions"], json!([{"start": 2, "length": 2, "uuid": "peer"}]));

        // A range beyond the text is dropped, a long one is clamped.
        let parsed = parse_value(json!({"dataMessage": {
            "message": "abc", "mentions": [{"start": 5, "length": 1}, {"start": 1, "length": 9, "uuid": "u"}]
        }}));
        assert_eq!(parsed["msg"]["mentions"], json!([{"start": 1, "length": 2, "uuid": "u"}]));

        // backends name the key and the identity differently
        let parsed = parse_value(json!({"dataMessage": {
            "message": "hi @Bob",
            "bodyRanges": [{"start": 3, "length": 4, "recipient": {"uuid": "bob-uuid"}}]
        }}));
        assert_eq!(parsed["msg"]["mentions"], json!([{"start": 3, "length": 4, "uuid": "bob-uuid"}]));

        // A placeholder without metadata stays a range with no identity.
        let parsed = parse_value(json!({"dataMessage": {"message": "hi \u{fffc}"}}));
        assert_eq!(parsed["msg"]["mentions"], json!([{"start": 3, "length": 1, "uuid": ""}]));

        // The placeholder is not reported twice when metadata covers it.
        let parsed = parse_value(json!({"dataMessage": {
            "message": "\u{fffc}", "mentions": [{"start": 0, "length": 1, "uuid": "u"}]
        }}));
        assert_eq!(parsed["msg"]["mentions"].as_array().unwrap().len(), 1);
    }

    #[test]
    fn reads_a_quote_and_a_sticker() {
        let parsed = parse_value(json!({"dataMessage": {
            "message": "reply",
            "quote": {"id": 12i64, "authorUuid": "author-uuid", "text": "quoted",
                      "attachments": [{"contentType": "image/png"}]}
        }}));
        assert_eq!(parsed["msg"]["quote"], json!({
            "valid": true, "id": 12, "authorKey": "author-uuid", "text": "quoted", "attachmentNote": "image/png"
        }));

        let parsed = parse_value(json!({"dataMessage": {
            "sticker": {"packId": "pack-1", "stickerId": "7", "attachmentId": "att-9"}
        }}));
        assert_eq!(kind(&parsed), KIND_MESSAGE);
        assert_eq!(parsed["msg"]["attachments"], json!([{
            "id": "att-9", "contentType": "image/webp",
            "filename": "signal-sticker:pack-1:7.webp", "size": 0, "width": 0, "height": 0
        }]));

        // Without a pack or a usable id there is no sticker attachment.
        let parsed = parse_value(json!({"dataMessage": {"sticker": {"packId": "", "stickerId": 1}}}));
        assert_eq!(parsed["msg"]["attachments"], json!([]));
    }

    #[test]
    fn a_link_preview_is_only_taken_from_a_valid_link() {
        let parsed = parse_value(json!({"dataMessage": {
            "message": "https://example.com",
            "previews": [
                {"url": "http://insecure.example", "title": "No"},
                {"url": "https://example.com/a", "title": "Yes", "description": "d",
                 "image": {"id": "img", "contentType": "image/jpeg", "filename": "i.jpg", "size": 9}}
            ]
        }}));
        assert_eq!(parsed["msg"]["linkPreview"]["url"], json!("https://example.com/a"));
        assert_eq!(parsed["msg"]["linkPreview"]["imageId"], json!("img"));
        assert_eq!(parsed["msg"]["linkPreview"]["imageSize"], json!(9));

        // A View Once message never carries a preview.
        let parsed = parse_value(json!({"dataMessage": {
            "message": "secret", "viewOnce": true,
            "previews": [{"url": "https://example.com/a", "title": "Yes"}]
        }}));
        assert_eq!(parsed["msg"]["viewOnce"], json!(true));
        assert_eq!(parsed["msg"]["linkPreview"]["url"], json!(""));
    }

    #[test]
    fn reads_nested_sync_contacts_and_flat_avatar_ids() {
        let parsed = parse_value(json!({"syncMessage": {"sentMessage": {"dataMessage": {
            "contacts": [{"name":"Example", "avatar": {"id":"avatar-2"}}]
        }}}}));
        assert_eq!(parsed["msg"]["contactAvatarId"], json!("avatar-2"));
        let typing = parse_value(json!({"source":"+123", "sourceUuid":"alias", "typingMessage":{"type":"STARTED"}}));
        assert_eq!(typing["src"], json!("+123"));
    }

    #[test]
    fn reads_a_contact_card() {
        let parsed = parse_value(json!({"dataMessage": {"contacts": [{
            "name": "Bob", "number": "+49333", "uuid": "bob-uuid",
            "avatar": {"avatar": {"id": "avatar-1"}}
        }]}}));
        assert_eq!(kind(&parsed), KIND_MESSAGE);
        assert_eq!(parsed["msg"]["hasContact"], json!(true));
        assert_eq!(parsed["msg"]["contactName"], json!("Bob"));
        assert_eq!(parsed["msg"]["contactAvatarId"], json!("avatar-1"));
    }

    #[test]
    fn ignores_envelopes_without_a_body() {
        for envelope in [
            json!({}),
            json!({"sourceNumber": "+49111", "timestamp": 1i64}),
            json!({"dataMessage": {}}),
            json!({"dataMessage": {"message": "", "attachments": []}}),
        ] {
            assert_eq!(kind(&parse_value(envelope)), KIND_NONE);
        }
        // Not JSON at all: the empty result instead of a panic.
        let text = parse("not json");
        assert_eq!(text.contains("\"kind\":\"None\""), true, "{text}");
    }

    #[test]
    fn a_message_without_a_timestamp_asks_the_caller_for_the_current_time() {
        let parsed = parse_value(json!({"dataMessage": {"message": "x"}}));
        assert_eq!(parsed["msg"]["timeMs"], json!(0));
        // The envelope timestamp is the fallback.
        let parsed = parse_value(json!({"timestamp": 77i64, "dataMessage": {"message": "x"}}));
        assert_eq!(parsed["msg"]["timeMs"], json!(77));
    }
}
