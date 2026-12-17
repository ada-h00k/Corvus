// End-to-end: @mention suggestions in Signal and Matrix groups against the mock backend.
#include "Accounts.h"
#include "MainWindow.h"
#include "MessageInput.h"
#include "PassphraseDialog.h"

#include <QAbstractButton>
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextCursor>
#include <QThread>
#include <QTimer>
#include <cstdio>
#include <memory>

static int g_failed = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);              \
            ++g_failed;                                                                \
        }                                                                              \
    } while (0)

static bool waitFor(const std::function<bool()> &cond, int ms = 20000)
{
    QElapsedTimer t;
    t.start();
    while (!cond()) {
        if (t.elapsed() > ms) return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(2);
    }
    return true;
}

static void autoDialogs()
{
    QWidget *w = QApplication::activeModalWidget();
    if (!w) return;
    if (auto *pd = qobject_cast<PassphraseDialog *>(w)) {
        for (QLineEdit *e : pd->findChildren<QLineEdit *>()) e->setText(QStringLiteral("test-passphrase-1"));
        pd->accept();
    } else if (auto *mb = qobject_cast<QMessageBox *>(w)) {
        if (mb->windowTitle() == QStringLiteral("Protect chat history")) {
            for (QAbstractButton *button : mb->buttons()) {
                if (button->text() == QStringLiteral("Use a passphrase")) {
                    static_cast<QPushButton *>(button)->click();
                    return;
                }
            }
        }
        mb->reject();
    } else if (auto *input = qobject_cast<QInputDialog *>(w)) {
        input->accept();
    }
}

static void setupTemp(const QTemporaryDir &tmp, const QByteArray &accounts)
{
    qputenv("MOCK_ACCOUNTS", accounts);
    qputenv("MOCK_SLEEP", "0");
    qunsetenv("MOCK_INJECT");
    qunsetenv("MOCK_OLD_GROUP");
    qputenv("XDG_DATA_HOME", (tmp.path() + "/data").toUtf8());
    const QByteArray logPath = (tmp.path() + "/rpc.log").toUtf8();
    QFile::remove(QString::fromUtf8(logPath));
    qputenv("MOCK_LOG", logPath);
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, tmp.path() + "/config");
    QSettings s;
    s.clear();
    s.setValue("executable", QStringLiteral(MOCK_CLI));
    s.setValue("historyProtectionMode", QStringLiteral("passphrase"));
    s.sync();
}

static QListWidget *conversationList(MainWindow &w)
{
    return w.findChild<QListWidget *>(QStringLiteral("conversationList"));
}

static bool hasConversation(QListWidget *list, const QString &needle)
{
    if (!list) return false;
    for (int i = 0; i < list->count(); ++i)
        if (list->item(i)->text().contains(needle)) return true;
    return false;
}

static bool selectConversation(QListWidget *list, const QString &needle)
{
    if (!list) return false;
    for (int i = 0; i < list->count(); ++i) {
        if (!list->item(i)->text().contains(needle)) continue;
        list->setCurrentRow(i);
        return true;
    }
    return false;
}

static bool mentionListHas(QListWidget *list, const QString &name)
{
    if (!list) return false;
    for (int i = 0; i < list->count(); ++i)
        if (list->item(i)->text() == name) return true;
    return false;
}

static bool logHasMention(const QString &path, const QString &account, const QString &expected)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    for (const QByteArray &line : f.readAll().split('\n')) {
        if (line.isEmpty()) continue;
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        if (o.value(QStringLiteral("method")).toString() != QLatin1String("send")) continue;
        if (o.value(QStringLiteral("_account")).toString() != account) continue;
        const QJsonArray mentions =
            o.value(QStringLiteral("params")).toObject().value(QStringLiteral("mention")).toArray();
        for (const QJsonValue &v : mentions)
            if (v.toString() == expected) return true;
    }
    return false;
}

static bool mentionRoundTrip(MainWindow &w, const QString &groupTitle, const QString &account,
                             const QString &expectedId, const QString &logPath)
{
    QListWidget *list = conversationList(w);
    if (!waitFor([&] { return hasConversation(list, groupTitle); })) {
        std::printf("  no conversation %s\n", qPrintable(groupTitle));
        return false;
    }
    CHECK(selectConversation(list, groupTitle));
    MessageInput *input = w.findChild<MessageInput *>();
    if (!waitFor([&] { return input && input->isEnabled(); })) {
        std::printf("  composer not enabled\n");
        return false;
    }

    input->setText(QStringLiteral("@Ali"));
    input->moveCursor(QTextCursor::End);
    QListWidget *suggestions =
        w.findChild<QListWidget *>(QStringLiteral("mentionSuggestionList"));
    QWidget *popup = w.findChild<QWidget *>(QStringLiteral("mentionSuggestionPopup"));
    CHECK(waitFor([&] { return suggestions && suggestions->count() == 1 &&
                               mentionListHas(suggestions, QStringLiteral("Alice")); }));
    CHECK(popup && popup->isVisible());
    if (!suggestions || suggestions->count() != 1) return false;

    // Enter accepts the highlighted suggestion instead of sending.
    QKeyEvent accept(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(input, &accept);
    CHECK(input->toPlainText().startsWith(QStringLiteral("@Alice")));
    CHECK(input->mentionRanges().size() == 1);
    if (input->mentionRanges().size() == 1)
        CHECK(input->mentionRanges().first().uuid.endsWith(expectedId));
    CHECK(popup && !popup->isVisible());

    // The second Enter sends the message with the mention metadata.
    QKeyEvent send(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(input, &send);
    const QString expectedParam = QStringLiteral("0:5:") + expectedId;
    CHECK(waitFor([&] { return logHasMention(logPath, account, expectedParam); }));
    return true;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("corvus"));
    QApplication::setApplicationName(QStringLiteral("corvus"));
    QTimer dialogs;
    QObject::connect(&dialogs, &QTimer::timeout, autoDialogs);
    dialogs.start(25);

    std::printf("Signal: @ suggestion inserts and sends a mention\n");
    {
        QTemporaryDir tmp;
        CHECK(tmp.isValid());
        setupTemp(tmp, "+491234567");
        auto w = std::make_unique<MainWindow>();
        w->show();
        CHECK(mentionRoundTrip(*w, QStringLiteral("Team"), QStringLiteral("+491234567"),
                               QStringLiteral("+49111"), tmp.path() + "/rpc.log"));
    }

    std::printf("Matrix: @ suggestion uses roomInfo members and sends a mention\n");
    {
        QTemporaryDir tmp;
        CHECK(tmp.isValid());
        setupTemp(tmp, "+491234567");
        const QString wrapper = tmp.path() + QStringLiteral("/corvus-matrix-mock");
        QFile script(wrapper);
        CHECK(script.open(QIODevice::WriteOnly));
        script.write(QStringLiteral("#!/bin/sh\nMOCK_MATRIX=1 exec \"%1\" \"$@\"\n")
                         .arg(QStringLiteral(MOCK_CLI)).toUtf8());
        script.close();
        CHECK(script.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                    QFileDevice::ExeOwner));
        QSettings().setValue(QStringLiteral("backend/matrix/path"), wrapper);
        QSettings().sync();
        Accounts::add(QStringLiteral("matrix"), QStringLiteral("@me:example.org"), true);
        auto w = std::make_unique<MainWindow>();
        w->show();
        CHECK(mentionRoundTrip(*w, QStringLiteral("Matrix Team"), QStringLiteral("@me:example.org"),
                               QStringLiteral("@alice:example.org"), tmp.path() + "/rpc.log"));
    }

    std::printf(g_failed ? "FAILED (%d checks)\n" : "ALL OK\n", g_failed);
    return g_failed ? 1 : 0;
}
