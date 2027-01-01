// Headless test of the backend list: which program belongs to which messenger,
// which one is switched on, where its path and its account are kept, and how a
// version line is attributed.
#include "Backends.h"
#include "SignalCli.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <cstdio>

static int g_failed = 0;
#define CHECK(cond)                                                                                     \
    do {                                                                                                \
        if (!(cond)) {                                                                                  \
            std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);                                \
            ++g_failed;                                                                                 \
        }                                                                                               \
    } while (0)

using Kind = Backends::Kind;

// An executable file on disk, which is what a chosen backend program is.
static QString fakeProgram(const QDir &dir, const QString &name)
{
    const QString path = dir.filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return QString();
    file.write("#!/bin/sh\nexit 0\n");
    file.close();
    file.setPermissions(file.permissions() | QFileDevice::ExeOwner | QFileDevice::ReadOwner);
    return path;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("CorvusBackendsTest"));
    QCoreApplication::setApplicationName(QStringLiteral("CorvusBackendsTest"));
    // Keep the test away from the real settings of the user.
    QTemporaryDir config;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config.path());
    QSettings().clear();

#ifdef Q_OS_LINUX
    // Run a copy of this test in an AppImage layout without changing the build directory.
    if (app.arguments().contains(QStringLiteral("--appimage-check"))) {
        const QString bin = QCoreApplication::applicationDirPath();
        const QString old = QStringLiteral("/tmp/.mount_corvus123456/usr/bin/corvus-cli");
        QSettings().setValue(QStringLiteral("executable"), old);
        CHECK(Backends::resolve(Kind::Signal) == bin + QStringLiteral("/corvus-cli"));
        CHECK(Backends::storedPath(Kind::Signal) == old);
        Backends::setPath(Kind::Signal, QStringLiteral("/missing/custom/usr/bin/corvus-cli"));
        CHECK(Backends::resolve(Kind::Signal).isEmpty());
        Backends::setPath(Kind::Signal, old);
        qputenv("APPDIR", config.path().toUtf8());
        CHECK(Backends::resolve(Kind::Signal).isEmpty());
        qunsetenv("APPDIR");
        CHECK(Backends::resolve(Kind::Signal).isEmpty());
        return g_failed ? 1 : 0;
    }
    // The FlatPark wrapper starts the Flatpak bundle from /app/extra/corvus/bin.
    // A saved path from another layout must resolve to the packaged backend there.
    if (app.arguments().contains(QStringLiteral("--flatpak-layout-check"))) {
        const QString bin = QCoreApplication::applicationDirPath();
        const QString old = QStringLiteral("/app/bin/corvus-matrix");
        Backends::setPath(Kind::Matrix, old);
        CHECK(Backends::resolve(Kind::Matrix) == bin + QStringLiteral("/corvus-matrix"));
        CHECK(Backends::storedPath(Kind::Matrix) == old);
        Backends::setPath(Kind::Matrix, QStringLiteral("/missing/host/bin/corvus-matrix"));
        CHECK(Backends::resolve(Kind::Matrix) == bin + QStringLiteral("/corvus-matrix"));
        return g_failed ? 1 : 0;
    }
    QTemporaryDir image;
    if (!image.isValid()) return 1;
    const QDir bin(image.filePath(QStringLiteral("usr/bin")));
    CHECK(bin.mkpath(QStringLiteral(".")));
    CHECK(!fakeProgram(bin, QStringLiteral("corvus-cli")).isEmpty());
    const QString child = bin.filePath(QStringLiteral("backends_test"));
    CHECK(QFile::copy(QCoreApplication::applicationFilePath(), child));
    QProcess check;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("APPDIR"), image.path());
    env.insert(QStringLiteral("PATH"), bin.path());
    check.setProcessEnvironment(env);
    check.setProcessChannelMode(QProcess::ForwardedChannels);
    check.start(child, {QStringLiteral("--appimage-check")});
    CHECK(check.waitForFinished() && check.exitStatus() == QProcess::NormalExit && check.exitCode() == 0);

    QTemporaryDir flatparkImage;
    CHECK(flatparkImage.isValid());
    const QDir flatparkBin(flatparkImage.filePath(QStringLiteral("extra/corvus/bin")));
    CHECK(flatparkBin.mkpath(QStringLiteral(".")));
    CHECK(!fakeProgram(flatparkBin, QStringLiteral("corvus-matrix")).isEmpty());
    const QString flatpakChild = flatparkBin.filePath(QStringLiteral("backends_test"));
    CHECK(QFile::copy(QCoreApplication::applicationFilePath(), flatpakChild));
    QProcess flatpakCheck;
    auto flatpakEnv = QProcessEnvironment::systemEnvironment();
    flatpakEnv.insert(QStringLiteral("FLATPAK_ID"), QStringLiteral("io.github.ada_h00k.Corvus"));
    flatpakEnv.insert(QStringLiteral("PATH"), flatparkBin.path());
    flatpakCheck.setProcessEnvironment(flatpakEnv);
    flatpakCheck.setProcessChannelMode(QProcess::ForwardedChannels);
    flatpakCheck.start(flatpakChild, {QStringLiteral("--flatpak-layout-check")});
    CHECK(flatpakCheck.waitForFinished() && flatpakCheck.exitStatus() == QProcess::NormalExit
          && flatpakCheck.exitCode() == 0);
#endif

    QProcessEnvironment inherited;
    inherited.insert(QStringLiteral("CORVUS_CLI_SECRET"), QStringLiteral("present"));
    inherited.insert(QStringLiteral("CORVUS_CLI_SECRET_PREVIOUS"), QStringLiteral("present"));
    const auto probe = SignalCli::childEnvironment(inherited);
    CHECK(!probe.contains(QStringLiteral("CORVUS_CLI_SECRET")));
    CHECK(!probe.contains(QStringLiteral("CORVUS_CLI_SECRET_PREVIOUS")));
    const auto ordinary = SignalCli::environmentWithSecret(QStringLiteral("current"), {}, inherited);
    CHECK(!ordinary.contains(QStringLiteral("CORVUS_CLI_SECRET_PREVIOUS")));

    // The names the rest of the program and the settings file rely on.
    CHECK(Backends::all().size() == 5);
    CHECK(Backends::id(Kind::Signal) == "signal");
    CHECK(Backends::id(Kind::Matrix) == "matrix");
    CHECK(Backends::id(Kind::Irc) == "irc");
    CHECK(Backends::id(Kind::Xmpp) == "xmpp");
    CHECK(Backends::id(Kind::Telegram) == "telegram");
    CHECK(Backends::name(Kind::Signal) == "Signal");
    CHECK(Backends::name(Kind::Matrix) == "Matrix");
    CHECK(Backends::name(Kind::Irc) == "IRC");
    CHECK(Backends::name(Kind::Xmpp) == "XMPP");
    CHECK(Backends::name(Kind::Telegram) == "Telegram");
    CHECK(Backends::program(Kind::Signal) == "corvus-cli");
    CHECK(Backends::program(Kind::Matrix) == "corvus-matrix");
    CHECK(Backends::program(Kind::Irc) == "corvus-irc");
    CHECK(Backends::program(Kind::Xmpp) == "corvus-xmpp");
    CHECK(Backends::program(Kind::Telegram) == "corvus-gram");
    Kind parsed = Kind::Signal;
    CHECK(Backends::fromId(QStringLiteral("irc"), &parsed) && parsed == Kind::Irc);
    CHECK(Backends::fromId(QStringLiteral("matrix"), &parsed) && parsed == Kind::Matrix);
    CHECK(Backends::fromId(QStringLiteral("xmpp"), &parsed) && parsed == Kind::Xmpp);
    CHECK(Backends::fromId(QStringLiteral("telegram"), &parsed) && parsed == Kind::Telegram);
    CHECK(!Backends::fromId(QStringLiteral("slack"), &parsed));

    // Both are on until the user turns one off: a missing program decides anyway.
    CHECK(Backends::enabled(Kind::Signal));
    CHECK(Backends::enabled(Kind::Matrix));
    Backends::setEnabled(Kind::Matrix, false);
    CHECK(!Backends::enabled(Kind::Matrix));
    CHECK(Backends::enabled(Kind::Signal));
    Backends::setEnabled(Kind::Matrix, true);
    CHECK(Backends::enabled(Kind::Matrix));

    // A chosen path is remembered and used as long as the file is there.
    QTemporaryDir programs;
    const QDir programDir(programs.path());
    const QString signal = fakeProgram(programDir, QStringLiteral("corvus-cli"));
    const QString matrix = fakeProgram(programDir, QStringLiteral("corvus-matrix"));
    CHECK(!signal.isEmpty() && !matrix.isEmpty());
    Backends::setPath(Kind::Signal, signal);
    Backends::setPath(Kind::Matrix, matrix);
    CHECK(Backends::storedPath(Kind::Signal) == signal);
    CHECK(Backends::storedPath(Kind::Matrix) == matrix);
    CHECK(Backends::resolve(Kind::Signal) == signal);
    CHECK(Backends::resolve(Kind::Matrix) == matrix);

    // The Signal path also stays in the old key, so an update keeps the choice.
    CHECK(QSettings().value(QStringLiteral("executable")).toString() == signal);

    // A missing selection must not silently switch to another executable on PATH.
    QTemporaryDir other;
    CHECK(!fakeProgram(QDir(other.path()), QStringLiteral("corvus-matrix")).isEmpty());
    const QByteArray oldPath = qgetenv("PATH");
    qputenv("PATH", other.path().toUtf8());
    QFile::remove(matrix);
    CHECK(Backends::resolve(Kind::Matrix).isEmpty());
    qputenv("PATH", oldPath);
    CHECK(Backends::storedPath(Kind::Matrix) == matrix);

    // Which backend is connected right now.
    CHECK(Backends::active() == Kind::Signal);
    Backends::setActive(Kind::Matrix);
    CHECK(Backends::active() == Kind::Matrix);
    Backends::setActive(Kind::Signal);
    CHECK(Backends::active() == Kind::Signal);

    // The account of each backend has its own key.
    CHECK(Backends::accountKey(Kind::Signal) != Backends::accountKey(Kind::Matrix));

    // The version line says which backend answered.
    Kind kind = Kind::Matrix;
    CHECK(Backends::kindOfVersionLine(QStringLiteral("corvus-cli 1.9.0 (4d76022) compatible with signal-cli 0.14.9"), &kind));
    CHECK(kind == Kind::Signal);
    CHECK(Backends::kindOfVersionLine(QStringLiteral("corvus-matrix 0.1.0"), &kind));
    CHECK(kind == Kind::Matrix);
    CHECK(Backends::kindOfVersionLine(QStringLiteral("corvus-matrix 0.1.0 (abc1234)\n"), &kind));
    CHECK(kind == Kind::Matrix);
    CHECK(Backends::kindOfVersionLine(QStringLiteral("corvus-irc 0.1.0"), &kind));
    CHECK(kind == Kind::Irc);
    CHECK(Backends::kindOfVersionLine(QStringLiteral("corvus-xmpp 0.1.0"), &kind));
    CHECK(kind == Kind::Xmpp);
    CHECK(Backends::kindOfVersionLine(QStringLiteral("corvus-gram 0.1.0"), &kind));
    CHECK(kind == Kind::Telegram);
    // Anything else is not a backend, so Corvus can refuse it.
    CHECK(!Backends::kindOfVersionLine(QStringLiteral("signal-cli 0.14.9"), &kind));
    CHECK(!Backends::kindOfVersionLine(QString(), &kind));
    CHECK(!Backends::kindOfVersionLine(QStringLiteral("corvus-cli"), &kind));

    // A chat key says which backend owns the chat, so the list can hide the chats
    // of a turned off backend and leave the other ones alone.
    CHECK(Backends::kindOfConversation(QStringLiteral("@alice:example.org")) == Kind::Matrix);
    CHECK(Backends::kindOfConversation(QStringLiteral("@me:matrix.org")) == Kind::Matrix);
    CHECK(Backends::kindOfConversation(QStringLiteral("g:!room:example.org")) == Kind::Matrix);
    CHECK(Backends::kindOfConversation(QStringLiteral("+4915112345678")) == Kind::Signal);
    CHECK(Backends::kindOfConversation(QStringLiteral("5f1c3a9e-1111-2222-3333-444455556666")) == Kind::Signal);
    // A Signal group id is base64: no "!" after "g:", so it stays Signal.
    CHECK(Backends::kindOfConversation(QStringLiteral("g:AbCdEf0123456789")) == Kind::Signal);
    CHECK(Backends::kindOfConversation(QStringLiteral("irc:bob")) == Kind::Irc);
    CHECK(Backends::kindOfConversation(QStringLiteral("g:#corvus")) == Kind::Irc);
    CHECK(Backends::kindOfConversation(QStringLiteral("g:&local")) == Kind::Irc);
    CHECK(Backends::kindOfConversation(QStringLiteral("g:!room:example.org")) == Kind::Matrix);
    CHECK(Backends::kindOfConversation(QStringLiteral("xmpp:bob@example.org")) == Kind::Xmpp);
    CHECK(Backends::kindOfConversation(QStringLiteral("g:room@conference.example.org")) == Kind::Xmpp);
    CHECK(Backends::kindOfConversation(QStringLiteral("xmpp:alice@example.org|g:room@conference.example.org")) == Kind::Xmpp);
    CHECK(Backends::kindOfConversation(QStringLiteral("tg:123456")) == Kind::Telegram);
    CHECK(Backends::kindOfConversation(QStringLiteral("g:tg:-100123")) == Kind::Telegram);

    if (g_failed == 0)
        std::printf("backends_test: ok\n");
    else
        std::printf("backends_test: %d failure(s)\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
