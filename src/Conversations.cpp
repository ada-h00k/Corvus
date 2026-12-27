#include "Conversations.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#include "Records.h"
#include "corvus_core.h"

// The adapter between the widget-side value types (`Model.h`) and the store in
// `crates/corvus-core/src/domain/conversations.rs`.
//
// A chat crosses the bridge as JSON because `QList<Message>` and
// `QHash<QString, Vote>` have no CXX-Qt mapping. Assemble the snapshot a page
// at a time and cache it until the key changes again.

namespace {

corvus::core::ConversationsCore *core()
{
    static auto *instance = new corvus::core::ConversationsCore;
    return instance;
}

QByteArray encode(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QByteArray encode(const QJsonArray &array)
{
    return QJsonDocument(array).toJson(QJsonDocument::Compact);
}

QJsonObject decodeObject(const QByteArray &json)
{
    return QJsonDocument::fromJson(json).object();
}

QJsonArray decodeArray(const QByteArray &json)
{
    return QJsonDocument::fromJson(json).array();
}

QJsonArray authorsJson(const QStringList &authors)
{
    QJsonArray out;
    for (const QString &author : authors)
        if (!author.isEmpty()) out.append(author);
    return out;
}

QJsonArray optionsJson(const QList<int> &options)
{
    QJsonArray out;
    for (int option : options) out.append(option);
    return out;
}

// A message as the store reads it: the record fields plus the in-memory state
// the history file keeps in separate records (reactions, poll votes).
QJsonObject messageJson(const Message &m)
{
    QJsonObject object = Records::messageToJson(m);
    QJsonArray reactions;
    for (auto it = m.reactions.cbegin(); it != m.reactions.cend(); ++it)
        reactions.append(QJsonObject{{QStringLiteral("reactor"), it.key()}, {QStringLiteral("emoji"), it.value()}});
    object.insert(QStringLiteral("reactions"), reactions);
    QJsonArray votes;
    for (auto it = m.poll.votes.cbegin(); it != m.poll.votes.cend(); ++it) {
        votes.append(QJsonObject{{QStringLiteral("voter"), it.key()},
                                 {QStringLiteral("optionIndexes"), optionsJson(it.value().optionIndexes)},
                                 {QStringLiteral("voteCount"), QJsonValue(static_cast<qint64>(it.value().voteCount))},
                                 {QStringLiteral("voteTs"), QJsonValue(static_cast<qint64>(it.value().voteTs))}});
    }
    object.insert(QStringLiteral("votes"), votes);
    return object;
}

Message messageFromJson(const QJsonObject &object)
{
    Message m;
    Records::applyMessageJson(m, object);
    for (const QJsonValue &value : object.value(QStringLiteral("reactions")).toArray()) {
        const QJsonObject reaction = value.toObject();
        const QString reactor = reaction.value(QStringLiteral("reactor")).toString();
        if (!reactor.isEmpty()) m.reactions.insert(reactor, reaction.value(QStringLiteral("emoji")).toString());
    }
    for (const QJsonValue &value : object.value(QStringLiteral("votes")).toArray()) {
        const QJsonObject vote = value.toObject();
        const QString voter = vote.value(QStringLiteral("voter")).toString();
        if (voter.isEmpty()) continue;
        PollVote entry;
        for (const QJsonValue &index : vote.value(QStringLiteral("optionIndexes")).toArray())
            entry.optionIndexes.append(index.toInt());
        entry.voteCount = vote.value(QStringLiteral("voteCount")).toVariant().toLongLong();
        entry.voteTs = vote.value(QStringLiteral("voteTs")).toVariant().toLongLong();
        m.poll.votes.insert(voter, entry);
    }
    return m;
}

// The fields of a conversation, without its messages and pins: the part a field
// write can change.
void applyHeader(Conversation &c, const QJsonObject &object)
{
    c.key = object.value(QStringLiteral("key")).toString();
    c.title = object.value(QStringLiteral("title")).toString();
    c.isGroup = object.value(QStringLiteral("isGroup")).toBool();
    c.unread = object.value(QStringLiteral("unread")).toInt();
    c.storedName = object.value(QStringLiteral("storedName")).toString();
    c.localNickname = object.value(QStringLiteral("localNickname")).toString();
    c.archived = object.value(QStringLiteral("archived")).toBool();
    c.sigArchived = object.value(QStringLiteral("sigArchived")).toBool();
    c.muted = object.value(QStringLiteral("muted")).toBool();
    c.blocked = object.value(QStringLiteral("blocked")).toBool();
    c.expirationSeconds = object.value(QStringLiteral("expirationSeconds")).toInt();
}

void appendMessages(Conversation &c, const QJsonArray &messages)
{
    for (const QJsonValue &value : messages)
        c.msgs.append(messageFromJson(value.toObject()));
}

Conversation conversationFromJson(const QJsonObject &object)
{
    Conversation c;
    applyHeader(c, object);
    const QJsonArray messages = object.value(QStringLiteral("msgs")).toArray();
    c.msgs.reserve(object.value(QStringLiteral("messageCount")).toInteger(messages.size()));
    appendMessages(c, messages);
    for (const QJsonValue &value : object.value(QStringLiteral("pins")).toArray()) {
        const QJsonObject pin = value.toObject();
        PinInfo info;
        info.ts = pin.value(QStringLiteral("ts")).toVariant().toLongLong();
        info.authorKey = pin.value(QStringLiteral("authorKey")).toString();
        info.by = pin.value(QStringLiteral("by")).toString();
        info.pinnedAtMs = pin.value(QStringLiteral("pinnedAtMs")).toVariant().toLongLong();
        info.durationSeconds = pin.value(QStringLiteral("durationSeconds")).toVariant().toLongLong();
        c.pins.append(info);
    }
    return c;
}

QByteArray textsJson(const QList<TextStyleRange> &styles)
{
    QJsonArray out;
    for (const TextStyleRange &style : styles)
        out.append(QJsonObject{{QStringLiteral("start"), style.start},
                               {QStringLiteral("length"), style.length},
                               {QStringLiteral("style"), style.style}});
    return encode(out);
}

QByteArray mentionsJson(const QList<MentionRange> &mentions)
{
    QJsonArray out;
    for (const MentionRange &mention : mentions)
        out.append(QJsonObject{{QStringLiteral("start"), mention.start},
                               {QStringLiteral("length"), mention.length},
                               {QStringLiteral("uuid"), mention.uuid}});
    return encode(out);
}

} // namespace

Conversations::Conversations() = default;

bool Conversations::patchMessage(const QString &key, const QByteArray &answer) const
{
    const QJsonObject object = decodeObject(answer);
    const bool changed = object.value(QStringLiteral("changed")).toBool();
    if (!changed || !m_loaded.contains(key)) return changed;
    const QJsonValue stored = object.value(QStringLiteral("message"));
    if (!stored.isObject()) {
        forget(key); // a change the cache does not model: read the chat back
        return changed;
    }
    QList<Message> &messages = m_cache[key].msgs;
    const int index = object.value(QStringLiteral("index")).toInt(-1);
    const int previous = object.value(QStringLiteral("previousIndex")).toInt(index);
    if (index < 0 || index >= messages.size() || previous < 0 || previous >= messages.size()) {
        forget(key);
        return changed;
    }
    // The core resolves the author and timeline position. A replacement can
    // change the timestamp as well as the position of a pending send.
    if (previous != index) messages.move(previous, index);
    messages[index] = messageFromJson(stored.toObject());
    return changed;
}

void Conversations::forget(const QString &key) const
{
    m_cache.remove(key);
    m_loaded.remove(key);
}

void Conversations::warm() const
{
    for (const QString &key : core()->keys())
        if (!m_loaded.contains(key)) value(key);
}

void Conversations::setAccount(const QString &account)
{
    core()->set_account(account);
}

bool Conversations::contains(const QString &key) const
{
    return !key.isEmpty() && core()->has(key);
}

bool Conversations::isEmpty() const
{
    return core()->is_empty();
}

int Conversations::size() const
{
    return core()->keys().size();
}

QStringList Conversations::keys() const
{
    return core()->keys();
}

Conversation Conversations::value(const QString &key) const
{
    if (key.isEmpty()) return Conversation();
    if (!m_loaded.contains(key)) {
        const QByteArray json = core()->snapshot_page(key, 0);
        if (json == QByteArray("[]")) return Conversation();
        const QJsonObject first = decodeObject(json);
        Conversation c = conversationFromJson(first);
        const qint64 count = first.value(QStringLiteral("messageCount")).toInteger(-1);
        while (c.msgs.size() < count) {
            const QJsonObject page = decodeObject(core()->snapshot_page(key, c.msgs.size()));
            const QJsonArray messages = page.value(QStringLiteral("msgs")).toArray();
            if (messages.isEmpty()) break;
            appendMessages(c, messages);
        }
        // Never publish a partial snapshot if a page could not be decoded.
        if (c.msgs.size() != count) c = conversationFromJson(decodeObject(core()->json(key)));
        if (c.key.isEmpty()) c.key = key;
        m_cache.insert(key, c);
        m_loaded.insert(key);
        return c;
    }
    return m_cache.value(key);
}

QList<Conversation> Conversations::all() const
{
    QList<Conversation> out;
    for (const QString &key : keys())
        out.append(value(key));
    return out;
}

Conversations::const_iterator Conversations::constFind(const QString &key) const
{
    value(key); // fills the cache or leaves the key unknown
    return m_cache.constFind(key);
}

Conversations::const_iterator Conversations::cbegin() const
{
    warm();
    return m_cache.cbegin();
}

Conversations::const_iterator Conversations::cend() const
{
    // No warm: an end iterator only has to belong to the same container.
    return m_cache.cend();
}

void Conversations::clear()
{
    core()->clear();
    m_cache.clear();
    m_loaded.clear();
}

void Conversations::remove(const QString &key)
{
    core()->remove(key);
    forget(key);
}

Conversation Conversations::ensure(const QString &key, const QString &title, bool group, const QString &contactName,
                                   bool noteToSelf, const QString &noteToSelfTitle)
{
    // A chat that exists keeps its state (and its title): creating it is the only
    // thing the title rules are for, exactly like the old `conv()`.
    if (contains(key)) return value(key);
    Conversation c =
        conversationFromJson(decodeObject(core()->ensure(key, title, group, contactName, noteToSelf, noteToSelfTitle)));
    m_cache.insert(key, c);
    m_loaded.insert(key);
    return c;
}

bool Conversations::setField(const QString &key, const QString &field, const QString &value)
{
    // A field write cannot touch the messages, and the core answers with the new
    // header: patching the cached snapshot keeps the chat readable without
    // serialising (and re-parsing) its whole history on the next switch.
    const QJsonObject header = decodeObject(core()->set_field(key, field, value));
    if (header.isEmpty()) return false;
    if (m_loaded.contains(key)) {
        auto cached = m_cache.find(key);
        if (cached != m_cache.end()) applyHeader(cached.value(), header);
    }
    return true;
}

Conversations::Added Conversations::addMessage(const QString &key, const Message &message, qint64 arrivalMs,
                                               qint64 nowMs, bool looking, const QString &title, bool group,
                                               const QString &contactName, bool noteToSelf,
                                               const QString &noteToSelfTitle)
{
    const QJsonObject answer = decodeObject(core()->add_message(key, encode(messageJson(message)), arrivalMs, nowMs,
                                                                looking, title, group, contactName, noteToSelf,
                                                                noteToSelfTitle));
    Added added;
    added.inserted = answer.value(QStringLiteral("inserted")).toBool();
    added.index = answer.value(QStringLiteral("index")).toInt();
    added.unarchived = answer.value(QStringLiteral("unarchived")).toBool();
    added.unread = answer.value(QStringLiteral("unread")).toBool();
    if (!added.inserted) return added;

    // Keep the render cache an exact copy: the store placed the message on the
    // local timeline, so take the message it stored, not the one we sent.
    if (m_loaded.contains(key)) {
        Conversation &c = m_cache[key];
        const QJsonValue stored = answer.value(QStringLiteral("message"));
        if (stored.isObject() && added.index >= 0 && added.index <= c.msgs.size()) {
            c.msgs.insert(added.index, messageFromJson(stored.toObject()));
            if (added.unarchived) c.archived = false;
            if (added.unread) c.unread++;
        } else {
            forget(key); // something the cache does not model: read it back instead
        }
    }
    return added;
}

int Conversations::insertMessage(const QString &key, const Message &message, qint64 orderTs)
{
    const QJsonObject answer = decodeObject(core()->insert_message(key, encode(messageJson(message)), orderTs));
    const int index = answer.value(QStringLiteral("index")).toInt();
    if (m_loaded.contains(key)) {
        const QJsonValue stored = answer.value(QStringLiteral("message"));
        if (stored.isObject() && index >= 0 && index <= m_cache.value(key).msgs.size())
            m_cache[key].msgs.insert(index, messageFromJson(stored.toObject()));
        else
            forget(key);
    }
    return index;
}

bool Conversations::replaceMessage(const QString &key, qint64 ts, const QStringList &authors, const Message &message)
{
    return patchMessage(key, core()->replace_message(key, ts, encode(authorsJson(authors)), encode(messageJson(message))));
}

bool Conversations::removeMessage(const QString &key, qint64 ts, const QStringList &authors)
{
    const bool changed = core()->remove_message(key, ts, encode(authorsJson(authors)));
    if (changed) forget(key);
    return changed;
}

bool Conversations::applyReaction(const QString &key, qint64 ts, const QStringList &authors, const QString &reactor,
                                  const QString &emoji)
{
    return patchMessage(key, core()->apply_reaction(key, ts, encode(authorsJson(authors)), reactor, emoji));
}

bool Conversations::applyEdit(const QString &key, qint64 ts, const QStringList &authors, const QString &text,
                              qint64 editTs, const QList<TextStyleRange> &textStyles,
                              const QList<MentionRange> &mentions)
{
    return patchMessage(key, core()->apply_edit(key, ts, encode(authorsJson(authors)), text, editTs,
                                                textsJson(textStyles), mentionsJson(mentions)));
}

bool Conversations::applyDelete(const QString &key, qint64 ts, const QStringList &authors)
{
    return patchMessage(key, core()->apply_delete(key, ts, encode(authorsJson(authors))));
}

bool Conversations::setReceipt(const QString &key, qint64 ts, int status, const QString &recipient,
                               qint64 deliveredAtMs, qint64 readAtMs)
{
    return patchMessage(key, core()->set_receipt(key, ts, status, recipient, deliveredAtMs, readAtMs));
}

bool Conversations::applyPollVote(const QString &key, qint64 ts, const QString &author, const QString &voter,
                                  const QList<int> &optionIndexes, qint64 voteCount, qint64 voteTs)
{
    return patchMessage(key, core()->apply_poll_vote(key, ts, author, voter, encode(optionsJson(optionIndexes)),
                                                     voteCount, voteTs));
}

bool Conversations::terminatePoll(const QString &key, qint64 ts, const QStringList &authors)
{
    return patchMessage(key, core()->terminate_poll(key, ts, encode(authorsJson(authors))));
}

QList<PinInfo> Conversations::activePins(const QString &key, qint64 nowMs) const
{
    QList<PinInfo> out;
    for (const QJsonValue &value : decodeArray(core()->active_pins(key, nowMs))) {
        const QJsonObject pin = value.toObject();
        PinInfo info;
        info.ts = pin.value(QStringLiteral("ts")).toVariant().toLongLong();
        info.authorKey = pin.value(QStringLiteral("authorKey")).toString();
        info.by = pin.value(QStringLiteral("by")).toString();
        info.pinnedAtMs = pin.value(QStringLiteral("pinnedAtMs")).toVariant().toLongLong();
        info.durationSeconds = pin.value(QStringLiteral("durationSeconds")).toVariant().toLongLong();
        out.append(info);
    }
    return out;
}

bool Conversations::pin(const QString &key, qint64 ts, const QString &authorKey, const QString &by, qint64 pinnedAtMs,
                        qint64 durationSeconds)
{
    const bool changed = core()->pin(key, ts, authorKey, by, pinnedAtMs, durationSeconds);
    if (changed) forget(key);
    return changed;
}

bool Conversations::unpin(const QString &key, qint64 ts)
{
    const bool changed = core()->unpin(key, ts);
    if (changed) forget(key);
    return changed;
}

QStringList Conversations::prunePins(qint64 nowMs)
{
    const QStringList changed = core()->prune_pins(nowMs);
    for (const QString &key : changed) forget(key);
    return changed;
}

QList<Conversations::Expired> Conversations::expire(qint64 nowMs)
{
    QList<Expired> out;
    for (const QJsonValue &value : decodeArray(core()->expire(nowMs))) {
        const QJsonObject object = value.toObject();
        Expired entry;
        entry.key = object.value(QStringLiteral("key")).toString();
        entry.removed = object.value(QStringLiteral("removed")).toBool();
        entry.message = messageFromJson(object.value(QStringLiteral("message")).toObject());
        out.append(entry);
        forget(entry.key);
    }
    return out;
}

QList<Message> Conversations::startIncomingExpiration(const QString &key, qint64 nowMs)
{
    QList<Message> out;
    for (const QJsonValue &value : decodeArray(core()->start_incoming_expiration(key, nowMs)))
        out.append(messageFromJson(value.toObject()));
    if (!out.isEmpty()) forget(key);
    return out;
}

Conversations::LearntName Conversations::loadRecord(const QJsonObject &record, const QString &groupTitle,
                                                    const QString &contactName, const QString &noteToSelfTitle)
{
    const QJsonObject learnt = decodeObject(core()->load_record(encode(record), groupTitle, contactName, noteToSelfTitle));
    const QString key = record.value(QStringLiteral("c")).toString();
    if (!key.isEmpty()) forget(key);
    LearntName name;
    name.key = learnt.value(QStringLiteral("key")).toString();
    name.name = learnt.value(QStringLiteral("name")).toString();
    return name;
}
