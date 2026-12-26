#include "AppIcon.h"
#include "AppFonts.h"
#include "HistoryKeychain.h"
#include "MainWindow.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>
#include <cerrno>
#include <cstdio>
#include <cstring>

#if defined(Q_OS_UNIX)
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

// Brings the running window to the front (also out of the tray). A modal dialog that is open,
// e.g. the passphrase prompt, gets the focus instead of the blocked main window.
static void bringToFront(MainWindow &w)
{
    if (QWidget *modal = QApplication::activeModalWidget()) {
        modal->raise();
        modal->activateWindow();
        return;
    }
    w.showAndActivate();
}

int main(int argc, char *argv[])
{
    if (argc == 2 && std::strcmp(argv[1], "--version") == 0) {
        std::printf("Corvus %s\n", APP_VERSION);
        return 0;
    }
    // Helpers must not inherit credentials from the launching shell.
    qunsetenv("CORVUS_CLI_SECRET");
    qunsetenv("CORVUS_CLI_SECRET_PREVIOUS");
#if defined(Q_OS_LINUX)
    if (argc >= 2 && std::strcmp(argv[1], "--keychain-helper") == 0)
        return HistoryKeychain::runHelper(argc, argv);
#endif

#if defined(Q_OS_UNIX)
    // New settings, history and temp files belong to the user only.
    ::umask(0077);
#endif

    QApplication app(argc, argv);
    AppFonts::registerBundledEmojiFont();
    QApplication::setOrganizationName(QStringLiteral("corvus"));
    QApplication::setApplicationName(QStringLiteral("corvus"));

#if defined(Q_OS_UNIX)
    // The settings file holds account identifiers and the app-lock hashes; keep
    // it and its folder private to the user.
    {
        QSettings settings;
        settings.sync();
        const QString settingsPath = settings.fileName();
        if (!settingsPath.isEmpty()) {
            QFile::setPermissions(settingsPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            QFile::setPermissions(QFileInfo(settingsPath).absolutePath(),
                                  QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        }
    }
#endif

    // Registering an application ID with the desktop portal only works when a matching
    // .desktop file is installed. Without one (e.g. running from the build directory) it
    // just produces "Could not register app ID" warnings, so only announce it if it exists.
    // In a Flatpak the desktop file (and the Wayland app ID) is named after the Flatpak app ID.
    const QString desktopId = qEnvironmentVariableIsEmpty("FLATPAK_ID")
        ? QStringLiteral("corvus")
        : qEnvironmentVariable("FLATPAK_ID");
    if (!QStandardPaths::locate(QStandardPaths::ApplicationsLocation, desktopId + QStringLiteral(".desktop")).isEmpty())
        QGuiApplication::setDesktopFileName(desktopId);

    QApplication::setWindowIcon(AppIcon::app());

    // Only one instance may use the chat history: two processes appending to history.corvus (or
    // compacting it) at the same time would corrupt it. The lock lives next to the file, so
    // different data directories (XDG_DATA_HOME) can run side by side.
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);
#if defined(Q_OS_UNIX)
    QFile::setPermissions(dataDir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
#endif
    const QString lockPath = dataDir + QStringLiteral("/history.lock");
    QLockFile lock(lockPath);
    lock.setStaleLockTime(0); // never "stale" by age (home on a network share); a dead owner is still detected
    const QString serverName = QStringLiteral("corvus-")
        + QString::fromLatin1(QCryptographicHash::hash(lockPath.toUtf8(), QCryptographicHash::Sha1).toHex().left(16));

    // QLockFile stores a PID and process name. Those values are unreliable in
    // Flatpak because each launch gets a new PID namespace; after a crash or
    // reboot, a reused PID can make an old lock file look live.
    //
    // Use flock() as the sole source of truth inside Flatpak. The kernel
    // releases it automatically when the owning process exits, even after
    // SIGKILL or a reboot. In particular, do not consult QLockFile there:
    // its persistent PID metadata is exactly what can become misleading.
    // Outside Flatpak, keep QLockFile's existing stale-lock handling.
    bool inFlatpak = false;
    bool instanceRunning = false;
    int kernelLockFd = -1;
    int kernelLockError = 0;
#if defined(Q_OS_UNIX)
    inFlatpak = !qEnvironmentVariableIsEmpty("FLATPAK_ID");
    if (inFlatpak) {
        const QByteArray flockPath = QFile::encodeName(lockPath + QStringLiteral(".flock"));
        kernelLockFd = ::open(flockPath.constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0666);
        if (kernelLockFd < 0) {
            kernelLockError = errno;
        } else if (flock(kernelLockFd, LOCK_EX | LOCK_NB) != 0) {
            kernelLockError = errno;
            instanceRunning = kernelLockError == EWOULDBLOCK || kernelLockError == EAGAIN;
            ::close(kernelLockFd);
            kernelLockFd = -1;
            if (instanceRunning)
                kernelLockError = 0;
        }
    }
#endif

    // Keep kernelLockFd open for the application's lifetime. Closing it would
    // release the Flatpak instance lock.
    const bool lockAcquired = inFlatpak ? kernelLockFd >= 0 : lock.tryLock(0);

    if (!lockAcquired) {
        if (instanceRunning || (!inFlatpak && lock.error() == QLockFile::LockFailedError)) {
            // Another instance owns the history: ask it to show itself, then leave.
            QLocalSocket socket;
            socket.connectToServer(serverName);
            if (socket.waitForConnected(2000)) {
                socket.disconnectFromServer();
                std::fprintf(stderr, "Corvus is already running, bringing it to the front.\n");
                return 0;
            }
            if (inFlatpak) {
                QMessageBox::warning(nullptr, QObject::tr("Corvus"),
                                     QObject::tr("Corvus is already running, but it does not respond.\n\n"
                                                 "Close the other instance first. Two instances would damage the chat history."));
            } else {
                qint64 pid = 0;
                QString host, appName;
                lock.getLockInfo(&pid, &host, &appName);
                QMessageBox::warning(nullptr, QObject::tr("Corvus"),
                                     QObject::tr("Corvus is already running (process %1), but it does not respond.\n\n"
                                                 "Close the other instance first. Two instances would damage the chat history.")
                                         .arg(pid));
            }
        } else if (inFlatpak) {
            const QString reason = kernelLockError
                ? QString::fromLocal8Bit(std::strerror(kernelLockError))
                : QObject::tr("unknown error");
            std::fprintf(stderr, "Corvus: cannot acquire Flatpak instance lock: %s\n",
                         reason.toLocal8Bit().constData());
            QMessageBox::critical(nullptr, QObject::tr("Corvus"),
                                  QObject::tr("Cannot lock the chat history (%1).\nCheck the permissions of the folder:\n%2")
                                      .arg(reason, dataDir));
        } else {
            QMessageBox::critical(nullptr, QObject::tr("Corvus"),
                                  QObject::tr("Cannot lock the chat history (%1).\nCheck the permissions of the folder:\n%2")
                                      .arg(lockPath, dataDir));
        }
        return 1;
    }

    MainWindow w;

    // Later start attempts connect here; that is the signal to show the window.
    QLocalServer::removeServer(serverName); // leftover socket of a crashed run
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    QObject::connect(&server, &QLocalServer::newConnection, &w, [&server, &w] {
        while (QLocalSocket *client = server.nextPendingConnection()) {
            client->disconnectFromServer();
            client->deleteLater();
        }
        bringToFront(w);
    });
    if (!server.listen(serverName))
        std::fprintf(stderr, "Corvus: cannot listen for further start attempts: %s\n",
                     server.errorString().toLocal8Bit().constData());

    w.showAtStartup();
    return app.exec();
}
