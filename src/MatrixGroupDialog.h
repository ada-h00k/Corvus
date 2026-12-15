#pragma once

#include <QDialog>

class QLineEdit;
class QPushButton;

// Chat → New group → Matrix …: a name, an optional topic and the people to invite.
//
// Matrix creates the room on the homeserver, so the dialog only collects what the
// backend needs. MainWindow sends the request and opens the new room.
class MatrixGroupDialog : public QDialog
{
    Q_OBJECT
public:
    explicit MatrixGroupDialog(QWidget *parent = nullptr);

    QString groupName() const;
    QString topic() const;
    QStringList invitees() const; // the user ids of the invite field

private:
    void updateCreateButton();

    QLineEdit *m_name;
    QLineEdit *m_topic;
    QLineEdit *m_invite;
    QPushButton *m_create;
};
