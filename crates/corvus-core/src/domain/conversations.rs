//! Conversations and their messages: the in-memory model the widgets render.
//!
//! This is the new home of what `src/Model.h` used to hold (`Conversation`,
//! `Message`, `PinInfo`, `PollVote`) and of the rules `MainWindow.cpp` applied
//! to it (`conv`, `findMessage`, `addMessage`, `activePins`, `isEmptyGhost`,
//! `isHiddenChat`).
//!
//! The message *fields* are the ones of [`super::records::Message`] — the same
//! struct serialises to the history record and back — so a message has exactly
//! one definition. What only exists in memory is added here: the reactions,
//! the current votes on a poll, the pins of a conversation.
//!
//! Facts the store cannot know by itself are passed in explicitly rather than
//! duplicated: whether the chat is the "Note to Self" chat, whether a draft
//! exists, which group we left, and the local clock.

use serde_json::{json, Map, Value};

use super::records::{Attachment, LinkPreview, Mention, Poll, Quote, TextStyle};

/// One current vote on a poll: every voter has at most one (the one with the
/// highest `vote_count` wins; no option takes the vote back).
#[derive(Default, Clone)]
pub struct PollVote {
    pub option_indexes: Vec<i32>,
    pub vote_count: i64,
    pub vote_ts: i64,
}

/// A pinned message: at most three per chat, shown oldest first, with a duration
/// (`-1` = forever) counted from `pinned_at_ms`.
#[derive(Default, Clone)]
pub struct PinInfo {
    pub ts: i64,
    pub author_key: String,
    pub by: String,
    pub pinned_at_ms: i64,
    pub duration_seconds: i64,
}

impl PinInfo {
    pub fn is_expired(&self, now_ms: i64) -> bool {
        self.duration_seconds >= 0 && self.pinned_at_ms > 0 && now_ms - self.pinned_at_ms >= self.duration_seconds * 1000
    }
}

/// One message as the widgets render it: the history record's fields plus what
/// only exists in memory.
#[derive(Default, Clone)]
pub struct Message {
    pub fields: super::records::Message,
    /// Reactor (number/UUID) -> emoji; one per reactor.
    pub reactions: Vec<(String, String)>,
    pub votes: Vec<(String, PollVote)>,
}

impl Message {
    pub fn ts(&self) -> i64 {
        self.fields.ts
    }

    /// The timestamp peers refer to: the latest revision of an edited message.
    pub fn latest_ts(&self) -> i64 {
        if self.fields.edit_count > 0 && self.fields.edit_ts > 0 {
            self.fields.edit_ts
        } else {
            self.fields.ts
        }
    }

    /// The local timeline position, independent of the sender's clock.
    pub fn sort_ts(&self) -> i64 {
        if self.fields.order_ts > 0 {
            self.fields.order_ts
        } else {
            self.ts()
        }
    }

    /// Sets or clears one reaction; returns whether anything changed.
    pub fn set_reaction(&mut self, reactor: &str, emoji: &str) -> bool {
        if let Some(at) = self.reactions.iter().position(|(key, _)| key == reactor) {
            if emoji.is_empty() {
                self.reactions.remove(at);
                return true;
            }
            if self.reactions[at].1 == emoji {
                return false;
            }
            self.reactions[at].1 = emoji.to_owned();
            return true;
        }
        if emoji.is_empty() {
            return false;
        }
        self.reactions.push((reactor.to_owned(), emoji.to_owned()));
        true
    }

    /// Current vote of one voter (empty list = no vote).
    pub fn vote_of(&self, voter: &str) -> Vec<i32> {
        self.votes
            .iter()
            .find(|(key, _)| key == voter)
            .map(|(_, vote)| vote.option_indexes.clone())
            .unwrap_or_default()
    }

    /// Number of voters per option (only the winning vote of each voter counts).
    pub fn option_counts(&self) -> Vec<i32> {
        let mut counts = vec![0; self.fields.poll.options.len()];
        for (_, vote) in &self.votes {
            for index in &vote.option_indexes {
                if let Some(count) = counts.get_mut(*index as usize) {
                    *count += 1;
                }
            }
        }
        counts
    }

    /// Highest current vote count (> 0); options with this count lead.
    pub fn top_count(&self) -> i32 {
        self.option_counts().into_iter().max().unwrap_or(0)
    }
}

#[derive(Default, Clone)]
pub struct Conversation {
    pub key: String,
    pub title: String,
    pub is_group: bool,
    pub msgs: Vec<Message>,
    pub pins: Vec<PinInfo>,
    pub unread: i32,
    pub stored_name: String,
    pub local_nickname: String,
    pub archived: bool,
    pub sig_archived: bool,
    pub muted: bool,
    pub blocked: bool,
    pub expiration_seconds: i32,
}

/// What [`Store::add_message`] did, so the caller can update the view.
pub struct Added {
    /// False for a duplicate, which is ignored (like `addMessage` returning).
    pub inserted: bool,
    pub index: usize,
    /// The archived flag was cleared (a record is written for it).
    pub unarchived: bool,
    /// The message becomes unread (only incoming messages not being looked at).
    pub unread: bool,
}

/// The conversations of the app, keyed by conversation key.
///
/// A `Vec` rather than a map: the number of chats is small and the order has
/// to be stable across a save.
#[derive(Default)]
pub struct Store {
    conversations: Vec<Conversation>,
    /// Our own number: the author of our outgoing messages, and the one number
    /// the "Note to Self" chat is keyed by.
    pub account: String,
}

impl Store {
    pub fn new() -> Self {
        Store::default()
    }

    pub fn has(&self, key: &str) -> bool {
        self.conversations.iter().any(|c| c.key == key)
    }

    pub fn conversation(&self, key: &str) -> Option<&Conversation> {
        self.conversations.iter().find(|c| c.key == key)
    }

    pub fn conversation_mut(&mut self, key: &str) -> Option<&mut Conversation> {
        self.conversations.iter_mut().find(|c| c.key == key)
    }

    pub fn keys(&self) -> Vec<String> {
        self.conversations.iter().map(|c| c.key.clone()).collect()
    }

    pub fn all(&self) -> &[Conversation] {
        &self.conversations
    }

    pub fn is_empty(&self) -> bool {
        self.conversations.is_empty()
    }

    pub fn clear(&mut self) {
        self.conversations.clear();
    }

    pub fn remove(&mut self, key: &str) {
        self.conversations.retain(|c| c.key != key);
    }

    /// Returns the conversation, creating it with a title like `conv()` does.
    ///
    /// `contact_name` is the saved contact name, `note_to_self` says whether
    /// the key is our own number and `note_to_self_title` is the translated
    /// "Note to Self" title.
    pub fn ensure(
        &mut self,
        key: &str,
        title: &str,
        group: bool,
        contact_name: &str,
        note_to_self: bool,
        note_to_self_title: &str,
    ) -> &mut Conversation {
        let at = match self.conversations.iter().position(|c| c.key == key) {
            Some(at) => at,
            None => {
                let mut title = if title.is_empty() { key.to_owned() } else { title.to_owned() };
                if title == key && !contact_name.is_empty() {
                    title = contact_name.to_owned(); // saved contact name, if known
                }
                if !group && note_to_self && !note_to_self_title.is_empty() {
                    title = note_to_self_title.to_owned(); // never the raw number
                }
                self.conversations.push(Conversation { key: key.to_owned(), title, is_group: group, ..Conversation::default() });
                self.conversations.len() - 1
            }
        };
        &mut self.conversations[at]
    }

    /// `effectiveAuthor`: the author key, or our own number for a sent message,
    /// or the chat itself for a one-to-one message.
    pub fn effective_author<'a>(&'a self, conversation: &'a Conversation, message: &'a Message) -> &'a str {
        effective_author(&self.account, conversation, message)
    }

    /// `findMessage`: the newest match for `ts`, restricted to `authors` when
    /// any are given. An edited message also matches by its latest timestamp.
    pub fn find_message(&self, key: &str, ts: i64, authors: &[String]) -> Option<usize> {
        let conversation = self.conversation(key)?;
        let authors: Vec<&String> = authors.iter().filter(|a| !a.is_empty()).collect();
        for at in (0..conversation.msgs.len()).rev() {
            let message = &conversation.msgs[at];
            if message.ts() != ts && !(message.fields.edit_ts > 0 && message.fields.edit_ts == ts) {
                continue;
            }
            if authors.is_empty() || authors.iter().any(|a| self.effective_author(conversation, message) == a.as_str()) {
                return Some(at);
            }
        }
        None
    }

    /// The core of `addMessage`: dedupe, timeline order, storage, unread.
    ///
    /// `arrival_ms` > 0 means a replayed backlog, placed by arrival whatever
    /// the processing order. `now_ms` is the local clock. `looking` says the
    /// user is looking at this chat (a new incoming message is then read).
    pub fn add_message(
        &mut self,
        key: &str,
        title: &str,
        group: bool,
        mut message: Message,
        arrival_ms: i64,
        now_ms: i64,
        looking: bool,
        contact_name: &str,
        note_to_self: bool,
        note_to_self_title: &str,
    ) -> Added {
        let ts = message.ts();
        let author = match self.conversation(key) {
            Some(conversation) => effective_author(&self.account, conversation, &message).to_owned(),
            None => effective_author(&self.account, &Conversation { key: key.to_owned(), is_group: group, ..Conversation::default() }, &message).to_owned(),
        };
        if self.find_message(key, ts, &[author]).is_some() {
            return Added { inserted: false, index: 0, unarchived: false, unread: false };
        }
        let conversation = self.ensure(key, title, group, contact_name, note_to_self, note_to_self_title);
        let previous_order = conversation.msgs.last().map(|m| m.sort_ts()).unwrap_or(0);
        let order = if arrival_ms > 0 {
            message.fields.order_ts.max(arrival_ms)
        } else {
            message.fields.order_ts.max(now_ms).max(previous_order + 1)
        };
        message.fields.order_ts = order;

        let mut at = conversation.msgs.len();
        while at > 0 && conversation.msgs[at - 1].sort_ts() > message.sort_ts() {
            at -= 1;
        }
        let outgoing = message.fields.outgoing;
        conversation.msgs.insert(at, message);

        let unarchived = conversation.archived;
        if unarchived {
            conversation.archived = false; // activity brings an archived chat back
        }
        let unread = !outgoing && !looking;
        if unread {
            conversation.unread += 1;
        }
        Added { inserted: true, index: at, unarchived, unread }
    }

    /// Pins that have not expired yet, oldest first.
    pub fn active_pins(&self, key: &str, now_ms: i64) -> Vec<PinInfo> {
        self.conversation(key)
            .map(|c| c.pins.iter().filter(|p| !p.is_expired(now_ms)).cloned().collect())
            .unwrap_or_default()
    }

    /// Drops the pins that expired; returns the keys of the current chat.
    pub fn prune_expired_pins(&mut self, now_ms: i64) -> bool {
        let mut changed = false;
        for conversation in &mut self.conversations {
            let before = conversation.pins.len();
            conversation.pins.retain(|pin| !pin.is_expired(now_ms));
            changed |= before != conversation.pins.len();
        }
        changed
    }

    /// Adds a pin: at most three per chat, the fourth replaces the oldest.
    pub fn pin(&mut self, key: &str, pin: PinInfo) -> bool {
        let Some(conversation) = self.conversation_mut(key) else { return false };
        conversation.pins.retain(|p| p.ts != pin.ts);
        conversation.pins.push(pin);
        while conversation.pins.len() > 3 {
            conversation.pins.remove(0);
        }
        true
    }

    /// Removes the pin of one message; returns whether there was one.
    pub fn unpin(&mut self, key: &str, ts: i64) -> bool {
        let Some(conversation) = self.conversation_mut(key) else { return false };
        let before = conversation.pins.len();
        conversation.pins.retain(|p| p.ts != ts);
        before != conversation.pins.len()
    }

    /// A reaction on the message `ts` (matched by `authors`), from `reactor`.
    /// An empty `emoji` removes the reaction.
    pub fn apply_reaction(&mut self, key: &str, ts: i64, authors: &[String], reactor: &str, emoji: &str) -> bool {
        let Some(at) = self.find_message(key, ts, authors) else { return false };
        self.conversation_mut(key).map(|c| c.msgs[at].set_reaction(reactor, emoji)).unwrap_or(false)
    }

    /// An edit of the message `ts`: the text is replaced and the revision
    /// counts up; the preview of the original message goes away.
    pub fn apply_edit(
        &mut self,
        key: &str,
        ts: i64,
        authors: &[String],
        text: &str,
        edit_ts: i64,
        text_styles: Vec<TextStyle>,
        mentions: Vec<Mention>,
    ) -> bool {
        let Some(at) = self.find_message(key, ts, authors) else { return false };
        let Some(message) = self.conversation_mut(key).map(|c| &mut c.msgs[at]) else { return false };
        if edit_ts > message.fields.edit_ts {
            message.fields.edit_ts = edit_ts;
            message.fields.edit_count += 1;
        }
        message.fields.text = text.to_owned();
        message.fields.text_styles = text_styles;
        message.fields.mentions = mentions;
        message.fields.link_preview = LinkPreview::default();
        true
    }

    /// "Delete for everyone": the message stays as a placeholder without text,
    /// attachments, quote, reactions or a poll.
    pub fn apply_delete(&mut self, key: &str, ts: i64, authors: &[String]) -> bool {
        let Some(at) = self.find_message(key, ts, authors) else { return false };
        let Some(message) = self.conversation_mut(key).map(|c| &mut c.msgs[at]) else { return false };
        message.fields.deleted = true;
        message.fields.text.clear();
        message.fields.text_styles.clear();
        message.fields.mentions.clear();
        message.fields.attachments.clear();
        message.fields.quote = Quote::default();
        message.fields.link_preview = LinkPreview::default();
        message.reactions.clear();
        message.fields.has_poll = false;
        message.fields.poll = Poll::default();
        message.fields.has_contact = false;
        message.fields.contact_name.clear();
        message.fields.contact_number.clear();
        message.fields.contact_avatar_id.clear();
        message.fields.contact_avatar.clear();
        message.fields.view_once = false;
        message.fields.view_once_viewed = false;
        message.fields.view_once_expired = false;
        true
    }

    /// Delivery/read state of our own message, and the per-recipient state.
    pub fn set_receipt(&mut self, key: &str, ts: i64, status: i32, recipient: &str, delivered_at_ms: i64, read_at_ms: i64) -> bool {
        let Some(at) = self.find_message(key, ts, &[]) else { return false };
        let Some(message) = self.conversation_mut(key).map(|c| &mut c.msgs[at]) else { return false };
        if !message.fields.outgoing {
            return false;
        }
        message.fields.receipt_status = message.fields.receipt_status.max(status.clamp(0, 2));
        if !recipient.is_empty() {
            if let Some(entry) = message.fields.recipient_receipts.iter_mut().find(|(r, _)| r == recipient) {
                entry.1.status = entry.1.status.max(status.clamp(0, 2));
                entry.1.delivered_at_ms = entry.1.delivered_at_ms.max(delivered_at_ms);
                entry.1.read_at_ms = entry.1.read_at_ms.max(read_at_ms);
            } else {
                message.fields.recipient_receipts.push((
                    recipient.to_owned(),
                    super::records::Receipt { status: status.clamp(0, 2), delivered_at_ms, read_at_ms },
                ));
            }
        }
        true
    }

    /// One vote on the poll message `ts`; keeps the newest per voter.
    pub fn apply_poll_vote(
        &mut self,
        key: &str,
        ts: i64,
        author: &str,
        voter: &str,
        option_indexes: Vec<i32>,
        vote_count: i64,
        vote_ts: i64,
    ) -> bool {
        let Some(at) = self.find_message(key, ts, &[author.to_owned()]) else { return false };
        let Some(message) = self.conversation_mut(key).map(|c| &mut c.msgs[at]) else { return false };
        if !message.fields.has_poll {
            return false;
        }
        match message.votes.iter_mut().find(|(v, _)| v == voter) {
            Some(entry) => {
                // Only a newer vote counts: messages can arrive out of order.
                if vote_count > entry.1.vote_count || (vote_count == entry.1.vote_count && vote_ts > entry.1.vote_ts) {
                    entry.1 = PollVote { option_indexes, vote_count, vote_ts };
                }
            }
            None => message.votes.push((voter.to_owned(), PollVote { option_indexes, vote_count, vote_ts })),
        }
        true
    }

    /// `isEmptyGhost`: an empty one-to-one chat that is not a draft, a timer,
    /// a blocked chat or the open chat.
    pub fn is_empty_ghost(&self, conversation: &Conversation, current: &str, has_draft: bool, has_pending_send: bool) -> bool {
        if conversation.is_group
            || conversation.key.starts_with("g:")
            || !conversation.msgs.is_empty()
            || conversation.blocked
        {
            return false;
        }
        if is_note_to_self(conversation.key.as_str(), &self.account)
            || conversation.key == current
            || !conversation.local_nickname.is_empty()
            || conversation.expiration_seconds > 0
        {
            return false;
        }
        !(has_draft || has_pending_send)
    }

    /// `isHiddenChat`: ghost chats, and groups we left (or that the phone no
    /// longer lists and that have no messages here). The open chat is kept.
    pub fn is_hidden(
        &self,
        conversation: &Conversation,
        current: &str,
        left_group: bool,
        unlisted_group: bool,
        has_draft: bool,
        has_pending_send: bool,
    ) -> bool {
        if self.is_empty_ghost(conversation, current, has_draft, has_pending_send) {
            return true;
        }
        if !conversation.is_group || conversation.key == current {
            return false;
        }
        left_group || (conversation.msgs.is_empty() && unlisted_group)
    }
}

/// `effectiveAuthor` without a store, so a caller that holds a mutable
/// conversation can still ask.
pub fn effective_author<'a>(account: &'a str, conversation: &'a Conversation, message: &'a Message) -> &'a str {
    if !message.fields.author_key.is_empty() {
        return &message.fields.author_key;
    }
    if message.fields.outgoing {
        return account;
    }
    if conversation.is_group {
        ""
    } else {
        &conversation.key
    }
}

/// `isNoteToSelf`: the chat keyed by our own number.
pub fn is_note_to_self(key: &str, account: &str) -> bool {
    !account.is_empty() && key == account
}

impl Message {
    /// The history record of this message (see [`super::records`]).
    pub fn record(&self, conv: &str) -> Value {
        super::records::message(conv, &self.fields)
    }
}

// ---- JSON, for the bridge and the history ---------------------------------

pub fn conversation_to_json(conversation: &Conversation) -> Value {
    json!({
        "key": conversation.key,
        "title": conversation.title,
        "isGroup": conversation.is_group,
        "unread": conversation.unread,
        "storedName": conversation.stored_name,
        "localNickname": conversation.local_nickname,
        "archived": conversation.archived,
        "sigArchived": conversation.sig_archived,
        "muted": conversation.muted,
        "blocked": conversation.blocked,
        "expirationSeconds": conversation.expiration_seconds,
        "msgs": conversation.msgs.iter().map(message_to_json).collect::<Vec<_>>(),
        "pins": conversation.pins.iter().map(|pin| json!({
            "ts": pin.ts, "authorKey": pin.author_key, "by": pin.by,
            "pinnedAtMs": pin.pinned_at_ms, "durationSeconds": pin.duration_seconds
        })).collect::<Vec<_>>(),
    })
}

pub fn message_to_json(message: &Message) -> Value {
    let mut value = message.fields.to_json();
    let object = value.as_object_mut().expect("a message is an object");
    object.insert(
        "reactions".into(),
        Value::Array(
            message
                .reactions
                .iter()
                .map(|(reactor, emoji)| json!({"reactor": reactor, "emoji": emoji}))
                .collect(),
        ),
    );
    object.insert(
        "votes".into(),
        Value::Array(
            message
                .votes
                .iter()
                .map(|(voter, vote)| json!({
                    "voter": voter, "optionIndexes": vote.option_indexes,
                    "voteCount": vote.vote_count, "voteTs": vote.vote_ts
                }))
                .collect(),
        ),
    );
    value
}

pub fn conversation_from_json(value: &Value) -> Conversation {
    let o = value.as_object().cloned().unwrap_or_default();
    Conversation {
        key: text(o.get("key")),
        title: text(o.get("title")),
        is_group: boolean(o.get("isGroup")),
        unread: int(o.get("unread")),
        stored_name: text(o.get("storedName")),
        local_nickname: text(o.get("localNickname")),
        archived: boolean(o.get("archived")),
        sig_archived: boolean(o.get("sigArchived")),
        muted: boolean(o.get("muted")),
        blocked: boolean(o.get("blocked")),
        expiration_seconds: int(o.get("expirationSeconds")),
        msgs: array(o.get("msgs")).iter().map(message_from_json).collect(),
        pins: array(o.get("pins"))
            .iter()
            .map(|value| {
                let pin = value.as_object().cloned().unwrap_or_default();
                PinInfo {
                    ts: long(pin.get("ts")),
                    author_key: text(pin.get("authorKey")),
                    by: text(pin.get("by")),
                    pinned_at_ms: long(pin.get("pinnedAtMs")),
                    duration_seconds: long(pin.get("durationSeconds")),
                }
            })
            .collect(),
    }
}

pub fn message_from_json(value: &Value) -> Message {
    let mut message = Message { fields: super::records::Message::from_json(value), ..Message::default() };
    let o = value.as_object().cloned().unwrap_or_default();
    for value in array(o.get("reactions")) {
        let reaction = value.as_object().cloned().unwrap_or_default();
        message.reactions.push((text(reaction.get("reactor")), text(reaction.get("emoji"))));
    }
    for value in array(o.get("votes")) {
        let vote = value.as_object().cloned().unwrap_or_default();
        message.votes.push((
            text(vote.get("voter")),
            PollVote {
                option_indexes: array(vote.get("optionIndexes")).iter().filter_map(|i| i.as_i64()).map(|i| i as i32).collect(),
                vote_count: long(vote.get("voteCount")),
                vote_ts: long(vote.get("voteTs")),
            },
        ));
    }
    message
}

fn array<'a>(value: Option<&'a Value>) -> &'a [Value] {
    match value {
        Some(Value::Array(values)) => values,
        _ => &[],
    }
}

fn text(value: Option<&Value>) -> String {
    match value {
        Some(Value::String(text)) => text.clone(),
        _ => String::new(),
    }
}

fn boolean(value: Option<&Value>) -> bool {
    matches!(value, Some(Value::Bool(true)))
}

fn long(value: Option<&Value>) -> i64 {
    match value {
        Some(Value::Number(number)) => number.as_i64().or_else(|| number.as_f64().map(|f| f as i64)).unwrap_or(0),
        _ => 0,
    }
}

fn int(value: Option<&Value>) -> i32 {
    long(value).clamp(i32::MIN as i64, i32::MAX as i64) as i32
}

// Unused types the JSON mentions are part of the message fields.
#[allow(dead_code)]
fn _types(_: &Attachment, _: &Poll, _: &Map<String, Value>) {}

#[cfg(test)]
mod tests {
    use super::*;

    fn text_message(ts: i64, text: &str) -> Message {
        Message {
            fields: super::super::records::Message { ts, text: text.into(), sender: "Alice".into(), ..Default::default() },
            ..Message::default()
        }
    }

    fn store(account: &str) -> Store {
        Store { account: account.into(), ..Store::default() }
    }

    #[test]
    fn a_chat_is_created_with_a_sensible_title() {
        let mut store = store("+49111");
        // The number is the fallback title.
        assert_eq!(store.ensure("+49222", "", false, "", false, "Note to Self").title, "+49222");
        // A saved contact name is used when no title is known.
        assert_eq!(store.ensure("+49333", "", false, "+49333contact", false, "Note to Self").title, "+49333contact");
        // The Note to Self chat never shows the raw number.
        let conversation = store.ensure("+49111", "", false, "", true, "Note to Self");
        assert_eq!(conversation.title, "Note to Self");
        // A group keeps the title it was given.
        assert_eq!(store.ensure("g:1", "Team", true, "", false, "Note to Self").title, "Team");
        // An existing chat does not get a second entry.
        store.ensure("g:1", "Other", true, "", false, "Note to Self");
        assert_eq!(store.all().len(), 4);
    }

    #[test]
    fn messages_are_placed_on_the_local_timeline() {
        let mut store = store("+49111");
        store.ensure("c", "Alice", false, "", false, "Note to Self");
        let first = store.add_message("c", "", false, text_message(100, "one"), 0, 1_000, false, "", false, "Note to Self");
        assert!(first.inserted);
        // A live message is placed where it arrived, not by the sender's clock.
        let second = store.add_message("c", "", false, text_message(50, "older"), 0, 1_000, false, "", false, "Note to Self");
        assert!(second.inserted);
        let messages = &store.conversation("c").unwrap().msgs;
        assert_eq!(messages[1].ts(), 50, "a live message lands where it arrived");
        // A replayed backlog keeps its arrival position.
        let backlog = store.add_message("c", "", false, text_message(70, "backlog"), 500, 2_000, false, "", false, "Note to Self");
        assert!(backlog.inserted);
        let messages = &store.conversation("c").unwrap().msgs;
        assert_eq!(messages[0].ts(), 70, "the earlier arrival is placed above");
        // Duplicates are ignored.
        let duplicate = store.add_message("c", "", false, text_message(50, "older"), 0, 1_000, false, "", false, "Note to Self");
        assert!(!duplicate.inserted);
        assert_eq!(store.conversation("c").unwrap().msgs.len(), 3);
    }

    #[test]
    fn a_replayed_backlog_is_ordered_by_arrival_but_an_edit_timestamp_still_matches() {
        let mut store = store("+49111");
        store.ensure("c", "A", false, "", false, "Note to Self");
        store.add_message("c", "", false, text_message(100, "a"), 7_000, 1_000, false, "", false, "Note to Self");
        // A replayed message keeps its arrival position, not "now".
        store.add_message("c", "", false, text_message(50, "b"), 6_000, 1_000, false, "", false, "Note to Self");
        let messages = &store.conversation("c").unwrap().msgs;
        assert_eq!(messages[0].fields.order_ts, 6_000);
        assert_eq!(messages[1].fields.order_ts, 7_000);

        // An edit refers to the original message by its latest timestamp.
        assert!(store.apply_edit("c", 50, &[], "b, edited", 60_000, vec![], vec![]));
        assert!(store.apply_edit("c", 60_000, &[], "b, edited again", 61_000, vec![], vec![]));
        assert_eq!(store.conversation("c").unwrap().msgs[0].fields.text, "b, edited again");
        assert_eq!(store.conversation("c").unwrap().msgs[0].fields.edit_count, 2);
        // An older edit arriving late does not move the revision back.
        assert!(store.apply_edit("c", 50, &[], "late", 55_000, vec![], vec![]));
        assert_eq!(store.conversation("c").unwrap().msgs[0].fields.edit_ts, 61_000);
        assert_eq!(store.conversation("c").unwrap().msgs[0].fields.edit_count, 2);
    }

    #[test]
    fn unread_counts_only_incoming_messages_we_are_not_looking_at() {
        let mut store = store("+49111");
        store.add_message("c", "A", false, text_message(1, "hi"), 0, 10, false, "", false, "Note to Self");
        assert_eq!(store.conversation("c").unwrap().unread, 1);
        store.add_message("c", "", false, text_message(2, "hi"), 0, 10, true, "", false, "Note to Self");
        assert_eq!(store.conversation("c").unwrap().unread, 1, "the open chat is read");
        let mut outgoing = text_message(3, "mine");
        outgoing.fields.outgoing = true;
        store.add_message("c", "", false, outgoing, 0, 10, false, "", false, "Note to Self");
        assert_eq!(store.conversation("c").unwrap().unread, 1, "our own message is not unread");
    }

    #[test]
    fn activity_brings_an_archived_chat_back() {
        let mut store = store("+49111");
        store.add_message("c", "A", false, text_message(1, "hi"), 0, 10, false, "", false, "Note to Self");
        store.conversation_mut("c").unwrap().archived = true;
        let added = store.add_message("c", "", false, text_message(2, "again"), 0, 10, false, "", false, "Note to Self");
        assert!(added.unarchived);
        assert!(!store.conversation("c").unwrap().archived);
        // The second message in an unarchived chat does not rewrite the flag.
        let added = store.add_message("c", "", false, text_message(3, "again"), 0, 10, false, "", false, "Note to Self");
        assert!(!added.unarchived);
    }

    #[test]
    fn authors_identify_our_own_and_the_peer_of_a_one_to_one_chat() {
        let store = store("+49111");
        let mut message = text_message(1, "x");
        // A message without an author key belongs to the chat, or to us.
        let conversation = Conversation { key: "+49222".into(), ..Conversation::default() };
        assert_eq!(store.effective_author(&conversation, &message), "+49222");
        message.fields.outgoing = true;
        assert_eq!(store.effective_author(&conversation, &message), "+49111");
        let group = Conversation { key: "g:1".into(), is_group: true, ..Conversation::default() };
        assert_eq!(store.effective_author(&group, &Message::default()), "");
    }

    #[test]
    fn a_pin_list_keeps_three_and_expires_by_duration() {
        let mut store = store("+49111");
        store.ensure("c", "A", false, "", false, "Note to Self");
        for ts in 1..=3 {
            assert!(store.pin("c", PinInfo { ts, author_key: "au".into(), by: "me".into(), pinned_at_ms: 1_000, duration_seconds: -1 }));
        }
        assert_eq!(store.active_pins("c", 2_000).len(), 3);
        // A fourth pin replaces the oldest.
        store.pin("c", PinInfo { ts: 4, ..PinInfo::default() });
        let pins = store.active_pins("c", 2_000);
        assert_eq!(pins.len(), 3);
        assert_eq!(pins[0].ts, 2);
        // A pin with a duration expires; the permanent ones stay.
        store.pin("c", PinInfo { ts: 9, pinned_at_ms: 5_000, duration_seconds: 1, ..PinInfo::default() });
        assert_eq!(store.active_pins("c", 5_500).last().unwrap().ts, 9);
        assert!(!store.active_pins("c", 6_000).iter().any(|p| p.ts == 9));
        assert!(store.prune_expired_pins(6_000));
        assert!(store.unpin("c", 3));
        assert!(!store.unpin("c", 3));
        assert_eq!(store.active_pins("c", 6_000).len(), 1);
    }

    #[test]
    fn reactions_are_one_per_reactor() {
        let mut store = store("+49111");
        let mut message = text_message(5, "hi");
        message.fields.author_key = "author".into();
        store.add_message("c", "A", false, message, 0, 10, false, "", false, "Note to Self");
        assert!(store.apply_reaction("c", 5, &["author".into()], "+49111", "👍"));
        assert!(!store.apply_reaction("c", 5, &["author".into()], "+49111", "👍"), "the same reaction changes nothing");
        assert!(store.apply_reaction("c", 5, &[], "+49111", "🎉"));
        assert_eq!(store.conversation("c").unwrap().msgs[0].reactions, vec![("+49111".to_string(), "🎉".to_string())]);
        assert!(store.apply_reaction("c", 5, &[], "+49111", ""));
        assert!(store.conversation("c").unwrap().msgs[0].reactions.is_empty());
        assert!(!store.apply_reaction("c", 6, &[], "+49111", "👍"), "no such message");
    }

    #[test]
    fn a_deleted_message_stays_as_a_placeholder() {
        let mut store = store("+49111");
        let mut message = text_message(5, "secret");
        message.fields.author_key = "author".into();
        message.fields.attachments = vec![Default::default()];
        message.fields.quote = Quote { valid: true, ..Quote::default() };
        message.fields.has_poll = true;
        message.fields.view_once = true;
        message.reactions.push(("+49111".into(), "👍".into()));
        store.add_message("c", "A", false, message, 0, 10, false, "", false, "Note to Self");
        assert!(store.apply_delete("c", 5, &["author".into()]));
        let deleted = &store.conversation("c").unwrap().msgs[0];
        assert!(deleted.fields.deleted);
        assert!(deleted.fields.text.is_empty());
        assert!(deleted.fields.attachments.is_empty());
        assert!(!deleted.fields.quote.valid);
        assert!(!deleted.fields.has_poll);
        assert!(!deleted.fields.view_once);
        assert!(deleted.reactions.is_empty());
    }

    #[test]
    fn an_edit_clears_the_preview_and_keeps_the_original_timestamp() {
        let mut store = store("+49111");
        let mut message = text_message(5, "before");
        message.fields.link_preview = LinkPreview { url: "https://example.com".into(), title: "T".into(), ..LinkPreview::default() };
        store.add_message("c", "A", false, message, 0, 10, false, "", false, "Note to Self");
        let styles = vec![super::super::records::TextStyle { start: 0, length: 5, style: "BOLD".into() }];
        assert!(store.apply_edit("c", 5, &[], "after", 9, styles.clone(), vec![]));
        let edited = &store.conversation("c").unwrap().msgs[0];
        assert_eq!(edited.fields.text, "after");
        assert_eq!(edited.ts(), 5, "the message keeps its identity");
        assert_eq!(edited.latest_ts(), 9);
        assert_eq!(edited.fields.text_styles.len(), 1);
        assert!(edited.fields.link_preview.url.is_empty(), "the edit cleared the preview");
    }

    #[test]
    fn poll_counts_follow_each_voters_winning_vote() {
        let mut message = text_message(5, "");
        message.fields.author_key = "author".into();
        message.fields.has_poll = true;
        message.fields.poll = Poll { question: "Tea?".into(), options: vec!["yes".into(), "no".into()], ..Poll::default() };
        let added = {
            let mut store = store("+49111");
            store.add_message("c", "A", false, message, 0, 10, false, "", false, "Note to Self");
            assert!(store.apply_poll_vote("c", 5, "author", "+49111", vec![0], 1, 100));
            // An out-of-order older vote does not win.
            assert!(store.apply_poll_vote("c", 5, "author", "+49111", vec![1], 0, 90));
            assert!(store.apply_poll_vote("c", 5, "author", "+49222", vec![1], 1, 100));
            assert!(store.apply_poll_vote("c", 5, "author", "+49222", vec![], 2, 110), "taking a vote back");
            store.conversation("c").unwrap().msgs[0].clone()
        };
        assert_eq!(added.option_counts(), vec![1, 0]);
        assert_eq!(added.top_count(), 1);
        assert_eq!(added.vote_of("+49222"), Vec::<i32>::new());
        assert_eq!(added.vote_of("+49111"), vec![0]);
    }

    #[test]
    fn receipts_are_recorded_per_recipient_of_our_own_message() {
        let mut store = store("+49111");
        let mut message = text_message(5, "mine");
        message.fields.outgoing = true;
        message.fields.author_key = "+49111".into();
        store.add_message("c", "A", false, message, 0, 10, false, "", false, "Note to Self");
        assert!(store.set_receipt("c", 5, 1, "+49222", 100, 0));
        assert!(store.set_receipt("c", 5, 2, "+49222", 100, 200));
        assert!(store.set_receipt("c", 5, 0, "+49333", 0, 0), "a delayed delivery notice does not take the state back");
        let message = &store.conversation("c").unwrap().msgs[0];
        assert_eq!(message.fields.receipt_status, 2);
        assert_eq!(message.fields.recipient_receipts.len(), 2);
        // An incoming message never gets a receipt state.
        let mut incoming = text_message(6, "theirs");
        incoming.fields.author_key = "+49222".into();
        store.add_message("c", "", false, incoming, 0, 10, false, "", false, "Note to Self");
        assert!(!store.set_receipt("c", 6, 2, "", 0, 0));
    }

    #[test]
    fn ghost_and_hidden_chats_follow_the_list_rules() {
        let mut store = store("+49111");
        let conversation = store.ensure("+49222", "Bob", false, "", false, "Note to Self").clone();
        assert!(store.is_empty_ghost(&conversation, "", false, false));
        assert!(!store.is_empty_ghost(&conversation, "+49222", false, false), "the open chat is kept");
        assert!(!store.is_empty_ghost(&conversation, "", true, false), "a draft keeps it");
        assert!(!store.is_empty_ghost(&conversation, "", false, true), "a pending send keeps it");
        let mut blocked = conversation.clone();
        blocked.blocked = true;
        assert!(!store.is_empty_ghost(&blocked, "", false, false));
        let mut own = store.ensure("+49111", "", false, "", true, "Note to Self").clone();
        own.title = "Note to Self".into();
        assert!(!store.is_empty_ghost(&own, "", false, false), "Note to Self is never a ghost");

        let mut group = conversation.clone();
        group.key = "g:1".into();
        group.is_group = true;
        assert!(!store.is_empty_ghost(&group, "", false, false));
        assert!(store.is_hidden(&group, "", true, false, false, false), "a left group is hidden");
        assert!(store.is_hidden(&group, "g:1", true, false, false, false) == false, "the open chat is kept");
        assert!(store.is_hidden(&group, "", false, true, false, false), "an unlisted group without messages is hidden");
        group.msgs.push(text_message(1, "hi"));
        assert!(!store.is_hidden(&group, "", false, true, false, false), "a chat with history stays");
    }

    #[test]
    fn conversations_survive_a_round_trip_through_json() {
        let mut store = store("+49111");
        let mut message = text_message(5, "hi");
        message.reactions.push(("+49222".into(), "👍".into()));
        message.votes.push(("+49222".into(), PollVote { option_indexes: vec![1], vote_count: 2, vote_ts: 3 }));
        store.add_message("c", "A", false, message, 0, 10, false, "", false, "Note to Self");
        store.pin("c", PinInfo { ts: 5, pinned_at_ms: 1, duration_seconds: 60, ..PinInfo::default() });
        store.conversation_mut("c").unwrap().unread = 2;
        let json = conversation_to_json(store.conversation("c").unwrap());
        let back = conversation_from_json(&json);
        assert_eq!(back.title, "A");
        assert_eq!(back.unread, 2);
        assert_eq!(back.msgs[0].fields.text, "hi");
        assert_eq!(back.msgs[0].reactions[0].1, "👍");
        assert_eq!(back.msgs[0].votes[0].1.option_indexes, vec![1]);
        assert_eq!(back.pins[0].duration_seconds, 60);
    }
}
