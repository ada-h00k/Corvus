#pragma once

#include <QPixmap>
#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;

// Accounts → <protocol> → <account> → Profile …: username, display name and avatar of one account.
// Every button here acts immediately (it talks to the backend, not to a local file),
// so the page is independent of any OK / Apply buttons. The page does not talk to a
// backend itself; it only emits signals that MainWindow turns into calls.
//
// The Signal account has a username, a display name and an avatar. The Matrix
// counterpart has no username, so that section is hidden there and the page shows
// the account id instead.
class ProfilePage : public QWidget
{
    Q_OBJECT
public:
    explicit ProfilePage(QWidget *parent = nullptr);

    // Without a signal-cli connection the page is greyed out and says why.
    void setConnected(bool connected);

    // Shown next to "Current username:" (e.g. the username, "not set" or "unavailable").
    void setCurrentUsername(const QString &text);
    // The account's current display name (put into the edit field unless the user is typing there)
    // and its current avatar (a placeholder is shown for a null pixmap).
    void setCurrentDisplayName(const QString &name);
    void setAvatar(const QPixmap &avatar);
    // Result of the last action (success or error), shown at the bottom of the window.
    void setStatus(const QString &text, bool error = false);

    // Signal only: the username of a Signal account. Matrix has none.
    void setUsernameSectionVisible(bool visible);
    // Read-only pages (IRC) show the profile without offering changes.
    void setEditable(bool editable);
    // XMPP profiles keep the Jabber ID read-only but still allow changing the avatar.
    void setAvatarEditable(bool editable);
    // Text shown while no backend connection is available.
    void setOfflineText(const QString &text);
    // What the top line shows, e.g. "Account: +49151…" or "@alice:example.org".
    void setAccountLabel(const QString &text);
    // Whose contacts see the display name ("your Signal contacts" / "your Matrix contacts").
    void setDisplayNameHint(const QString &text);

signals:
    void usernameChosen(const QString &username);
    void displayNameChosen(const QString &displayName);
    void avatarChosen(const QString &path);
    void avatarRemoveRequested();

private:
    void chooseAvatar();

    QLabel *m_currentUsername;
    QLineEdit *m_username;
    QPushButton *m_applyUsername;
    QLineEdit *m_displayName;
    QPushButton *m_applyDisplayName;
    QPushButton *m_chooseAvatar;
    QPushButton *m_removeAvatar;
    QLabel *m_status;
    QLabel *m_avatarView;
    QString m_currentName;
    QLabel *m_offline;
    QWidget *m_content;
    QWidget *m_usernameBox;
    QLabel *m_accountLabel;
    QLabel *m_nameHint;
    bool m_editable = true;
    bool m_avatarEditable = true;
};
