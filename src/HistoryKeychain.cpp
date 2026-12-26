#include "HistoryKeychain.h"

#include <qt6keychain/keychain.h>

#include <QEventLoop>
#include <QRandomGenerator>
#include <QSettings>

#if defined(Q_OS_LINUX)
#include <QCoreApplication>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTimer>

#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace
{
const QString kService = qEnvironmentVariableIsSet("CORVUS_TEST_PROFILE")
    ? QStringLiteral("corvus-history-test") : QStringLiteral("corvus-history");
const QString kKey = QStringLiteral("history-encryption-key");

void waitForJob(QKeychain::Job &job)
{
    job.setAutoDelete(false);
    QEventLoop loop;
    QObject::connect(&job, &QKeychain::Job::finished, &loop, &QEventLoop::quit);
    job.start();
    loop.exec();
}

#if defined(Q_OS_LINUX)
struct HelperResult
{
    int exitCode = -1;
    QByteArray out;
    QString err;
};

HelperResult runHelperProcess(const QString &mode, const QString &backend, const QByteArray &input = {})
{
    HelperResult result;
    QProcess proc;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (!backend.isEmpty()) env.insert(QStringLiteral("QTKEYCHAIN_BACKEND"), backend);
    proc.setProcessEnvironment(env);
    proc.setProgram(QCoreApplication::applicationFilePath());
    proc.setArguments({QStringLiteral("--keychain-helper"), mode});

    bool startFailed = false;
    bool timedOut = false;
    QEventLoop loop;
    QObject::connect(&proc, &QProcess::started, &proc, [&]() {
        if (!input.isEmpty()) proc.write(input);
        proc.closeWriteChannel();
    });
    QObject::connect(&proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), &loop, &QEventLoop::quit);
    QObject::connect(&proc, &QProcess::errorOccurred, &loop, [&](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart) {
            startFailed = true;
            loop.quit();
        }
    });
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, [&]() {
        timedOut = true;
        proc.kill();
        loop.quit();
    });

    proc.start();
    timer.start(120000);
    if (!startFailed) loop.exec();
    timer.stop();

    if (startFailed) {
        result.err = proc.errorString();
        return result;
    }
    if (timedOut) {
        if (proc.state() != QProcess::NotRunning) {
            proc.kill();
            proc.waitForFinished(2000);
        }
        result.err = QStringLiteral("The keychain request timed out.");
        return result;
    }

    result.exitCode = proc.exitCode();
    result.out = proc.readAllStandardOutput();
    result.err = QString::fromUtf8(proc.readAllStandardError()).trimmed();
    if (proc.exitStatus() != QProcess::NormalExit) {
        result.exitCode = -1;
        if (result.err.isEmpty()) result.err = QStringLiteral("The keychain helper stopped unexpectedly.");
    }
    return result;
}

QString helperError(const HelperResult &result)
{
    if (!result.err.isEmpty()) return result.err;
    return QStringLiteral("Keychain helper failed (exit code %1).").arg(result.exitCode);
}

bool readFromBackend(const QString &backend, QString &secret, QString &error, bool &entryNotFound)
{
    const HelperResult result = runHelperProcess(QStringLiteral("read"), backend);
    if (result.exitCode == 0) {
        secret = QString::fromUtf8(QByteArray::fromBase64(result.out.trimmed()));
        if (!secret.isEmpty()) return true;
        error = QObject::tr("The stored history key is empty.");
        return false;
    }
    entryNotFound = result.exitCode == 2;
    error = helperError(result);
    return false;
}

bool writeToBackend(const QString &backend, const QString &secret, QString &error)
{
    const HelperResult result = runHelperProcess(QStringLiteral("write"), backend, secret.toUtf8());
    if (result.exitCode == 0) {
        QSettings().setValue(QStringLiteral("historyKeyProviders/") + backend, true);
        return true;
    }
    error = helperError(result);
    return false;
}
#endif
}

bool HistoryKeychain::isAvailable()
{
    return QKeychain::isAvailable();
}

#if defined(Q_OS_LINUX)
QStringList HistoryKeychain::backendCandidates()
{
    const QString override = qEnvironmentVariable("QTKEYCHAIN_BACKEND").trimmed();
    if (!override.isEmpty()) return {override};

    QStringList candidates;
    const bool flatpak = !qEnvironmentVariableIsEmpty("FLATPAK_ID");
    bool kde = false;
    if (!flatpak) {
        const QStringList desktops =
            qEnvironmentVariable("XDG_CURRENT_DESKTOP").toUpper().split(QLatin1Char(':'), Qt::SkipEmptyParts);
        kde = desktops.contains(QStringLiteral("KDE")) || !qEnvironmentVariableIsEmpty("KDE_SESSION_VERSION");
    }
    if (kde) {
        if (qEnvironmentVariable("KDE_SESSION_VERSION") == QLatin1String("5"))
            candidates << QStringLiteral("kwallet5") << QStringLiteral("kwallet6");
        else
            candidates << QStringLiteral("kwallet6") << QStringLiteral("kwallet5");
    }
    candidates << QStringLiteral("libsecret") << QStringLiteral("gnome");
    if (!kde) candidates << QStringLiteral("kwallet6") << QStringLiteral("kwallet5");
    candidates.removeDuplicates();
    return candidates;
}
#endif

HistoryKeychain::LoadResult HistoryKeychain::load(const std::function<bool(const QString &secret)> &accept)
{
    LoadResult result;
#if defined(Q_OS_LINUX)
    const QStringList candidates = backendCandidates();
    QString firstError;
    QString notFoundError;
    for (int i = 0; i < candidates.size(); ++i) {
        QString secret;
        QString error;
        bool entryNotFound = false;
        if (!readFromBackend(candidates.at(i), secret, error, entryNotFound)) {
            if (entryNotFound && notFoundError.isEmpty()) notFoundError = error;
            if (firstError.isEmpty()) firstError = error;
            continue;
        }
        QSettings().setValue(QStringLiteral("historyKeyProviders/") + candidates.at(i), true);
        result.gotSecret = true;
        if (accept && !accept(secret)) continue;

        result.found = true;
        result.secret = secret;
        result.backend = candidates.at(i);

        // The entry may have been written by an older build that picked a different
        // keychain backend. Copy it into the preferred backend so later starts are
        // deterministic. Failure here is harmless; the fallback entry stays intact.
        for (int j = 0; j < i; ++j) {
            QString writeError;
            if (writeToBackend(candidates.at(j), secret, writeError)) break;
        }
        return result;
    }
    result.error = !notFoundError.isEmpty() ? notFoundError : firstError;
    result.entryMissing = !notFoundError.isEmpty();
    return result;
#else
    QKeychain::ReadPasswordJob job(kService);
    job.setKey(kKey);
    job.setInsecureFallback(false);
    waitForJob(job);
    if (job.error() != QKeychain::NoError) {
        result.error = job.errorString();
        result.entryMissing = job.error() == QKeychain::EntryNotFound;
        return result;
    }
    if (job.textData().isEmpty()) {
        result.error = QObject::tr("The stored history key is empty.");
        return result;
    }
    result.gotSecret = true;
    result.secret = job.textData();
    if (accept && !accept(result.secret)) return result;
    result.found = true;
    return result;
#endif
}

bool HistoryKeychain::save(const QString &secret, QString &error)
{
    error.clear();
#if defined(Q_OS_LINUX)
    QString firstError;
    for (const QString &backend : backendCandidates()) {
        QString backendError;
        if (writeToBackend(backend, secret, backendError)) return true;
        if (firstError.isEmpty()) firstError = backendError;
    }
    error = firstError.isEmpty() ? QStringLiteral("Could not store the history key in the keychain.") : firstError;
    return false;
#else
    QKeychain::WritePasswordJob job(kService);
    job.setKey(kKey);
    job.setTextData(secret);
    job.setInsecureFallback(false);
    waitForJob(job);
    if (job.error() == QKeychain::NoError) return true;
    error = job.errorString();
    return false;
#endif
}

bool HistoryKeychain::clear(QString &error)
{
    error.clear();
#if defined(Q_OS_LINUX)
    // The key may exist in more than one backend (an older build copied it).
    // Only report success when every candidate is gone, not just one of them.
    bool allOk = true;
    QString firstError;
    QSettings providers;
    providers.beginGroup(QStringLiteral("historyKeyProviders"));
    QStringList candidates = backendCandidates();
    candidates.append(providers.childKeys());
    candidates.removeDuplicates();
    bool checked = false;
    for (const QString &backend : candidates) {
        const HelperResult result = runHelperProcess(QStringLiteral("clear"), backend);
        if (result.exitCode == 0 || result.exitCode == 2) {
            checked = true;
            providers.remove(backend);
            continue;
        }
        if (result.exitCode == 3 && !providers.contains(backend)) continue;
        allOk = false;
        if (firstError.isEmpty()) firstError = helperError(result);
    }
    if (allOk && checked) return true;
    error = firstError.isEmpty() ? QStringLiteral("Could not remove the history key from the keychain.") : firstError;
    return false;
#else
    QKeychain::DeletePasswordJob job(kService);
    job.setKey(kKey);
    job.setInsecureFallback(false);
    waitForJob(job);
    if (job.error() == QKeychain::NoError || job.error() == QKeychain::EntryNotFound) return true;
    error = job.errorString();
    return false;
#endif
}

QString HistoryKeychain::generateSecret()
{
    QString secret;
    secret.reserve(64);
    QRandomGenerator *random = QRandomGenerator::system();
    for (int i = 0; i < 8; ++i)
        secret += QStringLiteral("%1").arg(random->generate(), 8, 16, QLatin1Char('0'));
    return secret;
}

#if defined(Q_OS_LINUX)
namespace
{
// The helper is an implementation detail of HistoryKeychain: it is only meant to
// be started by Corvus itself with a private stdout pipe. Refuse a direct call
// from a shell or another program.
bool helperInvocationAllowed()
{
    char self[4096];
    const ssize_t selfLen = ::readlink("/proc/self/exe", self, sizeof(self) - 1);
    if (selfLen <= 0) return false;
    char parent[4096];
    const QByteArray parentPath =
        QByteArrayLiteral("/proc/") + QByteArray::number(::getppid()) + QByteArrayLiteral("/exe");
    const ssize_t parentLen = ::readlink(parentPath.constData(), parent, sizeof(parent) - 1);
    if (parentLen <= 0) return false;
    if (QByteArray(self, int(selfLen)) != QByteArray(parent, int(parentLen))) return false;
    struct stat st {};
    return ::fstat(STDOUT_FILENO, &st) == 0 && S_ISFIFO(st.st_mode);
}
} // namespace

int HistoryKeychain::runHelper(int argc, char **argv)
{
    int helperArgc = 1;
    char *helperArgv[] = {argv[0], nullptr};
    QCoreApplication app(helperArgc, helperArgv);

    const QString mode = argc >= 3 ? QString::fromLocal8Bit(argv[2]) : QString();
    auto fail = [](int code, const QString &message) {
        const QByteArray text = message.toUtf8();
        std::fwrite(text.constData(), 1, size_t(text.size()), stderr);
        std::fputc('\n', stderr);
        std::fflush(stderr);
        return code;
    };

    if (!helperInvocationAllowed()) return fail(1, QStringLiteral("The keychain helper can only be called by Corvus."));

    if (mode == QLatin1String("read")) {
        QKeychain::ReadPasswordJob job(kService);
        job.setKey(kKey);
        job.setInsecureFallback(false);
        waitForJob(job);
        if (job.error() != QKeychain::NoError) {
            const int code = job.error() == QKeychain::EntryNotFound         ? 2
                : job.error() == QKeychain::NoBackendAvailable              ? 3
                                                                            : 1;
            return fail(code, job.errorString());
        }
        QByteArray data = job.textData().toUtf8().toBase64();
        std::fwrite(data.constData(), 1, size_t(data.size()), stdout);
        std::fputc('\n', stdout);
        std::fflush(stdout);
        data.fill('\0');
        return 0;
    }

    if (mode == QLatin1String("write")) {
        QByteArray input;
        char buffer[4096];
        size_t count = 0;
        while ((count = std::fread(buffer, 1, sizeof(buffer), stdin)) > 0) input.append(buffer, int(count));
        if (std::ferror(stdin)) return fail(1, QStringLiteral("Could not read the history key."));
        QKeychain::WritePasswordJob job(kService);
        job.setKey(kKey);
        job.setTextData(QString::fromUtf8(input));
        job.setInsecureFallback(false);
        waitForJob(job);
        if (job.error() != QKeychain::NoError) {
            return fail(job.error() == QKeychain::NoBackendAvailable ? 3 : 1, job.errorString());
        }
        return 0;
    }

    if (mode == QLatin1String("clear")) {
        QKeychain::DeletePasswordJob job(kService);
        job.setKey(kKey);
        job.setInsecureFallback(false);
        waitForJob(job);
        if (job.error() == QKeychain::NoError || job.error() == QKeychain::EntryNotFound) return 0;
        return fail(job.error() == QKeychain::NoBackendAvailable ? 3 : 1, job.errorString());
    }

    return fail(1, QStringLiteral("Unknown keychain helper mode."));
}
#endif
