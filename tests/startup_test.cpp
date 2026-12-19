// Start-up behaviour against a mock signal-cli that fails, is empty, slow, or exits non-zero.
#include "AccountsDialog.h"
#include "MainWindow.h"
#include "MessageInput.h"
#include "PassphraseDialog.h"
#include "SignalCli.h"

#include <QApplication>
#include <QAbstractButton>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QListWidget>
#include <QMessageBox>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <cstdio>

static int g_failed = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);              \
            ++g_failed;                                                                \
        }                                                                              \
    } while (0)

static QString g_box; // text of the last message box
static bool g_boxSeen = false;

static void autoDialogs()
{
    QWidget *w = QApplication::activeModalWidget();
    if (!w) return;
    if (auto *pd = qobject_cast<PassphraseDialog *>(w)) {
        for (QLineEdit *e : pd->findChildren<QLineEdit *>()) e->setText(QStringLiteral("test-passphrase-1"));
        pd->accept();
    } else if (auto *mb = qobject_cast<QMessageBox *>(w)) {
        if (mb->windowTitle() == QStringLiteral("Protect chat history")) {
            QPushButton *keychain = nullptr;
            QPushButton *passphrase = nullptr;
            for (QAbstractButton *button : mb->buttons()) {
                if (button->text().contains(QStringLiteral("System keychain")))
                    keychain = qobject_cast<QPushButton *>(button);
                if (button->text() == QStringLiteral("Use a passphrase"))
                    passphrase = qobject_cast<QPushButton *>(button);
            }
            CHECK(passphrase != nullptr);
            if (keychain) CHECK(mb->defaultButton() == keychain);
            if (passphrase) {
                passphrase->click();
                return;
            }
        }
        g_box = mb->text() + QLatin1Char('\n') + mb->informativeText();
        g_boxSeen = true;
        mb->reject();
    }
}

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

// The composer stays disabled until the backend is connected: the enabled
// state of the input field is the window's observable connection state.
static bool composerEnabled(MainWindow &w)
{
    MessageInput *input = w.findChild<MessageInput *>();
    return input && input->isEnabled();
}

static bool listHas(QListWidget *l, const QString &needle)
{
    for (int i = 0; i < l->count(); ++i)
        if (l->item(i)->text().contains(needle)) return true;
    return false;
}

// Runs a MainWindow with a fresh data directory and the given mock behaviour.
struct Run {
    QTemporaryDir tmp;
    std::unique_ptr<MainWindow> w;
    explicit Run(const QByteArray &accounts, const QByteArray &sleep = "0",
                 const QList<QPair<QByteArray, QByteArray>> &env = {})
    {
        g_box.clear();
        g_boxSeen = false;
        qputenv("MOCK_ACCOUNTS", accounts);
        qputenv("MOCK_SLEEP", sleep);
        qunsetenv("MOCK_INJECT");
        qunsetenv("MOCK_OLD_GROUP");
        for (const auto &entry : env) qputenv(entry.first, entry.second);
        qputenv("XDG_DATA_HOME", (tmp.path() + "/data").toUtf8());
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, tmp.path() + "/config");
        QSettings().setValue("executable", QStringLiteral(MOCK_CLI));
        QSettings().setValue("historyProtectionMode", QStringLiteral("passphrase"));
        w = std::make_unique<MainWindow>();
        w->show();
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName("corvus");
    QApplication::setApplicationName("corvus");
    QTimer dialogs;
    QObject::connect(&dialogs, &QTimer::timeout, autoDialogs);
    dialogs.start(25);

    std::printf("pure functions\n");
    {
        CHECK(SignalCli::parseAccounts(R"([{"number":"+49123456789"}])") == QStringList{"+49123456789"});
        CHECK(SignalCli::parseAccounts("[]").isEmpty());
        CHECK(SignalCli::parseAccounts(R"([{"number":"+49111111"},{"number":"+49222222"}])").size() == 2);
        CHECK(SignalCli::parseAccounts("Number: +4915112345678\n") == QStringList{"+4915112345678"});
        CHECK(SignalCli::parseAccounts("WARNING: something\n[{\"number\":\"+49123456\"}]") == QStringList{"+49123456"});
        CHECK(SignalCli::parseAccounts("garbage without numbers").isEmpty());

        QProcessEnvironment base;
        base.insert("APPDIR", "/tmp/.mount_x");
        base.insert("LD_LIBRARY_PATH", "/tmp/.mount_x/usr/lib:/usr/lib");
        base.insert("PATH", "/tmp/.mount_x/usr/bin:/usr/bin:/bin");
        base.insert("QT_PLUGIN_PATH", "/tmp/.mount_x/usr/plugins");
        const QProcessEnvironment clean = SignalCli::childEnvironment(base);
        CHECK(clean.value("LD_LIBRARY_PATH") == "/usr/lib");
        CHECK(clean.value("PATH") == "/usr/bin:/bin");
        CHECK(!clean.contains("QT_PLUGIN_PATH"));
        QProcessEnvironment plain;
        plain.insert("LD_LIBRARY_PATH", "/opt/x/lib");
        CHECK(SignalCli::childEnvironment(plain).value("LD_LIBRARY_PATH") == "/opt/x/lib"); // untouched outside an AppImage

        qunsetenv("CORVUS_DEBUG");
        CHECK(!SignalCli::maskNumbers("account +4915112345678 ok").contains("15112345"));
    }

    std::printf("start minimized in tray setting\n");
    {
        QTemporaryDir settingsDir;
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, settingsDir.path());
        NotificationSettings settings = NotificationSettings::load();
        CHECK(!settings.startMinimizedInTray);
        settings.startMinimizedInTray = true;
        settings.save();
        CHECK(NotificationSettings::load().startMinimizedInTray);
        CHECK(MainWindow::shouldStartMinimizedInTray(true, true));
        CHECK(!MainWindow::shouldStartMinimizedInTray(false, true));
        CHECK(!MainWindow::shouldStartMinimizedInTray(true, false));
    }

    std::printf("signal-cli fails -> the real error is shown, NOT \"no account\"\n");
    {
        Run r("fail");
        CHECK(waitFor([] { return g_boxSeen; }));
        CHECK(g_box.contains("boom: cannot read config"));
        CHECK(g_box.contains("exited with code 3"));
        CHECK(g_box.contains("Command:"));
        CHECK(!g_box.contains("No account"));
        CHECK(!g_box.contains("no account is set up"));
        CHECK(!composerEnabled(*r.w));
    }

    std::printf("empty account list on first start -> general no-account message and overview\n");
    {
        Run r("empty");
        CHECK(waitFor([] { return g_boxSeen; }));
        CHECK(g_box.contains("No account is set up yet"));
        CHECK(!g_box.contains("corvus-cli"));
        auto *overview = r.w->findChild<AccountsDialog *>(QStringLiteral("accountsDialog"));
        CHECK(waitFor([&] { return overview && overview->isVisible(); }));
        CHECK(!composerEnabled(*r.w)); // nothing connects: the composer stays locked
    }

    std::printf("valid output but non-zero exit code -> still connects\n");
    {
        Run r("okexit1");
        CHECK(waitFor([&] { return composerEnabled(*r.w); }));
        CHECK(!g_boxSeen);
    }

    std::printf("slow signal-cli -> the window stays responsive\n");
    {
        Run r("ok", "1.0"); // --version and listAccounts take one second each
        QElapsedTimer tick;
        tick.start();
        qint64 maxGap = 0;
        bool sawPending = false;
        QTimer ticker;
        QObject::connect(&ticker, &QTimer::timeout, [&] {
            if (!composerEnabled(*r.w)) { // the composer stays disabled while connecting
                sawPending = true;
                maxGap = qMax(maxGap, tick.elapsed());
            }
            tick.restart();
        });
        ticker.start(10);
        CHECK(waitFor([&] { return composerEnabled(*r.w); }));
        ticker.stop();
        CHECK(sawPending);
        std::printf("  longest event-loop gap while connecting: %lld ms\n", static_cast<long long>(maxGap));
        CHECK(maxGap < 400);
        CHECK(!g_boxSeen);
    }

    std::printf("a group the phone no longer lists is not shown, also with history\n");
    {
        QTemporaryDir injectDir;
        CHECK(injectDir.isValid());
        const QString injectFile = injectDir.path() + QStringLiteral("/inject.jsonl");
        {
            QFile f(injectFile);
            CHECK(f.open(QIODevice::WriteOnly));
            auto put = [&](const QJsonObject &envelope) {
                f.write(QJsonDocument(envelope).toJson(QJsonDocument::Compact) + "\n");
            };
            const qint64 ts = 1700000000000LL;
            // The group message comes first, the contact message after it: the mock emits the file
            // in order, so Erin's chat proves the group envelope has been processed as well.
            put({{"sourceNumber", "+49111"}, {"sourceName", "Alice"}, {"timestamp", ts},
                 {"dataMessage", QJsonObject{{"timestamp", ts}, {"message", "before I left"},
                                              {"groupInfo", QJsonObject{{"groupId", "T0xE"}}}}}});
            put({{"sourceNumber", "+49555"}, {"sourceName", "Erin"}, {"timestamp", ts + 1},
                 {"dataMessage", QJsonObject{{"timestamp", ts + 1}, {"message", "hi"}}}});
        }
        const QByteArray inject = injectFile.toUtf8();

        // The same group as a member group the phone lists: its injected message creates the chat,
        // so the run below tests the hiding and not an envelope the app never handled.
        {
            Run r("ok", "0", {{"MOCK_INJECT", inject}, {"MOCK_OLD_GROUP", "listed"}});
            auto *list = r.w->findChild<QListWidget *>(QStringLiteral("conversationList"));
            CHECK(list);
            if (list) CHECK(waitFor([&] { return listHas(list, "Old group"); }));
        }

        // Left on another device: the phone's group list no longer has the group, so it is not
        // listed here either. Its history stays on disk.
        {
            Run r("ok", "0", {{"MOCK_INJECT", inject}, {"MOCK_OLD_GROUP", "unlisted"}});
            auto *list = r.w->findChild<QListWidget *>(QStringLiteral("conversationList"));
            CHECK(list);
            if (list) {
                CHECK(waitFor([&] { return listHas(list, "Erin"); }));
                CHECK(!listHas(list, "Old group"));
            }
        }
    }

    std::printf(g_failed ? "FAILED (%d checks)\n" : "ALL OK\n", g_failed);
    return g_failed ? 1 : 0;
}
