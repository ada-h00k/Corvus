#include "Records.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>

#include "corvus_core.h"

// What a message looks like on disk is decided by the Rust core
// (crates/corvus-core/src/domain/records.rs): every record type, what a deleted
// or a View Once message keeps, how an edit is stored. This file is the adapter
// — the model struct in, the record back — because a `Message` cannot cross the
// CXX-Qt bridge (a `QList<Message>` has no mapping) and travels as JSON instead.

namespace {

corvus::core::RecordsCore *core()
{
    static auto *instance = new corvus::core::RecordsCore;
    return instance;
}

QByteArray encode(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QJsonObject decode(const QByteArray &json)
{
    return QJsonDocument::fromJson(json).object();
}

// The message as the core reads it (see `Message::from_json` there).
QJsonObject jsonMessage(const Message &m)
{
    QJsonArray styles;
    for (const TextStyleRange &style : m.textStyles)
        styles.append(QJsonObject{{QStringLiteral("start"), style.start},
                                  {QStringLiteral("length"), style.length},
                                  {QStringLiteral("style"), style.style}});
    QJsonArray mentions;
    for (const MentionRange &mention : m.mentions)
        mentions.append(QJsonObject{{QStringLiteral("start"), mention.start},
                                    {QStringLiteral("length"), mention.length},
                                    {QStringLiteral("uuid"), mention.uuid}});
    QJsonArray attachments;
    for (const Attachment &a : m.attachments)
        attachments.append(QJsonObject{{QStringLiteral("id"), a.id},
                                       {QStringLiteral("contentType"), a.contentType},
                                       {QStringLiteral("filename"), a.filename},
                                       {QStringLiteral("path"), a.path},
                                       {QStringLiteral("size"), QJsonValue(static_cast<qint64>(a.size))},
                                       {QStringLiteral("width"), a.width},
                                       {QStringLiteral("height"), a.height},
                                       {QStringLiteral("thumb"), QString::fromLatin1(a.thumb.toBase64())}});
    QJsonObject receipts;
    for (auto it = m.recipientReceipts.cbegin(); it != m.recipientReceipts.cend(); ++it)
        receipts.insert(it.key(), QJsonObject{{QStringLiteral("status"), it.value().status},
                                              {QStringLiteral("deliveredAtMs"), QJsonValue(static_cast<qint64>(it.value().deliveredAtMs))},
                                              {QStringLiteral("readAtMs"), QJsonValue(static_cast<qint64>(it.value().readAtMs))}});
    QJsonArray options;
    for (const QString &option : m.poll.options) options.append(option);

    return QJsonObject{
        {QStringLiteral("ts"), QJsonValue(static_cast<qint64>(m.ts()))},
        {QStringLiteral("sender"), m.sender},
        {QStringLiteral("text"), m.text},
        {QStringLiteral("outgoing"), m.outgoing},
        {QStringLiteral("authorKey"), m.authorKey},
        {QStringLiteral("orderTs"), QJsonValue(static_cast<qint64>(m.orderTs))},
        {QStringLiteral("receiptStatus"), m.receiptStatus},
        {QStringLiteral("editTs"), QJsonValue(static_cast<qint64>(m.editTs))},
        {QStringLiteral("editCount"), m.editCount},
        {QStringLiteral("expiresInSeconds"), m.expiresInSeconds},
        {QStringLiteral("expirationStartMs"), QJsonValue(static_cast<qint64>(m.expirationStartMs))},
        {QStringLiteral("deleted"), m.deleted},
        {QStringLiteral("viewOnce"), m.viewOnce},
        {QStringLiteral("viewOnceViewed"), m.viewOnceViewed},
        {QStringLiteral("viewOnceExpired"), m.viewOnceExpired},
        {QStringLiteral("hasPoll"), m.hasPoll},
        {QStringLiteral("hasContact"), m.hasContact},
        {QStringLiteral("textStyles"), styles},
        {QStringLiteral("mentions"), mentions},
        {QStringLiteral("attachments"), attachments},
        {QStringLiteral("recipientReceipts"), receipts},
        {QStringLiteral("quote"), QJsonObject{{QStringLiteral("valid"), m.quote.valid},
                                              {QStringLiteral("id"), QJsonValue(static_cast<qint64>(m.quote.id))},
                                              {QStringLiteral("authorKey"), m.quote.authorKey},
                                              {QStringLiteral("text"), m.quote.text},
                                              {QStringLiteral("attachmentNote"), m.quote.attachmentNote}}},
        {QStringLiteral("linkPreview"), QJsonObject{{QStringLiteral("url"), m.linkPreview.url},
                                                    {QStringLiteral("title"), m.linkPreview.title},
                                                    {QStringLiteral("description"), m.linkPreview.description},
                                                    {QStringLiteral("imageId"), m.linkPreview.imageId},
                                                    {QStringLiteral("imageContentType"), m.linkPreview.imageContentType},
                                                    {QStringLiteral("imageFilename"), m.linkPreview.imageFilename},
                                                    {QStringLiteral("imageSize"), QJsonValue(static_cast<qint64>(m.linkPreview.imageSize))},
                                                    {QStringLiteral("imageThumb"), QString::fromLatin1(m.linkPreview.imageThumb.toBase64())}}},
        {QStringLiteral("poll"), QJsonObject{{QStringLiteral("question"), m.poll.question},
                                             {QStringLiteral("options"), options},
                                             {QStringLiteral("allowMultiple"), m.poll.allowMultiple},
                                             {QStringLiteral("terminated"), m.poll.terminated}}},
        {QStringLiteral("contactName"), m.contactName},
        {QStringLiteral("contactNumber"), m.contactNumber},
        {QStringLiteral("contactUuid"), m.contactUuid},
        {QStringLiteral("contactAvatarId"), m.contactAvatarId},
        {QStringLiteral("contactAvatar"), m.contactAvatar},
    };
}

// The message back out of the JSON the core returns.
void applyMessage(Message &m, const QJsonObject &o)
{
    const QJsonValue ts = o.value(QStringLiteral("ts"));
    m.time = QDateTime::fromMSecsSinceEpoch(ts.toVariant().toLongLong());
    m.sender = o.value(QStringLiteral("sender")).toString();
    m.text = o.value(QStringLiteral("text")).toString();
    m.outgoing = o.value(QStringLiteral("outgoing")).toBool();
    m.authorKey = o.value(QStringLiteral("authorKey")).toString();
    m.orderTs = o.value(QStringLiteral("orderTs")).toVariant().toLongLong();
    m.receiptStatus = qBound(0, o.value(QStringLiteral("receiptStatus")).toInt(), 2);
    m.editTs = o.value(QStringLiteral("editTs")).toVariant().toLongLong();
    m.editCount = o.value(QStringLiteral("editCount")).toInt();
    m.expiresInSeconds = o.value(QStringLiteral("expiresInSeconds")).toInt();
    m.expirationStartMs = o.value(QStringLiteral("expirationStartMs")).toVariant().toLongLong();
    m.deleted = o.value(QStringLiteral("deleted")).toBool();
    m.viewOnce = o.value(QStringLiteral("viewOnce")).toBool();
    m.viewOnceViewed = o.value(QStringLiteral("viewOnceViewed")).toBool();
    m.viewOnceExpired = o.value(QStringLiteral("viewOnceExpired")).toBool();
    m.hasPoll = o.value(QStringLiteral("hasPoll")).toBool();
    m.hasContact = o.value(QStringLiteral("hasContact")).toBool();

    m.textStyles.clear();
    for (const QJsonValue &value : o.value(QStringLiteral("textStyles")).toArray()) {
        const QJsonObject style = value.toObject();
        TextStyleRange range;
        range.start = style.value(QStringLiteral("start")).toInt();
        range.length = style.value(QStringLiteral("length")).toInt();
        range.style = style.value(QStringLiteral("style")).toString();
        m.textStyles.append(range);
    }
    m.mentions.clear();
    for (const QJsonValue &value : o.value(QStringLiteral("mentions")).toArray()) {
        const QJsonObject mention = value.toObject();
        MentionRange range;
        range.start = mention.value(QStringLiteral("start")).toInt();
        range.length = mention.value(QStringLiteral("length")).toInt();
        range.uuid = mention.value(QStringLiteral("uuid")).toString();
        m.mentions.append(range);
    }
    m.attachments.clear();
    for (const QJsonValue &value : o.value(QStringLiteral("attachments")).toArray()) {
        const QJsonObject a = value.toObject();
        Attachment attachment;
        attachment.id = a.value(QStringLiteral("id")).toString();
        attachment.contentType = a.value(QStringLiteral("contentType")).toString();
        attachment.filename = a.value(QStringLiteral("filename")).toString();
        attachment.path = a.value(QStringLiteral("path")).toString();
        attachment.size = a.value(QStringLiteral("size")).toVariant().toLongLong();
        attachment.width = a.value(QStringLiteral("width")).toInt();
        attachment.height = a.value(QStringLiteral("height")).toInt();
        attachment.thumb = QByteArray::fromBase64(a.value(QStringLiteral("thumb")).toString().toLatin1());
        m.attachments.append(attachment);
    }
    m.recipientReceipts.clear();
    const QJsonObject receipts = o.value(QStringLiteral("recipientReceipts")).toObject();
    for (auto it = receipts.begin(); it != receipts.end(); ++it) {
        const QJsonObject value = it.value().toObject();
        RecipientReceipt receipt;
        receipt.status = qBound(0, value.value(QStringLiteral("status")).toInt(), 2);
        receipt.deliveredAtMs = value.value(QStringLiteral("deliveredAtMs")).toVariant().toLongLong();
        receipt.readAtMs = value.value(QStringLiteral("readAtMs")).toVariant().toLongLong();
        m.recipientReceipts.insert(it.key(), receipt);
    }
    const QJsonObject quote = o.value(QStringLiteral("quote")).toObject();
    m.quote.valid = quote.value(QStringLiteral("valid")).toBool();
    m.quote.id = quote.value(QStringLiteral("id")).toVariant().toLongLong();
    m.quote.authorKey = quote.value(QStringLiteral("authorKey")).toString();
    m.quote.text = quote.value(QStringLiteral("text")).toString();
    m.quote.attachmentNote = quote.value(QStringLiteral("attachmentNote")).toString();

    const QJsonObject preview = o.value(QStringLiteral("linkPreview")).toObject();
    m.linkPreview.url = preview.value(QStringLiteral("url")).toString();
    m.linkPreview.title = preview.value(QStringLiteral("title")).toString();
    m.linkPreview.description = preview.value(QStringLiteral("description")).toString();
    m.linkPreview.imageId = preview.value(QStringLiteral("imageId")).toString();
    m.linkPreview.imageContentType = preview.value(QStringLiteral("imageContentType")).toString();
    m.linkPreview.imageFilename = preview.value(QStringLiteral("imageFilename")).toString();
    m.linkPreview.imageSize = preview.value(QStringLiteral("imageSize")).toVariant().toLongLong();
    m.linkPreview.imageThumb = QByteArray::fromBase64(preview.value(QStringLiteral("imageThumb")).toString().toLatin1());

    const QJsonObject poll = o.value(QStringLiteral("poll")).toObject();
    m.poll.question = poll.value(QStringLiteral("question")).toString();
    m.poll.allowMultiple = poll.value(QStringLiteral("allowMultiple")).toBool();
    m.poll.terminated = poll.value(QStringLiteral("terminated")).toBool();
    // Votes are restored from separate records. A deleted poll loses those too.
    if (!m.hasPoll) m.poll.votes.clear();
    m.poll.options.clear();
    for (const QJsonValue &option : poll.value(QStringLiteral("options")).toArray())
        m.poll.options << option.toString();

    m.contactName = o.value(QStringLiteral("contactName")).toString();
    m.contactNumber = o.value(QStringLiteral("contactNumber")).toString();
    m.contactUuid = o.value(QStringLiteral("contactUuid")).toString();
    m.contactAvatarId = o.value(QStringLiteral("contactAvatarId")).toString();
    m.contactAvatar = o.value(QStringLiteral("contactAvatar")).toString();
}

QJsonObject recordWithMessage(const QByteArray &record)
{
    return decode(record);
}

} // namespace

namespace Records {

QJsonObject messageToJson(const Message &m)
{
    return jsonMessage(m);
}

void applyMessageJson(Message &m, const QJsonObject &o)
{
    applyMessage(m, o);
}

QJsonObject message(const QString &conv, const Message &m)
{
    return recordWithMessage(core()->record_message(conv, encode(messageToJson(m))));
}

Message messageFromRecord(const QJsonObject &rec)
{
    Message m;
    applyMessageJson(m, decode(core()->message_from_record(encode(rec))));
    return m;
}

void applyExtras(Message &m, const QJsonObject &d)
{
    applyMessageJson(m, decode(core()->apply_extras(encode(messageToJson(m)), encode(d))));
}

QJsonObject edit(const QString &conv, const Message &m)
{
    return recordWithMessage(core()->record_edit(conv, encode(messageToJson(m))));
}

QJsonObject deletion(const QString &conv, const Message &m)
{
    return recordWithMessage(core()->record_deletion(conv, encode(messageToJson(m))));
}

QJsonObject expirationUpdate(const QString &conv, const Message &m)
{
    return recordWithMessage(core()->record_expiration_update(conv, encode(messageToJson(m))));
}

QJsonObject attachmentsUpdate(const QString &conv, const Message &m)
{
    return recordWithMessage(core()->record_attachments_update(conv, encode(messageToJson(m))));
}

QJsonObject linkPreviewUpdate(const QString &conv, const Message &m)
{
    return recordWithMessage(core()->record_link_preview_update(conv, encode(messageToJson(m))));
}

QJsonObject viewOnceUpdate(const QString &conv, const Message &m)
{
    return recordWithMessage(core()->record_view_once_update(conv, encode(messageToJson(m))));
}

QJsonObject receiptStatusUpdate(const QString &conv, const Message &m)
{
    return recordWithMessage(core()->record_receipt_status_update(conv, encode(messageToJson(m))));
}

QJsonObject pollTerminate(const QString &conv, const Message &m)
{
    return recordWithMessage(core()->record_poll_terminate(conv, encode(messageToJson(m))));
}

QJsonObject pollVote(const QString &conv, qint64 ts, const QString &author, const QString &by,
                     const QList<int> &optionIndexes, qint64 voteCount, qint64 voteTs)
{
    return recordWithMessage(core()->record_poll_vote(conv, ts, author, by, optionIndexes, voteCount, voteTs));
}

QJsonObject reaction(const QString &conv, qint64 ts, const QString &author, const QString &by, const QString &emoji)
{
    return recordWithMessage(core()->record_reaction(conv, ts, author, by, emoji));
}

QJsonObject pin(const QString &conv, qint64 ts, const QString &author, const QString &by,
                qint64 pinnedAtMs, qint64 durationSeconds, bool removed)
{
    return recordWithMessage(core()->record_pin(conv, ts, author, by, pinnedAtMs, durationSeconds, removed));
}

QJsonObject archive(const QString &conv, bool archived, bool sigArchived)
{
    return recordWithMessage(core()->record_archive(conv, archived, sigArchived));
}

QJsonObject blocked(const QString &conv, bool blocked)
{
    return recordWithMessage(core()->record_blocked(conv, blocked));
}

QJsonObject requestDeclined(const QString &conv)
{
    return recordWithMessage(core()->record_request_declined(conv));
}

QJsonObject name(const QString &conv, const QString &n)
{
    return recordWithMessage(core()->record_name(conv, n));
}

QJsonObject nickname(const QString &conv, const QString &n)
{
    return recordWithMessage(core()->record_nickname(conv, n));
}

QJsonObject mute(const QString &conv, bool muted)
{
    return recordWithMessage(core()->record_mute(conv, muted));
}

QJsonObject expiration(const QString &conv, int seconds)
{
    return recordWithMessage(core()->record_expiration(conv, seconds));
}

} // namespace Records
