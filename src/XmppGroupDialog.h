#pragma once

#include <QDialog>

class QLineEdit;
class QPushButton;

// Chat → New group → XMPP …: a name and an optional topic. The backend picks
// the MUC service of the account and creates a new room there.
class XmppGroupDialog : public QDialog
{
    Q_OBJECT
public:
    // `telegram` adds an optional member list and uses the Telegram wording; the
    // dialog is shared by both backends because createRoom takes the same fields.
    explicit XmppGroupDialog(QWidget *parent = nullptr, bool telegram = false);

    QString groupName() const;
    QString topic() const;
    QString members() const;

private:
    void updateCreateButton();

    QLineEdit *m_name;
    QLineEdit *m_topic;
    QLineEdit *m_members = nullptr;
    QPushButton *m_create;
};
