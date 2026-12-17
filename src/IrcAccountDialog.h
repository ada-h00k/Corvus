#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>

class QCheckBox;
class QLabel;
class QLineEdit;
class QSpinBox;

// Signs an IRC account in. One account is one server and one nickname.
//
// Passwords are not written to the account registry and not put on the command
// line: MainWindow hands them to the backend in its environment, where other
// processes cannot read them as easily as an argument list.
class IrcAccountDialog : public QDialog
{
    Q_OBJECT
public:
    explicit IrcAccountDialog(QWidget *parent = nullptr);

    QString server() const;
    int port() const;
    bool tls() const;
    QString nick() const;
    QString saslPassword() const;
    QString serverPassword() const;
    // Channel names, always starting with '#' or '&'.
    QStringList channels() const;

    void accept() override;

private:
    void refreshOk();
    void tlsToggled(bool on);

    QLineEdit *m_server;
    QSpinBox *m_port;
    QCheckBox *m_tls;
    QLineEdit *m_nick;
    QLineEdit *m_saslPassword;
    QLineEdit *m_serverPassword;
    QLineEdit *m_channels;
    QLabel *m_hint;
};
