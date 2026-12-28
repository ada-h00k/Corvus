#pragma once

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include "Model.h"

class QJsonObject;

namespace corvus::core {
class ConversationsCore;
}

// The conversations of the application, owned by the Rust core
// (crates/corvus-core/src/domain/conversations.rs) and reached through
// `corvus::core::ConversationsCore`.
//
// `Conversation` and `Message` have no CXX-Qt mapping, so a chat crosses the
// bridge as JSON. This class is the adapter: it hands out snapshots (the
// render-time shape the widgets know) and forwards every change to the core, so
// the messages have exactly one owner. The snapshots are cached per key and
// dropped when the key changes; a read never writes anything back.
//
// The read side mirrors the `QHash` API `MainWindow` used to have (`value`,
// `contains`, `keys`, iterators, `isEmpty`), so the widgets read conversations
// the same way they always did.
class Conversations
{
public:
    // What `addMessage` did, for the caller's view update.
    struct Added {
        bool inserted = false;
        int index = 0;
        bool unarchived = false;
        bool unread = false;
    };

    // A message the expiry sweep changed: removed, or kept as a placeholder.
    struct Expired {
        QString key;
        bool removed = false;
        Message message;
    };

    // A display name learnt while reading the history file.
    struct LearntName {
        QString key;
        QString name;
    };

    Conversations();
    ~Conversations();
    Conversations(const Conversations &) = delete;
    Conversations &operator=(const Conversations &) = delete;

    // ---- reads -----------------------------------------------------------

    using const_iterator = QHash<QString, Conversation>::const_iterator;

    bool contains(const QString &key) const;
    bool isEmpty() const;
    int size() const;
    QStringList keys() const;
    Conversation value(const QString &key) const;
    QList<Conversation> all() const;

    const_iterator constFind(const QString &key) const;
    const_iterator find(const QString &key) const { return constFind(key); }
    const_iterator cbegin() const;
    const_iterator cend() const;
    const_iterator constBegin() const { return cbegin(); }
    const_iterator constEnd() const { return cend(); }
    const_iterator begin() const { return cbegin(); }
    const_iterator end() const { return cend(); }

    // ---- writes ----------------------------------------------------------

    void setAccount(const QString &account);
    void clear();
    void remove(const QString &key);

    // Returns the conversation, creating it with the title rules of `conv()`.
    Conversation ensure(const QString &key, const QString &title, bool group,
                        const QString &contactName, bool noteToSelf, const QString &noteToSelfTitle);

    bool setField(const QString &key, const QString &field, const QString &value);
    bool setField(const QString &key, const QString &field, bool value)
    {
        return setField(key, field, QString(value ? QStringLiteral("true") : QStringLiteral("false")));
    }
    bool setField(const QString &key, const QString &field, int value)
    {
        return setField(key, field, QString::number(value));
    }

    // A received message, with the receive rules (dedupe, timeline, unread,
    // un-archiving). `title` and `group` are the ones `conv()` would use.
    Added addMessage(const QString &key, const Message &message, qint64 arrivalMs, qint64 nowMs,
                     bool looking, const QString &title, bool group,
                     const QString &contactName, bool noteToSelf, const QString &noteToSelfTitle);

    // A message added without the receive rules (the preview of a send, a
    // forward, an item shared into a chat). Returns the index it was placed at.
    int insertMessage(const QString &key, const Message &message, qint64 orderTs);

    // Replaces the message identified by `ts` (and, if given, its author).
    bool replaceMessage(const QString &key, qint64 ts, const QStringList &authors, const Message &message);
    bool removeMessage(const QString &key, qint64 ts, const QStringList &authors);

    bool applyReaction(const QString &key, qint64 ts, const QStringList &authors, const QString &reactor,
                       const QString &emoji);
    bool applyEdit(const QString &key, qint64 ts, const QStringList &authors, const QString &text, qint64 editTs,
                   const QList<TextStyleRange> &textStyles, const QList<MentionRange> &mentions);
    bool applyDelete(const QString &key, qint64 ts, const QStringList &authors);
    bool setReceipt(const QString &key, qint64 ts, int status, const QString &recipient,
                    qint64 deliveredAtMs, qint64 readAtMs);
    bool applyPollVote(const QString &key, qint64 ts, const QString &author, const QString &voter,
                       const QList<int> &optionIndexes, qint64 voteCount, qint64 voteTs);
    bool terminatePoll(const QString &key, qint64 ts, const QStringList &authors);

    // The pins of one chat that have not expired yet, oldest first.
    QList<PinInfo> activePins(const QString &key, qint64 nowMs) const;

    bool pin(const QString &key, qint64 ts, const QString &authorKey, const QString &by,
             qint64 pinnedAtMs, qint64 durationSeconds);
    bool unpin(const QString &key, qint64 ts);
    // Drops the pins whose duration ran out; returns the changed keys.
    QStringList prunePins(qint64 nowMs);

    // The expiry sweep (View Once age, disappearing-message timers).
    QList<Expired> expire(qint64 nowMs);
    // Starts the timer of unopened incoming messages; returns them as updated.
    QList<Message> startIncomingExpiration(const QString &key, qint64 nowMs);

    // One record of the history file, in file order.
    LearntName loadRecord(const QJsonObject &record, const QString &groupTitle, const QString &contactName,
                          const QString &noteToSelfTitle);

private:
    // A replacement also supplies the old index if it can change position.
    bool patchMessage(const QString &key, const QByteArray &answer) const;
    void forget(const QString &key) const;
    void warm() const;

    mutable QHash<QString, Conversation> m_cache;
    mutable QSet<QString> m_loaded;
    // Each wrapper owns its own Rust store: two main windows (or two tests) never share chats.
    corvus::core::ConversationsCore *m_core = nullptr;
};
