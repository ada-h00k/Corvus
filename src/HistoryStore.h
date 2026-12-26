#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>

#include <deque>
#include <functional>
#include <mutex>

#include "history_store.h"

// Thin C++ wrapper around the Rust encrypted history store (history-store/).
//
// Writes are done by a background thread so the GUI never waits for fsync / encryption:
//  - append() only queues the record; the worker writes everything that is queued in one go
//    (one write + one fsync). A failure is reported through the error handler.
//  - rewriteAsync() queues a full rewrite (compaction after deletes); done() runs on the
//    context object's thread when it has finished.
//  - Everything else (rewrite, changePassphrase, close, ...) first waits until the queue is empty,
//    so the file is always written in the order the calls were made.
// The queue is drained on close()/destruction, so no accepted record is lost on a normal exit.
//
// The queue, the batching and that ordering live in Rust (history-store/src/writer.rs): this
// class only translates Qt values and routes the writer's events to the GUI thread.
class HistoryStore
{
public:
    HistoryStore() = default;
    ~HistoryStore() { close(); }
    HistoryStore(const HistoryStore &) = delete;
    HistoryStore &operator=(const HistoryStore &) = delete;

    static int rotate(const QString &dir, const QString &oldSecret, const QString &newSecret);
    static int finishRotation(const QString &dir, bool commit);
    static int legacyChats(const QString &path, const QString &passphrase, QByteArray &chats);
    static int migrate(const QString &path, const QString &passphrase, const QByteArray &routes);
    static bool exists(const QString &path);
    static QString errorText(int code);

    // Hands memory that was freed during a large load / compaction back to the OS.
    // Opening or rewriting the history builds temporary copies of every record (thumbnails
    // included); glibc keeps most of that memory in its heap after it was freed, so the
    // resident size stays far above what the application actually uses. Only does something
    // with glibc (Linux); a no-op elsewhere. Safe to call from any thread; never changes
    // any data, only returns unused pages (they are faulted in again on demand).
    static void releaseFreeMemory();

    // All return SC_OK (0) or an SC_ERR_* code.
    int create(const QString &path, const QString &passphrase);
    int open(const QString &path, const QString &passphrase, QJsonArray *records);
    // Queues the record. Returns SC_OK when accepted (SC_ERR_ARG if no store is open);
    // I/O errors of the background write arrive through setAppendErrorHandler().
    int append(const QJsonObject &record);
    // Synchronous: waits for queued appends, then rewrites the file.
    int rewrite(const QJsonArray &records);
    // Queued rewrite; `done` is called with SC_OK or an error code, queued on `context`'s thread.
    void rewriteAsync(const QJsonArray &records, QObject *context, std::function<void(int)> done);
    int changePassphrase(const QString &oldPass, const QString &newPass);
    void close();
    bool isOpen() const { return m_writer != nullptr; }

    // Blocks until everything queued so far has been written.
    void flush();
    // Called (queued on context's thread) when a background append failed.
    void setAppendErrorHandler(QObject *context, std::function<void(int)> handler);

private:
    // What the writer reports: kind 0 is a failed append, kind 1 a finished rewrite.
    static constexpr int WriterAppendFailed = 0;
    static constexpr int WriterRewriteDone = 1;

    struct Pending {
        QPointer<QObject> context;
        std::function<void(int)> done;
    };
    struct WriterEvent {
        int kind = 0;
        int token = 0;
        int code = 0;
    };

    // The event callback handed to the writer; runs on its thread. It only queues
    // the event and posts one call to `m_dispatcher` (which lives on the GUI
    // thread), so no QPointer is ever read or written off the GUI thread.
    static void writerEvent(void *user, int kind, int token, int code);
    void onWriterEvent(int kind, int token, int code);
    void drainWriterEvents();
    static void notify(const QPointer<QObject> &context, const std::function<void(int)> &fn, int rc);

    ScWriter *m_writer = nullptr;
    QObject m_dispatcher; // created on (and invoked in) the GUI thread

    // Guards the members below: the writer thread writes events, the GUI thread
    // drains them.
    std::mutex m_mutex;
    std::deque<WriterEvent> m_events;
    QPointer<QObject> m_errorContext;
    std::function<void(int)> m_errorHandler;
    QHash<int, Pending> m_done; // queued rewrites by token
    int m_nextToken = 1;
};
