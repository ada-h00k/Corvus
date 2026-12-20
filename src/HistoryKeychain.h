#pragma once

#include <QString>
#include <QStringList>

#include <functional>

namespace HistoryKeychain
{
struct LoadResult
{
    bool found = false;
    bool gotSecret = false;
    bool entryMissing = false;
    QString secret;
    QString backend;
    QString error;
};

bool isAvailable();
LoadResult load(const std::function<bool(const QString &secret)> &accept = {});
bool save(const QString &secret, QString &error);
bool clear(QString &error);
QString generateSecret();

#if defined(Q_OS_LINUX)
QStringList backendCandidates();
int runHelper(int argc, char **argv);
#endif
}
