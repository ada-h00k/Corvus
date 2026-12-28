//! CXX-Qt bridge for the conversation store
//! ([`crate::domain::conversations`]).
//!
//! The generated C++ class is `corvus::core::ConversationsCore`; every
//! `Conversations` wrapper in `src/Conversations.cpp` owns its own instance,
//! so separate main windows never share conversations. The Qt Widgets front
//! end keeps no copy of the conversations: `MainWindow` asks this object for a
//! snapshot (JSON text) and
//! hands every change back through the invokables below, so the messages have
//! one owner.
//!
//! A `Conversation` and its `QList<Message>` have no CXX-Qt mapping, so a chat
//! crosses as JSON. The widget adapter reads large snapshots in pages to
//! bound temporary allocations on both sides.
//!
//! Facts the store cannot know by itself arrive as arguments: the translated
//! group and "Note to Self" titles, the saved contact name, whether the user is
//! looking at a chat, and the local clock.

#[cxx_qt::bridge(namespace = "corvus::core")]
pub mod qobject {
    unsafe extern "C++" {
        // Tells cxx that Qt's implicitly shared value types may cross the bridge
        // by value (they are relocatable even though they have a destructor).
        include!("cxx-qt-lib/assertion_utils.h");

        include!("cxx-qt-lib/qbytearray.h");
        #[namespace = ""]
        type QByteArray = cxx_qt_lib::QByteArray;

        include!("cxx-qt-lib/qstring.h");
        #[namespace = ""]
        type QString = cxx_qt_lib::QString;

        include!("cxx-qt-lib/qstringlist.h");
        #[namespace = ""]
        type QStringList = cxx_qt_lib::QStringList;
    }

    unsafe extern "RustQt" {
        /// The conversations and their messages, owned by the core.
        #[qobject]
        type ConversationsCore = super::ConversationsCoreRust;

        /// Our own number: the author of our outgoing messages.
        #[qinvokable]
        fn set_account(self: Pin<&mut ConversationsCore>, account: &QString);

        #[qinvokable]
        fn has(self: &ConversationsCore, key: &QString) -> bool;

        #[qinvokable]
        fn is_empty(self: &ConversationsCore) -> bool;

        /// Every conversation key, in the order the chats were created.
        #[qinvokable]
        fn keys(self: &ConversationsCore) -> QStringList;

        /// One conversation as JSON; an empty array when it is unknown.
        #[qinvokable]
        fn json(self: &ConversationsCore, key: &QString) -> QByteArray;

        /// A synchronous slice of a chat, with header and total count on the first page.
        #[qinvokable]
        fn snapshot_page(self: &ConversationsCore, key: &QString, offset: i64) -> QByteArray;

        /// All conversations as a JSON array (what a save and the list read).
        #[qinvokable]
        fn all_json(self: &ConversationsCore) -> QByteArray;

        /// Returns the conversation, creating it with the title rules of `conv()`.
        #[qinvokable]
        fn ensure(
            self: Pin<&mut ConversationsCore>,
            key: &QString,
            title: &QString,
            group: bool,
            contact_name: &QString,
            note_to_self: bool,
            note_to_self_title: &QString,
        ) -> QByteArray;

        #[qinvokable]
        fn remove(self: Pin<&mut ConversationsCore>, key: &QString);

        #[qinvokable]
        fn clear(self: Pin<&mut ConversationsCore>);

        /// One conversation field, by name; see `Store::set_field`. Returns the
        /// fields of the conversation afterwards (no messages, no pins), or `{}`
        /// when the write did not happen, so the caller can keep its snapshot
        /// without reading the whole chat back.
        #[qinvokable]
        fn set_field(
            self: Pin<&mut ConversationsCore>,
            key: &QString,
            field: &QString,
            value: &QString,
        ) -> QByteArray;

        /// A received message with the receive rules (dedupe, timeline, unread,
        /// un-archiving). Returns `{inserted, index, unarchived, unread}`.
        #[qinvokable]
        fn add_message(
            self: Pin<&mut ConversationsCore>,
            key: &QString,
            message: &QByteArray,
            arrival_ms: i64,
            now_ms: i64,
            looking: bool,
            title: &QString,
            group: bool,
            contact_name: &QString,
            note_to_self: bool,
            note_to_self_title: &QString,
        ) -> QByteArray;

        /// A message the caller adds without the receive rules (a preview of a
        /// send, a forward, a shared item). Returns `{index, message}`.
        #[qinvokable]
        fn insert_message(
            self: Pin<&mut ConversationsCore>,
            key: &QString,
            payload: &QByteArray,
            order_ts: i64,
        ) -> QByteArray;

        /// Replaces the message identified by `ts`/`authors`, keeping the local
        /// timeline position when the replacement carries none.
        #[qinvokable]
        fn replace_message(
            self: Pin<&mut ConversationsCore>,
            key: &QString,
            ts: i64,
            authors: &QByteArray,
            message: &QByteArray,
        ) -> QByteArray;

        #[qinvokable]
        fn remove_message(self: Pin<&mut ConversationsCore>, key: &QString, ts: i64, authors: &QByteArray) -> bool;

        /// Index of the newest match for `ts` (an edited message also matches by
        /// its latest revision); -1 when there is none.
        #[qinvokable]
        fn find_message(self: &ConversationsCore, key: &QString, ts: i64, authors: &QByteArray) -> i32;

        #[qinvokable]
        fn apply_reaction(
            self: Pin<&mut ConversationsCore>,
            key: &QString,
            ts: i64,
            authors: &QByteArray,
            reactor: &QString,
            emoji: &QString,
        ) -> QByteArray;

        #[qinvokable]
        fn apply_edit(
            self: Pin<&mut ConversationsCore>,
            key: &QString,
            ts: i64,
            authors: &QByteArray,
            text: &QString,
            edit_ts: i64,
            text_styles: &QByteArray,
            mentions: &QByteArray,
        ) -> QByteArray;

        #[qinvokable]
        fn apply_delete(self: Pin<&mut ConversationsCore>, key: &QString, ts: i64, authors: &QByteArray) -> QByteArray;

        #[qinvokable]
        fn set_receipt(
            self: Pin<&mut ConversationsCore>,
            key: &QString,
            ts: i64,
            status: i32,
            recipient: &QString,
            delivered_at_ms: i64,
            read_at_ms: i64,
        ) -> QByteArray;

        #[qinvokable]
        fn apply_poll_vote(
            self: Pin<&mut ConversationsCore>,
            key: &QString,
            ts: i64,
            author: &QString,
            voter: &QString,
            options: &QByteArray,
            vote_count: i64,
            vote_ts: i64,
        ) -> QByteArray;

        #[qinvokable]
        fn terminate_poll(self: Pin<&mut ConversationsCore>, key: &QString, ts: i64, authors: &QByteArray) -> QByteArray;

        #[qinvokable]
        fn pin(
            self: Pin<&mut ConversationsCore>,
            key: &QString,
            ts: i64,
            author_key: &QString,
            by: &QString,
            pinned_at_ms: i64,
            duration_seconds: i64,
        ) -> bool;

        #[qinvokable]
        fn unpin(self: Pin<&mut ConversationsCore>, key: &QString, ts: i64) -> bool;

        /// The pins of one chat that have not expired yet, oldest first.
        #[qinvokable]
        fn active_pins(self: &ConversationsCore, key: &QString, now_ms: i64) -> QByteArray;

        /// Drops the pins whose duration ran out; returns the changed keys.
        #[qinvokable]
        fn prune_pins(self: Pin<&mut ConversationsCore>, now_ms: i64) -> QStringList;

        /// The expiry sweep; returns `[{key, removed, message}]`.
        #[qinvokable]
        fn expire(self: Pin<&mut ConversationsCore>, now_ms: i64) -> QByteArray;

        /// Starts the timer of unopened incoming messages; returns their JSON.
        #[qinvokable]
        fn start_incoming_expiration(self: Pin<&mut ConversationsCore>, key: &QString, now_ms: i64) -> QByteArray;

        /// Applies one record of the history file. Returns `{key, name}` for a
        /// display name learnt from it, `{}` otherwise.
        #[qinvokable]
        fn load_record(
            self: Pin<&mut ConversationsCore>,
            record: &QByteArray,
            group_title: &QString,
            contact_name: &QString,
            note_to_self_title: &QString,
        ) -> QByteArray;
    }
}

use cxx_qt::CxxQtType;

#[derive(Default)]
pub struct ConversationsCoreRust {
    store: crate::domain::conversations::Store,
}

fn state(pinned: std::pin::Pin<&mut qobject::ConversationsCore>) -> &mut ConversationsCoreRust {
    pinned.rust_mut().get_mut()
}

fn text(value: &qobject::QString) -> String {
    String::from(value)
}

/// The author keys of a lookup, as a JSON array of strings (a `QStringList`
/// has no iterator in CXX-Qt 0.7).
fn author_list(value: &qobject::QByteArray) -> Vec<String> {
    let parsed: serde_json::Value = serde_json::from_slice(value.as_slice()).unwrap_or(serde_json::Value::Null);
    match parsed {
        serde_json::Value::Array(values) => values
            .iter()
            .filter_map(|v| v.as_str())
            .map(str::to_owned)
            .collect(),
        _ => Vec::new(),
    }
}

fn options(value: &qobject::QByteArray) -> Vec<i32> {
    let parsed: serde_json::Value = serde_json::from_slice(value.as_slice()).unwrap_or(serde_json::Value::Null);
    match parsed {
        serde_json::Value::Array(values) => values.iter().filter_map(|v| v.as_i64()).map(|v| v as i32).collect(),
        _ => Vec::new(),
    }
}

fn bytes(value: serde_json::Value) -> qobject::QByteArray {
    qobject::QByteArray::from(value.to_string().as_bytes())
}

fn text_styles_of(value: &qobject::QByteArray) -> Vec<crate::domain::records::TextStyle> {
    let parsed: serde_json::Value = serde_json::from_slice(value.as_slice()).unwrap_or(serde_json::Value::Null);
    let mut out = Vec::new();
    if let serde_json::Value::Array(values) = parsed {
        for value in values {
            out.push(crate::domain::records::TextStyle {
                start: value.get("start").and_then(|v| v.as_i64()).unwrap_or(0) as i32,
                length: value.get("length").and_then(|v| v.as_i64()).unwrap_or(0) as i32,
                style: value.get("style").and_then(|v| v.as_str()).unwrap_or_default().to_owned(),
            });
        }
    }
    out
}

fn mentions_of(value: &qobject::QByteArray) -> Vec<crate::domain::records::Mention> {
    let parsed: serde_json::Value = serde_json::from_slice(value.as_slice()).unwrap_or(serde_json::Value::Null);
    let mut out = Vec::new();
    if let serde_json::Value::Array(values) = parsed {
        for value in values {
            out.push(crate::domain::records::Mention {
                start: value.get("start").and_then(|v| v.as_i64()).unwrap_or(0) as i32,
                length: value.get("length").and_then(|v| v.as_i64()).unwrap_or(0) as i32,
                uuid: value.get("uuid").and_then(|v| v.as_str()).unwrap_or_default().to_owned(),
            });
        }
    }
    out
}

/// Give the adapter the position the store resolved, including for edits or
/// two authors whose messages have the same timestamp.
fn changed_message(
    store: &crate::domain::conversations::Store,
    key: &str,
    ts: i64,
    authors: &[String],
    changed: bool,
) -> qobject::QByteArray {
    let mut answer = serde_json::json!({ "changed": changed, "message": null });
    if !changed {
        return bytes(answer);
    }
    if let Some(at) = store.find_message(key, ts, authors) {
        answer["index"] = serde_json::json!(at);
        answer["message"] = stored_message(store, key, at);
    }
    bytes(answer)
}

fn stored_message(store: &crate::domain::conversations::Store, key: &str, at: usize) -> serde_json::Value {
    store
        .conversation(key)
        .and_then(|chat| chat.msgs.get(at))
        .map(crate::domain::conversations::message_to_json)
        .unwrap_or_default()
}

fn message(value: &qobject::QByteArray) -> crate::domain::conversations::Message {
    let parsed: serde_json::Value = serde_json::from_slice(value.as_slice()).unwrap_or(serde_json::Value::Null);
    crate::domain::conversations::message_from_json(&parsed)
}

impl qobject::ConversationsCore {
    pub fn set_account(self: std::pin::Pin<&mut Self>, account: &qobject::QString) {
        state(self).store.set_account(&text(account));
    }

    pub fn has(&self, key: &qobject::QString) -> bool {
        self.store.has(&text(key))
    }

    pub fn is_empty(&self) -> bool {
        self.store.is_empty()
    }

    pub fn keys(&self) -> qobject::QStringList {
        keys_of(&self.store)
    }

    pub fn json(&self, key: &qobject::QString) -> qobject::QByteArray {
        let key = text(key);
        match self.store.conversation(&key) {
            Some(conversation) => bytes(crate::domain::conversations::conversation_to_json(conversation)),
            None => qobject::QByteArray::from(b"[]" as &[u8]),
        }
    }

    pub fn snapshot_page(&self, key: &qobject::QString, offset: i64) -> qobject::QByteArray {
        match (self.store.conversation(&text(key)), usize::try_from(offset)) {
            (Some(chat), Ok(start)) => bytes(crate::domain::conversations::snapshot_page(chat, start)),
            _ => qobject::QByteArray::from(b"[]" as &[u8]),
        }
    }

    pub fn all_json(&self) -> qobject::QByteArray {
        let all: Vec<serde_json::Value> = self
            .store
            .all()
            .iter()
            .map(crate::domain::conversations::conversation_to_json)
            .collect();
        bytes(serde_json::Value::Array(all))
    }

    pub fn ensure(
        self: std::pin::Pin<&mut Self>,
        key: &qobject::QString,
        title: &qobject::QString,
        group: bool,
        contact_name: &qobject::QString,
        note_to_self: bool,
        note_to_self_title: &qobject::QString,
    ) -> qobject::QByteArray {
        let key = text(key);
        let store = &mut state(self).store;
        let conversation = store.ensure(
            &key,
            &text(title),
            group,
            &text(contact_name),
            note_to_self,
            &text(note_to_self_title),
        );
        bytes(crate::domain::conversations::conversation_to_json(conversation))
    }

    pub fn remove(self: std::pin::Pin<&mut Self>, key: &qobject::QString) {
        state(self).store.remove(&text(key));
    }

    pub fn clear(self: std::pin::Pin<&mut Self>) {
        state(self).store.clear();
    }

    pub fn set_field(
        self: std::pin::Pin<&mut Self>,
        key: &qobject::QString,
        field: &qobject::QString,
        value: &qobject::QString,
    ) -> qobject::QByteArray {
        let key = text(key);
        let store = &mut state(self).store;
        if !store.set_field(&key, &text(field), &text(value)) {
            return qobject::QByteArray::from(b"{}" as &[u8]);
        }
        match store.conversation(&key) {
            Some(conversation) => bytes(crate::domain::conversations::header_to_json(conversation)),
            None => qobject::QByteArray::from(b"{}" as &[u8]),
        }
    }

    #[allow(clippy::too_many_arguments)]
    pub fn add_message(
        self: std::pin::Pin<&mut Self>,
        key: &qobject::QString,
        payload: &qobject::QByteArray,
        arrival_ms: i64,
        now_ms: i64,
        looking: bool,
        title: &qobject::QString,
        group: bool,
        contact_name: &qobject::QString,
        note_to_self: bool,
        note_to_self_title: &qobject::QString,
    ) -> qobject::QByteArray {
        let key = text(key);
        let store = &mut state(self).store;
        let added = store.add_message(
            &key,
            &text(title),
            group,
            message(payload),
            arrival_ms,
            now_ms,
            looking,
            &text(contact_name),
            note_to_self,
            &text(note_to_self_title),
        );
        // The message as stored (the core may have placed it on the local
        // timeline), so the caller's render cache stays an exact copy.
        let mut answer = serde_json::json!({
            "inserted": added.inserted,
            "index": added.index,
            "unarchived": added.unarchived,
            "unread": added.unread,
        });
        answer["message"] = stored_message(store, &key, added.index);
        bytes(answer)
    }

    pub fn insert_message(
        self: std::pin::Pin<&mut Self>,
        key: &qobject::QString,
        payload: &qobject::QByteArray,
        order_ts: i64,
    ) -> qobject::QByteArray {
        let key = text(key);
        let store = &mut state(self).store;
        let at = store.insert_message(&key, order_ts, message(payload));
        let mut answer = serde_json::json!({ "index": at });
        answer["message"] = stored_message(store, &key, at as usize);
        bytes(answer)
    }

    pub fn replace_message(
        self: std::pin::Pin<&mut Self>,
        key: &qobject::QString,
        ts: i64,
        authors: &qobject::QByteArray,
        payload: &qobject::QByteArray,
    ) -> qobject::QByteArray {
        let key = text(key);
        let authors = author_list(authors);
        let store = &mut state(self).store;
        let Some((from, at)) = store.replace_with_positions(&key, ts, &authors, message(payload)) else {
            return bytes(serde_json::json!({ "changed": false, "message": null }));
        };
        let mut answer = serde_json::json!({ "changed": true, "previousIndex": from, "index": at });
        answer["message"] = stored_message(store, &key, at);
        bytes(answer)
    }

    pub fn remove_message(
        self: std::pin::Pin<&mut Self>,
        key: &qobject::QString,
        ts: i64,
        authors: &qobject::QByteArray,
    ) -> bool {
        state(self).store.remove_message(&text(key), ts, &author_list(authors))
    }

    pub fn find_message(&self, key: &qobject::QString, ts: i64, authors: &qobject::QByteArray) -> i32 {
        match self.store.find_message(&text(key), ts, &author_list(authors)) {
            Some(at) => at as i32,
            None => -1,
        }
    }

    pub fn apply_reaction(
        self: std::pin::Pin<&mut Self>,
        key: &qobject::QString,
        ts: i64,
        authors: &qobject::QByteArray,
        reactor: &qobject::QString,
        emoji: &qobject::QString,
    ) -> qobject::QByteArray {
        let key = text(key);
        let authors = author_list(authors);
        let store = &mut state(self).store;
        let changed = store.apply_reaction(&key, ts, &authors, &text(reactor), &text(emoji));
        changed_message(store, &key, ts, &authors, changed)
    }

    #[allow(clippy::too_many_arguments)]
    pub fn apply_edit(
        self: std::pin::Pin<&mut Self>,
        key: &qobject::QString,
        ts: i64,
        authors: &qobject::QByteArray,
        text_value: &qobject::QString,
        edit_ts: i64,
        text_styles: &qobject::QByteArray,
        mentions: &qobject::QByteArray,
    ) -> qobject::QByteArray {
        let key = text(key);
        let authors = author_list(authors);
        let styles = text_styles_of(text_styles);
        let mentions = mentions_of(mentions);
        let store = &mut state(self).store;
        let changed = store.apply_edit(&key, ts, &authors, &text(text_value), edit_ts, styles, mentions);
        changed_message(store, &key, ts, &authors, changed)
    }

    pub fn apply_delete(
        self: std::pin::Pin<&mut Self>,
        key: &qobject::QString,
        ts: i64,
        authors: &qobject::QByteArray,
    ) -> qobject::QByteArray {
        let key = text(key);
        let authors = author_list(authors);
        let store = &mut state(self).store;
        let changed = store.apply_delete(&key, ts, &authors);
        changed_message(store, &key, ts, &authors, changed)
    }

    pub fn set_receipt(
        self: std::pin::Pin<&mut Self>,
        key: &qobject::QString,
        ts: i64,
        status: i32,
        recipient: &qobject::QString,
        delivered_at_ms: i64,
        read_at_ms: i64,
    ) -> qobject::QByteArray {
        let key = text(key);
        let store = &mut state(self).store;
        let changed = store.set_receipt(&key, ts, status, &text(recipient), delivered_at_ms, read_at_ms);
        changed_message(store, &key, ts, &[], changed)
    }

    #[allow(clippy::too_many_arguments)]
    pub fn apply_poll_vote(
        self: std::pin::Pin<&mut Self>,
        key: &qobject::QString,
        ts: i64,
        author: &qobject::QString,
        voter: &qobject::QString,
        options_value: &qobject::QByteArray,
        vote_count: i64,
        vote_ts: i64,
    ) -> qobject::QByteArray {
        let voter = text(voter);
        if voter.is_empty() {
            return bytes(serde_json::json!({ "changed": false, "message": null }));
        }
        let key = text(key);
        let author = text(author);
        let store = &mut state(self).store;
        let changed = store.apply_poll_vote(&key, ts, &author, &voter, options(options_value), vote_count, vote_ts);
        changed_message(store, &key, ts, &[author], changed)
    }

    pub fn terminate_poll(
        self: std::pin::Pin<&mut Self>,
        key: &qobject::QString,
        ts: i64,
        authors: &qobject::QByteArray,
    ) -> qobject::QByteArray {
        let key = text(key);
        let authors = author_list(authors);
        let store = &mut state(self).store;
        let changed = store.terminate_poll(&key, ts, &authors);
        changed_message(store, &key, ts, &authors, changed)
    }

    #[allow(clippy::too_many_arguments)]
    pub fn pin(
        self: std::pin::Pin<&mut Self>,
        key: &qobject::QString,
        ts: i64,
        author_key: &qobject::QString,
        by: &qobject::QString,
        pinned_at_ms: i64,
        duration_seconds: i64,
    ) -> bool {
        let pin = crate::domain::conversations::PinInfo {
            ts,
            author_key: text(author_key),
            by: text(by),
            pinned_at_ms,
            duration_seconds,
        };
        state(self).store.pin(&text(key), pin)
    }

    pub fn unpin(self: std::pin::Pin<&mut Self>, key: &qobject::QString, ts: i64) -> bool {
        state(self).store.unpin(&text(key), ts)
    }

    pub fn active_pins(&self, key: &qobject::QString, now_ms: i64) -> qobject::QByteArray {
        let pins: Vec<serde_json::Value> = self
            .store
            .active_pins(&text(key), now_ms)
            .iter()
            .map(crate::domain::conversations::pin_to_json)
            .collect();
        bytes(serde_json::Value::Array(pins))
    }

    pub fn prune_pins(self: std::pin::Pin<&mut Self>, now_ms: i64) -> qobject::QStringList {
        let store = &mut state(self).store;
        let before: Vec<(String, usize)> = store.all().iter().map(|c| (c.key.clone(), c.pins.len())).collect();
        if !store.prune_expired_pins(now_ms) {
            return qobject::QStringList::default();
        }
        let mut changed = Vec::new();
        for (key, len) in before {
            let has = store.conversation(&key).map(|c| c.pins.len()).unwrap_or(0);
            if has != len {
                changed.push(qobject::QString::from(key.as_str()));
            }
        }
        qobject::QStringList::from(&cxx_qt_lib::QList::from(changed))
    }

    pub fn expire(self: std::pin::Pin<&mut Self>, now_ms: i64) -> qobject::QByteArray {
        let expired = state(self).store.expire(now_ms);
        let all: Vec<serde_json::Value> = expired
            .iter()
            .map(|entry| {
                serde_json::json!({
                    "key": entry.key,
                    "removed": entry.removed,
                    "message": crate::domain::conversations::message_to_json(&entry.message),
                })
            })
            .collect();
        bytes(serde_json::Value::Array(all))
    }

    pub fn start_incoming_expiration(
        self: std::pin::Pin<&mut Self>,
        key: &qobject::QString,
        now_ms: i64,
    ) -> qobject::QByteArray {
        let started = state(self).store.start_incoming_expiration(&text(key), now_ms);
        let all: Vec<serde_json::Value> = started
            .iter()
            .map(crate::domain::conversations::message_to_json)
            .collect();
        bytes(serde_json::Value::Array(all))
    }

    pub fn load_record(
        self: std::pin::Pin<&mut Self>,
        record: &qobject::QByteArray,
        group_title: &qobject::QString,
        contact_name: &qobject::QString,
        note_to_self_title: &qobject::QString,
    ) -> qobject::QByteArray {
        let parsed: serde_json::Value = serde_json::from_slice(record.as_slice()).unwrap_or(serde_json::Value::Null);
        let learnt = state(self).store.load_record(
            &parsed,
            &text(group_title),
            &text(contact_name),
            &text(note_to_self_title),
        );
        match learnt {
            Some(learnt) => bytes(serde_json::json!({ "key": learnt.key, "name": learnt.name })),
            None => qobject::QByteArray::from(b"{}" as &[u8]),
        }
    }
}

fn keys_of(store: &crate::domain::conversations::Store) -> qobject::QStringList {
    let keys: Vec<qobject::QString> = store.keys().iter().map(|key| qobject::QString::from(key.as_str())).collect();
    qobject::QStringList::from(&cxx_qt_lib::QList::from(keys))
}
