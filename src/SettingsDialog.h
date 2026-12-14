#pragma once

#include <QDialog>
#include <QHash>

#include "Appearance.h"
#include "NotificationSettings.h"

class AppearancePage;
class NotificationPage;
class ProfilePage;
class Notifier;
class SoundPlayer;
struct AppLockSettings;
class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QStackedWidget;

// Settings → Settings … (Ctrl+,): everything in one window, grouped by topic.
//
//   General        window & tray, contact list, message field
//   Appearance     bubble colours, corner radius, app icon (with live preview)
//   Notifications  desktop notifications and sound
//   Profile        Signal username, display name, avatar
//   Privacy        protection of the local chat history and the app lock
//   Advanced       the backend programs (Signal, Matrix) and the GIPHY API key
//
// General, Appearance and Notifications are applied with OK / Apply (and can be cancelled).
// Buttons on the Profile, Privacy and Advanced pages act immediately because they change
// something outside this window (Signal, the keychain, the corvus-cli process).
// The dialog never touches the application itself: MainWindow reacts to the signals.

// --- General --------------------------------------------------------------------------------
class GeneralPage : public QWidget
{
    Q_OBJECT
public:
    GeneralPage(const Appearance &ap, const NotificationSettings &ns, bool trayAvailable, QWidget *parent = nullptr);
    void applyTo(Appearance &ap) const;
    void applyTo(NotificationSettings &ns) const;
    void load(const Appearance &ap, const NotificationSettings &ns);
signals:
    void changed();

private:
    void refreshEnabled();
    bool m_trayAvailable;
    QCheckBox *m_tray;
    QCheckBox *m_closeToTray;
    QCheckBox *m_startMinimizedInTray;
    QCheckBox *m_showAvatars;
    QCheckBox *m_sortAlphabetically;
    QCheckBox *m_alwaysShowSend;
    QCheckBox *m_generateLinkPreviews;
    QCheckBox *m_spellCheck;
    QComboBox *m_spellLanguage;
    QLabel *m_spellNote;
};

// --- Privacy --------------------------------------------------------------------------------
class PrivacyPage : public QWidget
{
    Q_OBJECT
public:
    explicit PrivacyPage(const NotificationSettings &settings, QWidget *parent = nullptr);
    void applyTo(NotificationSettings &settings) const;
    void setHistory(const QString &path, const QString &protectionMode, bool ready);
    void setAppLock(const AppLockSettings &appLock);
signals:
    void changeProtectionRequested();
    void appLockEnabledChanged(bool enabled);
    void appLockTimeoutChanged(int seconds);
    void appLockPasswordRequested();
    void duressPasswordRequested();
    void duressPasswordRemoveRequested();
    void changed();

private:
    void refreshAppLockEnabled();
    QLabel *m_path;
    QLabel *m_mode;
    QPushButton *m_change;
    QCheckBox *m_readReceipts;
    QCheckBox *m_typingIndicators;
    QCheckBox *m_showDeliveryStatus;
    QCheckBox *m_appLockEnabled;
    QComboBox *m_appLockTimeout;
    QPushButton *m_appLockPassword;
    QLabel *m_duressState;
    QPushButton *m_duressSet;
    QPushButton *m_duressRemove;
};

// --- Advanced -------------------------------------------------------------------------------
// One block per backend: the program, its version, and a switch that says whether
// Corvus may use it at all. `kind` is a Backends::Kind as int, so this header
// stays free of the backend list.
class AdvancedPage : public QWidget
{
    Q_OBJECT
public:
    explicit AdvancedPage(QWidget *parent = nullptr);
    void setBackend(int kind, const QString &path, const QString &version, bool enabled);
    void setGiphyKeyState(bool known, bool set);
signals:
    void chooseBackendRequested(int kind);
    void backendEnabledChanged(int kind, bool enabled);
    void checkForUpdateRequested();
    void reconnectRequested();
    void giphyKeyRequested();
    void addAccountRequested(int kind);

private:
    struct Row {
        QLabel *path = nullptr;
        QLabel *version = nullptr;
        QCheckBox *enabled = nullptr;
    };
    QHash<int, Row> m_rows;
    QLabel *m_giphy;
};

// --- The dialog -----------------------------------------------------------------------------
class SettingsDialog : public QDialog
{
    Q_OBJECT
public:
    enum Page { General, AppearanceSettings, Notifications, Profile, Privacy, Advanced };

    SettingsDialog(const Appearance &ap, const NotificationSettings &ns, SoundPlayer *sound, Notifier *notifier,
                   bool trayAvailable, QWidget *parent = nullptr);

    void showPage(Page page);

    // The edited values (valid at any time; what "Apply" would hand over).
    Appearance appearance() const;
    NotificationSettings notifications() const;

    ProfilePage *profilePage() const { return m_profile; }
    PrivacyPage *privacyPage() const { return m_privacy; }
    AdvancedPage *advancedPage() const { return m_advanced; }

signals:
    // The user switched to another page (int == Page).
    void pageChanged(int page);
    // Emitted by OK and Apply.
    void applied(const Appearance &ap, const NotificationSettings &ns);

private:
    void apply();
    void updateButtons();

    QListWidget *m_list;
    QStackedWidget *m_stack;
    GeneralPage *m_general;
    AppearancePage *m_appearance;
    NotificationPage *m_notify;
    ProfilePage *m_profile;
    PrivacyPage *m_privacy;
    AdvancedPage *m_advanced;
    QPushButton *m_applyButton;
    Appearance m_initialAppearance;
    NotificationSettings m_initialNotify;
};
