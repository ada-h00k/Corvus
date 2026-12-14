#pragma once

#include "SignalCli.h"

#include <QDialog>
#include <QList>
#include <QStringList>

class QJsonObject;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTabWidget;

// Right click on a Matrix chat → Group settings …: the name, the topic, the
// people in the room, inviting more of them and leaving the room. A direct chat
// is a room as well on Matrix, so it uses the same dialog; only the invitation
// is missing there.
//
// A Matrix homeserver decides what an account may change. The backend reports
// that with the room info, and the fields stay disabled when we may not use
// them. The dialog only talks to the backend; MainWindow refreshes the chat
// list when the room changed.
class MatrixGroupSettingsDialog : public QDialog
{
    Q_OBJECT
public:
    struct Contact {
        QString id;   // "@alice:example.org"
        QString name; // what the user sees, may be the id
    };

    // `key` is the conversation: "g:!room:server" for a group, "@name:server"
    // for a direct chat. `isGroup` only picks the wording of the buttons.
    MatrixGroupSettingsDialog(SignalCli &cli, const QString &key, bool isGroup,
                              const QList<Contact> &contacts, QWidget *parent = nullptr);

signals:
    void roomChanged(const QString &key); // name, topic or members changed
    void roomLeft(const QString &key);    // we are no longer a member

private:
    void reload();
    void showInfo(const QJsonObject &info);
    void save();
    void invite();
    void leave();
    void updateSaveState();
    void setStatus(const QString &text, bool error);
    void setBusy(bool busy);
    QString labelFor(const QJsonObject &person) const;
    // The backend call parameters of this chat: a room id, or the peer of a direct chat.
    QJsonObject roomParams() const;

    SignalCli &m_cli;
    QString m_key;
    bool m_isGroup = false;
    QList<Contact> m_contacts;
    bool m_loaded = false;
    bool m_busy = false;
    bool m_showing = false; // showInfo() is filling the widgets: not a user edit
    bool m_canEdit = false;
    bool m_canInvite = false;
    QString m_name;         // as the backend has it
    QString m_topic;
    QStringList m_memberIds;

    QTabWidget *m_tabs = nullptr;
    QLabel *m_status = nullptr;
    QLabel *m_roomLabel = nullptr;
    QLineEdit *m_nameEdit = nullptr;
    QPlainTextEdit *m_topicEdit = nullptr;
    QListWidget *m_members = nullptr;
    QPushButton *m_inviteButton = nullptr;
    QPushButton *m_saveButton = nullptr;
    QPushButton *m_leaveButton = nullptr;
};
