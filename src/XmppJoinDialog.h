#pragma once

#include <QDialog>
#include <QJsonObject>

class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;
class SignalCli;

// Chat → Join group → XMPP …: lists the public rooms of the server's MUC
// service, filters them locally and joins the selected room or a room JID
// entered by hand.
class XmppJoinDialog : public QDialog
{
    Q_OBJECT
public:
    explicit XmppJoinDialog(SignalCli &cli, QWidget *parent = nullptr);

    QString joinedRoomId() const { return m_joinedRoomId; }

private:
    void loadRooms();
    void showRooms(const QJsonObject &result);
    void applyFilter(const QString &text);
    void joinFromList();
    void joinTarget();
    void joinRoom(const QString &roomId, const QString &name);
    void setStatus(const QString &text, bool error);
    void setBusy(bool busy);
    void updateButtons();

    SignalCli &m_cli;
    QString m_joinedRoomId;
    bool m_busy = false;

    QLabel *m_status = nullptr;
    QLineEdit *m_search = nullptr;
    QPushButton *m_refresh = nullptr;
    QTreeWidget *m_rooms = nullptr;
    QPushButton *m_joinSelected = nullptr;
    QLineEdit *m_target = nullptr;
    QPushButton *m_joinTarget = nullptr;
};
