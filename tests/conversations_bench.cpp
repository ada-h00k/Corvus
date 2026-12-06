// Cost of opening a chat, measured on the adapter (not part of ctest).
//   ./conversations_bench [messages] [switches]
// A switch is what MainWindow::openConversation does on the store: one field
// write, then a read of the whole conversation for the view.
#include "Conversations.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QDateTime>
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
    const QString key = QStringLiteral("+491234567");

    Conversations convs;
    convs.setAccount(key);
    convs.ensure(key, QStringLiteral("Alice"), false, QString(), false, QString());
    for (const Message &m : makeMessages(n)) convs.insertMessage(key, m, 0);

    // Prime the cache the way a running app has it: the chat is loaded, the user
    // comes back to it later.
    if (convs.value(key).msgs.size() != n) return 1;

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

    QElapsedTimer timer;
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

    std::printf("messages %d  switch %.3f ms  cached read %.4f ms\n", n, switchMs, cachedMs);
    return 0;
}
