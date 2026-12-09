#pragma once

#include <QDialog>

class QLabel;
class QLineEdit;
class QPushButton;
class QShowEvent;

// The screen shown while the app lock is engaged: no chat is visible behind it, and the
// only things that can be entered are the normal password or the duress password.
class LockDialog : public QDialog
{
    Q_OBJECT
public:
    explicit LockDialog(QWidget *parent = nullptr);

    QString password() const;
    void clearPassword();
    void setError(const QString &text);
    void setBusy(bool busy);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void validate();

    QLineEdit *m_password;
    QPushButton *m_unlock;
    QPushButton *m_quit;
    QLabel *m_error;
};
