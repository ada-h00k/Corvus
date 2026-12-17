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
    return kind == Kind::Signal ? QStringLiteral("executable") : QStringLiteral("backend/matrix/path");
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
    return {Kind::Signal, Kind::Matrix};
}

QString id(Kind kind)
{
    return kind == Kind::Signal ? QStringLiteral("signal") : QStringLiteral("matrix");
}

QString name(Kind kind)
{
    return kind == Kind::Signal ? QStringLiteral("Signal") : QStringLiteral("Matrix");
}

QString program(Kind kind)
{
    return kind == Kind::Signal ? QStringLiteral("corvus-cli") : QStringLiteral("corvus-matrix");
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
    if (!stored.isEmpty() && QFileInfo(stored).isExecutable())
        return stored;
    // No choice, or the chosen file is gone: look on PATH. For Signal this is
    // the same lookup the first start always did, including the bundled build.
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
    return s.value(QStringLiteral("backend/active")).toString() == QStringLiteral("matrix") ? Kind::Matrix
                                                                                            : Kind::Signal;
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
    // Composite keys carry their account and therefore their backend.
    if (Accounts::isChatKey(key))
        return Accounts::backendOfConversation(key) == QLatin1String("matrix") ? Kind::Matrix : Kind::Signal;
    // A Matrix group: "g:" and a room id, which starts with "!". Signal group ids
    // are base64, so they never start with "!".
    if (key.startsWith(QLatin1String("g:!"))) return Kind::Matrix;
    // A Matrix direct chat: the peer's user id, "@name:server".
    if (key.startsWith(QLatin1Char('@')) && key.contains(QLatin1Char(':'))) return Kind::Matrix;
    return Kind::Signal;
}

bool kindOfVersionLine(const QString &line, Kind *kind)
{
    static const QRegularExpression re(QStringLiteral(R"(^\s*(corvus-cli|corvus-matrix)\s+\S)"));
    const QRegularExpressionMatch m = re.match(line);
    if (!m.hasMatch())
        return false;
    if (kind)
        *kind = m.captured(1) == QLatin1String("corvus-matrix") ? Kind::Matrix : Kind::Signal;
    return true;
}

} // namespace Backends
