#pragma once

#include <QDialog>
#include <QList>

class QLineEdit;
class QListWidget;
class QPushButton;

// Right click on a Matrix group → Invite …: pick people from the contacts, or
// type user ids and user names. The backend completes a bare name with the own
// server, so "alice" and "@alice:example.org" both work.
class InviteMembersDialog : public QDialog
{
    Q_OBJECT
public:
    struct Contact {
        QString id;   // "@alice:example.org"
        QString name; // what the user sees, may be the id
    };

    InviteMembersDialog(const QString &groupName, const QList<Contact> &contacts, QWidget *parent = nullptr);

    // The user ids to invite: the checked contacts and the typed names, without
    // duplicates.
    QStringList invitees() const;
    // The typed names only, in the order they were written.
    QStringList typed() const;

private:
    void updateInviteButton();

    QListWidget *m_people;
    QLineEdit *m_typed;
    QPushButton *m_invite;
};
