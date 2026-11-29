#include "AppIcon.h"
#include "MainWindow.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFontDatabase>
#include <QIcon>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QMessageBox>
#include <QPalette>
#include <QStandardPaths>
#include <QStyleHints>
#include <QStringList>
#include <cerrno>
#include <cstdio>
#include <cstring>

#if defined(Q_OS_UNIX)
#include <fcntl.h>
#include <sys/file.h>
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
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("corvus"));
    QApplication::setApplicationName(QStringLiteral("corvus"));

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

    // The AppImage uses the icon theme of the system, which does not necessarily have every
    // icon Corvus asks for (the Flatpak brings the Breeze icons with its runtime). Breeze is
    // bundled in the AppImage and serves as the fallback for icons the system theme lacks.
    if (!qEnvironmentVariableIsEmpty("APPDIR")) {
        // Most of Corvus' icons are emoji and symbol characters (🎤 😊 ✕ ▶ ...). The AppImage
        // brings an emoji font and DejaVu Sans and registers them with Qt in addition to the
        // fonts of the system, independent of the host's fontconfig setup.
        QDirIterator fonts(QDir(qEnvironmentVariable("APPDIR")).filePath(QStringLiteral("usr/share/fonts")),
                           {QStringLiteral("*.ttf"), QStringLiteral("*.otf")}, QDir::Files,
                           QDirIterator::Subdirectories);
        while (fonts.hasNext())
            QFontDatabase::addApplicationFont(fonts.next());

        const auto updateFallbackIcons = [] {
            const bool dark = QGuiApplication::palette().color(QPalette::WindowText).lightness() > 128;
            QIcon::setFallbackThemeName(dark ? QStringLiteral("breeze-dark") : QStringLiteral("breeze"));
        };
        updateFallbackIcons();
        QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, &app, updateFallbackIcons);
    }

    // Only one instance may use the chat history: two processes appending to history.corvus (or
    // compacting it) at the same time would corrupt it. The lock lives next to the file, so
    // different data directories (XDG_DATA_HOME) can run side by side.
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);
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
