#include "HistoryStore.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QMetaObject>

#include <cstring>

#ifdef __GLIBC__
#include <malloc.h>
#endif

namespace {
// Passphrase bytes are wiped after use (best effort).
struct Secret {
    QByteArray bytes;
    explicit Secret(const QString &s) : bytes(s.toUtf8()) {}
    ~Secret() { bytes.fill('\0'); }
    const char *c() const { return bytes.constData(); }
};
} // namespace

int HistoryStore::rotate(const QString &dir, const QString &oldSecret, const QString &newSecret)
{
    Secret oldPass(oldSecret), newPass(newSecret);
    return sc_store_rotate(dir.toUtf8().constData(), oldPass.c(), newPass.c());
}

int HistoryStore::finishRotation(const QString &dir, bool commit)
{
    return sc_store_finish_rotation(dir.toUtf8().constData(), commit);
}

int HistoryStore::legacyChats(const QString &path, const QString &passphrase, QByteArray &chats)
{
    Secret pw(passphrase);
    char *json = nullptr;
    const int rc = sc_store_legacy_chats(path.toUtf8().constData(), pw.c(), &json);
    chats = QByteArray(json);
    sc_string_free(json);
    return rc;
}

int HistoryStore::migrate(const QString &path, const QString &passphrase, const QByteArray &routes)
{
    Secret pw(passphrase);
    return sc_store_migrate(path.toUtf8().constData(), pw.c(), routes.constData());
}

bool HistoryStore::exists(const QString &path)
{
    return sc_store_exists(path.toUtf8().constData()) == 1;
}

void HistoryStore::releaseFreeMemory()
{
#ifdef __GLIBC__
    malloc_trim(0);
#endif
}

QString HistoryStore::errorText(int code)
{
    switch (code) {
    case SC_OK: return QString();
    case SC_ERR_WRONG_PASSPHRASE: return QCoreApplication::translate("HistoryStore", "Wrong passphrase.");
    case SC_ERR_CORRUPT: return QCoreApplication::translate("HistoryStore", "The history file is damaged or has been modified.");
    case SC_ERR_EXISTS: return QCoreApplication::translate("HistoryStore", "A history file already exists.");
    case SC_ERR_IO: return QCoreApplication::translate("HistoryStore", "The history file could not be read or written.");
    default: return QCoreApplication::translate("HistoryStore", "Encryption error (code %1).").arg(code);
    }
}

int HistoryStore::create(const QString &path, const QString &passphrase)
{
    close();
    Secret pw(passphrase);
    int err = SC_ERR_IO; // "could not be read or written" until the store says otherwise
    m_writer = sc_writer_start(path.toUtf8().constData(), pw.c(), 1, nullptr, &err, &HistoryStore::writerEvent, this);
    return m_writer ? SC_OK : err;
}

int HistoryStore::open(const QString &path, const QString &passphrase, QJsonArray *records)
{
    close();
    Secret pw(passphrase);
    int err = SC_ERR_IO;
    char *json = nullptr;
    m_writer = sc_writer_start(path.toUtf8().constData(), pw.c(), 0, &json, &err, &HistoryStore::writerEvent, this);
    if (!m_writer) return err;
    // Parse straight from the C string: no extra copy of what can be a very large history.
    if (records) {
        const auto doc = json ? QJsonDocument::fromJson(QByteArray::fromRawData(json, qsizetype(std::strlen(json))))
                              : QJsonDocument();
        if (!doc.isArray()) {
            sc_string_free(json);
            close();
            return SC_ERR_CORRUPT;
        }
        *records = doc.array();
    }
    sc_string_free(json);
    return SC_OK;
}

int HistoryStore::append(const QJsonObject &record)
{
    if (!m_writer) return SC_ERR_ARG;
    // The record is serialised here and queued by the core: writing (and failing) happens
    // on the writer thread and comes back through setAppendErrorHandler().
    const QByteArray json = QJsonDocument(record).toJson(QJsonDocument::Compact);
    return sc_writer_append(m_writer, json.constData());
}

int HistoryStore::rewrite(const QJsonArray &records)
{
    if (!m_writer) return SC_ERR_ARG;
    const QByteArray json = QJsonDocument(records).toJson(QJsonDocument::Compact);
    const int rc = sc_writer_rewrite(m_writer, json.constData());
    if (rc == SC_OK) releaseFreeMemory(); // a rewrite doubles the history on the heap while it runs
    return rc;
}

void HistoryStore::rewriteAsync(const QJsonArray &records, QObject *context, std::function<void(int)> done)
{
    if (!m_writer) {
        notify(QPointer<QObject>(context), done, SC_ERR_ARG);
        return;
    }
    int token;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        token = m_nextToken++;
        m_done.insert(token, Pending{QPointer<QObject>(context), std::move(done)});
    }
    const QByteArray json = QJsonDocument(records).toJson(QJsonDocument::Compact);
    const int rc = sc_writer_rewrite_async(m_writer, json.constData(), token);
    if (rc == SC_OK) return;
    Pending rejected;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        rejected = m_done.take(token);
    }
    notify(rejected.context, rejected.done, rc);
}

int HistoryStore::changePassphrase(const QString &oldPass, const QString &newPass)
{
    if (!m_writer) return SC_ERR_ARG;
    Secret oldSecret(oldPass), newSecret(newPass);
    const int rc = sc_writer_change_passphrase(m_writer, oldSecret.c(), newSecret.c());
    if (rc == SC_OK) releaseFreeMemory();
    return rc;
}

void HistoryStore::close()
{
    if (!m_writer) return;
    sc_writer_close(m_writer); // writes what is queued, then stops the writer thread
    m_writer = nullptr;
}

void HistoryStore::flush()
{
    if (m_writer) sc_writer_flush(m_writer);
}

void HistoryStore::setAppendErrorHandler(QObject *context, std::function<void(int)> handler)
{
    // Read by the writer thread when a write fails; only set from the GUI thread.
    std::lock_guard<std::mutex> lock(m_mutex);
    m_errorContext = context;
    m_errorHandler = std::move(handler);
}

void HistoryStore::writerEvent(void *user, int kind, int token, int code)
{
    static_cast<HistoryStore *>(user)->onWriterEvent(kind, token, code);
}

void HistoryStore::onWriterEvent(int kind, int token, int code)
{
    // On the writer thread: only queue the event and hand delivery to the GUI
    // thread. Touching a QPointer here would race with the context object being
    // destroyed on the GUI thread.
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_events.push_back(WriterEvent{kind, token, code});
    }
    QMetaObject::invokeMethod(&m_dispatcher, [this] { drainWriterEvents(); }, Qt::QueuedConnection);
}

void HistoryStore::drainWriterEvents()
{
    // GUI thread: the handlers and their context objects live here, so this is the
    // only place where their QPointers are checked.
    for (;;) {
        WriterEvent event;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_events.empty()) return;
            event = m_events.front();
            m_events.pop_front();
        }
        if (event.kind == WriterRewriteDone) {
            Pending pending;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (!m_done.contains(event.token)) continue;
                pending = m_done.take(event.token);
            }
            releaseFreeMemory(); // the rewrite is over: the full copy of the history is gone
            if (pending.context && pending.done) pending.done(event.code);
            continue;
        }
        QPointer<QObject> context;
        std::function<void(int)> handler;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            context = m_errorContext;
            handler = m_errorHandler;
        }
        if (handler && context) handler(event.code);
    }
}

void HistoryStore::notify(const QPointer<QObject> &context, const std::function<void(int)> &fn, int rc)
{
    // Called from the GUI thread only (immediate rejection paths).
    if (!fn || !context) return;
    QMetaObject::invokeMethod(context.data(), [fn, rc] { fn(rc); }, Qt::QueuedConnection);
}
