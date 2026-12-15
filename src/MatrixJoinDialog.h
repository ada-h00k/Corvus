#pragma once

#include <QDialog>
#include <QJsonArray>
#include <QJsonObject>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabWidget;
class QTreeWidget;
class QTreeWidgetItem;
class SignalCli;

// Chat → Join group → Matrix …: join by room id, alias or link, search the
// public room directory of the homeserver, and pick a room out of a space the
// account is in.
//
// Joining a room closes the dialog with its id (joinedRoomId()). Joining a
// space keeps it open: a space is not a chat, so the dialog switches to the
// spaces tab and shows the rooms of that space.
class MatrixJoinDialog : public QDialog
{
    Q_OBJECT
public:
    explicit MatrixJoinDialog(SignalCli &cli, QWidget *parent = nullptr);

    QString joinedRoomId() const { return m_joinedRoomId; }

private:
    void searchPublicRooms();
    void showPublicRooms(const QJsonObject &result, bool append);
    void joinFrom(QTreeWidget *list);
    void joinTarget();
    void joinRoom(const QString &target);
    // `joined`: the account is already in the room; a space is shown, a chat is opened.
    void enterRoom(const QString &roomId, bool isSpace, bool joined);
    void afterJoin(const QString &roomId, bool isSpace);
    void loadSpaces(const QString &selectRoomId = QString());
    void showSpaces(const QJsonArray &spaces, const QString &selectRoomId);
    void spaceChosen();
    void showSpaceChildren(const QJsonObject &result);
    QTreeWidgetItem *addRoom(QTreeWidget *list, const QJsonObject &room);
    void setStatus(const QString &text, bool error);
    void setBusy(bool busy);
    void updateButtons();

    SignalCli &m_cli;
    QString m_joinedRoomId; // the chat to open, empty when the dialog closes on a space
    bool m_busy = false;
    QString m_nextBatch;     // the directory has more rooms to page through
    QString m_currentSpace;  // the space whose rooms are listed

    QTabWidget *m_tabs = nullptr;
    QLabel *m_status = nullptr;
    QLineEdit *m_search = nullptr;
    QPushButton *m_searchButton = nullptr;
    QPushButton *m_moreButton = nullptr;
    QTreeWidget *m_public = nullptr;
    QPushButton *m_joinPublic = nullptr;
    QComboBox *m_spaces = nullptr;
    QTreeWidget *m_spaceRooms = nullptr;
    QPushButton *m_joinSpaceRoom = nullptr;
    QLineEdit *m_target = nullptr;
    QPushButton *m_joinTarget = nullptr;
};
