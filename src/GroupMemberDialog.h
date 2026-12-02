#pragma once

#include <QDialog>
#include <QPixmap>
#include <QString>

class QPushButton;
class QVBoxLayout;

// The small card that opens when you click the avatar of a member in a group chat (like the
// contact modal of Signal Desktop): picture, name and one button per action for that person (message,
// nickname, block, …), built from plain Qt widgets so it follows the system style. The dialog only reports what was chosen; MainWindow carries it out.
class GroupMemberDialog : public QDialog
{
    Q_OBJECT
public:
    struct Options {
        QString name;
        QString detail;        // e.g. the phone number; empty = not shown
        QPixmap avatar;
        bool hasNickname = false;
        bool blocked = false;
        bool canSafetyNumber = true;
        bool canAddToGroup = false;  // at least one other group the person could be added to
        bool showAdmin = false;      // we are an admin: "Make admin" / "Remove admin" is offered
        bool isAdmin = false;        // the person already is an admin
        bool canRemove = false;      // we are an admin: "Remove from group" is offered
    };

    explicit GroupMemberDialog(const Options &options, QWidget *parent = nullptr);

signals:
    void messageRequested();
    void nicknameRequested();
    void blockToggled();            // block, or unblock if the person is blocked
    void safetyNumberRequested();
    void addToGroupRequested();
    void adminToggled();            // make admin, or remove admin
    void removeRequested();         // remove from this group

private:
    // Adds one action button; the dialog closes before `signal` is emitted.
    QPushButton *addAction(QVBoxLayout *list, const QString &text, void (GroupMemberDialog::*signal)());
};
