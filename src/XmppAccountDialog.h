#pragma once

#include <QDialog>
#include <QString>

class QLabel;
class QLineEdit;

// Signs an XMPP account in. One account is one bare Jabber ID.
//
// The password is not written to the account registry and not put on the
// command line: MainWindow hands it to corvus-xmpp in its environment.
class XmppAccountDialog : public QDialog
{
    Q_OBJECT
public:
    explicit XmppAccountDialog(QWidget *parent = nullptr);

    QString jid() const;
    QString server() const;
    QString password() const;

    void accept() override;

private:
    void refreshOk();

    QLineEdit *m_jid;
    QLineEdit *m_server;
    QLineEdit *m_password;
    QLabel *m_hint;
};
