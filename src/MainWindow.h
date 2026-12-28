#pragma once

#include "Appearance.h"
#include "AppLockSettings.h"
#include "Backends.h"
#include "Accounts.h"
#include "Conversations.h"
#include "HistoryStore.h"
#include "MediaGallery.h"
#include "Model.h"
#include "NotificationSettings.h"
#include "GroupDialog.h"
#include "SafetyNumber.h"
#include "VoiceRecorder.h"
#include "SignalCli.h"

#include <QHash>
#include <QMap>
#include <QJsonArray>
#include <QMainWindow>
#include <QMediaPlayer>
#include <QNetworkAccessManager>
#include <QIcon>
#include <QPixmap>
#include <QPointer>
#include <QToolButton>
#include "MessageInput.h"
#include <QSet>
#include <QTimer>
#include <QTemporaryDir>
#include <functional>
#include <memory>

class ChatView;
class AccountsDialog;
class LockDialog;
class QFrame;
class EmojiPicker;
class GiphyPicker;
class MessageInput;
class ProfilePage;
class SettingsDialog;
class Notifier;
class SoundPlayer;
class QAction;
class QMenu;
class QSystemTrayIcon;
class QCloseEvent;
class QKeyEvent;
class QDragEnterEvent;
class QDropEvent;
class QEvent;
class QShowEvent;
class QLabel;
class QLineEdit;
class QMimeData;
class QNetworkReply;
class QAudioOutput;
class SpellChecker;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QToolButton;
class QProgressBar;
class QWidget;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    MainWindow();
    ~MainWindow() override;

    // Queue files for the next message (attach button, drag & drop, paste).
    void addPendingFiles(const QStringList &files);
    // Local per-chat mute (signal-cli does not report mute state): no notification, no sound.
    void setMuted(const QString &key, bool muted);
    // --- contact management (block, message requests, search)
    void setBlocked(const QString &key, bool blocked); // signal-cli "block" / "unblock" + local state
    void removeConversation(const QString &key);       // without confirmation (deleteConversation asks)
    void blockContact(const QString &key);             // asks, then setBlocked(key, true)
    void openMessageRequests();                        // accept / decline / block hidden contacts

    // Closing the window hides it to the tray only if the tray icon is really there and enabled.
    static bool shouldHideOnClose(bool trayVisible, bool closeToTray, bool quitting);
    static bool shouldStartMinimizedInTray(bool trayVisible, bool startMinimizedInTray);
    void showAtStartup();
    void showAndActivate();

protected:
    void closeEvent(QCloseEvent *e) override;
    void showEvent(QShowEvent *e) override;
    bool event(QEvent *event) override;
    void keyPressEvent(QKeyEvent *e) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dropEvent(QDropEvent *e) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void positionExpandButton();
    void updateSendButton();
    void stepConversation(int delta);
    void showSavedToast(const QString &path); // "Attachment saved · Show in folder"
    void positionSavedToast();

private slots:
    void initialise();
    void onEnvelope(const QJsonObject &env);
    void onEnvelopeFrom(const QString &accountKey, const QJsonObject &env);
    void onEnvelopeNow(const QJsonObject &env, const QString &accountKey = QString()); // the actual handling of one envelope
    // Catch-up staging: while the backlog arrives, incoming messages are collected and then
    // processed newest first (the open chat first), so what is current shows up first. All other
    // envelopes (reactions, edits, deletes, receipts ...) follow in their original order.
    bool stageEnvelope(const QJsonObject &env, const QString &accountKey); // true: taken over, false: handle it right away
    void processStaged();
    void flushStaged(); // everything staged and queued is handled now (before quitting / reconnecting)
    int stagedCount() const { return int(m_stagedMessages.size() + m_stagedOther.size()); }
    void updateBacklogTitle();
    void onSelectionChanged(QListWidgetItem *item);
    void sendMessage();
    void forwardMessage(int idx);
    void newConversation(const QString &accountKey = QString());
    void linkDevice();
    bool resetForFreshStart(); // after a re-link: old history file and account state go, an empty history is created
    void reconnect();
    void chooseExecutable();
    // Accounts menu: switch to a backend, or add an account there.
    void activateBackend(int kind);
    void addBackendAccount(int kind);
    void removeBackendAccount(int kind);
    void checkForUpdates();
    void showAbout();
    void changeHistoryProtection();
    bool finishHistoryRotation();
    void resumeBackendRotation();
    void backendRotationComplete(const QString &accountKey);
    void openSettings(int page = 0); // SettingsDialog::Page
    void applyAppearance(const Appearance &appearance);
    void applyNotifications(const NotificationSettings &notify);
    void syncSettingsDialog();
    void showComposerPicker();
    void configureGiphyApiKey();
    void quitApplication();
    void toggleWindow();
    void activateConversation(const QString &key);

private:
    // --- accounts and their backend processes
    // One session per configured account (signal or matrix). Every enabled account gets its
    // own backend process and its own encrypted history file.
    struct AccountSession {
        QString key;        // opaque account key: <backend>:<hash16>
        QString backend;    // "signal" | "matrix" | "irc"
        QString accountId;  // phone number / Matrix user id
        bool enabled = true;
        SignalCli *cli = nullptr;
        HistoryStore *store = nullptr;
        bool removing = false;
        int connectGen = 0;
        bool connected = false;
        QString status;     // "on", "off", "connecting", "connected", "offline", "error", "missing"
        QString statusText;
        QString version;        // signal-cli compatible version
        QString backendVersion;
        QString backendBuild;
        bool supportsPolls = false;
        bool supportsContacts = false;
        bool backlogStarted = false;
    };
    AccountSession *session(const QString &accountKey) const;
    AccountSession *sessionForConversation(const QString &chatKey) const;
    AccountSession *ensureSession(const Accounts::Entry &entry);
    void deleteSession(const QString &accountKey);
    QList<AccountSession *> sessions() const;
    QString primaryAccountKey(Backends::Kind kind) const;
    QString accountIdOfKey(const QString &accountKey) const;
    void refreshSessionStatus(AccountSession *s);
    // The client that runs a backend, the primary one, and the one the open chat needs.
    SignalCli &cliFor(Backends::Kind kind);
    SignalCli &cliForChat(const QString &key);
    SignalCli &cli();
    HistoryStore *storeFor(const QString &accountKey);
    HistoryStore *storeForChat(const QString &key);
    QString historyPath(const QString &accountKey = QString()) const;
    QString activeAccountKey() const;
    QString accountOf(Backends::Kind kind) const;
    int &connectGenOf(Backends::Kind kind);
    int &connectGenOfSession(AccountSession *s);
    QString accountOfChat(const QString &key) const;
    QString selfKeyForChat(const QString &key) const;
    // Crawls all configured accounts and fills the Account dialog data.
    QList<Accounts::Entry> accountEntriesWithStatus();
    // Connects the signals of one account client to this window.
    void wireSession(AccountSession *s);
    // Authenticates one account and starts its process. Other accounts keep running.
    void connectSession(AccountSession *s, bool verifyRotation = false);
    void connectBackend(Backends::Kind kind);
    void startBackends();
    bool ensureExecutable();
    void chooseBackend(Backends::Kind kind);
    void refreshAccountsMenu();
    void openAccountsDialog();
    void turnOffBackend(Backends::Kind which);
    void setBackendEnabled(Backends::Kind which, bool on);
    void enableAccount(const QString &accountKey, bool on);
    void addAccountForBackend(Backends::Kind kind);
    void removeAccountKey(const QString &accountKey);
    // Hides the Chat menu entries of a backend that is turned off.
    void updateChatMenuActions();
    // Fills New conversation, New group and Join group with one entry per account.
    void rebuildChatAccountMenus();
    // Drops every chat that belongs to a Matrix account (peer user id or `g:` + room
    // id) together with its stored messages and attachments.
    // Removing an account: stop the program, forget the account, delete its chats.
    void finishAccountRemoval(Backends::Kind kind, const QString &account);
    // The chats and attachments of one backend leave the local history.
    void forgetBackendHistory(Backends::Kind kind);
    void runBackendLogin(Backends::Kind kind, const QString &homeserver, const QString &user, const QString &password,
                         const QString &recoveryKey);
    void runIrcLogin(const QString &server, int port, bool tls, const QString &nick,
                     const QString &saslPassword, const QString &serverPassword, const QStringList &channels);
    void runXmppLogin(const QString &jid, const QString &server, const QString &password);
    void runTelegramLogin();
    void sendMessageWithPlaintext(bool allowPlaintext);
    void showCliProblem(const QString &title, const SignalCli::Result &r);
    void showUnsupportedBackend(const QString &reportedVersion);
    void connectAccount();
    void loadContactsAndGroups(AccountSession *s);
    // The group list of one backend; a Matrix group is listed by the Matrix client.
    void refreshGroups(std::function<void()> done = {}, AccountSession *session = nullptr);
    // Chat history the phone transferred while linking (synchronized start): replayed into
    // the local store once, silently (no unread counters, notifications or receipts). While
    // it runs a modal progress screen covers the window — like the official client — and
    // the chats appear only once the import finished.
    void startHistoryImportReplay(AccountSession *session = nullptr);
    void showImportScreen();
    void closeImportScreen();
    void finishHistoryImport(const QString &accountKey = QString());
    void fetchHistoryBatch(qint64 cursor, const QString &accountKey = QString());
    // Telegram keeps its history on the server. The first connection of an account imports
    // every chat once, behind the same progress screen as the Signal history transfer.
    void startTelegramHistoryImport(AccountSession *session = nullptr);
    void fetchTelegramHistoryBatch(const QString &accountKey);
    void finishTelegramHistoryImport(const QString &accountKey);
    void onHistoryEnvelope(const QJsonObject &env, const QString &accountKey = QString());
    void addHistoryMessage(const QString &key, Message m, const QString &title, bool group);
    void setConnected(bool connected);

    // --- encrypted history (Rust store)
    bool unlockHistory();
    void loadHistory(const QString &accountKey, const QJsonArray &records);
    int ensureSessionHistory(AccountSession *s, const QString &secret);
    int ensureSessionHistory(AccountSession *s) { return ensureSessionHistory(s, m_historySecret); }
    bool migrateLegacyHistory(const QString &secret, const QByteArray &chats);
    QJsonArray allRecords(const QString &accountKey = QString()) const;
    void persist(const QJsonObject &record);
    int rewriteHistory(const QString &accountKey = QString());
    void rewriteHistoryAsync(const QString &accountKey, std::function<void(int)> done = {});
    // A failed history write is never cosmetic: a rewrite that fails means a deletion
    // or disappearing-message expiry left the old ciphertext in the history file,
    // and a failed append loses the record entirely. Logs and warns the user.
    void handleHistoryWriteError(int rc);
    void learnName(const QString &key, const QString &name);
    void setNickname(const QString &key, const QString &nickname);
    void deleteConversation(const QString &key);
    bool isEmptyGhost(const Conversation &c) const;
    bool isHiddenChat(const Conversation &c) const;
    void pruneEmptyChats();
    void deleteMessage(int idx);
    bool removeMessage(const QString &key, qint64 timestamp);

    // --- model
    struct PendingSend {
        QString conversationKey;
        qint64 temporaryTimestamp = 0;
        Message message;
        bool echoReceived = false;
    };
    void finalizePendingSend(const QString &id, qint64 timestamp, const Message *echo = nullptr);
    void removePendingPreview(const PendingSend &pending);
    Conversation conv(const QString &key, const QString &title = QString(), bool group = false);
    QString resolveKey(const QString &id) const;
    bool isNoteToSelf(const QString &key) const; // key is our own account: the "Note to Self" chat
    QString displayName(const QString &key) const;
    void openMentionChat(const QString &id);
    QString effectiveAuthor(const Conversation &c, const Message &m) const;
    bool authorMatches(const Conversation &c, const Message &m, const QStringList &authors) const;
    int findMessage(const Conversation &c, qint64 ts, const QStringList &authors) const;
    // Author keys with the aliases resolved: the core matches exactly (see authorMatches).
    QStringList resolvedAuthors(const QStringList &authors) const;
    bool addMessage(const QString &key, Message m, const QString &title = QString(), bool group = false);
    bool applyReaction(const QString &key, qint64 ts, const QStringList &authors, const QString &reactor,
                       const QString &emoji);
    // --- Feature gates per backend (and backend version where needed)
    bool supportsTelegramMessageActions() const; // corvus-gram 1.1.0+ edits, reacts and deletes for everyone
    bool supportsMatrixMessageActions() const; // corvus-matrix 1.3.0+ reactions
    bool supportsReactions() const;
    bool supportsEdits() const;
    bool supportsRemoteDelete() const;
    // Telegram addresses the original message timestamp even after edits;
    // Signal addresses the latest revision.
    qint64 targetTimestampForMessage(const QString &key, const Message &m) const;
    // --- Polls (like the official clients): vote by click, the author can end the poll early
    bool supportsPolls() const; // corvus-cli version that knows the sendPoll* JSON-RPC methods
    bool supportsContacts() const; // corvus-cli 1.5.0+ can send contact cards
    void showAttachMenu();      // ➕ button: the official clients' attach menu (photos, files, contacts, polls)
    void sendContactCard();     // "Contact": pick a contact and send a contact card message
    void openContactChat(int idx); // click on a contact card: open the chat with that contact
    void createPoll();          // "Poll" action of the ➕ menu: "New poll" dialog for the open conversation
    void sendPollVote(int idx, int optionIndex); // click on an option row of the poll
    void sendPollTerminate(int idx);             // "End poll" (author only)
    void showPollVotes(int idx);                 // "View votes…": who voted for what
    bool applyPollVote(const QString &key, qint64 targetTs, const QStringList &authors, const QString &voter,
                       const QList<int> &optionIndexes, int voteCount, qint64 voteTs);
    bool applyPollTerminate(const QString &key, qint64 targetTs, const QStringList &authors);
    // --- Pinned messages (banner at the top of the chat, like in the official clients)
    QList<PinInfo> activePins(const QString &key) const; // pins that have not expired yet
    void sendPin(int idx, qint64 durationSeconds);          // durationSeconds: -1 = forever
    void sendUnpin(int idx);
    void sendUnpinFor(const PinInfo &pin);                  // unpin from the banner menu
    void showPinBannerMenu(const QPoint &globalPos);
    bool applyPin(const QString &key, qint64 targetTs, const QStringList &authors, const QString &by,
                  qint64 durationSeconds, qint64 pinnedAtMs);
    void applyUnpin(const QString &key, qint64 targetTs, const QStringList &authors);
    void pruneExpiredPins();                                // timer: drop pins whose duration ran out
    void setArchived(const QString &key, bool archived);
    void editExpiration(const QString &key);
    // --- Groups
    void newGroup(const QString &accountKey = QString());              // Chat > New group > Signal > account
    void joinGroupByLink(const QString &accountKey = QString());       // Chat > Join group > Signal > account
    void newMatrixConversation(const QString &accountKey = QString()); // Chat > New conversation > Matrix > account
    void newMatrixGroup(const QString &accountKey = QString());        // Chat > New group > Matrix > account
    void joinMatrixGroup(const QString &accountKey = QString());       // Chat > Join group > Matrix > account
    void newIrcConversation(const QString &accountKey = QString());    // Chat > New conversation > IRC > account
    void joinIrcChannel(const QString &accountKey = QString());        // Chat > Join group > IRC > account
    void joinIrcChannelByName(const QString &accountKey, const QString &channel, const QString &key = QString());
    void openIrcChannel(const QString &accountKey, const QString &channel);
    void leaveIrcChannel(const QString &key);                          // right click on an IRC channel → Leave channel
    void leaveIrcChannelNow(const QString &key, const QString &reason = QString());
    void openIrcChannelSettings(const QString &key);                   // right click on an IRC channel → Group settings …
    void setIrcTopic(const QString &key, const QString &topic);
    QString ircChannelKey(const QString &accountKey, const QString &channel) const;
    void newXmppConversation(const QString &accountKey = QString());     // Chat > New conversation > XMPP > account
    void newXmppGroup(const QString &accountKey = QString());            // Chat > New group > XMPP > account
    void joinXmppRoom(const QString &accountKey = QString());           // Chat > Join group > XMPP > account
    void openXmppRoom(const QString &accountKey, const QString &room);
    void leaveXmppRoom(const QString &key);                             // right click on an XMPP room → Leave room
    void leaveXmppRoomNow(const QString &key);
    // Telegram: cloud chats, groups and attachments (secret chats are not supported).
    void newTelegramConversation(const QString &accountKey = QString());
    void newTelegramGroup(const QString &accountKey = QString());
    void joinTelegramRoom(const QString &accountKey = QString());
    void openTelegramRoom(const QString &accountKey, const QString &room);
    void leaveTelegramRoom(const QString &key);
    void loadTelegramHistory(const QString &key);
    void finishTelegramLogin(const QString &accountId);
    void openIrcConversationKey(const QString &key, const QString &title, bool group);
    void sendIrcConversationMessage(const QString &key, const QString &title, bool group, const QString &text);
    bool handleIrcCommand(const QString &text);
    void openMatrixGroup(const QString &roomId, const QString &accountKey = QString()); // opens a room the backend just created or joined
    void inviteToGroup(const QString &key);      // right click on a Matrix group → Invite …
    // Device verification: Corvus starts the flow and follows it with a dialog.
    void verifyMatrixDevice();
    void onBackendVerification(const QJsonObject &update);
    void closeLeftGroup(const QString &key);
    void openGroupSettings(const QString &key);   // Signal: members, permissions, invite link, leave
    void openMatrixGroupSettings(const QString &key); // Matrix: name, topic, members, leave
    // Title of a group chat: the name from the backend, else the one it already has.
    QString groupTitleFor(const QString &key, const QString &fromMessage);
    QList<GroupDialog::Contact> groupContacts(const QString &accountKey = QString()) const;   // people to pick members from
    QString memberName(const QString &id) const;
    // Avatars next to the messages of other members in a group chat, and the menu behind them.
    QPixmap memberAvatar(const QString &authorKey, const QString &name);
    void requestMemberAvatar(const QString &key);
    void showMemberMenu(const QString &authorKey);
    // "View profile …": the profile of a contact or group member, as the backend knows it.
    void showContactProfile(const QString &key);
    void ensureContactConversation(const QString &key);
    void editNickname(const QString &key);
    void addMemberToOtherGroup(const QString &groupKey, const QString &key, const QString &id);
    // One "updateGroup" call that changes a single member (member / admin / removeAdmin / removeMember).
    void updateGroupMember(const QString &groupKey, const QString &param, const QString &id, const QString &failure);

    // --- Voice messages (mic button next to the attach button)
    void startVoiceRecording();
    void stopVoiceRecording(bool sendWhenDone); // sendWhenDone: send it right away, else attach it
    void cancelVoiceRecording();
    void onVoiceRecorded(const QString &path, qint64 durationMs);
    void updateRecordingUi();
    bool allVoiceNotes(const QStringList &files) const;
    void openGroupInvitations();                  // accept / decline open invitations
    void updateInvitations(const QString &accountKey, const QList<GroupInfo::Info> &invitations);
    // Matrix invitations: shown as a chat with the invitation and two buttons.
    void updateMatrixInviteBar();
    void acceptMatrixInvite(const QString &key);
    void declineMatrixInvite(const QString &key);
    void showSafetyNumber(const QString &key); // "View safety number …": check / mark the contact as verified

    // --- "safety number changed" notice
    // The safety number last seen for a contact is remembered (QSettings, per account). When
    // signal-cli reports a different one, or marks the key as untrusted, the chat gets a warning
    // bar until the user verifies the contact or dismisses it.
    struct SafetyChange {
        QString recipient; // key the remembered number is stored under
        QString digits;    // the new safety number
        bool blocked = false; // signal-cli refuses to send until it is verified
    };
    // convKey empty: all contacts. Otherwise that one 1:1 chat (throttled unless `force`).
    void checkIdentities(const QString &convKey = QString(), bool force = false);
    void handleIdentities(const QList<SafetyNumber::Identity> &all, bool force, const QString &accountKey);
    void checkSendResults(const QJsonValue &sendResult);
    QString conversationForIdentity(const SafetyNumber::Identity &id, const QString &accountKey) const;
    void flagSafetyChange(const QString &convKey, const SafetyChange &change);
    void dismissSafetyChange(const QString &convKey);
    void onSafetyVerified(const QString &convKey, const QString &recipient, const QString &digits);
    void setKnownSafetyNumber(const QString &convKey, const QString &recipient, const QString &digits);
    void loadKnownSafetyNumbers(const QString &accountKey);
    void updateSafetyBar();
    void setExpiration(const QString &key, int seconds);
    void startIncomingExpirationTimers(const QString &key);
    void expireMessages();

    // --- app lock (Settings → Privacy → App lock)
    bool confirmLockPassword();
    void setAppLockEnabled(bool enabled);
    void setAppLockTimeout(int seconds);
    void changeAppLockPassword();
    void setDuressPassword();
    void removeDuressPassword();
    void armAutoLock();
    void lockOnEscape(); // Shift+Esc in the focused window locks at once
    void lockNow();
    bool promptUnlock();
    void performDuressWipe();

    // --- notifications, sound, tray
    void applyNotificationSettings();
    void updateTray();
    void applyTheme(); // icons and chat colours follow a light / dark theme switch while running
    void refreshIcons(); // window and tray icon in the current variant (Settings → Appearance)
    void alertIncoming(const QString &key, const Message &m);
    void alertIncomingNow(const QString &key, const Message &m); // the notification and sound itself
    // Catch-up: after a (re)connect corvus-cli delivers everything that arrived while Corvus was
    // not running. That backlog is handled quietly and cheaply (one summary notification, a
    // coalesced chat list, thumbnails of the open chat first) until the stream has been idle.
    void beginCatchUp();
    void endCatchUp();
    void installInputWatcher();
    qint64 m_lastInputMs = 0; // last keyboard/mouse input inside this window
    bool userIsLooking() const; // window really in front of the user (not just "active" while covered)
    void openConversation(const QString &key);
    void focusComposer(); // put the keyboard focus into the message field (deferred)

    // --- list / view
    void refreshList();
    void rebuildList(); // the actual (expensive) rebuild behind refreshList()
    void scheduleConversationRefresh(const QString &key); // showConversation(true), coalesced
    void updateConversationRow(const QString &key);
    // Avatars in the chat list (signal-cli getAvatar, cached in memory only).
    QIcon avatarIcon(const Conversation &c) const;
    void fetchMissingAvatars();
    void fetchAvatar(const QString &key);
    void refreshAvatar(const QString &key);   // re-fetch (throttled), e.g. after a message from that contact
    void applyAvatarToList(const QString &key);
    bool avatarsWanted() const;
    QPixmap avatarPixmap(const Conversation &c) const;
    void showConversation(bool keepScroll = false);
    void updateMemberList();
    void toggleMemberList();
    void showMemberListMenu(const QPoint &pos);
    void openMessageSearch();
    void closeMessageSearch();
    // Chat search above the list: hidden by default, revealed only via the File menu
    // entry ("Search chats …", Ctrl+K); the entry and Ctrl+K are a switch — pressing
    // them again, or Esc, hides it and resets the filter.
    void showContactSearch();
    void hideContactSearch();
    void toggleContactSearch();
    void updateMessageSearch(bool selectFirst = false);
    void navigateMessageSearch(bool backwards);
    void updateReplyBar();
    void updateAttachBar();
    void updateMentionSuggestions();
    void hideMentionSuggestions();
    void acceptMention(QListWidgetItem *item);
    void updateDraftLinkPreview();
    void queueReadReceipt(const QString &key, qint64 timestamp, const QString &author, bool viewOnce);
    void flushPendingReadReceipts(const QString &key);
    void enqueuePendingReadSync(const QString &key, qint64 timestamp, const QString &author);
    void schedulePendingReadSyncs(const QString &key, int delayMs = 250);
    void flushPendingReadSyncs(const QString &key);
    void applyReceipt(const QString &key, qint64 timestamp, int status,
                      const QString &recipientKey, qint64 receiptTimeMs);
    void showMessageDetails(int idx);
    void applyTyping(const QString &key, const QString &sender, bool started);
    void updateTypingIndicator();
    void updateLocalTypingState();
    void sendTypingStatus(const QString &key, bool stop);
    void stopLocalTyping();
    void refreshLinkPreviewBar();
    void requestLinkPreviewPage(const QString &url, int redirects, quint64 generation);
    void requestLinkPreviewImage(const QString &url, const QString &previewUrl, int redirects, quint64 generation);
    // Resolves the host first and only fetches when every address is public
    // (link previews must not be pointed at loopback/private/link-local hosts).
    void requestPreviewUrlResolved(const QString &url, int redirects, quint64 generation,
                                   bool image, const QString &previewUrl);
    void fetchLinkPreviewThumbnail(const QString &key, qint64 ts, const QString &author, int attempt = 0);
    void fetchContactAvatar(const QString &key, qint64 ts, const QString &author, int attempt = 0);
    void finishPendingLinkPreviewSend();

    // --- actions on messages
    void startReply(int idx);
    void startEdit(int idx);
    void editLastMessage();
    void cancelEdit(bool restoreDraft = true);
    // Per-conversation drafts: whatever is typed / quoted / attached in the composer
    // belongs to the conversation it was written in.
    void saveDraft(const QString &key);
    void loadDraft(const QString &key);
    void switchConversation(const QString &key);
    void sendEdit(const QString &text, const QJsonArray &textStyles = {},
                  const QList<MentionRange> &mentions = {});
    // Applies an edit (own or received). author = who must have written the message.
    bool applyDelete(const QString &key, qint64 targetTs, const QStringList &authors);
    bool applyEdit(const QString &key, qint64 targetTs, const QStringList &authors, const QString &text, qint64 newTs,
                   const QList<TextStyleRange> &textStyles = {}, const QList<MentionRange> &mentions = {});
    void updateEditBar();
    void sendReaction(int idx, const QString &emoji);
    void addRecipient(QJsonObject &params, const Conversation &c) const;
    void fetchThumbnails(const QString &key, qint64 ts, const QString &author, int attempt = 0);
    void onAttachmentDownloaded(const QString &id);
    void scanDownloadedAttachments();
    // Thumbnail transfers go through a small queue: only a few getAttachment calls are in
    // flight at once, the open chat first, the rest only after the catch-up is over.
    void enqueueThumbCall(const QString &key, const QString &method, const QJsonObject &params,
                          SignalCli::Callback cb);
    void pumpThumbQueue();
    struct DecodedThumb {
        bool ok = false;
        QSize size;
        QByteArray thumb;
        QByteArray raw; // only when no thumbnail could be made
    };
    // base64 decoding, image decoding and scaling happen on a worker thread; `done` runs on the GUI thread.
    void decodeThumbnailAsync(const QString &encoded, std::function<void(const DecodedThumb &)> done);
    void fetchRequestAttachments(const QString &key);
    // Asks the backend to download an attachment it parked (F4) — only for chats that are not
    // an open message request; those wait for the explicit accept (fetchRequestAttachments).
    void downloadParkedAttachment(const QString &key, const QString &id,
                                  std::function<void(const QJsonValue &, const QString &)> cb);
    void deleteAttachmentFiles(const QList<Attachment> &attachments, const QString &key = QString());
    void loadAnimatedAttachment(int messageIndex, int attachmentIndex);
    void fetchAttachmentData(const QString &key, const Attachment &att,
                             std::function<void(const QByteArray &, const QString &)> cb);
    struct ForwardOperation {
        QString sourceKey;
        Message source;
        QStringList destinations;
        QString note;
        QString stageDir;
        QList<QByteArray> attachmentData;
        QStringList stagedPaths;
    };
    void fetchForwardAttachment(const std::shared_ptr<ForwardOperation> &operation, int index);
    void sendForwardedMessage(const std::shared_ptr<ForwardOperation> &operation);
    void consumeViewOnce(const QString &key, qint64 timestamp, const QString &author, bool expired = false);
    void openAttachment(int msgIdx, int attIdx);
    void toggleAudioAttachment(int msgIdx, int attIdx);
    void updateAudioPlaybackView();
    void downloadAndSendGif(const QString &conversationKey, const QUrl &url, const QUrl &sentAnalyticsUrl);
    void sendSticker(const QString &packId, int stickerId, const QByteArray &imageData);
    void registerGiphyAnalytics(const QUrl &url);
    void saveAttachment(int msgIdx, int attIdx);
    void openMediaGallery(const QString &key);
    // Files or an image (e.g. a screenshot) from drag & drop / the clipboard -> pending attachments.
    bool attachFromMimeData(const QMimeData *md);
    void sendProfileUpdate(const QJsonObject &params, const QString &successMessage,
                           const std::function<void()> &onSuccess = {});
    // Accounts → <protocol> → <account> → Profile …: the profile window of one backend account.
    void openProfile(Backends::Kind kind, const QString &accountKey = QString());
    void loadSignalUsername(); // username, display name and avatar of the Signal account
    void loadOwnAvatar();
    void applySignalUsername(const QString &username);
    void loadBackendProfile(Backends::Kind kind); // display name and avatar of a Matrix or XMPP account
    void sendBackendProfileUpdate(Backends::Kind kind, const QJsonObject &params,
                                  const QString &successMessage,
                                  const std::function<void()> &onSuccess = {});
    void reportProfileStatus(const QString &message, bool error);

    QPointer<AccountsDialog> m_accountsDialog;
    QPointer<SettingsDialog> m_settings;
    QPointer<ProfilePage> m_profilePage;
    QFrame *m_mentionPopup = nullptr;
    QListWidget *m_mentionList = nullptr;
    int m_mentionStart = -1;
    int m_mentionEnd = -1;

    // One process per backend, and all can run at the same time. m_cli is the Signal
    // backend, m_matrixCli the Matrix one and m_ircCli the IRC one. A chat says which
    // backend owns it through its key (Backends::kindOfConversation).
    SignalCli m_cli;
    SignalCli m_matrixCli;
    SignalCli m_ircCli;
    SignalCli m_xmppCli;
    SignalCli m_telegramCli;
    QString m_matrixAccount; // the account of the Matrix backend
    QString m_ircAccount;    // the account of the IRC backend
    QString m_xmppAccount;   // the account of the XMPP backend
    QString m_telegramAccount; // the account of the Telegram backend
    HistoryStore m_store;
    QHash<QString, AccountSession *> m_sessions;
    QStringList m_sessionOrder;
    QString m_activeAccountKey;
    // The secret the history was unlocked with (keychain entry or passphrase); every
    // corvus-cli process gets it, so the backend's data opens with the same unlock.
    // m_prevCliSecret holds the secret that was just replaced, until corvus-cli's keyring
    // has been re-wrapped under the new one.
    QString m_historySecret;
    QString m_prevCliSecret;
    QStringList m_pendingRekey;
    AppLockSettings m_appLock;
    QTimer m_lockTimer; // single shot: locks after the chosen time in the background
    bool m_locked = false;
    bool m_lockPromptOpen = false;
    bool m_wiping = false;
    bool m_initialisePending = false; // startup was deferred until the app is unlocked
    QNetworkAccessManager m_nam;
    QPointer<QNetworkReply> m_linkPreviewReply;
    QPointer<QNetworkReply> m_linkPreviewImageReply;
    LinkPreview m_draftLinkPreview;
    QString m_previewRequestedUrl;
    QString m_previewRequestedText;
    QString m_dismissedPreviewUrl;
    QString m_pendingPreviewSendText;
    quint64 m_linkPreviewGeneration = 0;
    bool m_linkPreviewLoading = false;
    bool m_sendAfterLinkPreview = false;
    QMediaPlayer *m_audioPlayer = nullptr;
    QAudioOutput *m_audioOutput = nullptr;
    QUrl m_pendingGifAnalyticsUrl;

    Conversations m_convs; // the chats; owned by the Rust core, read as snapshots
    QHash<QString, QStringList> m_groupMembers; // group conversation -> current member identities
    QHash<QString, GroupInfo::Info> m_groupInfos; // group conversation -> last listGroups data (admins, permissions)
    QHash<QString, QString> m_knownSafety;         // recipient -> safety number (digits) last seen / accepted
    QString m_knownSafetyAccount;                  // account m_knownSafety was loaded for
    QHash<QString, SafetyChange> m_safetyChanged;  // conversation key -> unacknowledged change
    QHash<QString, qint64> m_identityCheckedMs;    // conversation key -> last check (throttle)
    QWidget *m_safetyBar = nullptr;
    VoiceRecorder *m_recorder = nullptr;
    QWidget *m_recordBar = nullptr;
    QLabel *m_recordDot = nullptr;
    QLabel *m_recordTime = nullptr;
    QToolButton *m_micBtn = nullptr;
    QTimer *m_recordBlink = nullptr;
    QString m_recordKey;                    // chat the running recording belongs to
    bool m_recordSendWhenDone = false;
    bool m_composerConnected = false;
    QHash<QString, qint64> m_voiceFiles;    // recorded, not yet sent files -> duration in ms
    QAction *m_invitesAction = nullptr;
    // The Chat submenus that offer one entry per account, hidden while the backend is off.
    QMenu *m_newConversationMenu = nullptr;
    QMenu *m_newGroupMenu = nullptr;
    QMenu *m_joinGroupMenu = nullptr;
    QList<GroupInfo::Info> m_invitations;          // groups we are invited to but have not joined
    QHash<QString, QList<GroupInfo::Info>> m_invitationsByAccount; // account key -> invitations
    QString m_profileAccountKey;                   // account whose profile dialog is open
    QHash<QString, GroupInfo::Info> m_matrixInvites; // "g:<room>" of open Matrix invitations
    QWidget *m_matrixInviteBar = nullptr;
    QLabel *m_matrixInviteLabel = nullptr;
    QLabel *m_matrixInviteStatus = nullptr;
    QPushButton *m_matrixInviteAccept = nullptr;
    QPushButton *m_matrixInviteDecline = nullptr;
    QString m_matrixInviteShownKey;
    QLabel *m_safetyLabel = nullptr;
    QHash<QString, PendingSend> m_pendingSends; // visible previews until signal-cli confirms the send
    QHash<QString, QString> m_alias; // uuid -> number
    QHash<QString, QString> m_contactNames; // key -> contact name from signal-cli
    QHash<QString, QString> m_profileNames; // number or UUID -> profile name (contacts, non-contact group members, envelopes)
    QHash<QString, QString> m_contacts;      // address book from listContacts: key -> display name
    QHash<QString, bool> m_phoneArchived;    // contacts' archived flag as the phone reports it
    QSet<QString> m_newChats;                // created this run before the first contact list arrived
    QHash<QString, QString> m_hiddenContacts; // isHidden contacts from listContacts: key -> name
    QSet<QString> m_declined;                // declined message requests (persisted, outlives the chat)
    QSet<QString> m_leftGroups;              // "g:<id>" of groups the backend lists and we are not in
    QSet<QString> m_unlistedGroups;          // member groups that the phone's group list does not have
    QString m_current;
    QString m_localTypingKey;
    bool m_loadingDraft = false;
    QHash<QString, QHash<qint64, QString>> m_pendingReadReceipts; // conversation -> timestamp -> author
    QHash<QString, QMap<qint64, QString>> m_pendingReadSyncs; // bounded queue for linked-device sync
    int m_pendingReadSyncCount = 0;
    bool m_readSyncInFlight = false;
    int m_readSyncRetryDelayMs = 10000;
    QTimer m_readSyncTimer;
    QString m_readSyncScheduledKey;
    QHash<QString, QHash<QString, qint64>> m_typingUntil; // conversation -> peer -> expiration ms
    QString m_account; // account id of the active session (kept for the widgets)
    Backends::Kind m_backend = Backends::Kind::Signal; // backend of the active session
    QMenu *m_accountsMenu = nullptr;
    QString m_version; // the signal-cli version corvus-cli is compatible with, e.g. "0.14.9"
    QString m_backendVersion; // version of the backend itself, e.g. "0.1.0"
    QString m_backendBuild;   // corvus-cli: commit of the build ("4d76022"), empty if it does not say
    QString backendDescription() const;
    QString m_historyProtectionMode;
    bool m_showArchived = false;
    int m_connectGen = 0; // invalidates callbacks of an older connect attempt
    int m_matrixConnectGen = 0; // the same for the Matrix backend
    int m_ircConnectGen = 0;    // the same for the IRC backend
    int m_xmppConnectGen = 0;   // the same for the XMPP backend
    int m_telegramConnectGen = 0; // the same for the Telegram backend
    QSet<QString> m_telegramHistoryLoaded; // Telegram chats whose server history was fetched
    QSet<QString> m_telegramFullyImported; // Telegram accounts whose full history is imported
    bool m_ircLiteralSend = false; // a /msg or /query send must not be parsed as a command again
    Appearance m_appearance;
    NotificationSettings m_notify;
    SoundPlayer *m_sound = nullptr;
    Notifier *m_notifier = nullptr;
    QSystemTrayIcon *m_tray = nullptr;
    QMenu *m_trayMenu = nullptr;
    bool m_quitting = false;
    bool m_restoreMaximized = false;
    bool m_restoreFullScreen = false;
    qint64 m_lastSoundMs = 0;
    // catch-up state (see beginCatchUp)
    bool m_catchingUp = false;
    bool m_backlogShown = false; // the title shows the backlog counter
    struct StagedEnvelope {
        QJsonObject env;
        QString key;          // conversation, only used to put the open chat first
        QString accountKey;   // account the envelope came from
        qint64 arrivalMs = 0; // when it arrived; decides the position in the chat, not the processing order
    };
    QList<StagedEnvelope> m_stagedMessages;
    QList<StagedEnvelope> m_stagedOther;
    QTimer m_stageTimer;          // single shot: start / continue processing the staged envelopes
    bool m_stageRunning = false;  // processing has begun (the arrival has quieted down)
    bool m_stageSortDirty = false;
    QString m_stageSortedFor;     // open chat the staged messages were sorted for
    qint64 m_stageFirstMs = 0;    // arrival of the first staged envelope
    qint64 m_stageLastMs = 0;     // arrival of the last one
    qint64 m_arrivalClock = 0;    // strictly increasing arrival stamps (0: not initialised for this catch-up)
    qint64 m_envArrivalMs = 0;    // set while a staged envelope is replayed: its stamp for addMessage()
    qint64 m_connectedAtMs = 0;
    QTimer m_catchUpTimer;       // single shot: fires when no envelope arrived for a while
    QTimer m_refreshListTimer;   // single shot: coalesced refreshList() during the catch-up
    int m_catchUpAlerts = 0;     // messages that would have alerted during the catch-up
    int m_trayUnread = -1;
    QString m_audioKey;
    qint64 m_audioMessageTs = 0;
    int m_audioAttachmentIndex = -1;
    bool m_audioLoading = false;
    qint64 m_audioPositionMs = 0;
    qint64 m_audioDurationMs = 0;

    // The modal progress screen shown while the transferred history is replayed (like the
    // official client's loading screen: no chat is usable before it finished).
    QDialog *m_importScreen = nullptr;
    QLabel *m_importText = nullptr;
    QProgressBar *m_importBar = nullptr;
    bool m_importActive = false;
    bool m_importTelegram = false;
    qint64 m_importTotal = 0;
    qint64 m_importDone = 0;
    qint64 m_importChatsTotal = 0;
    qint64 m_importChatsDone = 0;
    qint64 m_importMessagesDone = 0;
    // During the replay the O(n) findMessage scan per message would make the import O(n²);
    // this set answers the "already in the local history?" check in constant time.
    QHash<QString, QHash<qint64, QStringList>> m_importSeen;

    struct Draft {
        QString text;
        QString richText;
        QList<MentionRange> mentions;
        int cursor = 0;
        Quote reply;
        QStringList files;
        QUrl gifAnalyticsUrl;
        bool viewOnce = false;
    };
    QHash<QString, Draft> m_drafts; // conversation key -> unsent composer state

    Quote m_replyQuote;
    // Message being edited (original timestamp + conversation); m_editKey empty = not editing.
    QString m_editKey;
    qint64 m_editTs = 0;
    QString m_editDraft; // what was typed before editing started
    QString m_editDraftRichText;
    bool m_editExpandedInput = false; // the edit expanded the field itself (multi-line) and collapses it again
    QStringList m_pendingFiles;
    QSet<QString> m_thumbPending;
    struct ThumbJob {
        QString key;
        QString method;
        QJsonObject params;
        SignalCli::Callback cb;
    };
    QList<ThumbJob> m_thumbQueue;
    int m_thumbInFlight = 0;
    int m_thumbGen = 0; // bumped when the queue is reset (account removed)
    QSet<QString> m_downloadedIds; // attachments the backend finished; scanned once per interval
    QTimer m_downloadedScanTimer;
    bool m_convRefreshQueued = false;
    QString m_convRefreshKey;
    QSet<QString> m_gifPending;
    QSet<QString> m_viewOnceOpening;
    QHash<QString, QPixmap> m_avatars;   // conversation key -> circular avatar (64 px)
    QSet<QString> m_memberAvatarKeys;    // group members whose picture is wanted (they may have no chat)
    QHash<QString, QPixmap> m_placeholderAvatars; // "key\nname" -> letter avatar, painted often
    QSet<QString> m_avatarTried;         // already requested since the last (re)connect
    int m_avatarInFlight = 0;
    QSet<QString> m_avatarBusy;                 // requests currently running (per conversation)
    QHash<QString, QByteArray> m_avatarDigest;  // conversation key -> hash of the picture last shown
    QHash<QString, qint64> m_avatarFetchedMs;   // conversation key -> time of the last request
    QTimer m_avatarRefreshTimer;                // re-checks all avatars from time to time
    std::function<void(const QString &)> m_pickAction;
    QTemporaryDir m_tmp;
    QPointer<MediaGalleryDialog> m_gallery;
    QString m_galleryKey;
    QTimer m_expirationTimer;
    QTimer m_pinExpiryTimer;                    // drops expired pins from every conversation
    QTimer m_localTypingTimer;
    QTimer m_typingIdleTimer;
    QTimer m_typingSweepTimer;
    QPointer<QWidget> m_savedToast;
    QString m_savedToastPath;
    QTimer m_savedToastTimer;
    QTimer m_expandHoverTimer;                  // polls the mouse for the expand handle, only while it is in the right panel

    QListWidget *m_list;
    QLineEdit *m_contactSearch = nullptr; // filters the chat list, finds address book contacts
    class QComboBox *m_accountFilter = nullptr; // chat list filter: all accounts or one
    QAction *m_contactSearchAction = nullptr; // File menu entry: toggles m_contactSearch, text follows the state
    QLabel *m_title;
    QLabel *m_typingLabel = nullptr;
    QToolButton *m_memberToggle = nullptr;
    QWidget *m_memberPanel = nullptr;
    QListWidget *m_memberList = nullptr;
    bool m_memberListVisible = false;
    ChatView *m_view = nullptr;
    QWidget *m_searchBar;
    QLineEdit *m_searchEdit;
    QLabel *m_searchCount;
    QList<int> m_searchResults;
    int m_searchPosition = -1;
    QWidget *m_editBar;
    QLabel *m_editLabel;
    QWidget *m_replyBar;
    QLabel *m_replyLabel;
    QWidget *m_attachBar;
    QLabel *m_attachLabel;
    QLabel *m_attachThumb;
    QWidget *m_linkPreviewBar = nullptr;
    QLabel *m_linkPreviewImageLabel = nullptr;
    QLabel *m_linkPreviewTitleLabel = nullptr;
    QLabel *m_linkPreviewDescriptionLabel = nullptr;
    QLabel *m_linkPreviewUrlLabel = nullptr;
    QToolButton *m_linkPreviewCloseButton = nullptr;
    QPointer<MessageInput> m_input;
    SpellChecker *m_spell = nullptr; // spell checking for m_input (see Appearance::spellCheck)
    QToolButton *m_attachBtn;
    QToolButton *m_viewOnceBtn = nullptr;
    QToolButton *m_emojiBtn;
    QPointer<QToolButton> m_expandInputBtn;
    QPushButton *m_sendBtn;
    EmojiPicker *m_picker;
};
