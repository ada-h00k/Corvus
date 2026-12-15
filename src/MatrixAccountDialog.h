#pragma once

#include <QDialog>
#include <QString>

class QLineEdit;
class QLabel;

// Signs a Matrix account in.
//
// The password is not written to a file and not put on the command line: it is
// handed to the backend in its environment, where no other process can read it
// as easily as an argument list.
class MatrixAccountDialog : public QDialog
{
    Q_OBJECT
public:
    explicit MatrixAccountDialog(QWidget *parent = nullptr);

    // `matrix.org` becomes `https://matrix.org`, and a trailing slash is dropped.
    // Only HTTPS is used: an `http://` entry is changed to `https://`.
    QString homeserver() const;
    // True when the homeserver is a usable https:// address with a host.
    bool hasValidHomeserver() const;
    // `alice` becomes `@alice:matrix.org`, taken from the homeserver. A full id
    // typed by the user is kept as it is.
    QString userId() const;
    // The server part of a homeserver address: `matrix.org`, `matrix.org:8448`.
    static QString serverOf(const QString &homeserver);
    QString password() const;
    // The key backup's recovery key. Empty when the user has none or does not want
    // to give it; without it only new messages show up.
    QString recoveryKey() const;

    void accept() override;

private:
    void refreshOk();
    // A full id in the user field, `@alice:example.org`, says which server to use,
    // so the homeserver field follows it.
    void takeServerFromUser();

    QLineEdit *m_homeserver;
    QLineEdit *m_user;
    QLineEdit *m_password;
    QLineEdit *m_recovery;
    QLabel *m_hint;
};
