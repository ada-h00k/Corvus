#pragma once

#include <QDialog>
#include <QJsonObject>

class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;
class SignalCli;

// Chat → Join group → IRC …: lists the channels the server reports with LIST,
// filters them locally and joins the selected channel or a channel entered by
// hand (optionally with a key).
class IrcJoinDialog : public QDialog
{
    Q_OBJECT
public:
    explicit IrcJoinDialog(SignalCli &cli, QWidget *parent = nullptr);

    QString joinedChannel() const { return m_joinedChannel; }

private:
    void loadChannels();
    void showChannels(const QJsonObject &result);
    void applyFilter(const QString &text);
    void joinFromList();
    void joinTarget();
    void joinChannel(const QString &target, const QString &key);
    void setStatus(const QString &text, bool error);
    void setBusy(bool busy);
    void updateButtons();

    SignalCli &m_cli;
    QString m_joinedChannel;
    bool m_busy = false;

    QLabel *m_status = nullptr;
    QLineEdit *m_search = nullptr;
    QPushButton *m_refresh = nullptr;
    QTreeWidget *m_channels = nullptr;
    QPushButton *m_joinSelected = nullptr;
    QLineEdit *m_target = nullptr;
    QPushButton *m_joinTarget = nullptr;
};
