#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

// Accounts of all messenger backends.
//
// The rules (opaque keys, composite conversation keys, record qualification,
// the account registry) live in Rust (`crates/corvus-core/src/domain/accounts.rs`).
// This facade keeps the Qt-side plumbing: QSettings storage, migration of the
// old single-account settings and the history file paths.
namespace Accounts {

struct Entry {
    QString key;       // opaque: <backend>:<16 hex>
    QString backend;   // "signal" | "matrix"
    QString accountId; // phone number / Matrix user id
    bool enabled = true;
};

QList<Entry> load();
void save(const QList<Entry> &entries);

// Adds an account to the registry (or returns the existing key) and saves it.
QString add(const QString &backend, const QString &accountId, bool enabled = true);
void remove(const QString &key);
void setEnabled(const QString &key, bool enabled);

QList<Entry> forBackend(const QString &backend);
QString find(const QString &key); // key for an existing entry, empty otherwise

QString accountKey(const QString &backend, const QString &accountId);
QString backendOfAccount(const QString &accountKey);
bool isAccountKey(const QString &accountKey);

QString chatKey(const QString &accountKey, const QString &localKey);
bool isChatKey(const QString &key);
QString chatAccountKey(const QString &key);
QString chatLocalKey(const QString &key);
bool isGroupKey(const QString &key);
QString backendOfConversation(const QString &key);

QString historyDir();
QString historyPathFor(const QString &accountKey);
QString legacyHistoryPath();
QString historyFileName(const QString &accountKey);
QStringList historyPaths(); // legacy file (if present) and all history-*.corvus
bool hasAnyHistoryFile();

QJsonObject qualifyRecord(const QJsonObject &record, const QString &accountKey);
QJsonObject localizeRecord(const QJsonObject &record, const QString &accountKey);

// Removes the old flat account settings after migration.
void clearLegacySettings();
QByteArray legacyRoutes(const QByteArray &chats);

} // namespace Accounts
