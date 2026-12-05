//! CXX-Qt bridge for the history records ([`crate::domain::records`]).
//!
//! The generated C++ class is `corvus::core::RecordsCore`; `src/Records.cpp`
//! owns the single instance and keeps the `Records::` signatures the widgets
//! call, so no call site changes.
//!
//! A message cannot cross as a struct (`QList<Message>` has no CXX-Qt mapping),
//! so it travels as the JSON documented in `domain::records::Message` and comes
//! back as the record. The conversion is per record, not per field access.

#[cxx_qt::bridge(namespace = "corvus::core")]
pub mod qobject {
    unsafe extern "C++" {
        // Tells cxx that Qt's implicitly shared value types may cross the bridge
        // by value (they are relocatable even though they have a destructor).
        include!("cxx-qt-lib/assertion_utils.h");

        include!("cxx-qt-lib/qbytearray.h");
        #[namespace = ""]
        type QByteArray = cxx_qt_lib::QByteArray;

        include!("cxx-qt-lib/qlist.h");
        #[namespace = ""]
        type QList_i32 = cxx_qt_lib::QList<i32>;

        include!("cxx-qt-lib/qstring.h");
        #[namespace = ""]
        type QString = cxx_qt_lib::QString;
    }

    unsafe extern "RustQt" {
        /// The record codec handed to the Qt Widgets front end.
        #[qobject]
        type RecordsCore = super::RecordsCoreRust;

        /// The record of a new message.
        #[qinvokable]
        fn record_message(self: &RecordsCore, conv: &QString, message: &QByteArray) -> QByteArray;

        /// An edit, as an update record with the `ed` extra.
        #[qinvokable]
        fn record_edit(self: &RecordsCore, conv: &QString, message: &QByteArray) -> QByteArray;

        /// "Delete for everyone": the message stays as a placeholder.
        #[qinvokable]
        fn record_deletion(self: &RecordsCore, conv: &QString, message: &QByteArray) -> QByteArray;

        /// The disappearing-message timer of a message.
        #[qinvokable]
        fn record_expiration_update(self: &RecordsCore, conv: &QString, message: &QByteArray) -> QByteArray;

        /// Replaces the attachments of a message.
        #[qinvokable]
        fn record_attachments_update(self: &RecordsCore, conv: &QString, message: &QByteArray) -> QByteArray;

        /// Replaces the link preview of a message.
        #[qinvokable]
        fn record_link_preview_update(self: &RecordsCore, conv: &QString, message: &QByteArray) -> QByteArray;

        /// A View Once item was opened or expired.
        #[qinvokable]
        fn record_view_once_update(self: &RecordsCore, conv: &QString, message: &QByteArray) -> QByteArray;

        /// Delivery/read state of our own message.
        #[qinvokable]
        fn record_receipt_status_update(self: &RecordsCore, conv: &QString, message: &QByteArray) -> QByteArray;

        /// The author ended a poll early.
        #[qinvokable]
        fn record_poll_terminate(self: &RecordsCore, conv: &QString, message: &QByteArray) -> QByteArray;

        /// One vote on a poll.
        #[qinvokable]
        fn record_poll_vote(
            self: &RecordsCore,
            conv: &QString,
            ts: i64,
            author: &QString,
            by: &QString,
            option_indexes: &QList_i32,
            vote_count: i64,
            vote_ts: i64,
        ) -> QByteArray;

        /// A reaction on a message.
        #[qinvokable]
        fn record_reaction(
            self: &RecordsCore,
            conv: &QString,
            ts: i64,
            author: &QString,
            by: &QString,
            emoji: &QString,
        ) -> QByteArray;

        /// A pin (`removed` = false) or its removal.
        #[qinvokable]
        fn record_pin(
            self: &RecordsCore,
            conv: &QString,
            ts: i64,
            author: &QString,
            by: &QString,
            pinned_at_ms: i64,
            duration_seconds: i64,
            removed: bool,
        ) -> QByteArray;

        /// Conversation state: archive.
        #[qinvokable]
        fn record_archive(self: &RecordsCore, conv: &QString, archived: bool, sig_archived: bool) -> QByteArray;

        /// Conversation state: blocked.
        #[qinvokable]
        fn record_blocked(self: &RecordsCore, conv: &QString, blocked: bool) -> QByteArray;

        /// Conversation state: message request declined.
        #[qinvokable]
        fn record_request_declined(self: &RecordsCore, conv: &QString) -> QByteArray;

        /// Conversation state: muted.
        #[qinvokable]
        fn record_mute(self: &RecordsCore, conv: &QString, muted: bool) -> QByteArray;

        /// Conversation state: disappearing-message timer.
        #[qinvokable]
        fn record_expiration(self: &RecordsCore, conv: &QString, seconds: i32) -> QByteArray;

        /// Conversation state: display name learnt from a message.
        #[qinvokable]
        fn record_name(self: &RecordsCore, conv: &QString, name: &QString) -> QByteArray;

        /// Conversation state: local nickname.
        #[qinvokable]
        fn record_nickname(self: &RecordsCore, conv: &QString, nickname: &QString) -> QByteArray;

        /// The message a stored record describes, including its extras.
        #[qinvokable]
        fn message_from_record(self: &RecordsCore, record: &QByteArray) -> QByteArray;

        /// Merges one extras object into a message (a later `u` record).
        #[qinvokable]
        fn apply_extras(self: &RecordsCore, message: &QByteArray, extras: &QByteArray) -> QByteArray;
    }
}

/// Carries no state: every method builds or reads one record.
#[derive(Default)]
pub struct RecordsCoreRust;

impl qobject::RecordsCore {
    pub fn record_message(&self, conv: &qobject::QString, message: &qobject::QByteArray) -> qobject::QByteArray {
        bytes(crate::domain::records::message(&conv_text(conv), &message_of(message)))
    }

    pub fn record_edit(&self, conv: &qobject::QString, message: &qobject::QByteArray) -> qobject::QByteArray {
        bytes(crate::domain::records::edit(&conv_text(conv), &message_of(message)))
    }

    pub fn record_deletion(&self, conv: &qobject::QString, message: &qobject::QByteArray) -> qobject::QByteArray {
        bytes(crate::domain::records::deletion(&conv_text(conv), &message_of(message)))
    }

    pub fn record_expiration_update(
        &self,
        conv: &qobject::QString,
        message: &qobject::QByteArray,
    ) -> qobject::QByteArray {
        bytes(crate::domain::records::expiration_update(&conv_text(conv), &message_of(message)))
    }

    pub fn record_attachments_update(
        &self,
        conv: &qobject::QString,
        message: &qobject::QByteArray,
    ) -> qobject::QByteArray {
        bytes(crate::domain::records::attachments_update(&conv_text(conv), &message_of(message)))
    }

    pub fn record_link_preview_update(
        &self,
        conv: &qobject::QString,
        message: &qobject::QByteArray,
    ) -> qobject::QByteArray {
        bytes(crate::domain::records::link_preview_update(&conv_text(conv), &message_of(message)))
    }

    pub fn record_view_once_update(
        &self,
        conv: &qobject::QString,
        message: &qobject::QByteArray,
    ) -> qobject::QByteArray {
        bytes(crate::domain::records::view_once_update(&conv_text(conv), &message_of(message)))
    }

    pub fn record_receipt_status_update(
        &self,
        conv: &qobject::QString,
        message: &qobject::QByteArray,
    ) -> qobject::QByteArray {
        bytes(crate::domain::records::receipt_status_update(&conv_text(conv), &message_of(message)))
    }

    pub fn record_poll_terminate(&self, conv: &qobject::QString, message: &qobject::QByteArray) -> qobject::QByteArray {
        bytes(crate::domain::records::poll_terminate(&conv_text(conv), &message_of(message)))
    }

    pub fn record_poll_vote(
        &self,
        conv: &qobject::QString,
        ts: i64,
        author: &qobject::QString,
        by: &qobject::QString,
        option_indexes: &qobject::QList_i32,
        vote_count: i64,
        vote_ts: i64,
    ) -> qobject::QByteArray {
        let indexes: Vec<i32> = option_indexes.iter().copied().collect();
        bytes(crate::domain::records::poll_vote(
            &conv_text(conv),
            ts,
            &text(author),
            &text(by),
            &indexes,
            vote_count,
            vote_ts,
        ))
    }

    pub fn record_reaction(
        &self,
        conv: &qobject::QString,
        ts: i64,
        author: &qobject::QString,
        by: &qobject::QString,
        emoji: &qobject::QString,
    ) -> qobject::QByteArray {
        bytes(crate::domain::records::reaction(&conv_text(conv), ts, &text(author), &text(by), &text(emoji)))
    }

    pub fn record_pin(
        &self,
        conv: &qobject::QString,
        ts: i64,
        author: &qobject::QString,
        by: &qobject::QString,
        pinned_at_ms: i64,
        duration_seconds: i64,
        removed: bool,
    ) -> qobject::QByteArray {
        bytes(crate::domain::records::pin(
            &conv_text(conv),
            ts,
            &text(author),
            &text(by),
            pinned_at_ms,
            duration_seconds,
            removed,
        ))
    }

    pub fn record_archive(
        &self,
        conv: &qobject::QString,
        archived: bool,
        sig_archived: bool,
    ) -> qobject::QByteArray {
        bytes(crate::domain::records::archive(&conv_text(conv), archived, sig_archived))
    }

    pub fn record_blocked(&self, conv: &qobject::QString, blocked: bool) -> qobject::QByteArray {
        bytes(crate::domain::records::blocked(&conv_text(conv), blocked))
    }

    pub fn record_request_declined(&self, conv: &qobject::QString) -> qobject::QByteArray {
        bytes(crate::domain::records::request_declined(&conv_text(conv)))
    }

    pub fn record_mute(&self, conv: &qobject::QString, muted: bool) -> qobject::QByteArray {
        bytes(crate::domain::records::mute(&conv_text(conv), muted))
    }

    pub fn record_expiration(&self, conv: &qobject::QString, seconds: i32) -> qobject::QByteArray {
        bytes(crate::domain::records::expiration(&conv_text(conv), seconds))
    }

    pub fn record_name(&self, conv: &qobject::QString, name: &qobject::QString) -> qobject::QByteArray {
        bytes(crate::domain::records::name(&conv_text(conv), &text(name)))
    }

    pub fn record_nickname(&self, conv: &qobject::QString, nickname: &qobject::QString) -> qobject::QByteArray {
        bytes(crate::domain::records::nickname(&conv_text(conv), &text(nickname)))
    }

    pub fn message_from_record(&self, record: &qobject::QByteArray) -> qobject::QByteArray {
        let value = crate::domain::records::message_from_record(&value_of(record));
        bytes(value.to_json())
    }

    pub fn apply_extras(&self, message: &qobject::QByteArray, extras: &qobject::QByteArray) -> qobject::QByteArray {
        let mut message = crate::domain::records::Message::from_json(&value_of(message));
        crate::domain::records::apply_extras(&mut message, &value_of(extras));
        bytes(message.to_json())
    }
}

fn text(value: &qobject::QString) -> String {
    String::from(value)
}

fn conv_text(conv: &qobject::QString) -> String {
    String::from(conv)
}

fn message_of(message: &qobject::QByteArray) -> crate::domain::records::Message {
    crate::domain::records::Message::from_json(&value_of(message))
}

fn value_of(json: &qobject::QByteArray) -> serde_json::Value {
    serde_json::from_slice(json.as_slice()).unwrap_or(serde_json::Value::Null)
}

fn bytes(value: serde_json::Value) -> qobject::QByteArray {
    qobject::QByteArray::from(value.to_string().as_bytes())
}
