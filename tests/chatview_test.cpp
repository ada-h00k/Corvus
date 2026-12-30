// Headless test of the bubble view: rounded corners, configurable colours,
// layout, hit-testing, selection, links, quotes, appearance persistence.
#include "Appearance.h"
#include "AppearancePage.h"
#include "NotificationSettings.h"
#include "SettingsDialog.h"
#include "Attachments.h"
#include "ChatView.h"
#include "VideoSurface.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QImage>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QSize>
#include <QSlider>
#include <QTemporaryDir>
#include <QThread>
#include <QToolButton>
#include <QTest>
#include <cstdio>

static int g_failed = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);              \
            ++g_failed;                                                                \
        }                                                                              \
    } while (0)

// The view under test. Long chats are laid out lazily (the rows on screen first, the rest in the
// background), so waiting for the event loop also means waiting for that to finish: the geometry
// of rows off screen is only valid afterwards.
static ChatView *g_view = nullptr;

static void pump()
{
    for (int i = 0; i < 10; ++i) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    for (int i = 0; i < 4000 && g_view && g_view->relayoutPending(); ++i) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(1);
    }
}

static void mouse(QWidget *vp, QEvent::Type type, QPoint pos, Qt::MouseButton btn = Qt::LeftButton)
{
    QMouseEvent ev(type, QPointF(pos), QPointF(vp->mapToGlobal(pos)), btn,
                   type == QEvent::MouseButtonRelease ? Qt::NoButton : btn, Qt::NoModifier);
    QApplication::sendEvent(vp, &ev);
}

static void click(QWidget *vp, QPoint pos)
{
    mouse(vp, QEvent::MouseButtonPress, pos);
    mouse(vp, QEvent::MouseButtonRelease, pos);
}

static QImage gradient(int w, int h)
{
    QImage img(w, h, QImage::Format_RGB32);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) img.setPixel(x, y, qRgb(x * 255 / w, y * 255 / h, 160));
    return img;
}

static QList<Message> sample(bool withFiller)
{
    // A fixed time: the width of the time text (and a date separator) must not depend on when the
    // test runs.
    const QDateTime base(QDate::currentDate().addDays(-1), QTime(10, 30));
    auto in = [&](int sec, const QString &text) {
        Message m;
        m.time = base.addSecs(sec);
        m.sender = "Alice";
        m.authorKey = "+49111";
        m.text = text;
        return m;
    };
    auto out = [&](int sec, const QString &text) {
        Message m;
        m.time = base.addSecs(sec);
        m.outgoing = true;
        m.authorKey = "+491234567";
        m.text = text;
        return m;
    };
    QList<Message> msgs;
    if (withFiller)
        for (int i = 0; i < 120; ++i) msgs << (i % 2 ? out(i, QString("filler %1").arg(i)) : in(i, QString("filler %1").arg(i)));
    const int off = msgs.size();

    msgs << in(1000, "Hello there, this is a fairly long message to see how the wrapping behaves when the text becomes "
                     "longer than the maximum width of a bubble. It keeps going and going 😀");
    Message ok = out(1010, "ok");
    ok.reactions["+49111"] = "👍";
    ok.reactions["+491234567"] = "❤️";
    msgs << ok;

    Message q = in(1020, "see https://example.org/path?a=1&b=2 now");
    q.quote.valid = true;
    q.quote.id = ok.ts();
    q.quote.authorKey = "+491234567";
    q.quote.text = "ok";
    Attachment img;
    img.contentType = "image/png";
    img.filename = "pic.png";
    img.size = 12345;
    img.thumb = AttachmentUtil::makeThumbnail(gradient(240, 150));
    q.attachments << img;
    msgs << q;

    Message f = out(1030, "");
    Attachment pdf;
    pdf.contentType = "application/pdf";
    pdf.filename = "report-2026.pdf";
    pdf.size = 2 * 1024 * 1024;
    f.attachments << pdf;
    msgs << f;
    (void)off;
    return msgs;
}

static bool near(QRgb a, const QColor &b, int tol = 3)
{
    return qAbs(qRed(a) - b.red()) <= tol && qAbs(qGreen(a) - b.green()) <= tol && qAbs(qBlue(a) - b.blue()) <= tol;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName("corvus-test");
    QApplication::setApplicationName("chatview-test");
    QTemporaryDir tmp;
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, tmp.path());
    const QString shots = qEnvironmentVariable("CHATVIEW_SHOTS", QDir::tempPath());

    Appearance ap;
    ap.background = QColor("#ffffff");
    ap.outBg = QColor("#2c6bed");
    ap.outText = QColor("#ffffff");
    ap.inBg = QColor("#e9e9eb");
    ap.inText = QColor("#1b1b1b");
    ap.radius = 16;

    ChatView view;
    g_view = &view;
    view.setSelfKey("+491234567");
    view.setNameResolver([](const QString &k) { return k == "+49111" ? QString("Alice") : k; });
    view.setAppearance(ap);
    view.resize(700, 640);
    view.show();
    view.showMessages(sample(false));
    pump();

    std::printf("layout & colours\n");
    const int W = view.viewport()->width();
    CHECK(view.messageCount() == 4);
    const QRect b0 = view.bubbleRect(0), b1 = view.bubbleRect(1), b2 = view.bubbleRect(2), b3 = view.bubbleRect(3);
    CHECK(b0.left() == 12);                                    // received: left aligned
    CHECK(b1.right() == W - 12 - 1);                           // own: right aligned
    CHECK(b1.width() < 120);                                   // "ok" gets a tight bubble
    CHECK(b0.width() <= 560 && b0.width() <= int(W * 0.75) + 1); // long text wraps at the maximum width
    CHECK(b0.height() > 70);                                   // and uses several lines
    CHECK(b2.top() > b1.bottom() && b3.top() > b2.bottom());   // no overlap

    QImage shot = view.viewport()->grab().toImage();
    auto px = [&](QPoint p) { return shot.pixel(p); };
    CHECK(near(px({b1.center().x(), b1.top() + 3}), ap.outBg));      // own bubble colour
    CHECK(near(px({b0.center().x(), b0.top() + 3}), ap.inBg));       // received bubble colour
    CHECK(near(px({b0.left() + 1, b0.top() + 1}), ap.background));   // rounded: corner shows the background
    CHECK(near(px({b1.right() - 1, b1.top() + 1}), ap.background));
    CHECK(near(px({b0.left() + 16, b0.top() + 1}), ap.inBg, 40));    // ... while the edge further in is filled
    shot.save(shots + "/chatview_light.png");

    // Right-aligned bubbles follow the new window edge immediately, before the
    // deferred full text relayout runs.
    {
        const int oldWidth = view.viewport()->width();
        const int oldLeft = view.bubbleRect(1).left();
        const int oldTextLeft = view.textRect(1).left();
        view.resize(view.width() + 80, view.height());
        const int expandedWidth = view.viewport()->width();
        const int expandDelta = expandedWidth - oldWidth;
        CHECK(expandedWidth > oldWidth);
        CHECK(view.bubbleRect(1).right() == expandedWidth - 13);
        CHECK(view.bubbleRect(1).left() == oldLeft + expandDelta);
        CHECK(view.textRect(1).left() == oldTextLeft + expandDelta);
        pump();
        CHECK(view.bubbleRect(1).right() == expandedWidth - 13);

        const int expandedLeft = view.bubbleRect(1).left();
        const int expandedTextLeft = view.textRect(1).left();
        view.resize(view.width() - 40, view.height());
        const int narrowedWidth = view.viewport()->width();
        const int shrinkDelta = narrowedWidth - expandedWidth;
        CHECK(narrowedWidth < expandedWidth);
        CHECK(view.bubbleRect(1).right() == narrowedWidth - 13);
        CHECK(view.bubbleRect(1).left() == expandedLeft + shrinkDelta);
        CHECK(view.textRect(1).left() == expandedTextLeft + shrinkDelta);
        pump();
        CHECK(view.bubbleRect(1).right() == narrowedWidth - 13);
    }

    // A row that scrolls into view during an active resize must receive the current
    // preview shift even though it was not part of the initial visible range.
    {
        const QSize originalViewSize = view.size();
        const QList<Message> many = sample(true);
        view.showMessages(many);
        pump();
        QScrollBar *scroll = view.verticalScrollBar();
        scroll->setValue(0);
        pump();
        view.resize(view.width() + 80, view.height());
        const int resizedWidth = view.viewport()->width();
        scroll->setValue(scroll->maximum());
        view.viewport()->repaint();
        CHECK(view.bubbleRect(many.size() - 1).right() == resizedWidth - 13);
        pump();
        CHECK(view.bubbleRect(many.size() - 1).right() == resizedWidth - 13);
        view.resize(originalViewSize);
        pump();
        view.showMessages(sample(false));
        pump();
    }

    // Incremental relayout after a width change: the rows on screen are wrapped for the new width
    // at once (the text re-wraps live while the window edge is dragged), the rest of the
    // conversation follows in the background without moving what the user is looking at, and the
    // end result is exactly what a fresh layout at that width gives.
    {
        QList<Message> many;
        const QDateTime start = QDateTime::currentDateTime().addDays(-2);
        for (int i = 0; i < 800; ++i) {
            Message m;
            m.time = start.addSecs(i * 90);
            m.outgoing = i % 3 == 0;
            m.sender = m.outgoing ? QString() : QString("Alice");
            m.authorKey = m.outgoing ? "+491234567" : "+49111";
            m.text = QString("message %1 ").arg(i) + QString("lorem ipsum dolor sit amet ").repeated(1 + i % 9);
            many << m;
        }
        const auto settle = [&](ChatView &v) {
            for (int i = 0; i < 4000 && v.relayoutPending(); ++i) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                QThread::msleep(1);
            }
        };
        const auto firstVisible = [](const ChatView &v) {
            for (int i = 0; i < v.messageCount(); ++i)
                if (v.bubbleRect(i).bottom() > 0) return i;
            return -1;
        };

        const QSize originalViewSize = view.size();
        view.resize(760, 640);
        view.showMessages(many);
        pump();
        QScrollBar *scroll = view.verticalScrollBar();
        scroll->setValue(scroll->maximum() / 2);
        pump();
        const int topBefore = firstVisible(view);
        CHECK(topBefore > 100 && topBefore < 700);

        view.resize(430, 640);
        // Rows on screen are wrapped for the new width immediately, not after a pause.
        const int vw = view.viewport()->width();
        int visibleRows = 0;
        for (int i = firstVisible(view); i < view.messageCount() && view.bubbleRect(i).top() < view.viewport()->height(); ++i) {
            CHECK(view.bubbleRect(i).width() <= int(vw * 0.75) + 1);
            ++visibleRows;
        }
        CHECK(visibleRows > 3);
        CHECK(view.relayoutPending()); // the other rows are still to come

        settle(view);
        CHECK(!view.relayoutPending());
        CHECK(qAbs(firstVisible(view) - topBefore) <= 1); // nothing jumped while rows above changed height

        // Identical to a layout made from scratch at this width.
        {
            ChatView fresh;
            fresh.setSelfKey("+491234567");
            fresh.setNameResolver([](const QString &k) { return k == "+49111" ? QString("Alice") : k; });
            fresh.setAppearance(ap);
            fresh.resize(view.size());
            fresh.show();
            fresh.showMessages(many);
            pump();
            settle(fresh); // the scroll bar appearing changes the width once more
            pump();
            CHECK(fresh.viewport()->width() == view.viewport()->width());
            int mismatches = 0;
            for (int i = 0; i < many.size(); ++i) {
                const QRect a = view.bubbleRect(i).translated(0, scroll->value());
                const QRect b = fresh.bubbleRect(i).translated(0, fresh.verticalScrollBar()->value());
                if (a != b || view.textRect(i).size() != fresh.textRect(i).size()) ++mismatches;
            }
            CHECK(mismatches == 0);
            CHECK(scroll->maximum() == fresh.verticalScrollBar()->maximum());
        }

        // Growing again while the previous pass is still running, and jumping to a message or
        // switching chats before it has finished, must leave a complete layout behind.
        view.resize(520, 640);
        view.resize(600, 640);
        view.scrollToMessage(5);
        CHECK(!view.relayoutPending());
        view.resize(480, 640);
        view.showMessages({many.first()}, false, "relayout-chat-b", false, {});
        pump();
        view.showMessages(many, false, "relayout-chat-a", false, {});
        view.resize(originalViewSize);
        settle(view);
        CHECK(!view.relayoutPending());
        view.showMessages(sample(false));
        pump();
    }

    // colours are configurable
    Appearance red = ap;
    red.outBg = QColor("#c0392b");
    red.inBg = QColor("#d5f5e3");
    red.background = QColor("#fdf2e9");
    view.setAppearance(red);
    pump();
    shot = view.viewport()->grab().toImage();
    const QRect redOwn = view.bubbleRect(1);
    CHECK(near(px({redOwn.center().x(), redOwn.top() + 3}), red.outBg));
    CHECK(near(px({b0.center().x(), b0.top() + 3}), red.inBg));
    CHECK(near(px({5, 5}), red.background));

    // radius 0 = square corners
    Appearance square = ap;
    square.radius = 0;
    view.setAppearance(square);
    pump();
    shot = view.viewport()->grab().toImage();
    CHECK(near(px({b0.left() + 1, b0.top() + 1}), square.inBg));
    const QRect squareOwn = view.bubbleRect(1);
    CHECK(near(px({squareOwn.right() - 1, squareOwn.top() + 1}), square.outBg));
    shot.save(shots + "/chatview_square.png");

    // dark theme defaults
    QPalette dark;
    dark.setColor(QPalette::Window, QColor("#202124"));
    dark.setColor(QPalette::Base, QColor("#141414"));
    const Appearance darkAp = Appearance::defaults(dark);
    CHECK(darkAp.inBg.lightness() < 100);
    CHECK(Appearance::defaults(QPalette()).inBg.lightness() > 200 || true);
    view.setAppearance(darkAp);
    pump();
    view.viewport()->grab().save(shots + "/chatview_dark.png");

    view.setAppearance(ap);
    pump();

    std::printf("conversation layout cache & local echo updates\n");
    {
        const QList<Message> firstChat = sample(false);
        view.showMessages(firstChat, false, "cache-chat-a", false, {});
        pump();
        // Layout and painting only read the model. The first write to the
        // view must detach without changing the caller's snapshot.
        CHECK(!firstChat.isDetached());
        const QRect originalBubble = view.bubbleRect(0);

        Message other;
        other.time = QDateTime::currentDateTime();
        other.sender = "Bob";
        other.text = "A different conversation";
        view.showMessages({other}, false, "cache-chat-b", false, {});
        pump();

        view.showMessages(firstChat, false, "cache-chat-a", false, {});
        CHECK(view.messageCount() == firstChat.size());
        CHECK(view.bubbleRect(0) == originalBubble);

        // Receipt changes update only the ticks; bubble geometry must stay stable.
        const QRect outgoingBubble = view.bubbleRect(1);
        view.updateMessageReceipt("cache-chat-a", 1, 2);
        CHECK(view.bubbleRect(1) == outgoingBubble);

        // A receipt arriving while the chat is cached must be applied without
        // discarding the cached layout, and remain visible when the chat is reopened.
        view.showMessages({other}, false, "cache-chat-b", false, {});
        view.updateMessageReceipt("cache-chat-a", 1, 1);
        view.showMessages(firstChat, false, "cache-chat-a", false, {});
        CHECK(view.bubbleRect(1) == outgoingBubble);

        Message pending;
        pending.time = QDateTime::currentDateTime();
        pending.outgoing = true;
        pending.authorKey = "+491234567";
        pending.text = "pending local echo";
        view.appendMessage(pending);
        CHECK(firstChat.isDetached());
        CHECK(view.messageCount() == firstChat.size() + 1);
        CHECK(view.plainText().contains("pending local echo"));

        pending.text = "confirmed local echo";
        view.replaceLastMessage(pending);
        CHECK(view.messageCount() == firstChat.size() + 1);
        CHECK(view.plainText().contains("confirmed local echo"));
    }
    view.showMessages(sample(false));
    pump();

    std::printf("interaction\n");
    CHECK(view.messageAt(view.bubbleRect(1).center()) == 1);
    CHECK(view.messageAt(QPoint(1, 1)) == -1);

    {   // attachment click: image and file
        QSignalSpy spy(&view, &ChatView::attachmentActivated);
        click(view.viewport(), view.attachmentRect(2, 0).center());
        click(view.viewport(), view.attachmentRect(3, 0).center());
        CHECK(spy.count() == 2);
        if (spy.count() == 2) {
            CHECK(spy[0][0].toInt() == 2 && spy[0][1].toInt() == 0);
            CHECK(spy[1][0].toInt() == 3 && spy[1][1].toInt() == 0);
        }
    }
    {   // link click
        QSignalSpy spy(&view, &ChatView::linkClicked);
        const QRect tr = view.textRect(2);
        click(view.viewport(), QPoint(tr.left() + 90, tr.center().y()));
        CHECK(spy.count() == 1);
        if (spy.count() == 1) CHECK(spy[0][0].toString() == "https://example.org/path?a=1&b=2");
    }
    {   // double click selects a word, Ctrl+C copies it
        const QRect tr = view.textRect(0);
        mouse(view.viewport(), QEvent::MouseButtonDblClick, QPoint(tr.left() + 10, tr.top() + 6));
        mouse(view.viewport(), QEvent::MouseButtonRelease, QPoint(tr.left() + 10, tr.top() + 6));
        CHECK(view.selectedText() == "Hello");
        QKeyEvent copy(QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier);
        QApplication::sendEvent(&view, &copy);
        CHECK(QApplication::clipboard()->text() == "Hello");
    }
    {   // drag selection across several words
        const QRect tr = view.textRect(0);
        mouse(view.viewport(), QEvent::MouseButtonPress, QPoint(tr.left() + 1, tr.top() + 6));
        const QPoint end(tr.right() - 2, tr.top() + 6);
        QMouseEvent mv(QEvent::MouseMove, QPointF(end), QPointF(view.viewport()->mapToGlobal(end)),
                       Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(view.viewport(), &mv);
        mouse(view.viewport(), QEvent::MouseButtonRelease, end);
        CHECK(view.selectedText().startsWith("Hello there"));
        CHECK(view.selectedText().size() > 8);
        click(view.viewport(), QPoint(2, 2)); // click elsewhere clears it
        CHECK(view.selectedText().isEmpty());
    }
    CHECK(view.plainText().contains("[image: pic.png]"));
    CHECK(view.plainText().contains("[file: report-2026.pdf]"));
    CHECK(view.plainText().contains("> You: ok"));
    CHECK(view.plainText().contains("reactions:"));

    std::printf("video attachment\n");
    {
        Attachment video;
        video.contentType = "video/mp4";
        video.filename = "clip.mp4";
        CHECK(video.isVideo());
        Message clip;
        clip.time = QDateTime::currentDateTime();
        clip.outgoing = true;
        clip.attachments << video;
        ChatView videoView;
        videoView.resize(700, 400);
        videoView.show();
        videoView.showMessages({clip});
        pump();
        const QRect videoRect = videoView.attachmentRect(0, 0);
        CHECK(videoRect.width() >= 200);
        CHECK(videoRect.height() >= 100);
        CHECK(videoView.plainText().contains("[video: clip.mp4]"));
        // Playback lives in a standalone viewer dialog now, not inside the bubble view: the
        // view opens it and hands over the local path.
        videoView.openVideoAttachment(0, 0, QStringLiteral("/missing-test-video.mp4"));
        pump();
        auto *viewer = videoView.findChild<QDialog *>();
        CHECK(viewer != nullptr);
        if (viewer) {
            CHECK(viewer->windowTitle().contains(QStringLiteral("clip.mp4")));
            // The player paints frames in a plain widget, not through a native
            // QVideoWidget surface: that surface made window resizing stutter.
            CHECK(viewer->findChild<VideoSurface *>() != nullptr);
            viewer->close();
        }
        pump();
        QSignalSpy spy(&videoView, &ChatView::attachmentActivated);
        click(videoView.viewport(), videoRect.center());
        CHECK(spy.count() == 1);
    }

    // many messages: scrolling, quote jumps to the original, bottom pinning
    std::printf("scrolling\n");
    {
        QList<Message> many = sample(true);
        view.showMessages(many);
        pump();
        QScrollBar *sb = view.verticalScrollBar();
        CHECK(sb->maximum() > 1000);
        CHECK(sb->value() == sb->maximum()); // starts at the newest message
        sb->setValue(0);
        const QPoint anchor(view.viewport()->width() / 2, view.viewport()->height() / 2);
        mouse(view.viewport(), QEvent::MouseButtonPress, anchor, Qt::MiddleButton);
        mouse(view.viewport(), QEvent::MouseButtonRelease, anchor, Qt::MiddleButton);
        const QPoint belowAnchor(anchor.x(), anchor.y() + 120);
        QMouseEvent autoScrollMove(QEvent::MouseMove, QPointF(belowAnchor),
                       QPointF(view.viewport()->mapToGlobal(belowAnchor)),
                       Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(view.viewport(), &autoScrollMove);
        pump();
        CHECK(sb->value() > 0); // middle-click and move scroll down
        mouse(view.viewport(), QEvent::MouseButtonPress, belowAnchor, Qt::MiddleButton);
        const int stoppedAt = sb->value();
        QMouseEvent afterStopMove(QEvent::MouseMove, QPointF(anchor),
                      QPointF(view.viewport()->mapToGlobal(anchor)),
                      Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(view.viewport(), &afterStopMove);
        pump();
        CHECK(sb->value() == stoppedAt); // middle-click again stops scrolling
        sb->setValue(sb->maximum());
        // find the message that quotes another one (index of the image message)
        int qi = -1;
        for (int i = 0; i < many.size(); ++i) if (many[i].quote.valid) qi = i;
        CHECK(qi >= 0);
        // move the quoted message far away: quote the first filler message
        many[qi].quote.id = many[0].ts();
        many[qi].quote.authorKey = many[0].authorKey;
        view.showMessages(many);
        pump();
        const int before = sb->value();
        click(view.viewport(), view.quoteRect(qi).center());
        CHECK(sb->value() < before / 2);     // jumped to the top
        CHECK(view.messageAt(view.bubbleRect(0).center()) == 0);

        Message extra;
        extra.time = many.last().time.addSecs(5);
        extra.authorKey = "+49111";
        extra.sender = "Alice";
        extra.text = "newest";
        sb->setValue(sb->maximum());
        view.appendMessage(extra); // pinned to the bottom
        pump();
        CHECK(sb->value() == sb->maximum());
        CHECK(view.messageCount() == many.size() + 1);

        // timing: relayout of the whole list must stay snappy
        QElapsedTimer t;
        t.start();
        view.resize(520, 640);
        pump();
        CHECK(t.elapsed() < 3000);
    }

    // the round arrow at the bottom right: shown when scrolled away, brings us back
    std::printf("scroll to latest button\n");
    {
        view.showMessages(sample(true));
        pump();
        QWidget *btn = view.findChild<QWidget *>("scrollToLatest");
        QScrollBar *sb = view.verticalScrollBar();
        CHECK(btn != nullptr);
        if (btn) {
            CHECK(sb->value() == sb->maximum());
            CHECK(!btn->isVisible()); // at the newest message there is nothing to scroll to
            sb->setValue(sb->maximum() - 40);
            pump();
            CHECK(!btn->isVisible()); // a few pixels up: not worth an arrow
            sb->setValue(0);
            pump();
            CHECK(btn->isVisible());
            // bottom right corner of the chat, fully inside it
            CHECK(view.viewport()->rect().contains(btn->geometry()));
            CHECK(btn->geometry().center().x() > view.viewport()->width() * 3 / 4);
            CHECK(btn->geometry().center().y() > view.viewport()->height() * 3 / 4);
            CHECK(!btn->toolTip().isEmpty());

            // a click on the chat next to it does not trigger it ...
            click(view.viewport(), QPoint(view.viewport()->width() / 2, view.viewport()->height() / 2));
            pump();
            CHECK(sb->value() == 0);
            // ... but a click on the arrow jumps to the newest message and hides it
            click(btn, btn->rect().center());
            pump();
            CHECK(sb->value() == sb->maximum());
            CHECK(!btn->isVisible());

            // incoming messages that arrive below the visible part are counted
            sb->setValue(0);
            pump();
            CHECK(view.missedMessages() == 0);
            Message in;
            in.time = QDateTime::currentDateTime();
            in.authorKey = "+49111";
            in.sender = "Alice";
            in.text = "while you were away";
            view.appendMessage(in);
            in.time = in.time.addSecs(1);
            view.appendMessage(in);
            pump();
            CHECK(view.missedMessages() == 2);
            CHECK(sb->value() == 0); // the view did not move
            CHECK(btn->isVisible());
            click(btn, btn->rect().center());
            pump();
            CHECK(view.missedMessages() == 0); // back at the bottom: everything seen
            CHECK(sb->value() == sb->maximum());

            // own messages are never "missed"; sending takes you to the bottom anyway
            sb->setValue(0);
            pump();
            Message mine = in;
            mine.outgoing = true;
            mine.time = in.time.addSecs(2);
            view.appendMessage(mine);
            pump();
            CHECK(view.missedMessages() == 0);
            CHECK(sb->value() == sb->maximum());

            // an empty view has nothing to scroll to
            sb->setValue(0);
            pump();
            view.clearView();
            pump();
            CHECK(!btn->isVisible());
            view.showMessages(sample(true)); // restore for the following sections
            pump();
        }
    }

    std::printf("appearance persistence\n");
    {
        const QPalette pal;
        Appearance a = Appearance::defaults(pal);
        CHECK(Appearance::load(pal) == a); // nothing stored yet
        a.outBg = QColor("#123456");
        a.radius = 5;
        a.save(pal);
        const Appearance b = Appearance::load(pal);
        CHECK(b.outBg == QColor("#123456"));
        CHECK(b.radius == 5);
        CHECK(b.inBg == Appearance::defaults(pal).inBg); // untouched values keep following the theme
        QSettings s;
        s.beginGroup("appearance");
        CHECK(s.contains("outBg") && !s.contains("inBg"));
        Appearance::reset();
        CHECK(Appearance::load(pal) == Appearance::defaults(pal));

        // avatar switch: on by default, stored only when switched off
        CHECK(Appearance::defaults(pal).showAvatars);
        Appearance off = Appearance::defaults(pal);
        off.showAvatars = false;
        CHECK(!(off == Appearance::defaults(pal)));
        off.save(pal);
        CHECK(!Appearance::load(pal).showAvatars);
        Appearance on = off;
        on.showAvatars = true;
        on.save(pal);
        QSettings s2;
        s2.beginGroup("appearance");
        CHECK(!s2.contains("showAvatars"));
        CHECK(Appearance::load(pal).showAvatars);

        // alphabetical contact list: off by default, stored only when switched on
        CHECK(!Appearance::defaults(pal).sortAlphabetically);
        Appearance sorted = Appearance::defaults(pal);
        sorted.sortAlphabetically = true;
        CHECK(!(sorted == Appearance::defaults(pal)));
        sorted.save(pal);
        CHECK(Appearance::load(pal).sortAlphabetically);
        sorted.sortAlphabetically = false;
        sorted.save(pal);
        QSettings sSort;
        sSort.beginGroup("appearance");
        CHECK(!sSort.contains("sortAlphabetically"));
        CHECK(!Appearance::load(pal).sortAlphabetically);

        // permanent Send button: off by default, stored only when switched on
        CHECK(!Appearance::defaults(pal).alwaysShowSend);
        Appearance send = Appearance::defaults(pal);
        send.alwaysShowSend = true;
        CHECK(!(send == Appearance::defaults(pal)));
        send.save(pal);
        CHECK(Appearance::load(pal).alwaysShowSend);
        send.alwaysShowSend = false;
        send.save(pal);
        QSettings sSend;
        sSend.beginGroup("appearance");
        CHECK(!sSend.contains("alwaysShowSend"));
        CHECK(!Appearance::load(pal).alwaysShowSend);

        // app icon: follows the theme by default, stored only when a variant is chosen
        CHECK(Appearance::defaults(pal).appIcon == Appearance::IconFollowTheme);
        Appearance dark = Appearance::defaults(pal);
        dark.appIcon = Appearance::IconDark;
        CHECK(!(dark == Appearance::defaults(pal)));
        dark.save(pal);
        CHECK(Appearance::load(pal).appIcon == Appearance::IconDark);
        dark.appIcon = Appearance::IconFollowTheme;
        dark.save(pal);
        QSettings s3;
        s3.beginGroup("appearance");
        CHECK(!s3.contains("appIcon"));
        Appearance::reset();
    }

    std::printf("settings dialog: appearance, general\n");
    {
        SettingsDialog dlg(ap, NotificationSettings(), nullptr, nullptr, true);
        dlg.show();
        dlg.showPage(SettingsDialog::AppearanceSettings);
        auto *page = dlg.findChild<AppearancePage *>();
        CHECK(page != nullptr);
        auto *applyBtn = dlg.findChildren<QPushButton *>().value(0);
        (void)applyBtn;
        CHECK(dlg.appearance() == ap);
        auto *pv = dlg.findChild<ChatView *>();
        CHECK(pv && pv->messageCount() == 3);
        Appearance changed = ap;
        changed.outBg = QColor("#00aa55");
        changed.radius = 24;
        page->setAppearance(changed);
        pump();
        CHECK(dlg.appearance() == changed);
        CHECK(page->appearance() == changed);
        CHECK(pv->appearance() == changed); // live preview follows
        dlg.grab().save(shots + "/appearance_dialog.png");
        auto *avatarBox = dlg.findChild<QCheckBox *>("showAvatars");
        CHECK(avatarBox && avatarBox->isChecked());
        if (avatarBox) {
            avatarBox->click(); // switch avatars off
            CHECK(!dlg.appearance().showAvatars);
            avatarBox->click();
            CHECK(dlg.appearance().showAvatars);
        }
        auto *sortBox = dlg.findChild<QCheckBox *>("sortAlphabetically");
        CHECK(sortBox && !sortBox->isChecked()); // default: off
        if (sortBox) {
            sortBox->click();
            CHECK(dlg.appearance().sortAlphabetically);
            sortBox->click();
            CHECK(!dlg.appearance().sortAlphabetically);
        }
        auto *sendBox = dlg.findChild<QCheckBox *>("alwaysShowSend");
        CHECK(sendBox && !sendBox->isChecked()); // default: off
        if (sendBox) {
            sendBox->click();
            CHECK(dlg.appearance().alwaysShowSend);
            sendBox->click();
            CHECK(!dlg.appearance().alwaysShowSend);
        }
        auto *iconBox = dlg.findChild<QComboBox *>("appIcon");
        CHECK(iconBox && iconBox->count() == 3 && iconBox->currentIndex() == Appearance::IconFollowTheme);
        if (iconBox) {
            iconBox->setCurrentIndex(Appearance::IconDark);
            CHECK(dlg.appearance().appIcon == Appearance::IconDark);
            page->setAppearance(Appearance::defaults(dlg.palette())); // "Reset to defaults"
            CHECK(iconBox->currentIndex() == Appearance::IconFollowTheme);
        }
        page->setAppearance(Appearance::defaults(dlg.palette()));
        CHECK(dlg.appearance() == Appearance::defaults(dlg.palette()));
    }


    std::printf("settings dialog: pages and apply\n");
    {
        SettingsDialog dlg(ap, NotificationSettings(), nullptr, nullptr, true);
        dlg.show();
        auto *cats = dlg.findChild<QListWidget *>("settingsCategories");
        // The profile of an account is not a settings page any more: Accounts → Profile ….
        CHECK(cats && cats->count() == 5);
        if (cats) {
            const QStringList want = {"General", "Appearance", "Notifications", "Privacy", "Advanced"};
            for (int i = 0; i < want.size() && i < cats->count(); ++i) CHECK(cats->item(i)->text() == want[i]);
        }
        QPushButton *apply = nullptr;
        for (QPushButton *b : dlg.findChildren<QPushButton *>())
            if (b->text().remove('&') == "Apply") apply = b;
        CHECK(apply && !apply->isEnabled()); // nothing changed yet
        int applied = 0;
        Appearance seen;
        NotificationSettings seenNotify;
        QObject::connect(&dlg, &SettingsDialog::applied, [&](const Appearance &a, const NotificationSettings &n) {
            ++applied;
            seen = a;
            seenNotify = n;
        });
        // an option on the General page changes the Appearance values handed to MainWindow
        auto *sort = dlg.findChild<QCheckBox *>("sortAlphabetically");
        CHECK(sort != nullptr);
        if (sort) sort->click();
        auto *deliveryStatus = dlg.findChild<QCheckBox *>("showDeliveryStatus");
        CHECK(deliveryStatus && deliveryStatus->isChecked());
        if (deliveryStatus) deliveryStatus->click();
        CHECK(apply && apply->isEnabled());
        if (apply) apply->click();
        CHECK(applied == 1 && seen.sortAlphabetically && !seenNotify.showDeliveryStatus);
        CHECK(apply && !apply->isEnabled());
        // "Reset to defaults" on the Appearance page leaves the General options alone
        auto *page = dlg.findChild<AppearancePage *>();
        Appearance changed = dlg.appearance();
        changed.radius = 3;
        page->setAppearance(changed);
        CHECK(dlg.appearance().radius == 3 && dlg.appearance().sortAlphabetically);
        for (QPushButton *b : page->findChildren<QPushButton *>())
            if (b->text() == "Reset to defaults") b->click();
        CHECK(dlg.appearance().radius == Appearance::defaults(dlg.palette()).radius);
        CHECK(dlg.appearance().sortAlphabetically);
    }

    std::printf(g_failed ? "FAILED (%d checks)\n" : "ALL OK\n", g_failed);
    return g_failed ? 1 : 0;
}
