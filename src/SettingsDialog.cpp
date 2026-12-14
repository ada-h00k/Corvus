#include "SettingsDialog.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QVBoxLayout>

#include "AppearancePage.h"
#include "AppLockSettings.h"
#include "Backends.h"
#include "NotificationPage.h"
#include "ProfilePage.h"
#include "SpellChecker.h"

static QLabel *hint(const QString &text)
{
    auto *l = new QLabel(text);
    l->setWordWrap(true);
    l->setEnabled(false); // greyed-out, like a secondary text
    return l;
}

// ===================================================================================== General
GeneralPage::GeneralPage(const Appearance &ap, const NotificationSettings &ns, bool trayAvailable, QWidget *parent)
    : QWidget(parent), m_trayAvailable(trayAvailable)
{
    setObjectName(QStringLiteral("generalPage"));
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);

    auto *windowBox = new QGroupBox(tr("Window && tray"));
    auto *wl = new QVBoxLayout(windowBox);
    m_tray = new QCheckBox(tr("Show a tray icon (with an unread counter)"));
    m_closeToTray = new QCheckBox(tr("Keep running in the tray when the window is closed"));
    m_startMinimizedInTray = new QCheckBox(tr("Start minimized in the tray"));
    wl->addWidget(m_tray);
    wl->addWidget(m_closeToTray);
    wl->addWidget(m_startMinimizedInTray);
    if (!trayAvailable) {
        wl->addWidget(hint(tr("No system tray was found on this desktop, so the tray icon cannot be shown. "
                              "(On GNOME a tray extension is required.)")));
        m_tray->setEnabled(false);
    }
    lay->addWidget(windowBox);

    auto *listBox = new QGroupBox(tr("Contact list"));
    auto *ll = new QVBoxLayout(listBox);
    m_showAvatars = new QCheckBox(tr("Show avatars in the contact list"));
    m_showAvatars->setObjectName(QStringLiteral("showAvatars"));
    m_sortAlphabetically = new QCheckBox(tr("Sort contacts alphabetically"));
    m_sortAlphabetically->setObjectName(QStringLiteral("sortAlphabetically"));
    m_sortAlphabetically->setToolTip(
        tr("Keep the contact list in alphabetical order instead of moving chats with new messages to the top"));
    ll->addWidget(m_showAvatars);
    ll->addWidget(m_sortAlphabetically);
    lay->addWidget(listBox);

    auto *inputBox = new QGroupBox(tr("Message field"));
    auto *il = new QVBoxLayout(inputBox);
    m_alwaysShowSend = new QCheckBox(tr("Always show the Send button"));
    m_alwaysShowSend->setObjectName(QStringLiteral("alwaysShowSend"));
    m_alwaysShowSend->setToolTip(
        tr("Show the Send button next to the message field, not only when the field is expanded"));
    m_generateLinkPreviews = new QCheckBox(tr("Generate link previews"));
    m_generateLinkPreviews->setObjectName(QStringLiteral("generateLinkPreviews"));
    m_generateLinkPreviews->setToolTip(tr("Fetch metadata only for HTTPS links and attach a preview when sending a message"));
    il->addWidget(m_alwaysShowSend);
    il->addWidget(m_generateLinkPreviews);

    m_spellCheck = new QCheckBox(tr("Check spelling"));
    m_spellCheck->setObjectName(QStringLiteral("spellCheck"));
    m_spellCheck->setToolTip(tr("Underline misspelled words in the message field. Right-click a word for suggestions."));
    il->addWidget(m_spellCheck);
    auto *spellRow = new QHBoxLayout;
    spellRow->setContentsMargins(24, 0, 0, 0);
    spellRow->addWidget(new QLabel(tr("Language:")));
    m_spellLanguage = new QComboBox;
    m_spellLanguage->setObjectName(QStringLiteral("spellLanguage"));
    m_spellLanguage->addItem(tr("Automatic (system language)"), QString());
    const QStringList spellLanguages = SpellChecker::availableLanguages();
    for (const QString &code : spellLanguages)
        m_spellLanguage->addItem(SpellChecker::languageTitle(code), code);
    spellRow->addWidget(m_spellLanguage, 1);
    il->addLayout(spellRow);
    m_spellNote = hint(QString());
    il->addWidget(m_spellNote);
    if (!SpellChecker::available()) {
        m_spellNote->setText(tr("This build of Corvus was made without spell checking support."));
        m_spellCheck->setEnabled(false);
        m_spellLanguage->setEnabled(false);
    } else if (spellLanguages.isEmpty()) {
        m_spellNote->setText(tr("No Hunspell dictionaries were found. Install one (for example hunspell-de or "
                                "hunspell-en-us), or put the .dic and .aff files into the \"dictionaries\" folder "
                                "of Corvus' data directory."));
        m_spellCheck->setEnabled(false);
        m_spellLanguage->setEnabled(false);
    } else {
        m_spellNote->hide();
    }
    lay->addWidget(inputBox);
    lay->addStretch(1);

    connect(m_spellLanguage, &QComboBox::currentIndexChanged, this, [this] { emit changed(); });
    for (QCheckBox *c : {m_tray, m_closeToTray, m_startMinimizedInTray, m_showAvatars, m_sortAlphabetically, m_alwaysShowSend, m_generateLinkPreviews, m_spellCheck})
        connect(c, &QCheckBox::toggled, this, [this] {
            refreshEnabled();
            emit changed();
        });
    load(ap, ns);
}

void GeneralPage::load(const Appearance &ap, const NotificationSettings &ns)
{
    const QSignalBlocker b1(m_tray), b2(m_closeToTray), b3(m_startMinimizedInTray), b4(m_showAvatars),
        b5(m_sortAlphabetically), b6(m_alwaysShowSend), b7(m_generateLinkPreviews), b8(m_spellCheck),
        b9(m_spellLanguage);
    m_tray->setChecked(ns.trayIcon);
    m_closeToTray->setChecked(ns.closeToTray);
    m_startMinimizedInTray->setChecked(ns.startMinimizedInTray);
    m_showAvatars->setChecked(ap.showAvatars);
    m_sortAlphabetically->setChecked(ap.sortAlphabetically);
    m_alwaysShowSend->setChecked(ap.alwaysShowSend);
    m_generateLinkPreviews->setChecked(ap.generateLinkPreviews);
    m_spellCheck->setChecked(ap.spellCheck);
    int spellIndex = m_spellLanguage->findData(ap.spellLanguage);
    if (spellIndex < 0) spellIndex = 0; // a dictionary that is gone: back to automatic
    m_spellLanguage->setCurrentIndex(spellIndex);
    refreshEnabled();
}

void GeneralPage::refreshEnabled()
{
    const bool on = m_trayAvailable && m_tray->isChecked();
    m_closeToTray->setEnabled(on);
    m_startMinimizedInTray->setEnabled(on);
    m_spellLanguage->setEnabled(m_spellCheck->isEnabled() && m_spellCheck->isChecked());
}

void GeneralPage::applyTo(Appearance &ap) const
{
    ap.showAvatars = m_showAvatars->isChecked();
    ap.sortAlphabetically = m_sortAlphabetically->isChecked();
    ap.alwaysShowSend = m_alwaysShowSend->isChecked();
    ap.generateLinkPreviews = m_generateLinkPreviews->isChecked();
    ap.spellCheck = m_spellCheck->isChecked();
    ap.spellLanguage = m_spellLanguage->currentData().toString();
}

void GeneralPage::applyTo(NotificationSettings &ns) const
{
    ns.trayIcon = m_tray->isChecked();
    ns.closeToTray = m_closeToTray->isChecked();
    ns.startMinimizedInTray = m_startMinimizedInTray->isChecked();
}

// ===================================================================================== Privacy
PrivacyPage::PrivacyPage(const NotificationSettings &settings, QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("privacyPage"));
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);

    auto *lockBox = new QGroupBox(tr("App lock"));
    auto *al = new QVBoxLayout(lockBox);
    m_appLockEnabled = new QCheckBox(tr("Require a password to open Corvus"));
    m_appLockEnabled->setObjectName(QStringLiteral("appLockEnabled"));
    m_appLockEnabled->setToolTip(tr("The lock screen appears when Corvus starts; with a delay it "
                                    "also appears when Corvus is opened again after that time."));
    al->addWidget(m_appLockEnabled);

    auto *delayRow = new QHBoxLayout;
    delayRow->setContentsMargins(24, 0, 0, 0);
    delayRow->addWidget(new QLabel(tr("Lock after:")));
    m_appLockTimeout = new QComboBox;
    m_appLockTimeout->setObjectName(QStringLiteral("appLockTimeout"));
    m_appLockTimeout->addItem(tr("Immediately when minimized"), AppLockSettings::OnMinimize);
    m_appLockTimeout->addItem(tr("10 seconds"), 10);
    m_appLockTimeout->addItem(tr("30 seconds"), 30);
    m_appLockTimeout->addItem(tr("1 minute"), 60);
    m_appLockTimeout->addItem(tr("3 minutes"), 180);
    m_appLockTimeout->addItem(tr("10 minutes"), 600);
    m_appLockTimeout->addItem(tr("Never"), AppLockSettings::Never);
    delayRow->addWidget(m_appLockTimeout, 1);
    al->addLayout(delayRow);

    auto *passwordRow = new QHBoxLayout;
    passwordRow->setContentsMargins(24, 0, 0, 0);
    m_appLockPassword = new QPushButton(tr("Set password …"));
    m_appLockPassword->setObjectName(QStringLiteral("appLockSetPassword"));
    passwordRow->addWidget(m_appLockPassword);
    passwordRow->addStretch(1);
    al->addLayout(passwordRow);

    auto *duressRow = new QHBoxLayout;
    duressRow->setContentsMargins(24, 0, 0, 0);
    duressRow->addWidget(new QLabel(tr("Duress password:")));
    m_duressState = new QLabel(tr("Not set"));
    m_duressState->setObjectName(QStringLiteral("duressState"));
    duressRow->addWidget(m_duressState, 1);
    m_duressSet = new QPushButton(tr("Set …"));
    m_duressSet->setObjectName(QStringLiteral("duressSet"));
    m_duressRemove = new QPushButton(tr("Remove"));
    m_duressRemove->setObjectName(QStringLiteral("duressRemove"));
    m_duressRemove->hide();
    duressRow->addWidget(m_duressSet);
    duressRow->addWidget(m_duressRemove);
    al->addLayout(duressRow);

    al->addWidget(hint(tr("The timer starts when the main window is minimized or hidden to the tray; "
                            "with Never the password is only asked for when Corvus starts. "
                            "Press Shift+Esc while the window is in front to lock right away. "
                            "Entering the duress password on the lock screen deletes the chat history "
                            "and the stored Signal accounts on this computer. It must differ from the "
                            "app lock password and cannot be recovered.")));
    lay->addWidget(lockBox);

    auto *messagingBox = new QGroupBox(tr("Messaging privacy"));
    auto *ml = new QVBoxLayout(messagingBox);
    m_readReceipts = new QCheckBox(tr("Read receipts"));
    m_readReceipts->setObjectName(QStringLiteral("readReceipts"));
    m_readReceipts->setToolTip(tr("Let contacts know when you have read their messages, and show when they have read yours. Both sides must enable this."));
    m_typingIndicators = new QCheckBox(tr("Typing indicators"));
    m_typingIndicators->setObjectName(QStringLiteral("typingIndicators"));
    m_typingIndicators->setToolTip(tr("Let contacts know when you are typing, and show when they are typing. Both sides must enable this."));
    m_showDeliveryStatus = new QCheckBox(tr("Show delivery status"));
    m_showDeliveryStatus->setObjectName(QStringLiteral("showDeliveryStatus"));
    m_showDeliveryStatus->setToolTip(tr("Show sent, delivered, and read check marks on your outgoing messages. This only affects your local display; receipt handling is unchanged."));
    m_readReceipts->setChecked(settings.readReceipts);
    m_typingIndicators->setChecked(settings.typingIndicators);
    m_showDeliveryStatus->setChecked(settings.showDeliveryStatus);
    ml->addWidget(m_readReceipts);
    ml->addWidget(m_typingIndicators);
    ml->addWidget(m_showDeliveryStatus);
    ml->addWidget(hint(tr("Read receipts and typing indicators are sent and shown only while their respective options are enabled. Show delivery status only controls the check marks in your chat view.")));
    lay->addWidget(messagingBox);

    auto *box = new QGroupBox(tr("Chat history"));
    auto *bl = new QVBoxLayout(box);
    bl->addWidget(new QLabel(tr("Corvus keeps your chat history in an encrypted file:")));
    m_path = new QLabel;
    m_path->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_path->setWordWrap(true);
    bl->addWidget(m_path);
    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("The key is protected by:")));
    m_mode = new QLabel;
    m_mode->setObjectName(QStringLiteral("historyModeLabel"));
    row->addWidget(m_mode, 1);
    m_change = new QPushButton(tr("Change …"));
    m_change->setObjectName(QStringLiteral("historyChange"));
    row->addWidget(m_change);
    bl->addLayout(row);
    bl->addWidget(hint(tr("A forgotten passphrase cannot be recovered.")));
    lay->addWidget(box);

    lay->addStretch(1);
    connect(m_change, &QPushButton::clicked, this, &PrivacyPage::changeProtectionRequested);
    connect(m_appLockEnabled, &QCheckBox::toggled, this, [this](bool enabled) {
        refreshAppLockEnabled();
        emit appLockEnabledChanged(enabled);
    });
    connect(m_appLockTimeout, &QComboBox::currentIndexChanged, this,
            [this] { emit appLockTimeoutChanged(m_appLockTimeout->currentData().toInt()); });
    connect(m_appLockPassword, &QPushButton::clicked, this, &PrivacyPage::appLockPasswordRequested);
    connect(m_duressSet, &QPushButton::clicked, this, &PrivacyPage::duressPasswordRequested);
    connect(m_duressRemove, &QPushButton::clicked, this, &PrivacyPage::duressPasswordRemoveRequested);
    connect(m_readReceipts, &QCheckBox::toggled, this, &PrivacyPage::changed);
    connect(m_typingIndicators, &QCheckBox::toggled, this, &PrivacyPage::changed);
    connect(m_showDeliveryStatus, &QCheckBox::toggled, this, &PrivacyPage::changed);
    refreshAppLockEnabled();
}

void PrivacyPage::applyTo(NotificationSettings &settings) const
{
    settings.readReceipts = m_readReceipts->isChecked();
    settings.typingIndicators = m_typingIndicators->isChecked();
    settings.showDeliveryStatus = m_showDeliveryStatus->isChecked();
}

void PrivacyPage::setHistory(const QString &path, const QString &mode, bool ready)
{
    m_path->setText(path);
    m_mode->setText(mode == QLatin1String("keychain") ? tr("System keychain") : tr("Passphrase"));
    m_change->setEnabled(ready);
}

void PrivacyPage::setAppLock(const AppLockSettings &appLock)
{
    const QSignalBlocker blockEnabled(m_appLockEnabled), blockTimeout(m_appLockTimeout);
    m_appLockEnabled->setChecked(appLock.enabled);
    int index = m_appLockTimeout->findData(appLock.timeoutSeconds);
    if (index < 0) index = m_appLockTimeout->findData(AppLockSettings::DefaultTimeoutSeconds);
    m_appLockTimeout->setCurrentIndex(index);
    m_appLockPassword->setText(appLock.hasPassword() ? tr("Change password …") : tr("Set password …"));
    m_duressState->setText(appLock.hasDuressPassword() ? tr("Set") : tr("Not set"));
    m_duressRemove->setVisible(appLock.hasDuressPassword());
    refreshAppLockEnabled();
}

void PrivacyPage::refreshAppLockEnabled()
{
    const bool on = m_appLockEnabled->isChecked();
    m_appLockTimeout->setEnabled(on);
    m_appLockPassword->setEnabled(on);
    m_duressSet->setEnabled(on);
    m_duressRemove->setEnabled(on);
}

// ===================================================================================== Advanced
AdvancedPage::AdvancedPage(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("advancedPage"));
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(12);

    auto *intro = new QLabel(tr("Corvus starts one program per messenger. A backend you switch off is hidden "
                                "in the Accounts menu; a backend whose program is not installed is hidden too."));
    intro->setWordWrap(true);
    lay->addWidget(intro);

    QPushButton *reconnect = new QPushButton(tr("Reconnect"));

    for (const Backends::Kind kind : Backends::all()) {
        const int id = static_cast<int>(kind);
        auto *box = new QGroupBox(Backends::name(kind));
        auto *bl = new QVBoxLayout(box);

        auto *enabled = new QCheckBox(tr("Use %1 in Corvus (program: %2)").arg(Backends::name(kind), Backends::program(kind)));
        enabled->setObjectName(QStringLiteral("backendEnabled-") + Backends::id(kind));
        bl->addWidget(enabled);

        auto *pathRow = new QHBoxLayout;
        pathRow->addWidget(new QLabel(tr("Path:")));
        auto *path = new QLabel;
        path->setObjectName(QStringLiteral("backendPath-") + Backends::id(kind));
        path->setTextInteractionFlags(Qt::TextSelectableByMouse);
        path->setWordWrap(true);
        pathRow->addWidget(path, 1);
        bl->addLayout(pathRow);

        auto *verRow = new QHBoxLayout;
        verRow->addWidget(new QLabel(tr("Version:")));
        auto *version = new QLabel;
        version->setObjectName(QStringLiteral("backendVersion-") + Backends::id(kind));
        verRow->addWidget(version, 1);
        bl->addLayout(verRow);

        auto *buttons = new QHBoxLayout;
        auto *choose = new QPushButton(tr("Choose …"));
        auto *add = new QPushButton(tr("Add account …"));
        buttons->addWidget(choose);
        buttons->addWidget(add);
        if (kind == Backends::Kind::Signal && qEnvironmentVariableIsEmpty("FLATPAK_ID")) {
            auto *update = new QPushButton(tr("Check for update"));
            buttons->addWidget(update);
            connect(update, &QPushButton::clicked, this, &AdvancedPage::checkForUpdateRequested);
        }
        buttons->addStretch(1);
        bl->addLayout(buttons);
        lay->addWidget(box);

        m_rows.insert(id, Row{path, version, enabled});
        connect(choose, &QPushButton::clicked, this, [this, id] { emit chooseBackendRequested(id); });
        connect(add, &QPushButton::clicked, this, [this, id] { emit addAccountRequested(id); });
        connect(enabled, &QCheckBox::toggled, this, [this, id](bool on) { emit backendEnabledChanged(id, on); });
    }

    auto *bottom = new QHBoxLayout;
    bottom->addWidget(reconnect);
    bottom->addStretch(1);
    lay->addLayout(bottom);

    auto *giphyBox = new QGroupBox(tr("GIPHY"));
    auto *gl = new QHBoxLayout(giphyBox);
    m_giphy = new QLabel;
    m_giphy->setObjectName(QStringLiteral("giphyState"));
    gl->addWidget(m_giphy, 1);
    auto *key = new QPushButton(tr("API key …"));
    gl->addWidget(key);
    lay->addWidget(giphyBox);
    lay->addStretch(1);

    connect(reconnect, &QPushButton::clicked, this, &AdvancedPage::reconnectRequested);
    connect(key, &QPushButton::clicked, this, &AdvancedPage::giphyKeyRequested);
}

void AdvancedPage::setBackend(int kind, const QString &path, const QString &version, bool enabled)
{
    const auto it = m_rows.find(kind);
    if (it == m_rows.end())
        return;
    it->path->setText(path.isEmpty() ? tr("not found") : path);
    it->version->setText(version.isEmpty() ? QStringLiteral("–") : version);
    const QSignalBlocker block(it->enabled);
    it->enabled->setChecked(enabled);
}

void AdvancedPage::setGiphyKeyState(bool known, bool set)
{
    m_giphy->setText(!known ? tr("API key: unavailable") : set ? tr("API key: set") : tr("API key: not set (needed for GIFs)"));
}

// ===================================================================================== Dialog
// Pages are put into a scroll area so the dialog still works on small screens.
static QWidget *scrolled(QWidget *page)
{
    auto *area = new QScrollArea;
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setWidget(page);
    return area;
}

SettingsDialog::SettingsDialog(const Appearance &ap, const NotificationSettings &ns, SoundPlayer *sound,
                               Notifier *notifier, bool trayAvailable, QWidget *parent)
    : QDialog(parent), m_initialAppearance(ap), m_initialNotify(ns)
{
    setWindowTitle(tr("Settings"));
    setObjectName(QStringLiteral("settingsDialog"));

    m_general = new GeneralPage(ap, ns, trayAvailable);
    m_appearance = new AppearancePage(ap);
    m_notify = new NotificationPage(ns, sound, notifier);
    m_profile = new ProfilePage;
    m_privacy = new PrivacyPage(ns);
    m_advanced = new AdvancedPage;

    m_list = new QListWidget;
    m_list->setObjectName(QStringLiteral("settingsCategories"));
    m_list->setFixedWidth(170);
    m_list->setIconSize(QSize(20, 20));
    m_stack = new QStackedWidget;

    struct Entry { QString title; QString icon; QWidget *page; };
    const QList<Entry> entries = {
        {tr("General"), QStringLiteral("preferences-system"), m_general},
        {tr("Appearance"), QStringLiteral("preferences-desktop-theme"), m_appearance},
        {tr("Notifications"), QStringLiteral("preferences-desktop-notification"), m_notify},
        {tr("Profile"), QStringLiteral("user-identity"), m_profile},
        {tr("Privacy"), QStringLiteral("security-high"), m_privacy},
        {tr("Advanced"), QStringLiteral("applications-development"), m_advanced},
    };
    for (const Entry &e : entries) {
        auto *item = new QListWidgetItem(QIcon::fromTheme(e.icon), e.title);
        item->setSizeHint(QSize(0, 32));
        m_list->addItem(item);
        m_stack->addWidget(scrolled(e.page));
    }
    connect(m_list, &QListWidget::currentRowChanged, m_stack, &QStackedWidget::setCurrentIndex);
    connect(m_list, &QListWidget::currentRowChanged, this, &SettingsDialog::pageChanged);

    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Apply | QDialogButtonBox::Cancel);
    m_applyButton = box->button(QDialogButtonBox::Apply);
    connect(box, &QDialogButtonBox::accepted, this, [this] {
        apply();
        accept();
    });
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_applyButton, &QPushButton::clicked, this, &SettingsDialog::apply);

    auto *body = new QHBoxLayout;
    body->addWidget(m_list);
    body->addWidget(m_stack, 1);
    auto *lay = new QVBoxLayout(this);
    lay->addLayout(body, 1);
    lay->addWidget(box);

    connect(m_general, &GeneralPage::changed, this, &SettingsDialog::updateButtons);
    connect(m_appearance, &AppearancePage::changed, this, &SettingsDialog::updateButtons);
    connect(m_notify, &NotificationPage::changed, this, &SettingsDialog::updateButtons);
    connect(m_privacy, &PrivacyPage::changed, this, &SettingsDialog::updateButtons);

    resize(760, 560);
    m_list->setCurrentRow(0);
    updateButtons();
}

Appearance SettingsDialog::appearance() const
{
    Appearance a = m_appearance->appearance();
    m_general->applyTo(a);
    return a;
}

NotificationSettings SettingsDialog::notifications() const
{
    NotificationSettings n = m_notify->settings();
    m_general->applyTo(n);
    m_privacy->applyTo(n);
    return n;
}

void SettingsDialog::showPage(Page page)
{
    m_list->setCurrentRow(int(page));
}

void SettingsDialog::updateButtons()
{
    m_applyButton->setEnabled(appearance() != m_initialAppearance || notifications() != m_initialNotify);
}

void SettingsDialog::apply()
{
    m_initialAppearance = appearance();
    m_initialNotify = notifications();
    updateButtons();
    emit applied(m_initialAppearance, m_initialNotify);
}
