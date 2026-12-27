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

/// A message the [`Store::expire`] sweep changed: either removed (its timer ran
/// out) or kept as a placeholder (an unopened View Once item that got too old).
pub struct Expired {
    pub key: String,
    /// The message as it was, so the caller can delete its files.
    pub message: Message,
    pub removed: bool,
}

/// A display name learnt from a history record (`m`), for the profile-name map.
pub struct LearntName {
    pub key: String,
    pub name: String,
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
    /// All account ids signed in (one per account key). A composite chat key
    /// belongs to the account whose id is its local part for a direct "Note to Self" chat.
    pub accounts: Vec<String>,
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

    /// Sets our own number: the author of outgoing messages.
    pub fn set_account(&mut self, account: &str) {
        self.account = account.to_owned();
        if !account.is_empty() && !self.accounts.iter().any(|a| a == account) {
            self.accounts.push(account.to_owned());
        }
    }

    fn owns_account(&self, key: &str) -> bool {
        // Note to Self exists only for Signal. A Matrix conversation keyed by our own
        // user id is not a Note to Self chat.
        if super::accounts::conversation_backend(key) != "signal" {
            return false;
        }
        let local = super::accounts::chat_local_key(key);
        (!self.account.is_empty() && local == self.account) || self.accounts.iter().any(|a| a == &local)
    }

    /// One conversation field, by the name the widget side uses. Booleans arrive
    /// as `true`/`false`, numbers as decimal text — the only shapes that cross the
    /// bridge without a type per setter.
    pub fn set_field(&mut self, key: &str, field: &str, value: &str) -> bool {
        let Some(conversation) = self.conversation_mut(key) else { return false };
        match field {
            "title" => conversation.title = value.to_owned(),
            "isGroup" => conversation.is_group = value == "true",
            "unread" => conversation.unread = value.parse().unwrap_or(0),
            "storedName" => conversation.stored_name = value.to_owned(),
            "localNickname" => conversation.local_nickname = value.to_owned(),
            "archived" => conversation.archived = value == "true",
            "sigArchived" => conversation.sig_archived = value == "true",
            "muted" => conversation.muted = value == "true",
            "blocked" => conversation.blocked = value == "true",
            "expirationSeconds" => conversation.expiration_seconds = value.parse().unwrap_or(0),
            _ => return false,
        }
        true
    }

    /// A message the caller adds without the receive rules: the local preview of
    /// a send, a forward or a shared item. `order_ts` > 0 places it explicitly.
    ///
    /// It is not a duplicate check and does not touch the unread counter — the
    /// caller already decided that this message is visible.
    pub fn insert_message(&mut self, key: &str, order_ts: i64, mut message: Message) -> i32 {
        let conversation = self.ensure(key, key, false, "", false, "");
        if order_ts > 0 {
            message.fields.order_ts = order_ts;
        }
        let at = message_order(&conversation.msgs, message.sort_ts());
        conversation.msgs.insert(at, message);
        at as i32
    }

    /// Replaces a message in place: a send that got its real timestamp, an edit of
    /// the extras, an attachment or a preview that arrived later.
    ///
    /// The local timeline position is kept unless the replacement carries one, and
    /// the chat is re-sorted, because the timestamp may have moved.
    pub fn replace_message(&mut self, key: &str, ts: i64, authors: &[String], message: Message) -> bool {
        self.replace_with_positions(key, ts, authors, message).is_some()
    }

    /// Return the original and final positions for the widget snapshot. A
    /// timestamp alone cannot identify the original row after a send or move.
    pub(crate) fn replace_with_positions(
        &mut self,
        key: &str,
        ts: i64,
        authors: &[String],
        mut message: Message,
    ) -> Option<(usize, usize)> {
        let at = self.find_message(key, ts, authors)?;
        let messages = &mut self.conversation_mut(key)?.msgs;
        if message.fields.order_ts <= 0 {
            message.fields.order_ts = messages[at].fields.order_ts;
        }
        let old_order = messages[at].sort_ts();
        let new_order = message.sort_ts();
        messages[at] = message;
        if old_order == new_order {
            return Some((at, at));
        }
        // A stable sort keeps exactly the preceding ties ahead of this row.
        let preceding_ties = messages[..at].iter().filter(|m| m.sort_ts() == new_order).count();
        messages.sort_by_key(Message::sort_ts);
        let first = messages.partition_point(|m| m.sort_ts() < new_order);
        Some((at, first + preceding_ties))
    }

    /// Drops one message (a preview that failed, history the user deleted).
    pub fn remove_message(&mut self, key: &str, ts: i64, authors: &[String]) -> bool {
        let Some(at) = self.find_message(key, ts, authors) else { return false };
        let Some(conversation) = self.conversation_mut(key) else { return false };
        conversation.msgs.remove(at);
        true
    }

    /// Ends a poll early (only its author can, which `authors` enforces).
    pub fn terminate_poll(&mut self, key: &str, ts: i64, authors: &[String]) -> bool {
        let Some(at) = self.find_message(key, ts, authors) else { return false };
        let Some(message) = self.conversation_mut(key).map(|c| &mut c.msgs[at]) else { return false };
        if message.fields.deleted || !message.fields.has_poll || message.fields.poll.terminated {
            return false;
        }
        message.fields.poll.terminated = true;
        true
    }

    /// Starts the timer of every incoming message that got one while we were not
    /// looking at the chat. Returns the messages that were updated.
    pub fn start_incoming_expiration(&mut self, key: &str, now_ms: i64) -> Vec<Message> {
        let Some(conversation) = self.conversation_mut(key) else { return Vec::new() };
        let mut out = Vec::new();
        for message in &mut conversation.msgs {
            if message.fields.outgoing || message.fields.expires_in_seconds <= 0 || message.fields.expiration_start_ms > 0 {
                continue;
            }
            message.fields.expiration_start_ms = now_ms;
            out.push(message.clone());
        }
        out
    }

    /// The expiry sweep: an unopened View Once item older than 45 days becomes a
    /// placeholder without media, a message whose timer ran out is dropped.
    pub fn expire(&mut self, now_ms: i64) -> Vec<Expired> {
        const VIEW_ONCE_MAX_AGE_MS: i64 = 45 * 24 * 60 * 60 * 1000;
        let mut out = Vec::new();
        for conversation in &mut self.conversations {
            let key = conversation.key.clone();
            let mut at = conversation.msgs.len();
            while at > 0 {
                at -= 1;
                let message = &mut conversation.msgs[at];
                if message.fields.view_once
                    && !message.fields.view_once_viewed
                    && !message.fields.view_once_expired
                    && now_ms - message.ts() >= VIEW_ONCE_MAX_AGE_MS
                {
                    message.fields.view_once_expired = true;
                    message.fields.attachments.clear();
                    message.fields.text.clear();
                    message.fields.text_styles.clear();
                    message.fields.mentions.clear();
                    message.fields.quote = Quote::default();
                    out.push(Expired { key: key.clone(), message: message.clone(), removed: false });
                    continue;
                }
                if message.fields.expires_in_seconds <= 0 || message.fields.expiration_start_ms <= 0 {
                    continue;
                }
                if now_ms - message.fields.expiration_start_ms < message.fields.expires_in_seconds as i64 * 1000 {
                    continue;
                }
                let removed = conversation.msgs.remove(at);
                out.push(Expired { key: key.clone(), message: removed, removed: true });
            }
        }
        out
    }

    /// Applies one record of the history file, in file order.
    ///
    /// `group_title`, `contact_name` and `note_to_self_title` are C++-side facts
    /// (a translation, the saved contact name) the store cannot know itself.
    pub fn load_record(&mut self, record: &Value, group_title: &str, contact_name: &str, note_to_self_title: &str) -> Option<LearntName> {
        let o = record.as_object()?;
        let key = text(o.get("c"));
        if key.is_empty() {
            return None;
        }
        let tag = text(o.get("t"));
        let group = super::accounts::is_group_key(&key);
        let title = if group { group_title } else { key.as_str() };
        let note_to_self = self.owns_account(&key);
        
        match tag.as_str() {
            "m" => {
                let message = super::records::message_from_record(record);
                let learnt = if !message.outgoing && !message.sender.is_empty() && !message.author_key.is_empty() && message.sender != message.author_key {
                    Some(LearntName { key: message.author_key.clone(), name: message.sender.clone() })
                } else {
                    None
                };
                let conversation = self.ensure(&key, title, group, contact_name, note_to_self, note_to_self_title);
                let loaded = Message { fields: message, ..Message::default() };
                let at = message_order(&conversation.msgs, loaded.sort_ts());
                conversation.msgs.insert(at, loaded);
                return learnt;
            }
            "n" => {
                let name = text(o.get("n")).to_owned();
                let conversation = self.ensure(&key, title, group, contact_name, note_to_self, note_to_self_title);
                conversation.stored_name = name.clone();
                if !name.is_empty() && conversation.local_nickname.is_empty() {
                    conversation.title = name;
                }
            }
            "p" => {
                let nickname = text(o.get("n")).to_owned();
                let conversation = self.ensure(&key, title, group, contact_name, note_to_self, note_to_self_title);
                conversation.local_nickname = nickname.clone();
                conversation.title = if !nickname.is_empty() {
                    nickname
                } else if !contact_name.is_empty() {
                    contact_name.to_owned()
                } else if conversation.stored_name.is_empty() {
                    key.clone()
                } else {
                    conversation.stored_name.clone()
                };
            }
            "d" => self.remove(&key),
            "u" => {
                let au = text(o.get("au")).to_owned();
                let ts = long(o.get("ts"));
                let authors: Vec<String> = if au.is_empty() { Vec::new() } else { vec![au] };
                if let Some(at) = self.find_message(&key, ts, &authors) {
                    if let Some(message) = self.conversation_mut(&key).map(|c| &mut c.msgs[at]) {
                        super::records::apply_extras(&mut message.fields, o.get("d").unwrap_or(&Value::Null));
                    }
                }
            }
            "r" => {
                let au = text(o.get("au")).to_owned();
                let ts = long(o.get("ts"));
                let authors: Vec<String> = if au.is_empty() { Vec::new() } else { vec![au] };
                let by = text(o.get("by"));
                let emoji = text(o.get("e")).to_owned();
                self.apply_reaction(&key, ts, &authors, &by, &emoji);
            }
            "pv" => {
                let au = text(o.get("au")).to_owned();
                let ts = long(o.get("ts"));
                let authors: Vec<String> = if au.is_empty() { Vec::new() } else { vec![au.clone()] };
                let by = text(o.get("by"));
                if by.is_empty() {
                    return None;
                }
                let options = self.conversation(&key).and_then(|c| self.find_message(&key, ts, &authors).map(|at| c.msgs[at].fields.poll.options.len())).unwrap_or(0);
                let mut indexes: Vec<i32> = Vec::new();
                for value in array(o.get("oi")) {
                    if let Some(index) = value.as_i64() {
                        if index >= 0 && (index as usize) < options {
                            indexes.push(index as i32);
                        }
                    }
                }
                self.apply_poll_vote(&key, ts, &au, &by, indexes, long(o.get("vc")), long(o.get("vt")));
            }
            "pi" => {
                let ts = long(o.get("ts"));
                let au = text(o.get("au"));
                if boolean(o.get("rm")) {
                    let conversation = self.conversation_mut(&key);
                    if let Some(conversation) = conversation {
                        conversation.pins.retain(|p| !(p.ts == ts && (au.is_empty() || p.author_key == au)));
                    }
                    return None;
                }
                let authors: Vec<String> = if au.is_empty() { Vec::new() } else { vec![au.to_owned()] };
                if self.find_message(&key, ts, &authors).is_none() {
                    return None;
                }
                let pin = PinInfo {
                    ts,
                    author_key: au.to_owned(),
                    by: text(o.get("by")).to_owned(),
                    pinned_at_ms: long(o.get("at")),
                    duration_seconds: long(o.get("d")),
                };
                if let Some(conversation) = self.conversation_mut(&key) {
                    conversation.pins.retain(|p| !(p.ts == pin.ts && (p.author_key == pin.author_key || pin.author_key.is_empty())));
                    conversation.pins.push(pin);
                    while conversation.pins.len() > 3 {
                        conversation.pins.remove(0);
                    }
                }
            }
            "k" => {
                let muted = boolean(o.get("v"));
                self.ensure(&key, title, group, contact_name, note_to_self, note_to_self_title).muted = muted;
            }
            "e" => {
                let seconds = int(o.get("v"));
                self.ensure(&key, title, group, contact_name, note_to_self, note_to_self_title).expiration_seconds = seconds;
            }
            "a" => {
                let archived = boolean(o.get("v"));
                let sig_archived = boolean(o.get("s"));
                let conversation = self.ensure(&key, title, group, contact_name, note_to_self, note_to_self_title);
                conversation.archived = archived;
                conversation.sig_archived = sig_archived;
            }
            "b" => {
                let blocked = boolean(o.get("v"));
                self.ensure(&key, title, group, contact_name, note_to_self, note_to_self_title).blocked = blocked;
            }
            _ => return None,
        }
        None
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
        let Some(conversation) = self.conversation_mut(key) else { return false };
        // A deleted message cannot stay pinned; pins may name it by its original
        // timestamp or by the timestamp of its latest revision.
        let message_ts = conversation.msgs[at].ts();
        let edit_ts = conversation.msgs[at].fields.edit_ts;
        conversation
            .pins
            .retain(|p| !(p.ts == ts || p.ts == message_ts || (edit_ts > 0 && p.ts == edit_ts)));
        let message = &mut conversation.msgs[at];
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
        if self.owns_account(&conversation.key)
            || conversation.key == current
            || !conversation.local_nickname.is_empty()
            || conversation.expiration_seconds > 0
        {
            return false;
        }
        !(has_draft || has_pending_send)
    }

    /// `isHiddenChat`: ghost chats, and groups that are gone from the account:
    /// we left them, or the phone's group list no longer has them. The history
    /// stays, the open chat is kept.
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
        left_group || unlisted_group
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

/// Where a message with `sort_ts` belongs in a chat ordered by `sort_ts`: after
/// everything that arrived no later.
pub fn message_order(messages: &[Message], sort_ts: i64) -> usize {
    let mut at = messages.len();
    while at > 0 && messages[at - 1].sort_ts() > sort_ts {
        at -= 1;
    }
    at
}

/// `isNoteToSelf`: the chat keyed by our own number (Signal only).
pub fn is_note_to_self(key: &str, account: &str) -> bool {
    !account.is_empty()
        && super::accounts::conversation_backend(key) == "signal"
        && super::accounts::chat_local_key(key) == account
}

impl Message {
    /// The history record of this message (see [`super::records`]).
    pub fn record(&self, conv: &str) -> Value {
        super::records::message(conv, &self.fields)
    }
}

// ---- JSON, for the bridge and the history ---------------------------------

/// The fields of a conversation without its messages and pins: all a field
/// write (`set_field`) can change, and small enough to answer with.
pub fn header_to_json(conversation: &Conversation) -> Value {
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
    })
}

fn header_with_pins(conversation: &Conversation) -> Value {
    let mut value = header_to_json(conversation);
    value["pins"] = Value::Array(conversation.pins.iter().map(pin_to_json).collect());
    value
}

pub fn conversation_to_json(conversation: &Conversation) -> Value {
    let mut value = header_with_pins(conversation);
    value["msgs"] = Value::Array(conversation.msgs.iter().map(message_to_json).collect());
    value
}

// Bound the temporary JSON trees on both sides of the bridge. The caller
// consumes the pages synchronously, without yielding to the event loop.
const SNAPSHOT_PAGE_SIZE: usize = 128;

pub fn snapshot_page(conversation: &Conversation, offset: usize) -> Value {
    let mut value = if offset == 0 {
        let mut header = header_with_pins(conversation);
        header["messageCount"] = json!(conversation.msgs.len());
        header
    } else {
        Value::Object(Map::new())
    };
    let remaining = conversation.msgs.get(offset..).unwrap_or_default();
    value["msgs"] = Value::Array(remaining.iter().take(SNAPSHOT_PAGE_SIZE).map(message_to_json).collect());
    value
}

pub fn pin_to_json(pin: &PinInfo) -> Value {
    json!({
        "ts": pin.ts, "authorKey": pin.author_key, "by": pin.by,
        "pinnedAtMs": pin.pinned_at_ms, "durationSeconds": pin.duration_seconds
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
    let o = super::records::object(value);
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
                let pin = super::records::object(value);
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
    let o = super::records::object(value);
    for value in array(o.get("reactions")) {
        let reaction = super::records::object(value);
        message.reactions.push((text(reaction.get("reactor")), text(reaction.get("emoji"))));
    }
    for value in array(o.get("votes")) {
        let vote = super::records::object(value);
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
        assert!(store.is_hidden(&group, "", false, true, false, false), "an unlisted group is hidden");
        group.msgs.push(text_message(1, "hi"));
        assert!(store.is_hidden(&group, "", false, true, false, false), "a group left elsewhere stays hidden with its history");
        assert!(!store.is_hidden(&group, "g:1", false, true, false, false), "the open chat is kept");
        assert!(!store.is_hidden(&group, "", false, false, false, false), "a group the phone lists is kept");
    }

    #[test]
    fn a_message_can_be_inserted_replaced_and_removed() {
        let mut store = store("+49111");
        store.ensure("c", "Alice", false, "", false, "Note to Self");
        assert_eq!(store.insert_message("c", 0, text_message(100, "one")), 0);
        // An explicit order places the preview at its arrival position.
        assert_eq!(store.insert_message("c", 500, text_message(90, "two")), 1);
        assert_eq!(store.insert_message("c", 400, text_message(80, "three")), 1, "an earlier arrival is placed above");
        let messages = &store.conversation("c").unwrap().msgs;
        assert_eq!(messages.iter().map(|m| m.ts()).collect::<Vec<_>>(), vec![100, 80, 90]);
        // Replacing keeps the local timeline position when none is carried.
        let mut edited = text_message(80, "three (edited)");
        edited.fields.author_key = "author".into();
        assert!(store.replace_message("c", 80, &[], edited));
        let message = &store.conversation("c").unwrap().msgs[1];
        assert_eq!(message.fields.text, "three (edited)");
        assert_eq!(message.fields.order_ts, 400);
        // A replacement with a later timestamp moves the message and re-sorts.
        let mut moved = text_message(800, "now last");
        moved.fields.order_ts = 800;
        assert!(store.replace_message("c", 80, &[], moved));
        let messages = &store.conversation("c").unwrap().msgs;
        assert_eq!(messages.last().unwrap().ts(), 800);
        // Removal is by timestamp and optional author.
        assert!(store.remove_message("c", 90, &[]));
        assert!(!store.remove_message("c", 90, &[]));
        assert_eq!(store.conversation("c").unwrap().msgs.len(), 2);
        assert!(!store.replace_message("c", 90, &[], text_message(90, "gone")));
    }

    #[test]
    fn replacement_positions_match_a_stable_sort_even_with_ties() {
        for from in 0..6 {
            for new_order in 9..=13 {
                let mut store = store("me");
                for i in 0..6 {
                    store.insert_message("c", 10 + i / 2, text_message(100 + i, "original"));
                }
                let mut expected = store.conversation("c").unwrap().msgs.clone();
                let ts = expected[from].ts();
                let mut replacement = text_message(ts, "edited");
                replacement.fields.order_ts = new_order;
                expected[from] = replacement.clone();
                expected.sort_by_key(Message::sort_ts);
                let target = expected.iter().position(|m| m.ts() == ts).unwrap();
                assert_eq!(
                    store.replace_with_positions("c", ts, &[], replacement),
                    Some((from, target))
                );
                let actual = &store.conversation("c").unwrap().msgs;
                assert!(actual.iter().map(Message::ts).eq(expected.iter().map(Message::ts)));
                assert_eq!(actual[target].fields.text, "edited");
            }
        }
    }

    #[test]
    fn the_sweep_removes_expiring_messages_and_empties_old_view_once_items() {
        let mut store = store("+49111");
        let mut once = text_message(1, "photo");
        once.fields.view_once = true;
        once.fields.attachments = vec![Default::default()];
        store.insert_message("c", 0, once);
        let mut timer = text_message(2, "bye");
        timer.fields.expires_in_seconds = 60;
        timer.fields.expiration_start_ms = 1_000;
        store.insert_message("c", 0, timer);

        // Nothing expires before its time.
        assert!(store.expire(1_500).is_empty());
        // The timer runs out: the message is removed.
        let expired = store.expire(61_000);
        assert_eq!(expired.len(), 1);
        assert!(expired[0].removed);
        assert_eq!(expired[0].key, "c");
        assert_eq!(expired[0].message.ts(), 2);
        assert_eq!(store.conversation("c").unwrap().msgs.len(), 1);

        // An unopened View Once item older than 45 days stays as a placeholder.
        let day = 24 * 60 * 60 * 1000;
        let expired = store.expire(1 + 46 * day);
        assert_eq!(expired.len(), 1);
        assert!(!expired[0].removed);
        let kept = &store.conversation("c").unwrap().msgs[0];
        assert!(kept.fields.view_once_expired);
        assert!(kept.fields.attachments.is_empty());
        assert!(kept.fields.text.is_empty());
        // A second sweep does not report it again.
        assert!(store.expire(1 + 60 * day).is_empty());
    }

    #[test]
    fn history_records_rebuild_a_conversation() {
        let mut store = store("+49111");
        let message = super::super::records::message(
            "c",
            &super::super::records::Message { ts: 10, text: "hi".into(), sender: "Alice".into(), author_key: "+49222".into(), ..Default::default() },
        );
        let learnt = store.load_record(&message, "Group", "", "Note to Self").expect("a sender name is learnt");
        assert_eq!((learnt.key.as_str(), learnt.name.as_str()), ("+49222", "Alice"));
        assert_eq!(store.conversation("c").unwrap().msgs.len(), 1);

        // A reaction and a poll vote attach to the message they name.
        let reaction = super::super::records::reaction("c", 10, "+49222", "+49111", "👍");
        store.load_record(&reaction, "Group", "", "Note to Self");
        assert_eq!(store.conversation("c").unwrap().msgs[0].reactions, vec![("+49111".to_string(), "👍".to_string())]);

        // Name, nickname, mute, timer, archive, block.
        store.load_record(&super::super::records::name("c", "Alice B."), "Group", "", "Note to Self");
        assert_eq!(store.conversation("c").unwrap().title, "Alice B.");
        store.load_record(&super::super::records::nickname("c", "Ali"), "Group", "", "Note to Self");
        assert_eq!(store.conversation("c").unwrap().title, "Ali");
        store.load_record(&super::super::records::mute("c", true), "Group", "", "Note to Self");
        store.load_record(&super::super::records::expiration("c", 60), "Group", "", "Note to Self");
        store.load_record(&super::super::records::archive("c", true, true), "Group", "", "Note to Self");
        store.load_record(&super::super::records::blocked("c", true), "Group", "", "Note to Self");
        let conversation = store.conversation("c").unwrap();
        assert!(conversation.muted && conversation.archived && conversation.sig_archived && conversation.blocked);
        assert_eq!(conversation.expiration_seconds, 60);

        // A pin and its removal.
        store.load_record(&super::super::records::pin("c", 10, "+49222", "+49111", 100, -1, false), "Group", "", "Note to Self");
        assert_eq!(store.conversation("c").unwrap().pins.len(), 1);
        store.load_record(&super::super::records::pin("c", 10, "+49222", "", 0, -1, true), "Group", "", "Note to Self");
        assert!(store.conversation("c").unwrap().pins.is_empty());

        // A deletion record drops the conversation.
        store.load_record(&Value::Object(serde_json::Map::from_iter([
            ("t".to_string(), json!("d")),
            ("c".to_string(), json!("c")),
        ])), "Group", "", "Note to Self");
        assert!(!store.has("c"));
    }

    #[test]
    fn matrix_has_no_note_to_self_chat() {
        let mut store = store("@me:example.org");
        let signal = super::super::accounts::account_key("signal", "+49111");
        let matrix = super::super::accounts::account_key("matrix", "@me:example.org");
        store.set_account("+49111");
        store.set_account("@me:example.org");
        let signal_self = super::super::accounts::chat_key(&signal, "+49111");
        let matrix_self = super::super::accounts::chat_key(&matrix, "@me:example.org");
        assert!(super::is_note_to_self(&signal_self, "+49111"));
        assert!(!super::is_note_to_self(&matrix_self, "@me:example.org"));

        let message = super::super::records::message(
            &matrix_self,
            &super::super::records::Message { ts: 10, text: "hi".into(), sender: "Me".into(), ..Default::default() },
        );
        store.load_record(&message, "Group", "", "Note to Self");
        assert_ne!(store.conversation(&matrix_self).unwrap().title, "Note to Self");
    }

    #[test]
    fn conversation_fields_are_settable_by_name() {
        let mut store = store("+49111");
        store.ensure("c", "Alice", false, "", false, "Note to Self");
        assert!(store.set_field("c", "title", "Alicia"));
        assert!(store.set_field("c", "unread", "3"));
        assert!(store.set_field("c", "archived", "true"));
        assert!(store.set_field("c", "blocked", "true"));
        assert!(store.set_field("c", "expirationSeconds", "60"));
        let conversation = store.conversation("c").unwrap();
        assert_eq!((conversation.title.as_str(), conversation.unread), ("Alicia", 3));
        assert!(conversation.archived && conversation.blocked);
        assert_eq!(conversation.expiration_seconds, 60);
        assert!(!store.set_field("c", "nonsense", "1"));
        assert!(!store.set_field("unknown", "title", "x"));
        // Our own number is the author of outgoing messages.
        store.set_account("+49222");
        assert_eq!(store.account, "+49222");
    }

    #[test]
    fn snapshot_pages_preserve_the_entire_conversation_in_order() {
        let mut chat = Conversation {
            key: "c".into(),
            title: "Conversation".into(),
            unread: 2,
            pins: vec![PinInfo {
                ts: 1,
                duration_seconds: -1,
                ..Default::default()
            }],
            ..Default::default()
        };
        assert_eq!(snapshot_page(&chat, 0)["messageCount"], 0);
        assert_eq!(snapshot_page(&chat, 0)["msgs"], json!([]));
        for i in 0..=SNAPSHOT_PAGE_SIZE * 2 {
            let mut message = text_message(i as i64 + 1, &format!("message {i}"));
            if i == SNAPSHOT_PAGE_SIZE {
                message.reactions.push(("Alice".into(), "👍".into()));
                message.fields.attachments.push(Attachment {
                    thumb: "YWJj".into(),
                    ..Default::default()
                });
            }
            chat.msgs.push(message);
        }
        let mut first = snapshot_page(&chat, 0);
        assert_eq!(first["messageCount"], chat.msgs.len());
        first.as_object_mut().unwrap().remove("messageCount");
        let messages = first["msgs"].as_array_mut().unwrap();
        assert_eq!(messages.len(), SNAPSHOT_PAGE_SIZE);
        for expected in [SNAPSHOT_PAGE_SIZE, 1, 0] {
            let mut next = snapshot_page(&chat, messages.len());
            let page = next["msgs"].as_array_mut().unwrap();
            assert_eq!(page.len(), expected);
            messages.append(page);
        }
        assert_eq!(first, conversation_to_json(&chat));
        assert_eq!(snapshot_page(&chat, usize::MAX)["msgs"], json!([]));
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
