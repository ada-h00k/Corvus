#pragma once

#include <QDialog>
#include <QList>
#include <QPair>
#include <functional>

class QLabel;
class QListWidget;

// Requests from contacts that are not accepted yet (Signal message requests and
// XMPP contact requests): accept to chat with them, decline to hide the request,
// or block them where the backend supports it. The caller supplies the backend
// actions, so this dialog does not depend on one messenger.
class MessageRequestsDialog : public QDialog
{
    Q_OBJECT
public:
    // key -> title as shown in the row (number, UUID or Jabber ID as fallback).
    using RequestList = QList<QPair<QString, QString>>;
    // Calls the backend action for one request and reports an empty error on success.
    using Action = std::function<void(const QString &key,
                                      const std::function<void(const QString &error)> &done)>;
    explicit MessageRequestsDialog(const RequestList &requests, Action accept, Action decline,
                                   Action block, std::function<bool(const QString &key)> blockable = {},
                                   QWidget *parent = nullptr);

signals:
    void accepted(const QString &key);
    void declined(const QString &key);
    void blockedContact(const QString &key);

private:
    void accept(const QString &key);
    void decline(const QString &key);
    void block(const QString &key);
    void removeRow(const QString &key);

    Action m_accept;
    Action m_decline;
    Action m_block;
    QListWidget *m_list;
    QLabel *m_status;
};
