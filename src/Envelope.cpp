#include "Envelope.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>

#include "corvus_core.h"

// The decisions live in the Rust core (crates/corvus-core/src/domain/envelope.rs):
// which member of the envelope is the message, where a reaction or an edit sits,
// what a receipt acknowledges. This file is the adapter that reads the parsed
// envelope back into the struct the widgets render — the JSON round trip is the
// price of passing a struct across the CXX-Qt bridge.

namespace {

corvus::core::EnvelopeCore *core()
{
    static auto *instance = new corvus::core::EnvelopeCore;
    return instance;
}

QList<TextStyleRange> textStylesFromJson(const QJsonArray &array)
{
    QList<TextStyleRange> styles;
    for (const QJsonValue &value : array) {
        const QJsonObject o = value.toObject();
        TextStyleRange range;
        range.start = o.value(QStringLiteral("start")).toInt();
        range.length = o.value(QStringLiteral("length")).toInt();
        range.style = o.value(QStringLiteral("style")).toString();
        styles.append(range);
    }
    return styles;
}

QList<MentionRange> mentionsFromJson(const QJsonArray &array)
{
    QList<MentionRange> mentions;
    for (const QJsonValue &value : array) {
        const QJsonObject o = value.toObject();
        MentionRange range;
        range.start = o.value(QStringLiteral("start")).toInt();
        range.length = o.value(QStringLiteral("length")).toInt();
        range.uuid = o.value(QStringLiteral("uuid")).toString();
        mentions.append(range);
    }
    return mentions;
}

QList<Attachment> attachmentsFromJson(const QJsonArray &array)
{
    QList<Attachment> attachments;
    for (const QJsonValue &value : array) {
        const QJsonObject o = value.toObject();
        Attachment a;
        a.id = o.value(QStringLiteral("id")).toString();
        a.contentType = o.value(QStringLiteral("contentType")).toString();
        a.filename = o.value(QStringLiteral("filename")).toString();
        a.size = o.value(QStringLiteral("size")).toVariant().toLongLong();
        a.width = o.value(QStringLiteral("width")).toInt();
        a.height = o.value(QStringLiteral("height")).toInt();
        attachments.append(a);
    }
    return attachments;
}

Quote quoteFromJson(const QJsonObject &o)
{
    Quote q;
    if (!o.value(QStringLiteral("valid")).toBool()) return q;
    q.valid = true;
    q.id = o.value(QStringLiteral("id")).toVariant().toLongLong();
    q.authorKey = o.value(QStringLiteral("authorKey")).toString();
    q.text = o.value(QStringLiteral("text")).toString();
    q.attachmentNote = o.value(QStringLiteral("attachmentNote")).toString();
    return q;
}

LinkPreview linkPreviewFromJson(const QJsonObject &o)
{
    LinkPreview lp;
    lp.url = o.value(QStringLiteral("url")).toString();
    lp.title = o.value(QStringLiteral("title")).toString();
    lp.description = o.value(QStringLiteral("description")).toString();
    lp.imageId = o.value(QStringLiteral("imageId")).toString();
    lp.imageContentType = o.value(QStringLiteral("imageContentType")).toString();
    lp.imageFilename = o.value(QStringLiteral("imageFilename")).toString();
    lp.imageSize = o.value(QStringLiteral("imageSize")).toVariant().toLongLong();
    return lp;
}

PollData pollFromJson(const QJsonObject &o)
{
    PollData poll;
    poll.question = o.value(QStringLiteral("question")).toString();
    poll.allowMultiple = o.value(QStringLiteral("allowMultiple")).toBool();
    for (const QJsonValue &option : o.value(QStringLiteral("options")).toArray())
        poll.options << option.toString();
    return poll;
}

ParsedEnvelope::Kind kindFromJson(const QString &name)
{
    if (name == QLatin1String("Message")) return ParsedEnvelope::Message_;
    if (name == QLatin1String("Reaction")) return ParsedEnvelope::Reaction;
    if (name == QLatin1String("Edit")) return ParsedEnvelope::Edit;
    if (name == QLatin1String("Delete")) return ParsedEnvelope::Delete;
    if (name == QLatin1String("Pin")) return ParsedEnvelope::Pin;
    if (name == QLatin1String("Unpin")) return ParsedEnvelope::Unpin;
    if (name == QLatin1String("PollVote")) return ParsedEnvelope::PollVote;
    if (name == QLatin1String("PollTerminate")) return ParsedEnvelope::PollTerminate;
    if (name == QLatin1String("ExpirationUpdate")) return ParsedEnvelope::ExpirationUpdate;
    if (name == QLatin1String("Receipt")) return ParsedEnvelope::Receipt;
    if (name == QLatin1String("Typing")) return ParsedEnvelope::Typing;
    return ParsedEnvelope::None;
}

} // namespace

ParsedEnvelope parseEnvelope(const QJsonObject &env)
{
    const QByteArray parsed = core()->parse(QJsonDocument(env).toJson(QJsonDocument::Compact));
    const QJsonObject o = QJsonDocument::fromJson(parsed).object();

    ParsedEnvelope out;
    out.kind = kindFromJson(o.value(QStringLiteral("kind")).toString());
    out.outgoing = o.value(QStringLiteral("outgoing")).toBool();
    out.src = o.value(QStringLiteral("src")).toString();
    out.srcName = o.value(QStringLiteral("srcName")).toString();
    out.srcUuid = o.value(QStringLiteral("srcUuid")).toString();
    out.destination = o.value(QStringLiteral("destination")).toString();
    out.groupId = o.value(QStringLiteral("groupId")).toString();
    out.groupName = o.value(QStringLiteral("groupName")).toString();
    out.expirationSeconds = o.value(QStringLiteral("expirationSeconds")).toInt();
    out.untrustedIdentity = o.value(QStringLiteral("untrustedIdentity")).toBool();

    const QJsonObject msg = o.value(QStringLiteral("msg")).toObject();
    const qint64 timeMs = msg.value(QStringLiteral("timeMs")).toVariant().toLongLong();
    if (out.kind == ParsedEnvelope::Message_ || out.kind == ParsedEnvelope::Edit) {
        // No timestamp from the backend: the message just arrived, so the local clock is the
        // best ordering information there is.
        out.msg.time = timeMs > 0 ? QDateTime::fromMSecsSinceEpoch(timeMs) : QDateTime::currentDateTime();
    }
    out.msg.text = msg.value(QStringLiteral("text")).toString();
    out.msg.textStyles = textStylesFromJson(msg.value(QStringLiteral("textStyles")).toArray());
    out.msg.mentions = mentionsFromJson(msg.value(QStringLiteral("mentions")).toArray());
    out.msg.outgoing = msg.value(QStringLiteral("outgoing")).toBool();
    out.msg.attachments = attachmentsFromJson(msg.value(QStringLiteral("attachments")).toArray());
    out.msg.quote = quoteFromJson(msg.value(QStringLiteral("quote")).toObject());
    out.msg.linkPreview = linkPreviewFromJson(msg.value(QStringLiteral("linkPreview")).toObject());
    out.msg.hasPoll = msg.value(QStringLiteral("hasPoll")).toBool();
    out.msg.poll = pollFromJson(msg.value(QStringLiteral("poll")).toObject());
    out.msg.hasContact = msg.value(QStringLiteral("hasContact")).toBool();
    out.msg.contactName = msg.value(QStringLiteral("contactName")).toString();
    out.msg.contactNumber = msg.value(QStringLiteral("contactNumber")).toString();
    out.msg.contactUuid = msg.value(QStringLiteral("contactUuid")).toString();
    out.msg.contactAvatarId = msg.value(QStringLiteral("contactAvatarId")).toString();
    out.msg.viewOnce = msg.value(QStringLiteral("viewOnce")).toBool();
    out.msg.expiresInSeconds = msg.value(QStringLiteral("expiresInSeconds")).toInt();

    out.readReceipt = o.value(QStringLiteral("readReceipt")).toBool();
    out.deliveryReceipt = o.value(QStringLiteral("deliveryReceipt")).toBool();
    out.receiptTimeMs = o.value(QStringLiteral("receiptTimeMs")).toVariant().toLongLong();
    for (const QJsonValue &value : o.value(QStringLiteral("receiptTimestamps")).toArray())
        out.receiptTimestamps.append(value.toVariant().toLongLong());

    out.typingStarted = o.value(QStringLiteral("typingStarted")).toBool();
    out.emoji = o.value(QStringLiteral("emoji")).toString();
    out.remove = o.value(QStringLiteral("remove")).toBool();
    out.targetNumber = o.value(QStringLiteral("targetNumber")).toString();
    out.targetUuid = o.value(QStringLiteral("targetUuid")).toString();
    out.targetTs = o.value(QStringLiteral("targetTs")).toVariant().toLongLong();
    out.pinDurationSeconds = o.value(QStringLiteral("pinDurationSeconds")).toInt(-1);
    for (const QJsonValue &index : o.value(QStringLiteral("pollOptionIndexes")).toArray())
        out.pollOptionIndexes.append(index.toInt());
    out.pollVoteCount = o.value(QStringLiteral("pollVoteCount")).toInt();
    return out;
}
