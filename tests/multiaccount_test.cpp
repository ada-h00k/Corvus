// Several accounts of one protocol at the same time.
#include "Accounts.h"
#include "AccountsDialog.h"
#include "AppLockSettings.h"
#include "LockDialog.h"
#include "SettingsDialog.h"
#include "Backends.h"
#include "GroupDialog.h"
#include "HistoryStore.h"
#include "MainWindow.h"
#include "MessageInput.h"
#include "PassphraseDialog.h"
#include "SignalCli.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QTreeWidget>
#include <cstdio>
#include <memory>

static int g_failed = 0;
static QString g_inputText;
static bool g_removalFailed = false;
static bool g_changing = false;
static const QString kNewPassphrase = QStringLiteral("second-test-passphrase");
static const QString kTestPassphrase = QStringLiteral("test-passphrase-1");
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);              \
            ++g_failed;                                                                \
        }                                                                              \
    } while (0)

static void autoDialogs()
{
    QWidget *w = QApplication::activeModalWidget();
    if (!w) return;
    if (auto *lock = qobject_cast<LockDialog *>(w)) {
        auto *field = lock->findChild<QLineEdit *>();
        CHECK(field);
        if (field) field->setText(kTestPassphrase);
        lock->accept();
    } else if (auto *pd = qobject_cast<PassphraseDialog *>(w)) {
        const auto fields = pd->findChildren<QLineEdit *>();
        for (QLineEdit *e : fields)
            e->setText(g_changing && e != fields.first() ? kNewPassphrase : kTestPassphrase);
        pd->accept();
    } else if (auto *mb = qobject_cast<QMessageBox *>(w)) {
        if (mb->windowTitle() == QStringLiteral("Account removal failed")) g_removalFailed = true;
        if (g_changing && mb->windowTitle() == QStringLiteral("Chat history protection")) {
            for (QAbstractButton *button : mb->buttons()) {
                if (button->text() == QStringLiteral("Passphrase")) {
                    static_cast<QPushButton *>(button)->click();
                    return;
                }
            }
        }
        if (mb->windowTitle() == QStringLiteral("Protect chat history")) {
            for (QAbstractButton *button : mb->buttons()) {
                if (button->text() == QStringLiteral("Use a passphrase")) {
                    static_cast<QPushButton *>(button)->click();
                    return;
                }
            }
        }
        if (mb->windowTitle().startsWith(QStringLiteral("Remove ")) &&
            mb->windowTitle().endsWith(QStringLiteral(" account"))) {
            if (auto *yes = qobject_cast<QPushButton *>(mb->button(QMessageBox::Yes))) {
                yes->click();
                return;
            }
        }
        mb->reject();
    } else if (auto *input = qobject_cast<QInputDialog *>(w)) {
        input->setTextValue(g_inputText);
        input->accept();
    }
}

static bool waitFor(const std::function<bool()> &cond, int ms = 20000)
{
    QElapsedTimer t;
    t.start();
    while (!cond()) {
        if (t.elapsed() > ms) return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(2);
    }
    return true;
}

static bool composerEnabled(MainWindow &w)
{
    MessageInput *input = w.findChild<MessageInput *>();
    return input && input->isEnabled();
}

static int countListText(QListWidget *list, const QString &needle)
{
    int n = 0;
    if (!list) return 0;
    for (int i = 0; i < list->count(); ++i)
        if (list->item(i)->text().contains(needle)) ++n;
    return n;
}

static void setupTemp(const QTemporaryDir &tmp, const QByteArray &accounts,
                      const QByteArray &legacyAccount = QByteArray(), bool clearSettings = true)
{
    qputenv("MOCK_ACCOUNTS", accounts);
    qputenv("MOCK_SLEEP", "0");
    qunsetenv("MOCK_INJECT");
    qunsetenv("MOCK_OLD_GROUP");
    qputenv("XDG_DATA_HOME", (tmp.path() + "/data").toUtf8());
    const QByteArray logPath = (tmp.path() + "/rpc.log").toUtf8();
    if (clearSettings) QFile::remove(QString::fromUtf8(logPath));
    qputenv("MOCK_LOG", logPath);
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, tmp.path() + "/config");
    QSettings s;
    if (clearSettings) s.clear();
    s.setValue("executable", QStringLiteral(MOCK_CLI));
    s.setValue("historyProtectionMode", QStringLiteral("passphrase"));
    if (!legacyAccount.isEmpty()) s.setValue("backend/signal/account", QString::fromUtf8(legacyAccount));
    s.sync();
}

static QAction *findMenuAction(QMenu *menu, const QString &objectName)
{
    if (!menu) return nullptr;
    for (QAction *action : menu->actions()) {
        if (action->objectName() == objectName) return action;
        if (action->menu()) {
            if (QAction *nested = findMenuAction(action->menu(), objectName)) return nested;
            if (action->menu()->objectName() == objectName) return action;
        }
    }
    return nullptr;
}

static int countMenus(QMenu *menu, const QString &prefix)
{
    int n = 0;
    if (!menu) return 0;
    for (QAction *action : menu->actions()) {
        if (!action->menu()) continue;
        if (action->menu()->objectName().startsWith(prefix)) ++n;
        n += countMenus(action->menu(), prefix);
    }
    return n;
}

static QMenu *accountsMenu(MainWindow &w)
{
    for (QAction *action : w.menuBar()->actions()) {
        if (action->text().contains(QStringLiteral("Accounts"))) return action->menu();
    }
    return nullptr;
}

static QMenu *chatMenu(MainWindow &w)
{
    for (QAction *action : w.menuBar()->actions()) {
        if (action->text().contains(QStringLiteral("Chat"))) return action->menu();
    }
    return nullptr;
}

static bool logHasCall(const QString &path, const QString &method, const QString &account)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    for (const QByteArray &line : f.readAll().split('\n')) {
        if (line.isEmpty()) continue;
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        if (o.value(QStringLiteral("method")).toString() == method &&
            o.value(QStringLiteral("_account")).toString() == account)
            return true;
    }
    return false;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName("corvus");
    QApplication::setApplicationName("corvus");
    QTimer dialogs;
    QObject::connect(&dialogs, &QTimer::timeout, autoDialogs);
    dialogs.start(25);

    std::printf("two Signal accounts at the same time\n");
    QTemporaryDir shared;
    CHECK(shared.isValid());
    setupTemp(shared, "+491234567,+491234568");
    QStringList keys;
    {
        auto w = std::make_unique<MainWindow>();
        w->show();
        CHECK(waitFor([&] { return composerEnabled(*w) && Accounts::load().size() == 2; }));
        const QList<Accounts::Entry> entries = Accounts::load();
        CHECK(entries.size() == 2);
        for (const Accounts::Entry &e : entries) {
            CHECK(e.backend == QLatin1String("signal"));
            CHECK(e.enabled);
            CHECK(Accounts::isAccountKey(e.key));
            CHECK(e.key.startsWith(QStringLiteral("signal:")));
            keys << e.key;
        }
        CHECK(keys.size() == 2 && keys.at(0) != keys.at(1));
        CHECK(entries.at(0).accountId != entries.at(1).accountId);

        auto *filter = w->findChild<QComboBox *>(QStringLiteral("accountFilter"));
        auto *list = w->findChild<QListWidget *>(QStringLiteral("conversationList"));
        CHECK(filter && list);
        if (filter) {
            CHECK(filter->count() == 3);
            CHECK(filter->itemData(0).toString().isEmpty());
            CHECK(filter->findData(keys.value(0)) >= 0);
            CHECK(filter->findData(keys.value(1)) >= 0);
        }
        if (list) {
            CHECK(waitFor([&] { return countListText(list, QStringLiteral("Note to Self")) == 2; }));
            CHECK(countListText(list, QStringLiteral("Archived chats")) == 0);
        }

        // Sending in the second account goes through that account's own backend process.
        {
            const QString selfKey = Accounts::chatKey(keys.value(1), entries.value(1).accountId);
            QMetaObject::invokeMethod(w.get(), "activateConversation", Q_ARG(QString, selfKey));
            MessageInput *input = w->findChild<MessageInput *>();
            CHECK(input != nullptr);
            if (input) {
                input->setText(QStringLiteral("hello from account two"));
                QMetaObject::invokeMethod(w.get(), "sendMessage");
                const QString logPath = shared.path() + "/rpc.log";
                CHECK(waitFor([&] {
                    QFile f(logPath);
                    if (!f.open(QIODevice::ReadOnly)) return false;
                    for (const QByteArray &line : f.readAll().split('\n')) {
                        if (line.isEmpty()) continue;
                        const QJsonObject o = QJsonDocument::fromJson(line).object();
                        if (o.value("method").toString() == QLatin1String("send") &&
                            o.value("_account").toString() == entries.value(1).accountId)
                            return true;
                    }
                    return false;
                }));
            }
        }

        // Filter to one account: its Note to Self stays, the other disappears.
        if (filter && list && keys.size() == 2) {
            filter->setCurrentIndex(filter->findData(keys.at(0)));
            CHECK(waitFor([&] { return countListText(list, QStringLiteral("Note to Self")) == 1; }));
            const QString selfKey = Accounts::chatKey(keys.at(0), entries.at(0).accountId);
            bool foundSelf = false;
            for (int i = 0; i < list->count(); ++i) {
                QListWidgetItem *item = list->item(i);
                if (item->text().contains(QStringLiteral("Note to Self"))) {
                    foundSelf = true;
                    CHECK(item->data(Qt::UserRole).toString() == selfKey);
                    CHECK(Accounts::chatAccountKey(item->data(Qt::UserRole).toString()) == keys.at(0));
                }
            }
            CHECK(foundSelf);
            filter->setCurrentIndex(0);
            CHECK(waitFor([&] { return countListText(list, QStringLiteral("Note to Self")) == 2; }));
        }

        // Accounts menu: one sub menu per protocol, one sub menu per account.
        QMenu *menu = accountsMenu(*w);
        CHECK(menu != nullptr);
        CHECK(findMenuAction(menu, QStringLiteral("accountsMenu-signal")) != nullptr);
        CHECK(findMenuAction(menu, QStringLiteral("useBackend-signal")) != nullptr);
        QAction *signalMenuAction = findMenuAction(menu, QStringLiteral("accountsMenu-signal"));
        QMenu *signalMenu = signalMenuAction ? signalMenuAction->menu() : nullptr;
        bool protocolHasProfile = false;
        for (QAction *action : signalMenu ? signalMenu->actions() : QList<QAction *>())
            if (action->text() == QStringLiteral("Profile …")) protocolHasProfile = true;
        CHECK(!protocolHasProfile);
        CHECK(findMenuAction(menu, QStringLiteral("profile-") + keys.value(0)) != nullptr);
        CHECK(findMenuAction(menu, QStringLiteral("profile-") + keys.value(1)) != nullptr);
        CHECK(findMenuAction(menu, QStringLiteral("accountEnabled-") + keys.value(0)) != nullptr);
        CHECK(findMenuAction(menu, QStringLiteral("accountEnabled-") + keys.value(1)) != nullptr);
        CHECK(findMenuAction(menu, QStringLiteral("removeAccount-") + keys.value(0)) != nullptr);
        CHECK(findMenuAction(menu, QStringLiteral("removeAccount-") + keys.value(1)) != nullptr);
        CHECK(countMenus(menu, QStringLiteral("account-signal:")) == 2);

        // Chat menu: New conversation, New group and Join group list both accounts.
        QMenu *chats = chatMenu(*w);
        CHECK(chats != nullptr);
        for (const QString &prefix : {QStringLiteral("newConversation"), QStringLiteral("newGroup"),
                                      QStringLiteral("joinGroup")}) {
            CHECK(findMenuAction(chats, prefix + QStringLiteral("-signal")) != nullptr);
            CHECK(findMenuAction(chats, prefix + QLatin1Char('-') + keys.value(0)) != nullptr);
            CHECK(findMenuAction(chats, prefix + QLatin1Char('-') + keys.value(1)) != nullptr);
        }
        const QString logPath = shared.path() + QStringLiteral("/rpc.log");
        // New conversation with the second account creates the chat for that account.
        g_inputText = QStringLiteral("+49555");
        QAction *newConvAction = findMenuAction(chats, QStringLiteral("newConversation-") + keys.value(1));
        CHECK(newConvAction != nullptr);
        if (newConvAction) newConvAction->trigger();
        if (list) {
            const QString expectedKey = Accounts::chatKey(keys.value(1), g_inputText);
            CHECK(waitFor([&] {
                for (int i = 0; i < list->count(); ++i)
                    if (list->item(i)->data(Qt::UserRole).toString() == expectedKey) return true;
                return false;
            }));
        }
        // Join group with the second account uses that account's backend.
        g_inputText = QStringLiteral("https://signal.group/#account-menu");
        QAction *joinAction = findMenuAction(chats, QStringLiteral("joinGroup-") + keys.value(1));
        CHECK(joinAction != nullptr);
        if (joinAction) joinAction->trigger();
        CHECK(waitFor([&] { return logHasCall(logPath, QStringLiteral("joinGroup"), entries.value(1).accountId); }));
        // New group with the second account creates the group there.
        QAction *newGroupAction = findMenuAction(chats, QStringLiteral("newGroup-") + keys.value(1));
        CHECK(newGroupAction != nullptr);
        if (newGroupAction) newGroupAction->trigger();
        GroupDialog *groupDialog = nullptr;
        CHECK(waitFor([&] {
            for (GroupDialog *d : w->findChildren<GroupDialog *>())
                if (d->isVisible() && d->findChild<QWidget *>(QStringLiteral("createGroupButton"))) groupDialog = d;
            return groupDialog != nullptr;
        }));
        if (groupDialog) {
            groupDialog->findChild<QLineEdit *>(QStringLiteral("groupName"))->setText(QStringLiteral("Menu group"));
            groupDialog->findChild<QPushButton *>(QStringLiteral("createGroupButton"))->click();
            CHECK(waitFor([&] {
                QFile f(logPath);
                if (!f.open(QIODevice::ReadOnly)) return false;
                for (const QByteArray &line : f.readAll().split('\n')) {
                    if (line.isEmpty()) continue;
                    const QJsonObject o = QJsonDocument::fromJson(line).object();
                    if (o.value(QStringLiteral("method")).toString() != QLatin1String("updateGroup")) continue;
                    if (o.value(QStringLiteral("_account")).toString() != entries.value(1).accountId) continue;
                    const QJsonObject params = o.value(QStringLiteral("params")).toObject();
                    if (params.contains(QStringLiteral("groupId"))) continue;
                    if (params.value(QStringLiteral("name")).toString() == QLatin1String("Menu group")) return true;
                }
                return false;
            }));
        }

        // The accounts overview lists both accounts with protocol and status.
        QAction *overview = nullptr;
        if (menu) {
            for (QAction *a : menu->actions())
                if (a->text().contains(QStringLiteral("Accounts overview"))) overview = a;
        }
        CHECK(overview != nullptr);
        if (overview) overview->trigger();
        QCoreApplication::processEvents();
        auto *dialog = w->findChild<AccountsDialog *>();
        CHECK(dialog != nullptr);
        if (dialog) {
            auto *tree = dialog->findChild<QTreeWidget *>(QStringLiteral("accountsTree"));
            CHECK(tree != nullptr);
            if (tree) {
                CHECK(tree->topLevelItemCount() == 2);
                QList<QString> shown;
                for (int i = 0; i < tree->topLevelItemCount(); ++i) {
                    QTreeWidgetItem *it = tree->topLevelItem(i);
                    CHECK(it->checkState(0) == Qt::Checked);
                    CHECK(it->flags().testFlag(Qt::ItemIsUserCheckable));
                    CHECK(it->text(1) == QStringLiteral("Signal"));
                    CHECK(!it->text(2).isEmpty());
                    shown << it->text(2);
                    CHECK(waitFor([&] { return it->text(3) == QStringLiteral("Connected"); }));
                }
                CHECK(shown.size() == 2 && shown.at(0) != shown.at(1));
                // Clicking the Active checkbox toggles the account; it must not crash.
                QTreeWidgetItem *first = tree->topLevelItem(0);
                const QString firstKey = keys.value(0);
                auto entryEnabled = [&](bool wanted) {
                    bool enabled = !wanted;
                    for (const Accounts::Entry &e : Accounts::load())
                        if (e.key == firstKey) enabled = e.enabled;
                    return enabled == wanted;
                };
                auto clickAt = [&](QTreeWidgetItem *item, int xOffset) {
                    const QRect r = tree->visualItemRect(item);
                    const QPoint pos(r.left() + xOffset, r.center().y());
                    const QPoint global = tree->viewport()->mapToGlobal(pos);
                    QMouseEvent press(QEvent::MouseButtonPress, pos, global, Qt::LeftButton, Qt::LeftButton,
                                      Qt::NoModifier);
                    QMouseEvent release(QEvent::MouseButtonRelease, pos, global, Qt::LeftButton, Qt::NoButton,
                                        Qt::NoModifier);
                    QApplication::sendEvent(tree->viewport(), &press);
                    QApplication::sendEvent(tree->viewport(), &release);
                };
                auto clickCheckbox = [&](QTreeWidgetItem *item) { clickAt(item, 9); };
                clickCheckbox(first);
                CHECK(waitFor([&] { return entryEnabled(false); }));
                CHECK(waitFor([&] { return tree->topLevelItemCount() == 2 && tree->topLevelItem(0)->checkState(0) == Qt::Unchecked; }));
                clickCheckbox(tree->topLevelItem(0));
                CHECK(waitFor([&] { return entryEnabled(true); }));
                CHECK(waitFor([&] { return tree->topLevelItemCount() == 2 && tree->topLevelItem(0)->checkState(0) == Qt::Checked; }));
                // Clicking the rest of the Active cell toggles as well.
                clickAt(tree->topLevelItem(0), tree->columnWidth(0) - 6);
                CHECK(waitFor([&] { return entryEnabled(false); }));
                CHECK(waitFor([&] { return tree->topLevelItemCount() == 2 && tree->topLevelItem(0)->checkState(0) == Qt::Unchecked; }));
                clickAt(tree->topLevelItem(0), tree->columnWidth(0) - 6);
                CHECK(waitFor([&] { return entryEnabled(true); }));
                CHECK(waitFor([&] { return tree->topLevelItemCount() == 2 && tree->topLevelItem(0)->checkState(0) == Qt::Checked; }));
            }
            dialog->close();
        }

        // Separate encrypted history file per account.
        const QDir dir(Accounts::historyDir());
        CHECK(waitFor([&] {
            return dir.entryList(QStringList{QStringLiteral("history-*.corvus")}, QDir::Files).size() == 2;
        }));
        const QStringList files = dir.entryList(QStringList{QStringLiteral("history-*.corvus")}, QDir::Files, QDir::Name);
        CHECK(files.size() == 2);
        for (const QString &key : keys)
            CHECK(QFileInfo::exists(Accounts::historyPathFor(key)));
        CHECK(!QFileInfo::exists(Accounts::legacyHistoryPath()));

        // Turning one account off keeps it listed but disconnects it.
        if (QAction *toggle = findMenuAction(menu, QStringLiteral("accountEnabled-") + keys.value(0))) {
            toggle->trigger();
            CHECK(waitFor([&] {
                const QList<Accounts::Entry> after = Accounts::load();
                return after.size() == 2 && !after.at(0).enabled && after.at(1).enabled;
            }));
            if (list) CHECK(waitFor([&] { return countListText(list, QStringLiteral("Note to Self")) == 1; }));
            CHECK(filter && filter->count() == 3);
            if (QAction *again = findMenuAction(menu, QStringLiteral("accountEnabled-") + keys.value(0))) {
                again->trigger();
                CHECK(waitFor([&] {
                    const QList<Accounts::Entry> after = Accounts::load();
                    return after.size() == 2 && after.at(0).enabled;
                }));
                if (list) CHECK(waitFor([&] { return countListText(list, QStringLiteral("Note to Self")) == 2; }));
            }
        }
    }

    std::printf("accounts stay after a restart\n");
    {
        // Keep the settings and data directory from the first run.
        setupTemp(shared, "+491234567,+491234568", QByteArray(), false);
        CHECK(Accounts::load().size() == 2);
        auto w = std::make_unique<MainWindow>();
        w->show();
        CHECK(waitFor([&] { return composerEnabled(*w) && Accounts::load().size() == 2; }));
        CHECK(Accounts::load().size() == 2);
        auto *filter = w->findChild<QComboBox *>(QStringLiteral("accountFilter"));
        auto *list = w->findChild<QListWidget *>(QStringLiteral("conversationList"));
        CHECK(filter && filter->count() == 3);
        if (list) CHECK(waitFor([&] { return countListText(list, QStringLiteral("Note to Self")) == 2; }));
        const QDir dir(Accounts::historyDir());
        CHECK(dir.entryList(QStringList{QStringLiteral("history-*.corvus")}, QDir::Files).size() == 2);
    }

    std::printf("old single account setting is migrated\n");
    {
        QTemporaryDir tmp;
        CHECK(tmp.isValid());
        setupTemp(tmp, "+491234567,+491234568", "+491234567");
        auto w = std::make_unique<MainWindow>();
        w->show();
        CHECK(waitFor([&] { return composerEnabled(*w) && Accounts::load().size() >= 1; }));
        const QList<Accounts::Entry> entries = Accounts::load();
        CHECK(entries.size() == 1);
        if (!entries.isEmpty()) {
            CHECK(entries.at(0).backend == QLatin1String("signal"));
            CHECK(entries.at(0).accountId == QStringLiteral("+491234567"));
            CHECK(entries.at(0).key == Accounts::accountKey(QStringLiteral("signal"), QStringLiteral("+491234567")));
        }
        CHECK(!QSettings().contains(QStringLiteral("backend/signal/account")));
        CHECK(!QSettings().contains(QStringLiteral("account")));
        CHECK(QSettings().contains(QStringLiteral("accounts/registry")));
        auto *filter = w->findChild<QComboBox *>(QStringLiteral("accountFilter"));
        CHECK(filter && filter->count() == 2);

        // A registered account can precede its first history file.
        w.reset();
        if (entries.size() == 1) {
            HistoryStore reopened;
            QJsonArray rows;
            CHECK(reopened.open(Accounts::historyPathFor(entries.first().key), kTestPassphrase, &rows) == SC_OK);
        }
    }

    std::printf("privacy changes require the current normal lock password\n");
    {
        QTemporaryDir tmp;
        CHECK(tmp.isValid());
        setupTemp(tmp, "+491234567");
        AppLockSettings lock;
        lock.enabled = true;
        lock.setPassword(kTestPassphrase);
        lock.setDuressPassword(kNewPassphrase);
        lock.save();
        auto w = std::make_unique<MainWindow>();
        w->showAndActivate();
        CHECK(waitFor([&] { return composerEnabled(*w); }));
        bool exercised = false;
        QTimer::singleShot(100, w.get(), [&] {
            auto *dialog = w->findChild<SettingsDialog *>();
            CHECK(dialog);
            if (!dialog) return;
            PrivacyPage *page = dialog->privacyPage();
            g_inputText = QStringLiteral("incorrect");
            page->appLockEnabledChanged(false);
            CHECK(AppLockSettings::load() == lock);
            page->appLockTimeoutChanged(AppLockSettings::Never);
            CHECK(AppLockSettings::load() == lock);
            page->duressPasswordRemoveRequested();
            CHECK(AppLockSettings::load() == lock);
            g_inputText = kTestPassphrase;
            page->appLockTimeoutChanged(AppLockSettings::Never);
            CHECK(AppLockSettings::load().timeoutSeconds == AppLockSettings::Never);
            page->appLockEnabledChanged(false);
            CHECK(!AppLockSettings::load().enabled);
            g_inputText.clear();
            exercised = true;
            dialog->reject();
        });
        CHECK(QMetaObject::invokeMethod(w.get(), "openSettings", Qt::DirectConnection,
                                        Q_ARG(int, int(SettingsDialog::Privacy))));
        CHECK(exercised);
    }

    std::printf("partial migrations preserve the original and allow a safe retry\n");
    {
        QTemporaryDir tmp;
        CHECK(tmp.isValid());
        setupTemp(tmp, "+491234567", "+491234567");
        const QString path = Accounts::legacyHistoryPath();
        HistoryStore legacy;
        CHECK(legacy.create(path, kTestPassphrase) == SC_OK);
        const QJsonObject a{{"t", "p"}, {"c", "peer"}, {"n", "first"}};
        const QJsonObject b{{"t", "p"}, {"c", "@peer:example.org"}, {"n", "second"}};
        const QJsonArray rows{a, b};
        CHECK(legacy.rewrite(rows) == SC_OK);
        legacy.close();
        QByteArray chats;
        CHECK(HistoryStore::legacyChats(path, kTestPassphrase, chats) == SC_OK);
        CHECK(HistoryStore::migrate(path, kTestPassphrase, Accounts::legacyRoutes(chats)) != SC_OK);
        CHECK(Accounts::historyPaths() == QStringList{path});
        CHECK(QSettings().contains(QStringLiteral("backend/signal/account")));
        QJsonArray check;
        CHECK(legacy.open(path, kTestPassphrase, &check) == SC_OK && check == rows);
        legacy.close();
        const QString matrix = Accounts::add(QStringLiteral("matrix"), QStringLiteral("@me:example.org"));
        CHECK(HistoryStore::migrate(path, kTestPassphrase, Accounts::legacyRoutes(chats)) == SC_OK);
        CHECK(!QFileInfo::exists(path));
        CHECK(legacy.open(Accounts::historyPathFor(matrix), kTestPassphrase, &check) == SC_OK);
        CHECK(check == QJsonArray{b});
    }

    std::printf("rotate two histories and reconnect using the new secret\n");
    {
        QTemporaryDir tmp;
        CHECK(tmp.isValid());
        setupTemp(tmp, "+491234567,+491234568");
        auto w = std::make_unique<MainWindow>();
        w->show();
        CHECK(waitFor([&] { return composerEnabled(*w) && Accounts::load().size() == 2; }));
        g_changing = true;
        CHECK(QMetaObject::invokeMethod(w.get(), "changeHistoryProtection", Qt::DirectConnection));
        g_changing = false;
        CHECK(waitFor([] { return QSettings().value(QStringLiteral("pendingRekey")).toStringList().isEmpty(); }));
        w.reset();
        CHECK(!QSettings().contains(QStringLiteral("historyRotation")));
        CHECK(Accounts::historyPaths().size() == 2);
        for (const QString &path : Accounts::historyPaths()) {
            HistoryStore reopened;
            CHECK(reopened.open(path, kNewPassphrase, nullptr) == SC_OK);
        }
    }

    std::printf("removing one account leaves the other running\n");
    {
        QTemporaryDir tmp;
        CHECK(tmp.isValid());
        setupTemp(tmp, "+491234567,+491234568");
        auto w = std::make_unique<MainWindow>();
        w->show();
        CHECK(waitFor([&] { return composerEnabled(*w) && Accounts::load().size() == 2; }));
        const QList<Accounts::Entry> entries = Accounts::load();
        CHECK(entries.size() == 2);
        if (entries.size() == 2) {
            const QString removedKey = entries.at(0).key;
            const QString keptKey = entries.at(1).key;
            QAction *remove = findMenuAction(accountsMenu(*w), QStringLiteral("removeAccount-") + removedKey);
            CHECK(remove != nullptr);
            qputenv("MOCK_REMOVE_FAIL", "1");
            if (remove) remove->trigger();
            CHECK(waitFor([] { return g_removalFailed; }));
            qunsetenv("MOCK_REMOVE_FAIL");
            CHECK(Accounts::load().size() == 2);
            CHECK(QFileInfo::exists(Accounts::historyPathFor(removedKey)));
            CHECK(QFileInfo::exists(Accounts::historyPathFor(keptKey)));
            remove = findMenuAction(accountsMenu(*w), QStringLiteral("removeAccount-") + removedKey);
            CHECK(remove != nullptr);
            if (remove) remove->trigger();
            CHECK(waitFor([&] {
                const QList<Accounts::Entry> after = Accounts::load();
                return after.size() == 1 && after.at(0).key == keptKey;
            }));
            auto *filter = w->findChild<QComboBox *>(QStringLiteral("accountFilter"));
            auto *list = w->findChild<QListWidget *>(QStringLiteral("conversationList"));
            CHECK(filter && filter->count() == 2);
            if (list) CHECK(waitFor([&] { return countListText(list, QStringLiteral("Note to Self")) == 1; }));
            const QDir dir(Accounts::historyDir());
            CHECK(!QFileInfo::exists(Accounts::historyPathFor(removedKey)));
            CHECK(QFileInfo::exists(Accounts::historyPathFor(keptKey)));
            CHECK(dir.entryList(QStringList{QStringLiteral("history-*.corvus")}, QDir::Files).size() == 1);
            const QStringList gone = QSettings().value(QStringLiteral("backend/signal/removedAccounts")).toStringList();
            CHECK(gone.contains(QStringLiteral("+491234567")));
        }
    }

    std::printf("Matrix does not create a Note to Self chat\n");
    {
        QTemporaryDir tmp;
        CHECK(tmp.isValid());
        setupTemp(tmp, "+491234567");
        QSettings().setValue(QStringLiteral("backend/matrix/path"), QStringLiteral(MOCK_CLI));
        QSettings().sync();
        Accounts::add(QStringLiteral("matrix"), QStringLiteral("@me:example.org"), true);
        auto w = std::make_unique<MainWindow>();
        w->show();
        CHECK(waitFor([&] { return composerEnabled(*w) && Accounts::load().size() == 2; }));
        auto *list = w->findChild<QListWidget *>(QStringLiteral("conversationList"));
        CHECK(list != nullptr);
        if (list) {
            const QString matrixKey = Accounts::accountKey(QStringLiteral("matrix"), QStringLiteral("@me:example.org"));
            const QString matrixSelf = Accounts::chatKey(matrixKey, QStringLiteral("@me:example.org"));
            const QString signalKey = Accounts::accountKey(QStringLiteral("signal"), QStringLiteral("+491234567"));
            const QString signalSelf = Accounts::chatKey(signalKey, QStringLiteral("+491234567"));
            CHECK(waitFor([&] {
                for (int i = 0; i < list->count(); ++i)
                    if (list->item(i)->data(Qt::UserRole).toString() == signalSelf) return true;
                return false;
            }));
            bool matrixNote = false;
            for (int i = 0; i < list->count(); ++i) {
                if (list->item(i)->data(Qt::UserRole).toString() == matrixSelf) matrixNote = true;
            }
            CHECK(!matrixNote);
        }
    }

    std::printf("XMPP roster contacts appear in the chat list\n");
    {
        QTemporaryDir tmp;
        CHECK(tmp.isValid());
        setupTemp(tmp, "+491234567");
        const QString xmppCli = tmp.path() + QStringLiteral("/corvus-xmpp");
        CHECK(QFile::link(QStringLiteral(MOCK_CLI), xmppCli));
        QSettings().setValue(QStringLiteral("backend/xmpp/path"), xmppCli);
        QSettings().sync();
        Accounts::add(QStringLiteral("xmpp"), QStringLiteral("alice@example.org"), true);
        auto w = std::make_unique<MainWindow>();
        w->show();
        CHECK(waitFor([&] { return composerEnabled(*w) && Accounts::load().size() == 2; }));
        auto *list = w->findChild<QListWidget *>(QStringLiteral("conversationList"));
        CHECK(list != nullptr);
        if (list) {
            const QString accountKey = Accounts::accountKey(QStringLiteral("xmpp"), QStringLiteral("alice@example.org"));
            const QString bobKey = Accounts::chatKey(accountKey, QStringLiteral("xmpp:bob@example.org"));
            const QString hiddenKey = Accounts::chatKey(accountKey, QStringLiteral("xmpp:dave@example.org"));
            CHECK(waitFor([&] {
                for (int i = 0; i < list->count(); ++i)
                    if (list->item(i)->data(Qt::UserRole).toString() == bobKey) return true;
                return false;
            }));
            bool hiddenRow = false;
            for (int i = 0; i < list->count(); ++i)
                if (list->item(i)->data(Qt::UserRole).toString() == hiddenKey) hiddenRow = true;
            CHECK(!hiddenRow);
        }
    }

    std::printf(g_failed ? "FAILED (%d checks)\n" : "ALL OK\n", g_failed);
    return g_failed ? 1 : 0;
}
