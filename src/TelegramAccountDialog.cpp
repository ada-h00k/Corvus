#include "TelegramAccountDialog.h"
#include "SignalCli.h"

#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPixmap>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTemporaryFile>
#include <QVBoxLayout>

namespace {

QString findQrencode()
{
    QString exe = QStandardPaths::findExecutable(QStringLiteral("qrencode"), {QCoreApplication::applicationDirPath()});
    if (exe.isEmpty()) exe = QStandardPaths::findExecutable(QStringLiteral("qrencode"));
    if (exe.isEmpty())
        exe = QStandardPaths::findExecutable(QStringLiteral("qrencode"),
                                             {QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin")});
    return exe;
}

QPixmap renderQr(const QString &text, QString *error)
{
    const QString qrencode = findQrencode();
    if (qrencode.isEmpty()) {
        *error = TelegramAccountDialog::tr("To display the QR code, please install “qrencode”.");
        return {};
    }
    QTemporaryFile in(QDir::temp().filePath(QStringLiteral("corvus-tg-XXXXXX.txt")));
    QTemporaryFile out(QDir::temp().filePath(QStringLiteral("corvus-tg-XXXXXX.png")));
    if (!in.open() || !out.open()) {
        *error = TelegramAccountDialog::tr("Could not create a temporary file for the QR code.");
        return {};
    }
    in.write(text.toUtf8());
    in.close();
    out.close();
    QProcess q;
    q.start(qrencode, {QStringLiteral("-8"), QStringLiteral("-t"), QStringLiteral("PNG"), QStringLiteral("-s"),
                       QStringLiteral("6"), QStringLiteral("-m"), QStringLiteral("2"), QStringLiteral("-r"),
                       in.fileName(), QStringLiteral("-o"), out.fileName()});
    QPixmap pm;
    if (!q.waitForFinished(5000) || q.exitCode() != 0 || !pm.load(out.fileName(), "PNG")) {
        q.kill();
        *error = TelegramAccountDialog::tr("The QR code could not be created.");
        return {};
    }
    return pm;
}

} // namespace

TelegramAccountDialog::TelegramAccountDialog(const QString &program, const QProcessEnvironment &environment,
                                             QWidget *parent)
    : QDialog(parent), m_program(program), m_env(environment)
{
    if (m_env.isEmpty()) m_env = QProcessEnvironment::systemEnvironment();
    setWindowTitle(tr("Add Telegram account"));
    setMinimumWidth(480);

    auto *lay = new QVBoxLayout(this);
    auto *intro = new QLabel(tr("Sign in with a QR code or your phone number, like in the official Telegram app. "
                                "Cloud chats and groups are not end-to-end encrypted; secret chats are not supported."));
    intro->setWordWrap(true);
    lay->addWidget(intro);

    // The API credentials belong to the user's Telegram application. They can be supplied
    // through the environment or api.json, or entered here once (saved owner-only by the backend).
    auto *apiBox = new QGroupBox(tr("Telegram API credentials"), this);
    m_apiBox = apiBox;
    auto *apiLay = new QVBoxLayout(apiBox);
    auto *apiHint = new QLabel(tr("Telegram requires an API ID and API hash from "
                                  "<a href=\"https://my.telegram.org/apps\">my.telegram.org</a>. "
                                  "They are stored locally and reused for later sign-ins."));
    apiHint->setTextFormat(Qt::RichText);
    apiHint->setOpenExternalLinks(true);
    apiHint->setWordWrap(true);
    apiLay->addWidget(apiHint);
    auto *apiForm = new QFormLayout;
    m_apiId = new QLineEdit(apiBox);
    m_apiId->setObjectName(QStringLiteral("telegramApiId"));
    m_apiId->setPlaceholderText(tr("API ID (number)"));
    m_apiHash = new QLineEdit(apiBox);
    m_apiHash->setObjectName(QStringLiteral("telegramApiHash"));
    m_apiHash->setPlaceholderText(tr("API hash"));
    apiForm->addRow(tr("API ID:"), m_apiId);
    apiForm->addRow(tr("API hash:"), m_apiHash);
    apiLay->addLayout(apiForm);
    auto *apiRow = new QHBoxLayout;
    m_apiSave = new QPushButton(tr("Save API credentials"), apiBox);
    m_apiSave->setObjectName(QStringLiteral("telegramApiSave"));
    apiRow->addStretch(1);
    apiRow->addWidget(m_apiSave);
    apiLay->addLayout(apiRow);
    m_apiStatus = new QLabel(apiBox);
    m_apiStatus->setWordWrap(true);
    apiLay->addWidget(m_apiStatus);
    lay->addWidget(apiBox);

    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("telegramLoginTabs"));

    auto *qrTab = new QWidget(m_tabs);
    auto *qrLay = new QVBoxLayout(qrTab);
    auto *qrHint = new QLabel(tr("Open Telegram on your phone → Settings → Devices → Link Desktop Device, "
                                 "then scan this code."));
    qrHint->setWordWrap(true);
    qrLay->addWidget(qrHint);
    m_qr = new QLabel(qrTab);
    m_qr->setObjectName(QStringLiteral("telegramQr"));
    m_qr->setAlignment(Qt::AlignCenter);
    m_qr->setWordWrap(true);
    m_qr->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_qr->setMinimumHeight(250);
    qrLay->addWidget(m_qr, 1);
    m_qrStatus = new QLabel(qrTab);
    m_qrStatus->setWordWrap(true);
    qrLay->addWidget(m_qrStatus);
    auto *qrRow = new QHBoxLayout;
    m_qrRefresh = new QPushButton(tr("Refresh QR code"), qrTab);
    m_qrRefresh->setObjectName(QStringLiteral("telegramQrRefresh"));
    qrRow->addStretch(1);
    qrRow->addWidget(m_qrRefresh);
    qrLay->addLayout(qrRow);
    m_tabs->addTab(qrTab, tr("QR code"));

    auto *phoneTab = new QWidget(m_tabs);
    auto *phoneLay = new QVBoxLayout(phoneTab);
    auto *phoneForm = new QFormLayout;
    auto *phoneRow = new QHBoxLayout;
    m_phone = new QLineEdit(phoneTab);
    m_phone->setObjectName(QStringLiteral("telegramPhone"));
    m_phone->setPlaceholderText(tr("Phone number with country code, e.g. +49 123 456789"));
    m_sendCode = new QPushButton(tr("Send code"), phoneTab);
    m_sendCode->setObjectName(QStringLiteral("telegramSendCode"));
    phoneRow->addWidget(m_phone, 1);
    phoneRow->addWidget(m_sendCode);
    phoneForm->addRow(tr("Phone number:"), phoneRow);
    auto *codeRow = new QHBoxLayout;
    m_code = new QLineEdit(phoneTab);
    m_code->setObjectName(QStringLiteral("telegramCode"));
    m_code->setPlaceholderText(tr("Login code from Telegram"));
    m_code->setEnabled(false);
    m_signIn = new QPushButton(tr("Sign in"), phoneTab);
    m_signIn->setObjectName(QStringLiteral("telegramSignIn"));
    m_signIn->setEnabled(false);
    codeRow->addWidget(m_code, 1);
    codeRow->addWidget(m_signIn);
    phoneForm->addRow(tr("Login code:"), codeRow);
    phoneLay->addLayout(phoneForm);

    m_phoneStatus = new QLabel(phoneTab);
    m_phoneStatus->setWordWrap(true);
    phoneLay->addWidget(m_phoneStatus);
    phoneLay->addStretch(1);
    m_tabs->addTab(phoneTab, tr("Phone number"));
    m_tabs->setEnabled(false);
    lay->addWidget(m_tabs, 1);

    // The two-factor prompt is shared by QR-code and phone-number login.
    m_passwordBox = new QWidget(this);
    auto *passwordForm = new QFormLayout(m_passwordBox);
    passwordForm->setContentsMargins(0, 0, 0, 0);
    auto *passwordRow = new QHBoxLayout();
    m_password = new QLineEdit(m_passwordBox);
    m_password->setObjectName(QStringLiteral("telegramPassword"));
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(tr("Two-factor password"));
    m_passwordOk = new QPushButton(tr("Confirm"), m_passwordBox);
    m_passwordOk->setObjectName(QStringLiteral("telegramPasswordOk"));
    passwordRow->addWidget(m_password, 1);
    passwordRow->addWidget(m_passwordOk);
    passwordForm->addRow(tr("Password:"), passwordRow);
    m_passwordStatus = new QLabel(m_passwordBox);
    m_passwordStatus->setObjectName(QStringLiteral("telegramPasswordStatus"));
    m_passwordStatus->setWordWrap(true);
    passwordForm->addRow(m_passwordStatus);
    m_passwordBox->setVisible(false);
    lay->addWidget(m_passwordBox);

    auto *box = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    lay->addWidget(box);

    connect(box, &QDialogButtonBox::rejected, this, &TelegramAccountDialog::reject);
    connect(m_apiSave, &QPushButton::clicked, this, &TelegramAccountDialog::saveApi);
    connect(m_sendCode, &QPushButton::clicked, this, &TelegramAccountDialog::sendCode);
    connect(m_signIn, &QPushButton::clicked, this, &TelegramAccountDialog::signIn);
    connect(m_passwordOk, &QPushButton::clicked, this, &TelegramAccountDialog::submitPassword);
    connect(m_qrRefresh, &QPushButton::clicked, this, [this] {
        if (m_tabs->isEnabled()) requestQr();
    });
    connect(m_phone, &QLineEdit::returnPressed, this, &TelegramAccountDialog::sendCode);
    connect(m_code, &QLineEdit::returnPressed, this, &TelegramAccountDialog::signIn);
    connect(m_password, &QLineEdit::returnPressed, this, &TelegramAccountDialog::submitPassword);

    startProcess();
}

TelegramAccountDialog::~TelegramAccountDialog() { killProcess(); }

void TelegramAccountDialog::startProcess()
{
    m_proc = new QProcess(this);
    m_proc->setProgram(m_program);
    m_proc->setArguments({QStringLiteral("login")});
    m_proc->setProcessEnvironment(m_env);
    connect(m_proc, &QProcess::readyReadStandardOutput, this, &TelegramAccountDialog::onStdout);
    connect(m_proc, &QProcess::readyReadStandardError, this, [this] {
        if (m_proc) m_stderr += QString::fromUtf8(m_proc->readAllStandardError());
    });
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus status) { onFinished(code, status); });
    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        m_fatalShown = true;
        m_tabs->setEnabled(false);
        setStatus(m_apiStatus,
                  tr("corvus-gram could not be started: %1").arg(m_proc ? m_proc->errorString() : QString()),
                  true);
    });
    m_proc->start();
}

void TelegramAccountDialog::sendCommand(const QJsonObject &command)
{
    if (!m_proc || m_proc->state() != QProcess::Running) return;
    QByteArray line = QJsonDocument(command).toJson(QJsonDocument::Compact);
    line.append('\n');
    m_proc->write(line);
    m_proc->waitForBytesWritten(1000);
}

void TelegramAccountDialog::onStdout()
{
    if (!m_proc) return;
    m_buf += m_proc->readAllStandardOutput();
    int nl;
    while ((nl = m_buf.indexOf('\n')) >= 0) {
        const QByteArray line = m_buf.left(nl).trimmed();
        m_buf.remove(0, nl + 1);
        if (line.isEmpty()) continue;
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(line, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject()) continue;
        handleEvent(doc.object());
        if (m_authorized) return;
    }
}

void TelegramAccountDialog::handleEvent(const QJsonObject &event)
{
    const QString name = event.value(QStringLiteral("event")).toString();
    if (name == QLatin1String("ready")) {
        const bool needApi = event.value(QStringLiteral("needApi")).toBool();
        if (needApi) {
            m_tabs->setEnabled(false);
            setStatus(m_apiStatus, tr("Enter your API ID and API hash from my.telegram.org to sign in."));
            m_apiId->setFocus();
        } else {
            m_tabs->setEnabled(true);
            setStatus(m_apiStatus, tr("API credentials are saved. Enter new values only to replace them."));
            requestQr();
        }
        return;
    }
    if (name == QLatin1String("apiAccepted")) {
        m_apiSave->setEnabled(true);
        m_apiId->clear();
        m_apiHash->clear();
        m_tabs->setEnabled(true);
        setStatus(m_apiStatus, tr("API credentials saved."));
        requestQr();
        return;
    }
    if (name == QLatin1String("qr")) {
        const QString uri = event.value(QStringLiteral("uri")).toString();
        if (uri.isEmpty()) return;
        m_tabs->setEnabled(true);
        setStatus(m_qrStatus, tr("Scan this code with Telegram. It refreshes automatically."));
        showQr(uri);
        return;
    }
    if (name == QLatin1String("codeSent")) {
        m_tabs->setCurrentIndex(1);
        m_sendCode->setEnabled(true);
        m_code->clear();
        m_code->setEnabled(true);
        m_signIn->setEnabled(true);
        setStatus(m_phoneStatus, tr("We sent a login code to %1.").arg(event.value(QStringLiteral("phone")).toString()));
        m_code->setFocus();
        return;
    }
    if (name == QLatin1String("password")) {
        const QString hint = event.value(QStringLiteral("hint")).toString().trimmed();
        m_passwordBox->setVisible(true);
        m_password->clear();
        m_password->setEnabled(true);
        m_passwordOk->setEnabled(true);
        setStatus(m_passwordStatus,
                  hint.isEmpty()
                      ? tr("Two-factor authentication is enabled. Enter your Telegram password.")
                      : tr("Two-factor authentication is enabled (hint: %1). Enter your Telegram password.")
                            .arg(hint));
        if (m_tabs->currentIndex() == 0) {
            setStatus(m_qrStatus, tr("QR code accepted. Enter your two-factor password below."));
        } else {
            setStatus(m_phoneStatus, tr("Enter your two-factor password below."));
        }
        m_password->setFocus();
        return;
    }
    if (name == QLatin1String("authorized")) {
        m_account = event.value(QStringLiteral("account")).toString();
        m_name = event.value(QStringLiteral("name")).toString();
        if (m_account.isEmpty()) {
            setStatus(m_phoneStatus, tr("Telegram did not report an account id."), true);
            return;
        }
        m_authorized = true;
        accept();
        return;
    }
    if (name == QLatin1String("error")) {
        const QString field = event.value(QStringLiteral("field")).toString();
        const QString message = event.value(QStringLiteral("message")).toString();
        const bool fatal = event.value(QStringLiteral("fatal")).toBool();
        if (fatal) m_fatalShown = true;
        if (field == QLatin1String("api") || field == QLatin1String("apiId") || field == QLatin1String("apiHash")) {
            m_apiSave->setEnabled(true);
            setStatus(m_apiStatus, message.isEmpty() ? tr("The API credentials were refused.") : message, true);
            if (fatal) m_tabs->setEnabled(false);
            if (field == QLatin1String("apiId")) m_apiId->setFocus();
            else if (field == QLatin1String("apiHash")) m_apiHash->setFocus();
            return;
        }
        if (field == QLatin1String("qr")) {
            setStatus(m_qrStatus, message, true);
            return;
        }
        if (field == QLatin1String("phone")) {
            m_sendCode->setEnabled(true);
            setStatus(m_phoneStatus, message, true);
            m_phone->setFocus();
            return;
        }
        if (field == QLatin1String("code")) {
            m_code->setEnabled(true);
            m_signIn->setEnabled(true);
            setStatus(m_phoneStatus, message, true);
            m_code->setFocus();
            return;
        }
        if (field == QLatin1String("password")) {
            m_password->setEnabled(true);
            m_passwordOk->setEnabled(true);
            setStatus(m_passwordStatus, message, true);
            m_password->setFocus();
            return;
        }
        // General failures have no tab of their own; show them where the user is looking.
        setStatus(m_tabs->currentIndex() == 0 ? m_qrStatus : m_phoneStatus, message, true);
        if (fatal) {
            m_sendCode->setEnabled(false);
            m_signIn->setEnabled(false);
            m_passwordOk->setEnabled(false);
        }
    }
}

void TelegramAccountDialog::onFinished(int exitCode, QProcess::ExitStatus status)
{
    if (m_finishedHandled) return;
    m_finishedHandled = true;
    if (m_authorized || m_fatalShown) return;
    m_tabs->setEnabled(false);
    m_apiSave->setEnabled(false);
    const QString detail = m_stderr.trimmed();
    const QString message =
        detail.isEmpty()
            ? tr("corvus-gram ended unexpectedly (exit code %1).").arg(exitCode)
            : tr("corvus-gram ended unexpectedly (exit code %1):\n%2").arg(exitCode).arg(detail);
    Q_UNUSED(status);
    setStatus(m_apiStatus, message, true);
}

void TelegramAccountDialog::requestQr()
{
    m_qr->clear();
    m_qrStatus->setStyleSheet(QString());
    m_qrStatus->setText(tr("Requesting a QR code …"));
    m_passwordBox->setVisible(false);
    m_password->clear();
    m_passwordStatus->clear();
    sendCommand(QJsonObject{{QStringLiteral("command"), QStringLiteral("qr")}});
}

void TelegramAccountDialog::saveApi()
{
    const QString id = m_apiId->text().trimmed();
    const QString hash = m_apiHash->text().trimmed();
    if (id.isEmpty() || hash.isEmpty()) {
        setStatus(m_apiStatus, tr("Enter both the API ID and the API hash."), true);
        (id.isEmpty() ? m_apiId : m_apiHash)->setFocus();
        return;
    }
    m_apiSave->setEnabled(false);
    setStatus(m_apiStatus, tr("Checking API credentials …"));
    sendCommand(QJsonObject{{QStringLiteral("command"), QStringLiteral("api")},
                            {QStringLiteral("apiId"), id},
                            {QStringLiteral("apiHash"), hash}});
}

void TelegramAccountDialog::sendCode()
{
    const QString phone = m_phone->text().trimmed();
    if (phone.isEmpty()) {
        setStatus(m_phoneStatus, tr("Enter your phone number with country code."), true);
        m_phone->setFocus();
        return;
    }
    m_sendCode->setEnabled(false);
    m_passwordBox->setVisible(false);
    setStatus(m_phoneStatus, tr("Sending login code …"));
    sendCommand(QJsonObject{{QStringLiteral("command"), QStringLiteral("phone")},
                            {QStringLiteral("phone"), phone}});
}

void TelegramAccountDialog::signIn()
{
    const QString code = m_code->text().trimmed();
    if (code.isEmpty()) {
        setStatus(m_phoneStatus, tr("Enter the login code from Telegram."), true);
        m_code->setFocus();
        return;
    }
    m_signIn->setEnabled(false);
    setStatus(m_phoneStatus, tr("Signing in …"));
    sendCommand(QJsonObject{{QStringLiteral("command"), QStringLiteral("signIn")},
                            {QStringLiteral("code"), code}});
}

void TelegramAccountDialog::submitPassword()
{
    const QString password = m_password->text();
    if (password.isEmpty()) {
        setStatus(m_passwordStatus, tr("Enter your Telegram two-factor password."), true);
        m_password->setFocus();
        return;
    }
    m_password->setEnabled(false);
    m_passwordOk->setEnabled(false);
    setStatus(m_passwordStatus, tr("Signing in …"));
    sendCommand(QJsonObject{{QStringLiteral("command"), QStringLiteral("password")},
                            {QStringLiteral("password"), password}});
}

void TelegramAccountDialog::showQr(const QString &uri)
{
    QString error;
    const QPixmap pm = renderQr(uri, &error);
    if (!pm.isNull()) {
        m_qr->setPixmap(pm);
        return;
    }
    // qrencode is optional: the login link still works when opened on the phone.
    m_qr->setPixmap(QPixmap());
    m_qr->setText(uri);
    setStatus(m_qrStatus, error + QLatin1Char('\n') + tr("Open this link on your phone instead: %1").arg(uri), true);
}

void TelegramAccountDialog::setStatus(QLabel *label, const QString &text, bool error)
{
    if (!label) return;
    label->setTextFormat(Qt::PlainText);
    label->setText(text);
    label->setStyleSheet(error ? QStringLiteral("color: #d9534f;") : QString());
}

void TelegramAccountDialog::reject()
{
    if (m_proc && m_proc->state() == QProcess::Running)
        sendCommand(QJsonObject{{QStringLiteral("command"), QStringLiteral("cancel")}});
    killProcess();
    QDialog::reject();
}

void TelegramAccountDialog::killProcess()
{
    if (!m_proc) return;
    QProcess *p = m_proc;
    m_proc = nullptr;
    p->disconnect(this);
    if (p->state() != QProcess::NotRunning) {
        p->terminate();
        if (!p->waitForFinished(2000)) {
            SignalCli::killTree(p);
            p->waitForFinished(1000);
        }
    }
    p->deleteLater();
}
