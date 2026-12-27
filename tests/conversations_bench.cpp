// Cost of opening a chat, measured on the adapter (not part of ctest).
//   ./conversations_bench [messages] [switches] [history]
// "history" replays records before the first read, as on startup.
// A switch is what MainWindow::openConversation does on the store: one field
// write, then a read of the whole conversation for the view.
#include "Conversations.h"
#include "Records.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QDateTime>
#include <QJsonDocument>
#include <cstdio>

static QList<Message> makeMessages(int n)
{
    static const char *words[] = {"hello", "world", "meeting", "tomorrow", "ok",  "thanks", "lunch",
                                  "see",   "you",   "later",   "weekend",  "plan", "👍",    "okay"};
    QList<Message> out;
    unsigned seed = 12345;
    auto rnd = [&seed] { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
    for (int i = 0; i < n; ++i) {
        Message m;
        m.time = QDateTime::fromMSecsSinceEpoch(1700000000000LL + qint64(i) * 60000);
        m.outgoing = rnd() % 2;
        m.sender = m.outgoing ? QStringLiteral("You") : QStringLiteral("Alice");
        m.authorKey = m.outgoing ? QStringLiteral("+491234567") : QStringLiteral("+49111");
        QString text;
        const int len = 1 + int(rnd() % (i % 7 == 0 ? 60 : 12));
        for (int w = 0; w < len; ++w) text += QString::fromUtf8(words[rnd() % 14]) + QLatin1Char(' ');
        m.text = text.trimmed();
        if (i % 11 == 0 && m.text.size() > 5) m.textStyles << TextStyleRange{0, 5, QStringLiteral("BOLD")};
        if (i % 20 == 0) {
            Attachment a;
            a.id = QString::number(1000 + i);
            a.contentType = QStringLiteral("image/jpeg");
            a.filename = QStringLiteral("photo.jpg");
            a.thumb = QByteArray(1500, 'x');
            m.attachments << a;
        }
        if (i % 97 == 0) {
            m.deleted = true;
            m.text.clear();
        }
        out << m;
    }
    return out;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const int n = argc > 1 ? QString(argv[1]).toInt() : 5000;
    const int switches = argc > 2 ? QString(argv[2]).toInt() : 20;
    const bool history = argc > 3 && QString(argv[3]) == QStringLiteral("history");
    if (n <= 0 || switches <= 0) return 1;
    const QString key = QStringLiteral("+491234567");

    Conversations convs;
    convs.setAccount(key);
    if (history) {
        for (const Message &m : makeMessages(n))
            convs.loadRecord(Records::message(key, m), {}, {}, QStringLiteral("Note to Self"));
    } else {
        convs.ensure(key, QStringLiteral("Alice"), false, QString(), false, QString());
        for (const Message &m : makeMessages(n)) convs.insertMessage(key, m, 0);
    }

    QElapsedTimer timer;
    timer.start();
    if (convs.value(key).msgs.size() != n) return 1;
    const double firstMs = double(timer.nsecsElapsed()) / 1e6;

    // Check the whole snapshot outside the timed section, without keeping it
    // alive for the updates below.
    QCryptographicHash checksum(QCryptographicHash::Sha256);
    {
        const Conversation c = convs.value(key);
        for (const Message &m : c.msgs)
            checksum.addData(QJsonDocument(Records::messageToJson(m)).toJson(QJsonDocument::Compact));
    }

    // A field write must reach the snapshot without dropping the messages.
    if (!convs.setField(key, QStringLiteral("unread"), 3)) return 4;
    {
        const Conversation c = convs.value(key);
        if (c.unread != 3 || c.msgs.size() != n) return 5;
    }
    if (!convs.setField(key, QStringLiteral("title"), QStringLiteral("Alice (work)"))) return 6;
    if (convs.value(key).title != QStringLiteral("Alice (work)")) return 7;
    if (convs.setField(key, QStringLiteral("noSuchField"), QStringLiteral("x"))) return 8;
    if (convs.setField(QStringLiteral("+490000"), QStringLiteral("unread"), 0)) return 9;
    if (convs.value(key).msgs.size() != n) return 10;

    // A switch: the field write the chat list does, then the read the view needs.
    timer.start();
    for (int i = 0; i < switches; ++i) {
        convs.setField(key, QStringLiteral("unread"), 0);
        const Conversation c = convs.value(key);
        if (c.msgs.size() != n) return 2;
    }
    const double switchMs = double(timer.nsecsElapsed()) / 1e6 / switches;

    // The same read with nothing invalidated: what a cache hit costs.
    timer.restart();
    for (int i = 0; i < switches; ++i) {
        const Conversation c = convs.value(key);
        if (c.msgs.size() != n) return 3;
    }
    const double cachedMs = double(timer.nsecsElapsed()) / 1e6 / switches;

    const int updates = qMin(n, 50);
    timer.restart();
    for (int i = 0; i < updates; ++i) {
        // MainWindow holds the previous snapshot while applying a reaction.
        const Conversation before = convs.value(key);
        const Message &m = before.msgs.at(n - 1 - i);
        if (!convs.applyReaction(key, m.ts(), {}, key, QStringLiteral("👍"))) return 11;
        if (m.reactions.contains(key)) return 12;
    }
    const double updateMs = double(timer.nsecsElapsed()) / 1e6 / updates;
    const Conversation c = convs.value(key);
    for (int i = 0; i < updates; ++i)
        if (c.msgs.at(n - 1 - i).reactions.value(key) != QStringLiteral("👍")) return 13;

    std::printf("messages %d  first %.3f ms  switch %.4f ms  cached read %.4f ms  reaction %.4f ms  checksum %s\n",
                n, firstMs, switchMs, cachedMs, updateMs, checksum.result().toHex().constData());
    return 0;
}
