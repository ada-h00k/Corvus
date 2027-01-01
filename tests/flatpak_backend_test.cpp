// Run in /app/bin with the packaged backends. Never open a real account.
#include "Backends.h"
#include "MainWindow.h"

#include <QAction>
#include <QApplication>
#include <QMenu>
#include <QSettings>
#include <QTemporaryDir>
#include <cstdio>

int main(int argc, char **argv)
{
    QTemporaryDir profile;
    if (!profile.isValid()) return 1;
    qputenv("HOME", profile.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", profile.filePath("config").toUtf8());
    qputenv("XDG_DATA_HOME", profile.filePath("data").toUtf8());
    qputenv("XDG_CACHE_HOME", profile.filePath("cache").toUtf8());
    qputenv("CORVUS_TEST_PROFILE", "1");
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("CorvusFlatpakTest"));
    app.setApplicationName(QStringLiteral("CorvusFlatpakTest"));
    using Kind = Backends::Kind;
    const QString cli = QStringLiteral("/app/bin/corvus-cli");
    QSettings settings;
    for (const auto kind : Backends::all()) {
        const QString name = Backends::program(kind);
        const QString bundled = QStringLiteral("/app/bin/") + name;
        if (Backends::resolve(kind) != bundled) return 2;
        Backends::setPath(kind, QStringLiteral("/missing/host/bin/") + name);
        if (Backends::resolve(kind) != bundled) return 3;
    }

    // Older releases stored the Signal selection in this key.
    for (const QString &old : {QStringLiteral("corvus-cli"), QStringLiteral("/tmp/.mount_corvus123456/usr/bin/corvus-cli"),
                               QStringLiteral("/missing/custom-cli")}) {
        settings.setValue(QStringLiteral("executable"), old);
        if (Backends::resolve(Kind::Signal) != cli || Backends::storedPath(Kind::Signal) != old) return 4;
    }
    // A valid explicit choice is preserved. No program is launched here.
    settings.setValue(QStringLiteral("executable"), app.applicationFilePath());
    if (Backends::resolve(Kind::Signal) != app.applicationFilePath()) return 5;

    // Construct the real menu synchronously, before the queued first-run dialogs.
    settings.setValue(QStringLiteral("executable"), QStringLiteral("corvus-cli"));
    MainWindow window;
    for (const auto kind : Backends::all()) {
        const QString id = Backends::id(kind);
        auto *menu = window.findChild<QMenu *>(QStringLiteral("accountsMenu-") + id);
        if (!menu || !menu->isEnabled()) return 6;
        auto *add = menu->findChild<QAction *>(QStringLiteral("addAccount-") + id);
        if (!add || !add->isEnabled()) return 7;
    }
    std::puts("Flatpak backend check passed: all five backend menus and Add account entries");
    return 0;
}
