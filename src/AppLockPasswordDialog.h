#pragma once

#include <QDialog>

class QLabel;
class QLineEdit;
class QPushButton;

// Sets or changes the app lock password and sets the optional duress password.
class AppLockPasswordDialog : public QDialog
{
    Q_OBJECT
public:
    enum Mode { Create, Change, Duress };
    explicit AppLockPasswordDialog(Mode mode, QWidget *parent = nullptr);

    QString password() const;
    QString currentPassword() const;
    void setError(const QString &text);

private:
    void validate();

    Mode m_mode;
    QLineEdit *m_current = nullptr;
    QLineEdit *m_pass;
    QLineEdit *m_confirm;
    QLabel *m_error;
    QPushButton *m_ok;
};
