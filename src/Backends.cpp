#include "Backends.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>

#include "SignalCli.h"
#include "Accounts.h"

namespace Backends {

namespace {

// The settings keys. The Signal program path stays in "executable": every
// earlier version of Corvus wrote it there, and a chosen program must keep
// working after the update.
QString pathKey(Kind kind)
{
    return kind == Kind::Signal ? QStringLiteral("executable")
                                : QStringLiteral("backend/") + id(kind) + QStringLiteral("/path");
}

QString storedPathKey(Kind kind)
{
    return QStringLiteral("backend/") + id(kind) + QStringLiteral("/path");
}

QString enabledKey(Kind kind)
{
    return QStringLiteral("backend/") + id(kind) + QStringLiteral("/enabled");
}

// A backend on PATH. The Windows setup ships each program in <app>/<program>/,
// so that directory is looked at as well.
QString findOnPath(const QString &program)
{
    // Bundled next to the app executable (macOS app bundle, AppImage, Flatpak).
    const QString bundled = QCoreApplication::applicationDirPath() + QLatin1Char('/') + program;
    if (QFileInfo(bundled).isFile() && QFileInfo(bundled).isExecutable())
        return bundled;
    QStringList dirs;
    dirs << QCoreApplication::applicationDirPath() + QLatin1Char('/') + program;
    QString found = QStandardPaths::findExecutable(program, dirs);
    if (!found.isEmpty())
        return found;
    found = QStandardPaths::findExecutable(program);
    if (!found.isEmpty())
        return found;
    const QStringList extra = {
        QStringLiteral("/usr/local/bin"),
        QStringLiteral("/opt/homebrew/bin"),
        QDir::homePath() + QStringLiteral("/.local/bin"),
        QDir::homePath() + QStringLiteral("/bin"),
    };
    return QStandardPaths::findExecutable(program, extra);
}

} // namespace

QList<Kind> all()
{
    return {Kind::Signal, Kind::Matrix, Kind::Irc, Kind::Xmpp, Kind::Telegram};
}

bool fromId(const QString &id, Kind *kind)
{
    Kind found;
    if (id == QLatin1String("signal"))
        found = Kind::Signal;
    else if (id == QLatin1String("matrix"))
        found = Kind::Matrix;
    else if (id == QLatin1String("irc"))
        found = Kind::Irc;
    else if (id == QLatin1String("xmpp"))
        found = Kind::Xmpp;
    else if (id == QLatin1String("telegram"))
        found = Kind::Telegram;
    else
        return false;
    if (kind)
        *kind = found;
    return true;
}

QString id(Kind kind)
{
    switch (kind) {
    case Kind::Signal: return QStringLiteral("signal");
    case Kind::Matrix: return QStringLiteral("matrix");
    case Kind::Irc: return QStringLiteral("irc");
    case Kind::Xmpp: return QStringLiteral("xmpp");
    case Kind::Telegram: return QStringLiteral("telegram");
    }
    return QStringLiteral("signal");
}

QString name(Kind kind)
{
    switch (kind) {
    case Kind::Signal: return QStringLiteral("Signal");
    case Kind::Matrix: return QStringLiteral("Matrix");
    case Kind::Irc: return QStringLiteral("IRC");
    case Kind::Xmpp: return QStringLiteral("XMPP");
    case Kind::Telegram: return QStringLiteral("Telegram");
    }
    return QStringLiteral("Signal");
}

QString program(Kind kind)
{
    switch (kind) {
    case Kind::Signal: return QStringLiteral("corvus-cli");
    case Kind::Matrix: return QStringLiteral("corvus-matrix");
    case Kind::Irc: return QStringLiteral("corvus-irc");
    case Kind::Xmpp: return QStringLiteral("corvus-xmpp");
    case Kind::Telegram: return QStringLiteral("corvus-gram");
    }
    return QStringLiteral("corvus-cli");
}

QString storedPath(Kind kind)
{
    QSettings s;
    const QString chosen = s.value(pathKey(kind)).toString();
    if (!chosen.isEmpty())
        return chosen;
    // Older versions kept only "executable"; that is the Signal program.
    return kind == Kind::Signal ? QString() : s.value(storedPathKey(kind)).toString();
}

void setPath(Kind kind, const QString &path)
{
    QSettings s;
    s.setValue(pathKey(kind), path);
    s.setValue(storedPathKey(kind), path);
}

QString resolve(Kind kind)
{
    const QString stored = storedPath(kind);
    const QFileInfo chosen(stored);
    const bool usable = !stored.isEmpty() && chosen.isAbsolute() && chosen.isFile() && chosen.isExecutable();
#ifdef Q_OS_LINUX
    const QString name = program(kind);
    const QDir bin(QCoreApplication::applicationDirPath());
    // The classic Flatpak bundle installs to /app/bin; the FlatPark wrapper starts
    // the same bundle from /app/extra/corvus/bin. Both are the Corvus Flatpak, so
    // a stale saved path must resolve to the packaged program next to the app.
    const bool flatpak = qEnvironmentVariable("FLATPAK_ID") == QLatin1String("io.github.ada_h00k.Corvus");
    // Older versions saved relative names, host paths, other bundle layouts and
    // temporary mounts. In the Flatpak, only the packaged executable can replace a
    // stale choice.
    if ((flatpak && !usable) || (!stored.isEmpty() && SignalCli::isAppImageBackend(stored, name))) {
        if (!flatpak) {
            const QString root = qEnvironmentVariable("APPDIR");
            if (root.isEmpty() || QDir(root + QStringLiteral("/usr/bin")).canonicalPath() != bin.canonicalPath())
                return {};
        }
        const QFileInfo bundled(bin.filePath(name));
        if (bundled.isSymLink() || !bundled.isFile() || !bundled.isExecutable()) return {};
        return bundled.absoluteFilePath();
    }
#endif
    // A missing user-selected program must not silently redirect secrets to PATH.
    if (!stored.isEmpty()) return usable ? stored : QString();
    if (kind == Kind::Signal)
        return SignalCli::autodetect();
    return findOnPath(program(kind));
}

bool enabled(Kind kind)
{
    // Both are on unless the user turned one off: a backend that is not
    // installed does not appear anywhere anyway, so an install decides.
    QSettings s;
    return s.value(enabledKey(kind), true).toBool();
}

void setEnabled(Kind kind, bool on)
{
    QSettings s;
    s.setValue(enabledKey(kind), on);
}

Kind active()
{
    QSettings s;
    Kind kind = Kind::Signal;
    fromId(s.value(QStringLiteral("backend/active")).toString(), &kind);
    return kind;
}

void setActive(Kind kind)
{
    QSettings s;
    s.setValue(QStringLiteral("backend/active"), id(kind));
}

QString accountKey(Kind kind)
{
    return QStringLiteral("backend/") + id(kind) + QStringLiteral("/account");
}

QString removedAccountsKey(Kind kind)
{
    return QStringLiteral("backend/") + id(kind) + QStringLiteral("/removedAccounts");
}

Kind kindOfConversation(const QString &key)
{
    Kind kind;
    // Composite keys carry their account and therefore their backend.
    if (Accounts::isChatKey(key) && fromId(Accounts::backendOfConversation(key), &kind))
        return kind;
    // A Matrix group: "g:" and a room id, which starts with "!". Signal group ids
    // are base64, so they never start with "!". IRC channels start with "#" or "&".
    if (key.startsWith(QLatin1String("g:!"))) return Kind::Matrix;
    if (key.startsWith(QLatin1String("g:#")) || key.startsWith(QLatin1String("g:&"))) return Kind::Irc;
    // A Matrix direct chat: the peer's user id, "@name:server". An IRC direct
    // chat is keyed as "irc:" and a nick.
    if (key.startsWith(QLatin1Char('@')) && key.contains(QLatin1Char(':'))) return Kind::Matrix;
    if (key.startsWith(QLatin1String("irc:"))) return Kind::Irc;
    // A Telegram direct chat is `tg:` and a user id; a group is `g:tg:` and a
    // dialog id. Check before the XMPP room rule.
    if (key.startsWith(QLatin1String("tg:")) || key.startsWith(QLatin1String("g:tg:"))) return Kind::Telegram;
    // An XMPP room is `g:` and a room JID; a direct chat is `xmpp:` and a bare JID.
    if (key.startsWith(QLatin1String("g:")) && key.mid(2).contains(QLatin1Char('@'))) return Kind::Xmpp;
    if (key.startsWith(QLatin1String("xmpp:"))) return Kind::Xmpp;
    return Kind::Signal;
}

bool kindOfVersionLine(const QString &line, Kind *kind)
{
    static const QRegularExpression re(QStringLiteral(R"(^\s*(corvus-cli|corvus-matrix|corvus-irc|corvus-xmpp|corvus-gram)\s+\S)"));
    const QRegularExpressionMatch m = re.match(line);
    if (!m.hasMatch())
        return false;
    if (kind) {
        const QString captured = m.captured(1);
        if (captured == QLatin1String("corvus-matrix"))
            *kind = Kind::Matrix;
        else if (captured == QLatin1String("corvus-irc"))
            *kind = Kind::Irc;
        else if (captured == QLatin1String("corvus-xmpp"))
            *kind = Kind::Xmpp;
        else if (captured == QLatin1String("corvus-gram"))
            *kind = Kind::Telegram;
        else
            *kind = Kind::Signal;
    }
    return true;
}

} // namespace Backends
