#include "MatrixAccountDialog.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

MatrixAccountDialog::MatrixAccountDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Add Matrix account"));
    setObjectName(QStringLiteral("matrixAccountDialog"));

    auto *lay = new QVBoxLayout(this);
    auto *intro = new QLabel(tr("Corvus signs in to your Matrix account and keeps the session on this "
                                "computer."));
    intro->setWordWrap(true);
    lay->addWidget(intro);

    auto *form = new QFormLayout;
    m_homeserver = new QLineEdit(QStringLiteral("https://matrix.org"));
    m_homeserver->setObjectName(QStringLiteral("matrixHomeserver"));
    m_homeserver->setPlaceholderText(QStringLiteral("https://matrix.example.org"));
    form->addRow(tr("Homeserver:"), m_homeserver);

    // Only the name, like in Element: the server part comes from the homeserver.
    m_user = new QLineEdit;
    m_user->setObjectName(QStringLiteral("matrixUser"));
    m_user->setPlaceholderText(tr("your name, e.g. ada1312"));
    form->addRow(tr("User name:"), m_user);

    m_password = new QLineEdit;
    m_password->setObjectName(QStringLiteral("matrixPassword"));
    m_password->setEchoMode(QLineEdit::Password);
    form->addRow(tr("Password:"), m_password);

    // Optional: unlocks the messages that were written before this device existed.
    m_recovery = new QLineEdit;
    m_recovery->setObjectName(QStringLiteral("matrixRecoveryKey"));
    m_recovery->setPlaceholderText(tr("optional: restore the older history"));
    form->addRow(tr("Recovery key:"), m_recovery);
    lay->addLayout(form);

    auto *keyHint = new QLabel(tr("The recovery key is in Element under Settings → Encryption → Recovery key. "
                                 "Without it, only messages that arrive from now on are shown."));
    keyHint->setWordWrap(true);
    lay->addWidget(keyHint);

    // Says which account and which server the sign-in will use, so a typo shows
    // up here and not as an error from the server.
    m_hint = new QLabel;
    m_hint->setObjectName(QStringLiteral("matrixHint"));
    m_hint->setWordWrap(true);
    lay->addWidget(m_hint);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Sign in"));
    lay->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &MatrixAccountDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    connect(m_homeserver, &QLineEdit::textChanged, this, &MatrixAccountDialog::refreshOk);
    connect(m_user, &QLineEdit::textChanged, this, &MatrixAccountDialog::refreshOk);
    connect(m_password, &QLineEdit::textChanged, this, &MatrixAccountDialog::refreshOk);
    refreshOk();
}

// A sign-in without a user id and a password cannot work, so the button stays off
// until both are there. Enter in a field goes through accept(), which checks again.
void MatrixAccountDialog::accept()
{
    refreshOk();
    if (userId().isEmpty() || password().isEmpty())
        return;
    QDialog::accept();
}

void MatrixAccountDialog::refreshOk()
{
    const QString user = userId();
    const bool ready = !user.isEmpty() && !password().isEmpty();
    if (auto *buttons = findChild<QDialogButtonBox *>()) {
        if (auto *ok = buttons->button(QDialogButtonBox::Ok))
            ok->setEnabled(ready);
    }
    if (!ready) {
        m_hint->setText(tr("Enter the user name and the password."));
        return;
    }
    m_hint->setText(tr("Signs in as %1 on %2.").arg(user, homeserver()));
}

QString MatrixAccountDialog::homeserver() const
{
    QString text = m_homeserver->text().trimmed();
    if (text.isEmpty()) text = QStringLiteral("https://matrix.org");
    if (!text.startsWith(QLatin1String("http://")) && !text.startsWith(QLatin1String("https://")))
        text.prepend(QStringLiteral("https://"));
    while (text.endsWith(QLatin1Char('/'))) text.chop(1);
    return text;
}

QString MatrixAccountDialog::userId() const
{
    QString text = m_user->text().trimmed();
    if (text.isEmpty()) return QString();
    if (!text.startsWith(QLatin1Char('@'))) text.prepend(QLatin1Char('@'));
    if (!text.contains(QLatin1Char(':'))) {
        // A bare name uses the homeserver it signs in to: `alice` -> `@alice:matrix.org`.
        const QString host = QUrl(homeserver()).host();
        if (!host.isEmpty()) text += QLatin1Char(':') + host;
    }
    return text;
}

QString MatrixAccountDialog::password() const
{
    return m_password->text();
}

QString MatrixAccountDialog::recoveryKey() const
{
    // Element shows the key in groups of four; the spaces carry no meaning.
    return QString(m_recovery->text()).remove(QLatin1Char(' ')).trimmed();
}
