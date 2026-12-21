#include "AppLockSettings.h"

#include <QCryptographicHash>
#include <QPasswordDigestor>
#include <QRandomGenerator>
#include <QSettings>

namespace
{
const char *kGroup = "appLock";
// Current OWASP recommendation for PBKDF2-HMAC-SHA256. Older builds used
// 210000 iterations and stored a bare hex hash; those hashes stay readable.
constexpr int kIterations = 600000;
constexpr int kLegacyIterations = 210000;
constexpr int kMaxIterations = 5000000;
constexpr int kKeyBytes = 32;
const QLatin1String kHashPrefix("pbkdf2-sha256$");

QString randomSalt()
{
    quint32 words[4];
    for (quint32 &word : words) word = QRandomGenerator::system()->generate();
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(words), sizeof words).toHex());
}

QByteArray derive(const QString &password, const QByteArray &salt, int iterations)
{
    return QPasswordDigestor::deriveKeyPbkdf2(QCryptographicHash::Sha256, password.toUtf8(), salt,
                                              iterations, kKeyBytes);
}

QString hashValue(const QString &password, const QByteArray &salt)
{
    const QByteArray hash = derive(password, salt, kIterations);
    return kHashPrefix + QString::number(kIterations) + QLatin1Char('$') + QString::fromLatin1(hash.toHex());
}

// The comparison does not stop at the first differing byte, so the timing says nothing
// about how much of the stored hash matched.
bool sameHash(const QByteArray &a, const QByteArray &b)
{
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (qsizetype i = 0; i < a.size(); ++i)
        diff |= static_cast<unsigned char>(a.at(i)) ^ static_cast<unsigned char>(b.at(i));
    return diff == 0;
}

bool check(const QString &password, const QString &saltHex, const QString &hashHex)
{
    if (password.isEmpty() || saltHex.isEmpty() || hashHex.isEmpty()) return false;
    const QByteArray salt = QByteArray::fromHex(saltHex.toLatin1());
    int iterations = kLegacyIterations;
    QByteArray stored;
    if (hashHex.startsWith(kHashPrefix)) {
        const QStringList parts = hashHex.mid(kHashPrefix.size()).split(QLatin1Char('$'));
        if (parts.size() != 2) return false;
        bool ok = false;
        iterations = parts.at(0).toInt(&ok);
        if (!ok || iterations < kLegacyIterations || iterations > kMaxIterations) return false;
        stored = QByteArray::fromHex(parts.at(1).toLatin1());
    } else {
        stored = QByteArray::fromHex(hashHex.toLatin1());
    }
    if (salt.isEmpty() || stored.isEmpty()) return false;
    return sameHash(derive(password, salt, iterations), stored);
}

} // namespace

void AppLockSettings::setPassword(const QString &password)
{
    passwordSalt = randomSalt();
    passwordHash = hashValue(password, QByteArray::fromHex(passwordSalt.toLatin1()));
}

void AppLockSettings::clearPassword()
{
    passwordSalt.clear();
    passwordHash.clear();
}

void AppLockSettings::setDuressPassword(const QString &password)
{
    if (password.isEmpty()) {
        clearDuressPassword();
        return;
    }
    duressSalt = randomSalt();
    duressHash = hashValue(password, QByteArray::fromHex(duressSalt.toLatin1()));
}

void AppLockSettings::clearDuressPassword()
{
    duressSalt.clear();
    duressHash.clear();
}

bool AppLockSettings::checkPassword(const QString &password) const
{
    return check(password, passwordSalt, passwordHash);
}

bool AppLockSettings::checkDuressPassword(const QString &password) const
{
    return check(password, duressSalt, duressHash);
}

AppLockSettings AppLockSettings::load()
{
    AppLockSettings s;
    QSettings settings;
    settings.beginGroup(QLatin1String(kGroup));
    s.enabled = settings.value(QStringLiteral("enabled"), s.enabled).toBool();
    s.timeoutSeconds = settings.value(QStringLiteral("timeoutSeconds"), s.timeoutSeconds).toInt();
    s.passwordSalt = settings.value(QStringLiteral("passwordSalt")).toString();
    s.passwordHash = settings.value(QStringLiteral("passwordHash")).toString();
    s.duressSalt = settings.value(QStringLiteral("duressSalt")).toString();
    s.duressHash = settings.value(QStringLiteral("duressHash")).toString();
    settings.endGroup();

    // Only the values the settings page offers; a stale or edited value falls back to 1 minute.
    if (s.timeoutSeconds != Never && s.timeoutSeconds != OnMinimize && s.timeoutSeconds != 10 &&
        s.timeoutSeconds != 30 && s.timeoutSeconds != 60 && s.timeoutSeconds != 180 &&
        s.timeoutSeconds != 600)
        s.timeoutSeconds = DefaultTimeoutSeconds;

    // A lock without a password could never be opened; treat it as off.
    if (!s.hasPassword()) s.enabled = false;
    return s;
}

void AppLockSettings::save() const
{
    QSettings settings;
    settings.beginGroup(QLatin1String(kGroup));
    settings.setValue(QStringLiteral("enabled"), enabled && hasPassword());
    settings.setValue(QStringLiteral("timeoutSeconds"), timeoutSeconds);
    settings.setValue(QStringLiteral("passwordSalt"), passwordSalt);
    settings.setValue(QStringLiteral("passwordHash"), passwordHash);
    settings.setValue(QStringLiteral("duressSalt"), duressSalt);
    settings.setValue(QStringLiteral("duressHash"), duressHash);
    settings.endGroup();
}

bool AppLockSettings::operator==(const AppLockSettings &o) const
{
    return enabled == o.enabled && timeoutSeconds == o.timeoutSeconds && passwordSalt == o.passwordSalt &&
           passwordHash == o.passwordHash && duressSalt == o.duressSalt && duressHash == o.duressHash;
}
