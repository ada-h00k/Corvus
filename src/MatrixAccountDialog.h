#pragma once

#include <QDialog>
#include <QString>

class QLineEdit;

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

    QString homeserver() const;
    QString userId() const;
    QString password() const;

private:
    void refreshOk();

    QLineEdit *m_homeserver;
    QLineEdit *m_user;
    QLineEdit *m_password;
};
