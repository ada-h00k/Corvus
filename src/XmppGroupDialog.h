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
    explicit XmppGroupDialog(QWidget *parent = nullptr);

    QString groupName() const;
    QString topic() const;

private:
    void updateCreateButton();

    QLineEdit *m_name;
    QLineEdit *m_topic;
    QPushButton *m_create;
};
