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
    // The domain is enough: `example.org` becomes `https://example.org`.
    m_homeserver = new QLineEdit(QStringLiteral("matrix.org"));
    m_homeserver->setObjectName(QStringLiteral("matrixHomeserver"));
    m_homeserver->setPlaceholderText(QStringLiteral("example.org"));
    m_homeserver->setToolTip(tr("The domain is enough: example.org. A full address such as "
                               "https://example.org works too. Only HTTPS is used."));
    form->addRow(tr("Homeserver:"), m_homeserver);

    // Only the name, like in Element: the server part comes from the homeserver.
    // A full id is accepted as well and fills the homeserver field.
    m_user = new QLineEdit;
    m_user->setObjectName(QStringLiteral("matrixUser"));
    m_user->setPlaceholderText(tr("your name, e.g. alice"));
    m_user->setToolTip(tr("The name is enough. You can also paste your full id, for example "
                          "@alice:example.org: the homeserver is then filled in for you."));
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

    auto *keyHint = new QLabel(tr("Optional: the recovery key is in Element under Settings → Encryption → "
                                 "Recovery key. Without it, only messages that arrive from now on are shown."));
    keyHint->setWordWrap(true);
    lay->addWidget(keyHint);

    // Says which account and which server the sign-in will use, so a typo shows
    // up here and not as an error from the server.
    m_hint = new QLabel;
    m_hint->setObjectName(QStringLiteral("matrixHint"));
    m_hint->setTextFormat(Qt::PlainText);
    m_hint->setWordWrap(true);
    lay->addWidget(m_hint);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Sign in"));
    lay->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &MatrixAccountDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    connect(m_homeserver, &QLineEdit::textChanged, this, &MatrixAccountDialog::refreshOk);
    // The server comes first, so the hint below shows the right address.
    connect(m_user, &QLineEdit::textChanged, this, &MatrixAccountDialog::takeServerFromUser);
    connect(m_user, &QLineEdit::textChanged, this, &MatrixAccountDialog::refreshOk);
    connect(m_password, &QLineEdit::textChanged, this, &MatrixAccountDialog::refreshOk);
    refreshOk();
}

// A sign-in without a user id and a password cannot work, so the button stays off
// until both are there. Enter in a field goes through accept(), which checks again.
void MatrixAccountDialog::accept()
{
    refreshOk();
    if (userId().isEmpty() || password().isEmpty() || !hasValidHomeserver())
        return;
    QDialog::accept();
}

void MatrixAccountDialog::refreshOk()
{
    const QString user = userId();
    const bool validServer = hasValidHomeserver();
    const bool ready = !user.isEmpty() && !password().isEmpty() && validServer;
    if (auto *buttons = findChild<QDialogButtonBox *>()) {
        if (auto *ok = buttons->button(QDialogButtonBox::Ok))
            ok->setEnabled(ready);
    }
    if (user.isEmpty() || password().isEmpty()) {
        m_hint->setText(tr("Enter the user name and the password."));
        return;
    }
    if (!validServer) {
        m_hint->setText(tr("Enter a valid HTTPS address for the homeserver."));
        return;
    }
    m_hint->setText(tr("Signs in as %1 on %2.").arg(user, homeserver()));
}

QString MatrixAccountDialog::homeserver() const
{
    QString text = m_homeserver->text().trimmed();
    if (text.isEmpty()) text = QStringLiteral("https://matrix.org");
    if (text.startsWith(QLatin1String("http://"), Qt::CaseInsensitive)) {
        // Never sign in over plain HTTP: use the HTTPS address instead.
        text = QStringLiteral("https://") + text.mid(7);
    } else if (!text.startsWith(QLatin1String("https://"), Qt::CaseInsensitive)) {
        if (text.contains(QLatin1String("://"))) return QString();
        text.prepend(QStringLiteral("https://"));
    }
    while (text.endsWith(QLatin1Char('/'))) text.chop(1);
    return text;
}

bool MatrixAccountDialog::hasValidHomeserver() const
{
    const QString address = homeserver();
    if (address.isEmpty()) return false;
    const QUrl url(address, QUrl::StrictMode);
    return url.isValid() && url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0
           && !url.host().isEmpty() && url.userInfo().isEmpty() && !url.hasQuery()
           && !url.hasFragment();
}

// QUrl drops the port of a host, but a Matrix id may keep it, so the address is read
// from the text: scheme and path go, the server stays.
QString MatrixAccountDialog::serverOf(const QString &homeserver)
{
    QString text = homeserver.trimmed();
    const int scheme = text.indexOf(QLatin1String("://"));
    if (scheme >= 0) text = text.mid(scheme + 3);
    const int slash = text.indexOf(QLatin1Char('/'));
    if (slash >= 0) text = text.left(slash);
    return text;
}

// A full id typed into the user field names its server, so the homeserver field
// follows it: `@alice:example.org` fills in `https://example.org`.
void MatrixAccountDialog::takeServerFromUser()
{
    const QString text = m_user->text().trimmed();
    if (!text.startsWith(QLatin1Char('@'))) return;
    const QString server = serverOf(text.section(QLatin1Char(':'), 1));
    if (server.isEmpty()) return;
    const QString address = QStringLiteral("https://") + server;
    // Only write when it differs, so typing does not fight the user's own edits.
    if (homeserver() != address) m_homeserver->setText(address);
}

QString MatrixAccountDialog::userId() const
{
    QString text = m_user->text().trimmed();
    if (text.isEmpty()) return QString();
    if (!text.startsWith(QLatin1Char('@'))) text.prepend(QLatin1Char('@'));
    if (!text.contains(QLatin1Char(':'))) {
        // A bare name uses the homeserver it signs in to: `alice` -> `@alice:matrix.org`.
        const QString server = serverOf(homeserver());
        if (!server.isEmpty()) text += QLatin1Char(':') + server;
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
