#include "Accounts.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSettings>
#include <QStandardPaths>

#include "corvus_core.h"

namespace Accounts {
namespace {

corvus::core::AccountsCore *core()
{
    static auto *instance = new corvus::core::AccountsCore;
    return instance;
}

const QString kRegistryKey = QStringLiteral("accounts/registry");

QByteArray toJson(const QList<Entry> &entries)
{
    QJsonArray array;
    for (const Entry &e : entries) {
        array.append(QJsonObject{{QStringLiteral("key"), e.key},
                                 {QStringLiteral("backend"), e.backend},
                                 {QStringLiteral("accountId"), e.accountId},
                                 {QStringLiteral("enabled"), e.enabled}});
    }
    return QJsonDocument(array).toJson(QJsonDocument::Compact);
}

QList<Entry> parse(const QByteArray &json)
{
    QList<Entry> out;
    const QJsonArray array = QJsonDocument::fromJson(json).array();
    for (const QJsonValue &v : array) {
        const QJsonObject o = v.toObject();
        Entry e;
        e.key = o.value(QStringLiteral("key")).toString();
        e.backend = o.value(QStringLiteral("backend")).toString();
        e.accountId = o.value(QStringLiteral("accountId")).toString();
        e.enabled = o.value(QStringLiteral("enabled")).toBool(true);
        if (!e.key.isEmpty() && !e.accountId.isEmpty()) out.append(e);
    }
    return out;
}

QString registryJson()
{
    QSettings settings;
    if (!settings.contains(kRegistryKey)) {
        // One-time migration of the old single-account settings.
        QList<Entry> entries;
        const QString signal = settings.value(QStringLiteral("backend/signal/account")).toString().isEmpty()
                                   ? settings.value(QStringLiteral("account")).toString()
                                   : settings.value(QStringLiteral("backend/signal/account")).toString();
        const QString matrix = settings.value(QStringLiteral("backend/matrix/account")).toString();
        if (!signal.isEmpty()) {
            Entry e{accountKey(QStringLiteral("signal"), signal), QStringLiteral("signal"), signal, true};
            entries.append(e);
        }
        if (!matrix.isEmpty()) {
            Entry e{accountKey(QStringLiteral("matrix"), matrix), QStringLiteral("matrix"), matrix, true};
            entries.append(e);
        }
        QByteArray json = toJson(entries);
        // Normalize through the core so the stored format is the core's format.
        QByteArray normalized = QByteArrayLiteral("[]");
        for (Entry &e : entries) normalized = core()->registry_add(normalized, e.backend, e.accountId, e.enabled);
        settings.setValue(kRegistryKey, QString::fromUtf8(normalized));
        settings.sync();
        if (settings.status() == QSettings::NoError && !QFileInfo::exists(legacyHistoryPath())) clearLegacySettings();
        return QString::fromUtf8(normalized);
    }
    return settings.value(kRegistryKey).toString();
}

void storeRegistry(const QByteArray &json)
{
    QSettings settings;
    settings.setValue(kRegistryKey, QString::fromUtf8(json));
    settings.sync();
}

} // namespace

QString accountKey(const QString &backend, const QString &accountId)
{
    return core()->account_key(backend, accountId);
}

QString backendOfAccount(const QString &key)
{
    return core()->backend_of_account(key);
}

bool isAccountKey(const QString &key)
{
    return core()->is_account_key(key);
}

QString chatKey(const QString &accountKeyValue, const QString &localKey)
{
    return core()->chat_key(accountKeyValue, localKey);
}

bool isChatKey(const QString &key)
{
    return core()->is_chat_key(key);
}

QString chatAccountKey(const QString &key)
{
    return core()->chat_account_key(key);
}

QString chatLocalKey(const QString &key)
{
    return core()->chat_local_key(key);
}

bool isGroupKey(const QString &key)
{
    return core()->is_group_key(key);
}

QString backendOfConversation(const QString &key)
{
    return core()->conversation_backend(key);
}

QList<Entry> load()
{
    return parse(registryJson().toUtf8());
}

void save(const QList<Entry> &entries)
{
    storeRegistry(toJson(entries));
}

QString add(const QString &backend, const QString &accountId, bool enabled)
{
    const QByteArray before = registryJson().toUtf8();
    const QByteArray after = core()->registry_add(before, backend, accountId, enabled);
    storeRegistry(after);
    return core()->registry_key(after, backend, accountId);
}

void remove(const QString &key)
{
    const QByteArray before = registryJson().toUtf8();
    storeRegistry(core()->registry_remove(before, key));
}

void setEnabled(const QString &key, bool enabled)
{
    const QByteArray before = registryJson().toUtf8();
    storeRegistry(core()->registry_set_enabled(before, key, enabled));
}

QList<Entry> forBackend(const QString &backend)
{
    QList<Entry> out;
    for (const Entry &e : load())
        if (e.backend == backend) out.append(e);
    return out;
}

QString find(const QString &key)
{
    for (const Entry &e : load())
        if (e.key == key) return e.key;
    return QString();
}

QString historyDir()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
#if defined(Q_OS_UNIX)
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
#endif
    return dir;
}

QString historyFileName(const QString &accountKeyValue)
{
    return core()->history_file_name(accountKeyValue);
}

QString historyPathFor(const QString &accountKeyValue)
{
    return historyDir() + QLatin1Char('/') + historyFileName(accountKeyValue);
}

QString legacyHistoryPath()
{
    return historyDir() + QStringLiteral("/history.corvus");
}

QStringList historyPaths()
{
    QStringList out;
    const QDir dir(historyDir());
    for (const QString &name : dir.entryList(QStringList{QStringLiteral("history-*.corvus")}, QDir::Files, QDir::Name))
        out << dir.absoluteFilePath(name);
    if (QFileInfo::exists(legacyHistoryPath())) out << legacyHistoryPath();
    return out;
}

bool hasAnyHistoryFile()
{
    return !historyPaths().isEmpty();
}

QJsonObject qualifyRecord(const QJsonObject &record, const QString &accountKeyValue)
{
    const QByteArray answer =
        core()->qualify_record(QJsonDocument(record).toJson(QJsonDocument::Compact), accountKeyValue);
    return QJsonDocument::fromJson(answer).object();
}

QJsonObject localizeRecord(const QJsonObject &record, const QString &accountKeyValue)
{
    const QByteArray answer =
        core()->localize_record(QJsonDocument(record).toJson(QJsonDocument::Compact), accountKeyValue);
    return QJsonDocument::fromJson(answer).object();
}

QByteArray legacyRoutes(const QByteArray &chats)
{
    QSettings settings;
    QJsonObject remembered;
    const auto entries = load();
    for (const Entry &entry : entries) {
        QString id = settings.value(QStringLiteral("backend/") + entry.backend + QStringLiteral("/account")).toString();
        if (id.isEmpty() && entry.backend == QLatin1String("signal"))
            id = settings.value(QStringLiteral("account")).toString();
        if (!id.isEmpty()) remembered.insert(entry.backend, id);
    }
    return core()->legacy_routes(toJson(entries), QJsonDocument(remembered).toJson(QJsonDocument::Compact), chats);
}

void clearLegacySettings()
{
    QSettings settings;
    settings.remove(QStringLiteral("account"));
    settings.remove(QStringLiteral("backend/signal/account"));
    settings.remove(QStringLiteral("backend/matrix/account"));
}

} // namespace Accounts
