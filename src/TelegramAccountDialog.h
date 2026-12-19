#pragma once

#include <QDialog>
#include <QProcessEnvironment>

class QJsonObject;
class QLabel;
class QLineEdit;
class QProcess;
class QPushButton;
class QTabWidget;
class QWidget;

// Adds a Telegram account by driving `corvus-gram login` over its line
// protocol: the official client's two ways in, a QR code or a phone number with
// login code and two-factor password. The API credentials from my.telegram.org
// can be entered here when neither the environment nor api.json has them.
class TelegramAccountDialog : public QDialog
{
    Q_OBJECT
public:
    TelegramAccountDialog(const QString &program, const QProcessEnvironment &environment,
                          QWidget *parent = nullptr);
    ~TelegramAccountDialog() override;

    QString accountId() const { return m_account; }
    QString displayName() const { return m_name; }

private slots:
    void reject() override;

private:
    void startProcess();
    void sendCommand(const QJsonObject &command);
    void onStdout();
    void onFinished(int exitCode, QProcess::ExitStatus status);
    void handleEvent(const QJsonObject &event);
    void requestQr();
    void saveApi();
    void sendCode();
    void signIn();
    void submitPassword();
    void showQr(const QString &uri);
    void setStatus(QLabel *label, const QString &text, bool error = false);
    void killProcess();

    QString m_program;
    QProcessEnvironment m_env;
    QProcess *m_proc = nullptr;
    QByteArray m_buf;
    QString m_stderr;
    bool m_authorized = false;
    bool m_finishedHandled = false;
    bool m_fatalShown = false;
    QString m_account;
    QString m_name;

    QWidget *m_apiBox = nullptr;
    QLineEdit *m_apiId = nullptr;
    QLineEdit *m_apiHash = nullptr;
    QPushButton *m_apiSave = nullptr;
    QLabel *m_apiStatus = nullptr;

    QTabWidget *m_tabs = nullptr;
    QLabel *m_qr = nullptr;
    QLabel *m_qrStatus = nullptr;
    QPushButton *m_qrRefresh = nullptr;

    QLineEdit *m_phone = nullptr;
    QPushButton *m_sendCode = nullptr;
    QLineEdit *m_code = nullptr;
    QPushButton *m_signIn = nullptr;
    QWidget *m_passwordBox = nullptr;
    QLineEdit *m_password = nullptr;
    QPushButton *m_passwordOk = nullptr;
    QLabel *m_passwordStatus = nullptr;
    QLabel *m_phoneStatus = nullptr;
};
