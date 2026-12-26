// Entering the duress password on the lock screen removes the data of every
// backend (Signal and Matrix are handled in MainWindow, IRC, XMPP and Telegram
// in the Rust core) and leaves no account or lock settings behind.
#include "AppLockSettings.h"
#include "HistoryKeychain.h"
#include "LockDialog.h"
#include "MainWindow.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLineEdit>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>
#include <cstring>

static int g_failed = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);              \
            ++g_failed;                                                                \
        }                                                                              \
    } while (0)

static bool writeFile(const QString &path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    return file.write("secret") == 6;
}

int main(int argc, char **argv)
{
#if defined(Q_OS_LINUX)
    // Never access the developer's desktop keychain from a destructive test.
    if (argc >= 2 && std::strcmp(argv[1], "--keychain-helper") == 0)
        return qgetenv("QTKEYCHAIN_BACKEND") == "absent" ? 2 : 3;
    qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent/corvus-test-bus");
#endif
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("corvus"));
    QApplication::setApplicationName(QStringLiteral("corvus"));

    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    if (!tmp.isValid()) return 1;

    const QString dataDir = tmp.path() + QStringLiteral("/data");
    const QString configDir = tmp.path() + QStringLiteral("/config");
    qputenv("XDG_DATA_HOME", dataDir.toUtf8());
    qputenv("XDG_CONFIG_HOME", configDir.toUtf8());
    qputenv("HOME", (tmp.path() + QStringLiteral("/home")).toUtf8());
    for (const char *name : {"CORVUS_IRC_DATA_DIR", "CORVUS_XMPP_DATA_DIR", "CORVUS_GRAM_DATA_DIR",
                             "CORVUS_TELEGRAM_DATA_DIR", "CORVUS_CLI_DIR"}) {
        qunsetenv(name);
    }
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, configDir);

    // Data of all backends plus an unrelated file that must stay.
    CHECK(writeFile(dataDir + QStringLiteral("/corvus-cli/accounts/file")));
    CHECK(writeFile(dataDir + QStringLiteral("/corvus-cli/keyring.enc")));
    CHECK(writeFile(dataDir + QStringLiteral("/corvus-matrix/store/file")));
    CHECK(writeFile(dataDir + QStringLiteral("/corvus-irc/accounts/abc/config.json")));
    CHECK(writeFile(dataDir + QStringLiteral("/corvus-xmpp/accounts/def/omemo.sqlite")));
    CHECK(writeFile(dataDir + QStringLiteral("/corvus-gram/api.json")));
    CHECK(writeFile(dataDir + QStringLiteral("/corvus-gram/accounts/xyz/session.sqlite")));
    CHECK(writeFile(dataDir + QStringLiteral("/corvus-telegram/legacy.txt")));
    CHECK(writeFile(dataDir + QStringLiteral("/keep.txt")));

    QSettings settings;
    settings.clear();
#if defined(Q_OS_LINUX)
    QString error;
    qputenv("QTKEYCHAIN_BACKEND", "unavailable");
    CHECK(!HistoryKeychain::clear(error));
    settings.setValue(QStringLiteral("historyKeyProviders/unavailable"), true);
    qputenv("QTKEYCHAIN_BACKEND", "absent");
    CHECK(!HistoryKeychain::clear(error));
    settings.remove(QStringLiteral("historyKeyProviders/unavailable"));
    CHECK(HistoryKeychain::clear(error));
#endif
    settings.setValue(QStringLiteral("accounts/registry"), QStringLiteral("[]"));
    settings.setValue(QStringLiteral("backend/irc/account"), QStringLiteral("alice@irc.example.org"));
    settings.setValue(QStringLiteral("backend/xmpp/account"), QStringLiteral("alice@example.org"));
    settings.setValue(QStringLiteral("backend/telegram/account"), QStringLiteral("tg:12345"));
    settings.sync();

    AppLockSettings lock;
    lock.enabled = true;
    lock.setPassword(QStringLiteral("normal-password"));
    lock.setDuressPassword(QStringLiteral("duress-password"));
    lock.save();

    bool enteredDuress = false;
    QTimer dialogs;
    QObject::connect(&dialogs, &QTimer::timeout, [&] {
        if (enteredDuress) return;
        auto *dialog = qobject_cast<LockDialog *>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto *edit = dialog->findChild<QLineEdit *>();
        if (!edit) return;
        edit->setText(QStringLiteral("duress-password"));
        enteredDuress = true;
        dialog->accept();
    });
    dialogs.start(10);

    MainWindow w;
    w.showAtStartup();
    QTimer::singleShot(5000, &app, &QCoreApplication::quit);
    app.exec();
    dialogs.stop();

    CHECK(enteredDuress);
    // The default corvus-cli directory belongs to the backend, so the whole
    // directory is removed. (When CORVUS_CLI_DIR is set, only its state files are.)
    CHECK(!QFileInfo::exists(dataDir + QStringLiteral("/corvus-cli")));
    CHECK(!QFileInfo::exists(dataDir + QStringLiteral("/corvus-cli/accounts")));
    CHECK(!QFileInfo::exists(dataDir + QStringLiteral("/corvus-cli/keyring.enc")));
    for (const char *name : {"corvus-matrix", "corvus-irc", "corvus-xmpp", "corvus-gram", "corvus-telegram"}) {
        CHECK(!QFileInfo::exists(dataDir + QLatin1Char('/') + QLatin1String(name)));
    }
    CHECK(QFileInfo::exists(dataDir + QStringLiteral("/keep.txt")));

    QSettings after;
    CHECK(!after.contains(QStringLiteral("appLock")));
    CHECK(!after.contains(QStringLiteral("accounts")));
    CHECK(!after.contains(QStringLiteral("backend")));
    const AppLockSettings cleared = AppLockSettings::load();
    CHECK(!cleared.enabled);
    CHECK(!cleared.hasPassword());
    CHECK(!cleared.hasDuressPassword());

    std::printf(g_failed ? "FAILED (%d checks)\n" : "ALL OK\n", g_failed);
    return g_failed ? 1 : 0;
}
