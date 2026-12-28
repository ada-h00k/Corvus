// End-to-end: "View profile …" in the chat list and member list, and forwarding
// inside the same protocol only, against the mock backends.
#include "Accounts.h"
#include "ChatView.h"
#include "GroupMemberDialog.h"
#include "MainWindow.h"
#include "MessageInput.h"
#include "PassphraseDialog.h"

#include <QApplication>
#include <QDialog>
#include <QElapsedTimer>
#include <QFile>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <cstdio>

static int g_failed = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);              \
            ++g_failed;                                                                \
        }                                                                              \
    } while (0)

static bool waitFor(const std::function<bool()> &cond, int ms = 15000)
{
    QElapsedTimer t;
    t.start();
    while (!cond()) {
        if (t.elapsed() > ms) return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    return true;
}

static void autoDialogs()
{
    QWidget *w = QApplication::activeModalWidget();
    if (!w) return;
    if (auto *pd = qobject_cast<PassphraseDialog *>(w)) {
        for (QLineEdit *e : pd->findChildren<QLineEdit *>()) e->setText(QStringLiteral("test-passphrase-1"));
        pd->accept();
    } else if (auto *mb = qobject_cast<QMessageBox *>(w)) {
        if (mb->windowTitle() == QStringLiteral("Protect chat history")) {
            for (QAbstractButton *button : mb->buttons())
                if (button->text() == QStringLiteral("Use a passphrase")) button->click();
            return;
        }
        std::printf("  [unexpected message box] %s\n", qPrintable(mb->text()));
        mb->reject();
    }
}

static bool listHas(QListWidget *l, const QString &needle)
{
    if (!l) return false;
    for (int i = 0; i < l->count(); ++i)
        if (l->item(i)->text().contains(needle)) return true;
    return false;
}

static int rowOf(QListWidget *l, const QString &needle)
{
    if (!l) return -1;
    for (int i = 0; i < l->count(); ++i)
        if (l->item(i)->text().contains(needle)) return i;
    return -1;
}

// Row by chat key: names can change while the contacts load, the key does not.
static int rowOfKey(QListWidget *l, const QString &keyNeedle)
{
    if (!l) return -1;
    for (int i = 0; i < l->count(); ++i)
        if (l->item(i)->data(Qt::UserRole).toString().contains(keyNeedle)) return i;
    return -1;
}

// Opens the list context menu on the matching row and returns whether it had an
// action whose text contains `needle`.
static bool listMenuHasRow(QListWidget *list, int row, const QString &needle)
{
    if (row < 0 || row >= list->count()) return false;
    const QPoint pos = list->visualItemRect(list->item(row)).center();
    bool found = false;
    QTimer::singleShot(0, [&found, needle] {
        for (QWidget *top : QApplication::topLevelWidgets()) {
            auto *menu = qobject_cast<QMenu *>(top);
            if (!menu || !menu->isVisible()) continue;
            for (QAction *action : menu->actions())
                if (action->text().contains(needle)) found = true;
            menu->close();
            break;
        }
    });
    QMetaObject::invokeMethod(list, "customContextMenuRequested", Qt::DirectConnection, Q_ARG(QPoint, pos));
    return found;
}

static bool triggerListMenuRow(QListWidget *list, int row, const QString &needle)
{
    if (row < 0 || row >= list->count()) return false;
    const QPoint pos = list->visualItemRect(list->item(row)).center();
    bool triggered = false;
    QTimer::singleShot(0, [&triggered, needle] {
        for (QWidget *top : QApplication::topLevelWidgets()) {
            auto *menu = qobject_cast<QMenu *>(top);
            if (!menu || !menu->isVisible()) continue;
            for (QAction *action : menu->actions()) {
                if (!action->text().contains(needle)) continue;
                triggered = true;
                action->trigger();
                break;
            }
            menu->close();
            break;
        }
    });
    QMetaObject::invokeMethod(list, "customContextMenuRequested", Qt::DirectConnection, Q_ARG(QPoint, pos));
    return triggered;
}

static bool listMenuHas(QListWidget *list, const QString &rowText, const QString &needle)
{
    return listMenuHasRow(list, rowOf(list, rowText), needle);
}

static bool triggerListMenuAction(QListWidget *list, const QString &rowText, const QString &needle)
{
    return triggerListMenuRow(list, rowOf(list, rowText), needle);
}

static GroupMemberDialog *profileDialog()
{
    for (QWidget *top : QApplication::topLevelWidgets()) {
        if (auto *dialog = qobject_cast<GroupMemberDialog *>(top))
            if (dialog->objectName() == QStringLiteral("contactProfileDialog")) return dialog;
    }
    return nullptr;
}

static QString profileLabel(GroupMemberDialog *dialog, const char *name)
{
    auto *label = dialog ? dialog->findChild<QLabel *>(QLatin1String(name)) : nullptr;
    return label ? label->text() : QString();
}

static void closeProfileDialog()
{
    if (GroupMemberDialog *dialog = profileDialog()) dialog->close();
    waitFor([] { return profileDialog() == nullptr; }, 3000);
}

static bool createConversation(MainWindow &w, const QString &backendId, const QString &input)
{
    // Account menus are rebuilt while the backends connect; old menus may linger
    // until the event loop deletes them. Take a menu that has an enabled account.
    QAction *action = nullptr;
    for (QMenu *menu : w.findChildren<QMenu *>(QStringLiteral("newConversation-") + backendId)) {
        for (QAction *candidate : menu->actions())
            if (candidate->isEnabled()) {
                action = candidate;
                break;
            }
        if (action) break;
    }
    if (!action) return false;
    bool answered = false;
    QTimer timer;
    timer.setInterval(20);
    QObject::connect(&timer, &QTimer::timeout, [&] {
        auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
        if (!dialog) return;
        if (auto *edit = dialog->findChild<QLineEdit *>()) edit->setText(input);
        answered = true;
        timer.stop();
        dialog->accept();
    });
    timer.start();
    action->trigger();
    timer.stop();
    return answered;
}

static QString writeWrapper(const QString &path, const QString &env, const QString &account)
{
    QFile script(path);
    if (!script.open(QIODevice::WriteOnly)) return QString();
    script.write(QStringLiteral("#!/bin/sh\n%1 MOCK_ACCOUNTS=%2 exec \"%3\" \"$@\"\n")
                     .arg(env, account, QStringLiteral(MOCK_CLI))
                     .toUtf8());
    script.close();
    script.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    return path;
}

static void setupTemp(const QTemporaryDir &tmp)
{
    qputenv("MOCK_ACCOUNTS", "+491234567");
    qputenv("MOCK_SLEEP", "0");
    qunsetenv("MOCK_INJECT");
    qunsetenv("MOCK_OLD_GROUP");
    qunsetenv("MOCK_MATRIX");
    qunsetenv("MOCK_XMPP");
    qputenv("XDG_DATA_HOME", (tmp.path() + "/data").toUtf8());
    qputenv("MOCK_LOG", (tmp.path() + "/rpc.log").toUtf8());
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, tmp.path() + "/config");
    QSettings s;
    s.clear();
    s.setValue("executable", QStringLiteral(MOCK_CLI));
    s.setValue("historyProtectionMode", QStringLiteral("passphrase"));
    const QString matrixCli = writeWrapper(tmp.path() + "/corvus-matrix", QStringLiteral("MOCK_MATRIX=1"),
                                           QStringLiteral("@me:example.org"));
    const QString xmppCli = writeWrapper(tmp.path() + "/corvus-xmpp", QStringLiteral("MOCK_XMPP=1"),
                                         QStringLiteral("alice@example.org"));
    s.setValue("backend/matrix/path", matrixCli);
    s.setValue("backend/xmpp/path", xmppCli);
    s.sync();
    Accounts::add(QStringLiteral("matrix"), QStringLiteral("@me:example.org"), true);
    Accounts::add(QStringLiteral("xmpp"), QStringLiteral("alice@example.org"), true);
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("corvus"));
    QApplication::setApplicationName(QStringLiteral("corvus"));

    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    setupTemp(tmp);

    QTimer dialogTimer;
    QObject::connect(&dialogTimer, &QTimer::timeout, autoDialogs);
    dialogTimer.start(30);

    MainWindow w;
    w.show();
    auto *list = w.findChild<QListWidget *>(QStringLiteral("conversationList"));
    auto *input = w.findChild<MessageInput *>();
    auto *view = w.findChild<ChatView *>();
    CHECK(list && input && view);
    if (!list || !input || !view) return 1;

    CHECK(waitFor([&] {
        return listHas(list, QStringLiteral("Note to Self")) &&
               listHas(list, QStringLiteral("Matrix Team")) &&
               listHas(list, QStringLiteral("bob@example.org"));
    }));
    std::printf("Matrix: chat list profile shows the backend fields\n");
    CHECK(createConversation(w, QStringLiteral("matrix"), QStringLiteral("@alice:example.org")));
    CHECK(waitFor([&] { return rowOfKey(list, QStringLiteral("@alice:example.org")) >= 0; }, 5000));
    CHECK(triggerListMenuAction(list, QStringLiteral("@alice:example.org"), QStringLiteral("View profile")));
    CHECK(waitFor([] { return profileDialog() != nullptr; }));
    if (GroupMemberDialog *dialog = profileDialog()) {
        CHECK(waitFor([&] {
            return profileLabel(dialog, "profileName") == QStringLiteral("Alice") &&
                   profileLabel(dialog, "profileUsername") == QStringLiteral("@alice:example.org") &&
                   profileLabel(dialog, "profileDetail") == QStringLiteral("@alice:example.org") &&
                   profileLabel(dialog, "profileAbout") == QStringLiteral("Matrix profile");
        }));
        closeProfileDialog();
    }

    std::printf("Signal: chat list profile shows the backend fields\n");
    CHECK(createConversation(w, QStringLiteral("signal"), QStringLiteral("+49222")));
    CHECK(waitFor([&] { return rowOfKey(list, QStringLiteral("+49222")) >= 0; }, 5000));
    const int signalBobRow = rowOfKey(list, QStringLiteral("+49222"));
    CHECK(listMenuHasRow(list, signalBobRow, QStringLiteral("View profile")));
    CHECK(triggerListMenuRow(list, signalBobRow, QStringLiteral("View profile")));
    CHECK(waitFor([] { return profileDialog() != nullptr; }));
    if (GroupMemberDialog *dialog = profileDialog()) {
        CHECK(waitFor([&] {
            return profileLabel(dialog, "profileName") == QStringLiteral("Bob") &&
                   profileLabel(dialog, "profileDetail") == QStringLiteral("+49222") &&
                   profileLabel(dialog, "profileUsername") == QStringLiteral("bob.42") &&
                   profileLabel(dialog, "profileAbout") == QStringLiteral("Signal profile");
        }));
        closeProfileDialog();
    }

    // Give the Signal chat a message now: an empty chat is removed when the user
    // switches to another conversation, and forwarding needs a message anyway.
    CHECK(waitFor([&] { return input->isEnabled(); }));
    input->setText(QStringLiteral("Hello"));
    emit input->returnPressed();
    CHECK(waitFor([&] { return view->messageCount() >= 1; }));

    std::printf("XMPP: chat list profile shows the backend fields\n");
    CHECK(listMenuHas(list, QStringLiteral("bob@example.org"), QStringLiteral("View profile")));
    CHECK(triggerListMenuAction(list, QStringLiteral("bob@example.org"), QStringLiteral("View profile")));
    CHECK(waitFor([] { return profileDialog() != nullptr; }));
    if (GroupMemberDialog *dialog = profileDialog()) {
        CHECK(waitFor([&] {
            return profileLabel(dialog, "profileName") == QStringLiteral("Bob") &&
                   profileLabel(dialog, "profileDetail") == QStringLiteral("bob@example.org") &&
                   profileLabel(dialog, "profileUsername") == QStringLiteral("bob") &&
                   profileLabel(dialog, "profileAbout") == QStringLiteral("XMPP profile");
        }));
        closeProfileDialog();
    }

    std::printf("Note to Self has no profile entry\n");
    CHECK(!listMenuHas(list, QStringLiteral("Note to Self"), QStringLiteral("View profile")));

    std::printf("Member list: profile entry for another member\n");
    CHECK(waitFor([&] { return rowOfKey(list, QStringLiteral("g:R1JPVVA=")) >= 0; }, 5000));
    list->setCurrentRow(rowOfKey(list, QStringLiteral("g:R1JPVVA=")));
    auto *toggle = w.findChild<QToolButton *>(QStringLiteral("toggleMemberList"));
    auto *members = w.findChild<QListWidget *>(QStringLiteral("memberList"));
    CHECK(toggle && members);
    if (toggle) {
        CHECK(waitFor([&] { return toggle->isVisible(); }));
        if (!toggle->isChecked()) toggle->click();
        CHECK(waitFor([&] { return listHas(members, QStringLiteral("Alice")); }));
        CHECK(listMenuHas(members, QStringLiteral("Alice"), QStringLiteral("View profile")));
        CHECK(triggerListMenuAction(members, QStringLiteral("Alice"), QStringLiteral("View profile")));
        CHECK(waitFor([] { return profileDialog() != nullptr; }));
        if (GroupMemberDialog *dialog = profileDialog()) {
            CHECK(waitFor([&] {
                return profileLabel(dialog, "profileName") == QStringLiteral("Alice") &&
                       profileLabel(dialog, "profileDetail") == QStringLiteral("+49111") &&
                       profileLabel(dialog, "profileAbout") == QStringLiteral("Signal profile");
            }));
            closeProfileDialog();
        }
    }

    std::printf("Forward dialog only lists chats of the same protocol\n");
    list->setCurrentRow(rowOfKey(list, QStringLiteral("+49222")));
    CHECK(waitFor([&] { return input->isEnabled() && view->messageCount() >= 1; }));

    bool sawForward = false;
    bool forwardHasSignal = false;
    bool forwardHasNote = false;
    bool forwardHasMatrix = false;
    bool forwardHasXmpp = false;
    bool forwardDescription = false;
    QTimer forwardWatcher;
    QObject::connect(&forwardWatcher, &QTimer::timeout, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog || dialog->windowTitle() != QStringLiteral("Forward message")) return;
        sawForward = true;
        auto *items = dialog->findChild<QListWidget *>();
        if (items) {
            for (int i = 0; i < items->count(); ++i) {
                const QString text = items->item(i)->text();
                if (text.contains(QStringLiteral("Bob")) || text.contains(QStringLiteral("+49222")))
                    forwardHasSignal = true;
                if (text.contains(QStringLiteral("Note to Self"))) forwardHasNote = true;
                if (text.contains(QStringLiteral("alice:example.org"))) forwardHasMatrix = true;
                if (text.contains(QStringLiteral("bob@example.org"))) forwardHasXmpp = true;
            }
        }
        for (QLabel *label : dialog->findChildren<QLabel *>())
            if (label->text().contains(QStringLiteral("Signal")) && label->text().contains(QStringLiteral("forward")))
                forwardDescription = true;
        forwardWatcher.stop();
        dialog->reject();
    });
    forwardWatcher.start(20);
    QMetaObject::invokeMethod(view, "forwardRequested", Qt::DirectConnection, Q_ARG(int, 0));
    forwardWatcher.stop();
    CHECK(sawForward);
    CHECK(forwardHasSignal);
    CHECK(forwardHasNote);
    CHECK(!forwardHasMatrix);
    CHECK(!forwardHasXmpp);
    CHECK(forwardDescription);

    w.close();
    std::printf(g_failed ? "FAILED (%d)\n" : "OK\n", g_failed);
    return g_failed ? 1 : 0;
}
