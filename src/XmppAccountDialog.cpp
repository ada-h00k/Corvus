#include "XmppAccountDialog.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

bool validJid(const QString &jid)
{
    if (jid.isEmpty() || jid.contains(QLatin1Char('/'))) return false;
    const int at = jid.indexOf(QLatin1Char('@'));
    if (at <= 0 || at != jid.lastIndexOf(QLatin1Char('@')) || at == jid.size() - 1) return false;
    for (const QChar c : jid) {
        if (c.isSpace() || c.unicode() < 0x20) return false;
    }
    return true;
}

// The backend accepts either no server (SRV discovery) or one host:port.
bool validServer(const QString &server)
{
    if (server.isEmpty()) return true;
    if (server.contains(QLatin1String("://")) || server.contains(QLatin1Char('/'))) return false;
    for (const QChar c : server) {
        if (c.isSpace() || c.unicode() < 0x20) return false;
    }
    const int colon = server.lastIndexOf(QLatin1Char(':'));
    if (colon <= 0 || colon == server.size() - 1) return false;
    bool ok = false;
    const int port = server.mid(colon + 1).toInt(&ok);
    return ok && port > 0 && port <= 65535;
}

} // namespace

XmppAccountDialog::XmppAccountDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Add XMPP account"));
    setObjectName(QStringLiteral("xmppAccountDialog"));

    auto *lay = new QVBoxLayout(this);
    auto *intro = new QLabel(tr("Corvus connects to one XMPP account with OMEMO encryption. "
                                "Messages are sent unencrypted only after you confirm it."));
    intro->setWordWrap(true);
    lay->addWidget(intro);

    auto *form = new QFormLayout;
    m_jid = new QLineEdit;
    m_jid->setObjectName(QStringLiteral("xmppJid"));
    m_jid->setPlaceholderText(QStringLiteral("alice@example.org"));
    form->addRow(tr("XMPP address:"), m_jid);

    m_server = new QLineEdit;
    m_server->setObjectName(QStringLiteral("xmppServer"));
    m_server->setPlaceholderText(tr("optional: example.org:5222"));
    form->addRow(tr("Server:"), m_server);

    m_password = new QLineEdit;
    m_password->setObjectName(QStringLiteral("xmppPassword"));
    m_password->setEchoMode(QLineEdit::Password);
    form->addRow(tr("Password:"), m_password);
    lay->addLayout(form);

    m_hint = new QLabel;
    m_hint->setObjectName(QStringLiteral("xmppHint"));
    m_hint->setTextFormat(Qt::PlainText);
    m_hint->setWordWrap(true);
    lay->addWidget(m_hint);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Sign in"));
    lay->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &XmppAccountDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    connect(m_jid, &QLineEdit::textChanged, this, &XmppAccountDialog::refreshOk);
    connect(m_server, &QLineEdit::textChanged, this, &XmppAccountDialog::refreshOk);
    connect(m_password, &QLineEdit::textChanged, this, &XmppAccountDialog::refreshOk);
    refreshOk();
}

QString XmppAccountDialog::jid() const
{
    return m_jid->text().trimmed().toLower();
}

QString XmppAccountDialog::server() const
{
    return m_server->text().trimmed();
}

QString XmppAccountDialog::password() const
{
    return m_password->text();
}

void XmppAccountDialog::refreshOk()
{
    QString error;
    if (!m_jid->text().trimmed().isEmpty() && !validJid(jid()))
        error = tr("Enter a bare Jabber ID such as alice@example.org.");
    else if (!validServer(server()))
        error = tr("The server must be a host name with a port, such as example.org:5222.");
    m_hint->setText(error);
    if (auto *buttons = findChild<QDialogButtonBox *>())
        buttons->button(QDialogButtonBox::Ok)->setEnabled(error.isEmpty() && !jid().isEmpty() &&
                                                          !password().isEmpty());
}

void XmppAccountDialog::accept()
{
    if (!validJid(jid())) {
        m_hint->setText(tr("Enter a bare Jabber ID such as alice@example.org."));
        return;
    }
    if (!validServer(server())) {
        m_hint->setText(tr("The server must be a host name with a port, such as example.org:5222."));
        return;
    }
    if (password().isEmpty()) {
        m_hint->setText(tr("Enter the account password."));
        return;
    }
    QDialog::accept();
}
