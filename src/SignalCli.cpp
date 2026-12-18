#include "SignalCli.h"

#include <QCoreApplication>
#include <algorithm>
#include <QDir>
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QTimer>
#include <memory>
#include <QJsonDocument>
#include <QStandardPaths>

#include "corvus_core.h"

namespace {

// One core object for the whole process: the backend text helpers hold no state,
// and creating the object on first use keeps it on the thread that needs it (the
// GUI thread). It is intentionally never deleted, like the application's other
// singletons.
corvus::core::SignalCliCore *core()
{
    static auto *instance = new corvus::core::SignalCliCore;
    return instance;
}

} // namespace

SignalCli::SignalCli(QObject *parent) : QObject(parent), m_stream(new corvus::core::SignalStream(this)) {}

SignalCli::~SignalCli()
{
    // Pending callbacks belong to objects (e.g. the main window) that may already be
    // partly destroyed at this point: drop them silently instead of failing them.
    m_pending.clear();
    stop();
}

QString SignalCli::autodetect()
{
    // Only decides for a first start: an executable chosen in the settings always wins
    // (see MainWindow::ensureExecutable).
    // Bundled next to the app executable (macOS app bundle, AppImage, Flatpak).
    const QString bundled = QCoreApplication::applicationDirPath() + QStringLiteral("/corvus-cli");
    if (QFileInfo(bundled).isFile() && QFileInfo(bundled).isExecutable())
        return bundled;
#ifdef Q_OS_WIN
    // corvus-cli shipped by the Windows setup in <app>/corvus-cli/.
    {
        const QString bundled = QStandardPaths::findExecutable(
            QStringLiteral("corvus-cli"), {QCoreApplication::applicationDirPath() + QStringLiteral("/corvus-cli")});
        if (!bundled.isEmpty())
            return bundled;
    }
#endif
    // On PATH (the Flatpak ships it as /app/bin/corvus-cli).
    const QString p = QStandardPaths::findExecutable(QStringLiteral("corvus-cli"));
    if (!p.isEmpty())
        return p;
    const QStringList extra = {
        QStringLiteral("/usr/local/bin"),
        QStringLiteral("/opt/homebrew/bin"),
        QDir::homePath() + QStringLiteral("/.local/bin"),
        QDir::homePath() + QStringLiteral("/bin"),
    };
    return QStandardPaths::findExecutable(QStringLiteral("corvus-cli"), extra);
}

void SignalCli::killTree(QProcess *p)
{
    if (!p || p->state() == QProcess::NotRunning) return;
#ifdef Q_OS_WIN
    const qint64 pid = p->processId();
    if (pid > 0)
        QProcess::execute(QStringLiteral("taskkill"),
                          {QStringLiteral("/PID"), QString::number(pid), QStringLiteral("/T"), QStringLiteral("/F")});
#endif
    p->kill();
}

QString SignalCli::Result::describe() const
{
    if (ok) return {};
    if (!startError.isEmpty()) return QObject::tr("corvus-cli could not be started: %1").arg(startError);
    if (timedOut) return QObject::tr("corvus-cli did not answer in time.");
    QString text = QObject::tr("corvus-cli exited with code %1.").arg(exitCode);
    const QString e = err.trimmed();
    if (!e.isEmpty()) text += QStringLiteral("\n\n") + (e.size() > 700 ? e.left(700) + QStringLiteral("…") : e);
    return text;
}

QString SignalCli::maskNumbers(const QString &text) { return core()->mask_numbers(text); }

int SignalCli::pendingBacklog() const { return m_stream ? int(m_stream->backlog_len()) : 0; }

QProcessEnvironment SignalCli::childEnvironment(const QProcessEnvironment &base)
{
    QProcessEnvironment env = base;
    // corvus-cli sweeps attachment files that nothing asked for after 30 days — a file whose
    // message is still in the history cannot be fetched again afterwards (F1 follow-up). The
    // client removes attachments itself with deleteAttachment (expired, deleted for me,
    // view-once opened, chat deleted), so the sweep is disabled for its backends. Backends
    // that do not know the variable just ignore it.
    env.insert(QStringLiteral("CORVUS_SWEEP_DAYS"), QStringLiteral("0"));
    const QString appdir = env.value(QStringLiteral("APPDIR"));
    if (appdir.isEmpty()) return env;

    // Running from an AppImage: drop everything that points into the bundle.
    const QStringList vars = {QStringLiteral("LD_LIBRARY_PATH"), QStringLiteral("PATH"),
                              QStringLiteral("QT_PLUGIN_PATH"), QStringLiteral("QML2_IMPORT_PATH"),
                              QStringLiteral("QT_QPA_PLATFORM_PLUGIN_PATH"), QStringLiteral("XDG_DATA_DIRS"),
                              QStringLiteral("GSETTINGS_SCHEMA_DIR")};
    for (const QString &name : vars) {
        if (!env.contains(name)) continue;
        QStringList keep;
        for (const QString &entry : env.value(name).split(QDir::listSeparator(), Qt::SkipEmptyParts))
            if (!entry.startsWith(appdir)) keep << entry;
        if (keep.isEmpty())
            env.remove(name);
        else
            env.insert(name, keep.join(QDir::listSeparator()));
    }
    return env;
}

QProcessEnvironment SignalCli::environmentWithSecret(const QString &secret, const QString &previous,
                                                     const QProcessEnvironment &base)
{
    QProcessEnvironment env = childEnvironment(base);
    // The unlock secret goes to corvus-cli, which encrypts its sessions, contacts and
    // attachments with it (the same unlock the chat history uses). The environment is used
    // instead of the command line, whose arguments are visible to every user of the machine.
    // A backend that does not know the variables just ignores them.
    if (!secret.isEmpty()) {
        env.insert(QStringLiteral("CORVUS_CLI_SECRET"), secret);
        if (!previous.isEmpty()) env.insert(QStringLiteral("CORVUS_CLI_SECRET_PREVIOUS"), previous);
    }
    return env;
}

QProcessEnvironment SignalCli::backendEnvironment() const
{
    return environmentWithSecret(m_secret, m_prevSecret);
}

void SignalCli::startProcess(QProcess *p, const QString &exe, const QStringList &args)
{
#ifdef Q_OS_MACOS
    const QString helper = QCoreApplication::applicationDirPath() +
                           QStringLiteral("/../Helpers/corvus-signal-cli.app/Contents/MacOS/corvus-signal-cli");
    // A missing corvus-cli is started directly, so QProcess reports FailedToStart right away.
    const QString resolved = QFileInfo(exe).isAbsolute() ? exe : QStandardPaths::findExecutable(exe);
    if (QFileInfo::exists(helper) && QFileInfo(resolved).isExecutable()) {
        p->start(helper, QStringList{resolved} + args);
        return;
    }
#endif
    p->start(exe, args);
}

QStringList SignalCli::stageFiles(const QStringList &paths, const QString &dir)
{
#ifdef Q_OS_MACOS
    QStringList staged;
    for (const QString &path : paths) {
        // One folder per file: corvus-cli sends the file name along.
        const QString target = dir + QLatin1Char('/') + QString::number(staged.size()) + QLatin1Char('/') +
                               QFileInfo(path).fileName();
        staged << (QDir().mkpath(QFileInfo(target).path()) && QFile::copy(path, target) ? target : path);
    }
    return staged;
#else
    Q_UNUSED(dir);
    return paths;
#endif
}

static void logResult(const QString &exe, const QStringList &args, const SignalCli::Result &r)
{
    auto show = [](QString t) {
        t = SignalCli::maskNumbers(t.trimmed());
        t.replace(QLatin1Char('\n'), QStringLiteral(" ⏎ "));
        return t.size() > 300 ? t.left(300) + QStringLiteral("…") : t;
    };
    QString status = r.ok ? QStringLiteral("ok")
                   : !r.startError.isEmpty() ? QStringLiteral("START FAILED: ") + r.startError
                   : r.timedOut ? QStringLiteral("TIMEOUT")
                   : QStringLiteral("exit code %1").arg(r.exitCode);
    qInfo().noquote() << "corvus-cli:" << QFileInfo(exe).fileName() << args.join(QLatin1Char(' ')) << "->" << status
                      << QStringLiteral("(%1 ms)").arg(r.ms)
                      << (r.out.trimmed().isEmpty() ? QString() : QStringLiteral("| stdout: ") + show(r.out))
                      << (r.err.trimmed().isEmpty() ? QString() : QStringLiteral("| stderr: ") + show(r.err));
}

void SignalCli::runAsync(const QStringList &args, int timeoutMs, ResultCallback cb)
{
    auto *p = new QProcess(this);
    p->setProcessEnvironment(backendEnvironment());
    auto *timer = new QTimer(p);
    timer->setSingleShot(true);
    auto clock = std::make_shared<QElapsedTimer>();
    clock->start();
    auto done = std::make_shared<bool>(false);
    const QString exe = m_exe;

    auto finish = [=](bool timedOut, const QString &startError) {
        if (*done) return;
        *done = true;
        timer->stop();
        Result r;
        r.command = exe + QLatin1Char(' ') + args.join(QLatin1Char(' '));
        r.ms = clock->elapsed();
        r.timedOut = timedOut;
        r.startError = startError;
        r.out = QString::fromUtf8(p->readAllStandardOutput());
        r.err = QString::fromUtf8(p->readAllStandardError());
        if (!timedOut && startError.isEmpty()) {
            r.exitCode = p->exitCode();
            r.ok = p->exitStatus() == QProcess::NormalExit && r.exitCode == 0;
        }
        logResult(exe, args, r);
        p->deleteLater();
        if (cb) cb(r);
    };

    // Signals (not waitForFinished) so a fast process can never be mistaken for a hang.
    connect(p, &QProcess::finished, this, [finish](int, QProcess::ExitStatus) { finish(false, QString()); });
    connect(p, &QProcess::errorOccurred, this, [finish, p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) finish(false, p->errorString());
    });
    connect(timer, &QTimer::timeout, this, [finish, p] {
        killTree(p);
        p->waitForFinished(1000);
        finish(true, QString());
    });
    startProcess(p, m_exe, args);
    p->closeWriteChannel(); // corvus-cli never needs stdin for these commands
    timer->start(timeoutMs);
}

void SignalCli::queryVersion(std::function<void(const Result &, const QString &)> cb)
{
    runAsync({QStringLiteral("--version")}, 60000, [cb](const Result &r) {
        cb(r, r.out.section(QLatin1Char('\n'), 0, 0).trimmed());
    });
}

QStringList SignalCli::parseAccounts(const QString &out) { return core()->parse_accounts(out); }

void SignalCli::queryAccounts(std::function<void(const Result &, const QStringList &)> cb)
{
    runAsync({QStringLiteral("-o"), QStringLiteral("json"), QStringLiteral("listAccounts")}, 60000,
             [cb](const Result &r) { cb(r, parseAccounts(r.out)); });
}

void SignalCli::start(const QString &account)
{
    stop();
    QProcess *p = new QProcess(this);
    p->setProcessEnvironment(backendEnvironment());
    m_proc = p;
    m_stream->reset(); // answers of the old process; queued messages stay (see processBacklog)
    m_drainQueued = false;
    ++m_gen;
    m_lastErrLine.clear();

    connect(p, &QProcess::readyReadStandardOutput, this, &SignalCli::onStdout);
    connect(p, &QProcess::readyReadStandardError, this, [this, p] {
        const QString s = QString::fromUtf8(p->readAllStandardError());
        for (const QString &l : s.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            m_lastErrLine = l.trimmed();
            emit logLine(l);
        }
    });
    connect(p, &QProcess::started, this, [this] { emit started(); });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart && p == m_proc) {
            m_proc = nullptr;
            p->deleteLater();
            failPending(p->errorString());
            emit stopped(p->errorString());
        }
    });
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus) {
        if (p != m_proc) return;
        m_proc = nullptr;
        p->deleteLater();
        QString reason = QStringLiteral("corvus-cli exited (exit code %1)").arg(code);
        if (!m_lastErrLine.isEmpty()) reason += QStringLiteral(": ") + m_lastErrLine;
        failPending(reason);
        emit stopped(reason);
    });

    // Be explicit instead of relying on the backend's version-dependent receive-mode default.
    startProcess(p, m_exe, {QStringLiteral("-a"), account, QStringLiteral("jsonRpc"),
                            QStringLiteral("--receive-mode=on-start")});
}

void SignalCli::stop()
{
    if (!m_proc) return;
    QProcess *p = m_proc;
    m_proc = nullptr;
    m_stream->reset();
    m_drainQueued = false;
    ++m_gen;
    p->disconnect(this);
    p->closeWriteChannel();
    p->terminate();
    if (!p->waitForFinished(1000)) {
        killTree(p);
        p->waitForFinished(500);
    }
    p->deleteLater();
    failPending(QStringLiteral("Disconnected"));
}

void SignalCli::call(const QString &method, const QJsonObject &params, Callback cb)
{
    if (!m_proc) {
        if (cb) cb({}, QStringLiteral("corvus-cli is not running"));
        return;
    }
    const int id = m_nextId++;
    if (cb) m_pending.insert(id, std::move(cb));
    // The request line is framed by the Rust core (JSON-RPC envelope, id, params).
    const QByteArray paramsJson = params.isEmpty() ? QByteArray()
                                                   : QJsonDocument(params).toJson(QJsonDocument::Compact);
    m_proc->write(core()->frame_request(method, paramsJson, id) + '\n');
}

void SignalCli::onStdout()
{
    if (!m_proc) return;
    // Splitting the chunk into lines, trimming them and putting each one into the foreground
    // queue or the backlog happens in the Rust core, before any callback runs, so that nothing
    // a callback does (stop(), start()) can lose a message that was already read.
    m_stream->push(m_proc->readAllStandardOutput());
    scheduleBacklog();
    if (!m_drainQueued && !m_draining) drain();
}

void SignalCli::drain()
{
    // Everything a line triggers (parsing, history, list, notifications) runs on the GUI
    // thread, so the loop must hand control back regularly. The length of a slice is the
    // core's decision (m_stream); this loop only yields when it is used up.
    if (m_draining) return; // a nested event loop (a dialog opened by a callback): the outer loop sees new data
    m_draining = true;
    struct Reset {
        bool &flag;
        ~Reset() { flag = false; }
    } reset{m_draining};
    m_drainQueued = false;
    const quint64 gen = m_gen;

    // Answers, typing events, download notices: at once, in slices.
    m_stream->begin_drain_slice();
    while (!m_stream->foreground_empty()) {
        const QByteArray line = m_stream->take_foreground();
        handleLine(line);
        // A callback may have stopped or restarted the backend: what is left belongs to the old
        // process (answers to calls that were failed already). Queued messages are kept.
        if (gen != m_gen) return;
        if (m_stream->drain_slice_spent() && !m_stream->foreground_empty()) {
            m_drainQueued = true;
            QTimer::singleShot(0, this, [this, gen] {
                if (gen == m_gen) drain();
            });
            return;
        }
    }
}

void SignalCli::scheduleBacklog()
{
    if (m_stream->backlog_empty()) return;
    emit backlogChanged(pendingBacklog());
    if (m_backlogQueued || m_backlogRunning) return;
    m_backlogQueued = true;
    QTimer::singleShot(0, this, &SignalCli::processBacklog);
}

void SignalCli::processBacklog()
{
    // The share of the GUI thread the backlog may take: a slice of work, then a pause in which
    // painting, typing, opening chats and the answers handled in drain() come first. Both the
    // slice and the pause are the core's policy; this loop drives them.
    m_backlogQueued = false;
    if (m_backlogRunning) return;
    m_backlogRunning = true;
    struct Reset {
        bool &flag;
        ~Reset() { flag = false; }
    } reset{m_backlogRunning};

    // The queue is independent of the backend process: a stop() or start() in a callback does
    // not drop it. Messages that were read from the backend are always worked off.
    m_stream->begin_backlog_slice();
    while (!m_stream->backlog_empty()) {
        const QByteArray line = m_stream->take_backlog();
        handleLine(line);
        if (m_stream->backlog_slice_spent()) break;
    }
    emit backlogChanged(pendingBacklog());
    if (m_stream->backlog_empty() || m_backlogQueued) return;
    m_backlogQueued = true;
    QTimer::singleShot(m_stream->backlog_pause_ms(), this, &SignalCli::processBacklog);
}

void SignalCli::flushBacklog()
{
    // Everything that was received is handled now, without slices: before the application quits
    // or the backend is replaced, queued messages must reach the history.
    if (m_backlogRunning) return; // called from a callback of the backlog itself: the loop goes on
    m_backlogRunning = true;
    struct Reset {
        bool &flag;
        ~Reset() { flag = false; }
    } reset{m_backlogRunning};
    while (!m_stream->backlog_empty()) {
        const QByteArray line = m_stream->take_backlog();
        handleLine(line);
    }
    emit backlogChanged(0);
}

QJsonObject SignalCli::envelopeFromNotification(const QJsonObject &notification)
{
    // The shape handling moved to the Rust core (crates/corvus-core). It works on JSON
    // text, because QJsonValue has no mapping across the CXX-Qt bridge; everything this
    // function used to do — envelopes under params/result/payload, a typingMessage next
    // to the envelope or renamed to typing, sender metadata supplied beside the
    // envelope — happens there now.
    return envelopeFromLine(QJsonDocument(notification).toJson(QJsonDocument::Compact));
}

QJsonObject SignalCli::envelopeFromLine(const QByteArray &line)
{
    const QByteArray normalized = core()->normalize_notification(line);
    if (normalized.isEmpty()) return {};
    return QJsonDocument::fromJson(normalized).object();
}

void SignalCli::handleLine(const QByteArray &line)
{
    // Which line is an answer, a notification or a log line is decided by the Rust
    // core (crates/corvus-core/src/domain/signal_cli.rs); this side only acts on it.
    const QJsonObject kind = QJsonDocument::fromJson(core()->classify_line(line)).object();
    const QString type = kind.value(QStringLiteral("kind")).toString();
    if (type == QLatin1String("log")) {
        emit logLine(QString::fromUtf8(line));
        return;
    }
    if (type == QLatin1String("response")) {
        Callback cb = m_pending.take(kind.value(QStringLiteral("id")).toInt());
        if (!cb) return;
        const QString error = kind.value(QStringLiteral("error")).toString();
        if (!error.isEmpty())
            cb({}, error);
        else
            cb(kind.value(QStringLiteral("result")), {});
        return;
    }
    if (type == QLatin1String("envelope")) {
        const QJsonObject env = kind.value(QStringLiteral("envelope")).toObject();
        if (!env.isEmpty()) emit envelopeReceived(env);
        return;
    }
    if (type == QLatin1String("verification")) {
        const QJsonObject update = kind.value(QStringLiteral("update")).toObject();
        if (!update.isEmpty()) emit verificationUpdated(update);
        return;
    }
    if (type == QLatin1String("roomsChanged")) {
        emit roomsChanged();
        return;
    }
    if (type == QLatin1String("contactsChanged")) {
        emit contactsChanged();
        return;
    }
    if (type == QLatin1String("attachment"))
        emit attachmentDownloaded(kind.value(QStringLiteral("id")).toString());
}

void SignalCli::failPending(const QString &reason)
{
    auto pending = std::move(m_pending);
    m_pending.clear();
    for (auto it = pending.begin(); it != pending.end(); ++it)
        if (it.value()) it.value()({}, reason);
}
